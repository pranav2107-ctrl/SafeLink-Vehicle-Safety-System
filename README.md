# SafeLink: Integrated Vehicle Safety System

SafeLink is a vehicle safety prototype that brings three problem areas into one embedded system: **driver monitoring**, **collision avoidance**, and **vehicle-to-vehicle communication**. The aim is real-time risk detection and alerting on low-cost, microcontroller-based hardware.

This repository contains the working code for the first two parts, plus a crash alert:

| Module | Status in this repository |
| --- | --- |
| Part 1: Driver monitoring and alerts | Implemented: webcam face analysis (drowsiness, head down, distraction) + touch sensor + buzzer |
| Part 2: Collision detection and vehicle control | Implemented: ultrasonic and impact sensing, LED warning, servo brake simulation |
| Crash alert | Implemented: knock sensor raises a Blynk notification |
| Part 3: Vehicle-to-vehicle communication (NRF24L01) | Part of the project design; its code is not included in this repository |

> Educational prototype, not a certified safety device.

**Author:** Bapanapalle Pranav
Done as a group project; this is my individual upload of the work.

---

![System overview](docs/system_overview.png)

## How it works

### Driver monitoring (PC, `driver_monitor/driver_monitor.py`)

A webcam feed goes through MediaPipe Face Mesh (with iris landmarks). Four conditions are measured every frame:

| Condition | Measurement | Trigger |
| --- | --- | --- |
| Eyes closed | Eye aspect ratio (EAR) below 0.22 | 15 frames in a row, status `DROWSY` |
| Head down | Vertical distance from eye centre to nose tip above 65 px | 10 frames in a row, status `HEAD_DOWN` |
| Distracted | Head turn ratio above 0.18, or iris position outside 0.32 to 0.68 of the eye width | 10 frames in a row, status `DISTRACTED` |
| No face | No face detected | for more than 2 s, status `NO_FACE` |

Priority is `DROWSY`, then `HEAD_DOWN`, then `DISTRACTED`, otherwise `SAFE`. To avoid flicker, a new status has to hold for 1 s before it is accepted. The status is sent to the ESP32 as a text line (`DROWSY\n`) over USB serial at 115200 baud, and only when it changes.

### ESP32 (`firmware/safelink_esp32/safelink_esp32.ino`)

| Signal | Pin |
| --- | --- |
| Touch sensor (hands on the wheel, active high) | GPIO 33 |
| Buzzer | GPIO 25 |
| Ultrasonic TRIG / ECHO | GPIO 5 / GPIO 18 |
| Impact sensor (active low) | GPIO 19 |
| Warning LED | GPIO 4 |
| Brake servo | GPIO 12 |
| Knock sensor | GPIO 35 |

**Driver status.** The webcam status is combined with the touch sensor:

| Webcam status | Touch sensor active | No touch |
| --- | --- | --- |
| `SAFE` | `SAFE` | `SAFE`, becoming `NO_TOUCH` after 5 s without touch |
| `DROWSY` | `DROWSY` | `NO_TOUCH_DROWSY` |
| `HEAD_DOWN` | `HEAD_DOWN` | `NO_TOUCH_HEAD_DOWN` |
| `DISTRACTED` | `DISTRACTED` | `NO_TOUCH_DISTRACTED` |
| `NO_FACE` | `NO_FACE` | `NO_FACE` |

**Buzzer patterns** (the tone is switched on and off every interval):

| Driver status | Buzzer |
| --- | --- |
| `SAFE` | silent |
| `DROWSY` | continuous 1200 Hz |
| `HEAD_DOWN` | 1250 Hz, 220 ms |
| `DISTRACTED` | 1000 Hz, 350 ms |
| `NO_TOUCH` | 900 Hz, 700 ms |
| `NO_TOUCH_DROWSY` | 1400 Hz, 160 ms |
| `NO_TOUCH_HEAD_DOWN` | 1500 Hz, 120 ms |
| `NO_TOUCH_DISTRACTED` | 1100 Hz, 250 ms |
| `NO_FACE` | 950 Hz, 500 ms |

**Collision avoidance.** The impact sensor has priority over the distance reading:

