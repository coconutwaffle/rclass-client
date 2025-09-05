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
# CLI 인자
# ==============================
def parse_args():
    p = argparse.ArgumentParser(description="Blink/Face server over named pipe (split TX/RX)")
    p.add_argument("--pipe-base", default=r"\\.\pipe\eye",
                   help=r"Named pipe base path (e.g. \\.\pipe\eye)")
    p.add_argument("--tx-suffix", default="_tx", help="TX suffix (C++->Python frames)")
    p.add_argument("--rx-suffix", default="_rx", help="RX suffix (Python->C++ results)")

    p.add_argument("--alpha", type=float, default=0.9, help="EMA alpha (0~1, higher=more smoothing)")
    p.add_argument("--left-on", type=float, default=0.50, help="Left close ON threshold")
    p.add_argument("--left-off", type=float, default=0.46, help="Left close OFF threshold")
    p.add_argument("--right-on", type=float, default=0.50, help="Right close ON threshold")
    p.add_argument("--right-off", type=float, default=0.46, help="Right close OFF threshold")
    p.add_argument("--model", default="face_landmarker.task", help="Mediapipe model path")
    return p.parse_args()

args = parse_args()

# ==============================
# Face Landmarker 초기화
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
# 히스테리시스/스무딩 파라미터 & 상태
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
# 안정 수신 유틸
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
# 프레임 처리
# ==============================
def process_frame(img_bytes: bytes, w: int, h: int):
    global _prev_left, _prev_right, _left_closed_state, _right_closed_state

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

    # 얼굴 없음
    if not res.face_blendshapes or len(res.face_blendshapes) == 0:
        return {"no_face": True, "proc_ms": int((time.perf_counter() - t0) * 1000)}

    left_raw = right_raw = 0.0
    for cat in res.face_blendshapes[0]:
        n = cat.category_name
        if n == "eyeBlinkLeft":
            left_raw = cat.score
        elif n == "eyeBlinkRight":
            right_raw = cat.score

    # EMA
    left_s  = _ema(left_raw,  _prev_left,  EMA_ALPHA)
    right_s = _ema(right_raw, _prev_right, EMA_ALPHA)
    _prev_left, _prev_right = left_s, right_s

    # 히스테리시스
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
        "left_raw": float(left_raw),
        "right_raw": float(right_raw),
        "left_closed": bool(_left_closed_state),
        "right_closed": bool(_right_closed_state),
        "proc_ms": int((time.perf_counter() - t0) * 1000),
    }

# ==============================
# Named Pipe 서버 (TX/RX 분리)
# ==============================
def create_pipe_inbound(name: str):
    # 서버가 읽기 전용 (클라가 쓰는 쪽)
    return win32pipe.CreateNamedPipe(
        name,
        win32pipe.PIPE_ACCESS_INBOUND,  # READ ONLY (server)
        win32pipe.PIPE_TYPE_BYTE | win32pipe.PIPE_WAIT,
        1, 65536, 65536, 0, None,
    )

def create_pipe_outbound(name: str):
    # 서버가 쓰기 전용 (클라가 읽는 쪽)
    return win32pipe.CreateNamedPipe(
        name,
        win32pipe.PIPE_ACCESS_OUTBOUND,  # WRITE ONLY (server)
        win32pipe.PIPE_TYPE_BYTE | win32pipe.PIPE_WAIT,
        1, 65536, 65536, 0, None,
    )

def run_server(base: str, tx_suf: str, rx_suf: str):
    pipe_tx_name = f"{base}{tx_suf}"
    pipe_rx_name = f"{base}{rx_suf}"

    print(f"[INFO] TX pipe (C++ -> Py): {pipe_tx_name}")
    print(f"[INFO] RX pipe (Py -> C++): {pipe_rx_name}")

    try:
        while True:
            # 파이프 생성
            print("[INFO] Creating pipes...")
            pipe_tx = create_pipe_inbound(pipe_tx_name)
            pipe_rx = create_pipe_outbound(pipe_rx_name)

            try:
                print("[INFO] Waiting for client on TX...")
                win32pipe.ConnectNamedPipe(pipe_tx, None)
                print("[INFO] TX connected.")

                print("[INFO] Waiting for client on RX...")
                win32pipe.ConnectNamedPipe(pipe_rx, None)
                print("[INFO] RX connected.")
            except KeyboardInterrupt:
                print("\n[INFO] Server stopped by user (Ctrl+C).")
                try:
                    win32file.CloseHandle(pipe_tx)
                except Exception:
                    pass
                try:
                    win32file.CloseHandle(pipe_rx)
                except Exception:
                    pass
                break
            except pywintypes.error as e:
                print(f"[WARN] Connect error: {e} (winerror={getattr(e,'winerror','?')}). Recreating pipes...")
                try:
                    win32file.CloseHandle(pipe_tx)
                except Exception:
                    pass
                try:
                    win32file.CloseHandle(pipe_rx)
                except Exception:
                    pass
                continue

            print("[INFO] Client connected on both pipes.")

            # 통신 루프
            while True:
                try:
                    # [길이4] + [본문]
                    raw_len = read_exact(pipe_tx, 4)
                    msg_len = struct.unpack("<I", raw_len)[0]
                    data = read_exact(pipe_tx, msg_len)

                    # [헤더길이4] + [헤더JSON] + [raw 이미지]
                    header_len = struct.unpack("<I", data[:4])[0]
                    header = json.loads(data[4 : 4 + header_len].decode("utf-8"))
                    img_bytes = data[4 + header_len :]

                    w = int(header.get("w", 0))
                    h = int(header.get("h", 0))

                    # 프레임 처리
                    res = process_frame(img_bytes, w, h)

                    # 타임스탬프/시퀀스 에코 + 서버 시각
                    res["client_ts"] = header.get("ts")
                    res["seq"]       = header.get("seq")
                    res["server_ts"] = int(time.time() * 1000)

                    out = json.dumps(res).encode("utf-8")
                    win32file.WriteFile(pipe_rx, struct.pack("<I", len(out)) + out)

                except KeyboardInterrupt:
                    print("\n[INFO] Server stopped by user (Ctrl+C).")
                    try:
                        win32file.CloseHandle(pipe_tx)
                    except Exception:
                        pass
                    try:
                        win32file.CloseHandle(pipe_rx)
                    except Exception:
                        pass
                    return
                except pywintypes.error as e:
                    print(f"[WARN] Win32 error: {e} (winerror={getattr(e, 'winerror', '?')}) -> resetting pipes...")
                    break
                except Exception as e:
                    print(f"[WARN] Error: {e} -> resetting pipes...")
                    break

            # 재접속 준비
            try:
                win32file.CloseHandle(pipe_tx)
            except Exception:
                pass
            try:
                win32file.CloseHandle(pipe_rx)
            except Exception:
                pass

    except KeyboardInterrupt:
        print("\n[INFO] Server terminated by Ctrl+C.")

# ==============================
# 엔트리포인트
# ==============================
if __name__ == "__main__":
    run_server(args.pipe_base, args.tx_suffix, args.rx_suffix)