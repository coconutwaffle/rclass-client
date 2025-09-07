// 표준 C++ / STL (없음)

// WebRTC Core
#include <api/audio_codecs/builtin_audio_encoder_factory.h>
#include <api/audio_codecs/builtin_audio_decoder_factory.h>
#include <api/video_codecs/builtin_video_encoder_factory.h>
#include <api/video_codecs/builtin_video_decoder_factory.h>
#include <modules/video_capture/video_capture_factory.h>
#include <pc/video_track_source.h>
#include <rtc_base/ref_counted_object.h>

// WebRTC Media
#include <media/base/video_broadcaster.h>

// Local
#include <LocalTrackManager.hpp>
#include <log.hpp>

// For OpenCV TrackSource
#include <thread>
#include <atomic>
#include <chrono>
#include "libyuv/convert.h"
#include "api/video/i420_buffer.h"
#include "common_video/include/video_frame_buffer_pool.h"
#include "rtc_base/timestamp_aligner.h"

class OpenCvTrackSource : public webrtc::VideoTrackSource {
public:
    static rtc::scoped_refptr<OpenCvTrackSource> Create(int device_index, int width, int height, int fps, std::shared_ptr<EyesDetector> idect) {
        auto cap = std::make_unique<cv::VideoCapture>(device_index);
        if (!cap->isOpened()) {
            LOGE("OpenCvTrackSource", "Failed to open camera with index: " << device_index);
            return nullptr;
        }
        cap->set(cv::CAP_PROP_FRAME_WIDTH, width);
        cap->set(cv::CAP_PROP_FRAME_HEIGHT, height);
        cap->set(cv::CAP_PROP_FPS, fps);

        return rtc::make_ref_counted<OpenCvTrackSource>(std::move(cap), width, height, fps, idect);
    }

    // rtc::VideoSourceInterface<webrtc::VideoFrame> implementation
    void AddOrUpdateSink(rtc::VideoSinkInterface<webrtc::VideoFrame>* sink,
                         const rtc::VideoSinkWants& wants) override {
        broadcaster_.AddOrUpdateSink(sink, wants);
    }

    void RemoveSink(rtc::VideoSinkInterface<webrtc::VideoFrame>* sink) override {
        broadcaster_.RemoveSink(sink);
    }

protected:
    explicit OpenCvTrackSource(std::unique_ptr<cv::VideoCapture> cap, int width, int height, int fps, std::shared_ptr<EyesDetector> idect)
        : webrtc::VideoTrackSource(/*remote=*/false),
          cap_(std::move(cap)),
          width_(width),
          height_(height),
          fps_(fps),
          running_(true),
          buffer_pool_(/*zero_initialize=*/false, /*max_number_of_buffers=*/16),
          idect_(idect) {
        capture_thread_ = std::thread(&OpenCvTrackSource::CaptureThread, this);
        LOGI("OpenCvTrackSource", "Capture thread started for camera");
    }

    ~OpenCvTrackSource() override {
        running_ = false;
        if (capture_thread_.joinable()) {
            capture_thread_.join();
        }
        LOGI("OpenCvTrackSource", "Capture thread stopped");
    }

private:
    void CaptureThread() {
        cv::Mat frame;
        while (running_) {
            if (!cap_->read(frame) || frame.empty()) {
                LOGE("OpenCvTrackSource", "Failed to read frame from camera");
                continue;
            }
            if (idect_) {
                idect_->onframe(frame);
            }
            if (!frame.isContinuous()) frame = frame.clone();
            
            if (frame.cols != width_ || frame.rows != height_) {
              cv::resize(frame, frame, cv::Size(width_, height_));
            }

            auto i420 = buffer_pool_.CreateI420Buffer(width_, height_);
            int r = libyuv::RGB24ToI420(
              frame.data, static_cast<int>(frame.step),
              i420->MutableDataY(), i420->StrideY(),
              i420->MutableDataU(), i420->StrideU(),
              i420->MutableDataV(), i420->StrideV(),
              frame.cols, frame.rows);
            if (r) { LOGE("OpenCvTrackSource", "RGB24ToI420 failed: " << r); continue; }

            int64_t ts_us = rtc::TimeMicros();;
            webrtc::VideoFrame vf = webrtc::VideoFrame::Builder()
              .set_video_frame_buffer(i420)
              .set_rotation(webrtc::kVideoRotation_0)
              .set_timestamp_us(ts_us)
              .build();

            broadcaster_.OnFrame(vf);
        }
    }
    
