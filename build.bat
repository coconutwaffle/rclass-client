setlocal
@echo off
REM ======================================
REM 경로/버전 환경 변수
REM ======================================
set LIB_ROOT=D:/shin/project/Rclass/lib
set LIBMS_DIR=%LIB_ROOT%/libmediasoupclient

set WEBRTC_SRC=%LIB_ROOT%/webrtc-checkout/src
set WEBRTC_OUT=%WEBRTC_SRC%/out/m120_clang
set LLVM_BIN=%WEBRTC_SRC%/third_party/llvm-build/Release+Asserts/bin

set MSVC_VER=14.38.33130
set WINSDK_VER=10.0.22621.0
set WIN_SDK_BIN=C:/Program Files (x86)/Windows Kits/10/bin/%WINSDK_VER%/x64

REM (참고용 include 경로 – CXXFLAGS에 반영)
set MSVC_INC="C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Tools/MSVC/%MSVC_VER%/include"
set MSVC_AUX="C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/VS/include"
set SDK_UCRT="C:/Program Files (x86)/Windows Kits/10/include/%WINSDK_VER%/ucrt"
set SDK_UM="C:/Program Files (x86)/Windows Kits/10/include/%WINSDK_VER%/um"
set SDK_SHARED="C:/Program Files (x86)/Windows Kits/10/include/%WINSDK_VER%/shared"
set SDK_WINRT="C:/Program Files (x86)/Windows Kits/10/include/%WINSDK_VER%/winrt"
set SDK_CPPWINRT="C:/Program Files (x86)/Windows Kits/10/include/%WINSDK_VER%/cppwinrt"

REM ================================
REM 빌드 디렉터리 준비
REM ================================
if not exist build (
    mkdir build
)

REM ================================
REM CMake configure (clang-cl + lld-link)
REM ================================
set CXXFLAGS=-fmsc-version=1934 /EHsc ^
 \"-imsvcC:/Program Files/Microsoft Visual Studio/2022/Community/VC/Tools/MSVC/%MSVC_VER%/include\" ^
 \"-imsvcC:/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/VS/include\" ^
 \"-imsvcC:/Program Files (x86)/Windows Kits/10/include/%WINSDK_VER%/ucrt\" ^
 \"-imsvcC:/Program Files (x86)/Windows Kits/10/include/%WINSDK_VER%/um\" ^
 \"-imsvcC:/Program Files (x86)/Windows Kits/10/include/%WINSDK_VER%/shared\" ^
 \"-imsvcC:/Program Files (x86)/Windows Kits/10/include/%WINSDK_VER%/winrt\" ^
 \"-imsvcC:/Program Files (x86)/Windows Kits/10/include/%WINSDK_VER%/cppwinrt\"

REM ======================================
REM CMake Configure (Ninja + clang-cl + lld-link)
REM  - WEBRTC 경로는 원본 스크립트의
REM    LIBWEBRTC_INCLUDE_PATH / BINARY_PATH 로 매핑
REM ======================================
cmake -S . -B build -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER="%LLVM_BIN%/clang-cl.exe" ^
  -DCMAKE_CXX_COMPILER="%LLVM_BIN%/clang-cl.exe" ^
  -DCMAKE_LINKER="%LLVM_BIN%/lld-link.exe" ^
  -DCMAKE_AR="C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Tools/MSVC/%MSVC_VER%/bin/Hostx64/x64/lib.exe" ^
  -DCMAKE_RC_COMPILER="%WIN_SDK_BIN%/rc.exe" ^
  -DCMAKE_MT="%WIN_SDK_BIN%/mt.exe" ^
  -DCMAKE_MSVC_RUNTIME_LIBRARY="MultiThreaded" ^
  -DCMAKE_CXX_FLAGS="%CXXFLAGS%" ^
  -DWEBRTC_SRC="%WEBRTC_SRC%" ^
  -DWEBRTC_OUT="%WEBRTC_OUT%"


if errorlevel 1 (
    echo [ERROR] CMake configure failed!
    exit /b 1
)

REM ================================
REM Build (Release)
REM ================================
cmake --build build

if errorlevel 1 (
    echo [ERROR] Build failed!
    exit /b 1
)

echo.
echo =======================================
echo   Build complete!
echo =======================================

endlocal
pause
