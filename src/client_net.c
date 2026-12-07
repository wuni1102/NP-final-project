/**
 * @file client_net.c
 * @brief Client 端 TCP 網路連線管理、Receiver Thread 與離線模擬模式實作 (Step 2)
 */

#include "client_net.h"
#include "maps.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

/* =========================================================================
 * 離線模擬模式 (ENABLE_MOCK_SERVER == 1) 內部狀態與簡易本地物理模擬
 * ========================================================================= */
#if ENABLE_MOCK_SERVER

typedef struct {
    uint8_t id;
    uint8_t mech_type;
    float   x;
    float   y;
    int16_t w;
    int16_t h;
    uint8_t required_players;
    uint8_t active_players;
    float   dir;       /* 1.0f 或 -1.0f */
    int16_t value;
} MockMechState;

typedef struct {
    bool          initialized;
    uint32_t      room_id;
    uint8_t       level_id;
    uint8_t       cleared[TOTAL_LEVELS];
    uint32_t      tick;
    float         px;
    float         py;
    float         vy;
    int8_t        facing;
    bool          grounded;
    bool          has_key;
    bool          door_open;
    float         key_x;
    float         key_y;
    uint8_t       mech_count;
    MockMechState mechs[MAX_MECHANISMS];
} MockServerState;

static MockServerState g_mock = { 0 };

static void mock_reset_level(uint8_t level_id) {
    if (level_id < 1 || level_id > TOTAL_LEVELS) level_id = 1;
    const LevelMapData *map = &GAME_LEVELS[level_id - 1];

    g_mock.level_id   = level_id;
    g_mock.tick       = 0;
    g_mock.px         = (float)map->spawn_x;
    g_mock.py         = (float)map->spawn_y;
    g_mock.vy         = 0.0f;
    g_mock.facing     = 1;
    g_mock.grounded   = false;
    g_mock.has_key    = false;
    g_mock.door_open  = (map->door_starts_open != 0);
    g_mock.key_x      = (float)map->key_x;
    g_mock.key_y      = (float)map->key_y;
    g_mock.mech_count = map->mechanism_count;

    for (int i = 0; i < map->mechanism_count && i < MAX_MECHANISMS; i++) {
        g_mock.mechs[i].id        = map->mechanisms[i].id;
        g_mock.mechs[i].mech_type = map->mechanisms[i].mech_type;
        g_mock.mechs[i].x         = (float)map->mechanisms[i].x;
        g_mock.mechs[i].y         = (float)map->mechanisms[i].y;
        g_mock.mechs[i].w         = map->mechanisms[i].w;
        g_mock.mechs[i].h         = map->mechanisms[i].h;
        g_mock.mechs[i].required_players = map->mechanisms[i].required_players;
        g_mock.mechs[i].active_players   = 0;
        g_mock.mechs[i].dir       = (map->mechanisms[i].init_value < 0) ? -1.0f : 1.0f;
        g_mock.mechs[i].value     = map->mechanisms[i].init_value;
    }
}

