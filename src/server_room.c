/**
 * @file server_room.c
 * @brief Server 端大廳房間管理、獨立 Room Thread (60 Hz) 與強制關閉保護實作
 */

#define _POSIX_C_SOURCE 200809L

#include "server_state.h"
#include "server_physics.h"
#include "protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <math.h>

ServerLobby g_lobby;

static void init_waiting_lobby_players(ServerRoom *room) {
    if (!room) return;
    memset(&room->level_state, 0, sizeof(room->level_state));
    room->level_state.level_id = 0;
    room->level_state.key_holder_slot = -1;

    const LobbyMapData *lobby = &LOBBY_MAP;
    uint8_t idx = 0;
    for (uint8_t slot = 0; slot < MAX_PLAYERS_PER_ROOM; slot++) {
        ServerPlayerPhys *p = &room->level_state.players[slot];
        p->slot_id = slot;
        p->parent_slot = -1;
        p->standing_mech = -1;
        p->active = (room->members[slot] != NULL);
        if (!p->active) continue;
        p->x = (float)(lobby->spawn_x + idx * lobby->spawn_spacing_x);
        p->y = (float)lobby->spawn_y;
        p->vx = 0.0f;
        p->vy = 0.0f;
        p->facing = (slot == room->host_slot) ? 1 : -1;
        p->grounded = true;
        p->state_flags = PSTATE_GROUNDED;
        idx++;
    }
    room->level_state.active_player_count = idx;
}

static bool lobby_aabb_overlap(float ax, float ay, float aw, float ah,
                               float bx, float by, float bw, float bh) {
    return ax + aw > bx && ax < bx + bw &&
           ay + ah > by && ay < by + bh;
}

static void resolve_lobby_static_x(ServerLevelState *lvl, uint8_t slot,
                                   float dir_hint) {
    ServerPlayerPhys *p = &lvl->players[slot];
    const LobbyMapData *lobby = &LOBBY_MAP;
    if (p->x < 24.0f) p->x = 24.0f;
    if (p->x + PLAYER_WIDTH > WORLD_WIDTH - 24.0f) {
        p->x = (float)(WORLD_WIDTH - 24 - PLAYER_WIDTH);
    }

    for (uint8_t pi = 0; pi < lobby->platform_count; pi++) {
        const MapRect *platform = &lobby->platforms[pi];
        if (!lobby_aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                                (float)platform->x, (float)platform->y,
                                (float)platform->w, (float)platform->h)) continue;
        if (dir_hint > 0.0f) {
            p->x = (float)(platform->x - PLAYER_WIDTH);
        } else if (dir_hint < 0.0f) {
            p->x = (float)(platform->x + platform->w);
        } else {
            float pen_left = (p->x + PLAYER_WIDTH) - (float)platform->x;
            float pen_right = (float)(platform->x + platform->w) - p->x;
            p->x = pen_left < pen_right
                 ? (float)(platform->x - PLAYER_WIDTH)
                 : (float)(platform->x + platform->w);
        }
    }
}

