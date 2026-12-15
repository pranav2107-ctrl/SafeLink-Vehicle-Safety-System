// Compiles the real safelink_esp32.ino on a PC (fake Arduino layer in stubs/) and drives it with
// simulated sensors and serial messages. Build/run with tests/run_tests.sh.
#include "arduino_stub.h"

// the Arduino IDE generates these prototypes automatically; plain C++ needs them written out
void readPythonStatus();
void readTouchSensor();
void decideDriverStatus();
void applyDriverBuzzer(String s);
void readUltrasonic();
void applyCollisionOutput(String s);
void pulseBuzzer(unsigned long intervalVal, int freq);
void blinkPart2Led(unsigned long intervalVal);

#include "../../firmware/safelink_esp32/safelink_esp32.ino"

#include <set>

static int errors = 0;
#define CHECK(cond, ...) do { if (!(cond)) { errors++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void run_ms(int ms) { for (int i = 0; i < ms / 50; i++) loop(); }          // one loop() = 50 ms
static void send(const char* msg) { g_serial_in = msg; loop(); }                  // message arrives, one loop reads it
static void set_distance_cm(double cm) { g_echo_us = cm > 0 ? (long)(cm * 2.0 / 0.034) : 0; }

// frequencies used by tone() and number of on/off changes since a log position
static std::set<int> freqs_since(size_t mark) {
    std::set<int> f;
    for (size_t i = mark; i < g_tone_log.size(); i++) if (g_tone_log[i].second) f.insert(g_tone_log[i].second);
    return f;
}
static int tone_events_since(size_t mark) { return (int)(g_tone_log.size() - mark); }

// put the system into a known state: touched, nothing in front, webcam SAFE
static void reset_scene() {
    g_in[TOUCH_PIN] = HIGH; g_in[IMPACT_PIN] = HIGH; g_in[KNOCK_PIN] = LOW;
    set_distance_cm(0);
    send("SAFE\n");
    run_ms(200);
}

static void check_driver(const char* webcam, bool touched, const char* want_status, int want_freq, int pulse_ms) {
    g_in[TOUCH_PIN] = touched ? HIGH : LOW;
    set_distance_cm(0);
    send((std::string(webcam) + "\n").c_str());
    run_ms(5500);                                   // long enough for the 5 s no-touch limit
    size_t mark = g_tone_log.size();
    run_ms(2000);
    CHECK(driverStatus == want_status, "webcam=%s touch=%d: driver status '%s', expected '%s'",
          webcam, touched, driverStatus.s.c_str(), want_status);
    if (want_freq == 0) {
        CHECK(tone_events_since(mark) == 0 || !g_tone_on, "webcam=%s touch=%d: buzzer should be silent", webcam, touched);
    } else {
        std::set<int> f = freqs_since(mark);
        if (pulse_ms == 0) {                         // continuous tone: always on, never switched off, one frequency
            int offs = 0;
            for (size_t i = mark; i < g_tone_log.size(); i++) if (g_tone_log[i].second == 0) offs++;
            CHECK(g_tone_on && f.size() == 1 && *f.begin() == want_freq && offs == 0,
                  "%s: expected a continuous %d Hz tone", want_status, want_freq);
        } else {
            CHECK(f.size() == 1 && *f.begin() == want_freq, "%s: expected only %d Hz", want_status, want_freq);
            int expect_toggles = 2000 / (((pulse_ms + 49) / 50) * 50);     // loop granularity is 50 ms
            CHECK(tone_events_since(mark) >= expect_toggles - 1 && tone_events_since(mark) <= expect_toggles + 1,
                  "%s: %d buzzer changes in 2 s, expected about %d", want_status, tone_events_since(mark), expect_toggles);
        }
    }
}

