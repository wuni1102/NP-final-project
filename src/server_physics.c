/**
 * @file server_physics.c
 * @brief Server 端權威物理引擎、Stacking Tree 疊羅漢與 6 大關卡策略實作
 */

#define _POSIX_C_SOURCE 200809L

#include "server_physics.h"

#include <string.h>
#include <math.h>

/* =========================================================================
 * 內部共用幾何與輔助函式
 * ========================================================================= */
static inline bool aabb_overlap(float ax, float ay, float aw, float ah,
                                float bx, float by, float bw, float bh) {
    return (ax + aw > bx) && (ax < bx + bw) &&
           (ay + ah > by) && (ay < by + bh);
}

static int get_spawn_order_index(const ServerLevelState *lvl, int slot) {
    int idx = 0;
    for (int s = 0; s < slot && s < MAX_PLAYERS_PER_ROOM; s++) {
        if (lvl->players[s].active) idx++;
    }
    return idx;
}

static void respawn_player(ServerLevelState *lvl, const LevelMapData *map, int slot) {
    ServerPlayerPhys *p = &lvl->players[slot];
    int idx = get_spawn_order_index(lvl, slot);
    float sx = (float)(map->spawn_x + idx * map->spawn_spacing_x);
    if (sx < 24.0f) sx = 24.0f;
    if (sx + PLAYER_WIDTH > WORLD_WIDTH - 24.0f) {
        sx = (float)(WORLD_WIDTH - 24 - PLAYER_WIDTH);
    }

    p->x             = sx;
    p->y             = (float)map->spawn_y;
    p->vx            = 0.0f;
    p->vy            = 0.0f;
    p->grounded      = false;
    p->parent_slot   = -1;
    p->standing_mech = -1;
    p->state_flags  &= (uint8_t)(~(PSTATE_GROUNDED | PSTATE_SQUASHED | PSTATE_IN_DOOR));

    /* 若持鑰匙者掉落深淵或觸碰陷阱重生，鑰匙一併重置回初始位置 */
    if (lvl->key_holder_slot == slot) {
        lvl->key_holder_slot = -1;
        p->state_flags &= (uint8_t)(~PSTATE_HAS_KEY);
        lvl->key_x = (float)map->key_x;
        lvl->key_y = (float)map->key_y;
    }
}

static int get_stack_root_slot(const ServerLevelState *lvl, int slot) {
    int cur = slot;
    for (int step = 0; step < MAX_PLAYERS_PER_ROOM; step++) {
        int par = lvl->players[cur].parent_slot;
        if (par < 0 || par >= MAX_PLAYERS_PER_ROOM || !lvl->players[par].active) {
            return cur;
        }
        cur = par;
    }
    return cur;
}

static bool has_stack_child(const ServerLevelState *lvl, int slot) {
    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        if (lvl->players[s].active && lvl->players[s].parent_slot == slot) {
            return true;
        }
    }
    return false;
}

static bool is_platform_solid(const ServerLevelState *lvl, const MapRect *plat, int slot) {
    if (plat->required_players != 0) {
        uint8_t req = (plat->required_players == MECH_REQUIRE_ALL_PLAYERS)
                      ? lvl->active_player_count
                      : plat->required_players;
        if (req > lvl->active_player_count) req = lvl->active_player_count;
        if (lvl->active_player_count < req) return false;
    }
    if (plat->required_stack != 0) {
        uint8_t req_stack = plat->required_stack;
        if (req_stack > lvl->active_player_count) req_stack = lvl->active_player_count;
        if (req_stack > 1) {
            const ServerPlayerPhys *p = &lvl->players[slot];
            bool stacked = (p->parent_slot >= 0) || has_stack_child(lvl, slot);
            bool already_on_top = (p->y + PLAYER_HEIGHT <= (float)plat->y + 4.0f) &&
                                  (p->x + PLAYER_WIDTH > (float)plat->x) &&
                                  (p->x < (float)(plat->x + plat->w));
            if (!stacked && !already_on_top && lvl->l4_stack_unlock_timer <= 0.0f) {
                return false;
            }
        }
    }
    return true;
}

static void resolve_static_x(ServerLevelState *lvl, const LevelMapData *map, int slot, float dir_hint) {
    ServerPlayerPhys *p = &lvl->players[slot];
    if (p->x < 0.0f) p->x = 0.0f;
    if (p->x + PLAYER_WIDTH > WORLD_WIDTH) p->x = (float)(WORLD_WIDTH - PLAYER_WIDTH);

    for (int i = 0; i < map->platform_count; i++) {
        const MapRect *plat = &map->platforms[i];
        if (!is_platform_solid(lvl, plat, slot)) continue;
        if (!aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                          (float)plat->x, (float)plat->y, (float)plat->w, (float)plat->h)) {
            continue;
        }
        if (dir_hint > 0.0f) {
            p->x = (float)(plat->x - PLAYER_WIDTH);
        } else if (dir_hint < 0.0f) {
            p->x = (float)(plat->x + plat->w);
        } else {
            float pen_left  = (p->x + PLAYER_WIDTH) - (float)plat->x;
            float pen_right = (float)(plat->x + plat->w) - p->x;
            if (pen_left < pen_right) {
                p->x = (float)(plat->x - PLAYER_WIDTH);
            } else {
                p->x = (float)(plat->x + plat->w);
            }
        }
    }
}

static void resolve_dynamic_x(ServerLevelState *lvl, int slot, float dir_hint) {
    ServerPlayerPhys *p = &lvl->players[slot];
    if (p->x < 0.0f) p->x = 0.0f;
    if (p->x + PLAYER_WIDTH > WORLD_WIDTH) {
        p->x = (float)(WORLD_WIDTH - PLAYER_WIDTH);
    }

    for (int i = 0; i < lvl->mech_count; i++) {
        const ServerMechPhys *m = &lvl->mechs[i];
        if (m->mech_type != MECH_MOVING_PLATFORM &&
            m->mech_type != MECH_COUNT_PLATFORM) continue;
        if (!aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                          m->x, m->y, (float)m->w, (float)m->h)) continue;

        if (dir_hint > 0.0f) {
            p->x = m->x - PLAYER_WIDTH;
        } else if (dir_hint < 0.0f) {
            p->x = m->x + (float)m->w;
        } else {
            float pen_left = p->x + PLAYER_WIDTH - m->x;
            float pen_right = m->x + (float)m->w - p->x;
            p->x = pen_left < pen_right
                 ? m->x - PLAYER_WIDTH
                 : m->x + (float)m->w;
        }
    }
}

