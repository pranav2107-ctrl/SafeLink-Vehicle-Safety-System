#include <ESP32Servo.h>

// Wi-Fi and Blynk credentials live in secrets.h (not committed to git).
// Copy secrets.h.example to secrets.h and fill it in.
// The BLYNK_TEMPLATE_* defines must come BEFORE the Blynk header.
#include "secrets.h"

#define BLYNK_PRINT Serial
#include <WiFi.h>
#include <BlynkSimpleEsp32.h>

char auth[] = BLYNK_AUTH_TOKEN;
char ssid[] = WIFI_SSID;
char pass[] = WIFI_PASSWORD;

// ==========================
// KNOCK SENSOR
// ==========================
#define KNOCK_PIN 35
int knockState = 0;
unsigned long lastCrashTime = 0;
const unsigned long crashCooldown = 5000;
// ==========================
// PART 1 PINS
// ==========================
#define BUZZER_PIN 25
#define TOUCH_PIN 33

// ==========================
// PART 2 PINS
// ==========================
#define TRIG_PIN 5
#define ECHO_PIN 18
#define IMPACT_PIN 19
#define PART2_LED 4
#define SERVO_PIN 12

Servo brakeServo;

// ==========================
// PART 1 VARIABLES
// ==========================
String webcamStatus = "SAFE";   // from Python
String driverStatus = "SAFE";   // final logic after touch check

bool isTouched = false;
unsigned long noTouchStart = 0;
unsigned long buzzerMillis = 0;
bool buzzerState = false;

const unsigned long NO_TOUCH_LIMIT = 5000;

// ==========================
// PART 2 VARIABLES
// ==========================
unsigned long currentMillis = 0;
unsigned long ledMillis = 0;
bool ledState = false;

long duration = 0;
float distance = -1;
bool impactDetected = false;

String collisionStatus = "SAFE";
String prevCollisionStatus = "";

// ==========================
// SETUP
// ==========================
void setup() {
  Serial.begin(115200);

  // ----- PART 1 -----
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(TOUCH_PIN, INPUT);
  noTone(BUZZER_PIN);
  digitalWrite(BUZZER_PIN, LOW);

  // ----- PART 2 -----
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(IMPACT_PIN, INPUT);
  pinMode(PART2_LED, OUTPUT);

  // Servo
  brakeServo.setPeriodHertz(50);
  brakeServo.attach(SERVO_PIN, 500, 2400);
  brakeServo.write(0);
  delay(1000);

  digitalWrite(PART2_LED, LOW);
  pinMode(KNOCK_PIN, INPUT);

Blynk.begin(auth, ssid, pass);

  Serial.println("PART 1 + PART 2 SYSTEM STARTED");
}

// ==========================
// LOOP
// ==========================
void loop() {
  Blynk.run();
  currentMillis = millis();

  // =====================================
  // PART 1 → READ PYTHON STATUS
  // =====================================
  readPythonStatus();

  // =====================================
  // PART 1 → READ TOUCH SENSOR
  // =====================================
  readTouchSensor();

  // =====================================
  // PART 1 → DECIDE DRIVER STATUS
  // =====================================
  decideDriverStatus();

  // =====================================
  // PART 1 → APPLY BUZZER
  // =====================================
  applyDriverBuzzer(driverStatus);

  // =====================================
  // PART 2 → ULTRASONIC READING
  // =====================================
  readUltrasonic();

  // =====================================
  // PART 2 → IMPACT SENSOR
  // =====================================
  // Your working logic:
  impactDetected = (digitalRead(IMPACT_PIN) == LOW);
  // =====================================
  // KNOCK SENSOR → CRASH DETECTION
  // =====================================
  knockState = digitalRead(KNOCK_PIN);

  if (knockState == HIGH && (currentMillis - lastCrashTime > crashCooldown)) {
    Serial.println("CRASH DETECTED (KNOCK)!");

    Blynk.logEvent("crash_alert", "Accident detected");

    lastCrashTime = currentMillis;
  }

  // =====================================
  // PART 2 → COLLISION DECISION
  // =====================================
  if (impactDetected) {
    collisionStatus = "IMPACT";
  }
  else if (distance != -1 && distance < 15) {
    collisionStatus = "OBSTACLE_DANGER";
  }
  else if (distance != -1 && distance < 30) {
    collisionStatus = "OBSTACLE_WARNING";
  }
  else {
    collisionStatus = "SAFE";
  }

  // =====================================
  // PART 2 → APPLY OUTPUTS
  // =====================================
  applyCollisionOutput(collisionStatus);

  // =====================================
  // DEBUG
  // =====================================
  Serial.print("Webcam: ");
  Serial.print(webcamStatus);

  Serial.print(" | Touch: ");
  Serial.print(isTouched ? "YES" : "NO");

  Serial.print(" | Driver: ");
  Serial.print(driverStatus);

  Serial.print(" | Distance: ");
  if (distance == -1) Serial.print("No reading");
  else Serial.print(distance);

  Serial.print(" cm | Impact: ");
  Serial.print(impactDetected ? "YES" : "NO");

  Serial.print(" | Collision: ");
  Serial.println(collisionStatus);

  delay(50);
}

// =====================================================
// PART 1 → READ PYTHON STATUS
// =====================================================
void readPythonStatus() {
  if (Serial.available()) {
    String incoming = Serial.readStringUntil('\n');
    incoming.trim();

    if (incoming == "SAFE" ||
        incoming == "DROWSY" ||
        incoming == "HEAD_DOWN" ||
        incoming == "DISTRACTED" ||
        incoming == "NO_FACE") {
      webcamStatus = incoming;
    }
  }
}

