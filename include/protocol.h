/**
 * @file protocol.h
 * @brief 網路程式設計期末專題 - Client/Server 統一通訊協定標頭檔 (v1.0)
 * 
 * 架構規範：
 * 1. 傳輸層：Pure TCP + TCP_NODELAY
 * 2. 封包邊界：10 Bytes 固定標頭 (Magic[4] + Type[2] + Length[4]) + Variable Payload
 * 3. 位元組序：所有多字節整數在網路傳輸時一律採用 Network Byte Order (Big-Endian)
 * 4. 座標系統：int16_t 像素整數座標
 */

#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * 1. 系統常數與限制定義
 * ========================================================================= */
#define PROTO_MAGIC             0x43415453U  /* ASCII: "CATS" */
#define PROTO_HEADER_SIZE       10           /* 4(Magic) + 2(Type) + 4(Length) */
#define PROTO_MAX_PAYLOAD_SIZE  4096         /* 單一封包最大 Payload 限制 */

#define MAX_PLAYERS_PER_ROOM    10           /* 單房最多支援 10 人 */
#define MAX_ROOMS_LIST          16           /* 大廳單次最多回傳 16 個房間 */
#define MAX_MECHANISMS          16           /* 單一關卡最多動態機關數 */
#define TOTAL_LEVELS            6            /* 總關卡數 (6大關卡) */
#define MAX_NICKNAME_LEN        16           /* 玩家暱稱最大長度 (含 '\0') */
#define MAX_ERROR_MSG_LEN       64           /* 錯誤/系統提示訊息長度 (含 '\0') */

/* =========================================================================
 * 2. 封包訊息類型 (PacketType)
 * ========================================================================= */
typedef enum {
    /* Client -> Server (0x01xx) */
    C2S_JOIN_LOBBY          = 0x0101,
    C2S_CREATE_ROOM         = 0x0102,
    C2S_JOIN_ROOM           = 0x0103,
    C2S_LIST_ROOMS          = 0x0104,
    C2S_START_GAME          = 0x0105,
    C2S_SELECT_LEVEL        = 0x0106,
    C2S_INPUT_STATE         = 0x0107,
    C2S_EXIT_LEVEL          = 0x0108,
    C2S_LEAVE_ROOM          = 0x0109,

    /* Server -> Client (0x02xx) */
    S2C_LOGIN_OK            = 0x0201,
    S2C_ERROR_MSG           = 0x0202,
    S2C_ROOM_LIST           = 0x0203,
    S2C_ROOM_UPDATE         = 0x0204,
    S2C_LEVEL_MENU          = 0x0205,
    S2C_GAME_START          = 0x0206,
    S2C_STATE_SYNC          = 0x0207,
    S2C_LEVEL_CLEAR         = 0x0208,
    S2C_ROOM_FORCE_CLOSED   = 0x0209
} PacketType;

/* =========================================================================
 * 3. Bitmask 位元旗標定義 (按鍵與角色狀態)
 * ========================================================================= */
/* C2S_INPUT_STATE -> key_mask */
#define INPUT_KEY_LEFT          (1 << 0)     /* 0x01: A / Left */
#define INPUT_KEY_RIGHT         (1 << 1)     /* 0x02: D / Right */
#define INPUT_KEY_JUMP          (1 << 2)     /* 0x04: W / Space */
#define INPUT_KEY_DOWN          (1 << 3)     /* 0x08: S / Down */

/* S2C_STATE_SYNC -> PlayerNetState.state_flags */
#define PSTATE_GROUNDED         (1 << 0)     /* 0x01: 站在地板或他人頭上 */
#define PSTATE_SQUASHED         (1 << 1)     /* 0x02: 被隊友踩在頭下 (Client 禁用跳躍) */
#define PSTATE_HAS_KEY          (1 << 2)     /* 0x04: 目前持有鑰匙 */
#define PSTATE_IN_DOOR          (1 << 3)     /* 0x08: 已進入終點大門 */
#define PSTATE_FROZEN           (1 << 4)     /* 0x10: 關卡3鬼魂凍結狀態 */