static void step_waiting_lobby(ServerRoom *room, float dt) {
    if (!room) return;
    const LobbyMapData *lobby = &LOBBY_MAP;
    ServerLevelState *lvl = &room->level_state;

    bool was_squashed[MAX_PLAYERS_PER_ROOM] = { false };

    /* Same X/Y split as in-game physics: resolve horizontal motion first. */
    for (uint8_t s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        ServerPlayerPhys *p = &lvl->players[s];
        if (!p->active) continue;
        p->prev_x = p->x;
        p->prev_y = p->y;
        was_squashed[s] = (p->state_flags & PSTATE_SQUASHED) != 0;
        p->state_flags &= (uint8_t)(~PSTATE_SQUASHED);
        p->eff_key_mask = p->raw_key_mask;
        p->vx = 0.0f;
        p->parent_slot = -1;

        bool left = (p->eff_key_mask & INPUT_KEY_LEFT) != 0;
        bool right = (p->eff_key_mask & INPUT_KEY_RIGHT) != 0;
        if (left && !right) {
            p->vx = -(float)lobby->move_speed;
            p->facing = -1;
        } else if (right && !left) {
            p->vx = (float)lobby->move_speed;
            p->facing = 1;
        }
        p->x += p->vx * dt;
        resolve_lobby_static_x(lvl, s, p->vx);
    }

    /* Horizontal player pushes, same as in-game. */
    for (uint8_t iter = 0; iter < MAX_PLAYERS_PER_ROOM; iter++) {
        bool pushed = false;
        for (uint8_t i = 0; i < MAX_PLAYERS_PER_ROOM; i++) {
            ServerPlayerPhys *a = &lvl->players[i];
            if (!a->active) continue;
            for (uint8_t j = i + 1; j < MAX_PLAYERS_PER_ROOM; j++) {
                ServerPlayerPhys *b = &lvl->players[j];
                if (!b->active) continue;
                bool y_overlap = (a->y + PLAYER_HEIGHT > b->y + 2.0f) &&
                                 (a->y < b->y + PLAYER_HEIGHT - 2.0f);
                if (!y_overlap) continue;
                bool x_overlap = (a->x + PLAYER_WIDTH > b->x) &&
                                 (a->x < b->x + PLAYER_WIDTH);
                if (!x_overlap) continue;

                pushed = true;
                ServerPlayerPhys *left = a;
                ServerPlayerPhys *right = b;
                if (a->x > b->x) {
                    left = b;
                    right = a;
                }
                float pen = (left->x + PLAYER_WIDTH) - right->x;
                if (pen <= 0.0f) continue;
                left->x -= pen * 0.5f;
                right->x += pen * 0.5f;
                resolve_lobby_static_x(lvl, (left == a) ? i : j,
                                       left->x < left->prev_x ? -1.0f : 1.0f);
                resolve_lobby_static_x(lvl, (right == a) ? i : j,
                                       right->x > right->prev_x ? 1.0f : -1.0f);
            }
        }
        if (!pushed) break;
    }

    /* Vertical jump/gravity pass. */
    int order[MAX_PLAYERS_PER_ROOM];
    int n_active = 0;
    for (uint8_t s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        ServerPlayerPhys *p = &lvl->players[s];
        if (!p->active) continue;
        if ((p->eff_key_mask & INPUT_KEY_JUMP) && p->grounded && !was_squashed[s] &&
            !(p->state_flags & PSTATE_SQUASHED)) {
            p->vy = (float)lobby->jump_velocity;
            p->grounded = false;
            p->state_flags &= (uint8_t)(~PSTATE_GROUNDED);
        }

        p->vy += (float)lobby->gravity * dt;
        if (p->vy > PHYS_MAX_FALL_SPEED) p->vy = PHYS_MAX_FALL_SPEED;
        p->y += p->vy * dt;
        p->grounded = false;
        p->state_flags &= (uint8_t)(~PSTATE_GROUNDED);
        order[n_active++] = s;
    }

    /* Resolve bottom-to-top, without special overlap side corrections. */
    for (int a = 0; a < n_active; a++) {
        for (int b = a + 1; b < n_active; b++) {
            if (lvl->players[order[b]].prev_y > lvl->players[order[a]].prev_y) {
                int tmp = order[a];
                order[a] = order[b];
                order[b] = tmp;
            }
        }
    }

    for (int k = 0; k < n_active; k++) {
        int s = order[k];
        ServerPlayerPhys *p = &lvl->players[s];

        for (uint8_t pi = 0; pi < lobby->platform_count; pi++) {
            const MapRect *platform = &lobby->platforms[pi];
            if (!lobby_aabb_overlap(p->x, p->y, PLAYER_WIDTH, PLAYER_HEIGHT,
                                     (float)platform->x, (float)platform->y,
                                     (float)platform->w, (float)platform->h)) continue;
            if (p->vy >= 0.0f &&
                p->prev_y + PLAYER_HEIGHT <= (float)platform->y + 18.0f) {
                p->y = (float)(platform->y - PLAYER_HEIGHT);
                p->vy = 0.0f;
                p->grounded = true;
                p->state_flags |= PSTATE_GROUNDED;
            } else if (p->vy < 0.0f) {
                p->y = (float)(platform->y + platform->h);
                p->vy = 0.0f;
            }
        }

        if (p->y + PLAYER_HEIGHT >= (float)lobby->floor.y) {
            p->y = (float)(lobby->floor.y - PLAYER_HEIGHT);
            p->vy = 0.0f;
            p->grounded = true;
            p->state_flags |= PSTATE_GROUNDED;
        }

        int best_below = -1;
        float best_y = 1e9f;
        for (int prev = 0; prev < k; prev++) {
            int j = order[prev];
            ServerPlayerPhys *below = &lvl->players[j];
            if (p->vy >= 0.0f &&
                p->x + PLAYER_WIDTH > below->x &&
                p->x < below->x + PLAYER_WIDTH &&
                p->prev_y + PLAYER_HEIGHT <= below->y + 16.0f &&
                p->y + PLAYER_HEIGHT >= below->y &&
                below->y < best_y) {
                best_below = j;
                best_y = below->y;
            }
        }
        if (best_below >= 0) {
            p->y = lvl->players[best_below].y - PLAYER_HEIGHT;
            p->vy = 0.0f;
            p->grounded = true;
            p->parent_slot = (int8_t)best_below;
            lvl->players[best_below].state_flags |= PSTATE_SQUASHED;
            p->state_flags |= PSTATE_GROUNDED;
        }
    }

    /* Carry horizontal motion through stacking parent-child chains. */
    for (int k = 0; k < n_active; k++) {
        int s = order[k];
        ServerPlayerPhys *p = &lvl->players[s];
        if (p->parent_slot >= 0) {
            ServerPlayerPhys *below = &lvl->players[p->parent_slot];
            float dx = below->x - below->prev_x;
            p->x += dx;
        }
    }
}

