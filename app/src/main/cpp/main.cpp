// Entry point of the NativeActivity (see android.app.lib_name in the manifest).
// All real work lives in XrApp, Renderer, RoomMeshLoader and Player.

#include <android_native_app_glue.h>

#include <unistd.h>

#include "Log.h"
#include "XrApp.h"

namespace {

struct EngineState {
    XrApp xr;
    bool windowReady = false;
};

void OnAppCommand(android_app* app, int32_t command) {
    auto* engine = static_cast<EngineState*>(app->userData);
    if (engine == nullptr) {
        return;
    }

    switch (command) {
        case APP_CMD_INIT_WINDOW:
            engine->windowReady = true;
            LOGI("Native window ready");
            break;
        case APP_CMD_TERM_WINDOW:
            engine->windowReady = false;
            LOGI("Native window gone");
            break;
        case APP_CMD_GAINED_FOCUS:
            LOGI("Gained focus");
            break;
        case APP_CMD_LOST_FOCUS:
            LOGI("Lost focus");
            break;
        case APP_CMD_PAUSE:
            LOGI("Paused");
            break;
        case APP_CMD_RESUME:
            LOGI("Resumed");
            break;
        case APP_CMD_DESTROY:
            LOGI("Activity destroy requested");
            break;
        default:
            break;
    }
}

}  // namespace

void android_main(android_app* app) {
    EngineState engine;
    app->userData = &engine;
    app->onAppCmd = OnAppCommand;

    // OpenXR renders into swapchain textures, so it does not need the Android
    // window to exist yet. Start early so the session is ready on first focus.
    if (!engine.xr.initialize(app)) {
        LOGE("Could not start the OpenXR application");
        engine.xr.shutdown();
        return;
    }

    while (app->destroyRequested == 0) {
        // Poll Android lifecycle events.
        for (;;) {
            int events = 0;
            android_poll_source* source = nullptr;
            const int timeoutMillis = engine.xr.isRunning() ? 0 : 10;
            const int pollResult =
                ALooper_pollOnce(timeoutMillis, nullptr, &events,
                                 reinterpret_cast<void**>(&source));
            if (pollResult < 0) {
                break;
            }
            if (source != nullptr) {
                source->process(app, source);
            }
            if (app->destroyRequested != 0) {
                break;
            }
        }

        if (app->destroyRequested != 0) {
            break;
        }

        engine.xr.pollEvents();
        if (engine.xr.isRunning()) {
            engine.xr.renderFrame();
        }
    }

    LOGI("Shutting down");
    engine.xr.shutdown();
}
