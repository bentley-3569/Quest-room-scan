#include "Renderer.h"

#include <cmath>
#include <cstdio>
#include <vector>

#include "Log.h"

namespace {

// Minimal GLES3 shader pair: one transform, flat emissive colour per vertex.
// The neon glow comes from additive blending in the draw passes, not from
// lighting, so the shader stays cheap enough for both eyes at 72 Hz.
const char* kVertexShader = R"(#version 300 es
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aColor;

uniform mat4 uViewProjection;

out vec3 vColor;

void main() {
    vColor = aColor;
    gl_Position = uViewProjection * vec4(aPosition, 1.0);
}
)";

const char* kFragmentShader = R"(#version 300 es
precision mediump float;

in vec3 vColor;

uniform float uPulse;
uniform float uAlpha;

out vec4 fragColor;

void main() {
    fragColor = vec4(vColor * uPulse, uAlpha);
}
)";

}  // namespace

Renderer::~Renderer() {
    shutdown();
}

bool Renderer::initialize() {
    display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display_ == EGL_NO_DISPLAY) {
        LOGE("eglGetDisplay failed");
        return false;
    }

    EGLint major = 0;
    EGLint minor = 0;
    if (eglInitialize(display_, &major, &minor) != EGL_TRUE) {
        LOGE("eglInitialize failed");
        return false;
    }
    LOGI("EGL %d.%d initialised", major, minor);

    if (eglBindAPI(EGL_OPENGL_ES_API) != EGL_TRUE) {
        LOGE("eglBindAPI(EGL_OPENGL_ES_API) failed");
        return false;
    }

    const EGLint configAttributes[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
        EGL_SURFACE_TYPE,    EGL_PBUFFER_BIT,
        EGL_RED_SIZE,        8,
        EGL_GREEN_SIZE,      8,
        EGL_BLUE_SIZE,       8,
        EGL_ALPHA_SIZE,      8,
        EGL_DEPTH_SIZE,      0,
        EGL_NONE,
    };

    EGLint configCount = 0;
    if (eglChooseConfig(display_, configAttributes, &config_, 1, &configCount) != EGL_TRUE ||
        configCount < 1) {
        LOGE("No EGL config with OpenGL ES 3 support");
        return false;
    }

    const EGLint contextAttributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    context_ = eglCreateContext(display_, config_, EGL_NO_CONTEXT, contextAttributes);
    if (context_ == EGL_NO_CONTEXT) {
        LOGE("eglCreateContext failed");
        return false;
    }

    // OpenXR renders into swapchain textures, so a small pbuffer is enough to
    // make the context current.
    const EGLint surfaceAttributes[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    surface_ = eglCreatePbufferSurface(display_, config_, surfaceAttributes);
    if (surface_ == EGL_NO_SURFACE) {
        LOGE("eglCreatePbufferSurface failed");
        return false;
    }

    if (eglMakeCurrent(display_, surface_, surface_, context_) != EGL_TRUE) {
        LOGE("eglMakeCurrent failed");
        return false;
    }

    LOGI("GLES version: %s", reinterpret_cast<const char*>(glGetString(GL_VERSION)));

    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glClearColor(0.01f, 0.01f, 0.03f, 1.0f);

    return compileProgram();
}

void Renderer::shutdown() {
    if (display_ != EGL_NO_DISPLAY) {
        if (context_ != EGL_NO_CONTEXT) {
            eglMakeCurrent(display_, surface_, surface_, context_);

            for (auto& entry : framebuffers_) {
                glDeleteFramebuffers(1, &entry.second);
            }
            framebuffers_.clear();

            if (depthRenderbuffer_ != 0) {
                glDeleteRenderbuffers(1, &depthRenderbuffer_);
                depthRenderbuffer_ = 0;
            }
            if (program_ != 0) {
                glDeleteProgram(program_);
                program_ = 0;
            }

            eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroyContext(display_, context_);
            context_ = EGL_NO_CONTEXT;
        }

        if (surface_ != EGL_NO_SURFACE) {
            eglDestroySurface(display_, surface_);
            surface_ = EGL_NO_SURFACE;
        }

        eglTerminate(display_);
        display_ = EGL_NO_DISPLAY;
    }
}

