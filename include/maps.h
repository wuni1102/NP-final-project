/**
 * @file maps.h
 * @brief 網路程式設計期末專題 - 6 大關卡靜態地形與初始機關配置表 (v1.0)
 *
 * 設計規範：
 * 1. 標準世界解析度：1280 x 720 (16:9 視窗)
 * 2. 座標原點：(0, 0) 位於視窗左上角，X 軸向右為正，Y 軸向下為正
 * 3. 角色標準碰撞箱 (AABB)：32 x 36 px
 * 4. 伺服器與客戶端共用此標頭檔，確保渲染畫面與物理碰撞框 100% 精準對齊
 */

#ifndef MAPS_H
#define MAPS_H

#include <stdint.h>
#include "protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * 1. 遊戲世界與角色物理尺寸常數
 * ========================================================================= */
#define WORLD_WIDTH             1280
#define WORLD_HEIGHT            720

#define PLAYER_WIDTH            32
#define PLAYER_HEIGHT           36
#define KEY_WIDTH               24
#define KEY_HEIGHT              32
#define DOOR_WIDTH              48
#define DOOR_HEIGHT             64

#define MAX_STATIC_PLATFORMS    20
#define MAX_INIT_MECHANISMS     MAX_MECHANISMS  /* 與 protocol.h 保持一致 (16) */
#define MAX_LOBBY_PLATFORMS     10

/* 關卡 2 (Time Sync) 可調倒數參數 (單位：毫秒) */
#define LEVEL2_COUNTDOWN_MS       10000
#define LEVEL2_MAX_SUM_ERROR_MS_PER_PLAYER 500

/* 關卡 3 (Ghost Gaze) 鬼魂停止時箭頭順時針轉動間隔秒數 */
#define LEVEL3_ARROW_INTERVAL_SEC 0.8f
#define LEVEL3_ROOM_CEILING_Y      460
#define LEVEL3_ROOM_RIGHT_WALL_X   1036

/* 關卡 6 (Relay Jump) 開始操作後維持控制權的延遲秒數 */
#define LEVEL6_TURN_HOLD_SEC    0.2f

/* =========================================================================
 * 2. 動態機關類型列舉 (對應 protocol.h -> MechanismNetState.mech_type)
 * ========================================================================= */
typedef enum {
    MECH_NONE               = 0,
    MECH_MOVING_PLATFORM    = 1,  /* 上下/左右往復移動平台 (value: 移動方向或相位) */
    MECH_COUNT_PLATFORM     = 2,  /* 計數升降平台 (value: 還差幾人達到門檻，0代表啟動) */
    MECH_SWEEPING_BAR       = 3,  /* 關卡1：中央定時掃過的障礙移動桿 */
    MECH_SYNC_BUTTON        = 4,  /* 關卡2：個人紅色計時停止按鈕 (value: 0未按, 1已按) */
    MECH_GHOST              = 5,  /* 關卡3：鬼魂敵人 (value: 0凍結, 1移動中; 方向見 param1) */
    MECH_GOAL_PIPE          = 6,  /* 關卡3：鬼魂目標綠色水管 */
    MECH_FAN                = 7,  /* 關卡4：吹風電風扇 (吹拂風力強度見 param1) */
    MECH_SPRING             = 8   /* 關卡4：彈簧床 (彈跳初速度見 param1) */
} MechanismType;

/* =========================================================================
 * 3. 地圖基礎結構定義
 * ========================================================================= */
typedef struct {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
    uint8_t required_players;  /* 靜態平台互動所需玩家數；0 表示無限制 */
    uint8_t required_stack;    /* 靜態平台需疊幾層玩家才能站上；0 表示無限制 */
} MapRect;

typedef struct {
    uint8_t id;
    uint8_t mech_type;      /* MechanismType */
    int16_t x;              /* 初始左上角 X */
    int16_t y;              /* 初始左上角 Y */
    int16_t w;              /* 碰撞箱寬度 */
    int16_t h;              /* 碰撞箱高度 */
    int16_t min_bound;      /* 移動範圍下限 (X 或 Y) */
    int16_t max_bound;      /* 移動範圍上限 (X 或 Y) */
    int16_t speed;          /* 移動速度 (px/sec) */
    int16_t init_value;     /* 初始數值 (如計數板門檻人數、鬼魂方向等) */
    uint8_t required_players; /* 啟動機關所需玩家數；0 為無限制，255 為全員 */
} MechanismInitDef;

