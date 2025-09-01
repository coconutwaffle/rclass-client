cmake_minimum_required(VERSION 3.15)
project(MyMediasoupAPI LANGUAGES CXX)

# --- 1) 컴파일러/런타임/인코딩 옵션 ---
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(CheckCXXCompilerFlag)

add_compile_options(/utf-8 /w /EHsc /GR-)
add_definitions(
  -DWIN32 -D_WINDOWS -DWIN32_LEAN_AND_MEAN -DNOMINMAX
  -D_UNICODE -DUNICODE
  -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00
  -DWEBRTC_WIN
)


# --- 2) 경로 설정(환경에 맞게 수정) ---
if(NOT DEFINED WEBRTC_SRC OR NOT DEFINED WEBRTC_OUT)
    message(FATAL_ERROR "You must set -DWEBRTC_SRC and -DWEBRTC_OUT when running CMake.")
endif()
set(WIN_SDK_LIBS
    # MediaFoundation / DMO / DirectShow
    msdmo dmoguids strmiids wmcodecdspuuid amstrmid mfplat mf mfuuid
    # 네트워킹/보안/기본 Win32
    winmm ws2_32 iphlpapi secur32 crypt32 dbghelp
    ole32 oleaut32 uuid user32 gdi32 bcrypt advapi32 shell32
)
set(THIRD_PARTY_DIR D:/shin/project/Rclass/lib)

file(GLOB_RECURSE WEBRTC_LIBS "${WEBRTC_OUT}/obj/*.lib")
file(GLOB_RECURSE OPENCV ${THIRD_PARTY_DIR}/opencv/build/install/x64/vc17/staticlib/*.lib)


# --- 3) 포함 경로: 소스 루트 + gen + 서드파티 ---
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

# --- 4) webrtc.lib 링크 디렉터리 ---
link_directories(
    ${WEBRTC_OUT}/obj
)

# requster
add_library(requester SHARED
    src/socket_request.cpp
)
target_compile_definitions(requester PRIVATE EXPORT)
# requster TLS 옵션
option(USE_TLS "Use TLS (wss://) for socket.io" ON)
if(USE_TLS)
    message(STATUS "Linking with prebuilt sioclient_tls.lib")
    find_package(OpenSSL REQUIRED)

    target_link_libraries(requester
        PRIVATE
        "${THIRD_PARTY_DIR}/socket.io-client-cpp/build/sioclient_tls.lib"
        OpenSSL::SSL
        OpenSSL::Crypto
    )
else()
    message(STATUS "Linking with prebuilt sioclient.lib")
    target_link_libraries(requester
        PRIVATE
        "${THIRD_PARTY_DIR}/socket.io-client-cpp/build/sioclient.lib"
    )
endif()

# requester test
add_executable(socket_test src/socket_test.cpp)
target_link_libraries(socket_test
    PRIVATE
    requester
)




# API import
add_library(MyMediasoupAPI SHARED
    src/room_client.cpp
    src/LocalTrackManager.cpp
    src/raw_frame.cpp
)
target_compile_definitions(MyMediasoupAPI PRIVATE EXPORT)

target_link_libraries(MyMediasoupAPI
    PUBLIC
    ${WEBRTC_LIBS}
    ${WIN_SDK_LIBS}
    ${THIRD_PARTY_DIR}/libmediasoupclient/build/mediasoupclient.lib
    ${THIRD_PARTY_DIR}/libmediasoupclient/build/_deps/libsdptransform-build/sdptransform.lib
    requester
    ${OPENCV}
)

#API test
# add_executable(api_test
#     src/api_class_test.cpp
# )
# target_link_libraries(api_test
#     PRIVATE
#     MyMediasoupAPI
# )
set(dlib_root D:/shin/project/Rclass/lib/dlib)
add_subdirectory(${dlib_root} ${CMAKE_CURRENT_BINARY_DIR}/dlib_build)

set(ONN_ROOT D:/shin/project/Rclass/lib/onnxruntime-win-x64-1.22.0)
add_executable(detect_eyse
    src/detect_eyes.cpp
    src/test1.cpp
    src/test2.cpp
)
target_link_directories(detect_eyse PRIVATE
    ${ONN_ROOT}/lib
)
target_include_directories(detect_eyse PRIVATE
    include
    ${ONN_ROOT}/include
)
target_link_libraries(detect_eyse
    PRIVATE
    MyMediasoupAPI
    dlib::dlib
    onnxruntime
)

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
  Multimedia
)
qt_standard_project_setup()

set(CMAKE_AUTORCC ON)

add_compile_definitions(QT_NO_KEYWORDS)

qt_add_executable(main
  MANUAL_FINALIZATION
  src/main.cpp
  qml/resources.qrc
  src/qml_room_client.cpp
  src/room_worker.cpp
  src/audio_track_renderer.cpp
  include/qml_room_client.hpp
  include/room_worker.hpp
  include/qml_group.hpp
  include/video_track_renderer.hpp
  include/audio_track_renderer.hpp
)

target_include_directories(main PRIVATE
  include
)
# 6) Qt 라이브러리 링크
target_link_libraries(main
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

set_target_properties(main PROPERTIES QT_QML_MODULES "app")

qt_import_plugins(main INCLUDE_BY_TYPE platforms INCLUDE qwindows)
qt_import_plugins(main INCLUDE_BY_TYPE imageformats INCLUDE qico qjpeg)

qt_finalize_executable(main)