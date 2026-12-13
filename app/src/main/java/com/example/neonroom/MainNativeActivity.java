package com.example.neonroom;

import android.os.Bundle;
import android.util.Log;

/**
 * The VR activity. It extends {@link android.app.NativeActivity}, so Android
 * loads the shared library named by the "android.app.lib_name" meta-data in the
 * manifest (libneon_room.so) and calls android_main() from there.
 */
public class MainNativeActivity extends android.app.NativeActivity {
    private static final String TAG = "NeonRoom";

    @Override
    public void onCreate(Bundle savedInstanceState) {
        Log.i(TAG, "MainNativeActivity.onCreate");
        super.onCreate(savedInstanceState);
    }

    /** Called from native code when the app wants to close itself. */
    public void onNativeFinish() {
        Log.i(TAG, "MainNativeActivity.onNativeFinish");
        finishAndRemoveTask();
    }

    @Override
    public void onDestroy() {
        Log.i(TAG, "MainNativeActivity.onDestroy");
        super.onDestroy();
    }
}
