package com.example.neonroom;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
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
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;

/**
 * Launcher screen.
 *
 * <p>Shows the log that the native code wrote during the previous run, plus a
 * Start VR button. The log is also served at http://127.0.0.1:8321. The screen
 * stays in the back stack: when the VR activity closes (for example because VR
 * never started), it comes back with the fresh log. No computer, no adb and no
 * universal menu are needed.
 *
 * <p>The whole screen is wrapped in try/catch on purpose: a broken log file must
 * never stop the screen from appearing.
 */
public class MainActivity extends Activity {
    private static final String TAG = "NeonRoom";
    private static final String PERMISSION_USE_SCENE = "com.oculus.permission.USE_SCENE";
    private static final int REQUEST_CODE_USE_SCENE = 1;
    private static final String LOG_FILE = "neon.log";

    private TextView logView;
    private LogServer logServer;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Log.i(TAG, "MainActivity.onCreate");

        try {
            buildUi();
        } catch (RuntimeException exception) {
            Log.e(TAG, "Could not build the screen: " + exception);
            showFallbackScreen(exception);
        }

        try {
            logServer = new LogServer(logFile());
            logServer.start();
        } catch (RuntimeException exception) {
            Log.w(TAG, "Could not start the log server: " + exception);
        }

        requestScenePermissionIfNeeded();
    }

    @Override
    protected void onResume() {
        super.onResume();
        refreshLog();
    }

    @Override
    protected void onDestroy() {
        if (logServer != null) {
            logServer.stop();
        }
        super.onDestroy();
    }

    /** Version text from the build, so the headset shows which build is installed. */
    private String versionName() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception exception) {
            return "";
        }
    }

    /** Log file that the native code also writes to. Never null. */
    private File logFile() {
        File directory = getExternalFilesDir(null);
        if (directory == null) {
            directory = getFilesDir();
        }
        return new File(directory, LOG_FILE);
    }

    private void buildUi() {
        final TextView title = new TextView(this);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 20);
        title.setTextColor(Color.WHITE);
        title.setText("Neon Room " + versionName());

        final TextView hint = new TextView(this);
        hint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        hint.setTextColor(Color.LTGRAY);
        hint.setText("Log of the last run. The same text is at http://127.0.0.1:8321");

        logView = new TextView(this);
        logView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        logView.setTextColor(Color.WHITE);
        logView.setTypeface(Typeface.MONOSPACE);
        logView.setText(readLog());

        final ScrollView scroll = new ScrollView(this);
        scroll.addView(logView);

        final Button start = new Button(this);
        start.setText("Start VR");
        start.setOnClickListener(v -> startNativeActivity());

        final LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(28, 28, 28, 28);
        root.addView(title);
        root.addView(start);
        root.addView(hint);
        root.addView(
                scroll,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        0,
                        1.0f));
        setContentView(root);
    }

    private void showFallbackScreen(RuntimeException exception) {
        final TextView text = new TextView(this);
        text.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        text.setTextColor(Color.WHITE);
        text.setText("Neon Room\n\nScreen error: " + exception);
        setContentView(text);
    }

    private void refreshLog() {
        if (logView == null) {
            return;
        }
        try {
            logView.setText(readLog());
        } catch (RuntimeException exception) {
            Log.w(TAG, "Could not refresh the log: " + exception);
        }
    }

    private String readLog() {
        final File file = logFile();
        if (!file.exists()) {
            return "No log from a previous run yet.\n\n"
                    + "Press Start VR. If VR does not start, the app closes itself after 20 "
                    + "seconds and this screen shows what happened.";
        }

        final StringBuilder text = new StringBuilder();
        try (BufferedReader reader =
                new BufferedReader(new InputStreamReader(new FileInputStream(file), StandardCharsets.UTF_8))) {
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
        return text.toString();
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
