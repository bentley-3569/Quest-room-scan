#pragma once

// Thin wrappers around the Android log. Every line is also copied into the
// in-memory buffer that DebugHttpServer publishes, so the log can be read on
// the headset with a browser and no computer.

#include <android/log.h>
#include <cstdio>

#include "DebugLog.h"

#define NEON_LOG_TAG "NeonRoom"

#define NEON_LOG(priority, ...)                                          \
    do {                                                                 \
        __android_log_print(priority, NEON_LOG_TAG, __VA_ARGS__);        \
        char neon_log_buffer_[512];                                      \
        std::snprintf(neon_log_buffer_, sizeof(neon_log_buffer_), __VA_ARGS__); \
        DebugLogAppend(neon_log_buffer_);                                \
    } while (0)

#define LOGI(...) NEON_LOG(ANDROID_LOG_INFO, __VA_ARGS__)
#define LOGW(...) NEON_LOG(ANDROID_LOG_WARN, __VA_ARGS__)
#define LOGE(...) NEON_LOG(ANDROID_LOG_ERROR, __VA_ARGS__)

// Logs an XrResult that is expected to be XR_SUCCESS.
#define XR_CHECK(result, what)                                          \
    do {                                                                \
        const XrResult neon_result_ = (result);                         \
        if (XR_FAILED(neon_result_)) {                                  \
            LOGE("%s failed: XrResult %d", (what), (int)neon_result_);  \
        }                                                               \
    } while (0)