GLuint Renderer::compileShader(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    if (shader == 0) {
        return 0;
    }
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE) {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> log(static_cast<size_t>(length > 1 ? length : 1), '\0');
        glGetShaderInfoLog(shader, length, nullptr, log.data());
        LOGE("Shader compile error: %s", log.data());
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool Renderer::compileProgram() {
    const GLuint vertexShader = compileShader(GL_VERTEX_SHADER, kVertexShader);
    const GLuint fragmentShader = compileShader(GL_FRAGMENT_SHADER, kFragmentShader);
    if (vertexShader == 0 || fragmentShader == 0) {
        return false;
    }

    program_ = glCreateProgram();
    glAttachShader(program_, vertexShader);
    glAttachShader(program_, fragmentShader);
    glLinkProgram(program_);

    GLint linked = GL_FALSE;
    glGetProgramiv(program_, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        GLint length = 0;
        glGetProgramiv(program_, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> log(static_cast<size_t>(length > 1 ? length : 1), '\0');
        glGetProgramInfoLog(program_, length, nullptr, log.data());
        LOGE("Program link error: %s", log.data());
        return false;
    }

    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);

    viewProjectionLocation_ = glGetUniformLocation(program_, "uViewProjection");
    pulseLocation_ = glGetUniformLocation(program_, "uPulse");
    alphaLocation_ = glGetUniformLocation(program_, "uAlpha");
    return true;
}

void Renderer::setEyeSize(int32_t width, int32_t height) {
    if (width <= 0 || height <= 0) {
        return;
    }
    if (width == depthWidth_ && height == depthHeight_ && depthRenderbuffer_ != 0) {
        return;
    }

    // Framebuffers reference the depth buffer, so they are rebuilt too.
    for (auto& entry : framebuffers_) {
        glDeleteFramebuffers(1, &entry.second);
    }
    framebuffers_.clear();

    if (depthRenderbuffer_ != 0) {
        glDeleteRenderbuffers(1, &depthRenderbuffer_);
    }

    glGenRenderbuffers(1, &depthRenderbuffer_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthRenderbuffer_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    depthWidth_ = width;
    depthHeight_ = height;
    LOGI("Eye render target is %dx%d", width, height);
}

GLuint Renderer::framebufferFor(GLuint colorTexture) {
    const auto existing = framebuffers_.find(colorTexture);
    if (existing != framebuffers_.end()) {
        return existing->second;
    }

    GLuint framebuffer = 0;
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture, 0);
    if (depthRenderbuffer_ != 0) {
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                                  depthRenderbuffer_);
    }

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        LOGE("Swapchain framebuffer incomplete: 0x%x", status);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    framebuffers_[colorTexture] = framebuffer;
    return framebuffer;
}

void Renderer::uploadMesh(const RoomMeshData& mesh, GpuMesh& target) {
    destroyMesh(target);
    if (mesh.empty()) {
        return;
    }

    glGenVertexArrays(1, &target.vao);
    glBindVertexArray(target.vao);

    glGenBuffers(1, &target.vertexBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, target.vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(float)),
                 mesh.vertices.data(), GL_STATIC_DRAW);

    const GLsizei stride = 6 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                          reinterpret_cast<const void*>(3 * sizeof(float)));

    if (!mesh.triangleIndices.empty()) {
        glGenBuffers(1, &target.triangleIndexBuffer);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, target.triangleIndexBuffer);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(mesh.triangleIndices.size() * sizeof(uint32_t)),
                     mesh.triangleIndices.data(), GL_STATIC_DRAW);
        target.triangleIndexCount = static_cast<GLsizei>(mesh.triangleIndices.size());
    }

    if (!mesh.lineIndices.empty()) {
        glGenBuffers(1, &target.lineIndexBuffer);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, target.lineIndexBuffer);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(mesh.lineIndices.size() * sizeof(uint32_t)),
                     mesh.lineIndices.data(), GL_STATIC_DRAW);
        target.lineIndexCount = static_cast<GLsizei>(mesh.lineIndices.size());
    }

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    LOGI("Uploaded mesh: %u vertices, %d triangles, %d line indices", mesh.vertexCount(),
         target.triangleIndexCount / 3, target.lineIndexCount / 2);
}

void Renderer::destroyMesh(GpuMesh& target) {
    if (target.vao != 0) {
        glDeleteVertexArrays(1, &target.vao);
    }
    if (target.vertexBuffer != 0) {
        glDeleteBuffers(1, &target.vertexBuffer);
    }
    if (target.triangleIndexBuffer != 0) {
        glDeleteBuffers(1, &target.triangleIndexBuffer);
    }
    if (target.lineIndexBuffer != 0) {
        glDeleteBuffers(1, &target.lineIndexBuffer);
    }
    target = GpuMesh{};
}

void Renderer::drawEye(GLuint colorTexture, int32_t width, int32_t height, const GpuMesh& mesh,
                       const float* viewProjection, float timeSeconds) {
    if (display_ == EGL_NO_DISPLAY || context_ == EGL_NO_CONTEXT) {
        return;
    }
    if (eglGetCurrentContext() != context_ &&
        eglMakeCurrent(display_, surface_, surface_, context_) != EGL_TRUE) {
        LOGE("eglMakeCurrent failed in drawEye");
        return;
    }

    setEyeSize(width, height);

    glBindFramebuffer(GL_FRAMEBUFFER, framebufferFor(colorTexture));
    glViewport(0, 0, width, height);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.01f, 0.01f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!mesh.valid() || program_ == 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return;
    }

    // Slow pulse so the neon lines feel alive.
    const float pulse = 0.85f + 0.15f * std::sin(timeSeconds * 1.7f);

    glUseProgram(program_);
    glUniformMatrix4fv(viewProjectionLocation_, 1, GL_FALSE, viewProjection);
    glUniform1f(pulseLocation_, pulse);

    glBindVertexArray(mesh.vao);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);

    // Dim filled surface so the walls read as volumes.
    if (mesh.triangleIndexCount > 0) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.0f, 1.0f);
        glUniform1f(alphaLocation_, 0.18f);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.triangleIndexBuffer);
        glDrawElements(GL_TRIANGLES, mesh.triangleIndexCount, GL_UNSIGNED_INT, nullptr);
        glDisable(GL_POLYGON_OFFSET_FILL);
    }

    // Bright wireframe edges on top.
    if (mesh.lineIndexCount > 0) {
        glUniform1f(alphaLocation_, 1.0f);
        glLineWidth(1.0f);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.lineIndexBuffer);
        glDrawElements(GL_LINES, mesh.lineIndexCount, GL_UNSIGNED_INT, nullptr);
    }

    glDisable(GL_BLEND);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