    rtc::VideoSourceInterface<webrtc::VideoFrame>* source() override { return this; }

    std::unique_ptr<cv::VideoCapture> cap_;
    const int width_;
    const int height_;
    const int fps_;
    std::atomic<bool> running_;
    std::thread capture_thread_;
    rtc::VideoBroadcaster broadcaster_;
    webrtc::VideoFrameBufferPool buffer_pool_;
    std::shared_ptr<EyesDetector> idect_;
};


class CapturerTrackSource : public webrtc::VideoTrackSource,
                            public rtc::VideoSinkInterface<webrtc::VideoFrame>
{
public:
  static rtc::scoped_refptr<CapturerTrackSource> Create(int device_index)
  {
    std::unique_ptr<webrtc::VideoCaptureModule::DeviceInfo> info(webrtc::VideoCaptureFactory::CreateDeviceInfo());
    if (!info)
    {
      return nullptr;
    }

    char device_name[256];
    char unique_name[256];
    if (info->GetDeviceName(device_index, device_name, sizeof(device_name),
                            unique_name, sizeof(unique_name)) != 0)
    {
      return nullptr;
    }

    rtc::scoped_refptr<webrtc::VideoCaptureModule> vcm =
        webrtc::VideoCaptureFactory::Create(unique_name);
    if (!vcm)
    {
      return nullptr;
    }

    return rtc::make_ref_counted<CapturerTrackSource>(std::move(vcm));
  }

  // rtc::VideoSourceInterface<webrtc::VideoFrame> implementation
  void AddOrUpdateSink(rtc::VideoSinkInterface<webrtc::VideoFrame> *sink,
                       const rtc::VideoSinkWants &wants) override
  {
    broadcaster_.AddOrUpdateSink(sink, wants);
  }

  void RemoveSink(rtc::VideoSinkInterface<webrtc::VideoFrame> *sink) override
  {
    broadcaster_.RemoveSink(sink);
  }

protected:
  explicit CapturerTrackSource(
      rtc::scoped_refptr<webrtc::VideoCaptureModule> vcm)
      : webrtc::VideoTrackSource(/*remote=*/false), vcm_(std::move(vcm))
  {
    vcm_->RegisterCaptureDataCallback(this);

    webrtc::VideoCaptureCapability capability;
    vcm_->CaptureSettings(capability);
    vcm_->StartCapture(capability);
  }

  ~CapturerTrackSource() override
  {
    if (vcm_)
    {
      vcm_->StopCapture();
      vcm_->DeRegisterCaptureDataCallback();
    }
  }

  // rtc::VideoSinkInterface<webrtc::VideoFrame> implementation
  void OnFrame(const webrtc::VideoFrame &frame) override
  {
    broadcaster_.OnFrame(frame);
  }

private:
  rtc::VideoSourceInterface<webrtc::VideoFrame> *source() override
  {
    return this;
  }
  rtc::scoped_refptr<webrtc::VideoCaptureModule> vcm_;
  rtc::VideoBroadcaster broadcaster_;
};

// 생성자
LocalTrackManager::LocalTrackManager(std::shared_ptr<EyesDetector> idect) : idect_(idect)
{
  network_thread = rtc::Thread::CreateWithSocketServer();
  worker_thread = rtc::Thread::Create();
  signaling_thread = rtc::Thread::Create();

  network_thread->Start();
  worker_thread->Start();
  signaling_thread->Start();

  task_queue_factory = webrtc::CreateDefaultTaskQueueFactory();
  adm = webrtc::AudioDeviceModule::Create(webrtc::AudioDeviceModule::kPlatformDefaultAudio,
                                          task_queue_factory.get());
  if (!adm) {
    LOGE("LocalTrackManager", "Failed to create AudioDeviceModule");
  } else {
    adm->Init();
  }
  factory = webrtc::CreatePeerConnectionFactory(
      network_thread.get(), worker_thread.get(), signaling_thread.get(),
      adm,
      webrtc::CreateBuiltinAudioEncoderFactory(),
      webrtc::CreateBuiltinAudioDecoderFactory(),
      webrtc::CreateBuiltinVideoEncoderFactory(),
      webrtc::CreateBuiltinVideoDecoderFactory(),
      nullptr /* audio_mixer */,
      nullptr /* audio_processing */);
  if (!factory)
  {
    LOGE("LocalTrackManager", "Failed to create PeerConnectionFactory");
  }
}

rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> LocalTrackManager::GetTrack(TrackType t, int index)
{
  if (!factory || !adm) {
    LOGE("GetTrack(Audio)", "factory or adm is null");
    return nullptr;
  }
  if (t == TrackType::Audio)
  {
    // 1) index가 유효하면 해당 녹음 장치로 설정
    int16_t num_record = adm->RecordingDevices();
    if (index >= 0 && index < num_record) {
      int rv = adm->SetRecordingDevice(static_cast<uint16_t>(index));
      if (rv != 0) {
        LOGE("GetTrack(Audio)", "SetRecordingDevice(" << index <<") failed: " << rv);
      } else {
        // (선택) 초기화: 일부 환경에서 미리 InitRecording이 필요할 수 있음
        rv = adm->InitRecording();
        if (rv != 0) {
          LOGE("GetTrack(Audio)", "InitRecording() failed: " << rv);
        }
      }
    } else {
      // 인덱스가 음수/범위밖이면 시스템 기본 장치 사용 (아무것도 안 함)
      LOGI("GetTrack(Audio)", "use default recording device (index ignored)");
    }

    // 2) AudioSource/Track 생성
    cricket::AudioOptions options; // 필요시 옵션 세팅
    auto audio_source = factory->CreateAudioSource(options);
    if (!audio_source) {
      LOGE("GetTrack(Audio)", "CreateAudioSource failed");
      return nullptr;
    }

    auto audio_track = factory->CreateAudioTrack("local_audio", audio_source.get());
    if (!audio_track) {
      LOGE("GetTrack(Audio)", "CreateAudioTrack failed");
      return nullptr;
    }

    return audio_track;
  }
  else if (t == TrackType::Video)
  {
    rtc::scoped_refptr<CapturerTrackSource> video_source =
        CapturerTrackSource::Create(index);

    if (!video_source)
    {
      return nullptr;
    }

    auto video_track = factory->CreateVideoTrack("local_video", video_source.get());
    return video_track;
  }
  else if (t == TrackType::VideoOpenCV)
  {
      if (!factory)
      {
          LOGE("GetTrack(OpenCV)", "factory is null");
          return nullptr;
      }

      // Default resolution and FPS
      const int width = 640;
      const int height = 480;
      const int fps = 30;

      rtc::scoped_refptr<OpenCvTrackSource> video_source =
          OpenCvTrackSource::Create(index, width, height, fps, idect_);

      if (!video_source)
      {
          LOGE("GetTrack(OpenCV)", "Failed to create OpenCvTrackSource for device index " << index);
          return nullptr;
      }

      auto video_track = factory->CreateVideoTrack("opencv_video", video_source.get());
      return video_track;
  }
  return nullptr;
}

std::vector<DeviceInfo> LocalTrackManager::getVideoDevices(VideoDeviceType type)
{
    std::vector<DeviceInfo> devices;

    if (type == VideoDeviceType::All || type == VideoDeviceType::OpenCV) {
        // For now, let's assume one virtual OpenCV device.
        // The ListOpenCvVideoDevices implementation was probing, which is slow.
        devices.push_back({"OpenCV Virtual Camera", 0, true});
    }

    if (type == VideoDeviceType::All || type == VideoDeviceType::WebRTC) {
        auto webrtc_devices = ListVideoDevices();
        for (size_t i = 0; i < webrtc_devices.size(); ++i) {
            devices.push_back({webrtc_devices[i], static_cast<int>(i), false});
        }
    }
    return devices;
}

std::vector<DeviceInfo> LocalTrackManager::getAudioDevices()
{
    std::vector<DeviceInfo> devices;
    auto audio_devices = ListAudioDevices();
    for (size_t i = 0; i < audio_devices.size(); ++i) {
        devices.push_back({audio_devices[i], static_cast<int>(i), false});
    }
    return devices;
}

// -------------------- 오디오 --------------------
std::vector<std::string> LocalTrackManager::ListAudioDevices()
{
  std::vector<std::string> devices;
  if (!adm) return devices;

  int16_t num_record = adm->RecordingDevices();
  for (int i = 0; i < num_record; ++i) {
    char name[webrtc::kAdmMaxDeviceNameSize] = {};
    char guid[webrtc::kAdmMaxGuidSize] = {};
    if (adm->RecordingDeviceName(i, name, guid) == 0) {
      devices.push_back(std::string(name) + " (" + std::string(guid) + ")");
    }
  }

  // Windows의 기본장치(통신/일반)를 쓰고 싶을 때를 위해 안내용 항목을 추가하고 싶다면 주석 해제:
  // devices.push_back("Default Recording Device (system default)");
  // devices.push_back("Default Communication Device (system comms)");

  return devices;
}

