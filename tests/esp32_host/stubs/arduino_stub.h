// Minimal fake of the Arduino/ESP32 API, just enough to compile and run safelink_esp32.ino on a PC.
#pragma once
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <utility>

#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1

// ---- simulated hardware state (the test reads and writes these) ----
inline unsigned long g_ms = 0;               // millis()
inline int  g_in[64]  = {0};                 // levels the sketch reads with digitalRead
inline int  g_out[64] = {0};                 // levels the sketch writes with digitalWrite
inline int  g_toggles[64] = {0};             // number of changes written to each pin
inline long g_echo_us = 0;                   // what pulseIn returns (0 = no echo)
inline std::string g_serial_in;              // bytes "sent by the PC"
inline bool g_tone_on = false;
inline int  g_tone_freq = 0;
inline std::vector<std::pair<unsigned long,int>> g_tone_log;   // (time, freq or 0 for off)
inline int  g_servo_angle = -1;
inline int  g_blynk_begin = 0;
inline std::vector<std::string> g_blynk_events;

inline unsigned long millis() { return g_ms; }
inline void delay(unsigned long ms) { g_ms += ms; }
inline void delayMicroseconds(unsigned int) {}
inline void pinMode(int, int) {}
inline int  digitalRead(int p) { return g_in[p]; }
inline void digitalWrite(int p, int v) { if (g_out[p] != v) g_toggles[p]++; g_out[p] = v; }
inline void tone(int, int f) { g_tone_on = true; g_tone_freq = f; g_tone_log.push_back({g_ms, f}); }
inline void noTone(int) { g_tone_on = false; g_tone_log.push_back({g_ms, 0}); }
inline long pulseIn(int, int, unsigned long) { return g_echo_us; }

class String {
public:
    std::string s;
    String() {}
    String(const char* c) : s(c) {}
    String& operator=(const char* c) { s = c; return *this; }
    bool operator==(const char* c) const { return s == c; }
    bool operator==(const String& o) const { return s == o.s; }
    bool operator!=(const char* c) const { return s != c; }
    bool operator!=(const String& o) const { return s != o.s; }
    void trim() {
        size_t a = s.find_first_not_of(" \t\r\n");
        size_t b = s.find_last_not_of(" \t\r\n");
        s = (a == std::string::npos) ? "" : s.substr(a, b - a + 1);
    }
};

struct FakeSerial {
    void begin(int) {}
    int available() { return (int)g_serial_in.size(); }
    String readStringUntil(char c) {
        String out;
        size_t i = g_serial_in.find(c);
        if (i == std::string::npos) { out.s = g_serial_in; g_serial_in.clear(); }
        else { out.s = g_serial_in.substr(0, i); g_serial_in.erase(0, i + 1); }
        return out;
    }
    // the sketch's debug prints are ignored here
    template <typename T> void print(const T&) {}
    template <typename T> void println(const T&) {}
};
inline FakeSerial Serial;
