#pragma once

#include <cstdint>
#include <thread>

// Serves the in-memory log on http://127.0.0.1:<port> from its own thread.
//
// This exists so the app can be diagnosed on a headset without a computer and
// without adb: open the address in the headset browser and read the log while
// the app is running. It listens on the loopback address only.
class DebugHttpServer {
public:
    DebugHttpServer() = default;
    ~DebugHttpServer();

    DebugHttpServer(const DebugHttpServer&) = delete;
    DebugHttpServer& operator=(const DebugHttpServer&) = delete;

    bool start(uint16_t port);
    void stop();

private:
    void serve();

    int listenFd_ = -1;
    bool running_ = false;
    std::thread thread_;
};