static void oscillate_y(ServerMechPhys *m, const MechanismInitDef *def, float dt) {
    if (def->max_bound <= def->min_bound || def->speed == 0) return;
    m->y += m->dir * (float)def->speed * dt;
    if (m->y <= (float)def->min_bound) {
        m->y = (float)def->min_bound;
        m->dir = 1.0f;
    } else if (m->y >= (float)def->max_bound) {
        m->y = (float)def->max_bound;
        m->dir = -1.0f;
    }
}

static void oscillate_x(ServerMechPhys *m, const MechanismInitDef *def, float dt) {
    if (def->max_bound <= def->min_bound || def->speed == 0) return;
    m->x += m->dir * (float)def->speed * dt;
    if (m->x <= (float)def->min_bound) {
        m->x = (float)def->min_bound;
        m->dir = 1.0f;
    } else if (m->x >= (float)def->max_bound) {
        m->x = (float)def->max_bound;
        m->dir = -1.0f;
    }
}

/* =========================================================================
 * 關卡 1：COUNT & SWEEP
 * ========================================================================= */
static void l1_update_mechanisms(ServerLevelState *lvl, const LevelMapData *map, float dt,
                                 float *mech_dx, float *mech_dy) {
    for (int i = 0; i < lvl->mech_count && i < MAX_MECHANISMS; i++) {
        const MechanismInitDef *def = &map->mechanisms[i];
        ServerMechPhys *m = &lvl->mechs[i];
        float old_x = m->x;
        float old_y = m->y;

        if (m->mech_type == MECH_COUNT_PLATFORM) {
            /* 統計站在該計數板 (含疊羅漢上方玩家) 的總人數 */
            uint8_t on_plat = 0;
            for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
                if (!lvl->players[s].active) continue;
                int root = get_stack_root_slot(lvl, s);
                if (lvl->players[root].standing_mech == i) {
                    on_plat++;
                }
            }
            m->active_players = on_plat;

            uint8_t req = (def->required_players == MECH_REQUIRE_ALL_PLAYERS)
                          ? lvl->active_player_count
                          : def->required_players;
            if (req == 0 && def->init_value > 0) req = (uint8_t)def->init_value;
            if (req > lvl->active_player_count) req = lvl->active_player_count;
            m->required_players = req;

            int diff = (int)req - (int)on_plat;
            if (diff < 0) diff = 0;
            m->value = (int16_t)diff;

            float target_y = (m->value == 0)
                             ? (float)def->min_bound
                             : (float)def->max_bound;
            float move_speed = (m->value == 0)
                               ? (float)def->speed
                               : (float)def->speed * 0.5f;

            if (m->y < target_y) {
                m->y += move_speed * dt;
                if (m->y > target_y) m->y = target_y;
            } else if (m->y > target_y) {
                m->y -= move_speed * dt;
                if (m->y < target_y) m->y = target_y;
            }
        } else if (m->mech_type == MECH_MOVING_PLATFORM) {
            oscillate_y(m, def, dt);
        } else if (m->mech_type == MECH_SWEEPING_BAR) {
            oscillate_x(m, def, dt);
        }

        mech_dx[i] = m->x - old_x;
        mech_dy[i] = m->y - old_y;
    }
}

static void l1_on_player_tick(ServerLevelState *lvl, const LevelMapData *map, float dt) {
    (void)dt;
    for (int i = 0; i < lvl->mech_count && i < MAX_MECHANISMS; i++) {
        const ServerMechPhys *m = &lvl->mechs[i];
        if (m->mech_type != MECH_SWEEPING_BAR) continue;

        for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
            const ServerPlayerPhys *p = &lvl->players[s];
            if (!p->active) continue;
            if (aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                             m->x, m->y, (float)m->w, (float)m->h)) {
                respawn_player(lvl, map, s);
            }
        }
    }
}

/* =========================================================================
 * 關卡 2：TIME SYNC (10 個預置按鈕依人數 N 啟用前 N 個)
 * ========================================================================= */
static void l2_reset_buttons(ServerLevelState *lvl) {
    lvl->l2_round_state = 0;
    lvl->l2_fail_timer  = 0.0f;
    for (int i = 0; i < lvl->mech_count; i++) {
        ServerMechPhys *m = &lvl->mechs[i];
        m->pressed        = false;
        m->timer_ms       = (float)LEVEL2_COUNTDOWN_MS;
        m->locked_ms      = LEVEL2_COUNTDOWN_MS;
        m->value          = (int16_t)LEVEL2_COUNTDOWN_MS;
        m->active_players = 0;
    }
}

static void l2_on_init(ServerLevelState *lvl, const LevelMapData *map) {
    uint8_t n = lvl->active_player_count;
    if (n < 1) n = 1;
    if (n > map->mechanism_count) n = map->mechanism_count;
    if (n > MAX_MECHANISMS) n = MAX_MECHANISMS;
    lvl->mech_count = n;
    l2_reset_buttons(lvl);
}