int main() {
    // ---- setup(): servo parked, Blynk started
    setup();
    CHECK(g_servo_angle == 0, "servo should start at 0, is %d", g_servo_angle);
    CHECK(g_blynk_begin == 1, "Blynk.begin should be called once");

    // ---- driver monitoring: webcam status x touch sensor -> status and buzzer pattern
    //                webcam        touched  expected driver status      Hz     pulse
    check_driver("SAFE",       true,  "SAFE",                 0,    0);
    check_driver("DROWSY",     true,  "DROWSY",               1200, 0);      // continuous
    check_driver("HEAD_DOWN",  true,  "HEAD_DOWN",            1250, 220);
    check_driver("DISTRACTED", true,  "DISTRACTED",           1000, 350);
    check_driver("NO_FACE",    true,  "NO_FACE",              950,  500);
    check_driver("SAFE",       false, "NO_TOUCH",             900,  700);    // after 5 s without touch
    check_driver("DROWSY",     false, "NO_TOUCH_DROWSY",      1400, 160);
    check_driver("HEAD_DOWN",  false, "NO_TOUCH_HEAD_DOWN",   1500, 120);
    check_driver("DISTRACTED", false, "NO_TOUCH_DISTRACTED",  1100, 250);
    check_driver("NO_FACE",    false, "NO_FACE",              950,  500);

    // no touch for less than 5 s with a SAFE webcam is still SAFE
    g_in[TOUCH_PIN] = HIGH; send("SAFE\n"); run_ms(300);
    g_in[TOUCH_PIN] = LOW;  run_ms(3000);
    CHECK(driverStatus == "SAFE", "3 s without touch must still be SAFE, is '%s'", driverStatus.s.c_str());
    run_ms(2500);
    CHECK(driverStatus == "NO_TOUCH", "5.5 s without touch must be NO_TOUCH, is '%s'", driverStatus.s.c_str());
    g_in[TOUCH_PIN] = HIGH; run_ms(100);
    CHECK(driverStatus == "SAFE", "touching again must clear NO_TOUCH");

    // serial parsing: unknown text is ignored, whitespace and CRLF are trimmed
    reset_scene();
    send("GARBAGE\n");        run_ms(100);
    CHECK(webcamStatus == "SAFE", "unknown message must be ignored");
    send("DROWSY\r\n");       run_ms(100);
    CHECK(webcamStatus == "DROWSY", "CRLF message not accepted");
    reset_scene();

    // ---- collision avoidance: ultrasonic + impact sensor -> LED and brake servo
    g_in[TOUCH_PIN] = HIGH; g_in[IMPACT_PIN] = HIGH;
    set_distance_cm(60);  run_ms(500);
    CHECK(collisionStatus == "SAFE" && g_servo_angle == 0 && g_out[PART2_LED] == LOW, "60 cm should be SAFE (servo %d)", g_servo_angle);

    set_distance_cm(25);  run_ms(300);
    int t0 = g_toggles[PART2_LED]; run_ms(3000);
    CHECK(collisionStatus == "OBSTACLE_WARNING" && g_servo_angle == 45, "25 cm: '%s' servo %d", collisionStatus.s.c_str(), g_servo_angle);
    CHECK(g_toggles[PART2_LED] - t0 >= 5 && g_toggles[PART2_LED] - t0 <= 7, "25 cm: %d LED changes in 3 s (500 ms blink)", g_toggles[PART2_LED] - t0);

    set_distance_cm(10);  run_ms(300);
    t0 = g_toggles[PART2_LED]; run_ms(3000);
    CHECK(collisionStatus == "OBSTACLE_DANGER" && g_servo_angle == 90, "10 cm: '%s' servo %d", collisionStatus.s.c_str(), g_servo_angle);
    CHECK(g_toggles[PART2_LED] - t0 >= 12 && g_toggles[PART2_LED] - t0 <= 16, "10 cm: %d LED changes in 3 s (200 ms blink)", g_toggles[PART2_LED] - t0);

    set_distance_cm(0);   run_ms(500);                       // no echo is treated as SAFE
    CHECK(collisionStatus == "SAFE" && g_servo_angle == 0, "no echo should be SAFE and release the brake");

    set_distance_cm(60);  g_in[IMPACT_PIN] = LOW; run_ms(500);   // impact sensor is active low and wins over distance
    CHECK(collisionStatus == "IMPACT" && g_servo_angle == 90 && g_out[PART2_LED] == HIGH, "impact: '%s' servo %d led %d",
          collisionStatus.s.c_str(), g_servo_angle, g_out[PART2_LED]);
    g_in[IMPACT_PIN] = HIGH; run_ms(500);
    CHECK(collisionStatus == "SAFE" && g_servo_angle == 0, "after the impact clears the system must return to SAFE");

    // ---- crash alert from the knock sensor: one Blynk event per 5 s cooldown
    g_blynk_events.clear();
    g_in[KNOCK_PIN] = LOW;  run_ms(1000);
    CHECK(g_blynk_events.empty(), "no event without a knock");
    g_in[KNOCK_PIN] = HIGH; run_ms(1000);
    CHECK(g_blynk_events.size() == 1 && g_blynk_events[0] == "crash_alert", "first knock must raise exactly one crash_alert (%zu)", g_blynk_events.size());
    run_ms(3000);
    CHECK(g_blynk_events.size() == 1, "knock held inside the 5 s cooldown must not repeat (%zu)", g_blynk_events.size());
    run_ms(2500);
    CHECK(g_blynk_events.size() == 2, "after the cooldown a second alert is expected (%zu)", g_blynk_events.size());

    if (errors == 0) printf("test_esp32_logic: PASS (driver status + buzzer patterns, collision outputs, crash alert, serial parsing)\n");
    else             printf("test_esp32_logic: FAIL (%d errors)\n", errors);
    return errors ? 1 : 0;
}
