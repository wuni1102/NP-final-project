/**
 * @file client_state.h
 * @brief Client 端全域狀態機、Mutex 雙緩衝區與視覺插值結構定義 (Step 1)
 */

#ifndef CLIENT_STATE_H
#define CLIENT_STATE_H

#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>
#include "raylib.h"
#include "protocol.h"
#include "maps.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * 1. Client 畫面狀態機列舉 (5 大主要狀態 + 斷線/錯誤彈窗狀態)
 * ========================================================================= */
typedef enum {
    SCREEN_TITLE_LOGIN = 0,     /* 輸入 Server IP、Port、玩家暱稱 */
    SCREEN_LOBBY,               /* 房間列表、創建房間、輸入房號加入 */
    SCREEN_WAITING_ROOM,        /* 等待室成員名單、房主點擊開始遊戲 */
    SCREEN_LEVEL_SELECT,        /* 6 大關卡選關介面 (含已通關皇冠標記) */
    SCREEN_IN_GAME              /* 60 FPS 遊戲進行中 (渲染 + 輸入採集) */
} ClientScreenState;

typedef enum {
    EXIT_MENU_NONE = 0,
    EXIT_MENU_LOBBY,
    EXIT_MENU_GAME
} ExitMenuMode;

/* =========================================================================
 * 2. 快捷溝通短語表與貓咪角色色票定義
 * ========================================================================= */
#define QUICK_CHAT_COUNT        6
#define CHAT_DISPLAY_DURATION   2.5f    /* 頭頂氣泡顯示秒數 */
#define PING_DISPLAY_DURATION   1.8f    /* Mouse Ping 波紋持續秒數 */
#define LEVEL_CLEAR_BANNER_TIME 2.0f    /* 通關橫幅提示持續秒數 */

/* 6 組預設 Tab 快捷短語 (ID 1~6，0 為無) */
static const char * const QUICK_CHAT_TEXTS[QUICK_CHAT_COUNT + 1] = {
    "",
    "Step on me!",
    "Wait up!",
    "Ready!",
    "Get the key!",
    "To the door!",
    "Nice!"
};

/* 10 位玩家的專屬貓咪顏色 (依 player_id 0~9 分配) */
static const Color PLAYER_CAT_COLORS[MAX_PLAYERS_PER_ROOM] = {
    { 255, 110, 110, 255 }, /* 0: 珊瑚紅 */
    { 100, 175, 255, 255 }, /* 1: 天空藍 */
    { 120, 225, 145, 255 }, /* 2: 薄荷綠 */
    { 255, 215, 95,  255 }, /* 3: 檸檬黃 */
    { 205, 135, 255, 255 }, /* 4: 薰衣草紫 */
    { 255, 165, 85,  255 }, /* 5: 蜜柑橘 */
    { 105, 230, 235, 255 }, /* 6: 湖水青 */
    { 255, 145, 200, 255 }, /* 7: 櫻花粉 */
    { 180, 155, 125, 255 }, /* 8: 奶茶棕 */
    { 175, 185, 200, 255 }  /* 9: 銀霜灰 */
};

/* =========================================================================
 * 3. 視覺渲染專用結構 (Main Thread 本地插值與特效狀態)
 * ========================================================================= */
typedef struct {
    bool    active;
    uint8_t player_id;
    char    nickname[MAX_NICKNAME_LEN];

    /* 網路目標座標 (來自 S2C_STATE_SYNC) */
    float   target_x;
    float   target_y;

    /* 本地線性插值後實際繪製座標 (消除 30Hz 廣播抖動) */
    float   render_x;
    float   render_y;

    int8_t  facing;
    uint8_t state_flags;

    /* 頭頂氣泡狀態 */
    uint8_t chat_id;
    float   chat_timer;

    /* 滑鼠 Ping 波紋特效狀態 */
    bool    ping_visible;
    float   ping_x;
    float   ping_y;
    float   ping_timer;
} RenderPlayer;

/* =========================================================================
 * 4. 受 Mutex 保護的網路共享緩衝區 (Receiver Thread 寫入 / Main Thread 讀取)
 * ========================================================================= */
