// export_c_api.cpp
#include "export_c_api.h"
#include "LocalTrackManager.hpp"
#include "room_client.hpp"
#include <string>
#include <memory>
#include <vector>
#include <cstring>

// ---------------- 내부 핸들 정의 ----------------
struct RoomClient_Handle__ {
    std::unique_ptr<RoomClient> impl;

    // C 콜백 저장
    rc_transport_state_cb transport_cb = nullptr;
    void* transport_cb_user = nullptr;

    rc_groups_updated_cb groups_cb = nullptr;
    void* groups_cb_user = nullptr;

    rc_chat_recv_cb chat_cb = nullptr;
    void* chat_cb_user = nullptr;
};

// ---------------- 유틸 ----------------
static int32_t CopyToUserBuffer(const std::string& s, char* buffer, size_t bufSize) {
    const size_t need = s.size();
    if (!buffer || bufSize == 0) return static_cast<int32_t>(need);
    if (bufSize <= need) return static_cast<int32_t>(need);
    std::memcpy(buffer, s.data(), need);
    buffer[need] = '\0';
    return static_cast<int32_t>(need);
}

static std::string to_string_safe(const char* s) {
    return s ? std::string{s} : std::string{};
}

// ---------------- 내부 불투명 핸들 정의 ----------------
struct LocalTrackManager_Handle__ {
    std::unique_ptr<LocalTrackManager> impl;
};

struct MediaStreamTrack_Handle__ {
    LT_TrackType type;
    rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track;
};

// -------------- 내부 유틸 ----------------
static LocalTrackManager::TrackType ToCppTrackType(LT_TrackType t) {
    switch (t) {
        case LT_TrackType_Audio:      return LocalTrackManager::TrackType::Audio;
        case LT_TrackType_Video:      return LocalTrackManager::TrackType::Video;
        case LT_TrackType_VideoOpenCV:return LocalTrackManager::TrackType::VideoOpenCV;
        default:                      return LocalTrackManager::TrackType::Audio;
    }
}

static LT_TrackType ToCTrackType(LocalTrackManager::TrackType t) {
    switch (t) {
        case LocalTrackManager::TrackType::Audio:      return LT_TrackType_Audio;
        case LocalTrackManager::TrackType::Video:      return LT_TrackType_Video;
        case LocalTrackManager::TrackType::VideoOpenCV:return LT_TrackType_VideoOpenCV;
        default:                                       return LT_TrackType_Audio;
    }
}

static int32_t CopyStringToUserBuffer(const std::string& s, char* buffer, size_t bufferSize) {
    // 반환: 복사된 길이(널 제외). 공간이 부족하면 "필요한 길이"(널 제외)를 반환하고 복사하지 않음.
    const size_t need = s.size();
    if (!buffer || bufferSize == 0) {
        return static_cast<int32_t>(need);
    }
    if (bufferSize <= need) {
        // 부족 → 필요한 길이만 알려줌
        return static_cast<int32_t>(need);
    }
    // 충분 → 복사 + 널 종료
    std::memcpy(buffer, s.data(), need);
    buffer[need] = '\0';
    return static_cast<int32_t>(need);
}

// -------------- C API 구현 ----------------