#define MECH_REQUIRE_ALL_PLAYERS 255

typedef struct {
    uint8_t          level_id;
    const char      *level_name;

    /* 玩家出生點基準 (第 i 位玩家可依 spawn_x + i * spawn_spacing_x 錯開站立) */
    int16_t          spawn_x;
    int16_t          spawn_y;
    int16_t          spawn_spacing_x;

    /* 鑰匙與終點大門初始座標 (若該關無需鑰匙如關卡2，key_x 設為 -100) */
    int16_t          key_x;
    int16_t          key_y;
    int16_t          door_x;
    int16_t          door_y;
    uint8_t          door_starts_open; /* 1: 開局大門即開啟 (如關卡2過關後), 0: 需鑰匙 */

    /* 靜態地形與牆壁 (包含外框邊界) */
    uint8_t          platform_count;
    MapRect          platforms[MAX_STATIC_PLATFORMS];

    /* 動態機關初始清單 */
    uint8_t          mechanism_count;
    MechanismInitDef mechanisms[MAX_INIT_MECHANISMS];
} LevelMapData;

typedef struct {
    int16_t          spawn_x;
    int16_t          spawn_y;
    int16_t          spawn_spacing_x;
    int16_t          move_speed;
    int16_t          jump_velocity;
    int16_t          gravity;
    MapRect          floor;
    uint8_t          platform_count;
    MapRect          platforms[MAX_LOBBY_PLATFORMS];
} LobbyMapData;

static const LobbyMapData LOBBY_MAP = {
    .spawn_x          = 170,
    .spawn_y          = 604,
    .spawn_spacing_x  = 170,
    .move_speed       = 240,
    .jump_velocity    = -460,
    .gravity          = 980,
    .floor            = { 0, 640, 1280, 80, 0, 0 },
    .platform_count   = 5,
    .platforms = {
        { 140, 450, 260, 18, 0, 0 },
        { 880, 500, 260, 18, 0, 0 },
        { 680, 250, 260, 18, 0, 0 },
        { 0,    0,    24,   720, 0, 0 }, /* 左牆 */
        { 1256, 0,    24,   720, 0, 0 } /* 右牆 */
    }
};

/* =========================================================================
 * 4. 6 大關卡完整配置資料 (1280 x 720)
 * ========================================================================= */
