// test_c.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include <ctype.h>

#include "export_c_api.h"  // lt_*, rc_* C API

// --------- 유틸 ---------
static void trim_newline(char* s) {
    if (!s) return;
    size_t n = strlen(s);
    if (n && s[n-1] == '\n') s[n-1] = '\0';
}

static void wait_enter(const char* msg) {
    if (!msg) msg = "Press Enter to continue...";
    printf("%s", msg);
    fflush(stdout);
    // 입력 버퍼 비우고 엔터 대기
    int c;
    // 남은 입력 버퍼 비움
    while ((c = getchar()) != '\n' && c != EOF) { /* discard */ }
    // 엔터 입력 기다림
    c = getchar();
    (void)c;
}

static int read_line(char* out, size_t cap) {
    if (!fgets(out, (int)cap, stdin)) return 0;
    trim_newline(out);
    return 1;
}

static int read_index(const char* prompt, int min, int max, int allow_cancel) {
    char buf[256];
    for (;;) {
        printf("%s", prompt);
        fflush(stdout);
        if (!read_line(buf, sizeof(buf))) return -1;
        if (allow_cancel && buf[0] == '\0') return -1;
        char* endp = NULL;
        long v = strtol(buf, &endp, 10);
        if (endp != buf && *endp == '\0' && v >= min && v <= max) return (int)v;
        printf("Invalid input. Try again.\n");
    }
}

static void print_json(const char* title, const char* json_str) {
    if (!json_str) json_str = "";
    if (title && *title) printf("=== %s ===\n", title);
    printf("%s\n", json_str);
}

// JSON: {"groupId":123} 형태에서 숫자만 추출 (아주 단순 파서)
static int extract_group_id(const char* json_str, int* out_gid) {
    if (!json_str || !out_gid) return 0;
    const char* p = strstr(json_str, "\"groupId\"");
    if (!p) p = strstr(json_str, "groupId");
    if (!p) return 0;
    p = strchr(p, ':');
    if (!p) return 0;
    p++; // after ':'
    while (*p && isspace((unsigned char)*p)) p++;
    char* endp = NULL;
    long v = strtol(p, &endp, 10);
    if (endp == p) return 0;
    *out_gid = (int)v;
    return 1;
}

// 2단계 버퍼 패턴 헬퍼
static int fetch_into_string(int32_t (*fn)(char*, size_t), char** out) {
    int32_t need = fn(NULL, 0);
    if (need < 0) return 0;
    char* buf = (char*)malloc((size_t)need + 1);
    if (!buf) return 0;
    int32_t wrote = fn(buf, (size_t)need + 1);
    if (wrote < 0) { free(buf); return 0; }
    *out = buf;
    return 1;
}

// 디바이스 이름 가져오기 2단계 호출
static int get_device_name(LocalTrackManagerHandle lth, LT_TrackType t, int idx, char** out_name) {
    int32_t need = lt_get_device_name(lth, t, idx, NULL, 0);
    if (need < 0) return 0;
    char* buf = (char*)malloc((size_t)need + 1);
    if (!buf) return 0;
    int32_t wrote = lt_get_device_name(lth, t, idx, buf, (size_t)need + 1);
    if (wrote < 0) { free(buf); return 0; }
    *out_name = buf;
    return 1;
}

