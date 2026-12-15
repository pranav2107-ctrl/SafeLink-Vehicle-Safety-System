"""Runs driver_monitor.py WITHOUT a camera, MediaPipe or an ESP32.

The camera, MediaPipe face mesh, serial port and clock are replaced by fakes. A scripted sequence of
synthetic face geometries (eyes open/closed, head down, head turned, gaze away, no face) is fed to
the real script, and the status messages it writes to the serial port are checked.

Run:  python tests/test_driver_monitor_logic.py        (needs only numpy)
"""
import pathlib
import runpy
import sys
import time
import types
from types import SimpleNamespace

import numpy as np

SCRIPT = pathlib.Path(__file__).resolve().parents[1] / "driver_monitor" / "driver_monitor.py"
FPS = 30.0
W, H = 640, 480


def make_landmarks(ear_v=10, nose=(320, 250), iris_dx=0):
    """478 fake landmarks (normalised coordinates) for one face, built from pixel positions."""
    pts = {}
    # left eye (width 60 px): EAR = ear_v / 30  (open 0.33, closed 0.10)
    pts[33], pts[133] = (200, 200), (260, 200)
    pts[160], pts[144] = (220, 200 - ear_v), (220, 200 + ear_v)
    pts[158], pts[153] = (240, 200 - ear_v), (240, 200 + ear_v)
    # right eye
    pts[362], pts[263] = (380, 200), (440, 200)
    pts[385], pts[380] = (400, 200 - ear_v), (400, 200 + ear_v)
    pts[387], pts[373] = (420, 200 - ear_v), (420, 200 + ear_v)
    # nose tip and the two sides of the face
    pts[1], pts[234], pts[454] = nose, (140, 250), (500, 250)
    # irises: centred (ratio 0.5) or moved towards the outer corner
    pts[468] = (230 + iris_dx, 200)
    pts[473] = (410 + iris_dx, 200)
    lm = [SimpleNamespace(x=0.5, y=0.5) for _ in range(478)]
    for idx, (px, py) in pts.items():
        lm[idx] = SimpleNamespace(x=px / W, y=py / H)
    return lm


NORMAL = dict()
CLOSED = dict(ear_v=3)                       # EAR 0.10 < 0.22
HEAD_DOWN = dict(nose=(320, 275))            # eye-to-nose 75 px > 65
HEAD_TURN = dict(nose=(400, 250))            # yaw ratio 0.44 > 0.18
GAZE_AWAY = dict(iris_dx=-25)                # iris ratio 0.08 < 0.32
CLOSED_AND_DOWN = dict(ear_v=3, nose=(320, 275))

# (label, frames, landmark parameters or None for "no face", expected status once settled)
SCENARIOS = [
    ("normal",            60, NORMAL,          "SAFE"),
    ("eyes closed",       90, CLOSED,          "DROWSY"),
    ("normal",            90, NORMAL,          "SAFE"),
    ("head down",         90, HEAD_DOWN,       "HEAD_DOWN"),
    ("normal",            90, NORMAL,          "SAFE"),
    ("head turned",       90, HEAD_TURN,       "DISTRACTED"),
    ("normal",            90, NORMAL,          "SAFE"),
    ("gaze away",         90, GAZE_AWAY,       "DISTRACTED"),
    ("normal",            60, NORMAL,          "SAFE"),
    ("no face",          120, None,            "NO_FACE"),
    ("normal",            60, NORMAL,          "SAFE"),
    ("eyes closed+down",  90, CLOSED_AND_DOWN, "DROWSY"),   # DROWSY has priority over HEAD_DOWN
    ("normal",            90, NORMAL,          "SAFE"),
]


