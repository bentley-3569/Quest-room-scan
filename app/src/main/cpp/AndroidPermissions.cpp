#include "AndroidPermissions.h"

#include <jni.h>

#include <android_native_app_glue.h>

#include "Log.h"

namespace {

// Code that Android hands back with the result. The app does not use the
// result: the runtime decides whether scene data is available, and the room
// loader simply retries the query later.
constexpr int kRequestCode = 4101;

const char* const kSpatialPermissions[] = {
    "com.oculus.permission.USE_SCENE",
    "com.oculus.permission.USE_ANCHOR_API",
};

}  // namespace

bool RequestSpatialDataPermission(android_app* app) {
    if (app == nullptr || app->activity == nullptr) {
        LOGW("No activity; cannot ask for the spatial data permission");
        return false;
    }

    JavaVM* vm = app->activity->vm;
    jobject activity = app->activity->clazz;
    if (vm == nullptr || activity == nullptr) {
        LOGW("No JavaVM or activity instance; cannot ask for the permission");
        return false;
    }

    JNIEnv* env = nullptr;
    bool attached = false;
    const jint getEnvResult = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (getEnvResult == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) {
            LOGE("Could not attach the thread for the permission request");
            return false;
        }
        attached = true;
    } else if (getEnvResult != JNI_OK || env == nullptr) {
        LOGE("Could not get a JNIEnv for the permission request");
        return false;
    }

    bool requested = false;
    jclass activityClass = env->GetObjectClass(activity);
    jclass stringClass = env->FindClass("java/lang/String");

    if (activityClass != nullptr && stringClass != nullptr) {
        const jsize count =
            static_cast<jsize>(sizeof(kSpatialPermissions) / sizeof(kSpatialPermissions[0]));
        jobjectArray names = env->NewObjectArray(count, stringClass, nullptr);

        if (names != nullptr) {
            for (jsize i = 0; i < count; ++i) {
                jstring name = env->NewStringUTF(kSpatialPermissions[i]);
                if (name != nullptr) {
                    env->SetObjectArrayElement(names, i, name);
                    env->DeleteLocalRef(name);
                }
            }

            const jmethodID requestPermissions =
                env->GetMethodID(activityClass, "requestPermissions", "([Ljava/lang/String;I)V");
            if (requestPermissions != nullptr) {
                env->CallVoidMethod(activity, requestPermissions, names,
                                    static_cast<jint>(kRequestCode));
                requested = true;
            } else {
                LOGE("Activity.requestPermissions was not found");
            }
            env->DeleteLocalRef(names);
        }
    }

    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
        requested = false;
    }

    if (activityClass != nullptr) {
        env->DeleteLocalRef(activityClass);
    }
    if (stringClass != nullptr) {
        env->DeleteLocalRef(stringClass);
    }
    if (attached) {
        vm->DetachCurrentThread();
    }

    LOGI("Spatial data permission dialog: %s", requested ? "requested" : "not shown");
    return requested;
}