// 디바이스 선택 및 트랙 생성
static MediaStreamTrackHandle run_ltm_interactive(LocalTrackManagerHandle lth, LT_TrackType type) {
    int32_t count = lt_get_device_count(lth, type);
    if (count <= 0) {
        printf("[Error] No devices available for this type.\n");
        return NULL;
    }

    printf("\n=============================\n");
    if (type == LT_TrackType_Audio) printf(" Audio Device List\n");
    else                            printf(" Video Device List\n");
    printf("-----------------------------\n");

    for (int i = 0; i < count; ++i) {
        char* name = NULL;
        if (!get_device_name(lth, type, i, &name)) {
            printf("[%d] <error>\n", i);
        } else {
            printf("[%d] %s\n", i, name);
            free(name);
        }
    }

    int idx = read_index(">>> index = ", 0, count - 1, /*allow_cancel*/1);
    if (idx < 0) {
        printf("Canceled.\n");
        return NULL;
    }

    MediaStreamTrackHandle th = lt_get_track(lth, type, idx);
    if (!th) {
        printf("[Error] Failed to create track.\n");
        return NULL;
    }

    LT_TrackType tt = lt_track_get_type(th);
    const char* tname = (tt == LT_TrackType_Audio) ? "audio"
                        : (tt == LT_TrackType_Video ? "video" : "video(opencv)");
    printf("SUCCESS: Track created. type=%s\n", tname);
    return th;
}

// 콜백 구현
static void on_transport_state(const char* kind, const char* state, void* user) {
    (void)user;
    printf("[TRANSPORT] %s -> %s\n", kind ? kind : "(null)", state ? state : "(null)");
}

static void on_groups_updated(const char* groups_json, void* user) {
    (void)user;
    print_json("Groups updated", groups_json);
}

static void on_chat_recv(const char* chat_json, void* user) {
    (void)user;
    print_json("Chat message received", chat_json);
}

