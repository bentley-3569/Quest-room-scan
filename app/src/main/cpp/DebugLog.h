#pragma once

// In-memory log ring buffer.
//
// Every LOG* line is also kept here, so it can be read without a computer:
// DebugHttpServer publishes this text on http://127.0.0.1:8321, which the
// headset browser can open while the app is running (or stuck).

#include <string>

// Copies every line to this file as well. The file is truncated on the call,
// so it always holds the log of the last run. Pass nullptr to stop.
void DebugLogSetFilePath(const char* path);

void DebugLogAppend(const char* message);
std::string DebugLogSnapshot();
