#pragma once

// OpenGL ES 3 wireframe renderer.
//
// The renderer owns the EGL context that the OpenXR session binds to, the
// shader program and the GPU buffers for one scene mesh. It knows nothing
// about OpenXR frames or about where the geometry came from.

#include <cstdint>
#include <unordered_map>

#include <EGL/egl.h>
#include <EGL/eglext.h>   // EGL_OPENGL_ES3_BIT_KHR
#include <GLES3/gl3.h>

#include "RoomMeshLoader.h"

struct GpuMesh {
    GLuint vao = 0;
    GLuint vertexBuffer = 0;
    GLuint triangleIndexBuffer = 0;
    GLuint lineIndexBuffer = 0;
    GLsizei triangleIndexCount = 0;
    GLsizei lineIndexCount = 0;

    bool valid() const { return vao != 0; }
};

class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Creates the EGL display, config, GLES3 context and the shader program.
    bool initialize();
    void shutdown();

    EGLDisplay eglDisplay() const { return display_; }
    EGLConfig eglConfig() const { return config_; }
    EGLContext eglContext() const { return context_; }

    // Allocates the shared depth buffer for the given eye image size.
    void setEyeSize(int32_t width, int32_t height);

    // Builds GPU buffers for the mesh. Any previous content is replaced.
    void uploadMesh(const RoomMeshData& mesh, GpuMesh& target);
    void destroyMesh(GpuMesh& target);

    // Draws the scene into one swapchain image (colour texture).
    void drawEye(GLuint colorTexture, int32_t width, int32_t height, const GpuMesh& mesh,
                 const float* viewProjection, float timeSeconds);

private:
    bool compileProgram();
    GLuint framebufferFor(GLuint colorTexture);
    static GLuint compileShader(GLenum type, const char* source);

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLConfig config_ = nullptr;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;

    GLuint program_ = 0;
    GLint viewProjectionLocation_ = -1;
    GLint pulseLocation_ = -1;
    GLint alphaLocation_ = -1;

    GLuint depthRenderbuffer_ = 0;
    int32_t depthWidth_ = 0;
    int32_t depthHeight_ = 0;

    std::unordered_map<GLuint, GLuint> framebuffers_;
};