static void mock_step_physics_and_sync(ClientContext *ctx, const PktInputState *input) {
    const LevelMapData *map = &GAME_LEVELS[g_mock.level_id - 1];
    const float dt = 1.0f / 60.0f;
    const float move_speed = 240.0f;
    const float gravity    = 980.0f;
    const float jump_vel   = -460.0f;

    g_mock.tick++;

    uint8_t room_player_count = ctx->local_room_info.member_count;
    if (room_player_count == 0) room_player_count = 1;
    uint8_t mock_stack_height = room_player_count;
    if (mock_stack_height > MAX_PLAYERS_PER_ROOM) mock_stack_height = MAX_PLAYERS_PER_ROOM;

    /* 0. 先更新動態機關位移並記錄位移量 (dx, dy) */
    float mech_dx[MAX_MECHANISMS] = { 0 };

    for (int i = 0; i < g_mock.mech_count && i < MAX_MECHANISMS; i++) {
        const MechanismInitDef *def = &map->mechanisms[i];
        MockMechState *m = &g_mock.mechs[i];
        float old_x = m->x;

        bool player_on_mech = (g_mock.px + PLAYER_WIDTH > m->x) &&
                              (g_mock.px < m->x + (float)def->w) &&
                              (g_mock.py + PLAYER_HEIGHT >= m->y - 4.0f) &&
                              (g_mock.py + PLAYER_HEIGHT <= m->y + (float)def->h + 8.0f);
        m->active_players = player_on_mech ? 1 : 0;

        uint8_t required = m->required_players;
        if (required == MECH_REQUIRE_ALL_PLAYERS) required = room_player_count;
        bool activated = (required == 0) || (m->active_players >= required);

        if (m->mech_type == MECH_COUNT_PLATFORM) {
            uint8_t threshold = (m->required_players == MECH_REQUIRE_ALL_PLAYERS)
                                ? room_player_count
                                : ((def->init_value > 0) ? (uint8_t)def->init_value : m->required_players);
            if (threshold > 0 && m->active_players >= threshold) {
                m->value = 0;
            } else if (threshold > 0) {
                m->value = (int16_t)(threshold - m->active_players);
            }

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
        }

        if (m->mech_type == MECH_MOVING_PLATFORM && activated) {
            /* 依 min_bound / max_bound 判斷上下或左右往復移動 */
            if (def->max_bound > def->min_bound) {
                /* 關卡1右側接駁板與關卡5升降板皆為垂直移動 */
                m->y += m->dir * (float)def->speed * dt;
                if (m->y <= (float)def->min_bound) {
                    m->y = (float)def->min_bound;
                    m->dir = 1.0f;
                } else if (m->y >= (float)def->max_bound) {
                    m->y = (float)def->max_bound;
                    m->dir = -1.0f;
                }
            }
        } else if (m->mech_type == MECH_SWEEPING_BAR) {
            /* 關卡1中央水平掃蕩桿 */
            m->x += m->dir * (float)def->speed * dt;
            if (m->x <= (float)def->min_bound) {
                m->x = (float)def->min_bound;
                m->dir = 1.0f;
            } else if (m->x >= (float)def->max_bound) {
                m->x = (float)def->max_bound;
                m->dir = -1.0f;
            }
        } else if (m->mech_type == MECH_FAN) {
            /* 關卡4右側上下升降電風扇 */
            m->y += m->dir * (float)def->speed * dt;
            if (m->y <= (float)def->min_bound) {
                m->y = (float)def->min_bound;
                m->dir = 1.0f;
            } else if (m->y >= (float)def->max_bound) {
                m->y = (float)def->max_bound;
                m->dir = -1.0f;
            }
        }

        mech_dx[i] = m->x - old_x;
    }

    /* 1. 水平移動與邊界/平台 X 軸碰撞 */
    float vx = 0.0f;
    if (input->key_mask & INPUT_KEY_LEFT) {
        vx -= move_speed;
        g_mock.facing = -1;
    }
    if (input->key_mask & INPUT_KEY_RIGHT) {
        vx += move_speed;
        g_mock.facing = 1;
    }

    g_mock.px += vx * dt;
    if (g_mock.px < 0.0f) g_mock.px = 0.0f;
    if (g_mock.px + PLAYER_WIDTH > WORLD_WIDTH) g_mock.px = (float)(WORLD_WIDTH - PLAYER_WIDTH);

    for (int i = 0; i < map->platform_count; i++) {
        const MapRect *plat = &map->platforms[i];
        bool overlap_y = (g_mock.py + PLAYER_HEIGHT > plat->y) && (g_mock.py < plat->y + plat->h);
        bool overlap_x = (g_mock.px + PLAYER_WIDTH > plat->x) && (g_mock.px < plat->x + plat->w);
        if (overlap_x && overlap_y) {
            if (vx > 0.0f) g_mock.px = (float)(plat->x - PLAYER_WIDTH);
            else if (vx < 0.0f) g_mock.px = (float)(plat->x + plat->w);
        }
    }

    /* 2. 跳躍與垂直重力 Y 軸碰撞 */
    if ((input->key_mask & INPUT_KEY_JUMP) && g_mock.grounded) {
        g_mock.vy = jump_vel;
        g_mock.grounded = false;
    }

    g_mock.vy += gravity * dt;
    if (g_mock.vy > 750.0f) g_mock.vy = 750.0f;
    g_mock.py += g_mock.vy * dt;
    g_mock.grounded = false;

    /* 2a. 靜態平台碰撞 */
    for (int i = 0; i < map->platform_count; i++) {
        const MapRect *plat = &map->platforms[i];
        uint8_t required_players = plat->required_players;
        if (required_players == MECH_REQUIRE_ALL_PLAYERS) required_players = room_player_count;
        if (plat->required_players != 0 && room_player_count < required_players) continue;
        if (plat->required_stack != 0 && mock_stack_height < plat->required_stack) continue;
        bool overlap_x = (g_mock.px + PLAYER_WIDTH > plat->x) && (g_mock.px < plat->x + plat->w);
        bool overlap_y = (g_mock.py + PLAYER_HEIGHT > plat->y) && (g_mock.py < plat->y + plat->h);
        if (overlap_x && overlap_y) {
            if (g_mock.vy >= 0.0f) {
                g_mock.py = (float)(plat->y - PLAYER_HEIGHT);
                g_mock.vy = 0.0f;
                g_mock.grounded = true;
            } else {
                g_mock.py = (float)(plat->y + plat->h);
                g_mock.vy = 0.0f;
            }
        }
    }

    /* 2b. 移動平台 / 計數平台 / 彈簧床簡易腳下承接與互動 */
    for (int i = 0; i < g_mock.mech_count && i < MAX_MECHANISMS; i++) {
        const MechanismInitDef *def = &map->mechanisms[i];
        MockMechState *m = &g_mock.mechs[i];

        uint8_t required = m->required_players;
        if (required == MECH_REQUIRE_ALL_PLAYERS) required = room_player_count;
        bool activated = (required == 0) || (m->active_players >= required);
        if ((m->mech_type == MECH_MOVING_PLATFORM || m->mech_type == MECH_COUNT_PLATFORM) && activated) {
            bool overlap_x = (g_mock.px + PLAYER_WIDTH > m->x) && (g_mock.px < m->x + def->w);
            bool overlap_y = (g_mock.py + PLAYER_HEIGHT >= m->y - 4.0f) &&
                             (g_mock.py + PLAYER_HEIGHT <= m->y + def->h + 8.0f);
            if (overlap_x && overlap_y && g_mock.vy >= 0.0f) {
                g_mock.py = m->y - PLAYER_HEIGHT;
                g_mock.px += mech_dx[i];
                g_mock.vy = 0.0f;
                g_mock.grounded = true;
            }
        } else if (m->mech_type == MECH_SPRING) {
            bool overlap_x = (g_mock.px + PLAYER_WIDTH > m->x) && (g_mock.px < m->x + def->w);
            bool overlap_y = (g_mock.py + PLAYER_HEIGHT > m->y) && (g_mock.py < m->y + def->h);
            if (overlap_x && overlap_y && g_mock.vy >= 0.0f) {
                g_mock.vy = -(float)(def->init_value > 0 ? def->init_value : 750);
                g_mock.grounded = false;
            }
        }
    }

    /* 掉落深淵自動重生回起點 */
    if (g_mock.py > WORLD_HEIGHT + 60.0f) {
        g_mock.px = (float)map->spawn_x;
        g_mock.py = (float)map->spawn_y;
        g_mock.vy = 0.0f;
    }

    /* 3. 鑰匙拾取與大門開啟判定 */
    if (map->key_x >= 0) {
        if (!g_mock.has_key) {
            float dx = (g_mock.px + PLAYER_WIDTH * 0.5f) - (g_mock.key_x + KEY_WIDTH * 0.5f);
            float dy = (g_mock.py + PLAYER_HEIGHT * 0.5f) - (g_mock.key_y + KEY_HEIGHT * 0.5f);
            if (dx * dx + dy * dy < 36.0f * 36.0f) {
                g_mock.has_key = true;
            }
        } else {
            g_mock.key_x = g_mock.px + (g_mock.facing > 0 ? -16.0f : PLAYER_WIDTH + 6.0f);
            g_mock.key_y = g_mock.py + 4.0f;
        }
    }

    if ((g_mock.has_key || map->key_x < 0) && !g_mock.door_open) {
        bool touch_door = (g_mock.px + PLAYER_WIDTH > map->door_x) &&
                          (g_mock.px < map->door_x + DOOR_WIDTH) &&
                          (g_mock.py + PLAYER_HEIGHT > map->door_y) &&
                          (g_mock.py < map->door_y + DOOR_HEIGHT);
        if (touch_door) {
            g_mock.door_open = true;
        }
    }

    /* 4. 打包模擬的 S2C_STATE_SYNC 寫入 SharedNetBuffer */
    PktStateSync sync;
    memset(&sync, 0, sizeof(sync));
    sync.server_tick  = g_mock.tick;
    sync.player_count = ctx->local_room_info.member_count > 0
                        ? ctx->local_room_info.member_count
                        : 1;

    PlayerNetState *p = &sync.players[0];
    p->player_id       = ctx->my_player_id;
    p->x               = (int16_t)g_mock.px;
    p->y               = (int16_t)g_mock.py;
    p->facing          = g_mock.facing;
    p->state_flags     = (g_mock.grounded ? PSTATE_GROUNDED : 0) |
                         (g_mock.has_key  ? PSTATE_HAS_KEY  : 0);
    p->active_chat_id  = input->quick_chat_id;
    p->has_active_ping = input->ping_active;
    p->active_ping_x   = input->ping_x;
    p->active_ping_y   = input->ping_y;

    uint8_t cleaned_in = input->key_mask & (INPUT_KEY_LEFT | INPUT_KEY_RIGHT | INPUT_KEY_JUMP | INPUT_KEY_DOWN);
    if ((cleaned_in & INPUT_KEY_LEFT) && (cleaned_in & INPUT_KEY_RIGHT)) {
        cleaned_in &= (uint8_t)(~(INPUT_KEY_LEFT | INPUT_KEY_RIGHT));
    }
    p->input_mask = cleaned_in;

    sync.key_x           = (int16_t)g_mock.key_x;
    sync.key_y           = (int16_t)g_mock.key_y;
    sync.door_open       = g_mock.door_open ? 1 : 0;
    sync.mechanism_count = g_mock.mech_count;

    for (int i = 0; i < g_mock.mech_count && i < MAX_MECHANISMS; i++) {
        sync.mechanisms[i].id        = g_mock.mechs[i].id;
        sync.mechanisms[i].mech_type = g_mock.mechs[i].mech_type;
        sync.mechanisms[i].x         = (int16_t)g_mock.mechs[i].x;
        sync.mechanisms[i].y         = (int16_t)g_mock.mechs[i].y;
        sync.mechanisms[i].w         = g_mock.mechs[i].w;
        sync.mechanisms[i].h         = g_mock.mechs[i].h;
        sync.mechanisms[i].required_players = g_mock.mechs[i].required_players;
        sync.mechanisms[i].active_players   = g_mock.mechs[i].active_players;
        sync.mechanisms[i].value     = g_mock.mechs[i].value;
    }

    client_netbuf_on_state_sync(ctx, &sync);

    /* 若門已開啟且按 S 鍵互動，模擬通關返回選關畫面 */
    if (g_mock.door_open && (input->key_mask & INPUT_KEY_DOWN)) {
        g_mock.cleared[g_mock.level_id - 1] = 1;
        client_netbuf_on_level_clear(ctx, g_mock.level_id, g_mock.tick * 16);

        PktLevelMenu menu;
        memcpy(menu.cleared_levels, g_mock.cleared, TOTAL_LEVELS);
        client_netbuf_on_level_menu(ctx, &menu);
    }
}