/* =========================================================================
 * 時間輔助函式 (60 Hz 固定週期與通關毫秒計算)
 * ========================================================================= */
static void advance_timespec(struct timespec *ts, long add_ns) {
    ts->tv_nsec += add_ns;
    while (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec += 1;
        ts->tv_nsec -= 1000000000L;
    }
}

static long timespec_diff_ns(const struct timespec *a, const struct timespec *b) {
    return (a->tv_sec - b->tv_sec) * 1000000000L + (a->tv_nsec - b->tv_nsec);
}

static uint32_t calc_elapsed_ms(const struct timespec *start, const struct timespec *end) {
    long sec = end->tv_sec - start->tv_sec;
    long nsec = end->tv_nsec - start->tv_nsec;
    if (nsec < 0) {
        sec -= 1;
        nsec += 1000000000L;
    }
    if (sec < 0) return 0;
    return (uint32_t)((uint64_t)sec * 1000ULL + (uint64_t)(nsec / 1000000L));
}

/* =========================================================================
 * 封包組裝與房間廣播輔助工具 (呼叫時須遵守鎖階層)
 * ========================================================================= */
static size_t build_wire_packet(uint8_t *dst, uint16_t type,
                                const uint8_t *payload, uint32_t payload_len) {
    proto_pack_header(dst, type, payload_len);
    if (payload_len > 0 && payload != NULL) {
        memcpy(dst + PROTO_HEADER_SIZE, payload, payload_len);
    }
    return PROTO_HEADER_SIZE + payload_len;
}

static void build_room_update_locked(const ServerRoom *room, PktRoomUpdate *out) {
    memset(out, 0, sizeof(*out));
    out->room_id = room->room_id;
    out->host_id = room->host_slot;
    uint8_t cnt = 0;
    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        if (room->members[s] != NULL) {
            out->members[cnt].player_id = (uint8_t)s;
            strncpy(out->members[cnt].nickname,
                    room->members[s]->nickname,
                    MAX_NICKNAME_LEN - 1);
            out->members[cnt].nickname[MAX_NICKNAME_LEN - 1] = '\0';
            cnt++;
        }
    }
    out->member_count = cnt;
}

static int collect_room_targets_locked(ServerRoom *room, ServerClient *targets[MAX_PLAYERS_PER_ROOM]) {
    int count = 0;
    for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
        if (room->members[s] != NULL) {
            server_client_retain(room->members[s]);
            targets[count++] = room->members[s];
        }
    }
    return count;
}

static void unlink_room_locked(ServerRoom *room) {
    ServerRoom **pp = &g_lobby.rooms_head;
    while (*pp != NULL) {
        if (*pp == room) {
            *pp = room->next;
            room->next = NULL;
            break;
        }
        pp = &(*pp)->next;
    }
}

static void build_room_list_locked(PktRoomList *out) {
    memset(out, 0, sizeof(*out));
    uint8_t count = 0;

    for (ServerRoom *r = g_lobby.rooms_head; r != NULL && count < MAX_ROOMS_LIST; r = r->next) {
        pthread_mutex_lock(&r->mutex);
        if (!r->closing && r->member_count > 0) {
            RoomSummary *sum = &out->rooms[count];
            sum->room_id         = r->room_id;
            sum->current_players = r->member_count;
            sum->max_players     = MAX_PLAYERS_PER_ROOM;
            sum->is_playing      = (r->state != ROOM_STATE_WAITING) ? 1 : 0;
            if (r->host_slot < MAX_PLAYERS_PER_ROOM && r->members[r->host_slot] != NULL) {
                strncpy(sum->host_name, r->members[r->host_slot]->nickname, MAX_NICKNAME_LEN - 1);
                sum->host_name[MAX_NICKNAME_LEN - 1] = '\0';
            }
            count++;
        }
        pthread_mutex_unlock(&r->mutex);
    }
    out->room_count = count;
}

/* =========================================================================
 * 大廳初始化與房間列表廣播
 * ========================================================================= */
void server_lobby_init(void) {
    memset(&g_lobby, 0, sizeof(g_lobby));
    pthread_mutex_init(&g_lobby.mutex, NULL);
    g_lobby.next_conn_id = 1;
    g_lobby.next_room_id = 1001;
}

