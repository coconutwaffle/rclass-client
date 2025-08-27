#pragma once
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <functional>
#include <stdexcept>
#include <future>

#include <socket_request.hpp>

//from mediasoup
#include <json.hpp>
#include <mediasoupclient.hpp>

#include <export_api.hpp>

/**
 * @brief Mediasoup 기반의 방(Room) 클라이언트.
 *
 * - 서버와의 시그널링은 @c SioRequester 를 통해 수행됩니다.
 * - @c mediasoupclient::Device 를 로드하고, Send/Recv 트랜스포트를 생성/관리합니다.
 * - 프로듀서/컨슈머 수명 주기를 관리하며, 그룹/채팅 보조 API도 제공합니다.
 *
 * @par 사용 순서(권장)
 * 1. RoomClient 생성자 호출 (필요 시 콜백 전달)<br>
 * 2. join(roomId, userId) 호출 → Device 로드 및 트랜스포트 생성<br>
 * 3. startProducing()/consume()으로 미디어 전송/수신 시작<br>
 * 4. 작업 종료 시 leave() 호출 (또는 소멸자에서 자동 정리)
 *
 * @warning Initialize/Cleanup 호출 경로는 단일화하는 것이 안전합니다.
 *          (현재 구현은 leave()와 소멸자 모두에서 Cleanup이 이루어질 수 있습니다)
 */