def run_script(argv, scenarios):
    """Execute driver_monitor.py with fakes; returns (serial_args, [(time, message), ...])."""
    total = sum(s[1] for s in scenarios)
    state = {"frame": 0}
    clock = {"t": 1000.0}
    sent, serial_args = [], {}

    def scenario_at(frame):
        n = frame
        for label, count, params, _ in scenarios:
            if n < count:
                return params
            n -= count
        return NORMAL

    class FakeCap:
        def __init__(self, index): pass
        def read(self): return True, np.zeros((H, W, 3), np.uint8)
        def release(self): pass

    class FakeFaceMesh:
        def __init__(self, **kw): pass
        def process(self, rgb):
            params = scenario_at(state["frame"])
            if params is None:
                return SimpleNamespace(multi_face_landmarks=None)
            return SimpleNamespace(multi_face_landmarks=[SimpleNamespace(landmark=make_landmarks(**params))])

    def wait_key(ms):
        state["frame"] += 1
        clock["t"] += 1.0 / FPS
        return ord("q") if state["frame"] >= total else -1

    cv2 = types.ModuleType("cv2")
    cv2.VideoCapture = FakeCap
    cv2.flip = lambda f, c: f
    cv2.cvtColor = lambda f, c: f
    cv2.circle = cv2.putText = cv2.imshow = cv2.destroyAllWindows = lambda *a, **k: None
    cv2.waitKey = wait_key
    cv2.COLOR_BGR2RGB, cv2.FONT_HERSHEY_SIMPLEX = 4, 0

    mp = types.ModuleType("mediapipe")
    mp.solutions = SimpleNamespace(face_mesh=SimpleNamespace(FaceMesh=FakeFaceMesh))

    class FakeSerial:
        def __init__(self, port, baud, timeout=None):
            serial_args.update(port=port, baud=baud)
        def write(self, data): sent.append((clock["t"], data.decode().strip()))
        def close(self): pass

    serial = types.ModuleType("serial")
    serial.Serial = FakeSerial

    saved_modules = {k: sys.modules.get(k) for k in ("cv2", "mediapipe", "serial")}
    saved_time, saved_sleep, saved_argv = time.time, time.sleep, sys.argv
    sys.modules.update(cv2=cv2, mediapipe=mp, serial=serial)
    time.time, time.sleep, sys.argv = (lambda: clock["t"]), (lambda s: None), argv
    try:
        runpy.run_path(str(SCRIPT), run_name="__main__")
    finally:
        time.time, time.sleep, sys.argv = saved_time, saved_sleep, saved_argv
        for k, v in saved_modules.items():
            if v is None:
                sys.modules.pop(k, None)
            else:
                sys.modules[k] = v
    return serial_args, sent, clock["t"] - 1000.0


def main():
    errors = 0

    def check(cond, msg):
        nonlocal errors
        if not cond:
            errors += 1
            print("FAIL:", msg)

    # ---- full scripted drive, serial port given on the command line
    serial_args, sent, _ = run_script(["driver_monitor.py", "COM7"], SCENARIOS)
    check(serial_args == {"port": "COM7", "baud": 115200}, f"serial settings {serial_args}")

    expected = [s[3] for s in SCENARIOS]
    # consecutive duplicates are expected to collapse (the script only sends on a change)
    expected_msgs = [e for i, e in enumerate(expected) if i == 0 or e != expected[i - 1]]
    got_msgs = [m for _, m in sent]
    check(got_msgs == expected_msgs, f"messages {got_msgs} != {expected_msgs}")

    # each message must arrive after the 1 s smoothing hold and before its scenario ends
    start = 0.0
    k = 0
    for i, (label, frames, _, want) in enumerate(SCENARIOS):
        end = start + frames / FPS
        if i == 0 or want != SCENARIOS[i - 1][3]:
            t_msg = sent[k][0] - 1000.0 if k < len(sent) else None
            if t_msg is None:
                check(False, f"no message for scenario '{label}'")
            else:
                lo = start + (0.0 if i == 0 else 1.0) - 1e-6
                check(lo <= t_msg <= end + 1e-6,
                      f"'{label}': {want} sent at {t_msg:.2f}s, expected between {lo:.2f}s and {end:.2f}s")
            k += 1
        start = end

    # ---- default serial port when none is given
    serial_args, _, _ = run_script(["driver_monitor.py"], [("normal", 3, NORMAL, "SAFE")])
    check(serial_args["port"] == "COM5", f"default port is {serial_args['port']}, expected COM5")

    if errors == 0:
        print(f"test_driver_monitor_logic: PASS ({len(expected_msgs)} status changes sent in order: {' -> '.join(got_msgs)})")
    else:
        print(f"test_driver_monitor_logic: FAIL ({errors} errors)")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
