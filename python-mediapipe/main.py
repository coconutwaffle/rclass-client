import argparse
import json
import struct
import sys
import time
import numpy as np
import pywintypes
import win32pipe, win32file
import mediapipe as mp
from mediapipe.tasks import python as mp_tasks
from mediapipe.tasks.python.vision import (
    FaceLandmarker,
    FaceLandmarkerOptions,
    RunningMode,
)

# ==============================
# CLI 인자 (21)
# ==============================
def parse_args():
    p = argparse.ArgumentParser(description="Blink/Face server over named pipe")
    p.add_argument("--pipe", default="blinkpipe", help="Named pipe name (without \\\\.\\pipe\\ prefix)")
    p.add_argument("--alpha", type=float, default=0.9, help="EMA alpha (0~1, higher=more smoothing)")
    p.add_argument("--left-on", type=float, default=0.50, help="Left close ON threshold")
    p.add_argument("--left-off", type=float, default=0.46, help="Left close OFF threshold")
    p.add_argument("--right-on", type=float, default=0.50, help="Right close ON threshold")
    p.add_argument("--right-off", type=float, default=0.46, help="Right close OFF threshold")
    p.add_argument("--model", default="face_landmarker.task", help="Mediapipe model path")
    return p.parse_args()

args = parse_args()

# ==============================
# Face Landmarker 초기화 (18: 예외/메시지 강화)
# ==============================
try:
    base_opts = mp_tasks.BaseOptions(model_asset_path=args.model)
    options = FaceLandmarkerOptions(
        base_options=base_opts,
        running_mode=RunningMode.IMAGE,   # 동기 단건 처리
        output_face_blendshapes=True,
        num_faces=1,
    )
    landmarker = FaceLandmarker.create_from_options(options)
except Exception as e:
    print(f"[FATAL] Failed to load model '{args.model}': {e}", file=sys.stderr)
    sys.exit(1)

# ==============================
# 히스테리시스/스무딩 파라미터 & 상태 (21)
# ==============================
LEFT_CLOSE_ON   = float(args.left_on)
LEFT_CLOSE_OFF  = float(args.left_off)
RIGHT_CLOSE_ON  = float(args.right_on)
RIGHT_CLOSE_OFF = float(args.right_off)

EMA_ALPHA = float(args.alpha)

_prev_left = None
_prev_right = None
_left_closed_state = False
_right_closed_state = False

def _ema(curr, prev, alpha):
    return curr if prev is None else (alpha * curr + (1.0 - alpha) * prev)

# ==============================
# 안정 수신 유틸 (19)
# ==============================
def read_exact(pipe, n: int) -> bytes:
    chunks = []
    got = 0
    while got < n:
        _, data = win32file.ReadFile(pipe, n - got)
        if not data:
            raise RuntimeError("Pipe closed while reading")
        chunks.append(data)
        got += len(data)
    return b"".join(chunks)

# ==============================
# 프레임 처리 (22: proc_ms / raw score 추가)
# ==============================
def process_frame(img_bytes: bytes, w: int, h: int):
    global _prev_left, _prev_right, _left_closed_state, _right_closed_state

    # (4) 입력 검증 강화
    if not (0 < w <= 4096 and 0 < h <= 4096):
        return {"no_face": True, "err": "invalid_dims"}

    expected = w * h * 3
    if len(img_bytes) != expected:
        return {"no_face": True, "err": f"size_mismatch got={len(img_bytes)} exp={expected}"}

    t0 = time.perf_counter()

    # BGR → RGB
    arr_bgr = np.frombuffer(img_bytes, dtype=np.uint8).reshape(h, w, 3)
    arr_rgb = arr_bgr[:, :, ::-1].copy()

    mp_img = mp.Image(image_format=mp.ImageFormat.SRGB, data=arr_rgb)
    res = landmarker.detect(mp_img)

    # 얼굴 없음 처리
    if not res.face_blendshapes or len(res.face_blendshapes) == 0:
        return {"no_face": True, "proc_ms": int((time.perf_counter() - t0) * 1000)}

    # 첫 번째 얼굴의 blendshape에서 좌/우 눈 점수 추출
    left_raw = right_raw = 0.0
    for cat in res.face_blendshapes[0]:
        n = cat.category_name
        if n == "eyeBlinkLeft":
            left_raw = cat.score
        elif n == "eyeBlinkRight":
            right_raw = cat.score

    # 스무딩(EMA)
    left_s  = _ema(left_raw,  _prev_left,  EMA_ALPHA)
    right_s = _ema(right_raw, _prev_right, EMA_ALPHA)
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
        "left_raw": float(left_raw),   # (22) 진단 도움용
        "right_raw": float(right_raw), # (22)
        "left_closed": bool(_left_closed_state),
        "right_closed": bool(_right_closed_state),
        "proc_ms": int((time.perf_counter() - t0) * 1000), # (22)
    }

# ==============================
# Named Pipe 서버 루프 (19: 안정 수신, 4: 입력 검증)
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
                    raw_len = read_exact(pipe, 4)
                    msg_len = struct.unpack("<I", raw_len)[0]
                    data = read_exact(pipe, msg_len)

                    # [헤더길이4] + [헤더JSON] + [raw 이미지]
                    header_len = struct.unpack("<I", data[:4])[0]
                    header = json.loads(data[4 : 4 + header_len].decode("utf-8"))
                    img_bytes = data[4 + header_len :]

                    w = int(header.get("w", 0))
                    h = int(header.get("h", 0))

                    # 프레임 처리
                    res = process_frame(img_bytes, w, h)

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
                except pywintypes.error as e:
                    # (20) 원인 추적: winerror 코드 출력
                    print(f"[WARN] Win32 error: {e} (winerror={getattr(e, 'winerror', '?')}) -> resetting pipe...")
                    break
                except Exception as e:
                    print(f"[WARN] Error: {e} -> resetting pipe...")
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
    run_server(args.pipe)
