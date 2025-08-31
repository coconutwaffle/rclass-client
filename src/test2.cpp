#include <iostream>
#include <iomanip>
#include <chrono>
#include <array>
#include <vector>

#include <opencv2/opencv.hpp>
#include <dlib/opencv.h>
#include <dlib/image_processing.h>
#include <dlib/image_processing/frontal_face_detector.h>

#include <onnxruntime_cxx_api.h>

using namespace std;

// 시간 문자열 (CLI 로그용)
static string now_time_string() {
    using namespace std::chrono;
    auto now = system_clock::now();
    auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    time_t tt = system_clock::to_time_t(now);
    std::tm lt;
#if defined(_WIN32)
    localtime_s(&lt, &tt);
#else
    localtime_r(&tt, &tt);
#endif
    ostringstream oss;
    oss << put_time(&lt, "%H:%M:%S") << '.' << setw(3) << setfill('0') << ms.count();
    return oss.str();
}

// dlib 68점 중 시작 인덱스(왼 36, 오른 42)에서 눈 ROI 만들기
static cv::Rect eyeRectFromLandmarks(const dlib::full_object_detection& shape, int start_idx) {
    float minx=1e9, miny=1e9, maxx=-1e9, maxy=-1e9;
    for (int i = 0; i < 6; ++i) {
        auto p = shape.part(start_idx + i);
        minx = min<float>(minx, p.x());
        miny = min<float>(miny, p.y());
        maxx = max<float>(maxx, p.x());
        maxy = max<float>(maxy, p.y());
    }
    int w = (int)(maxx - minx);
    int h = (int)(maxy - miny);
    int pad = (int)(0.2f * std::max(w, h)); // 살짝 패딩
    return cv::Rect((int)minx - pad, (int)miny - pad, w + 2*pad, h + 2*pad);
}

// BGR HWC → NCHW float32 (32x32)  [모델 입력: 1x3x32x32, BGR 기준]
static void bgrHWC_to_nchw32_keepBGR(const cv::Mat& bgr, std::vector<float>& out) {
    cv::Mat resized; cv::resize(bgr, resized, cv::Size(32,32));
    resized.convertTo(resized, CV_32F, 1.0f/255.0f);

    out.resize(3 * 32 * 32);
    const int plane = 32 * 32;
    for (int y = 0; y < 32; ++y) {
        const cv::Vec3f* row = resized.ptr<cv::Vec3f>(y);
        for (int x = 0; x < 32; ++x) {
            const cv::Vec3f v = row[x]; // (B,G,R)
            out[0*plane + y*32 + x] = v[0]; // B
            out[1*plane + y*32 + x] = v[1]; // G
            out[2*plane + y*32 + x] = v[2]; // R
        }
    }
}

