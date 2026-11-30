/**
 * @file client_state.c
 * @brief Client 端全域狀態機、Mutex 雙緩衝區與視覺插值實作 (Step 1)
 */

#include "client_state.h"
#include <string.h>
#include <math.h>

/* =========================================================================
 * 初始化與銷毀
 * ========================================================================= */
void client_state_init(ClientContext *ctx) {
    if (!ctx) return;
    memset(ctx, 0, sizeof(ClientContext));

    ctx->sockfd = -1;
    ctx->is_connected = false;
    ctx->recv_thread_running = false;
    pthread_mutex_init(&ctx->net_mutex, NULL);

    ctx->current_screen = SCREEN_TITLE_LOGIN;
    strncpy(ctx->server_ip, "127.0.0.1", sizeof(ctx->server_ip) - 1);
    strncpy(ctx->server_port, "8888", sizeof(ctx->server_port) - 1);
    strncpy(ctx->my_nickname, "CatPlayer", sizeof(ctx->my_nickname) - 1);
    ctx->active_level_id = 1;
}

void client_state_destroy(ClientContext *ctx) {
    if (!ctx) return;
    pthread_mutex_destroy(&ctx->net_mutex);
}

void client_state_reset_ingame(ClientContext *ctx, uint8_t level_id) {
    if (!ctx) return;
    if (level_id < 1 || level_id > TOTAL_LEVELS) level_id = 1;

    ctx->active_level_id = level_id;
    memset(&ctx->current_snap, 0, sizeof(PktStateSync));
    memset(ctx->render_players, 0, sizeof(ctx->render_players));

    const LevelMapData *map = &GAME_LEVELS[level_id - 1];

    /* 依據目前房間成員名單預先初始化渲染角色位置與暱稱 */
    for (uint8_t i = 0; i < ctx->local_room_info.member_count; i++) {
        uint8_t pid = ctx->local_room_info.members[i].player_id;
        if (pid >= MAX_PLAYERS_PER_ROOM) continue;

        RenderPlayer *rp = &ctx->render_players[pid];
        rp->active    = true;
        rp->player_id = pid;
        strncpy(rp->nickname, ctx->local_room_info.members[i].nickname, MAX_NICKNAME_LEN - 1);

        float init_x  = (float)(map->spawn_x + i * map->spawn_spacing_x);
        float init_y  = (float)(map->spawn_y);
        rp->target_x  = init_x;
        rp->target_y  = init_y;
        rp->render_x  = init_x;
        rp->render_y  = init_y;
        rp->facing    = 1;
    }

    ctx->tab_wheel_open      = false;
    ctx->pending_chat_id     = 0;
    ctx->pending_ping_active = false;
}

/* =========================================================================
 * Main Thread 每幀同步網路緩衝區與更新視覺插值 (Lerp)
 * ========================================================================= */
