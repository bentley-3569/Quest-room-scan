#pragma once

// Asks Android for the runtime permissions this app needs.
//
// The spatial data permission cannot be granted from C++ alone: the headset
// shows its own consent dialog, and only the Java Activity can open it. This
// helper calls Activity.requestPermissions through JNI, so the app works
// without `adb shell pm grant`.

struct android_app;

// Returns true when the permission dialog was requested.
bool RequestSpatialDataPermission(android_app* app);