#endif /* ENABLE_MOCK_SERVER */

/* =========================================================================
 * 真實 TCP Socket 模式：背景接收執行緒 (Network Receiver Thread)
 * ========================================================================= */
#if !ENABLE_MOCK_SERVER

static void dispatch_s2c_packet(ClientContext *ctx, uint16_t type, const uint8_t *body, uint32_t len) {
    switch (type) {
        case S2C_LOGIN_OK: {
            PktLoginOk pkt;
            if (proto_unpack_login_ok(body, len, &pkt)) {
                client_netbuf_on_login_ok(ctx, pkt.my_player_id);
            }
            break;
        }
        case S2C_ERROR_MSG: {
            PktErrorMsg pkt;
            if (proto_unpack_error_msg(body, len, &pkt)) {
                client_netbuf_on_error(ctx, pkt.msg);
            }
            break;
        }
        case S2C_ROOM_LIST: {
            PktRoomList pkt;
            if (proto_unpack_room_list(body, len, &pkt)) {
                client_netbuf_on_room_list(ctx, &pkt);
            }
            break;
        }
        case S2C_ROOM_UPDATE: {
            PktRoomUpdate pkt;
            if (proto_unpack_room_update(body, len, &pkt)) {
                client_netbuf_on_room_update(ctx, &pkt);
            }
            break;
        }
        case S2C_LEVEL_MENU: {
            PktLevelMenu pkt;
            if (proto_unpack_level_menu(body, len, &pkt)) {
                client_netbuf_on_level_menu(ctx, &pkt);
            }
            break;
        }
        case S2C_GAME_START: {
            PktGameStart pkt;
            if (proto_unpack_game_start(body, len, &pkt)) {
                client_netbuf_on_game_start(ctx, pkt.level_id);
            }
            break;
        }
        case S2C_STATE_SYNC: {
            PktStateSync pkt;
            if (proto_unpack_state_sync(body, len, &pkt)) {
                client_netbuf_on_state_sync(ctx, &pkt);
            }
            break;
        }
        case S2C_LEVEL_CLEAR: {
            PktLevelClear pkt;
            if (proto_unpack_level_clear(body, len, &pkt)) {
                client_netbuf_on_level_clear(ctx, pkt.level_id, pkt.clear_time_ms);
            }
            break;
        }
        case S2C_ROOM_FORCE_CLOSED: {
            PktRoomForceClosed pkt;
            if (proto_unpack_room_force_closed(body, len, &pkt)) {
                client_netbuf_on_force_closed(ctx, pkt.reason);
            }
            break;
        }
        default:
            fprintf(stderr, "[Net] Unknown packet type: 0x%04X (len=%u)\n", type, len);
            break;
    }
}