| Condition | Status | LED | Brake servo |
| --- | --- | --- | --- |
| Impact sensor active | `IMPACT` | steady on | 90° |
| Distance below 15 cm | `OBSTACLE_DANGER` | blinks every 200 ms | 90° |
| Distance below 30 cm | `OBSTACLE_WARNING` | blinks every 500 ms | 45° |
| Farther away, or no echo | `SAFE` | off | 0° |

**Crash alert.** When the knock sensor goes high, the ESP32 sends the Blynk event `crash_alert`. A 5 s cooldown prevents repeated alerts.

## Repository structure

```
SafeLink-Vehicle-Safety-System/
├── README.md
├── LICENSE
├── .gitignore
├── driver_monitor/
│   ├── driver_monitor.py
│   └── requirements.txt
├── firmware/safelink_esp32/
│   ├── safelink_esp32.ino
│   └── secrets.h.example
├── tests/
│   ├── run_tests.sh
│   ├── test_driver_monitor_logic.py
│   └── esp32_host/            (PC test of the sketch with a fake Arduino layer)
└── docs/system_overview.png
```

## Setup

### 1. ESP32 firmware

1. In the Arduino IDE install the **esp32** board package (Espressif) and the libraries **ESP32Servo** and **Blynk**.
2. In the Blynk console create a template with an event whose code is `crash_alert` (enable notifications) and add a device.
3. In `firmware/safelink_esp32/` copy `secrets.h.example` to `secrets.h` and fill in your Blynk template ID, auth token and your 2.4 GHz Wi-Fi name and password. `secrets.h` is ignored by git, so your credentials stay private.
4. Select **ESP32 Dev Module**, upload `safelink_esp32.ino`, and wire the sensors as in the pin table.

### 2. Driver monitor

```bash
pip install -r driver_monitor/requirements.txt
python driver_monitor/driver_monitor.py COM5          # Windows: your ESP32's port
python driver_monitor/driver_monitor.py /dev/ttyUSB0  # Linux
```

Close the Arduino Serial Monitor first, because the port can be used by one program at a time. Press `q` in the video window to quit. If you give no port, `COM5` is used.

## Tests

No camera, ESP32 or other hardware is needed:

```bash
./tests/run_tests.sh
```

- `test_driver_monitor_logic.py` runs the real `driver_monitor.py` with a fake camera, MediaPipe, serial port and clock. It feeds synthetic face geometry (eyes closed, head down, head turned, gaze away, no face) and checks the messages sent, their order, the 1 s hold and the priority of `DROWSY` over `HEAD_DOWN`. It needs only numpy.
- `esp32_host/test_esp32_logic.cpp` compiles the real `.ino` on the PC with `g++` against a fake Arduino layer, and drives it with simulated sensors: every webcam and touch combination with its buzzer pattern, the 5 s no-touch rule, serial parsing, the collision outputs and the crash-alert cooldown.

## Notes and limitations

- `Blynk.begin()` waits until the Wi-Fi and Blynk connection succeeds. Without a network, `setup()` never finishes and the safety logic does not start. A non-blocking connection would be safer.
- Head-down detection uses a fixed pixel distance (65 px), which depends on camera resolution and distance. Adjust `HEAD_DOWN_Y_THRESHOLD` for your setup. Detection also depends on lighting and camera position.
- The HC-SR04 ECHO pin outputs 5 V, but ESP32 inputs are 3.3 V. Use a voltage divider or level shifter.
- The brake is simulated with a servo. The design brief also lists other parts (PIR motion sensor, tilt switch, RGB LED, L298N motor driver with a DC motor) that this code does not use.
- Buzzer and LED timing is quantised by the main loop, which takes about 50 ms plus the ultrasonic measurement (up to 30 ms).

## Future work

- Vehicle-to-vehicle alerts over NRF24L01 (Part 3), with a logic level converter
- Motor-driver based braking with an L298N and DC motor
- Non-blocking Wi-Fi and Blynk connection, so the safety logic runs without a network
- Calibrating the thresholds per driver and camera

## License

Released under the [MIT License](LICENSE).