extern "C" {

EXPORT_C_API LocalTrackManagerHandle lt_create(void) {
    try {
        auto h = new LocalTrackManager_Handle__();
        h->impl = std::make_unique<LocalTrackManager>();
        return h;
    } catch (...) {
        return nullptr;
    }
}

EXPORT_C_API void lt_destroy(LocalTrackManagerHandle h) {
    if (!h) return;
    // unique_ptr가 먼저 파괴되도록 순서를 명시적으로
    h->impl.reset();
    delete h;
}

EXPORT_C_API void lt_test_cv(LocalTrackManagerHandle h) {
    if (!h || !h->impl) return;
    try {
        h->impl->test_cv();
    } catch (...) {
        // 필요시 로깅/에러코드 확장 가능
    }
}

EXPORT_C_API void lt_test_cv_camera(LocalTrackManagerHandle h) {
    if (!h || !h->impl) return;
    try {
        h->impl->test_cv_camera();
    } catch (...) {
        // 필요시 로깅/에러코드 확장 가능
    }
}

EXPORT_C_API int32_t lt_get_device_count(LocalTrackManagerHandle h, LT_TrackType t) {
    if (!h || !h->impl) return -1;
    try {
        auto v = h->impl->ListDevices(ToCppTrackType(t));
        return static_cast<int32_t>(v.size());
    } catch (...) {
        return -1;
    }
}

EXPORT_C_API int32_t lt_get_device_name(LocalTrackManagerHandle h,
                                        LT_TrackType t,
                                        int32_t index,
                                        char* buffer,
                                        size_t bufferSize) {
    if (!h || !h->impl) return -1;
    if (index < 0) return -1;
    try {
        auto v = h->impl->ListDevices(ToCppTrackType(t));
        if (static_cast<size_t>(index) >= v.size()) return -1;
        return CopyStringToUserBuffer(v[static_cast<size_t>(index)], buffer, bufferSize);
    } catch (...) {
        return -1;
    }
}

EXPORT_C_API MediaStreamTrackHandle lt_get_track(LocalTrackManagerHandle h,
                                                 LT_TrackType t,
                                                 int32_t index) {
    if (!h || !h->impl) return nullptr;
    if (index < 0) return nullptr;
    try {
        auto cppType = ToCppTrackType(t);
        auto track = h->impl->GetTrack(cppType, index);
        if (!track) return nullptr;

        // 불투명 트랙 핸들 생성 (scoped_refptr는 RAII로 참조 유지)
        auto th = new MediaStreamTrack_Handle__();
        th->type = t;
        th->track = track;
        return th;
    } catch (...) {
        return nullptr;
    }
}

EXPORT_C_API const void* lt_track_get_native(MediaStreamTrackHandle track) {
    if (!track) return nullptr;
    // non-owning raw pointer 반환: webrtc::MediaStreamTrackInterface*
    // C API에서는 타입을 노출하지 않기 위해 const void* 로 돌려줌
    return static_cast<const void*>(track->track.get());
}

EXPORT_C_API void lt_release_track(MediaStreamTrackHandle track) {
    if (!track) return;
    // scoped_refptr 해제는 구조체 파괴 시 자동으로 Unref
    delete track;
}

EXPORT_C_API LT_TrackType lt_track_get_type(MediaStreamTrackHandle track) {
    if (!track) return LT_TrackType_Audio;

    // 가능한 한 C++에서 넘겨준 타입을 그대로 돌려줌.
    // 추가로 webrtc::MediaStreamTrackInterface::kind()로 검증/보정 가능.
    // (kind()는 "audio", "video" 문자열)
    if (track->track) {
        const std::string kind = track->track->kind();
        if (kind == "audio") return LT_TrackType_Audio;
        if (kind == "video") {
            // Video와 VideoOpenCV를 C 레벨에서 구분할 수단이 없으므로
            // 생성 시 저장해둔 type을 우선적으로 사용하되,
            // 저장된 값이 비정상일 경우 기본 Video로 폴백
            return (track->type == LT_TrackType_VideoOpenCV) ? LT_TrackType_VideoOpenCV
                                                             : LT_TrackType_Video;
        }
    }
    return track->type;
}
EXPORT_C_API RoomClientHandle rc_create(const char* base_url,
                                        int32_t connectTimeoutMs) {
    try {
        auto h = new RoomClient_Handle__();

        // C 콜백과 연결되는 래핑 콜백 생성
        RoomClient::CloseCallback close_cb = nullptr; // 필요 시 확장

        RoomClient::onCallback groups_cb_cpp =
            [h](const RoomClient::json& groups) {
                if (h->groups_cb) {
                    const std::string dumped = groups.dump();
                    h->groups_cb(dumped.c_str(), h->groups_cb_user);
                }
            };

        RoomClient::onCallback chat_recv_cpp =
            [h](const RoomClient::json& chat) {
                if (h->chat_cb) {
                    const std::string dumped = chat.dump();
                    h->chat_cb(dumped.c_str(), h->chat_cb_user);
                }
            };

        RoomClient::TransportCallback transport_cb_cpp =
            [h](const RoomClient::TransportKind& kind, const std::string& state) {
                if (h->transport_cb) {
                    h->transport_cb(kind.c_str(), state.c_str(), h->transport_cb_user);
                }
            };

        h->impl = std::make_unique<RoomClient>(
            to_string_safe(base_url),
            connectTimeoutMs,
            close_cb,
            groups_cb_cpp,
            chat_recv_cpp,
            transport_cb_cpp
        );
        return h;
    } catch (...) {
        return nullptr;
    }
}

EXPORT_C_API void rc_destroy(RoomClientHandle h) {
    if (!h) return;
    // 우선 콜백 제거
    h->transport_cb = nullptr;
    h->groups_cb = nullptr;
    h->chat_cb = nullptr;

    h->impl.reset();
    delete h;
}

EXPORT_C_API int rc_join(RoomClientHandle h,
                         const char* roomId,
                         const char* userId,
                         int32_t timeoutMs) {
    if (!h || !h->impl) return -1;
    try {
        h->impl->join(to_string_safe(roomId), to_string_safe(userId), timeoutMs);
        return 0;
    } catch (...) {
        return -1;
    }
}

EXPORT_C_API void rc_leave(RoomClientHandle h, int32_t timeoutMs) {
    if (!h || !h->impl) return;
    try { h->impl->leave(timeoutMs); } catch (...) {}
}

EXPORT_C_API int32_t rc_start_producing(RoomClientHandle h,
                                        const void* track_native,
                                        char* producerIdBuf,
                                        size_t producerIdBufSize,
                                        int32_t timeoutMs) {
    if (!h || !h->impl) return -1;
    try {
        // track_native는 webrtc::MediaStreamTrackInterface* 로 기대
        rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track_ref;
        if (track_native) {
            auto* t = const_cast<webrtc::MediaStreamTrackInterface*>(
                reinterpret_cast<const webrtc::MediaStreamTrackInterface*>(track_native));
            // scoped_refptr로 래핑 (WeRTC는 RefCountedBase 사용)
            track_ref = t;
        } else {
            track_ref = nullptr; // 허용(서버가 앱데이터만 쓰는 경우)
        }

        std::string id = h->impl->startProducing(track_ref, timeoutMs);
        return CopyToUserBuffer(id, producerIdBuf, producerIdBufSize);
    } catch (...) {
        return -1;
    }
}

EXPORT_C_API void rc_stop_producing(RoomClientHandle h,
                                    const char* producerId) {
    if (!h || !h->impl) return;
    try { h->impl->stopProducing(to_string_safe(producerId)); } catch (...) {}
}

EXPORT_C_API int32_t rc_consume(RoomClientHandle h,
                                const char* producerId,
                                const char* kind,
                                char* resultJsonBuf,
                                size_t resultJsonBufSize,
                                int32_t timeoutMs) {
    if (!h || !h->impl) return -1;
    try {
        auto res = h->impl->consume(to_string_safe(producerId),
                                    to_string_safe(kind),
                                    timeoutMs);
        // JSON dump 통합: {"consumerId":"...", "placeholderStream":{...}}
        RoomClient::json out = {
            {"consumerId", res.consumerId},
            {"placeholderStream", res.placeholderStream}
        };
        std::string dumped = out.dump();
        return CopyToUserBuffer(dumped, resultJsonBuf, resultJsonBufSize);
    } catch (...) {
        return -1;
    }
}

EXPORT_C_API void rc_close_consumer(RoomClientHandle h,
                                    const char* consumerId) {
    if (!h || !h->impl) return;
    try { h->impl->closeConsumer(to_string_safe(consumerId)); } catch (...) {}
}

EXPORT_C_API int32_t rc_chat_send(RoomClientHandle h,
                                  const char* msg,
                                  const char* mode,
                                  const char* send_to_json,
                                  char* resultJsonBuf,
                                  size_t resultJsonBufSize,
                                  int32_t timeoutMs) {
    if (!h || !h->impl) return -1;
    try {
        // send_to_json 은 JSON 문자열 (예: ["user1","user2"])
        RoomClient::json send_to = RoomClient::json::parse(to_string_safe(send_to_json).empty()
                                                           ? "[]"
                                                           : to_string_safe(send_to_json));
        auto j = h->impl->chatSend(to_string_safe(msg),
                                   to_string_safe(mode),
                                   send_to,
                                   timeoutMs);
        std::string dumped = j.dump();
        return CopyToUserBuffer(dumped, resultJsonBuf, resultJsonBufSize);
    } catch (...) {
        return -1;
    }
}

EXPORT_C_API int32_t rc_chat_history(RoomClientHandle h,
                                     int32_t start_seq,
                                     int32_t end_seq,
                                     char* resultJsonBuf,
                                     size_t resultJsonBufSize,
                                     int32_t timeoutMs) {
    if (!h || !h->impl) return -1;
    try {
        auto j = h->impl->chatHistory(start_seq, end_seq, timeoutMs);
        std::string dumped = j.dump();
        return CopyToUserBuffer(dumped, resultJsonBuf, resultJsonBufSize);
    } catch (...) {
        return -1;
    }
}

EXPORT_C_API int32_t rc_set_group(RoomClientHandle h,
                                  int32_t groupId,
                                  const char* videoId,
                                  const char* audioId,
                                  char* resultJsonBuf,
                                  size_t resultJsonBufSize,
                                  int32_t timeoutMs) {
    if (!h || !h->impl) return -1;
    try {
        int gid = h->impl->setGroup(groupId,
                                    to_string_safe(videoId),
                                    to_string_safe(audioId),
                                    timeoutMs);
        // JSON dump 로 감싸서 반환
        RoomClient::json out = { {"groupId", gid} };
        std::string dumped = out.dump();
        return CopyToUserBuffer(dumped, resultJsonBuf, resultJsonBufSize);
    } catch (...) {
        return -1;
    }
}

EXPORT_C_API int32_t rc_del_group(RoomClientHandle h,
                                  int32_t groupId,
                                  char* resultJsonBuf,
                                  size_t resultJsonBufSize,
                                  int32_t timeoutMs) {
    if (!h || !h->impl) return -1;
    try {
        int gid = h->impl->delGroup(groupId, timeoutMs);
        RoomClient::json out = { {"groupId", gid} };
        std::string dumped = out.dump();
        return CopyToUserBuffer(dumped, resultJsonBuf, resultJsonBufSize);
    } catch (...) {
        return -1;
    }
}

EXPORT_C_API int32_t rc_get_groups(RoomClientHandle h,
                                   char* resultJsonBuf,
                                   size_t resultJsonBufSize,
                                   int32_t timeoutMs) {
    if (!h || !h->impl) return -1;
    try {
        auto j = h->impl->getGroups(timeoutMs);
        std::string dumped = j.dump();
        return CopyToUserBuffer(dumped, resultJsonBuf, resultJsonBufSize);
    } catch (...) {
        return -1;
    }
}

EXPORT_C_API int32_t rc_get_online_users(RoomClientHandle h,
                                         char* resultJsonBuf,
                                         size_t resultJsonBufSize,
                                         int32_t timeoutMs) {
    if (!h || !h->impl) return -1;
    try {
        auto j = h->impl->getOnlineUsers(timeoutMs);
        std::string dumped = j.dump();
        return CopyToUserBuffer(dumped, resultJsonBuf, resultJsonBufSize);
    } catch (...) {
        return -1;
    }
}

// --------- 콜백 등록 ---------

EXPORT_C_API void rc_set_transport_state_cb(RoomClientHandle h,
                                            rc_transport_state_cb cb,
                                            void* user) {
    if (!h) return;
    h->transport_cb = cb;
    h->transport_cb_user = user;
}

EXPORT_C_API void rc_set_groups_updated_cb(RoomClientHandle h,
                                           rc_groups_updated_cb cb,
                                           void* user) {
    if (!h) return;
    h->groups_cb = cb;
    h->groups_cb_user = user;
}

EXPORT_C_API void rc_set_chat_recv_cb(RoomClientHandle h,
                                      rc_chat_recv_cb cb,
                                      void* user) {
    if (!h) return;
    h->chat_cb = cb;
    h->chat_cb_user = user;
}
} // extern "C"