static void l2_update_mechanisms(ServerLevelState *lvl, const LevelMapData *map, float dt,
                                 float *mech_dx, float *mech_dy) {
    (void)map;
    (void)mech_dx;
    (void)mech_dy;

    if (lvl->l2_round_state == 1) {
        /* 挑戰成功：維持 active_players = 1 與開啟大門 */
        for (int i = 0; i < lvl->mech_count; i++) {
            lvl->mechs[i].active_players = 1;
        }
        return;
    }

    if (lvl->l2_round_state == 2) {
        /* 挑戰失敗：停留 1.0 秒顯示失敗狀態後全部重置 */
        lvl->l2_fail_timer -= dt;
        if (lvl->l2_fail_timer <= 0.0f) {
            l2_reset_buttons(lvl);
        } else {
            for (int i = 0; i < lvl->mech_count; i++) {
                lvl->mechs[i].active_players = 2;
            }
        }
        return;
    }

    /* l2_round_state == 0: 倒數進行中 */
    bool any_timeout = false;
    bool all_pressed = (lvl->mech_count > 0);

    for (int i = 0; i < lvl->mech_count; i++) {
        ServerMechPhys *m = &lvl->mechs[i];
        if (!m->pressed) {
            m->timer_ms -= dt * 1000.0f;
            if (m->timer_ms <= 0.0f) {
                m->timer_ms = 0.0f;
                any_timeout = true;
            }

            /* 檢查是否有玩家踩到此按鈕 */
            for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
                const ServerPlayerPhys *p = &lvl->players[s];
                if (!p->active) continue;
                if (aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                                 m->x, m->y, (float)m->w, (float)m->h)) {
                    int16_t rem = (int16_t)roundf(m->timer_ms);
                    if (rem < 0) rem = 0;
                    if (rem > LEVEL2_COUNTDOWN_MS) rem = LEVEL2_COUNTDOWN_MS;
                    m->pressed   = true;
                    m->locked_ms = rem;
                    m->value     = (int16_t)(-(rem + 1));
                    break;
                }
            }

            if (!m->pressed) {
                all_pressed = false;
                if (m->timer_ms <= 0.0f) {
                    m->value = 0;
                } else {
                    int16_t disp = (int16_t)ceilf(m->timer_ms);
                    if (disp < 1) disp = 1;
                    if (disp > LEVEL2_COUNTDOWN_MS) disp = LEVEL2_COUNTDOWN_MS;
                    m->value = disp;
                }
            }
        }
        m->active_players = 0;
    }

    if (all_pressed || any_timeout) {
        int32_t sum_ms = 0;
        for (int i = 0; i < lvl->mech_count; i++) {
            if (lvl->mechs[i].pressed) {
                sum_ms += (int32_t)lvl->mechs[i].locked_ms;
            } else {
                sum_ms += LEVEL2_COUNTDOWN_MS;
            }
        }

        if (sum_ms <= LEVEL2_MAX_SUM_ERROR_MS) {
            lvl->l2_round_state = 1;
            lvl->door_open = true;
            for (int i = 0; i < lvl->mech_count; i++) {
                lvl->mechs[i].active_players = 1;
            }
        } else {
            lvl->l2_round_state = 2;
            lvl->l2_fail_timer  = 1.0f;
            for (int i = 0; i < lvl->mech_count; i++) {
                lvl->mechs[i].active_players = 2;
            }
        }
    }
}

/* =========================================================================
 * 關卡 3：GHOST GAZE
 * ========================================================================= */
static void l3_on_init(ServerLevelState *lvl, const LevelMapData *map) {
    (void)map;
    lvl->ghost_has_key = false;
}

static void l3_update_mechanisms(ServerLevelState *lvl, const LevelMapData *map, float dt,
                                 float *mech_dx, float *mech_dy) {
    (void)mech_dx;
    (void)mech_dy;

    ServerMechPhys *ghost = NULL;
    const MechanismInitDef *ghost_def = NULL;
    const ServerMechPhys *pipe = NULL;

    for (int i = 0; i < lvl->mech_count; i++) {
        if (lvl->mechs[i].mech_type == MECH_GHOST) {
            ghost = &lvl->mechs[i];
            ghost_def = &map->mechanisms[i];
        } else if (lvl->mechs[i].mech_type == MECH_GOAL_PIPE) {
            pipe = &lvl->mechs[i];
        }
    }
    if (!ghost || !ghost_def) return;

    float g_cx = ghost->x + (float)ghost->w * 0.5f;
    float g_cy = ghost->y + (float)ghost->h * 0.5f;

    /* 檢查是否有任一在線玩家面向鬼魂 */
    bool any_looking = false;
    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        const ServerPlayerPhys *p = &lvl->players[s];
        if (!p->active) continue;
        float p_cx = p->x + PLAYER_WIDTH * 0.5f;
        if ((g_cx > p_cx && p->facing > 0) || (g_cx < p_cx && p->facing < 0)) {
            any_looking = true;
            break;
        }
    }

    /* 決定目標座標：尚未拾取鑰匙前朝向鑰匙，取得鑰匙後朝向綠色水管 */
    float target_x = g_cx;
    float target_y = g_cy;
    if (!lvl->ghost_has_key && lvl->key_holder_slot < 0 && lvl->key_x >= 0.0f) {
        target_x = lvl->key_x + KEY_WIDTH * 0.5f;
        target_y = lvl->key_y + KEY_HEIGHT * 0.5f;
    } else if (pipe != NULL) {
        target_x = pipe->x + (float)pipe->w * 0.5f;
        target_y = pipe->y + (float)pipe->h * 0.5f;
    }

    float dx = target_x - g_cx;
    float dy = target_y - g_cy;
    int dir = (ghost->value & 0xFF);
    if (fabsf(dx) > 1.0f || fabsf(dy) > 1.0f) {
        if (fabsf(dx) >= fabsf(dy)) {
            dir = (dx < 0.0f) ? 2 : 3;
        } else {
            dir = (dy < 0.0f) ? 0 : 1;
        }
    }

    if (!any_looking && !lvl->door_open) {
        float dist = sqrtf(dx * dx + dy * dy);
        if (dist > 1.0f) {
            float step = (float)ghost_def->speed * dt;
            if (step > dist) step = dist;
            ghost->x += (dx / dist) * step;
            ghost->y += (dy / dist) * step;

            if (ghost_def->max_bound > ghost_def->min_bound) {
                if (ghost->x < (float)ghost_def->min_bound) ghost->x = (float)ghost_def->min_bound;
                if (ghost->x > (float)ghost_def->max_bound) ghost->x = (float)ghost_def->max_bound;
            }
            if (ghost->y < 24.0f) ghost->y = 24.0f;
            if (ghost->y + ghost->h > WORLD_HEIGHT - 40.0f) {
                ghost->y = (float)(WORLD_HEIGHT - 40 - ghost->h);
            }
        }

        if (!lvl->ghost_has_key && lvl->key_holder_slot < 0 && lvl->key_x >= 0.0f) {
            if (aabb_overlap(ghost->x, ghost->y, (float)ghost->w, (float)ghost->h,
                             lvl->key_x, lvl->key_y, KEY_WIDTH, KEY_HEIGHT)) {
                lvl->ghost_has_key = true;
            }
        }

        if (lvl->ghost_has_key) {
            lvl->key_x = ghost->x + (float)ghost->w * 0.5f - KEY_WIDTH * 0.5f;
            lvl->key_y = ghost->y + (float)ghost->h * 0.5f;

            if (pipe != NULL &&
                aabb_overlap(ghost->x, ghost->y, (float)ghost->w, (float)ghost->h,
                             pipe->x, pipe->y, (float)pipe->w, (float)pipe->h)) {
                lvl->door_open = true;
                lvl->key_x = -100.0f;
                lvl->key_y = -100.0f;
            }
        }
    }

    ghost->value = (int16_t)(dir | (any_looking ? (1 << 8) : 0));
}