static void *net_receiver_thread(void *arg) {
    ClientContext *ctx = (ClientContext *)arg;
    uint8_t hdr_buf[PROTO_HEADER_SIZE];
    uint8_t body_buf[PROTO_MAX_PAYLOAD_SIZE];

    while (ctx->recv_thread_running) {
        /* 1. 阻塞讀滿 10 Bytes 固定標頭 */
        ssize_t n_hdr = proto_readn(ctx->sockfd, hdr_buf, PROTO_HEADER_SIZE);
        if (n_hdr <= 0) {
            if (ctx->is_connected) {
                ctx->is_connected = false;
                client_netbuf_on_force_closed(ctx, "Disconnected from server.");
            }
            break;
        }
        if (n_hdr != PROTO_HEADER_SIZE) {
            if (ctx->is_connected) {
                ctx->is_connected = false;
                client_netbuf_on_force_closed(ctx, "Incomplete packet header from server.");
            }
            break;
        }

        /* 2. 解析 Header 並校驗 Magic Number */
        PacketHeader hdr;
        if (!proto_unpack_header(hdr_buf, &hdr)) {
            fprintf(stderr, "[Net] Invalid packet header / magic mismatch.\n");
            if (ctx->is_connected) {
                ctx->is_connected = false;
                client_netbuf_on_force_closed(ctx, "Protocol error: invalid packet header.");
            }
            break;
        }

        /* 3. 若有 Payload，讀滿 hdr.length Bytes */
        if (hdr.length > 0) {
            ssize_t n_body = proto_readn(ctx->sockfd, body_buf, hdr.length);
            if (n_body != (ssize_t)hdr.length) {
                if (ctx->is_connected) {
                    ctx->is_connected = false;
                    client_netbuf_on_force_closed(ctx, "Disconnected while reading payload.");
                }
                break;
            }
        }

        /* 4. 分派封包並執行緒安全寫入 SharedNetBuffer */
        dispatch_s2c_packet(ctx, hdr.type, body_buf, hdr.length);
    }

    ctx->recv_thread_running = false;
    return NULL;
}