void server_send_room_list_to_client(ServerClient *c) {
    if (!c) return;
    PktRoomList list_pkt;
    pthread_mutex_lock(&g_lobby.mutex);
    build_room_list_locked(&list_pkt);
    pthread_mutex_unlock(&g_lobby.mutex);

    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t len = proto_pack_room_list(payload, &list_pkt);
    server_send_packet(c, S2C_ROOM_LIST, payload, len);
}

void server_broadcast_room_list_to_lobby(void) {
    PktRoomList list_pkt;
    size_t cap = 16;
    size_t n_targets = 0;
    ServerClient **targets = (ServerClient **)malloc(cap * sizeof(ServerClient *));
    if (!targets) return;

    pthread_mutex_lock(&g_lobby.mutex);
    build_room_list_locked(&list_pkt);

    for (ServerClient *it = g_lobby.clients_head; it != NULL; it = it->next) {
        if (it->state == CLIENT_STATE_LOBBY) {
            if (n_targets == cap) {
                cap *= 2;
                ServerClient **tmp = (ServerClient **)realloc(targets, cap * sizeof(ServerClient *));
                if (!tmp) break;
                targets = tmp;
            }
            server_client_retain(it);
            targets[n_targets++] = it;
        }
    }
    pthread_mutex_unlock(&g_lobby.mutex);

    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t plen = proto_pack_room_list(payload, &list_pkt);
    uint8_t wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
    size_t wlen = build_wire_packet(wire, S2C_ROOM_LIST, payload, plen);

    for (size_t i = 0; i < n_targets; i++) {
        server_send_raw(targets[i], wire, wlen);
        server_client_release(targets[i]);
    }
    free(targets);
}

/* =========================================================================
 * 獨立房間執行緒 (Room Thread)：60 Hz 固定頻率物理模擬與快照廣播
 * ========================================================================= */
static void *room_thread_func(void *arg) {
    ServerRoom *room = (ServerRoom *)arg;
    const long TICK_NS = 16666667L; /* 60 Hz */
    struct timespec next_tick;
    clock_gettime(CLOCK_MONOTONIC, &next_tick);

    pthread_mutex_lock(&room->mutex);
    while (!room->closing) {
        if (room->state != ROOM_STATE_IN_GAME) {
            if (room->state == ROOM_STATE_WAITING) {
                step_waiting_lobby(room, PHYS_FIXED_DT);

                PktStateSync sync_pkt;
                server_physics_build_sync(&room->level_state, &sync_pkt);
                sync_pkt.server_tick = room->level_state.tick++;

                uint8_t sync_payload[PROTO_MAX_PAYLOAD_SIZE];
                uint32_t sync_plen = proto_pack_state_sync(sync_payload, &sync_pkt);
                uint8_t sync_wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
                size_t sync_wlen = build_wire_packet(sync_wire, S2C_STATE_SYNC, sync_payload, sync_plen);

                ServerClient *targets[MAX_PLAYERS_PER_ROOM];
                int n_targets = collect_room_targets_locked(room, targets);
                pthread_mutex_unlock(&room->mutex);
                for (int i = 0; i < n_targets; i++) {
                    server_send_raw(targets[i], sync_wire, sync_wlen);
                    server_client_release(targets[i]);
                }
                advance_timespec(&next_tick, TICK_NS);
                struct timespec now;
                clock_gettime(CLOCK_MONOTONIC, &now);
                if (timespec_diff_ns(&now, &next_tick) > 100000000L) {
                    next_tick = now;
                    advance_timespec(&next_tick, TICK_NS);
                }
                while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next_tick, NULL) == EINTR) {
                }
                pthread_mutex_lock(&room->mutex);
                continue;
            } else {
                pthread_cond_wait(&room->cond, &room->mutex);
                if (room->closing) break;
                if (room->state == ROOM_STATE_IN_GAME) {
                    clock_gettime(CLOCK_MONOTONIC, &next_tick);
                }
                continue;
            }
        }

        /* 1. 步進 60 Hz 權威物理 */
        server_physics_step(&room->level_state, PHYS_FIXED_DT);

        /* 2. 產生 S2C_STATE_SYNC 並立即清零單幀消耗事件 */
        PktStateSync sync_pkt;
        server_physics_build_sync(&room->level_state, &sync_pkt);

        uint8_t sync_payload[PROTO_MAX_PAYLOAD_SIZE];
        uint32_t sync_plen = proto_pack_state_sync(sync_payload, &sync_pkt);
        uint8_t sync_wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
        size_t sync_wlen = build_wire_packet(sync_wire, S2C_STATE_SYNC, sync_payload, sync_plen);

        /* 3. 檢查本幀是否達成全體過關 */
        bool cleared_now = room->level_state.level_cleared;
        uint8_t clear_wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
        size_t clear_wlen = 0;
        uint8_t menu_wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
        size_t menu_wlen = 0;

        if (cleared_now) {
            uint8_t lvl_id = room->level_state.level_id;
            if (lvl_id >= 1 && lvl_id <= TOTAL_LEVELS) {
                room->cleared_levels[lvl_id - 1] = 1;
            }

            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            uint32_t clear_ms = calc_elapsed_ms(&room->level_start_time, &now);

            PktLevelClear clear_pkt;
            clear_pkt.level_id      = lvl_id;
            clear_pkt.clear_time_ms = clear_ms;
            uint8_t c_pay[PROTO_MAX_PAYLOAD_SIZE];
            uint32_t c_plen = proto_pack_level_clear(c_pay, &clear_pkt);
            clear_wlen = build_wire_packet(clear_wire, S2C_LEVEL_CLEAR, c_pay, c_plen);

            PktLevelMenu menu_pkt;
            memcpy(menu_pkt.cleared_levels, room->cleared_levels, TOTAL_LEVELS);
            uint8_t m_pay[PROTO_MAX_PAYLOAD_SIZE];
            uint32_t m_plen = proto_pack_level_menu(m_pay, &menu_pkt);
            menu_wlen = build_wire_packet(menu_wire, S2C_LEVEL_MENU, m_pay, m_plen);

            room->state = ROOM_STATE_LEVEL_SELECT;
            printf("[Room %u] Level %u cleared in %u ms!\n", room->room_id, lvl_id, clear_ms);
        }

        /* 4. 複製並保留發送目標參考，先解鎖再執行 Socket I/O */
        ServerClient *targets[MAX_PLAYERS_PER_ROOM];
        int n_targets = collect_room_targets_locked(room, targets);
        pthread_mutex_unlock(&room->mutex);

        for (int i = 0; i < n_targets; i++) {
            server_send_raw(targets[i], sync_wire, sync_wlen);
            if (cleared_now) {
                server_send_raw(targets[i], clear_wire, clear_wlen);
                server_send_raw(targets[i], menu_wire, menu_wlen);
            }
            server_client_release(targets[i]);
        }

        if (cleared_now) {
            pthread_mutex_lock(&room->mutex);
            continue;
        }

        /* 5. 精準 60 Hz 節流等待 (clock_nanosleep) */
        advance_timespec(&next_tick, TICK_NS);
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (timespec_diff_ns(&now, &next_tick) > 100000000L) {
            next_tick = now;
            advance_timespec(&next_tick, TICK_NS);
        }
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next_tick, NULL) == EINTR) {
        }

        pthread_mutex_lock(&room->mutex);
    }
    pthread_mutex_unlock(&room->mutex);

    printf("[Room %u] Room thread exited and memory reclaimed.\n", room->room_id);
    pthread_mutex_destroy(&room->mutex);
    pthread_cond_destroy(&room->cond);
    free(room);
    return NULL;
}

