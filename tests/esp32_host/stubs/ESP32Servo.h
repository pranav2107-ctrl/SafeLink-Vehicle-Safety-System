#pragma once
#include "arduino_stub.h"
class Servo {
public:
    void setPeriodHertz(int) {}
    void attach(int, int, int) {}
    void write(int angle) { g_servo_angle = angle; }
};
