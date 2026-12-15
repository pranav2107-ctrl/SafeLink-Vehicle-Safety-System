import sys
import cv2
import mediapipe as mp
import numpy as np
import time
import serial

# ==============================
# SERIAL
# ==============================
# Usage:  python driver_monitor.py COM5        (Windows)
#         python driver_monitor.py /dev/ttyUSB0 (Linux)
SERIAL_PORT = sys.argv[1] if len(sys.argv) > 1 else 'COM5'   # CHANGE COM PORT
ser = serial.Serial(SERIAL_PORT, 115200, timeout=1)
time.sleep(2)

# ==============================
# MediaPipe Setup
# ==============================
mp_face_mesh = mp.solutions.face_mesh
face_mesh = mp_face_mesh.FaceMesh(
    max_num_faces=1,
    refine_landmarks=True,
    min_detection_confidence=0.5,
    min_tracking_confidence=0.5
)

# ==============================
# Webcam
# ==============================
cap = cv2.VideoCapture(0)

# ==============================
# Helper Functions
# ==============================
def euclidean_dist(p1, p2):
    return np.linalg.norm(np.array(p1) - np.array(p2))

def get_point(landmarks, idx, w, h):
    return (int(landmarks[idx].x * w), int(landmarks[idx].y * h))

def eye_aspect_ratio(landmarks, eye_points, w, h):
    points = [get_point(landmarks, idx, w, h) for idx in eye_points]
    hor = euclidean_dist(points[0], points[3])
    ver1 = euclidean_dist(points[1], points[5])
    ver2 = euclidean_dist(points[2], points[4])

    if hor == 0:
        return 0, points

    ear = (ver1 + ver2) / (2.0 * hor)
    return ear, points

def iris_ratio(landmarks, left_corner_idx, right_corner_idx, iris_center_idx, w, h):
    left_corner = get_point(landmarks, left_corner_idx, w, h)
    right_corner = get_point(landmarks, right_corner_idx, w, h)
    iris_center = get_point(landmarks, iris_center_idx, w, h)

    eye_width = right_corner[0] - left_corner[0]
    if eye_width == 0:
        return 0.5, left_corner, right_corner, iris_center

    ratio = (iris_center[0] - left_corner[0]) / eye_width
    return ratio, left_corner, right_corner, iris_center

# ==============================
# Landmark Indexes
# ==============================
LEFT_EYE = [33, 160, 158, 133, 153, 144]
RIGHT_EYE = [362, 385, 387, 263, 373, 380]

NOSE_TIP = 1
LEFT_FACE = 234
RIGHT_FACE = 454

LEFT_IRIS_CENTER = 468
RIGHT_IRIS_CENTER = 473

LEFT_EYE_LEFT_CORNER = 33
LEFT_EYE_RIGHT_CORNER = 133
RIGHT_EYE_LEFT_CORNER = 362
RIGHT_EYE_RIGHT_CORNER = 263

# ==============================
# Thresholds
# ==============================
EAR_THRESHOLD = 0.22
EYE_CLOSED_FRAMES = 15

NO_FACE_TIMEOUT = 2

HEAD_TURN_THRESHOLD = 0.18
EYE_LOOK_LEFT_THRESHOLD = 0.32
EYE_LOOK_RIGHT_THRESHOLD = 0.68

HEAD_DOWN_Y_THRESHOLD = 65

DISTRACT_FRAMES = 10
HEAD_DOWN_FRAMES = 10

# ==============================
# Counters
# ==============================
closed_frames = 0
distract_frames = 0
head_down_frames = 0
last_face_time = time.time()

raw_status = "SAFE"
stable_status = "SAFE"
status_start_time = time.time()
STATUS_HOLD_TIME = 1.0   # smoothing time

last_sent_status = ""