/* =========================================================================
 * 房間建立 / 加入 / 離開 / 斷線強制關閉
 * ========================================================================= */
void server_handle_create_room(ServerClient *c) {
    if (!c) return;

    PktRoomUpdate upd;
    uint32_t new_room_id = 0;
    const char *err_msg = NULL;

    pthread_mutex_lock(&g_lobby.mutex);
    if (c->state != CLIENT_STATE_LOBBY) {
        err_msg = (c->state == CLIENT_STATE_CONNECTED)
                  ? "Please join lobby first."
                  : "Already inside a room.";
    } else {
        ServerRoom *room = (ServerRoom *)calloc(1, sizeof(ServerRoom));
        if (!room) {
            err_msg = "Server out of memory.";
        } else {
            room->room_id      = g_lobby.next_room_id++;
            room->state        = ROOM_STATE_WAITING;
            room->host_slot    = 0;
            room->member_count = 1;
            room->members[0]   = c;
            server_client_retain(c);

            pthread_mutex_init(&room->mutex, NULL);
            pthread_cond_init(&room->cond, NULL);

            if (pthread_create(&room->thread, NULL, room_thread_func, room) != 0) {
                pthread_mutex_destroy(&room->mutex);
                pthread_cond_destroy(&room->cond);
                server_client_release(c);
                free(room);
                err_msg = "Failed to spawn room thread.";
            } else {
                pthread_detach(room->thread);

                /* 插入房間鏈結串列尾端以維持列表順序 */
                ServerRoom **tail = &g_lobby.rooms_head;
                while (*tail != NULL) {
                    tail = &(*tail)->next;
                }
                *tail = room;

                c->state   = CLIENT_STATE_ROOM;
                c->room    = room;
                c->room_id = room->room_id;
                c->slot_id = 0;
                new_room_id = room->room_id;
                init_waiting_lobby_players(room);

                build_room_update_locked(room, &upd);
            }
        }
    }
    pthread_mutex_unlock(&g_lobby.mutex);

    if (err_msg) {
        server_send_error(c, 400, err_msg);
        return;
    }

    printf("[Server] Room #%u created by '%s' (slot 0)\n", new_room_id, c->nickname);

    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t plen = proto_pack_room_update(payload, &upd);
    server_send_packet(c, S2C_ROOM_UPDATE, payload, plen);

    server_broadcast_room_list_to_lobby();
}