/* =========================================================================
 * 關卡 4：FAN & STACK
 * ========================================================================= */
static void l4_on_init(ServerLevelState *lvl, const LevelMapData *map) {
    (void)map;
    lvl->l4_stack_unlock_timer = 0.0f;
}

static void l4_update_mechanisms(ServerLevelState *lvl, const LevelMapData *map, float dt,
                                 float *mech_dx, float *mech_dy) {
    for (int i = 0; i < lvl->mech_count && i < MAX_MECHANISMS; i++) {
        const MechanismInitDef *def = &map->mechanisms[i];
        ServerMechPhys *m = &lvl->mechs[i];
        float old_x = m->x;
        float old_y = m->y;

        if (m->mech_type == MECH_FAN) {
            oscillate_y(m, def, dt);
        }

        mech_dx[i] = m->x - old_x;
        mech_dy[i] = m->y - old_y;
    }
}

static void l4_on_player_tick(ServerLevelState *lvl, const LevelMapData *map, float dt) {
    bool any_stacked = false;
    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        if (lvl->players[s].active && lvl->players[s].parent_slot >= 0) {
            any_stacked = true;
            break;
        }
    }
    if (any_stacked) {
        lvl->l4_stack_unlock_timer = 1.5f;
    } else if (lvl->l4_stack_unlock_timer > 0.0f) {
        lvl->l4_stack_unlock_timer -= dt;
        if (lvl->l4_stack_unlock_timer < 0.0f) lvl->l4_stack_unlock_timer = 0.0f;
    }

    for (int i = 0; i < lvl->mech_count && i < MAX_MECHANISMS; i++) {
        const MechanismInitDef *def = &map->mechanisms[i];
        const ServerMechPhys *m = &lvl->mechs[i];
        if (m->mech_type != MECH_SPRING) continue;

        float launch_vy = (def->init_value > 0) ? (float)def->init_value : 750.0f;
        for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
            ServerPlayerPhys *p = &lvl->players[s];
            if (!p->active) continue;
            if (p->vy >= 0.0f &&
                aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                             m->x, m->y, (float)m->w, (float)m->h)) {
                p->vy = -launch_vy;
                p->grounded = false;
                p->parent_slot = -1;
                p->state_flags &= (uint8_t)(~PSTATE_GROUNDED);
            }
        }
    }
}

/* =========================================================================
 * 關卡 5：UNISON MOVE
 * ========================================================================= */
static void l5_filter_inputs(ServerLevelState *lvl, const LevelMapData *map) {
    (void)map;
    int agreed_dir = 0;
    bool first = true;
    bool unison = true;

    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        const ServerPlayerPhys *p = &lvl->players[s];
        if (!p->active) continue;

        bool l = (p->raw_key_mask & INPUT_KEY_LEFT) != 0;
        bool r = (p->raw_key_mask & INPUT_KEY_RIGHT) != 0;
        int dir = (l && !r) ? -1 : ((r && !l) ? 1 : 0);

        if (first) {
            agreed_dir = dir;
            first = false;
        } else if (dir != agreed_dir) {
            unison = false;
        }
    }

    if (!unison || agreed_dir == 0) {
        for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
            if (!lvl->players[s].active) continue;
            lvl->players[s].eff_key_mask &= (uint8_t)(~(INPUT_KEY_LEFT | INPUT_KEY_RIGHT));
        }
    }
}

static void l5_update_mechanisms(ServerLevelState *lvl, const LevelMapData *map, float dt,
                                 float *mech_dx, float *mech_dy) {
    for (int i = 0; i < lvl->mech_count && i < MAX_MECHANISMS; i++) {
        const MechanismInitDef *def = &map->mechanisms[i];
        ServerMechPhys *m = &lvl->mechs[i];
        float old_x = m->x;
        float old_y = m->y;
        if (m->mech_type == MECH_MOVING_PLATFORM) {
            oscillate_y(m, def, dt);
        }
        mech_dx[i] = m->x - old_x;
        mech_dy[i] = m->y - old_y;
    }
}

/* =========================================================================
 * 關卡 6：RELAY JUMP
 * ========================================================================= */
static int8_t find_next_active_slot(const ServerLevelState *lvl, int8_t current) {
    for (int offset = 1; offset <= MAX_PLAYERS_PER_ROOM; offset++) {
        int s = (current + offset) % MAX_PLAYERS_PER_ROOM;
        if (lvl->players[s].active) return (int8_t)s;
    }
    return current;
}

static void l6_on_init(ServerLevelState *lvl, const LevelMapData *map) {
    (void)map;
    lvl->l6_turn_slot = -1;
    lvl->l6_airborne  = false;
    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        if (lvl->players[s].active) {
            lvl->l6_turn_slot = (int8_t)s;
            break;
        }
    }
}