// =====================================================
// PART 1 → READ TOUCH SENSOR
// =====================================================
void readTouchSensor() {
  int touchRaw = digitalRead(TOUCH_PIN);

  // If opposite, change HIGH to LOW
  isTouched = (touchRaw == HIGH);

  if (!isTouched) {
    if (noTouchStart == 0) {
      noTouchStart = currentMillis;
    }
  } else {
    noTouchStart = 0;
  }
}

// =====================================================
// PART 1 → DRIVER STATUS DECISION
// =====================================================
void decideDriverStatus() {
  bool noTouchTooLong = (noTouchStart != 0 && (currentMillis - noTouchStart >= NO_TOUCH_LIMIT));

  if (isTouched) {
    if (webcamStatus == "SAFE") {
      driverStatus = "SAFE";
    }
    else if (webcamStatus == "DROWSY") {
      driverStatus = "DROWSY";
    }
    else if (webcamStatus == "HEAD_DOWN") {
      driverStatus = "HEAD_DOWN";
    }
    else if (webcamStatus == "DISTRACTED") {
      driverStatus = "DISTRACTED";
    }
    else if (webcamStatus == "NO_FACE") {
      driverStatus = "NO_FACE";
    }
    else {
      driverStatus = "SAFE";
    }
  }
  else {
    if (webcamStatus == "SAFE" && noTouchTooLong) {
      driverStatus = "NO_TOUCH";
    }
    else if (webcamStatus == "DROWSY") {
      driverStatus = "NO_TOUCH_DROWSY";
    }
    else if (webcamStatus == "HEAD_DOWN") {
      driverStatus = "NO_TOUCH_HEAD_DOWN";
    }
    else if (webcamStatus == "DISTRACTED") {
      driverStatus = "NO_TOUCH_DISTRACTED";
    }
    else if (webcamStatus == "NO_FACE") {
      driverStatus = "NO_FACE";
    }
    else {
      driverStatus = "SAFE";
    }
  }
}

// =====================================================
// PART 1 → BUZZER OUTPUT
// =====================================================
void applyDriverBuzzer(String s) {

  // SAFE
  if (s == "SAFE") {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
  }

  // DROWSY + touched
  else if (s == "DROWSY") {
    tone(BUZZER_PIN, 1200);  // continuous
  }

  // HEAD_DOWN + touched
  else if (s == "HEAD_DOWN") {
    pulseBuzzer(220, 1250);  // stronger than distracted
  }

  // DISTRACTED + touched
  else if (s == "DISTRACTED") {
    pulseBuzzer(350, 1000);
  }

  // SAFE + no touch
  else if (s == "NO_TOUCH") {
    pulseBuzzer(700, 900);
  }

  // DROWSY + no touch
  else if (s == "NO_TOUCH_DROWSY") {
    pulseBuzzer(160, 1400);
  }

  // HEAD_DOWN + no touch
  else if (s == "NO_TOUCH_HEAD_DOWN") {
    pulseBuzzer(120, 1500);  // very serious
  }

  // DISTRACTED + no touch
  else if (s == "NO_TOUCH_DISTRACTED") {
    pulseBuzzer(250, 1100);
  }

  // NO FACE
  else if (s == "NO_FACE") {
    pulseBuzzer(500, 950);
  }

  else {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
  }
}

// =====================================================
// PART 1 → BUZZER PULSE
// =====================================================
void pulseBuzzer(unsigned long intervalVal, int freq) {
  if (currentMillis - buzzerMillis >= intervalVal) {
    buzzerMillis = currentMillis;
    buzzerState = !buzzerState;

    if (buzzerState) {
      tone(BUZZER_PIN, freq);
    } else {
      noTone(BUZZER_PIN);
    }
  }
}

// =====================================================
// PART 2 → ULTRASONIC READING
// =====================================================
void readUltrasonic() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  duration = pulseIn(ECHO_PIN, HIGH, 30000);

  if (duration == 0) {
    distance = -1;
  } else {
    distance = duration * 0.034 / 2.0;
  }
}

// =====================================================
// PART 2 → OUTPUT HANDLER
// =====================================================
void applyCollisionOutput(String s) {
  if (s != prevCollisionStatus) {
    ledState = false;
    ledMillis = currentMillis;
    prevCollisionStatus = s;
  }

  // SAFE
  if (s == "SAFE") {
    digitalWrite(PART2_LED, LOW);
    brakeServo.write(0);
  }

  // OBSTACLE WARNING
  else if (s == "OBSTACLE_WARNING") {
    blinkPart2Led(500);
    brakeServo.write(45);
  }

  // OBSTACLE DANGER
  else if (s == "OBSTACLE_DANGER") {
    blinkPart2Led(200);
    brakeServo.write(90);
  }

  // IMPACT
  else if (s == "IMPACT") {
    digitalWrite(PART2_LED, HIGH);
    brakeServo.write(90);
  }
}

// =====================================================
// PART 2 → LED BLINK
// =====================================================
void blinkPart2Led(unsigned long intervalVal) {
  if (currentMillis - ledMillis >= intervalVal) {
    ledMillis = currentMillis;
    ledState = !ledState;
    digitalWrite(PART2_LED, ledState ? HIGH : LOW);
  }
}