void server_handle_join_room(ServerClient *c, uint32_t room_id) {
    if (!c) return;

    PktRoomUpdate upd;
    ServerClient *targets[MAX_PLAYERS_PER_ROOM];
    int n_targets = 0;
    const char *err_msg = NULL;
    uint16_t err_code = 400;
    uint8_t assigned_slot = 0;

    pthread_mutex_lock(&g_lobby.mutex);
    if (c->state != CLIENT_STATE_LOBBY) {
        err_msg = (c->state == CLIENT_STATE_CONNECTED)
                  ? "Please join lobby first."
                  : "Already inside a room.";
    } else {
        ServerRoom *room = g_lobby.rooms_head;
        while (room != NULL && room->room_id != room_id) {
            room = room->next;
        }
        if (!room) {
            err_code = 404;
            err_msg  = "Room not found.";
        } else {
            pthread_mutex_lock(&room->mutex);
            if (room->closing) {
                err_code = 404;
                err_msg  = "Room is closing.";
            } else if (room->state != ROOM_STATE_WAITING) {
                err_code = 409;
                err_msg  = "Game is already in progress.";
            } else {
                int free_slot = -1;
                for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
                    if (room->members[s] == NULL) {
                        free_slot = s;
                        break;
                    }
                }
                if (free_slot < 0) {
                    err_code = 409;
                    err_msg  = "Room is full (max 10 players).";
                } else {
                    assigned_slot = (uint8_t)free_slot;
                    room->members[assigned_slot] = c;
                    room->member_count++;
                    server_client_retain(c);

                    c->state   = CLIENT_STATE_ROOM;
                    c->room    = room;
                    c->room_id = room->room_id;
                    c->slot_id = assigned_slot;

                    init_waiting_lobby_players(room);
                    build_room_update_locked(room, &upd);
                    n_targets = collect_room_targets_locked(room, targets);
                    init_waiting_lobby_players(room);
                }
            }
            pthread_mutex_unlock(&room->mutex);
        }
    }
    pthread_mutex_unlock(&g_lobby.mutex);

    if (err_msg) {
        server_send_error(c, err_code, err_msg);
        return;
    }

    printf("[Server] '%s' joined Room #%u at slot %u\n", c->nickname, room_id, assigned_slot);

    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t plen = proto_pack_room_update(payload, &upd);
    uint8_t wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
    size_t wlen = build_wire_packet(wire, S2C_ROOM_UPDATE, payload, plen);

    for (int i = 0; i < n_targets; i++) {
        server_send_raw(targets[i], wire, wlen);
        server_client_release(targets[i]);
    }

    server_broadcast_room_list_to_lobby();
}

