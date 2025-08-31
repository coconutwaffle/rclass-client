#include <iostream>
#include <iomanip>
#include <chrono>
#include <opencv2/opencv.hpp>
#include <dlib/opencv.h>
#include <dlib/image_processing.h>
#include <dlib/image_processing/frontal_face_detector.h>

using namespace std;

// ---------- 시간 포맷터: HH:MM:SS.mmm ----------
static string now_time_string()
{
    using namespace std::chrono;
    auto now = system_clock::now();
    auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;

    std::time_t t = system_clock::to_time_t(now);
    std::tm local_tm;
#if defined(_WIN32)
    localtime_s(&local_tm, &t);
#else
    localtime_r(&t, &local_tm);
#endif
    std::ostringstream oss;
    oss << std::put_time(&local_tm, "%H:%M:%S") << '.'
        << std::setw(3) << std::setfill('0') << ms.count();
    return oss.str();
}

static double euclideanDist(const cv::Point2f &a, const cv::Point2f &b)
{
    return cv::norm(a - b);
}

static double eyeAspectRatio(const vector<cv::Point2f> &eye)
{
    double A = euclideanDist(eye[1], eye[5]); // p2-p6
    double B = euclideanDist(eye[2], eye[4]); // p3-p5
    double C = euclideanDist(eye[0], eye[3]); // p1-p4
    return (A + B) / (2.0 * C + 1e-6);
}

int test1()
{
    const char predictor_path[] = "D:/shin/project/Rclass/control/models/shape_predictor_68_face_landmarks.dat";

    const double EYE_CLOSED_THRESH = 0.21; // 필요시 0.18~0.25 사이로 튜닝
    const int EYE_CLOSED_FRAMES = 5;       // 이 프레임수 이상 연속으로 낮으면 '감김'
    const int SMOOTHING_WIN = 3;           // 소규모 이동평균으로 노이즈 완화

    // dlib 초기화
    dlib::frontal_face_detector detector = dlib::get_frontal_face_detector();
    dlib::shape_predictor sp;
    dlib::deserialize(predictor_path) >> sp;

    // 카메라 열기
    cv::VideoCapture cap(0);
    if (!cap.isOpened())
    {
        cerr << "Failed to open camera\n";
        return 1;
    }
    cap.set(cv::CAP_PROP_FRAME_WIDTH, 1280);
    cap.set(cv::CAP_PROP_FRAME_HEIGHT, 720);

    int closedCounter = 0;
    std::deque<double> earHistory;

    // FPS 측정(선택): 최근 30프레임 평균
    const int FPS_WIN = 30;
    std::deque<double> timeStamps; // seconds

    cout << fixed << setprecision(3);

    while (true)
    {
        auto t0 = std::chrono::high_resolution_clock::now();

        cv::Mat frame;
        if (!cap.read(frame))
            break;

        cv::Mat gray;
        cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);

        dlib::cv_image<unsigned char> cimg(gray);
        std::vector<dlib::rectangle> faces = detector(cimg);

        double avgEAR = 0.0;
        bool hasFace = false;

        for (auto &face : faces)
        {
            dlib::full_object_detection shape = sp(cimg, face);
            if (shape.num_parts() != 68)
                continue;

            // 68점 -> 왼/오른 눈 좌표 추출
            vector<cv::Point2f> leftEye, rightEye;
            for (int i = 36; i <= 41; ++i)
                leftEye.emplace_back(shape.part(i).x(), shape.part(i).y());
            for (int i = 42; i <= 47; ++i)
                rightEye.emplace_back(shape.part(i).x(), shape.part(i).y());

            double leftEAR = eyeAspectRatio(leftEye);
            double rightEAR = eyeAspectRatio(rightEye);
            avgEAR = (leftEAR + rightEAR) * 0.5;
            hasFace = true;

            // 시각화
            for (auto &p : leftEye)
                cv::circle(frame, p, 2, {0, 255, 0}, -1);
            for (auto &p : rightEye)
                cv::circle(frame, p, 2, {0, 255, 0}, -1);
            cv::rectangle(frame,
                          cv::Rect(cv::Point(face.left(), face.top()),
                                   cv::Point(face.right(), face.bottom())),
                          {255, 0, 0}, 2);
            break; // 가장 큰 얼굴 1개만 처리 (원하면 제거)
        }

        // EAR 스무딩
        string status = "No face";
        if (hasFace)
        {
            earHistory.push_back(avgEAR);
            if ((int)earHistory.size() > SMOOTHING_WIN)
            {
                // 오래된 값 제거 (FIX: pop_front가 맞음)
                earHistory.pop_front();
            }
            double smoothedEAR = 0.0;
            for (double v : earHistory)
                smoothedEAR += v;
            smoothedEAR /= std::max(1, (int)earHistory.size());

            // 닫힘/열림 판정
            bool isClosedNow = (smoothedEAR > 0.0 && smoothedEAR < EYE_CLOSED_THRESH);
            if (isClosedNow)
                ++closedCounter;
            else
                closedCounter = 0;

            status = (closedCounter >= EYE_CLOSED_FRAMES) ? "CLOSED" : "OPEN";

            cv::putText(frame, "EAR: " + to_string(smoothedEAR).substr(0, 5),
                        {20, 40}, cv::FONT_HERSHEY_SIMPLEX, 1.0, {255, 255, 255}, 2);
            cv::putText(frame, "EYES: " + status, {20, 80}, cv::FONT_HERSHEY_SIMPLEX, 1.2,
                        (status == "CLOSED") ? cv::Scalar(0, 0, 255) : cv::Scalar(0, 255, 0), 3);

            // ---------- CLI 로그 출력 ----------
            cout << "[" << now_time_string() << "] "
                 << "EAR=" << setprecision(3) << smoothedEAR
                 << "  STATUS=" << status
                 << "  closedFrames=" << closedCounter
                 << endl;
        }
        else
        {
            closedCounter = 0;
            earHistory.clear();
            cv::putText(frame, "No face detected", {20, 40},
                        cv::FONT_HERSHEY_SIMPLEX, 1.0, {0, 255, 255}, 2);

            // 얼굴 없을 때도 시간과 함께 로그
            cout << "[" << now_time_string() << "] "
                 << "No face detected"
                 << endl;
        }

        // FPS 계산(선택)
        auto t1 = std::chrono::high_resolution_clock::now();
        double tsec = std::chrono::duration<double>(t1.time_since_epoch()).count();
        timeStamps.push_back(tsec);
        if ((int)timeStamps.size() > FPS_WIN)
            timeStamps.pop_front();
        if (timeStamps.size() >= 2)
        {
            double fps = (timeStamps.size() - 1) / (timeStamps.back() - timeStamps.front() + 1e-9);
            cv::putText(frame, "FPS: " + to_string((int)std::round(fps)),
                        {20, 120}, cv::FONT_HERSHEY_SIMPLEX, 0.9, {200, 200, 200}, 2);
        }

        cv::imshow("Eye Closure Detection (EAR)", frame);
        int key = cv::waitKey(1);
        if (key == 27 || key == 'q')
            break; // ESC or q
    }

    return 0;
}
