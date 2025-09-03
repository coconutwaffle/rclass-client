# main.py
import json
import struct
import sys
import time
import numpy as np
import win32pipe, win32file, pywintypes
import mediapipe as mp
from mediapipe.tasks import python as mp_tasks
from mediapipe.tasks.python.vision import (
    FaceLandmarker,
    FaceLandmarkerOptions,
    RunningMode,
)

# ==============================
# Face Landmarker 초기화 (모델 필요: face_landmarker.task)
# ==============================
base_opts = mp_tasks.BaseOptions(model_asset_path="face_landmarker.task")
options = FaceLandmarkerOptions(
    base_options=base_opts,
    running_mode=RunningMode.IMAGE,   # 동기 단건 처리
    output_face_blendshapes=True,
    num_faces=1,
)
landmarker = FaceLandmarker.create_from_options(options)

# ==============================
# 히스테리시스/스무딩 파라미터 & 상태
# ==============================
LEFT_CLOSE_ON   = 0.50   # 닫힘으로 "진입" 임계
LEFT_CLOSE_OFF  = 0.46   # 열림으로 "복귀" 임계
RIGHT_CLOSE_ON  = 0.50
RIGHT_CLOSE_OFF = 0.46

EMA_ALPHA = 0.9          # 스무딩 강도 (0~1, 클수록 최신값 가중↑)

_prev_left = None        # EMA 상태
_prev_right = None
_left_closed_state = False   # 현재 좌/우 닫힘 상태
_right_closed_state = False

def _ema(curr, prev, alpha):
    return curr if prev is None else (alpha * curr + (1.0 - alpha) * prev)

# ==============================
# 프레임 처리
# ==============================
def process_frame(img_bytes: bytes, w: int, h: int):
    global _prev_left, _prev_right, _left_closed_state, _right_closed_state

    expected = w * h * 3
    if len(img_bytes) != expected:
        return {"no_face": True, "err": f"size_mismatch got={len(img_bytes)} exp={expected}"}

    # BGR → RGB
    arr_bgr = np.frombuffer(img_bytes, dtype=np.uint8).reshape(h, w, 3)
    arr_rgb = arr_bgr[:, :, ::-1].copy()

    mp_img = mp.Image(image_format=mp.ImageFormat.SRGB, data=arr_rgb)
    res = landmarker.detect(mp_img)

    # 얼굴 없음 처리
    if not res.face_blendshapes or len(res.face_blendshapes) == 0:
        return {"no_face": True}

    # 첫 번째 얼굴의 blendshape에서 좌/우 눈 점수 추출
    left = right = 0.0
    for cat in res.face_blendshapes[0]:
        n = cat.category_name
        if n == "eyeBlinkLeft":
            left = cat.score
        elif n == "eyeBlinkRight":
            right = cat.score

    # 스무딩(EMA)
    left_s  = _ema(left,  _prev_left,  EMA_ALPHA)
    right_s = _ema(right, _prev_right, EMA_ALPHA)
    _prev_left, _prev_right = left_s, right_s

    # 히스테리시스(좌/우 별도)
    if not _left_closed_state:
        _left_closed_state = (left_s > LEFT_CLOSE_ON)
    else:
        _left_closed_state = not (left_s < LEFT_CLOSE_OFF)

    if not _right_closed_state:
        _right_closed_state = (right_s > RIGHT_CLOSE_ON)
    else:
        _right_closed_state = not (right_s < RIGHT_CLOSE_OFF)

    return {
        "no_face": False,
        "left": float(left_s),
        "right": float(right_s),
        "left_closed": bool(_left_closed_state),
        "right_closed": bool(_right_closed_state),
    }

# ==============================
# Named Pipe 서버 루프
# ==============================
def run_server(pipe_name: str):
    full_pipe_name = rf"\\.\pipe\{pipe_name}"

    try:
        while True:
            print(f"[INFO] Creating pipe: {full_pipe_name}")
            pipe = win32pipe.CreateNamedPipe(
                full_pipe_name,
                win32pipe.PIPE_ACCESS_DUPLEX,
                win32pipe.PIPE_TYPE_BYTE | win32pipe.PIPE_WAIT,
                1, 65536, 65536, 0, None,
            )

            print("[INFO] Waiting for client... (Ctrl+C to quit)")
            try:
                win32pipe.ConnectNamedPipe(pipe, None)
            except KeyboardInterrupt:
                print("\n[INFO] Server stopped by user (Ctrl+C).")
                break

            print("[INFO] Client connected.")

            while True:
                try:
                    # [길이4] + [본문]
                    raw_len = win32file.ReadFile(pipe, 4)[1]
                    msg_len = struct.unpack("<I", raw_len)[0]
                    data = win32file.ReadFile(pipe, msg_len)[1]

                    # [헤더길이4] + [헤더JSON] + [raw 이미지]
                    header_len = struct.unpack("<I", data[:4])[0]
                    header = json.loads(data[4 : 4 + header_len].decode("utf-8"))
                    img_bytes = data[4 + header_len :]

                    # 프레임 처리
                    res = process_frame(img_bytes, header["w"], header["h"])

                    # ---- 타임스탬프/시퀀스 에코 + 서버 시간 부착 ----
                    res["client_ts"] = header.get("ts")              # C++가 보낸 세션 상대 ms
                    res["seq"]       = header.get("seq")
                    res["server_ts"] = int(time.time() * 1000)       # epoch ms

                    out = json.dumps(res).encode("utf-8")
                    win32file.WriteFile(pipe, struct.pack("<I", len(out)) + out)

                except KeyboardInterrupt:
                    print("\n[INFO] Server stopped by user (Ctrl+C).")
                    try:
                        win32file.CloseHandle(pipe)
                    except Exception:
                        pass
                    return
                except Exception as e:
                    print(f"[WARN] Error: {e} → resetting pipe...")
                    break

            # 파이프 재생성 루프 복귀
            try:
                win32file.CloseHandle(pipe)
            except Exception:
                pass

    except KeyboardInterrupt:
        print("\n[INFO] Server terminated by Ctrl+C.")

# ==============================
# 엔트리포인트
# ==============================
if __name__ == "__main__":
    pipe_name = sys.argv[1] if len(sys.argv) > 1 else "blinkpipe"
    run_server(pipe_name)
