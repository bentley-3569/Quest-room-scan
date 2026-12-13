#include "DebugLog.h"

#include <chrono>
#include <cstdio>
#include <deque>
#include <mutex>

namespace {

std::mutex gLogMutex;
std::deque<std::string> gLogLines;
std::string gLogPath;
constexpr size_t kMaxLines = 400;

long long MillisecondsSinceStart() {
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    return duration_cast<milliseconds>(steady_clock::now() - start).count();
}

}  // namespace

void DebugLogSetFilePath(const char* path) {
    std::lock_guard<std::mutex> lock(gLogMutex);
    gLogPath = (path != nullptr) ? path : "";
    if (gLogPath.empty()) {
        return;
    }
    // Start every run with an empty file.
    FILE* file = std::fopen(gLogPath.c_str(), "w");
    if (file != nullptr) {
        std::fclose(file);
    }
}

void DebugLogAppend(const char* message) {
    if (message == nullptr) {
        return;
    }

    const long long millis = MillisecondsSinceStart();
    char stamp[32];
    std::snprintf(stamp, sizeof(stamp), "[%4lld.%03lld] ", millis / 1000, millis % 1000);

    std::lock_guard<std::mutex> lock(gLogMutex);
    gLogLines.emplace_back(std::string(stamp) + message);
    while (gLogLines.size() > kMaxLines) {
        gLogLines.pop_front();
    }

    if (!gLogPath.empty()) {
        FILE* file = std::fopen(gLogPath.c_str(), "a");
        if (file != nullptr) {
            std::fprintf(file, "%s\n", gLogLines.back().c_str());
            std::fclose(file);
        }
    }
}

std::string DebugLogSnapshot() {
    std::lock_guard<std::mutex> lock(gLogMutex);
    std::string out;
    out.reserve(gLogLines.size() * 72);
    for (const std::string& line : gLogLines) {
        out += line;
        out += '\n';
    }
    return out;
}
