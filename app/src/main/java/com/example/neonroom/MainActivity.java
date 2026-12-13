package com.example.neonroom;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.os.Bundle;
import android.util.Log;
import android.util.TypedValue;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.IOException;

/**
 * Launcher screen.
 *
 * <p>It shows the log that the native code wrote during the previous run, and a
 * button that starts the VR activity. The screen stays in the back stack, so
 * when the VR activity closes (for example because VR never started) this
 * screen comes back with the fresh log. That makes the app diagnosable on the
 * headset alone, with no computer, no adb and no universal menu.
 */
public class MainActivity extends Activity {
    private static final String TAG = "NeonRoom";
    private static final String PERMISSION_USE_SCENE = "com.oculus.permission.USE_SCENE";
    private static final int REQUEST_CODE_USE_SCENE = 1;
    private static final String LOG_FILE = "neon.log";

    private TextView logView;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        buildUi();
        requestScenePermissionIfNeeded();
    }

    @Override
    protected void onResume() {
        super.onResume();
        refreshLog();
    }

    private void buildUi() {
        logView = new TextView(this);
        logView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        logView.setTextColor(Color.WHITE);
        logView.setText(readLog());

        ScrollView scroll = new ScrollView(this);
        scroll.addView(logView);

        Button start = new Button(this);
        start.setText("Start VR");
        start.setOnClickListener(v -> startNativeActivity());

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(28, 28, 28, 28);
        root.addView(start);
        root.addView(
                scroll,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        0,
                        1.0f));
        setContentView(root);
    }

    private void refreshLog() {
        if (logView != null) {
            logView.setText(readLog());
        }
    }

    private String readLog() {
        final File file = new File(getExternalFilesDir(null), LOG_FILE);
        if (!file.exists()) {
            return "No log from a previous run yet.\n\n"
                    + "Press Start VR. If VR does not start, the app closes itself after 20 "
                    + "seconds and this screen shows what happened. The same text is also "
                    + "served at http://127.0.0.1:8321 while the app runs.";
        }

        final StringBuilder text = new StringBuilder();
        try (BufferedReader reader = new BufferedReader(new FileReader(file))) {
            String line;
            while ((line = reader.readLine()) != null) {
                text.append(line).append('\n');
            }
        } catch (IOException exception) {
            return "Could not read the log: " + exception;
        }

        if (text.length() == 0) {
            return "The log of the last run is empty.";
        }
        return "Log of the last run:\n\n" + text;
    }

    private void requestScenePermissionIfNeeded() {
        try {
            if (checkSelfPermission(PERMISSION_USE_SCENE) == PackageManager.PERMISSION_GRANTED) {
                Log.i(TAG, "Spatial data permission already granted");
                return;
            }
            Log.i(TAG, "Asking for " + PERMISSION_USE_SCENE);
            requestPermissions(new String[] {PERMISSION_USE_SCENE}, REQUEST_CODE_USE_SCENE);
        } catch (RuntimeException exception) {
            // An older runtime may not know the permission at all. The VR screen
            // then simply shows the fallback scene.
            Log.w(TAG, "Permission check failed: " + exception);
        }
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
    }

    private void startNativeActivity() {
        // No finish(): when VR ends, this screen returns and shows the new log.
        startActivity(new Intent(getApplicationContext(), MainNativeActivity.class));
    }
}