void server_handle_leave_room(ServerClient *c, bool is_disconnect) {
    if (!c) return;

    bool was_in_room = false;
    bool force_closed = false;
    bool send_list_to_leaver = false;
    uint32_t closed_room_id = 0;

    PktRoomUpdate upd;
    ServerClient *targets[MAX_PLAYERS_PER_ROOM];
    int n_targets = 0;
    char close_reason[MAX_ERROR_MSG_LEN];
    memset(close_reason, 0, sizeof(close_reason));

    pthread_mutex_lock(&g_lobby.mutex);
    if (c->state == CLIENT_STATE_ROOM && c->room != NULL) {
        was_in_room = true;
        ServerRoom *room = c->room;
        closed_room_id = room->room_id;

        pthread_mutex_lock(&room->mutex);

        /* 只要斷線、非等待室階段或只剩最後 1 人，一律安全關閉該房 */
        if (is_disconnect || room->state != ROOM_STATE_WAITING || room->member_count <= 1) {
            force_closed = true;
            unlink_room_locked(room);
            room->closing = true;
            pthread_cond_signal(&room->cond);

            if (is_disconnect) {
                snprintf(close_reason, sizeof(close_reason),
                         "A player disconnected. Room closed.");
            } else {
                snprintf(close_reason, sizeof(close_reason),
                         "A player left the game. Room closed.");
            }

            for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
                ServerClient *m = room->members[s];
                if (!m) continue;
                room->members[s] = NULL;

                m->room    = NULL;
                m->room_id = 0;
                m->slot_id = 0;
                if (m != c) {
                    m->state = CLIENT_STATE_LOBBY;
                    server_client_retain(m);
                    targets[n_targets++] = m;
                } else if (!is_disconnect) {
                    m->state = CLIENT_STATE_LOBBY;
                    send_list_to_leaver = true;
                }
                server_client_release(m); /* 釋放房間對此成員的參考 */
            }
            room->member_count = 0;
        } else {
            /* 等待室主動離開且房內尚有其他人：保留房間並重新選任房主 */
            uint8_t old_slot = c->slot_id;
            if (old_slot < MAX_PLAYERS_PER_ROOM && room->members[old_slot] == c) {
                room->members[old_slot] = NULL;
                if (room->member_count > 0) room->member_count--;
                server_client_release(c);
            }

            c->state   = CLIENT_STATE_LOBBY;
            c->room    = NULL;
            c->room_id = 0;
            c->slot_id = 0;

            if (room->host_slot == old_slot) {
                for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
                    if (room->members[s] != NULL) {
                        room->host_slot = (uint8_t)s;
                        break;
                    }
                }
            }

            build_room_update_locked(room, &upd);
            n_targets = collect_room_targets_locked(room, targets);
        }

        pthread_mutex_unlock(&room->mutex);
    }
    pthread_mutex_unlock(&g_lobby.mutex);

    if (!was_in_room) return;

    if (force_closed) {
        printf("[Server] Room #%u closed (%s)\n", closed_room_id, close_reason);

        if (n_targets > 0) {
            PktRoomForceClosed pkt;
            memset(&pkt, 0, sizeof(pkt));
            strncpy(pkt.reason, close_reason, MAX_ERROR_MSG_LEN - 1);
            uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
            uint32_t plen = proto_pack_room_force_closed(payload, &pkt);
            uint8_t wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
            size_t wlen = build_wire_packet(wire, S2C_ROOM_FORCE_CLOSED, payload, plen);

            for (int i = 0; i < n_targets; i++) {
                server_send_raw(targets[i], wire, wlen);
                server_client_release(targets[i]);
            }
        }
    } else {
        printf("[Server] '%s' left waiting Room #%u\n", c->nickname, closed_room_id);

        uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
        uint32_t plen = proto_pack_room_update(payload, &upd);
        uint8_t wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
        size_t wlen = build_wire_packet(wire, S2C_ROOM_UPDATE, payload, plen);

        for (int i = 0; i < n_targets; i++) {
            server_send_raw(targets[i], wire, wlen);
            server_client_release(targets[i]);
        }
    }

    (void)send_list_to_leaver;
    /* 向所有目前在大廳的成員 (包含剛退回大廳的成員) 推播最新房間列表 */
    server_broadcast_room_list_to_lobby();
}

/* =========================================================================
 * 房內遊戲流程控制 (開始遊戲 / 選關 / 退出關卡 / 玩家輸入)
 * ========================================================================= */
void server_handle_start_game(ServerClient *c) {
    if (!c) return;

    PktLevelMenu menu;
    ServerClient *targets[MAX_PLAYERS_PER_ROOM];
    int n_targets = 0;
    const char *err_msg = NULL;
    uint16_t err_code = 400;
    uint32_t rid = 0;

    pthread_mutex_lock(&g_lobby.mutex);
    if (c->state != CLIENT_STATE_ROOM || c->room == NULL) {
        err_msg = "Not in a room.";
    } else {
        ServerRoom *room = c->room;
        rid = room->room_id;
        pthread_mutex_lock(&room->mutex);
        if (c->slot_id != room->host_slot) {
            err_code = 403;
            err_msg  = "Only the host can start the game.";
        } else if (room->state != ROOM_STATE_WAITING) {
            err_code = 409;
            err_msg  = "Room is not in waiting state.";
        } else {
            room->state = ROOM_STATE_LEVEL_SELECT;
            memcpy(menu.cleared_levels, room->cleared_levels, TOTAL_LEVELS);
            n_targets = collect_room_targets_locked(room, targets);
        }
        pthread_mutex_unlock(&room->mutex);
    }
    pthread_mutex_unlock(&g_lobby.mutex);

    if (err_msg) {
        server_send_error(c, err_code, err_msg);
        return;
    }

    printf("[Room %u] Entering Level Select.\n", rid);

    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t plen = proto_pack_level_menu(payload, &menu);
    uint8_t wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
    size_t wlen = build_wire_packet(wire, S2C_LEVEL_MENU, payload, plen);

    for (int i = 0; i < n_targets; i++) {
        server_send_raw(targets[i], wire, wlen);
        server_client_release(targets[i]);
    }

    server_broadcast_room_list_to_lobby();
}

