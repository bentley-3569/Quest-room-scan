#include "DebugHttpServer.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "DebugLog.h"
#include "Log.h"

DebugHttpServer::~DebugHttpServer() {
    stop();
}

bool DebugHttpServer::start(uint16_t port) {
    if (running_) {
        return true;
    }

    listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd_ < 0) {
        LOGE("Debug server: socket() failed (%s)", std::strerror(errno));
        return false;
    }

    int reuse = 1;
    ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // 127.0.0.1 only

    if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        LOGE("Debug server: bind() failed (%s)", std::strerror(errno));
        ::close(listenFd_);
        listenFd_ = -1;
        return false;
    }

    if (::listen(listenFd_, 4) < 0) {
        LOGE("Debug server: listen() failed (%s)", std::strerror(errno));
        ::close(listenFd_);
        listenFd_ = -1;
        return false;
    }

    running_ = true;
    thread_ = std::thread(&DebugHttpServer::serve, this);
    LOGI("Debug log ready at http://127.0.0.1:%u", static_cast<unsigned>(port));
    return true;
}

void DebugHttpServer::serve() {
    while (running_) {
        const int client = ::accept(listenFd_, nullptr, nullptr);
        if (client < 0) {
            if (!running_) {
                break;
            }
            continue;
        }

        // One short read is enough: only the request line matters.
        char request[1024];
        ::recv(client, request, sizeof(request) - 1, 0);

        const std::string body = DebugLogSnapshot();
        char header[256];
        const int headerLength = std::snprintf(
            header, sizeof(header),
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: text/plain; charset=utf-8\r\n"
            "Cache-Control: no-store\r\n"
            "Connection: close\r\n"
            "Content-Length: %zu\r\n\r\n",
            body.size());

        ::send(client, header, static_cast<size_t>(headerLength), MSG_NOSIGNAL);
        if (!body.empty()) {
            ::send(client, body.data(), body.size(), MSG_NOSIGNAL);
        }
        ::close(client);
    }
}

void DebugHttpServer::stop() {
    if (!running_) {
        return;
    }
    running_ = false;

    if (listenFd_ >= 0) {
        ::shutdown(listenFd_, SHUT_RDWR);
        ::close(listenFd_);
        listenFd_ = -1;
    }
    if (thread_.joinable()) {
        thread_.join();
    }
}
