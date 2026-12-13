#pragma once

// Thin wrappers around the Android log so the C++ files stay readable.
#include <android/log.h>

#define NEON_LOG_TAG "NeonRoom"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, NEON_LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, NEON_LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, NEON_LOG_TAG, __VA_ARGS__)

// Logs an XrResult that is expected to be XR_SUCCESS.
#define XR_CHECK(result, what)                                                        \
    do {                                                                              \
        const XrResult neon_result_ = (result);                                       \
        if (XR_FAILED(neon_result_)) {                                                \
            LOGE("%s failed: XrResult %d", (what), (int)neon_result_);                \
        }                                                                             \
    } while (0)
