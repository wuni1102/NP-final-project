/**
 * @file server_physics.h
 * @brief Server 端權威物理引擎、Stacking Tree 與 6 大關卡策略介面 (ILevelRules)
 */

#ifndef SERVER_PHYSICS_H
#define SERVER_PHYSICS_H

#include <stdint.h>
#include <stdbool.h>
#include "protocol.h"
#include "maps.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * 1. 物理常數 (對齊 maps.h LOBBY_MAP 與 client_net.c)
 * ========================================================================= */
#define PHYS_FIXED_DT       (1.0f / 60.0f)
#define PHYS_MOVE_SPEED     240.0f
#define PHYS_GRAVITY        980.0f
#define PHYS_JUMP_VELOCITY  -460.0f
#define PHYS_MAX_FALL_SPEED 750.0f
#define PHYS_FAN_WIND_RANGE 380.0f

/* =========================================================================
 * 2. 關卡內玩家與動態機關執行期狀態
 * ========================================================================= */
typedef struct {
    bool    active;
    uint8_t slot_id;

    float   x;
    float   y;
    float   vx;
    float   vy;
    int8_t  facing;          /* 1: 右, -1: 左 */
    uint8_t state_flags;     /* PSTATE_* bitmask */

    bool    grounded;
    int8_t  parent_slot;     /* Stacking Tree 父節點槽位 (-1 表示無) */
    int8_t  standing_mech;   /* 上一幀腳下站立的動態機關索引 (-1 表示無) */

    /* Client 最新輸入與單幀消耗事件 */
    uint8_t raw_key_mask;
    uint8_t prev_raw_key_mask;
    uint8_t eff_key_mask;
    uint8_t pending_chat_id;
    uint8_t pending_ping_active;
    int16_t pending_ping_x;
    int16_t pending_ping_y;

    /* 單 Tick 計算用暫存 */
    float   prev_x;
    float   prev_y;
} ServerPlayerPhys;

typedef struct {
    uint8_t id;
    uint8_t mech_type;
    float   x;
    float   y;
    int16_t w;
    int16_t h;
    float   dir;              /* +1.0f / -1.0f */
    uint8_t required_players;
    uint8_t active_players;
    int16_t value;

    /* 關卡 2 (Time Sync) 專用按鈕計時狀態 */
    float   timer_ms;
    bool    pressed;
    int16_t locked_ms;
} ServerMechPhys;

typedef struct ServerLevelState {
    uint8_t          level_id;
    uint32_t         tick;
    uint8_t          active_player_count;
    ServerPlayerPhys players[MAX_PLAYERS_PER_ROOM];

    float            key_x;
    float            key_y;
    int8_t           key_holder_slot; /* -1 表示未由玩家持有 */
    bool             ghost_has_key;
    bool             door_open;
    bool             level_cleared;

    uint8_t          mech_count;
    ServerMechPhys   mechs[MAX_MECHANISMS];

    /* 關卡 2 挑戰結算狀態 (0: 倒數進行中, 1: 成功已開門, 2: 失敗冷卻重置中) */
    uint8_t          l2_round_state;
    float            l2_fail_timer;

    /* 關卡 3 鬼魂視線遲滯與順時針箭頭狀態 */
    bool             l3_ghost_moving;
    uint8_t          l3_ghost_dir;
    float            l3_arrow_timer;

    /* 關卡 4 高台疊羅漢解鎖寬限計時 */
    float            l4_stack_unlock_timer;

    /* 關卡 6 單角色延遲交棒狀態 */
    int8_t           l6_turn_slot;
    float            l6_hold_timer;
    bool             l6_turn_acted;
    bool             l6_turn_jumped;
} ServerLevelState;

/* =========================================================================
 * 3. 關卡策略模式介面 (ILevelRules)
 * ========================================================================= */
typedef struct ILevelRules {
    uint8_t level_id;
    void (*on_init)(ServerLevelState *lvl, const LevelMapData *map);
    void (*filter_inputs)(ServerLevelState *lvl, const LevelMapData *map);
    void (*update_mechanisms)(ServerLevelState *lvl, const LevelMapData *map, float dt,
                              float *mech_dx, float *mech_dy);
    void (*on_player_tick)(ServerLevelState *lvl, const LevelMapData *map, float dt);
} ILevelRules;

/* =========================================================================
 * 4. 物理引擎公開 API
 * ========================================================================= */
const ILevelRules *server_physics_get_rules(uint8_t level_id);

void server_physics_init_level(ServerLevelState *lvl,
                               uint8_t level_id,
                               const bool slot_occupied[MAX_PLAYERS_PER_ROOM]);

void server_physics_step(ServerLevelState *lvl, float dt);

void server_physics_build_sync(ServerLevelState *lvl, PktStateSync *out_sync);

#ifdef __cplusplus
}
#endif

#endif /* SERVER_PHYSICS_H */