void server_handle_select_level(ServerClient *c, uint8_t level_id) {
    if (!c) return;

    ServerClient *targets[MAX_PLAYERS_PER_ROOM];
    int n_targets = 0;
    const char *err_msg = NULL;
    uint16_t err_code = 400;
    uint32_t rid = 0;

    pthread_mutex_lock(&g_lobby.mutex);
    if (c->state != CLIENT_STATE_ROOM || c->room == NULL) {
        err_msg = "Not in a room.";
    } else if (level_id < 1 || level_id > TOTAL_LEVELS) {
        err_msg = "Invalid level ID.";
    } else {
        ServerRoom *room = c->room;
        rid = room->room_id;
        pthread_mutex_lock(&room->mutex);
        if (c->slot_id != room->host_slot) {
            err_code = 403;
            err_msg  = "Only the host can select a level.";
        } else if (room->state != ROOM_STATE_LEVEL_SELECT) {
            err_code = 409;
            err_msg  = "Room is not in level select state.";
        } else {
            bool occupied[MAX_PLAYERS_PER_ROOM] = { false };
            for (int s = 0; s < MAX_PLAYERS_PER_ROOM; s++) {
                occupied[s] = (room->members[s] != NULL);
            }
            server_physics_init_level(&room->level_state, level_id, occupied);
            clock_gettime(CLOCK_MONOTONIC, &room->level_start_time);
            room->state = ROOM_STATE_IN_GAME;
            pthread_cond_signal(&room->cond);

            n_targets = collect_room_targets_locked(room, targets);
        }
        pthread_mutex_unlock(&room->mutex);
    }
    pthread_mutex_unlock(&g_lobby.mutex);

    if (err_msg) {
        server_send_error(c, err_code, err_msg);
        return;
    }

    printf("[Room %u] Starting Level %u.\n", rid, level_id);

    PktGameStart gs = { .level_id = level_id };
    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t plen = proto_pack_game_start(payload, &gs);
    uint8_t wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
    size_t wlen = build_wire_packet(wire, S2C_GAME_START, payload, plen);

    for (int i = 0; i < n_targets; i++) {
        server_send_raw(targets[i], wire, wlen);
        server_client_release(targets[i]);
    }
}

void server_handle_exit_level(ServerClient *c) {
    if (!c) return;

    PktLevelMenu menu;
    ServerClient *targets[MAX_PLAYERS_PER_ROOM];
    int n_targets = 0;
    const char *err_msg = NULL;
    uint16_t err_code = 400;
    uint32_t rid = 0;

    pthread_mutex_lock(&g_lobby.mutex);
    if (c->state != CLIENT_STATE_ROOM || c->room == NULL) {
        err_msg = "Not in a room.";
    } else {
        ServerRoom *room = c->room;
        rid = room->room_id;
        pthread_mutex_lock(&room->mutex);
        if (c->slot_id != room->host_slot) {
            err_code = 403;
            err_msg  = "Only the host can exit the level.";
        } else if (room->state != ROOM_STATE_IN_GAME) {
            err_code = 409;
            err_msg  = "Room is not currently in a level.";
        } else {
            room->state = ROOM_STATE_LEVEL_SELECT;
            memcpy(menu.cleared_levels, room->cleared_levels, TOTAL_LEVELS);
            n_targets = collect_room_targets_locked(room, targets);
        }
        pthread_mutex_unlock(&room->mutex);
    }
    pthread_mutex_unlock(&g_lobby.mutex);

    if (err_msg) {
        server_send_error(c, err_code, err_msg);
        return;
    }

    printf("[Room %u] Host exited level -> returning to Level Select.\n", rid);

    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t plen = proto_pack_level_menu(payload, &menu);
    uint8_t wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE];
    size_t wlen = build_wire_packet(wire, S2C_LEVEL_MENU, payload, plen);

    for (int i = 0; i < n_targets; i++) {
        server_send_raw(targets[i], wire, wlen);
        server_client_release(targets[i]);
    }
}

void server_handle_input_state(ServerClient *c, const PktInputState *pkt) {
    if (!c || !pkt) return;

    pthread_mutex_lock(&g_lobby.mutex);
    if (c->state == CLIENT_STATE_ROOM && c->room != NULL) {
        ServerRoom *room = c->room;
        uint8_t slot = c->slot_id;
        pthread_mutex_lock(&room->mutex);
        if (slot < MAX_PLAYERS_PER_ROOM &&
            (room->state == ROOM_STATE_WAITING || room->state == ROOM_STATE_IN_GAME)) {
            ServerPlayerPhys *p = &room->level_state.players[slot];
            if (p->active) {
                p->raw_key_mask = pkt->key_mask;
                if (pkt->ping_active == 1) {
                    p->pending_ping_active = 1;
                    p->pending_ping_x      = pkt->ping_x;
                    p->pending_ping_y      = pkt->ping_y;
                }
                if (pkt->quick_chat_id > 0 && pkt->quick_chat_id <= 6) {
                    p->pending_chat_id = pkt->quick_chat_id;
                }
            }
        }
        pthread_mutex_unlock(&room->mutex);
    }
    pthread_mutex_unlock(&g_lobby.mutex);
}
