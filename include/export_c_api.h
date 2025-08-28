// export_c_api.h
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

#define EXPORT_C_API __declspec(dllexport)

// 불투명 핸들
typedef struct LocalTrackManager_Handle__* LocalTrackManagerHandle;
typedef struct MediaStreamTrack_Handle__* MediaStreamTrackHandle;

// C용 TrackType 매핑
typedef enum LT_TrackType {
    LT_TrackType_Audio = 0,
    LT_TrackType_Video = 1,
    LT_TrackType_VideoOpenCV = 2
} LT_TrackType;

// -------- 생성/소멸 --------
EXPORT_C_API LocalTrackManagerHandle lt_create(void);
EXPORT_C_API void lt_destroy(LocalTrackManagerHandle h);

// -------- 단순 호출 (예제) --------
EXPORT_C_API void lt_test_cv(LocalTrackManagerHandle h);
EXPORT_C_API void lt_test_cv_camera(LocalTrackManagerHandle h);

// -------- 디바이스 나열 (2단계 패턴) --------
// 1) 개수 조회
EXPORT_C_API int32_t lt_get_device_count(LocalTrackManagerHandle h, LT_TrackType t);

// 2) 이름 가져오기 (index 기반, UTF-8 문자열을 buffer에 복사)
//    반환값: 복사된 길이(널 제외). bufferSize가 부족하면 필요한 길이를 반환.
EXPORT_C_API int32_t lt_get_device_name(LocalTrackManagerHandle h,
                                        LT_TrackType t,
                                        int32_t index,
                                        char* buffer,
                                        size_t bufferSize);

// -------- 트랙 취득/해제 --------
// 트랙은 불투명 포인터로 반환. 내부적으로 ref-count를 증가시키고,
// 사용 끝나면 lt_release_track 으로 감소시켜 리소스 누수 방지.
EXPORT_C_API MediaStreamTrackHandle lt_get_track(LocalTrackManagerHandle h,
                                                 LT_TrackType t,
                                                 int32_t index);

// 필요 시 레퍼런스 감소/자원 해제
EXPORT_C_API void lt_release_track(MediaStreamTrackHandle track);

// ★ 네이티브 포인터 얻기 (non-owning)
// 반환: webrtc::MediaStreamTrackInterface* 를 const void* 로 캐스팅
// 주의: track 핸들이 살아있는 동안에만 유효
EXPORT_C_API const void* lt_track_get_native(MediaStreamTrackHandle track);

// (선택) 트랙 타입 조회용 헬퍼
EXPORT_C_API LT_TrackType lt_track_get_type(MediaStreamTrackHandle track);


// 불투명 핸들
typedef struct RoomClient_Handle__* RoomClientHandle;

// 생성/소멸
EXPORT_C_API RoomClientHandle rc_create(const char* base_url,
                                        int32_t connectTimeoutMs);
EXPORT_C_API void rc_destroy(RoomClientHandle h);

// 접속/종료
EXPORT_C_API int rc_join(RoomClientHandle h,
                         const char* roomId,
                         const char* userId,
                         int32_t timeoutMs);

EXPORT_C_API void rc_leave(RoomClientHandle h, int32_t timeoutMs);

// 프로듀싱
// track_native: webrtc::MediaStreamTrackInterface* (없으면 NULL 가능)
EXPORT_C_API int32_t rc_start_producing(RoomClientHandle h,
                                        const void* track_native,
                                        char* producerIdBuf,
                                        size_t producerIdBufSize,
                                        int32_t timeoutMs);

EXPORT_C_API void rc_stop_producing(RoomClientHandle h,
                                    const char* producerId);

// 컨슘
// resultJson: {"consumerId":"...", "placeholderStream":{...}}
EXPORT_C_API int32_t rc_consume(RoomClientHandle h,
                                const char* producerId,
                                const char* kind,      // "audio" | "video"
                                char* resultJsonBuf,
                                size_t resultJsonBufSize,
                                int32_t timeoutMs);

EXPORT_C_API void rc_close_consumer(RoomClientHandle h,
                                    const char* consumerId);

// --------- 채팅/그룹 API (모두 JSON dump 반환: 2단계 버퍼 패턴) ---------

// chatSend → {"msgId":"...","ts":123456789}
EXPORT_C_API int32_t rc_chat_send(RoomClientHandle h,
                                  const char* msg,
                                  const char* mode,
                                  const char* send_to_json, // JSON 배열 문자열
                                  char* resultJsonBuf,
                                  size_t resultJsonBufSize,
                                  int32_t timeoutMs);

// chatHistory → [{"seq":...,"msgId":"...","msg":"...","mode":"...","send_to":[...],"from":"..."}...]
EXPORT_C_API int32_t rc_chat_history(RoomClientHandle h,
                                     int32_t start_seq,
                                     int32_t end_seq,
                                     char* resultJsonBuf,
                                     size_t resultJsonBufSize,
                                     int32_t timeoutMs);

// setGroup → 정수 결과를 JSON으로 감싸 반환: {"groupId":number}
EXPORT_C_API int32_t rc_set_group(RoomClientHandle h,
                                  int32_t groupId,
                                  const char* videoId,
                                  const char* audioId,
                                  char* resultJsonBuf,
                                  size_t resultJsonBufSize,
                                  int32_t timeoutMs);

// delGroup → {"groupId":number}
EXPORT_C_API int32_t rc_del_group(RoomClientHandle h,
                                  int32_t groupId,
                                  char* resultJsonBuf,
                                  size_t resultJsonBufSize,
                                  int32_t timeoutMs);

// getGroups → {...}
EXPORT_C_API int32_t rc_get_groups(RoomClientHandle h,
                                   char* resultJsonBuf,
                                   size_t resultJsonBufSize,
                                   int32_t timeoutMs);

// getOnlineUsers → {...}
EXPORT_C_API int32_t rc_get_online_users(RoomClientHandle h,
                                         char* resultJsonBuf,
                                         size_t resultJsonBufSize,
                                         int32_t timeoutMs);

// --------- 콜백 훅(옵션) ---------
// 상태/이벤트를 폴링형이 아닌 콜백으로 받고 싶다면, 필요한 최소 훅만 노출.
// 콜백은 필요 시 언제든 확장 가능. (여기서는 실용 최소치만 제공)

typedef void (*rc_transport_state_cb)(const char* kind, const char* state, void* user);
typedef void (*rc_groups_updated_cb)(const char* groups_json, void* user);
typedef void (*rc_chat_recv_cb)(const char* chat_json, void* user);

// 등록/해제
EXPORT_C_API void rc_set_transport_state_cb(RoomClientHandle h,
                                            rc_transport_state_cb cb,
                                            void* user);
EXPORT_C_API void rc_set_groups_updated_cb(RoomClientHandle h,
                                           rc_groups_updated_cb cb,
                                           void* user);
EXPORT_C_API void rc_set_chat_recv_cb(RoomClientHandle h,
                                      rc_chat_recv_cb cb,
                                      void* user);


#ifdef __cplusplus
} // extern "C"
#endif
