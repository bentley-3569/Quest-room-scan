#include "XrApp.h"

#include <algorithm>
#include <chrono>
#include <cstring>

#include "AndroidPermissions.h"
#include "Log.h"
#include "Math3D.h"

namespace {

// How long to wait before asking the runtime for the room again, in case the
// user has not answered the spatial data permission dialog yet.
constexpr XrTime kPermissionRetryDelayNs = 10LL * 1000 * 1000 * 1000;

bool HasExtension(const std::vector<XrExtensionProperties>& available, const char* name) {
    for (const auto& extension : available) {
        if (std::strcmp(extension.extensionName, name) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool XrApp::initialize(android_app* app) {
    if (app == nullptr || app->activity == nullptr) {
        LOGE("android_app or activity is null");
        return false;
    }
    app_ = app;

    // Each step logs before it runs, so the debug log shows exactly where a
    // start stops.
    LOGI("Step 1/7: creating the OpenGL ES 3 context");
    if (!renderer_.initialize()) {
        LOGE("Renderer initialisation failed");
        return false;
    }

    LOGI("Step 2/7: creating the OpenXR instance");
    if (!createInstance()) {
        return false;
    }

    // Ask the headset for the spatial data permission. MainActivity already did
    // this, so the call normally returns at once; it stays as a safety net.
    RequestSpatialDataPermission(app_);

    LOGI("Step 3/7: querying the headset");
    if (!createSystem()) {
        return false;
    }

    LOGI("Step 4/7: creating the OpenXR session");
    if (!createSession()) {
        return false;
    }

    LOGI("Step 5/7: creating the reference space");
    if (!createReferenceSpace()) {
        return false;
    }

    LOGI("Step 6/7: creating the eye swapchains");
    if (!createSwapchains()) {
        return false;
    }

    LOGI("Step 7/7: preparing the room loader and the controllers");
    roomMesh_.initialize(instance_, session_, roomMeshExtension_, triangleMeshExtension_,
                         sceneQueryExtension_);

    // Input is optional: the scene still renders without controllers.
    if (!player_.initialize(instance_, session_, referenceSpace_)) {
        LOGW("Controller input unavailable; continuing without it.");
    }

    sceneMeshDirty_ = true;
    LOGI("OpenXR application initialised");
    return true;
}

void XrApp::shutdown() {
    // Order matters: destroy GL objects while the context is current, then the
    // session objects, then the instance, then the EGL context.
    if (session_ != XR_NULL_HANDLE) {
        roomMesh_.shutdown();
        player_.shutdown();

        if (sessionRunning_) {
            xrEndSession(session_);
            sessionRunning_ = false;
        }

        renderer_.destroyMesh(sceneMesh_);
        destroySwapchains();

        if (referenceSpace_ != XR_NULL_HANDLE) {
            xrDestroySpace(referenceSpace_);
            referenceSpace_ = XR_NULL_HANDLE;
        }

        xrDestroySession(session_);
        session_ = XR_NULL_HANDLE;
    }

    if (instance_ != XR_NULL_HANDLE) {
        xrDestroyInstance(instance_);
        instance_ = XR_NULL_HANDLE;
    }

    renderer_.shutdown();
}

bool XrApp::shouldRender() const {
    if (!sessionRunning_ || session_ == XR_NULL_HANDLE) {
        return false;
    }
    // xrWaitFrame blocks until the compositor asks for a frame. While the app is
    // only synchronized (not yet visible) or hidden behind the system UI, that
    // call can wait for a long time, which is exactly what makes Android report
    // "App isn't responding". So only draw while the headset shows us.
    return sessionState_ == XR_SESSION_STATE_VISIBLE ||
           sessionState_ == XR_SESSION_STATE_FOCUSED;
}

const char* XrApp::status() const {
    switch (sessionState_) {
        case XR_SESSION_STATE_IDLE:
            return "idle";
        case XR_SESSION_STATE_READY:
            return "ready";
        case XR_SESSION_STATE_SYNCHRONIZED:
            return "synchronized, not visible yet";
        case XR_SESSION_STATE_VISIBLE:
            return "visible";
        case XR_SESSION_STATE_FOCUSED:
            return "focused";
        case XR_SESSION_STATE_STOPPING:
            return "stopping";
        case XR_SESSION_STATE_EXITING:
            return "exiting";
        case XR_SESSION_STATE_LOSS_PENDING:
            return "loss pending";
        default:
            return "unknown";
    }
}

bool XrApp::createInstance() {
    uint32_t extensionCount = 0;
    if (XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr, 0, &extensionCount, nullptr))) {
        return false;
    }
    std::vector<XrExtensionProperties> available(extensionCount, {XR_TYPE_EXTENSION_PROPERTIES});
    if (XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr, extensionCount, &extensionCount,
                                                        available.data()))) {
        return false;
    }

