#pragma once

// In-memory log ring buffer.
//
// Every LOG* line is also kept here, so it can be read without a computer:
// DebugHttpServer publishes this text on http://127.0.0.1:8321, which the
// headset browser can open while the app is running (or stuck).

#include <string>

void DebugLogAppend(const char* message);
std::string DebugLogSnapshot();