/* =========================================================================
 * 4. 封包標頭與 Payload 結構定義 (Host Byte Order 應用層結構)
 * ========================================================================= */

/* 10 Bytes 統一標頭 */
typedef struct {
    uint32_t magic;
    uint16_t type;
    uint32_t length;
} PacketHeader;

/* --- C2S Payloads --- */
typedef struct {
    char nickname[MAX_NICKNAME_LEN];
} PktJoinLobby;

typedef struct {
    uint32_t room_id;
} PktJoinRoom;

typedef struct {
    uint8_t level_id;                        /* 1 ~ 6 */
} PktSelectLevel;

typedef struct {
    uint8_t  key_mask;
    uint8_t  ping_active;                    /* 1: 本幀剛觸發右鍵 Ping, 0: 無 */
    int16_t  ping_x;
    int16_t  ping_y;
    uint8_t  quick_chat_id;                  /* 0: 無, 1~6: Tab 快捷短語 ID */
} PktInputState;

/* --- S2C Payloads --- */
typedef struct {
    uint8_t my_player_id;                    /* 0 ~ 9 */
} PktLoginOk;

typedef struct {
    uint16_t err_code;
    char     msg[MAX_ERROR_MSG_LEN];
} PktErrorMsg;

typedef struct {
    uint32_t room_id;
    uint8_t  current_players;
    uint8_t  max_players;
    uint8_t  is_playing;                     /* 0: 等待中, 1: 遊戲中 */
    char     host_name[MAX_NICKNAME_LEN];
} RoomSummary;

typedef struct {
    uint8_t     room_count;
    RoomSummary rooms[MAX_ROOMS_LIST];
} PktRoomList;

typedef struct {
    uint8_t player_id;
    char    nickname[MAX_NICKNAME_LEN];
} RoomMemberInfo;

typedef struct {
    uint32_t       room_id;
    uint8_t        host_id;
    uint8_t        member_count;
    RoomMemberInfo members[MAX_PLAYERS_PER_ROOM];
} PktRoomUpdate;

typedef struct {
    uint8_t cleared_levels[TOTAL_LEVELS];    /* 0: 未通關, 1: 已通關 */
} PktLevelMenu;

typedef struct {
    uint8_t level_id;                        /* 1 ~ 6 (雙方依此讀取 maps.h) */
} PktGameStart;

typedef struct {
    uint8_t player_id;
    int16_t x;
    int16_t y;
    int8_t  facing;                          /* 1: 面向右, -1: 面向左 */
    uint8_t state_flags;                     /* PSTATE_* bitmask */
    uint8_t active_chat_id;                  /* 0: 不顯示, 1~6: 顯示對應短語氣泡 */
    int16_t active_ping_x;
    int16_t active_ping_y;
    uint8_t has_active_ping;                 /* 1: 顯示波紋特效, 0: 不顯示 */
    uint8_t input_mask;                      /* 當幀有效 INPUT_KEY_* 4-bit 遮罩 (供關卡 5 操作比例顯示) */
} PlayerNetState;

typedef struct {
    uint8_t id;
    uint8_t mech_type;                       /* 機關類型 (計數板/移動平台/風扇/鬼魂等) */
    int16_t x;
    int16_t y;
    int16_t w;                               /* 碰撞箱與繪製寬度，取自 MechanismInitDef */
    int16_t h;                               /* 碰撞箱與繪製高度，取自 MechanismInitDef */
    uint8_t required_players;                /* 啟動門檻；255 表示全員 */
    uint8_t active_players;                  /* 目前滿足互動的人數 */
    int16_t value;                           /* 動態數值 (剩餘人數、風扇開關、鬼魂朝向等) */
} MechanismNetState;

typedef struct {
    uint32_t          server_tick;
    uint8_t           player_count;
    PlayerNetState    players[MAX_PLAYERS_PER_ROOM];
    int16_t           key_x;
    int16_t           key_y;
    uint8_t           door_open;             /* 0: 關閉, 1: 開啟 */
    uint8_t           mechanism_count;
    MechanismNetState mechanisms[MAX_MECHANISMS];
} PktStateSync;

