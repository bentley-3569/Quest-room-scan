// Entry point of the NativeActivity (see android.app.lib_name in the manifest).
// All real work lives in XrApp, Renderer, RoomMeshLoader and Player.
//
// Main loop rules:
//   1. Android lifecycle events are drained on every iteration, non-blocking,
//      even while the OpenXR session is still starting up.
//   2. Nothing in the loop waits for the headset. A frame is submitted only
//      while the headset actually shows the app, so a session that never
//      becomes visible can no longer freeze the main thread (ANR).
//   3. When no frame is due the loop sleeps a little instead of spinning.

#include <android_native_app_glue.h>

#include <chrono>
#include <string>
#include <thread>

#include "DebugHttpServer.h"
#include "Log.h"
#include "XrApp.h"

namespace {

constexpr int kIdleSleepMs = 5;            // pause when there is no frame to submit
constexpr int kHeartbeatSeconds = 5;       // how often to report a stuck start
constexpr int kStartTimeoutSeconds = 20;   // give up if VR never starts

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

// Drains every pending Android lifecycle event without blocking.
// Returns true when at least one event or callback was handled.
bool DrainAndroidEvents(android_app* app) {
    bool handled = false;

    for (;;) {
        int events = 0;
        android_poll_source* source = nullptr;
        // Timeout 0: return at once when the queue is empty.
        const int ident =
            ALooper_pollOnce(0, nullptr, &events, reinterpret_cast<void**>(&source));

        if (ident == ALOOPER_POLL_TIMEOUT || ident == ALOOPER_POLL_ERROR ||
            ident == ALOOPER_POLL_WAKE) {
            break;
        }

        if (source != nullptr) {
            source->process(app, source);
            handled = true;
        } else if (ident == ALOOPER_POLL_CALLBACK) {
            handled = true;
        }

        if (app->destroyRequested != 0) {
            break;
        }
    }

    return handled;
}

}  // namespace

void android_main(android_app* app) {
    EngineState engine;
    app->userData = &engine;
    app->onAppCmd = OnAppCommand;

    // Log to a file first: the launcher activity shows that file on the next
    // run, so a start that hangs can be read without adb or the headset menu.
    if (app->activity != nullptr && app->activity->externalDataPath != nullptr) {
        const std::string logPath =
            std::string(app->activity->externalDataPath) + "/neon.log";
        DebugLogSetFilePath(logPath.c_str());
    }

    // Then start the log server, so even a start that hangs can also be read in
    // the headset browser at http://127.0.0.1:8321.
    DebugHttpServer debugServer;
    debugServer.start(8321);
    LOGI("android_main started");

    // OpenXR renders into swapchain textures, so it does not need the Android
    // window to exist yet.
    if (!engine.xr.initialize(app)) {
        LOGE("Could not start the OpenXR application");
        engine.xr.shutdown();
        debugServer.stop();
        // Never leave the headset with a frozen app: close the activity.
        if (app->activity != nullptr) {
            ANativeActivity_finish(app->activity);
        }
        return;
    }

    const auto startTime = std::chrono::steady_clock::now();
    auto lastHeartbeat = startTime;
    bool startTimedOut = false;

    while (app->destroyRequested == 0) {
        // 1. Android lifecycle first, on every iteration, before any XR work.
        DrainAndroidEvents(app);
        if (app->destroyRequested != 0) {
            break;
        }

        // 2. OpenXR events (session state, scene query results). Non-blocking.
        engine.xr.pollEvents();

        // 3. One stereo frame, only while the headset shows this app.
        bool rendered = false;
        if (engine.xr.shouldRender()) {
            engine.xr.renderFrame();
            rendered = true;
        }

        // 4. No frame due: give the CPU back so the loop never spins.
        if (!rendered) {
            std::this_thread::sleep_for(std::chrono::milliseconds(kIdleSleepMs));
        }

        // 5. Heartbeat, so a start that never finishes is visible in the log.
        const auto now = std::chrono::steady_clock::now();
        if (now - lastHeartbeat > std::chrono::seconds(kHeartbeatSeconds)) {
            lastHeartbeat = now;
            if (!engine.xr.isRunning()) {
                LOGW("Still waiting for the VR session (state: %s)", engine.xr.status());
            }
        }

        // 6. If VR never starts, close the VR activity. The headset then returns
        //    to the launcher activity, which shows the log of this run.
        if (!engine.xr.isRunning() && !startTimedOut &&
            now - startTime > std::chrono::seconds(kStartTimeoutSeconds)) {
            startTimedOut = true;
            LOGE("No VR session after %d s. Closing the VR activity; the log is kept for the "
                 "next start.",
                 kStartTimeoutSeconds);
            if (app->activity != nullptr) {
                ANativeActivity_finish(app->activity);
            }
            break;
        }
    }

    LOGI("Shutting down");
    engine.xr.shutdown();
    debugServer.stop();
}