static const LevelMapData GAME_LEVELS[TOTAL_LEVELS] = {
    /* ---------------------------------------------------------------------
     * 關卡 1：計數平台與移動桿
     * 右側上下移動接駁板 + 中央計數平台(需站滿人數才下降躲避移動桿) + 右上大門
     * --------------------------------------------------------------------- */
    {
        .level_id         = 1,
        .level_name       = "LEVEL 1: COUNT & SWEEP",
        .spawn_x          = 100,
        .spawn_y          = 680 - PLAYER_HEIGHT,
        .spawn_spacing_x  = 36,
        .key_x            = 860,
        .key_y            = 380,
        .door_x           = 1080,
        .door_y           = 136,
        .door_starts_open = 0,
        .platform_count   = 7,
        .platforms = {
            { 0,    0,    1280, 24,  0, 0 }, /* 頂部天花板 */
            { 0,    680,  1280, 40,  0, 0 }, /* 底部地板 */
            { 0,    0,    24,   720, 0, 0 }, /* 左牆 */
            { 1256, 0,    24,   720, 0, 0 }, /* 右牆 */
            { 24,   400,  580,  24,  0, 0 }, /* 中層主平台 */
            { 340,  200,  916,  24,  0, 0 }, /* 上層通往大門長平台 */
            { 820,  420,  220,  24,  0, 0 }  /* 右側鑰匙平台 */
        },
        .mechanism_count  = 4,
        .mechanisms = {
            /* ID 0: 左側計數板 (兩人啟動後上升至門平台上方兩個角色高度) */
            { 0, MECH_COUNT_PLATFORM,  80, 376, 160, 20, 128, 376, 90, 0, 2 },
            /* ID 1: 中央計數板 (兩人啟動後下降超過一個角色高度) */
            { 1, MECH_COUNT_PLATFORM,  620, 400, 180, 20, 472, 400, 90, 0, 2 },
            /* ID 2: 右側上下接駁升降板 */
            { 2, MECH_MOVING_PLATFORM, 1080,580, 140, 20, 400, 680-PLAYER_HEIGHT, 120, 1, 0 },
            /* ID 3: 中央水平來回掃蕩障礙桿 */
            { 3, MECH_SWEEPING_BAR,    340, 230, 24, 200, 380, 900, 160, 1 }
        }
    },

    /* ---------------------------------------------------------------------
     * 關卡 2：時間同步挑戰
     * 上下兩層平台配置個人紅色按鈕，全員按下後誤差總和小於門檻即開啟右下大門
     * --------------------------------------------------------------------- */
    {
        .level_id         = 2,
        .level_name       = "LEVEL 2: TIME SYNC",
        .spawn_x          = 120,
        .spawn_y          = 640,
        .spawn_spacing_x  = 45,
        .key_x            = -100, /* 本關無鑰匙，由時間結算直接開門 */
        .key_y            = -100,
        .door_x           = 1140,
        .door_y           = 616,
        .door_starts_open = 0,
        .platform_count   = 5,
        .platforms = {
            { 0,    0,    1280, 24  },
            { 0,    680,  1280, 40  },
            { 0,    0,    24,   720 },
            { 1256, 0,    24,   720 },
            { 140,  440,  1000, 24  }  /* 中央懸空長平台 */
        },
        .mechanism_count  = 11,
        .mechanisms = {
            /* 預置 10 個紅色按鈕位置 (上層懸空平台 5 個、下層地板 5 個；Server 依實際人數 N 啟用前 N 個) */
            { 0, MECH_SYNC_BUTTON, 220, 424, 32, 16, 0, 0, 0, 0, 0 },
            { 1, MECH_SYNC_BUTTON, 410, 424, 32, 16, 0, 0, 0, 0, 0 },
            { 2, MECH_SYNC_BUTTON, 600, 424, 32, 16, 0, 0, 0, 0, 0 },
            { 3, MECH_SYNC_BUTTON, 790, 424, 32, 16, 0, 0, 0, 0, 0 },
            { 4, MECH_SYNC_BUTTON, 980, 424, 32, 16, 0, 0, 0, 0, 0 },
            { 5, MECH_SYNC_BUTTON, 220, 664, 32, 16, 0, 0, 0, 0, 0 },
            { 6, MECH_SYNC_BUTTON, 410, 664, 32, 16, 0, 0, 0, 0, 0 },
            { 7, MECH_SYNC_BUTTON, 600, 664, 32, 16, 0, 0, 0, 0, 0 },
            { 8, MECH_SYNC_BUTTON, 790, 664, 32, 16, 0, 0, 0, 0, 0 },
            { 9, MECH_SYNC_BUTTON, 980, 664, 32, 16, 0, 0, 0, 0, 0 },
            /* 左側彈簧床：從地面跳上中央懸空平台 */
            { 10, MECH_SPRING,      24,  656, 36, 24, 0, 0, 0, 750 }
        }
    },

    /* ---------------------------------------------------------------------
     * 關卡 3：鬼魂視線機關
     * 全員背對鬼魂時，鬼魂依頭頂箭頭移動 -> 吃高處鑰匙 -> 進入上方綠色水管開門
     * --------------------------------------------------------------------- */
    {
        .level_id         = 3,
        .level_name       = "LEVEL 3: GHOST GAZE",
        .spawn_x          = 360,
        .spawn_y          = 610,
        .spawn_spacing_x  = 42,
        .key_x            = 628,
        .key_y            = 330,
        .door_x           = 616,
        .door_y           = 586,
        .door_starts_open = 0,
        .platform_count   = 9,
        .platforms = {
            { 0,    0,    1280, 24  },
            { 0,    680,  1280, 40  },
            { 0,    0,    24,   720 },
            { 1256, 0,    24,   720 },
            { 220,  650,  840,  30  }, /* 下方大門房間地板 */
            { 220,  LEVEL3_ROOM_CEILING_Y, 840, 24 }, /* 下方大門房間天花板 */
            { 220,  LEVEL3_ROOM_CEILING_Y, 24,  220 }, /* 房間左牆 */
            { LEVEL3_ROOM_RIGHT_WALL_X, LEVEL3_ROOM_CEILING_Y, 24, 220 }, /* 房間右牆 */
            { 220,  240,  840,  24  }  /* 上方水管平台 */
        },
        .mechanism_count  = 2,
        .mechanisms = {
            /* ID 0: 鬼魂 (init_value: 0=上, 1=下, 2=左, 3=右) */
            { 0, MECH_GHOST,     1120, 340, 40, 44, 100, 1180, 110, 0 },
            /* ID 1: 目標綠色水管 (鬼魂持鑰匙由正上方下降進入後開門並消失) */
            { 1, MECH_GOAL_PIPE, 616,  184, 48, 56, 0,   0,    0,   0 }
        }
    },

    /* ---------------------------------------------------------------------
     * 關卡 4：電風扇與疊羅漢
     * 中央彈簧床 + 多人疊羅漢 + 右側升降電風扇吹拂 -> 取得右上鑰匙返回左下大門
     * 右半部無地板，跌入深坑後重生
     * --------------------------------------------------------------------- */
    {
        .level_id         = 4,
        .level_name       = "LEVEL 4: FAN & STACK",
        .spawn_x          = 220,
        .spawn_y          = 640,
        .spawn_spacing_x  = 40,
        .key_x            = 980,
        .key_y            = 300,
        .door_x           = 80,
        .door_y           = 616,
        .door_starts_open = 0,
        .platform_count   = 5,
        .platforms = {
            { 0,    0,    1280, 24  },
            { 0,    680,  640,  40  }, /* 左半部地板 */
            { 0,    0,    24,   720 },
            { 1256, 0,    24,   720 },
            { 860,  520,  100,  60,  0, 0 }  /* 中央高台 */
        },
        .mechanism_count  = 2,
        .mechanisms = {
            /* ID 0: 彈簧床 (init_value: 彈跳向上初速度 750 px/s) */
            { 0, MECH_SPRING, 600,  656, 36, 24, 0,   0,   0,   750 },
            /* ID 1: 右側上下移動電風扇 (init_value: 向左吹風推力 220 px/s) */
            { 1, MECH_FAN,    1140, 580, 48, 64, 180, 600, 100, -220 }
        }
    },

    /* ---------------------------------------------------------------------
     * 關卡 5：全體同向同步
     * 全員必須同時按相同方向鍵才會移動，需合作躍過斷崖取得右上鑰匙並抵達中上大門
     * --------------------------------------------------------------------- */
    {
        .level_id         = 5,
        .level_name       = "LEVEL 5: UNISON MOVE",
        .spawn_x          = 80,
        .spawn_y          = 640,
        .spawn_spacing_x  = 34,
        .key_x            = 1040,
        .key_y            = 130,
        .door_x           = 460,
        .door_y           = 156,
        .door_starts_open = 0,
        .platform_count   = 9,
        .platforms = {
            { 0,    0,    1280, 24  },
            { 0,    680,  380,  40  }, /* 左下起點地板 */
            { 460,  680,  820,  40  }, /* 右下長地板 */
            { 0,    0,    24,   720 },
            { 1256, 0,    24,   720 },
            { 220,  460,  540,  24  }, /* 中層主平台 */
            { 840,  460,  180,  24  }, /* 中右跳板 */
            { 220,  220,  600,  24  }, /* 上層大門平台 */
            { 900,  220,  356,  24  }  /* 右上鑰匙平台 */
        },
        .mechanism_count  = 2,
        .mechanisms = {
            /* 左右兩側輔助升降平台 */
            { 0, MECH_MOVING_PLATFORM, 60,   240, 120, 20, 220, 520, 90, 1, 0 },
            { 1, MECH_MOVING_PLATFORM, 1080, 420, 120, 20, 240, 620, 90, -1, 0 }
        }
    },

    /* ---------------------------------------------------------------------
     * 關卡 6：輪流控制 / 接力跳躍
     * 每次僅一人可操作，跳躍落地後自動交棒給下一位玩家，階梯式向上接力
     * --------------------------------------------------------------------- */
    {
        .level_id         = 6,
        .level_name       = "LEVEL 6: RELAY JUMP",
        .spawn_x          = 80,
        .spawn_y          = 640,
        .spawn_spacing_x  = 32,
        .key_x            = 1120,
        .key_y            = 260,
        .door_x           = 1120,
        .door_y           = 456,
        .door_starts_open = 0,
        .platform_count   = 6,
        .platforms = {
            { 0,    0,    1280, 24  },
            { 0,    680,  300, 40  },
            { 0,    0,    24,   720 },
            { 1256, 0,    24,   720 },
            { 980,  320,  276,  24  }, /* 右上鑰匙高台 */
            { 1040, 520,  216,  24  }  /* 右下終點大門台 */
        },
        .mechanism_count  = 0,
        .mechanisms       = { {0} }
    }
};

#ifdef __cplusplus
}
#endif

#endif /* MAPS_H */