typedef struct {
    uint8_t  level_id;
    uint32_t clear_time_ms;
} PktLevelClear;

typedef struct {
    char reason[MAX_ERROR_MSG_LEN];
} PktRoomForceClosed;

/* =========================================================================
 * 5. 底層 Socket 完整讀寫保證函式 (解決 TCP 黏包/拆包 Short Count)
 * ========================================================================= */
ssize_t proto_writen(int fd, const void *buf, size_t n);
ssize_t proto_readn(int fd, void *buf, size_t n);

/* 打包並發送完整封包 (自動加上 10 Bytes Header 與網路位元組序轉換) */
int proto_send_packet(int sockfd, uint16_t type, const void *payload_buf, uint32_t payload_len);

/* =========================================================================
 * 6. 序列化 / 反序列化輔助函式 (避免 C Struct Padding 問題)
 * ========================================================================= */
/* Header 編解碼 */
void proto_pack_header(uint8_t *dst, uint16_t type, uint32_t payload_len);
bool proto_unpack_header(const uint8_t *src, PacketHeader *out_hdr);

/* C2S 編解碼 */
uint32_t proto_pack_join_lobby(uint8_t *dst, const PktJoinLobby *pkt);
bool     proto_unpack_join_lobby(const uint8_t *src, uint32_t len, PktJoinLobby *out);

uint32_t proto_pack_join_room(uint8_t *dst, const PktJoinRoom *pkt);
bool     proto_unpack_join_room(const uint8_t *src, uint32_t len, PktJoinRoom *out);

uint32_t proto_pack_select_level(uint8_t *dst, const PktSelectLevel *pkt);
bool     proto_unpack_select_level(const uint8_t *src, uint32_t len, PktSelectLevel *out);

uint32_t proto_pack_input_state(uint8_t *dst, const PktInputState *pkt);
bool     proto_unpack_input_state(const uint8_t *src, uint32_t len, PktInputState *out);

/* S2C 編解碼 */
uint32_t proto_pack_login_ok(uint8_t *dst, const PktLoginOk *pkt);
bool     proto_unpack_login_ok(const uint8_t *src, uint32_t len, PktLoginOk *out);

uint32_t proto_pack_error_msg(uint8_t *dst, const PktErrorMsg *pkt);
bool     proto_unpack_error_msg(const uint8_t *src, uint32_t len, PktErrorMsg *out);

uint32_t proto_pack_room_list(uint8_t *dst, const PktRoomList *pkt);
bool     proto_unpack_room_list(const uint8_t *src, uint32_t len, PktRoomList *out);

uint32_t proto_pack_room_update(uint8_t *dst, const PktRoomUpdate *pkt);
bool     proto_unpack_room_update(const uint8_t *src, uint32_t len, PktRoomUpdate *out);

uint32_t proto_pack_level_menu(uint8_t *dst, const PktLevelMenu *pkt);
bool     proto_unpack_level_menu(const uint8_t *src, uint32_t len, PktLevelMenu *out);

uint32_t proto_pack_game_start(uint8_t *dst, const PktGameStart *pkt);
bool     proto_unpack_game_start(const uint8_t *src, uint32_t len, PktGameStart *out);

uint32_t proto_pack_state_sync(uint8_t *dst, const PktStateSync *pkt);
bool     proto_unpack_state_sync(const uint8_t *src, uint32_t len, PktStateSync *out);

uint32_t proto_pack_level_clear(uint8_t *dst, const PktLevelClear *pkt);
bool     proto_unpack_level_clear(const uint8_t *src, uint32_t len, PktLevelClear *out);

uint32_t proto_pack_room_force_closed(uint8_t *dst, const PktRoomForceClosed *pkt);
bool     proto_unpack_room_force_closed(const uint8_t *src, uint32_t len, PktRoomForceClosed *out);

#ifdef __cplusplus
}
#endif

#endif /* PROTOCOL_H */