#pragma once
#include "arduino_stub.h"
struct FakeBlynk {
    void begin(char*, char*, char*) { g_blynk_begin++; }
    void run() {}
    void logEvent(const char* name, const char*) { g_blynk_events.push_back(name); }
};
inline FakeBlynk Blynk;
