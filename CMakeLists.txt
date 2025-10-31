cmake_minimum_required(VERSION 3.15)
project(MyMediasoupAPI LANGUAGES CXX)

# --- 1) Compiler/Runtime/Encoding Options ---
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(CheckCXXCompilerFlag)

add_compile_options(/utf-8 /w /EHsc /GR)
add_definitions(
  -DWIN32 -D_WINDOWS -DWIN32_LEAN_AND_MEAN -DNOMINMAX
  -D_UNICODE -DUNICODE
  -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00
  -DWEBRTC_WIN
)

set(OUTPUT_DIR ${CMAKE_BINARY_DIR}/bin/)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${OUTPUT_DIR})
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${OUTPUT_DIR})
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${OUTPUT_DIR})

# --- 2) Path Settings ---
if(NOT DEFINED WEBRTC_SRC OR NOT DEFINED WEBRTC_OUT)
    message(FATAL_ERROR "You must set -DWEBRTC_SRC and -DWEBRTC_OUT when running CMake.")
endif()
set(WIN_SDK_LIBS
    msdmo dmoguids strmiids wmcodecdspuuid amstrmid mfplat mf mfuuid
    winmm ws2_32 iphlpapi secur32 crypt32 dbghelp
    ole32 oleaut32 uuid user32 gdi32 bcrypt advapi32 shell32
    Shcore Dwmapi
)
set(THIRD_PARTY_DIR ${CMAKE_SOURCE_DIR}/../third_party)
file(GLOB_RECURSE WEBRTC_LIBS "${WEBRTC_OUT}/obj/*.lib")
file(GLOB_RECURSE OPENCV "${CMAKE_SOURCE_DIR}/../out/${CMAKE_BUILD_TYPE}/opencv/x64/vc17/staticlib/*.lib")

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_definitions(-DCONTROL_DEBUG)
endif()


# --- 3) Include Paths ---
include_directories(
    include
    ${WEBRTC_SRC}
    ${WEBRTC_OUT}/gen # <-- GN이 생성한 헤더들
    ${WEBRTC_SRC}/third_party/abseil-cpp
    ${WEBRTC_SRC}/third_party/libyuv/include
    ${WEBRTC_SRC}/third_party/jsoncpp/source/include
    ${THIRD_PARTY_DIR}/socket.io-client-cpp/src/
    ${THIRD_PARTY_DIR}/libmediasoupclient/include
    ${THIRD_PARTY_DIR}/libmediasoupclient/build/_deps/libsdptransform-src/include
    ${THIRD_PARTY_DIR}/opencv/build/install/include
)

# --- 4) Link Directories ---
link_directories(
    ${WEBRTC_OUT}/obj
)

# --- 6) Requester (STATIC Library using BoringSSL) ---
add_library(requester STATIC 
    src/sio/socket_request.cpp
    include/sio/json_message.hpp
)
target_include_directories(requester
    PRIVATE
        "${THIRD_PARTY_DIR}/socket.io-client-cpp/src"
        "${WEBRTC_SRC}/third_party/boringssl/src/include"
)

# --- detect_eyse (Static Library) ---
add_library(detect_eyse STATIC 
    src/eye_detector/detect_eyes.cpp
)

target_include_directories(detect_eyse
    PUBLIC
        include
)
target_link_libraries(detect_eyse
    PUBLIC
        ${OPENCV}
)

target_compile_definitions(requester PUBLIC BUILD_STATIC_LIB)

# API import
add_library(MyMediasoupAPI STATIC
    src/track_manager/LocalTrackManager.cpp
    src/track_manager/capturer_track_source.cpp
    src/track_manager/opencv_track_source.cpp
    src/track_manager/winrt_track_source.cpp
    src/track_manager/OpenCvCameraList.cpp
    src/track_manager/audio_playout_sink.cpp
    src/qt/raw_frame.cpp
    src/room/room_client.cpp
)
# --- WinRT Capture static lib ---
add_library(winrt_capture STATIC
    src/winrt_capture/winrt_capture.cpp
    src/winrt_capture/dwm_capture.cpp
    src/winrt_capture/capture_targets.cpp
    src/winrt_capture/gpu_manager.cpp
    src/winrt_capture/d3d_device_factory.cpp
)
add_library(audio_capture STATIC
    src/audio_capture/custom_audio_source.cpp
)
target_include_directories(winrt_capture PUBLIC include)
target_link_libraries(winrt_capture PRIVATE
    windowsapp
    d3d11
    dxgi
    runtimeobject
    ${OPENCV}
)

target_compile_definitions(MyMediasoupAPI PRIVATE EXPORT)