// -------------------- 비디오 --------------------
std::vector<std::string> LocalTrackManager::ListVideoDevices()
{
  std::vector<std::string> devices;

  std::unique_ptr<webrtc::VideoCaptureModule::DeviceInfo> device_info(
      webrtc::VideoCaptureFactory::CreateDeviceInfo());

  if (!device_info)
    return devices;

  int num_devices = device_info->NumberOfDevices();
  for (int i = 0; i < num_devices; i++)
  {
    char name[webrtc::kAdmMaxDeviceNameSize];
    char unique_name[webrtc::kAdmMaxGuidSize];
    if (device_info->GetDeviceName(i, name, sizeof(name), unique_name, sizeof(unique_name)) == 0)
    {
      devices.push_back(std::string(name) + " (" + unique_name + ")");
    }
  }

  return devices;
}

std::vector<std::string> LocalTrackManager::ListOpenCvVideoDevices()
{
    std::vector<std::string> devices;
    // Probe for cameras by trying to open them.
    // We check up to 10 devices, which is a reasonable limit.
    for (int i = 0; i < 10; ++i) {
        cv::VideoCapture cap(i);
        if (cap.isOpened()) {
            devices.push_back("OpenCV Camera #" + std::to_string(i));
            cap.release();
        } else {
            // If we can't open a device, we assume there are no more.
            break;
        }
    }
    return devices;
}

LocalTrackManager::~LocalTrackManager()
{

  // Stop threads in reverse order (signaling → worker → network)
  if (signaling_thread)
  {
    signaling_thread->Stop();
    signaling_thread.reset();
  }

  if (worker_thread)
  {
    worker_thread->Stop();
    worker_thread.reset();
  }

  if (network_thread)
  {
    network_thread->Stop();
    network_thread.reset();
  }
  factory = nullptr;
}

void LocalTrackManager::test_cv()
{
    // 1. 기본 Mat 생성 및 채우기
    cv::Mat img = cv::Mat::zeros(300, 300, CV_8UC3);
    cv::circle(img, cv::Point(150, 150), 100, cv::Scalar(0, 0, 255), -1);

    // 2. 색상 변환 (BGR → GRAY)
    cv::Mat gray;
    cv::cvtColor(img, gray, cv::COLOR_BGR2GRAY);

    // 3. 가우시안 블러
    cv::Mat blurred;
    cv::GaussianBlur(gray, blurred, cv::Size(7, 7), 1.5);

    // 4. Canny 에지 검출
    cv::Mat edges;
    cv::Canny(blurred, edges, 50, 150);

    // 5. 이미지 크기 변경
    cv::Mat resized;
    cv::resize(img, resized, cv::Size(150, 150));

    // 6. 파일로 저장
    if (!cv::imwrite("test_output.png", img))
    {
        std::cerr << "Failed to save image!" << std::endl;
    }

    // 7. 다시 파일 읽기
    cv::Mat loaded = cv::imread("test_output.png");
    if (loaded.empty())
    {
        std::cerr << "Failed to load saved image!" << std::endl;
    }

    // 8. 창에 띄우기
    cv::imshow("Original", img);
    cv::imshow("Gray", gray);
    cv::imshow("Blurred", blurred);
    cv::imshow("Edges", edges);
    cv::imshow("Resized", resized);
    cv::imshow("Reloaded", loaded);

    cv::waitKey(0);
}

void LocalTrackManager::test_cv_camera()
{
    // 0번 카메라 열기 (노트북/웹캠)
    cv::VideoCapture cap(0);
    if (!cap.isOpened()) {
        std::cerr << "❌ 카메라를 열 수 없습니다!" << std::endl;
        return;
    }

    cv::Mat frame, gray, edges;
    while (true) {
        cap >> frame;
        if (frame.empty()) break;

        // 흑백 변환
        cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);

        // 에지 검출
        cv::Canny(gray, edges, 50, 150);

        // 화면에 출력
        cv::imshow("Camera", frame);
        cv::imshow("Gray", gray);
        cv::imshow("Edges", edges);

        // q 또는 ESC 키 누르면 종료
        char key = (char)cv::waitKey(30);
        if (key == 'q' || key == 27) break;
    }

    cap.release();
    cv::destroyAllWindows();
}