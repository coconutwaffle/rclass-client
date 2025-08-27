cmake_minimum_required(VERSION 3.15)
project(MyMediasoupAPI LANGUAGES CXX)

# --- 1) 컴파일러/런타임/인코딩 옵션 ---
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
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
file(GLOB_RECURSE WEBRTC_LIBS "${WEBRTC_OUT}/obj/*.lib")
file(GLOB_RECURSE OPENCV D:/shin/project/Rclass/lib/opencv/build/install/x64/vc17/staticlib/*.lib)
# --- 3) 포함 경로: 소스 루트 + gen + 서드파티 ---
include_directories(
    include
    ${WEBRTC_SRC}
    ${WEBRTC_OUT}/gen # <-- GN이 생성한 헤더들
    ${WEBRTC_SRC}/third_party/abseil-cpp
    ${WEBRTC_SRC}/third_party/libyuv/include
    ${WEBRTC_SRC}/third_party/jsoncpp/source/include
    D:/shin/project/Rclass/lib/socket.io-client-cpp/src/
    D:/shin/project/Rclass/lib/libmediasoupclient/include
    D:/shin/project/Rclass/lib/libmediasoupclient/build/_deps/libsdptransform-src/include
    D:/shin/project/Rclass/lib/opencv/build/install/include
)

# --- 4) webrtc.lib 링크 디렉터리 ---
link_directories(
    ${WEBRTC_OUT}/obj
)

# requster
add_library(requester SHARED
    src/socket_request.cpp
)
target_compile_definitions(requester PRIVATE EXPORT_CLASS)
# requster TLS 옵션
option(USE_TLS "Use TLS (wss://) for socket.io" ON)
if(USE_TLS)
    message(STATUS "Linking with prebuilt sioclient_tls.lib")
    find_package(OpenSSL REQUIRED)

    target_link_libraries(requester
        PRIVATE
        "D:/shin/project/Rclass/lib/socket.io-client-cpp/build/sioclient_tls.lib"
        OpenSSL::SSL
        OpenSSL::Crypto
    )
else()
    message(STATUS "Linking with prebuilt sioclient.lib")
    target_link_libraries(requester
        PRIVATE
        "D:/shin/project/Rclass/lib/socket.io-client-cpp/build/sioclient.lib"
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
)
target_compile_definitions(MyMediasoupAPI PRIVATE EXPORT_CLASS)

target_link_libraries(MyMediasoupAPI
    PUBLIC
    ${WEBRTC_LIBS}
    ${WIN_SDK_LIBS}
    D:/shin/project/Rclass/lib/libmediasoupclient/build/mediasoupclient.lib
    D:/shin/project/Rclass/lib/libmediasoupclient/build/_deps/libsdptransform-build/sdptransform.lib
    requester
    ${OPENCV}
)

#API test
add_executable(test 
    src/api_class_test.cpp
)
target_link_libraries(test
    PRIVATE
    MyMediasoupAPI
)