static void l6_filter_inputs(ServerLevelState *lvl, const LevelMapData *map) {
    (void)map;
    if (lvl->l6_turn_slot < 0 || !lvl->players[lvl->l6_turn_slot].active) {
        lvl->l6_turn_slot = find_next_active_slot(lvl, 0);
        lvl->l6_airborne = false;
    }

    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        ServerPlayerPhys *p = &lvl->players[s];
        if (!p->active) continue;
        if (s != lvl->l6_turn_slot) {
            p->eff_key_mask = 0;
            p->state_flags |= PSTATE_FROZEN;
        } else {
            p->state_flags &= (uint8_t)(~PSTATE_FROZEN);
        }
    }
}

static void l6_on_player_tick(ServerLevelState *lvl, const LevelMapData *map, float dt) {
    (void)map;
    (void)dt;
    if (lvl->l6_turn_slot < 0 || lvl->l6_turn_slot >= MAX_PLAYERS_PER_ROOM) return;
    ServerPlayerPhys *cur = &lvl->players[lvl->l6_turn_slot];
    if (!cur->active) return;

    if (!cur->grounded) {
        lvl->l6_airborne = true;
    } else if (lvl->l6_airborne) {
        lvl->l6_airborne = false;
        lvl->l6_turn_slot = find_next_active_slot(lvl, lvl->l6_turn_slot);
    }
}

/* =========================================================================
 * ILevelRules 策略表 (1 ~ 6 關)
 * ========================================================================= */
static const ILevelRules LEVEL_RULES_TABLE[TOTAL_LEVELS] = {
    { 1, NULL,       NULL,             l1_update_mechanisms, l1_on_player_tick },
    { 2, l2_on_init, NULL,             l2_update_mechanisms, NULL              },
    { 3, l3_on_init, NULL,             l3_update_mechanisms, NULL              },
    { 4, l4_on_init, NULL,             l4_update_mechanisms, l4_on_player_tick },
    { 5, NULL,       l5_filter_inputs, l5_update_mechanisms, NULL              },
    { 6, l6_on_init, l6_filter_inputs, NULL,                 l6_on_player_tick }
};

const ILevelRules *server_physics_get_rules(uint8_t level_id) {
    if (level_id < 1 || level_id > TOTAL_LEVELS) {
        return &LEVEL_RULES_TABLE[0];
    }
    return &LEVEL_RULES_TABLE[level_id - 1];
}

/* =========================================================================
 * 關卡初始化、60 Hz 步進與快照打包
 * ========================================================================= */
void server_physics_init_level(ServerLevelState *lvl,
                               uint8_t level_id,
                               const bool slot_occupied[MAX_PLAYERS_PER_ROOM]) {
    if (!lvl) return;
    if (level_id < 1 || level_id > TOTAL_LEVELS) level_id = 1;

    const LevelMapData *map = &GAME_LEVELS[level_id - 1];
    memset(lvl, 0, sizeof(*lvl));
    lvl->level_id        = level_id;
    lvl->key_x           = (float)map->key_x;
    lvl->key_y           = (float)map->key_y;
    lvl->key_holder_slot = -1;
    lvl->door_open       = (map->door_starts_open != 0);
    lvl->l6_turn_slot    = -1;

    uint8_t idx = 0;
    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        ServerPlayerPhys *p = &lvl->players[s];
        p->slot_id       = (uint8_t)s;
        p->parent_slot   = -1;
        p->standing_mech = -1;
        if (slot_occupied && slot_occupied[s]) {
            p->active = true;
            float sx = (float)(map->spawn_x + idx * map->spawn_spacing_x);
            if (sx < 24.0f) sx = 24.0f;
            if (sx + PLAYER_WIDTH > WORLD_WIDTH - 24.0f) {
                sx = (float)(WORLD_WIDTH - 24 - PLAYER_WIDTH);
            }
            p->x      = sx;
            p->y      = (float)map->spawn_y;
            p->facing = 1;
            idx++;
        }
    }
    lvl->active_player_count = idx;

    lvl->mech_count = map->mechanism_count;
    if (lvl->mech_count > MAX_MECHANISMS) lvl->mech_count = MAX_MECHANISMS;
    for (int i = 0; i < lvl->mech_count; i++) {
        const MechanismInitDef *def = &map->mechanisms[i];
        ServerMechPhys *m = &lvl->mechs[i];
        m->id               = def->id;
        m->mech_type        = def->mech_type;
        m->x                = (float)def->x;
        m->y                = (float)def->y;
        m->w                = def->w;
        m->h                = def->h;
        m->dir              = (def->init_value < 0) ? -1.0f : 1.0f;
        m->required_players = def->required_players;
        m->active_players   = 0;
        m->value            = def->init_value;
    }

    const ILevelRules *rules = server_physics_get_rules(level_id);
    if (rules->on_init) {
        rules->on_init(lvl, map);
    }
}