typedef struct {
    bool              has_pending_screen;
    ClientScreenState pending_screen;

    uint8_t           my_player_id;
    bool              logged_in;

    /* 大廳房間列表快取 */
    PktRoomList       room_list;

    /* 當前所在房間資訊快取 */
    PktRoomUpdate     room_info;

    /* 6 大關卡已通關狀態 (0: 未過, 1: 已過) */
    uint8_t           cleared_levels[TOTAL_LEVELS];

    /* 當前正在遊玩的關卡 ID (1~6) */
    uint8_t           current_level_id;

    /* 最新收到的遊戲畫面快照 */
    bool              has_new_sync;
    PktStateSync      latest_sync;

    /* 通關結算提示快取 */
    bool              show_clear_banner;
    uint32_t          last_clear_time_ms;

    /* 系統錯誤或斷線強制關閉彈窗訊息 */
    bool              has_alert_popup;
    bool              is_force_closed;      /* true 代表需退回大廳並重置房間狀態 */
    char              alert_message[MAX_ERROR_MSG_LEN];
} SharedNetBuffer;

/* =========================================================================
 * 5. Client 總體上下文 (ClientContext)
 * ========================================================================= */
typedef struct {
    /* 網路連線資訊 */
    int               sockfd;
    bool              is_connected;
    pthread_t         recv_thread;
    bool              recv_thread_running;

    /* 執行緒安全共享緩衝區 */
    pthread_mutex_t   net_mutex;
    SharedNetBuffer   net_buf;

    /* --- 以下欄位僅由 Main Thread (60 FPS GUI) 讀寫，無需上鎖 --- */
    ClientScreenState current_screen;
    uint8_t           my_player_id;
    char              my_nickname[MAX_NICKNAME_LEN];
    char              server_ip[64];
    char              server_port[16];

    /* 本地 UI 快取副本 */
    PktRoomList       local_room_list;
    PktRoomUpdate     local_room_info;
    uint8_t           local_cleared_levels[TOTAL_LEVELS];
    uint8_t           active_level_id;

    /* 遊戲內即時快照與視覺插值物件 */
    PktStateSync      current_snap;
    RenderPlayer      render_players[MAX_PLAYERS_PER_ROOM];
    float             clear_banner_timer;
    uint32_t          clear_time_ms;

    /* 本地一次性輸入事件暫存 (送出該幀封包後立即歸零) */
    bool              tab_wheel_open;
    uint8_t           pending_chat_id;
    bool              pending_ping_active;
    int16_t           pending_ping_x;
    int16_t           pending_ping_y;

    /* 錯誤 / 斷線提示彈窗狀態 */
    bool              popup_visible;
    bool              popup_kick_to_lobby;
    char              popup_text[MAX_ERROR_MSG_LEN];
    ExitMenuMode      exit_menu_mode;
    bool              exit_menu_escape_held;
} ClientContext;

/* =========================================================================
 * 6. 狀態管理與雙緩衝區操作介面
 * ========================================================================= */
void client_state_init(ClientContext *ctx);
void client_state_destroy(ClientContext *ctx);

/* 重置單局遊戲內的插值玩家與特效計時器 (進入關卡時呼叫) */
void client_state_reset_ingame(ClientContext *ctx, uint8_t level_id);

/* Main Thread 每幀開頭呼叫：將 SharedNetBuffer 同步到本地狀態並更新插值 */
void client_state_sync_from_net(ClientContext *ctx, float dt);

/* Receiver Thread 專用：執行緒安全寫入各類 S2C 封包結果 */
void client_netbuf_on_login_ok(ClientContext *ctx, uint8_t player_id);
void client_netbuf_on_error(ClientContext *ctx, const char *msg);
void client_netbuf_on_room_list(ClientContext *ctx, const PktRoomList *list);
void client_netbuf_on_room_update(ClientContext *ctx, const PktRoomUpdate *update);
void client_netbuf_on_level_menu(ClientContext *ctx, const PktLevelMenu *menu);
void client_netbuf_on_game_start(ClientContext *ctx, uint8_t level_id);
void client_netbuf_on_state_sync(ClientContext *ctx, const PktStateSync *sync);
void client_netbuf_on_level_clear(ClientContext *ctx, uint8_t level_id, uint32_t clear_time_ms);
void client_netbuf_on_force_closed(ClientContext *ctx, const char *reason);

#ifdef __cplusplus
}
#endif

#endif /* CLIENT_STATE_H */