# ==============================
# Main Loop
# ==============================
while True:
    ret, frame = cap.read()
    if not ret:
        print("Camera not working")
        break

    frame = cv2.flip(frame, 1)
    h, w, _ = frame.shape

    rgb = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)
    results = face_mesh.process(rgb)

    raw_status = "SAFE"
    avg_ear = 0
    avg_iris_ratio = 0.5
    yaw_ratio = 0
    eye_to_nose_y = 0

    if results.multi_face_landmarks:
        last_face_time = time.time()

        for face_landmarks in results.multi_face_landmarks:
            landmarks = face_landmarks.landmark

            # ------------------------------
            # Eye Closure
            # ------------------------------
            left_ear, left_pts = eye_aspect_ratio(landmarks, LEFT_EYE, w, h)
            right_ear, right_pts = eye_aspect_ratio(landmarks, RIGHT_EYE, w, h)
            avg_ear = (left_ear + right_ear) / 2.0

            for p in left_pts + right_pts:
                cv2.circle(frame, p, 2, (0, 255, 0), -1)

            if avg_ear < EAR_THRESHOLD:
                closed_frames += 1
            else:
                closed_frames = 0

            # ------------------------------
            # Face Points
            # ------------------------------
            nose = get_point(landmarks, NOSE_TIP, w, h)
            left_face = get_point(landmarks, LEFT_FACE, w, h)
            right_face = get_point(landmarks, RIGHT_FACE, w, h)

            cv2.circle(frame, nose, 4, (255, 0, 0), -1)
            cv2.circle(frame, left_face, 4, (0, 0, 255), -1)
            cv2.circle(frame, right_face, 4, (0, 0, 255), -1)

            # ------------------------------
            # Head Turn
            # ------------------------------
            left_dist = abs(nose[0] - left_face[0])
            right_dist = abs(right_face[0] - nose[0])
            face_width = abs(right_face[0] - left_face[0])

            if face_width != 0:
                yaw_ratio = abs(left_dist - right_dist) / face_width
            else:
                yaw_ratio = 0

            # ------------------------------
            # Head Down
            # ------------------------------
            left_eye_center = np.mean(left_pts, axis=0).astype(int)
            right_eye_center = np.mean(right_pts, axis=0).astype(int)

            eye_center = (
                int((left_eye_center[0] + right_eye_center[0]) / 2),
                int((left_eye_center[1] + right_eye_center[1]) / 2)
            )

            cv2.circle(frame, eye_center, 4, (0, 255, 255), -1)

            eye_to_nose_y = nose[1] - eye_center[1]

            if eye_to_nose_y > HEAD_DOWN_Y_THRESHOLD:
                head_down_frames += 1
            else:
                head_down_frames = 0

            # ------------------------------
            # Eye Gaze
            # ------------------------------
            left_iris_ratio, _, _, li = iris_ratio(
                landmarks,
                LEFT_EYE_LEFT_CORNER,
                LEFT_EYE_RIGHT_CORNER,
                LEFT_IRIS_CENTER,
                w, h
            )

            right_iris_ratio, _, _, ri = iris_ratio(
                landmarks,
                RIGHT_EYE_LEFT_CORNER,
                RIGHT_EYE_RIGHT_CORNER,
                RIGHT_IRIS_CENTER,
                w, h
            )

            avg_iris_ratio = (left_iris_ratio + right_iris_ratio) / 2.0

            cv2.circle(frame, li, 3, (255, 255, 0), -1)
            cv2.circle(frame, ri, 3, (255, 255, 0), -1)

            # ------------------------------
            # Distraction
            # ------------------------------
            head_turned = yaw_ratio > HEAD_TURN_THRESHOLD
            eyes_looking_away = (
                avg_iris_ratio < EYE_LOOK_LEFT_THRESHOLD or
                avg_iris_ratio > EYE_LOOK_RIGHT_THRESHOLD
            )

            if head_turned or eyes_looking_away:
                distract_frames += 1
            else:
                distract_frames = 0

            # ------------------------------
            # Raw Status Priority
            # ------------------------------
            if closed_frames >= EYE_CLOSED_FRAMES:
                raw_status = "DROWSY"
            elif head_down_frames >= HEAD_DOWN_FRAMES:
                raw_status = "HEAD_DOWN"
            elif distract_frames >= DISTRACT_FRAMES:
                raw_status = "DISTRACTED"
            else:
                raw_status = "SAFE"

    else:
        if time.time() - last_face_time > NO_FACE_TIMEOUT:
            raw_status = "NO_FACE"

    # ==============================
    # STATUS SMOOTHING
    # ==============================
    current_time = time.time()

    if raw_status != stable_status:
        if raw_status != last_sent_status:
            if current_time - status_start_time >= STATUS_HOLD_TIME:
                stable_status = raw_status
                status_start_time = current_time
        else:
            status_start_time = current_time
    else:
        status_start_time = current_time

    # safer smoothing logic
    if raw_status != stable_status:
        if current_time - status_start_time >= STATUS_HOLD_TIME:
            stable_status = raw_status
            status_start_time = current_time

    # ==============================
    # SEND ONLY IF STATUS CHANGES
    # ==============================
    if stable_status != last_sent_status:
        try:
            ser.write((stable_status + "\n").encode())
            print("Sent:", stable_status)
            last_sent_status = stable_status
        except:
            pass

    # ==============================
    # Display
    # ==============================
    color = (0, 255, 0)

    if stable_status == "DROWSY":
        color = (0, 0, 255)
    elif stable_status == "HEAD_DOWN":
        color = (0, 165, 255)
    elif stable_status == "DISTRACTED":
        color = (255, 0, 255)
    elif stable_status == "NO_FACE":
        color = (255, 255, 0)

    cv2.putText(frame, f"RAW: {raw_status}", (20, 40),
                cv2.FONT_HERSHEY_SIMPLEX, 0.8, (200,200,200), 2)

    cv2.putText(frame, f"STATUS: {stable_status}", (20, 80),
                cv2.FONT_HERSHEY_SIMPLEX, 1, color, 3)

    cv2.putText(frame, f"EAR: {avg_ear:.2f}", (20, 120),
                cv2.FONT_HERSHEY_SIMPLEX, 0.7, (255,255,255), 2)

    cv2.putText(frame, f"HEAD TURN: {yaw_ratio:.2f}", (20, 150),
                cv2.FONT_HERSHEY_SIMPLEX, 0.7, (255,255,255), 2)

    cv2.putText(frame, f"EYE GAZE: {avg_iris_ratio:.2f}", (20, 180),
                cv2.FONT_HERSHEY_SIMPLEX, 0.7, (255,255,255), 2)

    cv2.putText(frame, f"HEAD DOWN VAL: {eye_to_nose_y}", (20, 210),
                cv2.FONT_HERSHEY_SIMPLEX, 0.7, (255,255,255), 2)

    cv2.imshow("Driver Monitoring Final", frame)

    if cv2.waitKey(1) & 0xFF == ord('q'):
        break

cap.release()
ser.close()
cv2.destroyAllWindows()