void server_physics_step(ServerLevelState *lvl, float dt) {
    if (!lvl || lvl->level_cleared) return;
    if (lvl->level_id < 1 || lvl->level_id > TOTAL_LEVELS) return;

    const LevelMapData *map  = &GAME_LEVELS[lvl->level_id - 1];
    const ILevelRules *rules = server_physics_get_rules(lvl->level_id);
    lvl->tick++;

    /* ---------------------------------------------------------------------
     * 0. 記錄上一幀疊羅漢在移動平台上的根節點，更新動態機關並繼承位移
     * --------------------------------------------------------------------- */
    int8_t root_mech[MAX_PLAYERS_PER_ROOM];
    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        root_mech[s] = -1;
        if (lvl->players[s].active) {
            int root = get_stack_root_slot(lvl, s);
            root_mech[s] = lvl->players[root].standing_mech;
        }
    }

    float mech_dx[MAX_MECHANISMS] = { 0 };
    float mech_dy[MAX_MECHANISMS] = { 0 };
    if (rules->update_mechanisms) {
        rules->update_mechanisms(lvl, map, dt, mech_dx, mech_dy);
    }

    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        ServerPlayerPhys *p = &lvl->players[s];
        if (!p->active) continue;
        int8_t mi = root_mech[s];
        if (mi >= 0 && mi < lvl->mech_count) {
            p->x += mech_dx[mi];
            p->y += mech_dy[mi];
            resolve_static_x(lvl, map, s, mech_dx[mi]);
            resolve_dynamic_x(lvl, s, mech_dx[mi]);
        }

        for (int m_idx = 0; m_idx < lvl->mech_count; m_idx++) {
            const ServerMechPhys *m = &lvl->mechs[m_idx];
            if ((m->mech_type != MECH_MOVING_PLATFORM &&
                 m->mech_type != MECH_COUNT_PLATFORM) ||
                fabsf(mech_dy[m_idx]) < 0.0001f) continue;

            float old_y = m->y - mech_dy[m_idx];
            bool was_overlapping = aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                                                m->x, old_y, (float)m->w, (float)m->h);
            bool overlaps_now = aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                                             m->x, m->y, (float)m->w, (float)m->h);
            if (was_overlapping || !overlaps_now) continue;

            if (mech_dy[m_idx] < 0.0f && p->y < old_y) {
                p->y = m->y - PLAYER_HEIGHT;
                p->vy = 0.0f;
                p->grounded = true;
                p->standing_mech = (int8_t)m_idx;
                p->state_flags |= PSTATE_GROUNDED;
            } else if (mech_dy[m_idx] > 0.0f &&
                       p->y >= old_y + (float)m->h) {
                p->y = m->y + (float)m->h;
                p->vy = 0.0f;
            }
        }
    }

    /* ---------------------------------------------------------------------
     * 1. 輸入過濾、X 軸移動 (含風扇風力) 與玩家水平互推
     * --------------------------------------------------------------------- */
    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        ServerPlayerPhys *p = &lvl->players[s];
        if (!p->active) continue;
        p->prev_x       = p->x;
        p->prev_y       = p->y;
        p->eff_key_mask = p->raw_key_mask;
    }

    if (rules->filter_inputs) {
        rules->filter_inputs(lvl, map);
    }

    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        ServerPlayerPhys *p = &lvl->players[s];
        if (!p->active) continue;

        /* 先依個人實際方向鍵更新朝向 (供關卡 3 視線與關卡 5 視覺回饋) */
        bool raw_l = (p->raw_key_mask & INPUT_KEY_LEFT) != 0;
        bool raw_r = (p->raw_key_mask & INPUT_KEY_RIGHT) != 0;
        if (!(p->state_flags & PSTATE_FROZEN)) {
            if (raw_l && !raw_r) p->facing = -1;
            else if (raw_r && !raw_l) p->facing = 1;
        }

        float vx = 0.0f;
        bool eff_l = (p->eff_key_mask & INPUT_KEY_LEFT) != 0;
        bool eff_r = (p->eff_key_mask & INPUT_KEY_RIGHT) != 0;
        if (eff_l && !eff_r) {
            vx -= PHYS_MOVE_SPEED;
            p->facing = -1;
        } else if (eff_r && !eff_l) {
            vx += PHYS_MOVE_SPEED;
            p->facing = 1;
        }

        /* 關卡 4 電風扇水平推力 */
        for (int m_idx = 0; m_idx < lvl->mech_count; m_idx++) {
            const ServerMechPhys *m = &lvl->mechs[m_idx];
            if (m->mech_type != MECH_FAN) continue;
            float wind = (float)map->mechanisms[m_idx].init_value;
            bool in_y = (p->y + PLAYER_HEIGHT > m->y - 6.0f) &&
                        (p->y < m->y + (float)m->h + 6.0f);
            bool in_x = (wind < 0.0f)
                        ? (p->x + PLAYER_WIDTH > m->x - PHYS_FAN_WIND_RANGE && p->x < m->x)
                        : (p->x < m->x + (float)m->w + PHYS_FAN_WIND_RANGE &&
                           p->x + PLAYER_WIDTH > m->x + (float)m->w);
            if (in_y && in_x) {
                vx += wind;
            }
        }

        p->vx = vx;
        p->x += vx * dt;
        resolve_static_x(lvl, map, s, vx);
        resolve_dynamic_x(lvl, s, vx);
    }

    /* 玩家之間水平推動 (迭代確保連鎖推動穩定) */
    for (int iter = 0; iter < MAX_PLAYERS_PER_ROOM; iter++) {
        bool pushed_any = false;
        for (int i = 0; i < MAX_PLAYERS_PER_ROOM; i++) {
            ServerPlayerPhys *a = &lvl->players[i];
            if (!a->active) continue;
            for (int j = i + 1; j < MAX_PLAYERS_PER_ROOM; j++) {
                ServerPlayerPhys *b = &lvl->players[j];
                if (!b->active) continue;

                bool y_ov = (a->y + PLAYER_HEIGHT > b->y + 2.0f) &&
                            (a->y < b->y + PLAYER_HEIGHT - 2.0f);
                if (!y_ov) continue;

                bool x_ov = (a->x + PLAYER_WIDTH > b->x) &&
                            (a->x < b->x + PLAYER_WIDTH);
                if (!x_ov) continue;

                pushed_any = true;
                float dx_a = a->x - a->prev_x;
                float dx_b = b->x - b->prev_x;

                ServerPlayerPhys *left_p  = a;
                ServerPlayerPhys *right_p = b;
                int left_slot = i;
                int right_slot = j;
                float left_dx = dx_a;
                float right_dx = dx_b;

                if ((a->x + PLAYER_WIDTH * 0.5f) > (b->x + PLAYER_WIDTH * 0.5f)) {
                    left_p = b;    right_p = a;
                    left_slot = j; right_slot = i;
                    left_dx = dx_b; right_dx = dx_a;
                }

                float pen = (left_p->x + PLAYER_WIDTH) - right_p->x;
                if (pen <= 0.0f) continue;

                bool left_pushes_right = left_dx > right_dx + 0.001f &&
                                         left_dx > 0.001f;
                bool right_pushes_left = right_dx < left_dx - 0.001f &&
                                         right_dx < -0.001f;

                if (left_pushes_right && !right_pushes_left) {
                    right_p->x += pen;
                    resolve_static_x(lvl, map, right_slot, 1.0f);
                    resolve_dynamic_x(lvl, right_slot, 1.0f);
                    if (left_p->x + PLAYER_WIDTH > right_p->x) {
                        left_p->x = right_p->x - PLAYER_WIDTH;
                        resolve_static_x(lvl, map, left_slot, -1.0f);
                        resolve_dynamic_x(lvl, left_slot, -1.0f);
                    }
                } else if (right_pushes_left && !left_pushes_right) {
                    left_p->x -= pen;
                    resolve_static_x(lvl, map, left_slot, -1.0f);
                    resolve_dynamic_x(lvl, left_slot, -1.0f);
                    if (left_p->x + PLAYER_WIDTH > right_p->x) {
                        right_p->x = left_p->x + PLAYER_WIDTH;
                        resolve_static_x(lvl, map, right_slot, 1.0f);
                        resolve_dynamic_x(lvl, right_slot, 1.0f);
                    }
                } else {
                    left_p->x  -= pen * 0.5f;
                    right_p->x += pen * 0.5f;
                    resolve_static_x(lvl, map, left_slot, -1.0f);
                    resolve_static_x(lvl, map, right_slot, 1.0f);
                    resolve_dynamic_x(lvl, left_slot, -1.0f);
                    resolve_dynamic_x(lvl, right_slot, 1.0f);
                }
            }
        }
        if (!pushed_any) break;
    }

    /* ---------------------------------------------------------------------
     * 2. Y 軸跳躍與重力，並依 Y 由下往上結算平台/機關/Stacking Tree 承接
     * --------------------------------------------------------------------- */
    int order[MAX_PLAYERS_PER_ROOM];
    int n_active = 0;

    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        ServerPlayerPhys *p = &lvl->players[s];
        if (!p->active) continue;

        if ((p->eff_key_mask & INPUT_KEY_JUMP) &&
            p->grounded &&
            !(p->state_flags & PSTATE_SQUASHED) &&
            !(p->state_flags & PSTATE_FROZEN)) {
            p->vy = PHYS_JUMP_VELOCITY;
            p->grounded = false;
        }

        p->vy += PHYS_GRAVITY * dt;
        if (p->vy > PHYS_MAX_FALL_SPEED) p->vy = PHYS_MAX_FALL_SPEED;
        p->y += p->vy * dt;

        p->grounded      = false;
        p->parent_slot   = -1;
        p->standing_mech = -1;
        p->state_flags  &= (uint8_t)(~(PSTATE_GROUNDED | PSTATE_SQUASHED));

        order[n_active++] = s;
    }

    /* 依 prev_y 由大到小 (畫面由下往上) 排序 */
    for (int a = 0; a < n_active; a++) {
        for (int b = a + 1; b < n_active; b++) {
            const ServerPlayerPhys *pa = &lvl->players[order[a]];
            const ServerPlayerPhys *pb = &lvl->players[order[b]];
            if (pb->prev_y > pa->prev_y ||
                (fabsf(pb->prev_y - pa->prev_y) < 0.01f && pb->y > pa->y)) {
                int tmp = order[a];
                order[a] = order[b];
                order[b] = tmp;
            }
        }
    }

    for (int k = 0; k < n_active; k++) {
        int i = order[k];
        ServerPlayerPhys *p = &lvl->players[i];

        /* 2a. 靜態地形平台 */
        for (int pi = 0; pi < map->platform_count; pi++) {
            const MapRect *plat = &map->platforms[pi];
            if (!is_platform_solid(lvl, plat, i)) continue;
            if (!aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                              (float)plat->x, (float)plat->y, (float)plat->w, (float)plat->h)) {
                continue;
            }

            float pen_top = (p->y + PLAYER_HEIGHT) - (float)plat->y;
            float pen_bot = (float)(plat->y + plat->h) - p->y;
            if (p->vy >= 0.0f &&
                (p->prev_y + PLAYER_HEIGHT <= (float)plat->y + 18.0f || pen_top <= pen_bot)) {
                p->y = (float)(plat->y - PLAYER_HEIGHT);
                p->vy = 0.0f;
                p->grounded = true;
            } else if (p->vy < 0.0f) {
                p->y = (float)(plat->y + plat->h);
                p->vy = 0.0f;
            }
        }

        /* 2b. 移動平台 / 計數平台頂部承接 */
        for (int mi = 0; mi < lvl->mech_count; mi++) {
            const ServerMechPhys *m = &lvl->mechs[mi];
            if (m->mech_type != MECH_MOVING_PLATFORM &&
                m->mech_type != MECH_COUNT_PLATFORM) {
                continue;
            }
            if (!(p->x + PLAYER_WIDTH > m->x &&
                  p->x < m->x + (float)m->w)) continue;

            float old_top = m->y - mech_dy[mi];
            float old_bottom = old_top + (float)m->h;
            if (p->vy >= 0.0f &&
                p->prev_y + PLAYER_HEIGHT <= old_top + 18.0f &&
                p->y + PLAYER_HEIGHT >= m->y) {
                p->y = m->y - PLAYER_HEIGHT;
                p->vy = 0.0f;
                p->grounded = true;
                p->standing_mech = (int8_t)mi;
            } else if (p->vy < 0.0f &&
                       p->prev_y >= old_bottom - 18.0f &&
                       p->y <= m->y + (float)m->h) {
                p->y = m->y + (float)m->h;
                p->vy = 0.0f;
            }
        }

        /* 2c. 玩家頭頂承接 (Stacking Tree) */
        int best_j = -1;
        float best_y = 1e9f;
        for (int prev_k = 0; prev_k < k; prev_k++) {
            int j = order[prev_k];
            const ServerPlayerPhys *below = &lvl->players[j];
            if (p->vy >= 0.0f &&
                (p->x + PLAYER_WIDTH > below->x) &&
                (p->x < below->x + PLAYER_WIDTH) &&
                (p->prev_y + PLAYER_HEIGHT <= below->y + 16.0f) &&
                (p->y + PLAYER_HEIGHT >= below->y)) {
                if (below->y < best_y) {
                    best_y = below->y;
                    best_j = j;
                }
            }
        }

        if (best_j >= 0) {
            p->y = lvl->players[best_j].y - PLAYER_HEIGHT;
            p->vy = 0.0f;
            p->grounded = true;
            p->parent_slot = (int8_t)best_j;
            lvl->players[best_j].state_flags |= PSTATE_SQUASHED;
        }

        if (p->grounded) {
            p->state_flags |= PSTATE_GROUNDED;
        }
    }

    /* ---------------------------------------------------------------------
     * 3. 沿 Stacking Tree 由底層往上遞迴累加水平位移至上方子節點
     * --------------------------------------------------------------------- */
    float carried_dx[MAX_PLAYERS_PER_ROOM] = { 0 };
    for (int k = 0; k < n_active; k++) {
        int i = order[k];
        ServerPlayerPhys *p = &lvl->players[i];
        if (p->parent_slot >= 0) {
            float add_dx = carried_dx[p->parent_slot];
            if (fabsf(add_dx) > 0.0001f) {
                p->x += add_dx;
                resolve_static_x(lvl, map, i, add_dx);
            }
        }
        carried_dx[i] = p->x - p->prev_x;
    }

    /* ---------------------------------------------------------------------
     * 4. 關卡專屬玩家事件、深淵重生、鑰匙與大門通關結算
     * --------------------------------------------------------------------- */
    if (rules->on_player_tick) {
        rules->on_player_tick(lvl, map, dt);
    }

    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        if (!lvl->players[s].active) continue;
        if (lvl->players[s].y > (float)WORLD_HEIGHT + 60.0f) {
            respawn_player(lvl, map, s);
        }
    }

    /* 鑰匙拾取與跟隨 (若尚未被鬼魂拿走) */
    if (map->key_x >= 0 && !lvl->ghost_has_key && !lvl->door_open) {
        if (lvl->key_holder_slot < 0) {
            for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
                ServerPlayerPhys *p = &lvl->players[s];
                if (!p->active) continue;
                float dx = (p->x + PLAYER_WIDTH * 0.5f) - (lvl->key_x + KEY_WIDTH * 0.5f);
                float dy = (p->y + PLAYER_HEIGHT * 0.5f) - (lvl->key_y + KEY_HEIGHT * 0.5f);
                if (dx * dx + dy * dy < 36.0f * 36.0f ||
                    aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                                 lvl->key_x, lvl->key_y, KEY_WIDTH, KEY_HEIGHT)) {
                    lvl->key_holder_slot = (int8_t)s;
                    p->state_flags |= PSTATE_HAS_KEY;
                    break;
                }
            }
        }
        if (lvl->key_holder_slot >= 0 && lvl->players[lvl->key_holder_slot].active) {
            const ServerPlayerPhys *h = &lvl->players[lvl->key_holder_slot];
            lvl->key_x = h->x + ((h->facing > 0) ? -16.0f : (float)(PLAYER_WIDTH + 6));
            lvl->key_y = h->y + 4.0f;
        }
    }

    /* 大門開啟與全員進入判定 */
    if (!lvl->door_open && lvl->key_holder_slot >= 0 &&
        lvl->players[lvl->key_holder_slot].active) {
        ServerPlayerPhys *h = &lvl->players[lvl->key_holder_slot];
        if (aabb_overlap(h->x, h->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                         (float)map->door_x, (float)map->door_y,
                         (float)DOOR_WIDTH, (float)DOOR_HEIGHT)) {
            lvl->door_open = true;
            h->state_flags &= (uint8_t)(~PSTATE_HAS_KEY);
            lvl->key_holder_slot = -1;
            lvl->key_x = -100.0f;
            lvl->key_y = -100.0f;
        }
    }

    if (lvl->door_open && lvl->active_player_count > 0) {
        int in_door_cnt = 0;
        for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
            ServerPlayerPhys *p = &lvl->players[s];
            if (!p->active) continue;
            if (aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                             (float)map->door_x, (float)map->door_y,
                             (float)DOOR_WIDTH, (float)DOOR_HEIGHT)) {
                p->state_flags |= PSTATE_IN_DOOR;
                in_door_cnt++;
            } else {
                p->state_flags &= (uint8_t)(~PSTATE_IN_DOOR);
            }
        }
        if (in_door_cnt == (int)lvl->active_player_count) {
            lvl->level_cleared = true;
        }
    }
}