#endif /* !ENABLE_MOCK_SERVER */

/* =========================================================================
 * 1. 連線與斷線管理介面實作
 * ========================================================================= */
bool net_connect_server(ClientContext *ctx, const char *ip, int port) {
    if (!ctx || !ip || port <= 0 || port > 65535) {
        if (ctx) client_netbuf_on_error(ctx, "Invalid Server IP or Port.");
        return false;
    }

    if (ctx->is_connected || ctx->recv_thread_running) {
        net_disconnect(ctx);
    }

#if ENABLE_MOCK_SERVER
    (void)ip;
    (void)port;
    memset(&g_mock, 0, sizeof(g_mock));
    g_mock.initialized = true;
    g_mock.room_id     = 1001;
    ctx->sockfd        = 999;
    ctx->is_connected  = true;
    return true;
#else
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        client_netbuf_on_error(ctx, "Failed to create TCP socket.");
        return false;
    }

    int nodelay_flag = 1;
    if (setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &nodelay_flag, sizeof(nodelay_flag)) < 0) {
        perror("[Net] setsockopt TCP_NODELAY warning");
    }

    struct sockaddr_in servaddr;
    memset(&servaddr, 0, sizeof(servaddr));
    servaddr.sin_family = AF_INET;
    servaddr.sin_port   = htons((uint16_t)port);

    if (inet_pton(AF_INET, ip, &servaddr.sin_addr) <= 0) {
        close(sockfd);
        client_netbuf_on_error(ctx, "Invalid IPv4 address format.");
        return false;
    }

    if (connect(sockfd, (struct sockaddr *)&servaddr, sizeof(servaddr)) < 0) {
        close(sockfd);
        client_netbuf_on_error(ctx, "Connection refused or server unreachable.");
        return false;
    }

    ctx->sockfd              = sockfd;
    ctx->is_connected        = true;
    ctx->recv_thread_running = true;

    if (pthread_create(&ctx->recv_thread, NULL, net_receiver_thread, ctx) != 0) {
        ctx->is_connected        = false;
        ctx->recv_thread_running = false;
        close(sockfd);
        ctx->sockfd = -1;
        client_netbuf_on_error(ctx, "Failed to spawn network receiver thread.");
        return false;
    }

    return true;
