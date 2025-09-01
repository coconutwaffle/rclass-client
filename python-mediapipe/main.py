import json
import struct
import sys
import numpy as np
import win32pipe, win32file, pywintypes
import mediapipe as mp
from mediapipe.tasks import python as mp_tasks
from mediapipe.tasks.python.vision import FaceLandmarker, FaceLandmarkerOptions, RunningMode

# ======================================
# Face Landmarker 초기화
# ======================================
base_opts = mp_tasks.BaseOptions(model_asset_path="face_landmarker.task")
options = FaceLandmarkerOptions(
    base_options=base_opts,
    running_mode=RunningMode.IMAGE,
    output_face_blendshapes=True,
    num_faces=1,
)
landmarker = FaceLandmarker.create_from_options(options)


# ======================================
# 프레임 처리 함수
# ======================================
def process_frame(img_bytes: bytes, w: int, h: int):
    arr = np.frombuffer(img_bytes, dtype=np.uint8).reshape(h, w, 3)
    mp_img = mp.Image(image_format=mp.ImageFormat.SRGB, data=arr)

    res = landmarker.detect(mp_img)

    # 얼굴 인식 실패
    if not res.face_blendshapes or len(res.face_blendshapes) == 0:
        return {"no_face": True}

    left = right = 0.0
    for cat in res.face_blendshapes[0]:
        if cat.category_name == "eyeBlinkLeft":
            left = cat.score
        elif cat.category_name == "eyeBlinkRight":
            right = cat.score

    return {
        "no_face": False,
        "left": left,
        "right": right,
        "left_closed": left > 0.35,
        "right_closed": right > 0.35,
    }


# ======================================
# Named Pipe 서버
# ======================================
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
                    raw_len = win32file.ReadFile(pipe, 4)[1]
                    msg_len = struct.unpack("<I", raw_len)[0]
                    data = win32file.ReadFile(pipe, msg_len)[1]

                    header_len = struct.unpack("<I", data[:4])[0]
                    header = json.loads(data[4: 4 + header_len].decode("utf-8"))
                    img_bytes = data[4 + header_len:]

                    res = process_frame(img_bytes, header["w"], header["h"])
                    out = json.dumps(res).encode("utf-8")
                    win32file.WriteFile(pipe, struct.pack("<I", len(out)) + out)

                except KeyboardInterrupt:
                    print("\n[INFO] Server stopped by user (Ctrl+C).")
                    return
                except Exception as e:
                    print(f"[WARN] Error: {e}, resetting pipe...")
                    break

            try:
                win32file.CloseHandle(pipe)
            except Exception:
                pass

    except KeyboardInterrupt:
        print("\n[INFO] Server terminated by Ctrl+C.")


# ======================================
# 메인 실행
# ======================================
if __name__ == "__main__":
    pipe_name = sys.argv[1] if len(sys.argv) > 1 else "blinkpipe"
    run_server(pipe_name)