    enabledExtensionNames_.clear();

    // Required.
    const char* const requiredExtensions[] = {
        XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME,
        XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,
    };
    for (const char* name : requiredExtensions) {
        if (!HasExtension(available, name)) {
            LOGE("Required OpenXR extension missing: %s", name);
            return false;
        }
        enabledExtensionNames_.emplace_back(name);
    }
    LOGI("Runtime offers %u instance extensions", extensionCount);

    // Optional scene understanding extensions. Each one is enabled only when the
    // runtime offers it, so the app still runs on older system software.
    struct OptionalExtension {
        const char* name;
        bool* present;
    };
    const OptionalExtension optionalExtensions[] = {
        {XR_FB_SPATIAL_ENTITY_EXTENSION_NAME, &spatialEntityExtension_},
        {XR_FB_SPATIAL_ENTITY_QUERY_EXTENSION_NAME, &sceneQueryExtension_},
        {XR_FB_SCENE_EXTENSION_NAME, &sceneExtension_},
        {XR_META_SPATIAL_ENTITY_MESH_EXTENSION_NAME, &triangleMeshExtension_},
        {XR_META_SPATIAL_ENTITY_ROOM_MESH_EXTENSION_NAME, &roomMeshExtension_},
    };
    for (const auto& optional : optionalExtensions) {
        *optional.present = HasExtension(available, optional.name);
        if (*optional.present) {
            enabledExtensionNames_.emplace_back(optional.name);
            LOGI("Scene extension enabled: %s", optional.name);
        } else {
            LOGW("Scene extension not available: %s", optional.name);
        }
    }

    enabledExtensionPointers_.clear();
    for (const std::string& name : enabledExtensionNames_) {
        enabledExtensionPointers_.push_back(name.c_str());
    }