void client_state_sync_from_net(ClientContext *ctx, float dt) {
    if (!ctx) return;

    /* 1. 極短時間鎖定 Mutex，將背景執行緒寫入的網路狀態取出到本地 */
    pthread_mutex_lock(&ctx->net_mutex);

    ctx->my_player_id = ctx->net_buf.my_player_id;
    memcpy(&ctx->local_room_list, &ctx->net_buf.room_list, sizeof(PktRoomList));
    memcpy(&ctx->local_room_info, &ctx->net_buf.room_info, sizeof(PktRoomUpdate));
    memcpy(ctx->local_cleared_levels, ctx->net_buf.cleared_levels, TOTAL_LEVELS);

    /* 處理畫面狀態機切換請求 */
    if (ctx->net_buf.has_pending_screen) {
        ClientScreenState next_scr = ctx->net_buf.pending_screen;
        ctx->net_buf.has_pending_screen = false;
        ctx->current_screen = next_scr;

        if (next_scr == SCREEN_IN_GAME) {
            client_state_reset_ingame(ctx, ctx->net_buf.current_level_id);
        }
    }

    /* 處理最新遊戲快照 */
    bool got_sync = ctx->net_buf.has_new_sync;
    if (got_sync) {
        memcpy(&ctx->current_snap, &ctx->net_buf.latest_sync, sizeof(PktStateSync));
        ctx->net_buf.has_new_sync = false;
    }

    /* 處理通關橫幅提示 */
    if (ctx->net_buf.show_clear_banner) {
        ctx->clear_banner_timer = LEVEL_CLEAR_BANNER_TIME;
        ctx->clear_time_ms      = ctx->net_buf.last_clear_time_ms;
        ctx->net_buf.show_clear_banner = false;
    }

    /* 處理錯誤或房間強制關閉彈窗 */
    if (ctx->net_buf.has_alert_popup) {
        ctx->popup_visible       = true;
        ctx->popup_kick_to_lobby = ctx->net_buf.is_force_closed;
        strncpy(ctx->popup_text, ctx->net_buf.alert_message, MAX_ERROR_MSG_LEN - 1);
        ctx->popup_text[MAX_ERROR_MSG_LEN - 1] = '\0';

        ctx->net_buf.has_alert_popup = false;
        ctx->net_buf.is_force_closed = false;
    }

    pthread_mutex_unlock(&ctx->net_mutex);

    /* 2. 在無鎖狀態下更新遊戲內插值座標與計時器 */
    if (ctx->clear_banner_timer > 0.0f) {
        ctx->clear_banner_timer -= dt;
        if (ctx->clear_banner_timer < 0.0f) ctx->clear_banner_timer = 0.0f;
    }

    if (ctx->current_screen != SCREEN_IN_GAME &&
        ctx->current_screen != SCREEN_WAITING_ROOM) return;

    /* 若本幀收到新快照，更新各玩家的目標座標與一次性氣泡/Ping事件 */
    if (got_sync) {
        bool seen[MAX_PLAYERS_PER_ROOM] = { false };

        for (uint8_t i = 0; i < ctx->current_snap.player_count; i++) {
            const PlayerNetState *ns = &ctx->current_snap.players[i];
            if (ns->player_id >= MAX_PLAYERS_PER_ROOM) continue;

            uint8_t pid = ns->player_id;
            seen[pid] = true;
            RenderPlayer *rp = &ctx->render_players[pid];

            if (!rp->active) {
                rp->active    = true;
                rp->player_id = pid;
                rp->render_x  = (float)ns->x;
                rp->render_y  = (float)ns->y;
            }

            rp->target_x    = (float)ns->x;
            rp->target_y    = (float)ns->y;
            rp->facing      = ns->facing;
            rp->state_flags = ns->state_flags;

            /* 同步暱稱 (從房間成員表查詢) */
            for (uint8_t m = 0; m < ctx->local_room_info.member_count; m++) {
                if (ctx->local_room_info.members[m].player_id == pid) {
                    strncpy(rp->nickname, ctx->local_room_info.members[m].nickname, MAX_NICKNAME_LEN - 1);
                    break;
                }
            }

            /* 若收到新的快捷短語 ID，重設頭頂氣泡計時器 */
            if (ns->active_chat_id > 0 && ns->active_chat_id <= QUICK_CHAT_COUNT) {
                rp->chat_id    = ns->active_chat_id;
                rp->chat_timer = CHAT_DISPLAY_DURATION;
            }

            /* 若收到新的滑鼠 Ping，重設波紋特效計時器 */
            if (ns->has_active_ping) {
                rp->ping_visible = true;
                rp->ping_x       = (float)ns->active_ping_x;
                rp->ping_y       = (float)ns->active_ping_y;
                rp->ping_timer   = PING_DISPLAY_DURATION;
            }
        }

        for (int pid = 0; pid < MAX_PLAYERS_PER_ROOM; pid++) {
            if (!seen[pid]) ctx->render_players[pid].active = false;
        }
    }

    /* 執行 60 FPS 線性插值 (Lerp) 與特效倒數 */
    float lerp_alpha = dt * 25.0f;
    if (lerp_alpha > 1.0f) lerp_alpha = 1.0f;

    for (int pid = 0; pid < MAX_PLAYERS_PER_ROOM; pid++) {
        RenderPlayer *rp = &ctx->render_players[pid];
        if (!rp->active) continue;

        float dx = rp->target_x - rp->render_x;
        float dy = rp->target_y - rp->render_y;

        /* 若距離過大 (> 200px，例如開局傳送或關卡重置)，直接瞬移不作插值 */
        if (fabsf(dx) > 200.0f || fabsf(dy) > 200.0f) {
            rp->render_x = rp->target_x;
            rp->render_y = rp->target_y;
        } else {
            rp->render_x += dx * lerp_alpha;
            rp->render_y += dy * lerp_alpha;
        }

        if (rp->chat_timer > 0.0f) {
            rp->chat_timer -= dt;
            if (rp->chat_timer <= 0.0f) {
                rp->chat_timer = 0.0f;
                rp->chat_id    = 0;
            }
        }

        if (rp->ping_timer > 0.0f) {
            rp->ping_timer -= dt;
            if (rp->ping_timer <= 0.0f) {
                rp->ping_timer   = 0.0f;
                rp->ping_visible = false;
            }
        }
    }
}

/* =========================================================================
 * Receiver Thread 專用：執行緒安全寫入介面
 * ========================================================================= */
void client_netbuf_on_login_ok(ClientContext *ctx, uint8_t player_id) {
    pthread_mutex_lock(&ctx->net_mutex);
    ctx->net_buf.logged_in          = true;
    ctx->net_buf.my_player_id       = player_id;
    ctx->net_buf.pending_screen     = SCREEN_LOBBY;
    ctx->net_buf.has_pending_screen = true;
    pthread_mutex_unlock(&ctx->net_mutex);
}

