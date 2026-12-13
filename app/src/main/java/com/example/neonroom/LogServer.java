package com.example.neonroom;

import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;

/**
 * Serves the native log file on http://127.0.0.1:8321.
 *
 * <p>The server lives in the launcher activity, so it keeps answering while the
 * VR activity runs (the launcher stays in the back stack) and after the VR part
 * has closed itself. That makes the log readable in the headset browser with no
 * computer and no adb. It listens on loopback only.
 */
final class LogServer implements Runnable {
    private static final String TAG = "NeonRoom";
    private static final int PORT = 8321;
    private static final int BACKLOG = 4;

    private final File logFile;
    private volatile boolean running = true;
    private ServerSocket serverSocket;

    LogServer(File logFile) {
        this.logFile = logFile;
    }

    void start() {
        final Thread thread = new Thread(this, "NeonLogServer");
        thread.setDaemon(true);
        thread.start();
    }

    @Override
    public void run() {
        try {
            serverSocket = new ServerSocket();
            serverSocket.setReuseAddress(true);
            serverSocket.bind(new InetSocketAddress(InetAddress.getByName("127.0.0.1"), PORT), BACKLOG);
            Log.i(TAG, "Log server on http://127.0.0.1:" + PORT);
        } catch (IOException exception) {
            Log.w(TAG, "Log server could not start: " + exception);
            return;
        }

        while (running) {
            try (Socket client = serverSocket.accept()) {
                // The request line does not matter; the body is always the log.
                client.getInputStream().read(new byte[1024]);

                final byte[] body = readLog().getBytes(StandardCharsets.UTF_8);
                final String header =
                        "HTTP/1.1 200 OK\r\n"
                                + "Content-Type: text/plain; charset=utf-8\r\n"
                                + "Cache-Control: no-store\r\n"
                                + "Connection: close\r\n"
                                + "Content-Length: " + body.length + "\r\n\r\n";

                final OutputStream output = client.getOutputStream();
                output.write(header.getBytes(StandardCharsets.UTF_8));
                output.write(body);
                output.flush();
            } catch (IOException exception) {
                if (running) {
                    Log.w(TAG, "Log server request failed: " + exception);
                }
            }
        }
    }

    void stop() {
        running = false;
        try {
            if (serverSocket != null) {
                serverSocket.close();
            }
        } catch (IOException ignored) {
            // Closing a socket that is already closed is not a problem.
        }
    }

    private String readLog() {
        if (logFile == null || !logFile.exists()) {
            return "No log yet. Press Start VR, then open this address again.\n";
        }

        final StringBuilder text = new StringBuilder();
        try (BufferedReader reader =
                new BufferedReader(new InputStreamReader(new FileInputStream(logFile), StandardCharsets.UTF_8))) {
            String line;
            while ((line = reader.readLine()) != null) {
                text.append(line).append('\n');
            }
        } catch (IOException exception) {
            return "Could not read the log: " + exception + "\n";
        }
        return text.length() == 0 ? "The log is empty.\n" : text.toString();
    }
}