# --- Link MyMediasoupAPI Dependencies ---
target_link_libraries(MyMediasoupAPI
    PUBLIC
    ${WEBRTC_LIBS}
    ${WIN_SDK_LIBS}
    "${CMAKE_SOURCE_DIR}/../builds/${CMAKE_BUILD_TYPE}/mediasoup/mediasoupclient.lib"
    "${CMAKE_SOURCE_DIR}/../builds/${CMAKE_BUILD_TYPE}/mediasoup/_deps/libsdptransform-build/sdptransform.lib"
    "${CMAKE_SOURCE_DIR}/../builds/${CMAKE_BUILD_TYPE}/socketio/sioclient_tls.lib"
    ${OPENCV}
    detect_eyse
    winrt_capture
    requester
    audio_capture
)

# --- 8) Executables ---

#API test
file(GLOB TEST_SOURCES
    src/test/*.cpp
)
add_executable(api_test
    ${TEST_SOURCES}
)
target_link_libraries(api_test
    PRIVATE
    MyMediasoupAPI
)

# === Python Mediapipe server 빌드 (PyInstaller via venv) ===
set(PY_MP_DIR "${CMAKE_SOURCE_DIR}/python-mediapipe")
set(PY_VENV_DIR "${PY_MP_DIR}/.venv")
set(PY_VENV_PY "${PY_MP_DIR}/.venv/Scripts/python.exe")
set(PY_DIST_EXE "${PY_MP_DIR}/dist/mediapipe_server.exe")
set(PY_MODEL    "${PY_MP_DIR}/face_landmarker.task")

find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_custom_command(
    OUTPUT "${PY_VENV_PY}"
    COMMAND "${Python3_EXECUTABLE}" -m venv "${PY_VENV_DIR}"
    COMMENT "Creating Python virtual environment at ${PY_VENV_DIR}"
)


add_custom_command(
    OUTPUT "${PY_DIST_EXE}"
    DEPENDS "${PY_VENV_PY}" "${PY_MP_DIR}/main.py" "${PY_MODEL}"
    COMMAND "${PY_VENV_PY}" -m pip install --upgrade -r "${PY_MP_DIR}/requirements.txt"
    COMMAND "${PY_VENV_PY}" -m PyInstaller --noconfirm --onefile 
            --name mediapipe_server
            --distpath "${PY_MP_DIR}/dist"
            --workpath "${PY_MP_DIR}/build"
            --specpath "${PY_MP_DIR}"
            "${PY_MP_DIR}/main.py"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PY_MODEL}" "${PY_MP_DIR}/dist/face_landmarker.task"
    WORKING_DIRECTORY "${PY_MP_DIR}"
    DEPENDS "${PY_MP_DIR}/main.py" "${PY_MODEL}"
    COMMENT "Building python-mediapipe mediapipe_server.exe with venv PyInstaller and copying model"
)

add_custom_target(py_mediapipe ALL DEPENDS "${PY_DIST_EXE}")
add_dependencies(py_mediapipe detect_eyse)

# C API export
# add_library(romm_client_api SHARED
#     src/export_c_api.cpp
# )
# target_link_libraries(romm_client_api
#     PRIVATE
#     MyMediasoupAPI
# )

#QT UI qt will use MyMediasoupAPI
find_package(Qt6 REQUIRED COMPONENTS 
  Core Gui Qml Quick
  QuickControls2 Concurrent 
  Multimedia Sql
)
qt_standard_project_setup()

set(CMAKE_AUTORCC ON)

add_compile_definitions(QT_NO_KEYWORDS)

qt_add_executable(qt_app
  MANUAL_FINALIZATION
  qml/resources.qrc
  src/qt/main.cpp
  src/qt/qml_room_client.cpp
  src/qt/room_worker.cpp
  src/qt/audio_track_renderer.cpp
  include/qt/qml_room_client.hpp
  include/qt/room_worker.hpp
  include/qt/qml_group.hpp
  include/qt/qml_class.hpp
  include/qt/qml_class_time.hpp
  include/qt/video_track_renderer.hpp
  include/qt/audio_track_renderer.hpp
)

target_include_directories(qt_app PRIVATE
  include
)
# 6) Qt 라이브러리 링크
target_link_libraries(qt_app
  PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Qml
  Qt6::Quick
  Qt6::QuickControls2
  Qt6::Concurrent
  Qt6::Multimedia
  MyMediasoupAPI
)

set_target_properties(qt_app PROPERTIES QT_QML_MODULES "app")

qt_import_plugins(qt_app INCLUDE_BY_TYPE platforms INCLUDE qwindows)
qt_import_plugins(qt_app INCLUDE_BY_TYPE imageformats INCLUDE qico qjpeg)

qt_finalize_executable(qt_app)

add_custom_command(TARGET qt_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PY_DIST_EXE}"
        $<TARGET_FILE_DIR:qt_app>
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PY_MODEL}"
        $<TARGET_FILE_DIR:qt_app>
    COMMENT "Copy mediapipe_server.exe and model to qt_app output dir"
)