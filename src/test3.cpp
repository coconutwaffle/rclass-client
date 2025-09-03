#include <windows.h>
#include <iostream>
#include <string>
#include <vector>
#include <opencv2/opencv.hpp>
#include <json.hpp>
#include <iomanip>


using json = nlohmann::json;
// ANSI 색상 코드
#define RESET   "\033[0m"
#define RED     "\033[31m"
#define GREEN   "\033[32m"
#define YELLOW  "\033[33m"

void print_eye_status(const json& j) {
    static bool header_printed = false;
    if (!header_printed) {
        std::cout << std::fixed << std::setprecision(3);
        std::cout << std::setw(15) << "Left"
                  << std::setw(20) << "Right"
                  << std::endl;
        header_printed = true;
    }

    if (j.contains("no_face") && j["no_face"].get<bool>() == true) {
        std::cout << std::setw(15) << (YELLOW "NOFACE" RESET)
                  << std::setw(20) << (YELLOW "NOFACE" RESET)
                  << std::endl;
        return;
    }

    float left  = j.value("left", 0.0f);
    float right = j.value("right", 0.0f);
    bool left_closed  = j.value("left_closed", false);
    bool right_closed = j.value("right_closed", false);

    std::string left_state  = left_closed  ? (RED "close" RESET) : (GREEN "open " RESET);
    std::string right_state = right_closed ? (RED "close" RESET) : (GREEN "open " RESET);

    // "open(0.123)" 형식으로 출력
    std::ostringstream left_str, right_str;
    left_str  << left_state  << "(" << std::fixed << std::setprecision(3) << left  << ")";
    right_str << right_state << "(" << std::fixed << std::setprecision(3) << right << ")";

    std::cout << std::setw(15) << left_str.str()
              << std::setw(20) << right_str.str()
              << std::endl;
}



int test3() {
    HANDLE hPipe = CreateFileA(
        R"(\\.\pipe\blinkpipe)",
        GENERIC_READ | GENERIC_WRITE,
        0, NULL, OPEN_EXISTING, 0, NULL
    );
    if (hPipe == INVALID_HANDLE_VALUE) {
        std::cerr << "Failed to connect to pipe\n";
        return 1;
    }
    std::cout << "Connected to Python server.\n";

    cv::VideoCapture cap(0);
    cv::Mat frame;

    while (cap.read(frame)) {
        // JSON 헤더 준비
        json header;
        header["w"] = frame.cols;
        header["h"] = frame.rows;
        std::string header_str = header.dump();
        std::vector<uint8_t> header_bytes(header_str.begin(), header_str.end());

        // [헤더길이(4바이트)] + [헤더] + [이미지]
        std::vector<uint8_t> payload;
        uint32_t header_len = static_cast<uint32_t>(header_bytes.size());
        payload.resize(4 + header_len + frame.total() * frame.elemSize());
        memcpy(payload.data(), &header_len, 4);
        memcpy(payload.data() + 4, header_bytes.data(), header_len);
        memcpy(payload.data() + 4 + header_len, frame.data, frame.total() * frame.elemSize());

        // 전체 메시지 = 길이(4바이트) + payload
        uint32_t msg_len = static_cast<uint32_t>(payload.size());
        DWORD written;
        WriteFile(hPipe, &msg_len, 4, &written, NULL);
        WriteFile(hPipe, payload.data(), msg_len, &written, NULL);

        // 응답 읽기
        uint32_t res_len;
        DWORD read;
        ReadFile(hPipe, &res_len, 4, &read, NULL);
        std::vector<uint8_t> res_buf(res_len);
        ReadFile(hPipe, res_buf.data(), res_len, &read, NULL);

        // JSON 파싱
        auto j = json::parse(res_buf.begin(), res_buf.end());

        print_eye_status(j);
    }

    CloseHandle(hPipe);
    return 0;
}
