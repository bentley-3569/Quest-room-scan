package com.example.neonroom;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.util.Log;

/**
 * Launcher entry point.
 *
 * <p>A plain Android activity is used here on purpose: the headset can show the
 * spatial data consent dialog only for a normal activity. Meta's own OpenXR
 * samples use the same two-step structure. When the user answers (granted or
 * denied) this activity starts {@link MainNativeActivity}, which is the real VR
 * activity and runs the native OpenXR code.
 */
public class MainActivity extends Activity {
    private static final String TAG = "NeonRoom";
    private static final String PERMISSION_USE_SCENE = "com.oculus.permission.USE_SCENE";
    private static final int REQUEST_CODE_USE_SCENE = 1;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        try {
            if (checkSelfPermission(PERMISSION_USE_SCENE) != PackageManager.PERMISSION_GRANTED) {
                Log.i(TAG, "Asking for " + PERMISSION_USE_SCENE);
                requestPermissions(new String[] {PERMISSION_USE_SCENE}, REQUEST_CODE_USE_SCENE);
                return;
            }
            Log.i(TAG, "Spatial data permission already granted");
        } catch (RuntimeException exception) {
            // Older runtimes may not know the permission at all. Start anyway;
            // the app then shows the fallback scene instead of stopping.
            Log.w(TAG, "Permission check failed: " + exception);
        }

        startNativeActivity();
    }

    @Override
    public void onRequestPermissionsResult(
            int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode != REQUEST_CODE_USE_SCENE) {
            return;
        }
        final boolean granted =
                grantResults.length > 0 && grantResults[0] == PackageManager.PERMISSION_GRANTED;
        Log.i(TAG, "Spatial data permission granted: " + granted);
        startNativeActivity();
    }

    private void startNativeActivity() {
        startActivity(new Intent(getApplicationContext(), MainNativeActivity.class));
        finish();
    }
}