    XrInstanceCreateInfoAndroidKHR androidInfo{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    androidInfo.applicationVM = app_->activity->vm;
    androidInfo.applicationActivity = app_->activity->clazz;

    XrInstanceCreateInfo createInfo{XR_TYPE_INSTANCE_CREATE_INFO};
    createInfo.next = &androidInfo;
    std::strncpy(createInfo.applicationInfo.applicationName, "NeonRoom",
                 XR_MAX_APPLICATION_NAME_SIZE - 1);
    createInfo.applicationInfo.applicationVersion = 1;
    std::strncpy(createInfo.applicationInfo.engineName, "NeonRoom",
                 XR_MAX_ENGINE_NAME_SIZE - 1);
    createInfo.applicationInfo.engineVersion = 1;
    createInfo.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    createInfo.enabledExtensionCount = static_cast<uint32_t>(enabledExtensionPointers_.size());
    createInfo.enabledExtensionNames = enabledExtensionPointers_.data();

    const XrResult result = xrCreateInstance(&createInfo, &instance_);
    if (XR_FAILED(result)) {
        LOGE("xrCreateInstance failed: %d", static_cast<int>(result));
        return false;
    }

    XrInstanceProperties properties{XR_TYPE_INSTANCE_PROPERTIES};
    if (XR_SUCCEEDED(xrGetInstanceProperties(instance_, &properties))) {
        LOGI("OpenXR runtime: %s %u.%u.%u", properties.runtimeName,
             XR_VERSION_MAJOR(properties.runtimeVersion),
             XR_VERSION_MINOR(properties.runtimeVersion),
             XR_VERSION_PATCH(properties.runtimeVersion));
    }
    return true;
}

bool XrApp::createSystem() {
    XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
    systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    const XrResult result = xrGetSystem(instance_, &systemInfo, &systemId_);
    if (XR_FAILED(result)) {
        LOGE("xrGetSystem failed: %d (is a headset connected?)", static_cast<int>(result));
        return false;
    }

    PFN_xrGetOpenGLESGraphicsRequirementsKHR getGraphicsRequirements = nullptr;
    if (XR_FAILED(xrGetInstanceProcAddr(
            instance_, "xrGetOpenGLESGraphicsRequirementsKHR",
            reinterpret_cast<PFN_xrVoidFunction*>(&getGraphicsRequirements))) ||
        getGraphicsRequirements == nullptr) {
        LOGE("xrGetOpenGLESGraphicsRequirementsKHR not available");
        return false;
    }

    XrGraphicsRequirementsOpenGLESKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
    if (XR_FAILED(getGraphicsRequirements(instance_, systemId_, &requirements))) {
        LOGE("Could not query the OpenGL ES graphics requirements");
        return false;
    }
    LOGI("OpenGL ES requirements: %u.%u - %u.%u",
         XR_VERSION_MAJOR(requirements.minApiVersionSupported),
         XR_VERSION_MINOR(requirements.minApiVersionSupported),
         XR_VERSION_MAJOR(requirements.maxApiVersionSupported),
         XR_VERSION_MINOR(requirements.maxApiVersionSupported));
    return true;
}

bool XrApp::createSession() {
    XrGraphicsBindingOpenGLESAndroidKHR binding{
        XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
    binding.display = renderer_.eglDisplay();
    binding.config = renderer_.eglConfig();
    binding.context = renderer_.eglContext();

    XrSessionCreateInfo createInfo{XR_TYPE_SESSION_CREATE_INFO};
    createInfo.next = &binding;
    createInfo.systemId = systemId_;

    const XrResult result = xrCreateSession(instance_, &createInfo, &session_);
    if (XR_FAILED(result)) {
        LOGE("xrCreateSession failed: %d", static_cast<int>(result));
        return false;
    }
    return true;
}

bool XrApp::createReferenceSpace() {
    XrReferenceSpaceCreateInfo createInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    createInfo.poseInReferenceSpace = XrPoseIdentity();

    // STAGE puts the origin on the floor; fall back to LOCAL if the headset has
    // no room scale boundary set up yet.
    createInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE;
    XrResult result = xrCreateReferenceSpace(session_, &createInfo, &referenceSpace_);
    if (XR_FAILED(result)) {
        LOGW("STAGE reference space failed (%d); trying LOCAL", static_cast<int>(result));
        createInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        result = xrCreateReferenceSpace(session_, &createInfo, &referenceSpace_);
        if (XR_FAILED(result)) {
            LOGE("xrCreateReferenceSpace failed: %d", static_cast<int>(result));
            return false;
        }
        LOGI("Using LOCAL reference space");
        return true;
    }
    LOGI("Using STAGE reference space");
    return true;
}

bool XrApp::createSwapchains() {
    uint32_t viewCount = 0;
    if (XR_FAILED(xrEnumerateViewConfigurationViews(
            instance_, systemId_, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &viewCount,
            nullptr)) ||
        viewCount == 0) {
        LOGE("No view configuration views reported");
        return false;
    }

    viewCount_ = std::min(viewCount, 2u);
    viewConfigs_.assign(viewCount_, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    if (XR_FAILED(xrEnumerateViewConfigurationViews(
            instance_, systemId_, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, viewCount_,
            &viewCount, viewConfigs_.data()))) {
        LOGE("xrEnumerateViewConfigurationViews failed");
        return false;
    }
    viewCount_ = std::min(viewCount, 2u);

    uint32_t formatCount = 0;
    if (XR_FAILED(xrEnumerateSwapchainFormats(session_, 0, &formatCount, nullptr)) ||
        formatCount == 0) {
        LOGE("No swapchain formats reported");
        return false;
    }
    std::vector<int64_t> formats(formatCount);
    if (XR_FAILED(xrEnumerateSwapchainFormats(session_, formatCount, &formatCount,
                                              formats.data()))) {
        LOGE("xrEnumerateSwapchainFormats failed");
        return false;
    }

    auto pickFormat = [&formats](std::initializer_list<int64_t> preferred,
                                 int64_t lastResort) {
        for (const int64_t candidate : preferred) {
            if (std::find(formats.begin(), formats.end(), candidate) != formats.end()) {
                return candidate;
            }
        }
        return formats.empty() ? lastResort : formats.front();
    };

    colorFormat_ = pickFormat({GL_SRGB8_ALPHA8, GL_RGBA8}, GL_RGBA8);
    depthFormat_ = pickFormat({GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT16},
                              GL_DEPTH_COMPONENT16);
    LOGI("Swapchain formats: colour 0x%llx, depth 0x%llx", (long long)colorFormat_,
         (long long)depthFormat_);

    for (uint32_t eye = 0; eye < viewCount_; ++eye) {
        Swapchain& swapchain = eyes_[eye];
        swapchain.width = static_cast<int32_t>(viewConfigs_[eye].recommendedImageRectWidth);
        swapchain.height = static_cast<int32_t>(viewConfigs_[eye].recommendedImageRectHeight);

        XrSwapchainCreateInfo createInfo{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        createInfo.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        createInfo.format = colorFormat_;
        // No multisampling for now: swapchain MSAA needs a resolve step.
        createInfo.sampleCount = 1;
        createInfo.width = swapchain.width;
        createInfo.height = swapchain.height;
        createInfo.faceCount = 1;
        createInfo.arraySize = 1;
        createInfo.mipCount = 1;

        const XrResult result = xrCreateSwapchain(session_, &createInfo, &swapchain.handle);
        if (XR_FAILED(result)) {
            LOGE("xrCreateSwapchain (eye %u) failed: %d", eye, static_cast<int>(result));
            return false;
        }

        uint32_t imageCount = 0;
        if (XR_FAILED(xrEnumerateSwapchainImages(swapchain.handle, 0, &imageCount, nullptr)) ||
            imageCount == 0) {
            LOGE("Swapchain has no images");
            return false;
        }
        std::vector<XrSwapchainImageOpenGLESKHR> images(imageCount);
        for (auto& image : images) {
            image.type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR;
            image.next = nullptr;
            image.image = 0;
        }
        if (XR_FAILED(xrEnumerateSwapchainImages(
                swapchain.handle, imageCount, &imageCount,
                reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data())))) {
            LOGE("xrEnumerateSwapchainImages failed");
            return false;
        }

        swapchain.textures.clear();
        for (const auto& image : images) {
            swapchain.textures.push_back(static_cast<GLuint>(image.image));
        }
        LOGI("Eye %u swapchain: %dx%d, %u images", eye, swapchain.width, swapchain.height,
             imageCount);
    }
    return true;
}

void XrApp::destroySwapchains() {
    for (Swapchain& swapchain : eyes_) {
        if (swapchain.handle != XR_NULL_HANDLE) {
            xrDestroySwapchain(swapchain.handle);
            swapchain.handle = XR_NULL_HANDLE;
        }
        swapchain.textures.clear();
    }
}

void XrApp::pollEvents() {
    for (;;) {
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        const XrResult result = xrPollEvent(instance_, &event);
        if (result == XR_EVENT_UNAVAILABLE) {
            break;
        }
        if (XR_FAILED(result)) {
            LOGE("xrPollEvent failed: %d", static_cast<int>(result));
            break;
        }

        switch (event.type) {
            case XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED:
                handleSessionStateChanged(
                    *reinterpret_cast<const XrEventDataSessionStateChanged*>(&event));
                break;

            case XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING:
                LOGE("OpenXR instance loss pending; exiting");
                app_->destroyRequested = 1;
                break;

            case XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED:
                LOGI("Interaction profile changed");
                break;

            case XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING:
                LOGI("Reference space change pending (recentring)");
                break;

            case XR_TYPE_EVENT_DATA_SPACE_QUERY_RESULTS_AVAILABLE_FB:
            case XR_TYPE_EVENT_DATA_SPACE_SET_STATUS_COMPLETE_FB:
                if (roomMesh_.handleEvent(event, referenceSpace_, lastDisplayTime_)) {
                    LOGI("Room mesh updated: %s", roomMesh_.status());
                }
                break;

            default:
                break;
        }
    }
}

void XrApp::handleSessionStateChanged(const XrEventDataSessionStateChanged& stateChanged) {
    sessionState_ = stateChanged.state;
    LOGI("Session state: %s", status());

    switch (stateChanged.state) {
        case XR_SESSION_STATE_READY: {
            if (session_ == XR_NULL_HANDLE || sessionRunning_) {
                break;
            }
            XrSessionBeginInfo beginInfo{XR_TYPE_SESSION_BEGIN_INFO};
            beginInfo.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            const XrResult result = xrBeginSession(session_, &beginInfo);
            if (XR_FAILED(result)) {
                LOGE("xrBeginSession failed: %d", static_cast<int>(result));
                app_->destroyRequested = 1;
                break;
            }
            sessionRunning_ = true;
            LOGI("Session running");
            break;
        }

        case XR_SESSION_STATE_STOPPING: {
            if (sessionRunning_) {
                sessionRunning_ = false;
                xrEndSession(session_);
                LOGI("Session stopped");
            }
            break;
        }

        case XR_SESSION_STATE_EXITING:
        case XR_SESSION_STATE_LOSS_PENDING:
            app_->destroyRequested = 1;
            break;

        default:
            break;
    }
}

void XrApp::updateSceneMesh(XrTime displayTime) {
    if (!sessionRunning_) {
        return;
    }

    // One query per session; the loader keeps listening for the answer. If the
    // headset refused the query because the spatial data permission was not
    // granted yet, retry a few times: the consent dialog can stay on screen.
    if (!roomQueryRequested_) {
        roomQueryRequested_ = true;
        roomMesh_.requestRoomMesh(referenceSpace_, displayTime);
    } else if (roomMesh_.permissionFailed() && permissionRetriesLeft_ > 0 &&
               displayTime >= nextPermissionRetryTime_) {
        --permissionRetriesLeft_;
        nextPermissionRetryTime_ = displayTime + kPermissionRetryDelayNs;
        roomMesh_.prepareRetry();
        roomQueryRequested_ = false;
        LOGI("Retrying the room query after the permission dialog (%d tries left)",
             permissionRetriesLeft_);
    }

    if (!usingFallback_ || !sceneMeshDirty_) {
        return;
    }

    if (usingFallback_ && roomMesh_.hasRoomMesh()) {
        usingFallback_ = false;
        LOGI("Room scan found: replacing the fallback scene");
    }

    if (!roomMesh_.hasRoomMesh()) {
        // Still waiting for a scan: glowing grid floor plus a wireframe cube.
        const RoomMeshData fallback = BuildFallbackRoomMesh();
        renderer_.uploadMesh(fallback, sceneMesh_);
    } else {
        renderer_.uploadMesh(roomMesh_.mesh(), sceneMesh_);
    }
    sceneMeshDirty_ = false;
}

void XrApp::renderFrame() {
    // Double guard: even if the loop asks for a frame, skip it when the headset
    // is not presenting this app. xrWaitFrame would block in that case.
    if (!shouldRender()) {
        return;
    }

    const auto frameStart = std::chrono::steady_clock::now();

    static int frameCount = 0;
    ++frameCount;
    if (frameCount == 1 || frameCount % 120 == 0) {
        LOGI("Frame %d, session %s", frameCount, status());
    }

    XrFrameWaitInfo waitInfo{XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState frameState{XR_TYPE_FRAME_STATE};
    const XrResult waitResult = xrWaitFrame(session_, &waitInfo, &frameState);
    if (XR_FAILED(waitResult)) {
        LOGE("xrWaitFrame failed: %d", static_cast<int>(waitResult));
        return;
    }

    XrFrameBeginInfo beginInfo{XR_TYPE_FRAME_BEGIN_INFO};
    if (XR_FAILED(xrBeginFrame(session_, &beginInfo))) {
        return;
    }

    lastDisplayTime_ = frameState.predictedDisplayTime;

    std::vector<XrCompositionLayerProjectionView> projectionViews(viewCount_);
    XrCompositionLayerProjection projectionLayer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    const XrCompositionLayerBaseHeader* layers[1] = {
        reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projectionLayer)};
    bool submitted = false;

    if (frameState.shouldRender == XR_TRUE && viewCount_ > 0) {
        std::vector<XrView> views(viewCount_, {XR_TYPE_VIEW});
        XrViewLocateInfo locateInfo{XR_TYPE_VIEW_LOCATE_INFO};
        locateInfo.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        locateInfo.displayTime = frameState.predictedDisplayTime;
        locateInfo.space = referenceSpace_;

        XrViewState viewState{XR_TYPE_VIEW_STATE};
        uint32_t locatedCount = 0;
        const XrResult locateResult =
            xrLocateViews(session_, &locateInfo, &viewState, viewCount_, &locatedCount,
                          views.data());

        const bool posesValid =
            XR_SUCCEEDED(locateResult) && locatedCount == viewCount_ &&
            (viewState.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) != 0 &&
            (viewState.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT) != 0;

        if (posesValid) {
            player_.setHeadPose(views[0].pose);
            player_.sync(frameState.predictedDisplayTime);
            updateSceneMesh(frameState.predictedDisplayTime);

            const float timeSeconds =
                static_cast<float>(frameState.predictedDisplayTime) * 1e-9f;

            for (uint32_t eye = 0; eye < viewCount_; ++eye) {
                Swapchain& swapchain = eyes_[eye];
                if (swapchain.handle == XR_NULL_HANDLE || swapchain.textures.empty()) {
                    continue;
                }

                XrSwapchainImageAcquireInfo acquireInfo{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
                uint32_t imageIndex = 0;
                if (XR_FAILED(xrAcquireSwapchainImage(swapchain.handle, &acquireInfo,
                                                      &imageIndex))) {
                    continue;
                }

                XrSwapchainImageWaitInfo imageWaitInfo{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
                imageWaitInfo.timeout = XR_INFINITE_DURATION;
                if (XR_FAILED(xrWaitSwapchainImage(swapchain.handle, &imageWaitInfo))) {
                    XrSwapchainImageReleaseInfo releaseInfo{
                        XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
                    xrReleaseSwapchainImage(swapchain.handle, &releaseInfo);
                    continue;
                }

                const Mat4 view = Mat4ViewFromPose(views[eye].pose);
                const Mat4 projection = Mat4Perspective(views[eye].fov, 0.05f, 100.0f);
                const Mat4 viewProjection = Mat4Multiply(projection, view);

                renderer_.drawEye(swapchain.textures[imageIndex], swapchain.width,
                                  swapchain.height, sceneMesh_, viewProjection.m, timeSeconds);

                XrSwapchainImageReleaseInfo releaseInfo{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
                xrReleaseSwapchainImage(swapchain.handle, &releaseInfo);

                XrCompositionLayerProjectionView& projectionView = projectionViews[eye];
                projectionView = XrCompositionLayerProjectionView{
                    XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
                projectionView.pose = views[eye].pose;
                projectionView.fov = views[eye].fov;
                projectionView.subImage.swapchain = swapchain.handle;
                projectionView.subImage.imageRect.offset.x = 0;
                projectionView.subImage.imageRect.offset.y = 0;
                projectionView.subImage.imageRect.extent.width = swapchain.width;
                projectionView.subImage.imageRect.extent.height = swapchain.height;
                projectionView.subImage.imageArrayIndex = 0;
            }

            projectionLayer.space = referenceSpace_;
            projectionLayer.viewCount = viewCount_;
            projectionLayer.views = projectionViews.data();
            submitted = true;
        }
    }

    XrFrameEndInfo endInfo{XR_TYPE_FRAME_END_INFO};
    endInfo.displayTime = frameState.predictedDisplayTime;
    endInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    endInfo.layerCount = submitted ? 1 : 0;
    endInfo.layers = submitted ? layers : nullptr;
    xrEndFrame(session_, &endInfo);

    // A single slow frame is normal. A frame that takes seconds means the
    // compositor is not answering, and the log should say so.
    const auto frameMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::steady_clock::now() - frameStart)
                                       .count();
    if (frameMilliseconds > 1000) {
        LOGW("Slow frame: %lld ms", static_cast<long long>(frameMilliseconds));
    }
}