void server_physics_build_sync(ServerLevelState *lvl, PktStateSync *out_sync) {
    if (!lvl || !out_sync) return;
    memset(out_sync, 0, sizeof(*out_sync));

    out_sync->server_tick = lvl->tick;

    uint8_t p_cnt = 0;
    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        ServerPlayerPhys *p = &lvl->players[s];
        if (!p->active) continue;

        PlayerNetState *ns = &out_sync->players[p_cnt++];
        ns->player_id       = p->slot_id;
        ns->x               = (int16_t)roundf(p->x);
        ns->y               = (int16_t)roundf(p->y);
        ns->facing          = p->facing;
        ns->state_flags     = p->state_flags;
        ns->active_chat_id  = p->pending_chat_id;
        ns->active_ping_x   = p->pending_ping_x;
        ns->active_ping_y   = p->pending_ping_y;
        ns->has_active_ping = p->pending_ping_active;

        /* 單幀消耗事件寫入快照後立即清零，避免 Client 重複重設特效計時器 */
        p->pending_chat_id     = 0;
        p->pending_ping_active = 0;
    }
    out_sync->player_count = p_cnt;

    out_sync->key_x     = (int16_t)roundf(lvl->key_x);
    out_sync->key_y     = (int16_t)roundf(lvl->key_y);
    out_sync->door_open = lvl->door_open ? 1 : 0;

    out_sync->mechanism_count = lvl->mech_count;
    for (int i = 0; i < lvl->mech_count && i < MAX_MECHANISMS; i++) {
        const ServerMechPhys *m = &lvl->mechs[i];
        MechanismNetState *nm = &out_sync->mechanisms[i];
        nm->id               = m->id;
        nm->mech_type        = m->mech_type;
        nm->x                = (int16_t)roundf(m->x);
        nm->y                = (int16_t)roundf(m->y);
        nm->w                = m->w;
        nm->h                = m->h;
        nm->required_players = m->required_players;
        nm->active_players   = m->active_players;
        nm->value            = m->value;
    }
}