class EXPORT_CLASS_API RoomClient
    : public mediasoupclient::SendTransport::Listener,
      public mediasoupclient::RecvTransport::Listener,
      public mediasoupclient::Producer::Listener,
      public mediasoupclient::Consumer::Listener
{
public:
    using json = nlohmann::json;
    using TransportKind = std::string; // "send" | "recv"

    /**
     * @brief 그룹 목록이 갱신될 때 호출되는 콜백.
     * @param groups 서버에서 내려온 그룹 JSON
     */
    using onCallback    = std::function<void(const nlohmann::json& groups)>;

    /**
     * @brief 트랜스포트 상태가 바뀔 때 호출되는 콜백.
     * @param kind "send" 또는 "recv"
     * @param state 예: "connecting", "connected", "failed", "closed" 등
     */
    using TransportCallback = std::function<void(const TransportKind& kind, const std::string& state)>;

    /**
     * @brief 소켓이 닫힐 때 호출되는 콜백.
     * @param reason 소켓 종료 사유
     */
    using CloseCallback     = std::function<void(sio::client::close_reason const&)>;

    // 외부 콜백들 (기본은 no-op)
    onCallback    onGroupsUpdated   = [](const nlohmann::json&) {};
    onCallback    onChactRecved   = [](const nlohmann::json&) {};
    TransportCallback onTransportState  = [](const TransportKind&, const std::string&) {};

    /**
     * @brief RoomClient 생성자.
     * @param base_url    시그널링 서버의 베이스 URL
     * @param connectTimeoutMs 소켓 연결 타임아웃(ms), 기본 5000
     * @param close_cb    소켓 종료 콜백
     * @param groups_cb   그룹 갱신 콜백
     * @param transport_cb 트랜스포트 상태 콜백
     *
     * @note 내부적으로 mediasoupclient::Initialize()를 1회 보장하여 호출합니다.
     * @throws std::exception 내부 초기화/소켓 설정 중 예외가 발생할 수 있습니다.
     */
    explicit RoomClient(const std::string& base_url,
                        int connectTimeoutMs = 5000,
                        CloseCallback close_cb = nullptr,
                        onCallback groups_cb = nullptr,
                        onCallback chat_recv = nullptr,
                        TransportCallback transport_cb = nullptr);

    /**
     * @brief 소멸자.
     * @details leave()를 호출하여 리소스를 정리합니다.
     * @note 구현 상 leave()가 @c mediasoupclient::Cleanup() 을 호출하고,
     *       이후 조건에 따라 다시 Cleanup이 호출될 수 있으므로
     *       Initialize/Cleanup 경로의 단일화를 고려하세요.
     */
    ~RoomClient();

    /**
     * @brief 방에 참가(join)하고 장치/트랜스포트를 준비합니다.
     * @param roomId 방 ID (필수, 빈 문자열 불가)
     * @param userId 사용자 ID (필수, 빈 문자열 불가)
     * @param timeoutMs 요청 타임아웃(ms), 기본 8000
     *
     * @details
     * - 서버에 join_room 요청 → rtpCapabilities 수신
     * - @c mediasoupclient::Device 로드
     * - 서버에 로컬 rtpCapabilities 저장
     * - send/recv 트랜스포트 생성
     * - 초기 그룹 목록 요청 및 콜백 통지
     *
     * @throws std::invalid_argument roomId 또는 userId가 비어있을 때
     * @throws std::runtime_error 서버 응답 형식이 올바르지 않거나 장치 로드 실패 시
     */
    void join(const std::string& roomId, const std::string& userId, int timeoutMs = 8000);

    /**
     * @brief 송신 트랙을 프로듀싱 시작합니다.
     * @param track 애플리케이션 정의 트랙 식별자(서버 appData로 전달됨)
     * @param timeoutMs 요청 타임아웃(ms), 기본 8000
     * @return 생성된 Producer ID (실패 시 빈 문자열)
     *
     * @note 현재 구현은 실제 미디어 트랙 포인터를 전달하지 않고 nullptr을 사용합니다.
     *       실제 트랙을 전송하려면 적절한 트랙 객체를 @c Produce 에 전달해야 합니다.
     * @throws std::runtime_error send 트랜스포트가 초기화되지 않은 경우
     */
    std::string startProducing(rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track, int timeoutMs = 8000);

    /**
     * @brief 지정한 Producer를 중지/해제합니다.
     * @param producerId 중지할 Producer의 ID
     */
    void stopProducing(const std::string& producerId);

    /**
     * @brief 컨슈머 생성 결과를 담는 구조체.
     */
    struct ConsumeResult {
        /// 생성된 Consumer의 ID
        std::string consumerId;
        /// 미디어 스트림 자리표시자 (플랫폼에 맞게 교체 필요)
        json placeholderStream;
    };

    /**
     * @brief 원격 Producer를 구독(consume)합니다.
     * @param producerId 원격 Producer ID
     * @param kind       "audio" 또는 "video"
     * @param timeoutMs  요청 타임아웃(ms), 기본 8000
     * @return ConsumeResult (consumerId 및 placeholderStream 포함)
     *
     * @details 서버에 consume 요청 → rtpParameters 수신 → 로컬 Consumer 생성 →
     *          서버에 resume_consumer 요청.
     * @throws std::runtime_error recv 트랜스포트가 초기화되지 않았거나 Consumer 생성 실패 시
     */
    ConsumeResult consume(const std::string& producerId, const std::string& kind, int timeoutMs = 8000);

    /**
     * @brief 지정한 Consumer를 닫고 내부에서 제거합니다.
     * @param id Consumer ID
     */
    void closeConsumer(const std::string& id);

    /**
     * @brief 방을 떠나고(leave) 리소스를 정리합니다.
     * @param timeoutMs 요청 타임아웃(ms), 기본 8000
     *
     * @details
     * - 로컬에 생성한 그룹들을 서버에 삭제 요청
     * - producers/consumers/트랜스포트/디바이스 정리
     * - @c mediasoupclient::Cleanup() 호출 (현재 구현)
     * - 소켓 닫기
     */
    void leave(int timeoutMs = 8000);

    // ----------------------- 채팅 API -----------------------

    /**
     * @brief 채팅 메시지를 전송합니다.
     * @param msg     메시지 본문
     * @param mode    ALL 이면 send_to 무시, 아니면 send_to 참고
     * @param send_to 원하는 수신자 리스트(JSON 배열, 예: ["user1", "user2"])
     * @param timeoutMs 요청 타임아웃(ms), 기본 8000
     * @return {msgId:"str~~~~", ts:timestamp(number)}
     */
    json chatSend(const std::string& msg, const std::string& mode, const json& send_to, int timeoutMs = 8000);

    /**
     * @brief 채팅 히스토리를 조회합니다.
     * @param start_seq 조회하고 싶은 채팅의 시작 번호
     * @param end_seq 조회하고 싶은 채팅의 끝 번호
     * @param timeoutMs 요청 타임아웃(ms), 기본 8000
     * @return [{seq, msgId, msg, mode, send_to, from}...]
     */
    json chatHistory(const int start_seq, const int end_seq, int timeoutMs = 8000);

    // ----------------------- 그룹 API -----------------------

    /**
     * @brief 그룹을 설정/갱신합니다.
     * @param groupId 그룹 ID
     * @param videoId 비디오 트랙 ID
     * @param audioId 오디오 트랙 ID
     * @param timeoutMs 요청 타임아웃(ms), 기본 8000
     * @return 서버가 확정한 그룹 ID (음수면 실패)
     *
     * @details 성공 시 로컬 @c localGroups 에 그룹을 등록합니다.
     */
    int setGroup(int groupId, const std::string &videoId, const std::string &audioId, int timeoutMs = 8000);

    /**
     * @brief 그룹을 삭제합니다.
     * @param groupId 삭제할 그룹 ID
     * @param timeoutMs 요청 타임아웃(ms), 기본 8000
     * @return 서버가 삭제했다고 회신한 groupId (음수면 실패)
     *
     * @details 로컬 @c localGroups 에서도 해당 ID를 제거합니다.
     */
    int delGroup(int groupId, int timeoutMs = 8000);

    /**
     * @brief 그룹 목록을 조회합니다.
     * @param timeoutMs 요청 타임아웃(ms), 기본 8000
     * @return 그룹 목록 JSON
     */
    json getGroups(int timeoutMs = 8000);

    /**
     * @brief 온라인 사용자 목록을 조회합니다.
     * @param timeoutMs 요청 타임아웃(ms), 기본 8000
     * @return 사용자 목록 JSON
     */
    json getOnlineUsers(int timeoutMs = 8000);

    // ----------------------- Mediasoup Transport Listeners -----------------------

    /**
     * @brief 트랜스포트 DTLS 연결 요청 콜백.
     * @param transport 대상 트랜스포트
     * @param dtlsParameters DTLS 파라미터(JSON)
     * @return 완료를 통지하는 future (예외 시 예외가 설정됨)
     *
     * @details 서버에 "connect_transport" 요청을 보냅니다.
     */
    std::future<void> OnConnect(mediasoupclient::Transport* transport, const nlohmann::json& dtlsParameters) override;

    /**
     * @brief 트랜스포트 연결 상태 변경 콜백.
     * @param transport 대상 트랜스포트
     * @param connectionState 연결 상태 문자열
     *
     * @details 콜백 @c onTransportState(kind, state) 를 호출합니다.
     */
    void OnConnectionStateChange(mediasoupclient::Transport* transport, const std::string& connectionState) override;

    /**
     * @brief Producer 생성 요청 콜백.
     * @param transport Send 트랜스포트
     * @param kind "audio" 또는 "video"
     * @param rtpParameters RTP 파라미터(JSON)
     * @param appData 앱 데이터(JSON)
     * @return 생성된 Producer ID를 담은 future
     *
     * @details 서버에 "produce" 요청을 보내고 ID를 반환합니다.
     */
    std::future<std::string> OnProduce(mediasoupclient::SendTransport* transport, const std::string& kind, nlohmann::json rtpParameters, const nlohmann::json& appData) override;

    /**
     * @brief DataProducer 생성 요청 콜백.
     * @param transport Send 트랜스포트
     * @param sctpStreamParameters SCTP 스트림 파라미터(JSON)
     * @param label 데이터채널 라벨
     * @param protocol 데이터채널 프로토콜
     * @param appData 앱 데이터(JSON)
     * @return 생성된 DataProducer ID를 담은 future
     *
     * @note 현재 구현은 서버 미구현으로 인해 빈 문자열을 반환합니다.
     */
    std::future<std::string> OnProduceData(mediasoupclient::SendTransport* transport, const nlohmann::json& sctpStreamParameters, const std::string& label, const std::string& protocol, const nlohmann::json& appData) override;

    // ----------------------- Producer/Consumer Listeners -----------------------

    /**
     * @brief Producer의 트랜스포트가 닫힐 때 호출됩니다.
     * @param producer 대상 Producer
     *
     * @details 내부 producers 맵에서 해당 ID를 제거합니다.
     */
    void OnTransportClose(mediasoupclient::Producer* producer) override;

    /**
     * @brief Consumer의 트랜스포트가 닫힐 때 호출됩니다.
     * @param consumer 대상 Consumer
     *
     * @details 내부 consumers 맵에서 해당 ID를 제거합니다.
     */
    void OnTransportClose(mediasoupclient::Consumer* consumer) override;

private:
    /**
     * @brief 서버에 트랜스포트 생성 요청을 보내고 로컬 Send/Recv 트랜스포트를 생성합니다.
     * @param timeoutMs 요청 타임아웃(ms)
     * @throws std::runtime_error Device가 로드되지 않은 경우
     */
    void createTransports(int timeoutMs);

private:
    /// 시그널링 요청 래퍼
    std::unique_ptr<SioRequester> requester;

    /// Mediasoup Device
    std::unique_ptr<mediasoupclient::Device> device;

    /// 송신용 트랜스포트
    std::unique_ptr<mediasoupclient::SendTransport> sendTransport;

    /// 수신용 트랜스포트
    std::unique_ptr<mediasoupclient::RecvTransport> recvTransport;

    /// Producer ID → Producer
    std::unordered_map<std::string, std::unique_ptr<mediasoupclient::Producer>> producers;
    
    // 추가: ProducerId -> Track 참조(소유권 유지용)
    std::unordered_map<std::string, rtc::scoped_refptr<webrtc::MediaStreamTrackInterface>> producerTracks;

    /// Consumer ID → Consumer
    std::unordered_map<std::string, std::unique_ptr<mediasoupclient::Consumer>> consumers;

    /// 로컬에서 생성/보유 중인 그룹 ID 집합
    std::unordered_set<int> localGroups;

    /// (옵션) 임시 ID 시퀀스
    uint64_t fake_id_seq_ {0};
};