void client_netbuf_on_error(ClientContext *ctx, const char *msg) {
    pthread_mutex_lock(&ctx->net_mutex);
    ctx->net_buf.has_alert_popup = true;
    ctx->net_buf.is_force_closed = false;
    strncpy(ctx->net_buf.alert_message, msg ? msg : "Unknown Error", MAX_ERROR_MSG_LEN - 1);
    ctx->net_buf.alert_message[MAX_ERROR_MSG_LEN - 1] = '\0';
    pthread_mutex_unlock(&ctx->net_mutex);
}

void client_netbuf_on_room_list(ClientContext *ctx, const PktRoomList *list) {
    pthread_mutex_lock(&ctx->net_mutex);
    memcpy(&ctx->net_buf.room_list, list, sizeof(PktRoomList));
    pthread_mutex_unlock(&ctx->net_mutex);
}

void client_netbuf_on_room_update(ClientContext *ctx, const PktRoomUpdate *update) {
    pthread_mutex_lock(&ctx->net_mutex);
    memcpy(&ctx->net_buf.room_info, update, sizeof(PktRoomUpdate));
    ctx->net_buf.my_player_id = 0;
    for (uint8_t i = 0; i < update->member_count && i < MAX_PLAYERS_PER_ROOM; i++) {
        if (strncmp(update->members[i].nickname, ctx->my_nickname, MAX_NICKNAME_LEN) == 0) {
            ctx->net_buf.my_player_id = update->members[i].player_id;
            break;
        }
    }
    /* 若目前還在純大廳畫面，收到房間更新代表成功創建或加入房間，切換至等待室 */
    if (ctx->current_screen == SCREEN_LOBBY) {
        ctx->net_buf.pending_screen     = SCREEN_WAITING_ROOM;
        ctx->net_buf.has_pending_screen = true;
    }
    pthread_mutex_unlock(&ctx->net_mutex);
}

void client_netbuf_on_level_menu(ClientContext *ctx, const PktLevelMenu *menu) {
    pthread_mutex_lock(&ctx->net_mutex);
    memcpy(ctx->net_buf.cleared_levels, menu->cleared_levels, TOTAL_LEVELS);
    ctx->net_buf.pending_screen     = SCREEN_LEVEL_SELECT;
    ctx->net_buf.has_pending_screen = true;
    pthread_mutex_unlock(&ctx->net_mutex);
}

void client_netbuf_on_game_start(ClientContext *ctx, uint8_t level_id) {
    pthread_mutex_lock(&ctx->net_mutex);
    ctx->net_buf.current_level_id   = level_id;
    ctx->net_buf.pending_screen     = SCREEN_IN_GAME;
    ctx->net_buf.has_pending_screen = true;
    pthread_mutex_unlock(&ctx->net_mutex);
}

void client_netbuf_on_state_sync(ClientContext *ctx, const PktStateSync *sync) {
    pthread_mutex_lock(&ctx->net_mutex);
    memcpy(&ctx->net_buf.latest_sync, sync, sizeof(PktStateSync));
    ctx->net_buf.has_new_sync = true;
    pthread_mutex_unlock(&ctx->net_mutex);
}

void client_netbuf_on_level_clear(ClientContext *ctx, uint8_t level_id, uint32_t clear_time_ms) {
    pthread_mutex_lock(&ctx->net_mutex);
    if (level_id >= 1 && level_id <= TOTAL_LEVELS) {
        ctx->net_buf.cleared_levels[level_id - 1] = 1;
    }
    ctx->net_buf.last_clear_time_ms = clear_time_ms;
    ctx->net_buf.show_clear_banner  = true;
    pthread_mutex_unlock(&ctx->net_mutex);
}

void client_netbuf_on_force_closed(ClientContext *ctx, const char *reason) {
    pthread_mutex_lock(&ctx->net_mutex);
    ctx->net_buf.my_player_id = 0;
    memset(&ctx->net_buf.room_info, 0, sizeof(PktRoomUpdate));
    memset(ctx->net_buf.cleared_levels, 0, TOTAL_LEVELS);
    ctx->net_buf.pending_screen     = SCREEN_LOBBY;
    ctx->net_buf.has_pending_screen = true;
    ctx->net_buf.has_alert_popup    = true;
    ctx->net_buf.is_force_closed    = true;
    strncpy(ctx->net_buf.alert_message,
            reason ? reason : "A player disconnected. Room closed.",
            MAX_ERROR_MSG_LEN - 1);
    ctx->net_buf.alert_message[MAX_ERROR_MSG_LEN - 1] = '\0';
    pthread_mutex_unlock(&ctx->net_mutex);
}