int main(int argc, char** argv) {
    // 인자: <serverUrl> <roomId> <userId>
    const char* serverUrl = (argc > 1) ? argv[1] : "https://test.coconutwaffle.org:7000";
    const char* roomId    = (argc > 2) ? argv[2] : "default-room";
    const char* userId    = (argc > 3) ? argv[3] : "user-computer";

    printf("[APP] Starting client\n");
    printf("[APP]   serverUrl = %s\n", serverUrl);
    printf("[APP]   roomId    = %s\n", roomId);
    printf("[APP]   userId    = %s\n", userId);

    // LocalTrackManager
    LocalTrackManagerHandle lth = lt_create();
    if (!lth) {
        fprintf(stderr, "[ERR] lt_create failed\n");
        return 1;
    }

    // RoomClient
    RoomClientHandle rc = rc_create(serverUrl, 5000);
    if (!rc) {
        fprintf(stderr, "[ERR] rc_create failed\n");
        lt_destroy(lth);
        return 1;
    }

    // 콜백 등록
    rc_set_transport_state_cb(rc, on_transport_state, NULL);
    rc_set_groups_updated_cb(rc, on_groups_updated, NULL);
    rc_set_chat_recv_cb(rc, on_chat_recv, NULL);

    // 룸 조인
    printf("[JOIN] Joining room...\n");
    if (rc_join(rc, roomId, userId, 8000) != 0) {
        fprintf(stderr, "[ERR] rc_join failed\n");
        rc_destroy(rc);
        lt_destroy(lth);
        return 1;
    }
    printf("[JOIN] Joined.\n");

    // 채팅 (broadcast)
    {
        const char* text = "Hello from C client";
        const char* send_to = "null"; // broadcast 의미
        // 2단계 버퍼 패턴
        int32_t need = rc_chat_send(rc, text, "broadcast", send_to, NULL, 0, 8000);
        if (need >= 0) {
            char* buf = (char*)malloc((size_t)need + 1);
            if (buf) {
                rc_chat_send(rc, text, "broadcast", send_to, buf, (size_t)need + 1, 8000);
                print_json("chatSend result", buf);
                free(buf);
            }
        }
    }

    // 채팅 히스토리
    {
        int32_t need = rc_chat_history(rc, 0, 100, NULL, 0, 8000);
        if (need >= 0) {
            char* buf = (char*)malloc((size_t)need + 1);
            if (buf) {
                rc_chat_history(rc, 0, 100, buf, (size_t)need + 1, 8000);
                print_json("chatHistory", buf);
                free(buf);
            }
        }
    }

    // 그룹 테스트
    int created_gid = -1;
    {
        int32_t need = rc_set_group(rc, 0, "NULL", "NULL", NULL, 0, 8000);
        if (need >= 0) {
            char* buf = (char*)malloc((size_t)need + 1);
            if (buf) {
                rc_set_group(rc, 0, "NULL", "NULL", buf, (size_t)need + 1, 8000);
                print_json("setGroup result", buf);
                if (!extract_group_id(buf, &created_gid)) {
                    printf("[GROUP] WARN: failed to parse groupId, fallback to 0\n");
                    created_gid = 0; // (서버가 새 ID를 주는 경우 이 값은 다를 수 있음)
                }
                free(buf);
            }
        }

        // 잠깐 대기
        // (여기서는 간단히 짧은 루프)
        for (volatile int i=0; i<100000000; ++i) { /* tiny delay */ }

        // 삭제
        if (created_gid >= 0) {
            int32_t need2 = rc_del_group(rc, created_gid, NULL, 0, 8000);
            if (need2 >= 0) {
                char* buf2 = (char*)malloc((size_t)need2 + 1);
                if (buf2) {
                    rc_del_group(rc, created_gid, buf2, (size_t)need2 + 1, 8000);
                    print_json("delGroup result", buf2);
                    free(buf2);
                }
            }
        }
    }

    // 오디오/비디오 트랙 선택
    MediaStreamTrackHandle audio_track = run_ltm_interactive(lth, LT_TrackType_Audio);

    printf("cv video (y/n): ");
    fflush(stdout);
    char line[64];
    if (!read_line(line, sizeof(line))) line[0] = '\0';
    int use_cv = (line[0] == 'y' || line[0] == 'Y');

    MediaStreamTrackHandle video_track =
        run_ltm_interactive(lth, use_cv ? LT_TrackType_VideoOpenCV : LT_TrackType_Video);

    if (video_track && audio_track) {
        // 네이티브 포인터 얻기 (non-owning)
        const void* anative = lt_track_get_native(audio_track);
        const void* vnative = lt_track_get_native(video_track);

        // 오디오/비디오 프로듀싱
        char apid[128]; char vpid[128];
        int32_t alen = rc_start_producing(rc, anative, apid, sizeof(apid), 300);
        int32_t vlen = rc_start_producing(rc, vnative, vpid, sizeof(vpid), 300);
        if (alen > 0 && alen < (int32_t)sizeof(apid)) apid[alen] = '\0';
        if (vlen > 0 && vlen < (int32_t)sizeof(vpid)) vpid[vlen] = '\0';

        printf("[MAIN] Produced audioId=%s, videoId=%s\n",
               (alen > 0 && alen < (int32_t)sizeof(apid)) ? apid : "(err)",
               (vlen > 0 && vlen < (int32_t)sizeof(vpid)) ? vpid : "(err)");

        // 그룹 설정 (응답 JSON 그대로 출력)
        int32_t need = rc_set_group(rc, 0,
                                    (vlen > 0 && vlen < (int32_t)sizeof(vpid)) ? vpid : "NULL",
                                    (alen > 0 && alen < (int32_t)sizeof(apid)) ? apid : "NULL",
                                    NULL, 0, 300);
        if (need >= 0) {
            char* buf = (char*)malloc((size_t)need + 1);
            if (buf) {
                rc_set_group(rc, 0,
                             (vlen > 0 && vlen < (int32_t)sizeof(vpid)) ? vpid : "NULL",
                             (alen > 0 && alen < (int32_t)sizeof(apid)) ? apid : "NULL",
                             buf, (size_t)need + 1, 300);
                print_json("set_group", buf);
                free(buf);
            }
        }
    } else {
        printf("[MAIN] No track selected.\n");
    }

    // 종료
    wait_enter(NULL);
    printf("[APP] Leaving room...\n");
    rc_leave(rc, 8000);
    printf("[APP] Bye.\n");

    // 정리
    if (video_track) lt_release_track(video_track);
    if (audio_track) lt_release_track(audio_track);
    rc_destroy(rc);
    lt_destroy(lth);
    return 0;
}