// ===== main 대신 test2() 사용 =====
int test2() {
    // 절대경로 (질문에서 제공한 경로)
    const char*    predictor_path = "D:/shin/project/Rclass/control/models/shape_predictor_68_face_landmarks.dat";
    const wchar_t* onnx_path      = L"D:/shin/project/Rclass/control/models/public/open-closed-eye-0001/open-closed-eye.onnx";

    // dlib 초기화
    dlib::frontal_face_detector detector = dlib::get_frontal_face_detector();
    dlib::shape_predictor sp;
    try {
        dlib::deserialize(predictor_path) >> sp;
    } catch (std::exception& e) {
        std::cerr << "Failed to load shape predictor: " << e.what() << std::endl;
        return 1;
    }

    // ONNX Runtime 초기화
    Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "eye");
    Ort::SessionOptions so;
    so.SetIntraOpNumThreads(1);
    so.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_EXTENDED);

    Ort::Session session(env, onnx_path, so);

    Ort::AllocatorWithDefaultOptions allocator;
    auto input_name  = session.GetInputNameAllocated(0, allocator);
    auto output_name = session.GetOutputNameAllocated(0, allocator);

    // 🔧 외부 버퍼 텐서 생성을 위한 메모리 정보 (CreateTensor 오버로드 매칭)
    Ort::MemoryInfo memory_info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

    // 카메라
    cv::VideoCapture cap(0);
    if (!cap.isOpened()) {
        std::cerr << "Cannot open camera\n";
        return 1;
    }

    int closedCounter = 0;
    const int CLOSED_FRAMES = 5;

    std::cout << std::fixed << std::setprecision(3);

    while (true) {
        cv::Mat frame;
        if (!cap.read(frame)) break;

        cv::Mat gray; cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
        dlib::cv_image<unsigned char> cimg(gray);
        auto faces = detector(cimg);

        bool hasFace = false;
        float avgOpen = 1.0f;
        int eyes = 0;

        for (auto& f : faces) {
            dlib::full_object_detection shape = sp(cimg, f);
            if (shape.num_parts() != 68) continue;

            std::array<int,2> starts{36, 42}; // 왼/오른 눈
            float sumOpen = 0.0f;

            for (int s : starts) {
                cv::Rect r = eyeRectFromLandmarks(shape, s);
                r &= cv::Rect(0,0,frame.cols,frame.rows);
                if (r.width < 8 || r.height < 8) continue;

                cv::Mat roi = frame(r).clone(); // BGR
                std::vector<float> input;
                bgrHWC_to_nchw32_keepBGR(roi, input);

                // 입력 텐서 (외부 버퍼 사용)
                std::array<int64_t,4> ishape{1, 3, 32, 32};
                Ort::Value inTensor = Ort::Value::CreateTensor<float>(
                    memory_info,
                    input.data(),
                    input.size(),
                    ishape.data(),
                    ishape.size()
                );

                const char* inNames[]  = { input_name.get() };
                const char* outNames[] = { output_name.get() };
                auto outs = session.Run(Ort::RunOptions{nullptr}, inNames, &inTensor, 1, outNames, 1);

                float* scores = outs.front().GetTensorMutableData<float>();
                // 출력: [p_open, p_closed] (softmax)
                float p_open   = scores[0];
                float p_closed = scores[1];
                bool closed = (p_closed > p_open);

                sumOpen += (closed ? 0.0f : 1.0f);
                eyes++;

                // 시각화
                cv::rectangle(frame, r, (closed ? cv::Scalar(0,0,255) : cv::Scalar(0,255,0)), 2);
                cv::putText(frame, (closed ? "CLOSED" : "OPEN"),
                            {r.x, r.y - 6}, cv::FONT_HERSHEY_SIMPLEX, 0.6,
                            (closed ? cv::Scalar(0,0,255) : cv::Scalar(0,255,0)), 2);
            }

            if (eyes > 0) avgOpen = sumOpen / eyes;
            hasFace = true;
            break; // 첫 얼굴만
        }

        std::string status = "NoFace";
        if (hasFace && eyes > 0) {
            bool bothClosed = (avgOpen < 0.5f);
            if (bothClosed) ++closedCounter; else closedCounter = 0;
            status = (closedCounter >= CLOSED_FRAMES) ? "EYES CLOSED" : "EYES OPEN";

            cv::putText(frame, "Status: " + status, {20,40}, cv::FONT_HERSHEY_SIMPLEX, 1.0,
                        (status=="EYES CLOSED" ? cv::Scalar(0,0,255) : cv::Scalar(0,255,0)), 2);

            std::cout << "[" << now_time_string() << "] "
                      << "status=" << status
                      << " avgOpen=" << avgOpen
                      << " closedFrames=" << closedCounter << "\n";
        } else {
            closedCounter = 0;
            cv::putText(frame, "No face detected", {20,40},
                        cv::FONT_HERSHEY_SIMPLEX, 1.0, {0,255,255}, 2);
        }

        cv::imshow("ONNX Eye State", frame);
        int k = cv::waitKey(1);
        if (k == 27 || k == 'q') break; // ESC / q
    }

    return 0;
}