#endif
}

void net_disconnect(ClientContext *ctx) {
    if (!ctx) return;

#if ENABLE_MOCK_SERVER
    ctx->is_connected = false;
    ctx->sockfd       = -1;
#else
    bool was_running = ctx->recv_thread_running;
    ctx->is_connected        = false;
    ctx->recv_thread_running = false;

    if (ctx->sockfd >= 0) {
        shutdown(ctx->sockfd, SHUT_RDWR);
        close(ctx->sockfd);
        ctx->sockfd = -1;
    }

    if (was_running) {
        pthread_join(ctx->recv_thread, NULL);
    }
#endif
}

/* =========================================================================
 * 2. C2S 封包發送輔助函式實作
 * ========================================================================= */
bool net_send_join_lobby(ClientContext *ctx, const char *nickname) {
    if (!ctx || !ctx->is_connected || !nickname) return false;

#if ENABLE_MOCK_SERVER
    strncpy(ctx->my_nickname, nickname, MAX_NICKNAME_LEN - 1);
    ctx->my_nickname[MAX_NICKNAME_LEN - 1] = '\0';
    client_netbuf_on_login_ok(ctx, 0);
    net_send_list_rooms(ctx);
    return true;
#else
    PktJoinLobby pkt;
    memset(&pkt, 0, sizeof(pkt));
    strncpy(pkt.nickname, nickname, MAX_NICKNAME_LEN - 1);

    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t len = proto_pack_join_lobby(payload, &pkt);
    return (proto_send_packet(ctx->sockfd, C2S_JOIN_LOBBY, payload, len) == 0);
#endif
}

bool net_send_create_room(ClientContext *ctx) {
    if (!ctx || !ctx->is_connected) return false;

#if ENABLE_MOCK_SERVER
    PktRoomUpdate upd;
    memset(&upd, 0, sizeof(upd));
    upd.room_id      = g_mock.room_id;
    upd.host_id      = ctx->my_player_id;
    upd.member_count = 1;
    upd.members[0].player_id = ctx->my_player_id;
    strncpy(upd.members[0].nickname, ctx->my_nickname, MAX_NICKNAME_LEN - 1);

    client_netbuf_on_room_update(ctx, &upd);
    return true;
#else
    return (proto_send_packet(ctx->sockfd, C2S_CREATE_ROOM, NULL, 0) == 0);
#endif
}

bool net_send_join_room(ClientContext *ctx, uint32_t room_id) {
    if (!ctx || !ctx->is_connected) return false;

#if ENABLE_MOCK_SERVER
    PktRoomUpdate upd;
    memset(&upd, 0, sizeof(upd));
    upd.room_id      = room_id;
    upd.host_id      = ctx->my_player_id;
    upd.member_count = 2;

    upd.members[0].player_id = ctx->my_player_id;
    strncpy(upd.members[0].nickname, ctx->my_nickname, MAX_NICKNAME_LEN - 1);

    upd.members[1].player_id = 1;
    strncpy(upd.members[1].nickname, "MockTeammate", MAX_NICKNAME_LEN - 1);

    client_netbuf_on_room_update(ctx, &upd);
    return true;
#else
    PktJoinRoom pkt;
    pkt.room_id = room_id;

    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t len = proto_pack_join_room(payload, &pkt);
    return (proto_send_packet(ctx->sockfd, C2S_JOIN_ROOM, payload, len) == 0);
#endif
}

