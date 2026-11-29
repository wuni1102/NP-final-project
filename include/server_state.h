/**
 * @file server_state.h
 * @brief Server 端全域狀態、雙層 ID 生命週期、房間狀態機與執行緒同步結構
 */

#ifndef SERVER_STATE_H
#define SERVER_STATE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#include <pthread.h>
#include "protocol.h"
#include "server_physics.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * 1. 雙層狀態機列舉 (大廳層級 vs 房間層級)
 * ========================================================================= */
typedef enum {
    CLIENT_STATE_CONNECTED = 0, /* 已建立 TCP 連線，尚未完成 C2S_JOIN_LOBBY */
    CLIENT_STATE_LOBBY,         /* 位於大廳，已分配 conn_id，尚未進房 */
    CLIENT_STATE_ROOM           /* 已進入特定房間，分配 slot_id (0~9) */
} ClientConnState;

typedef enum {
    ROOM_STATE_WAITING = 0,     /* 等待室 */
    ROOM_STATE_LEVEL_SELECT,    /* 選關畫面 */
    ROOM_STATE_IN_GAME          /* 遊戲進行中 (60 Hz 物理與快照同步) */
} RoomLifecycleState;

typedef struct ServerRoom ServerRoom;

/* =========================================================================
 * 2. 連線玩家結構 (ServerClient)
 * ========================================================================= */
typedef struct ServerClient {
    uint32_t            conn_id;
    int                 sockfd;
    pthread_mutex_t     send_mutex;   /* 葉節點鎖：僅保護 sockfd 寫入與關閉 */
    int                 ref_count;    /* 原子參考計數，確保跨執行緒非同步發送安全 */

    ClientConnState     state;        /* 受 g_lobby.mutex 保護 */
    char                nickname[MAX_NICKNAME_LEN];

    ServerRoom         *room;         /* 所屬房間指標 (僅在持有 g_lobby.mutex 時讀寫) */
    uint32_t            room_id;
    uint8_t             slot_id;      /* 房內槽位 0 ~ 9 (對應貓咪顏色) */

    struct ServerClient *next;        /* 全域連線鏈結串列 (受 g_lobby.mutex 保護) */
} ServerClient;

/* =========================================================================
 * 3. 遊戲房間結構 (ServerRoom) - 鎖階層：g_lobby.mutex -> room->mutex
 * ========================================================================= */
struct ServerRoom {
    uint32_t           room_id;
    RoomLifecycleState state;
    uint8_t            host_slot;     /* 房主槽位 (0 ~ 9) */
    uint8_t            member_count;
    ServerClient      *members[MAX_PLAYERS_PER_ROOM];

    uint8_t            cleared_levels[TOTAL_LEVELS];
    ServerLevelState   level_state;
    struct timespec    level_start_time;

    pthread_t          thread;
    pthread_mutex_t    mutex;
    pthread_cond_t     cond;
    bool               closing;

    struct ServerRoom *next;          /* 全域房間鏈結串列 (受 g_lobby.mutex 保護) */
};

/* =========================================================================
 * 4. 全域大廳與伺服器管理結構
 * ========================================================================= */
typedef struct {
    pthread_mutex_t mutex;            /* 全域大廳鎖 g_lobby_mutex */
    uint32_t        next_conn_id;
    uint32_t        next_room_id;
    ServerClient   *clients_head;
    ServerRoom     *rooms_head;
} ServerLobby;

extern ServerLobby g_lobby;

/* =========================================================================
 * 5. Socket 安全發送與參考計數 API (server_main.c)
 * ========================================================================= */
void server_client_retain(ServerClient *c);
void server_client_release(ServerClient *c);
void server_client_close_socket(ServerClient *c);

bool server_send_raw(ServerClient *c, const uint8_t *buf, size_t len);
bool server_send_packet(ServerClient *c, uint16_t type, const void *payload, uint32_t payload_len);
void server_send_error(ServerClient *c, uint16_t err_code, const char *msg);

/* =========================================================================
 * 6. 大廳與房間生命週期管理 API (server_room.c)
 * ========================================================================= */
void server_lobby_init(void);
void server_broadcast_room_list_to_lobby(void);
void server_send_room_list_to_client(ServerClient *c);

void server_handle_create_room(ServerClient *c);
void server_handle_join_room(ServerClient *c, uint32_t room_id);
void server_handle_leave_room(ServerClient *c, bool is_disconnect);
void server_handle_start_game(ServerClient *c);
void server_handle_select_level(ServerClient *c, uint8_t level_id);
void server_handle_exit_level(ServerClient *c);
void server_handle_input_state(ServerClient *c, const PktInputState *pkt);

#ifdef __cplusplus
}
#endif

#endif /* SERVER_STATE_H */