bool net_send_list_rooms(ClientContext *ctx) {
    if (!ctx || !ctx->is_connected) return false;

#if ENABLE_MOCK_SERVER
    PktRoomList list;
    memset(&list, 0, sizeof(list));
    list.room_count = 2;

    list.rooms[0].room_id         = 1001;
    list.rooms[0].current_players = 1;
    list.rooms[0].max_players     = 10;
    list.rooms[0].is_playing      = 0;
    strncpy(list.rooms[0].host_name, "DemoHost_A", MAX_NICKNAME_LEN - 1);

    list.rooms[1].room_id         = 1002;
    list.rooms[1].current_players = 4;
    list.rooms[1].max_players     = 10;
    list.rooms[1].is_playing      = 1;
    strncpy(list.rooms[1].host_name, "SpeedRunner", MAX_NICKNAME_LEN - 1);

    client_netbuf_on_room_list(ctx, &list);
    return true;
#else
    return (proto_send_packet(ctx->sockfd, C2S_LIST_ROOMS, NULL, 0) == 0);
#endif
}

bool net_send_start_game(ClientContext *ctx) {
    if (!ctx || !ctx->is_connected) return false;

#if ENABLE_MOCK_SERVER
    PktLevelMenu menu;
    memcpy(menu.cleared_levels, g_mock.cleared, TOTAL_LEVELS);
    client_netbuf_on_level_menu(ctx, &menu);
    return true;
#else
    return (proto_send_packet(ctx->sockfd, C2S_START_GAME, NULL, 0) == 0);
#endif
}

bool net_send_select_level(ClientContext *ctx, uint8_t level_id) {
    if (!ctx || !ctx->is_connected) return false;

#if ENABLE_MOCK_SERVER
    mock_reset_level(level_id);
    client_netbuf_on_game_start(ctx, g_mock.level_id);
    return true;
#else
    PktSelectLevel pkt;
    pkt.level_id = level_id;

    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t len = proto_pack_select_level(payload, &pkt);
    return (proto_send_packet(ctx->sockfd, C2S_SELECT_LEVEL, payload, len) == 0);
#endif
}

bool net_send_input_state(ClientContext *ctx, const PktInputState *input) {
    if (!ctx || !ctx->is_connected || !input) return false;

#if ENABLE_MOCK_SERVER
    mock_step_physics_and_sync(ctx, input);
    return true;
#else
    uint8_t payload[PROTO_MAX_PAYLOAD_SIZE];
    uint32_t len = proto_pack_input_state(payload, input);
    return (proto_send_packet(ctx->sockfd, C2S_INPUT_STATE, payload, len) == 0);
#endif
}

bool net_send_exit_level(ClientContext *ctx) {
    if (!ctx || !ctx->is_connected) return false;

#if ENABLE_MOCK_SERVER
    PktLevelMenu menu;
    memcpy(menu.cleared_levels, g_mock.cleared, TOTAL_LEVELS);
    client_netbuf_on_level_menu(ctx, &menu);
    return true;
#else
    return (proto_send_packet(ctx->sockfd, C2S_EXIT_LEVEL, NULL, 0) == 0);
#endif
}

bool net_leave_room(ClientContext *ctx) {
    if (!ctx) return false;

#if ENABLE_MOCK_SERVER
    pthread_mutex_lock(&ctx->net_mutex);
    ctx->net_buf.my_player_id = 0;
    memset(&ctx->net_buf.room_info, 0, sizeof(ctx->net_buf.room_info));
    ctx->net_buf.pending_screen     = SCREEN_LOBBY;
    ctx->net_buf.has_pending_screen = true;
    pthread_mutex_unlock(&ctx->net_mutex);
    return ctx->is_connected;
#else
    if (!ctx->is_connected) return false;
    pthread_mutex_lock(&ctx->net_mutex);
    ctx->net_buf.my_player_id = 0;
    pthread_mutex_unlock(&ctx->net_mutex);
    return (proto_send_packet(ctx->sockfd, C2S_LEAVE_ROOM, NULL, 0) == 0);
#endif
}