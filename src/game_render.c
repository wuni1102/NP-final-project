/**
 * @file game_render.c
 * @brief Client 端遊戲內輸入採集、Tab 短語輪盤、Mouse Ping 與 60 FPS 2D 渲染實作 (Step 4)
 */

#include "game_render.h"
#include "client_net.h"
#include "maps.h"

#include "raylib.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

/* =========================================================================
 * 內部渲染與輪盤互動狀態 (僅供 Main Thread 使用)
 * ========================================================================= */
typedef struct {
    bool    wheel_open;
    int     wheel_hovered_id;     /* 目前游標懸停的選項 (1~6，0 表示無) */
    uint8_t pending_chat_id;
    bool    pending_ping_active;
    int16_t pending_ping_x;
    int16_t pending_ping_y;
    float   anim_time;
} InGameLocalState;

static InGameLocalState g_game = { 0 };

/* 關卡內暖色系配色 */
static const Color COL_GAME_BG      = { 255, 250, 238, 255 };
static const Color COL_PLAT_FILL    = { 235, 178, 92,  255 };
static const Color COL_PLAT_BORDER  = { 155, 102, 42,  255 };
static const Color COL_TEXT_INK     = { 65,  52,  42,  255 };

void game_render_init(void) {
    memset(&g_game, 0, sizeof(g_game));
}

void game_render_draw_cat_body(float x, float y, int8_t facing, Color body_col) {
    float w = (float)PLAYER_WIDTH;
    float h = (float)PLAYER_HEIGHT;
    const float ear_h = 9.0f;

    DrawTriangle(
        (Vector2){ x + 2.0f,  y + 4.0f },
        (Vector2){ x + 11.0f, y + 4.0f },
        (Vector2){ x + 5.0f,  y - ear_h },
        body_col
    );
    DrawTriangle(
        (Vector2){ x + w - 11.0f, y + 4.0f },
        (Vector2){ x + w - 2.0f,  y + 4.0f },
        (Vector2){ x + w - 5.0f,  y - ear_h },
        body_col
    );

    Rectangle body = { x, y, w, h };
    DrawRectangleRounded(body, 0.25f, 6, body_col);
    DrawRectangleRoundedLinesEx(body, 0.25f, 6, 2.0f, COL_TEXT_INK);

    float eye_offset = (facing >= 0) ? 4.0f : -4.0f;
    float eye_y = y + h * 0.38f;
    DrawCircle((int)(x + w * 0.35f + eye_offset), (int)eye_y, 2.5f, COL_TEXT_INK);
    DrawCircle((int)(x + w * 0.65f + eye_offset), (int)eye_y, 2.5f, COL_TEXT_INK);
}

/* =========================================================================
 * 1. 輸入採集與本機預測過濾 (update_ingame_input)
 * ========================================================================= */
void update_ingame_input(ClientContext *ctx) {
    if (!ctx) return;

    g_game.anim_time += GetFrameTime();

    /* 若全域彈窗開啟中，暫停採集遊戲操作並送出空輸入 */
    if (ctx->popup_visible) {
        g_game.wheel_open = false;
        PktInputState empty_in;
        memset(&empty_in, 0, sizeof(empty_in));
        net_send_input_state(ctx, &empty_in);
        return;
    }

    /* ESC：開啟關卡退出選單，不立即離開關卡 */
    if (IsKeyPressed(KEY_ESCAPE)) {
        ctx->popup_visible = true;
        ctx->exit_menu_mode = EXIT_MENU_GAME;
        ctx->exit_menu_escape_held = true;
        strncpy(ctx->popup_text, "Exit the match?", MAX_ERROR_MSG_LEN - 1);
        ctx->popup_text[MAX_ERROR_MSG_LEN - 1] = '\0';
        return;
    }

    /* Tab 快捷短語輪盤：按住開啟，放開時若游標停在某選項上則自動選取 */
    bool tab_down = IsKeyDown(KEY_TAB);
    if (g_game.wheel_open && !tab_down && g_game.wheel_hovered_id >= 1 && g_game.wheel_hovered_id <= 6) {
        g_game.pending_chat_id = (uint8_t)g_game.wheel_hovered_id;
    }
    g_game.wheel_open = tab_down;
    if (!g_game.wheel_open) {
        g_game.wheel_hovered_id = 0;
    }

    /* 數字鍵 1~6 快速觸發 */
    for (int k = 1; k <= 6; k++) {
        if (IsKeyPressed(KEY_ONE + (k - 1)) || IsKeyPressed(KEY_KP_1 + (k - 1))) {
            g_game.pending_chat_id = (uint8_t)k;
            g_game.wheel_open = false;
        }
    }

    /* 滑鼠右鍵 Mouse Ping (記錄世界座標並標記本幀一次性觸發) */
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        Vector2 mpos = GetMousePosition();
        if (mpos.x >= 0 && mpos.x <= WORLD_WIDTH && mpos.y >= 0 && mpos.y <= WORLD_HEIGHT) {
            g_game.pending_ping_active = true;
            g_game.pending_ping_x      = (int16_t)mpos.x;
            g_game.pending_ping_y      = (int16_t)mpos.y;
        }
    }

    /* 採集移動與跳躍按鍵遮罩 */
    uint8_t key_mask = 0;
    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT))  key_mask |= INPUT_KEY_LEFT;
    if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) key_mask |= INPUT_KEY_RIGHT;
    if (IsKeyDown(KEY_W) || IsKeyDown(KEY_SPACE) || IsKeyDown(KEY_UP)) {
        key_mask |= INPUT_KEY_JUMP;
    }
    if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN))  key_mask |= INPUT_KEY_DOWN;

    /* Client-Side Stateful 過濾：被踩壓扁或鬼魂凍結時強制清除跳躍 bit */
    if (ctx->my_player_id < MAX_PLAYERS_PER_ROOM) {
        RenderPlayer *me = &ctx->render_players[ctx->my_player_id];
        if (me->active && ((me->state_flags & PSTATE_SQUASHED) || (me->state_flags & PSTATE_FROZEN))) {
            key_mask &= (uint8_t)(~INPUT_KEY_JUMP);
        }

        /* 本地端立即顯示自己發出的快捷短語氣泡 (避免等待 Server 回傳造成無反應) */
        if (g_game.pending_chat_id >= 1 && g_game.pending_chat_id <= QUICK_CHAT_COUNT) {
            me->chat_id    = g_game.pending_chat_id;
            me->chat_timer = CHAT_DISPLAY_DURATION;
        }
    }

    /* 打包並發送 C2S_INPUT_STATE (0x0107) */
    PktInputState pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.key_mask      = key_mask;
    pkt.quick_chat_id = g_game.pending_chat_id;
    pkt.ping_active   = g_game.pending_ping_active ? 1 : 0;
    pkt.ping_x        = g_game.pending_ping_x;
    pkt.ping_y        = g_game.pending_ping_y;

    net_send_input_state(ctx, &pkt);

    /* 一次性事件送出後立即歸零，避免下一幀重複廣播 */
    g_game.pending_chat_id     = 0;
    g_game.pending_ping_active = false;
}

/* =========================================================================
 * 內部繪圖輔助：繪製 8 種動態機關 (對應 maps.h -> MechanismType)
 * ========================================================================= */
static void draw_mechanism(const MechanismNetState *m, uint8_t player_count) {
    float mw = (m->w > 0) ? (float)m->w : 0.0f;
    float mh = (m->h > 0) ? (float)m->h : 0.0f;

    switch (m->mech_type) {
        case MECH_COUNT_PLATFORM: {
            /* 1. 計數升降平台：顯示尚需站上去的玩家數量 */
            Rectangle box = { (float)m->x, (float)m->y, mw > 0 ? mw : 140.0f, mh > 0 ? mh : 24.0f };
            bool done = (m->value <= 0);
            DrawRectangleRounded(box, 0.2f, 6, done ? (Color){ 110, 210, 120, 255 } : (Color){ 245, 115, 95, 255 });
            DrawRectangleRoundedLinesEx(box, 0.2f, 6, 2.5f, COL_TEXT_INK);

            char num_txt[16];
            snprintf(num_txt, sizeof(num_txt), "%d", m->value > 0 ? m->value : 0);
            int tw = MeasureText(num_txt, 18);
            DrawText(num_txt, (int)(box.x + (box.width - tw) * 0.5f), (int)(box.y + 3), 18, WHITE);
            break;
        }
        case MECH_MOVING_PLATFORM: {
            /* 2. 移動平台 */
            Rectangle plat = { (float)m->x, (float)m->y, mw > 0 ? mw : 120.0f, mh > 0 ? mh : 20.0f };
            DrawRectangleRounded(plat, 0.3f, 6, (Color){ 95, 175, 230, 255 });
            DrawRectangleRoundedLinesEx(plat, 0.3f, 6, 2.0f, (Color){ 45, 105, 155, 255 });

            if (m->required_players > 0) {
                uint8_t required = m->required_players;
                if (required == MECH_REQUIRE_ALL_PLAYERS) required = player_count > 0 ? player_count : 1;
                int remaining = (int)required - (int)m->active_players;
                if (remaining < 0) remaining = 0;

                char need_txt[16];
                snprintf(need_txt, sizeof(need_txt), "%d", remaining);
                int tw = MeasureText(need_txt, 18);
                DrawText(need_txt,
                         (int)(plat.x + (plat.width - tw) * 0.5f),
                         (int)(plat.y + (plat.height - 18.0f) * 0.5f),
                         18, WHITE);
            }
            break;
        }
        case MECH_SWEEPING_BAR: {
            /* 3. 掃蕩桿 */
            Rectangle bar = { (float)m->x, (float)m->y, mw > 0 ? mw : 24.0f, mh > 0 ? mh : 40.0f };
            DrawRectangleRec(bar, (Color){ 225, 65, 65, 255 });
            DrawRectangleLinesEx(bar, 2.0f, COL_TEXT_INK);
            break;
        }
        case MECH_SYNC_BUTTON: {
            /* 4. 時間同步按鈕 (value < 0 表示已踩下綠燈，value >= 0 為紅燈倒數) */
            bool pressed = (m->value < 0);
            float bw = mw > 0 ? mw : 32.0f;
            float bh = mh > 0 ? mh : 16.0f;
            DrawRectangle(m->x - 2, m->y + 8, (int)(bw + 4), 8, (Color){ 110, 110, 115, 255 });
            DrawRectangle(
                m->x + 2,
                pressed ? (m->y + 4) : (m->y - 2),
                (int)(bw - 4),
                pressed ? (int)(bh * 0.25f) : (int)(bh * 0.625f),
                pressed ? (Color){ 60, 205, 95, 255 } : (Color){ 235, 70, 70, 255 }
            );

            /* 按鈕上方動態倒數小視窗 */
            int rem_ms = (m->value >= 0) ? (int)m->value : ((-m->value) - 1);
            if (rem_ms < 0) rem_ms = 0;
            float rem_sec = (float)rem_ms / 1000.0f;

            bool has_status = (m->active_players == 1 || m->active_players == 2);
            float box_w = 68.0f;
            float box_h = has_status ? 38.0f : 24.0f;
            float box_x = (float)m->x + bw * 0.5f - box_w * 0.5f;
            float box_y = (float)m->y - box_h - 8.0f;

            Color border_col = pressed ? (Color){ 46, 175, 85, 255 } : COL_TEXT_INK;
            Color time_col   = pressed ? (Color){ 35, 145, 70, 255 } : COL_TEXT_INK;
            if (m->active_players == 1) {
                border_col = (Color){ 46, 175, 85, 255 };
                time_col   = (Color){ 35, 145, 70, 255 };
            } else if (m->active_players == 2) {
                border_col = (Color){ 220, 55, 55, 255 };
                time_col   = (Color){ 220, 55, 55, 255 };
            }

            Rectangle win = { box_x, box_y, box_w, box_h };
            DrawRectangleRounded(win, 0.25f, 6, (Color){ 255, 255, 255, 240 });
            DrawRectangleRoundedLinesEx(win, 0.25f, 6, 2.0f, border_col);

            char sec_txt[16];
            snprintf(sec_txt, sizeof(sec_txt), "%.2fs", rem_sec);
            int stw = MeasureText(sec_txt, 14);
            DrawText(sec_txt, (int)(box_x + (box_w - stw) * 0.5f), (int)(box_y + 4), 14, time_col);

            if (m->active_players == 1) {
                const char *ok_txt = "OK";
                int otw = MeasureText(ok_txt, 13);
                DrawText(ok_txt, (int)(box_x + (box_w - otw) * 0.5f), (int)(box_y + 20), 13, (Color){ 46, 175, 85, 255 });
            } else if (m->active_players == 2) {
                const char *fail_txt = "FAIL";
                int ftw = MeasureText(fail_txt, 13);
                DrawText(fail_txt, (int)(box_x + (box_w - ftw) * 0.5f), (int)(box_y + 20), 13, (Color){ 220, 55, 55, 255 });
            }
            break;
        }
        case MECH_GHOST: {
            /* 5. 視線鬼魂 (低 8 bits = 朝向 0:上 1:下 2:左 3:右，bit 8 = 是否凍結) */
            int dir     = (m->value & 0xFF);
            bool frozen = (((m->value >> 8) & 1) != 0);
            float gw = mw > 0 ? mw : 40.0f;
            float gh = mh > 0 ? mh : 44.0f;
            float cx = (float)m->x + gw * 0.5f;
            float cy = (float)m->y + gh * 0.4545f;
            float radius = gh * 0.4545f;

            Color body = frozen ? (Color){ 165, 215, 245, 210 } : (Color){ 245, 245, 255, 235 };
            DrawCircle((int)cx, (int)cy, radius, body);
            DrawRectangle((int)(cx - gw * 0.5f), (int)cy, (int)gw, (int)(gh * 0.4091f), body);
            DrawCircleLines((int)cx, (int)cy, radius, (Color){ 120, 130, 160, 255 });

            /* 鬼魂眼睛 */
            DrawCircle((int)(cx - gw * 0.175f), (int)(cy - gh * 0.0909f), 3.0f, COL_TEXT_INK);
            DrawCircle((int)(cx + gw * 0.175f), (int)(cy - gh * 0.0909f), 3.0f, COL_TEXT_INK);

            /* 頭頂視線方向箭頭提示 */
            const char *arrow = (dir == 0) ? "^" : (dir == 1) ? "v" : (dir == 2) ? "<-" : "->";
            DrawText(arrow, (int)(cx - 8), (int)(cy - 42), 18, frozen ? BLUE : RED);
            if (frozen) {
                DrawRectangleLines((int)((float)m->x - 4), (int)((float)m->y - 4), (int)(gw + 8), (int)(gh + 8), (Color){ 80, 185, 255, 255 });
            }
            break;
        }
        case MECH_GOAL_PIPE: {
            /* 6. 鬼魂目標綠色水管 */
            float pw = mw > 0 ? mw : 48.0f;
            float ph = mh > 0 ? mh : 56.0f;
            Rectangle tube = { (float)m->x + pw * 0.083f, (float)m->y + ph * 0.214f, pw * 0.833f, ph * 0.786f };
            Rectangle rim  = { (float)m->x, (float)m->y, pw, ph * 0.25f };
            DrawRectangleRec(tube, (Color){ 55, 185, 85, 255 });
            DrawRectangleLinesEx(tube, 2.0f, (Color){ 28, 110, 45, 255 });
            DrawRectangleRec(rim, (Color){ 75, 210, 105, 255 });
            DrawRectangleLinesEx(rim, 2.0f, (Color){ 28, 110, 45, 255 });
            break;
        }
        case MECH_FAN: {
            /* 7. 吹風電風扇與氣流粒子 */
            float fw = mw > 0 ? mw : 48.0f;
            float fh = mh > 0 ? mh : 64.0f;
            Rectangle fan = { (float)m->x, (float)m->y, fw, fh };
            DrawRectangleRec(fan, (Color){ 95, 110, 125, 255 });
            DrawRectangleLinesEx(fan, 2.0f, COL_TEXT_INK);

            /* 吹拂氣流線條動畫 (value < 0 向左吹，否則向右吹) */
            float dir_sign = (m->value < 0) ? -1.0f : 1.0f;
            float range = 180.0f;
            for (int p = 0; p < 4; p++) {
                float phase = fmodf(g_game.anim_time * 160.0f + p * (range / 4.0f), range);
                float px = (dir_sign < 0) ? ((float)m->x - phase) : ((float)m->x + fw + phase);
                float py = (float)m->y + fh * 0.1875f + p * fh * 0.203125f;
                DrawLineEx((Vector2){ px, py }, (Vector2){ px + dir_sign * 16.0f, py }, 2.0f, (Color){ 130, 215, 255, 200 });
            }
            break;
        }
        case MECH_SPRING: {
            /* 8. 彈簧床 */
            Rectangle pad = { (float)m->x, (float)m->y, mw > 0 ? mw : 36.0f, mh > 0 ? mh : 24.0f };
            DrawRectangleRec(pad, (Color){ 245, 155, 45, 255 });
            DrawRectangleLinesEx(pad, 2.0f, COL_TEXT_INK);
            break;
        }
        default:
            break;
    }
}

/* =========================================================================
 * 內部繪圖輔助：繪製鑰匙與終點大門 (讀取 ctx->current_snap)
 * ========================================================================= */
static void draw_key_and_door(const LevelMapData *map, const ClientContext *ctx) {
    const PktStateSync *snap = &ctx->current_snap;

    /* 1. 終點大門 */
    Rectangle door = { (float)map->door_x, (float)map->door_y, (float)DOOR_WIDTH, (float)DOOR_HEIGHT };
    if (snap->door_open) {
        DrawRectangleRounded(door, 0.15f, 6, (Color){ 65, 55, 50, 255 });
        DrawRectangleRoundedLinesEx(door, 0.15f, 6, 3.0f, (Color){ 245, 195, 45, 255 });
        DrawText("OPEN", (int)(door.x + 5), (int)(door.y - 20), 14, (Color){ 46, 155, 85, 255 });
    } else {
        DrawRectangleRounded(door, 0.15f, 6, (Color){ 195, 135, 75, 255 });
        DrawRectangleRoundedLinesEx(door, 0.15f, 6, 3.0f, COL_TEXT_INK);
        DrawCircle((int)(door.x + door.width * 0.5f), (int)(door.y + door.height * 0.52f), 5.0f, COL_TEXT_INK);
    }

    /* 2. 鑰匙 (座標 < -50 表示本關無鑰匙) */
    int16_t kx_val = (snap->server_tick > 0) ? snap->key_x : map->key_x;
    int16_t ky_val = (snap->server_tick > 0) ? snap->key_y : map->key_y;

    if (kx_val > -50) {
        float kx = (float)kx_val;
        float ky = (float)ky_val;
        Color gold = { 255, 205, 35, 255 };
        DrawCircle((int)(kx + 8), (int)(ky + 8), 7.0f, gold);
        DrawCircle((int)(kx + 8), (int)(ky + 8), 3.0f, COL_GAME_BG);
        DrawRectangle((int)(kx + 13), (int)(ky + 6), 12, 4, gold);
        DrawRectangle((int)(kx + 20), (int)(ky + 10), 3, 4, gold);
        DrawRectangle((int)(kx + 24), (int)(ky + 10), 3, 4, gold);
    }
}

/* =========================================================================
 * 內部繪圖輔助：繪製單一玩家貓咪、氣泡與 Ping 波紋
 * ========================================================================= */
static void draw_player_ping(const RenderPlayer *rp, Color body_col) {
    if (rp->ping_timer <= 0.0f) return;
    float progress = 1.0f - (rp->ping_timer / PING_DISPLAY_DURATION);
    if (progress < 0.0f) progress = 0.0f;
    if (progress > 1.0f) progress = 1.0f;
    float radius   = 12.0f + progress * 46.0f;
    uint8_t alpha  = (uint8_t)((1.0f - progress) * 230.0f);
    Color ring_col = { body_col.r, body_col.g, body_col.b, alpha };

    DrawCircleLines((int)rp->ping_x, (int)rp->ping_y, radius, ring_col);
    DrawCircleLines((int)rp->ping_x, (int)rp->ping_y, radius * 0.65f, ring_col);
    DrawCircle((int)rp->ping_x, (int)rp->ping_y, 5.0f, ring_col);
}

static void draw_player_cat(const ClientContext *ctx, int idx) {
    const RenderPlayer *rp = &ctx->render_players[idx];
    if (!rp->active) return;
    if ((rp->state_flags & PSTATE_IN_DOOR) != 0) return;

    Color body_col = PLAYER_CAT_COLORS[idx % MAX_PLAYERS_PER_ROOM];
    bool frozen    = ((rp->state_flags & PSTATE_FROZEN) != 0);

    float x = rp->render_x;
    float y = rp->render_y;
    float w = (float)PLAYER_WIDTH;
    float h = (float)PLAYER_HEIGHT;
    float ear_h = 9.0f;
    game_render_draw_cat_body(x, y, rp->facing, body_col);

    /* 鬼魂凍結冰霜外框 */
    if (frozen) {
        DrawRectangleLinesEx((Rectangle){ x - 3, y - 3, w + 6, h + 6 }, 2.5f, (Color){ 70, 185, 255, 255 });
    }

    /* 頭頂暱稱標籤 */
    const char *nick = "Cat";
    for (int m = 0; m < ctx->local_room_info.member_count; m++) {
        if (ctx->local_room_info.members[m].player_id == idx) {
            nick = ctx->local_room_info.members[m].nickname;
            break;
        }
    }
    int nw = MeasureText(nick, 14);
    DrawText(nick, (int)(x + (w - nw) * 0.5f), (int)(y - ear_h - 18.0f), 14, COL_TEXT_INK);

    /* 頭頂快捷短語氣泡 (對應 RenderPlayer.chat_id) */
    if (rp->chat_timer > 0.0f && rp->chat_id >= 1 && rp->chat_id <= 6) {
        const char *msg = QUICK_CHAT_TEXTS[rp->chat_id];
        int bw = MeasureText(msg, 16) + 18;
        int bh = 28;
        float bx = x + w * 0.5f - bw * 0.5f;
        float by = y - ear_h - 52.0f;

        DrawRectangleRounded((Rectangle){ bx, by, (float)bw, (float)bh }, 0.35f, 6, WHITE);
        DrawRectangleRoundedLinesEx((Rectangle){ bx, by, (float)bw, (float)bh }, 0.35f, 6, 2.0f, body_col);
        DrawText(msg, (int)(bx + 9), (int)(by + 6), 16, COL_TEXT_INK);
    }

    /* Mouse Ping 擴散波紋特效 */
    draw_player_ping(rp, body_col);
}

/* =========================================================================
 * 內部繪圖輔助：關卡 5 (Unison Move) 操作比例 HUD
 * ========================================================================= */
static void draw_level5_input_hud(const ClientContext *ctx) {
    const PktStateSync *snap = &ctx->current_snap;
    int total = (int)snap->player_count;
    if (total <= 0) {
        total = (ctx->local_room_info.member_count > 0) ? (int)ctx->local_room_info.member_count : 1;
    }

    int cnt_w = 0, cnt_a = 0, cnt_s = 0, cnt_d = 0;
    for (int i = 0; i < (int)snap->player_count && i < MAX_PLAYERS_PER_ROOM; i++) {
        uint8_t mask = snap->players[i].input_mask;
        if (mask & INPUT_KEY_JUMP)  cnt_w++;
        if (mask & INPUT_KEY_LEFT)  cnt_a++;
        if (mask & INPUT_KEY_DOWN)  cnt_s++;
        if (mask & INPUT_KEY_RIGHT) cnt_d++;
    }

    const char *status_txt = "NO INPUT";
    Color status_col = { 120, 110, 100, 255 };
    if (cnt_a > 0 || cnt_d > 0) {
        if ((cnt_a == total && cnt_d == 0) || (cnt_d == total && cnt_a == 0)) {
            status_txt = "UNISON MOVE!";
            status_col = (Color){ 46, 155, 85, 255 };
        } else {
            status_txt = "MISMATCH";
            status_col = (Color){ 220, 75, 55, 255 };
        }
    }

    Rectangle panel = { 16.0f, 48.0f, 236.0f, 134.0f };
    DrawRectangleRounded(panel, 0.1f, 6, (Color){ 255, 255, 255, 230 });
    DrawRectangleRoundedLinesEx(panel, 0.1f, 6, 2.0f, status_col);

    DrawText(status_txt, (int)(panel.x + 12), (int)(panel.y + 8), 16, status_col);

    const char *keys[4] = { "W", "A", "S", "D" };
    int counts[4] = { cnt_w, cnt_a, cnt_s, cnt_d };
    Color bar_cols[4] = {
        { 95, 175, 230, 255 },
        { 242, 128, 48, 255 },
        { 155, 135, 210, 255 },
        { 242, 128, 48, 255 }
    };

    for (int r = 0; r < 4; r++) {
        float row_y = panel.y + 34.0f + r * 24.0f;
        DrawText(keys[r], (int)(panel.x + 14), (int)row_y, 16, COL_TEXT_INK);

        float bar_x = panel.x + 38.0f;
        float bar_w = 136.0f;
        float bar_h = 14.0f;
        DrawRectangleRounded((Rectangle){ bar_x, row_y + 1.0f, bar_w, bar_h }, 0.35f, 4, (Color){ 230, 224, 214, 255 });

        float ratio = (total > 0) ? ((float)counts[r] / (float)total) : 0.0f;
        if (ratio > 1.0f) ratio = 1.0f;
        if (ratio > 0.0f) {
            DrawRectangleRounded((Rectangle){ bar_x, row_y + 1.0f, bar_w * ratio, bar_h }, 0.35f, 4, bar_cols[r]);
        }

        char ratio_txt[16];
        snprintf(ratio_txt, sizeof(ratio_txt), "%d/%d", counts[r], total);
        DrawText(ratio_txt, (int)(bar_x + bar_w + 10.0f), (int)row_y, 15, COL_TEXT_INK);
    }
}

static void draw_level2_timing_hud(const ClientContext *ctx, const LevelMapData *map) {
    const PktStateSync *snap = &ctx->current_snap;
    int player_count = (snap->player_count > 0)
                     ? (int)snap->player_count
                     : (ctx->local_room_info.member_count > 0
                        ? (int)ctx->local_room_info.member_count
                        : 1);
    int32_t sum_ms = 0;
    int button_count = 0;
    bool round_success = true;
    bool round_failed = false;

    if (snap->mechanism_count > 0) {
        for (int i = 0; i < snap->mechanism_count && i < MAX_MECHANISMS; i++) {
            const MechanismNetState *m = &snap->mechanisms[i];
            if (m->mech_type != MECH_SYNC_BUTTON) continue;
            sum_ms += (m->value >= 0) ? (int32_t)m->value : -(int32_t)m->value - 1;
            button_count++;
            if (m->active_players != 1) round_success = false;
            if (m->active_players == 2) round_failed = true;
        }
    } else {
        round_success = false;
        for (int i = 0; i < map->mechanism_count && i < MAX_INIT_MECHANISMS; i++) {
            if (map->mechanisms[i].mech_type != MECH_SYNC_BUTTON) continue;
            if (button_count >= player_count) break;
            sum_ms += LEVEL2_COUNTDOWN_MS;
            button_count++;
        }
    }

    if (button_count == 0) return;

    float sum_seconds = (float)sum_ms / 1000.0f;
    float max_seconds = (float)player_count * 0.5f;
    char timing_text[64];
    snprintf(timing_text, sizeof(timing_text), "0.00 < %.2f < %.2f",
             sum_seconds, max_seconds);

    int text_width = MeasureText(timing_text, 18);
    Rectangle panel = {
        (WORLD_WIDTH - text_width - 28.0f) * 0.5f,
        43.0f,
        (float)(text_width + 28),
        32.0f
    };
    Color text_color = round_success
                     ? (Color){ 125, 235, 155, 255 }
                     : round_failed
                       ? (Color){ 255, 135, 125, 255 }
                       : (Color){ 255, 235, 205, 255 };
    DrawRectangleRounded(panel, 0.35f, 6, (Color){ 65, 52, 42, 225 });
    DrawRectangleRoundedLinesEx(panel, 0.35f, 6, 1.5f, text_color);
    DrawText(timing_text, (int)(panel.x + 14.0f), (int)(panel.y + 7.0f),
             18, text_color);
}

/* =========================================================================
 * 內部繪圖輔助：Tab 六方位快捷短語輪盤
 * ========================================================================= */
static void draw_quick_chat_wheel(void) {
    if (!g_game.wheel_open) return;

    float cx = WORLD_WIDTH * 0.5f;
    float cy = WORLD_HEIGHT * 0.5f;
    float r_outer = 195.0f;
    float r_inner = 55.0f;

    DrawCircle((int)cx, (int)cy, r_outer + 8.0f, (Color){ 40, 35, 30, 175 });
    DrawCircleLines((int)cx, (int)cy, r_outer + 8.0f, WHITE);

    Vector2 mpos = GetMousePosition();
    float dx = mpos.x - cx;
    float dy = mpos.y - cy;
    float dist = sqrtf(dx * dx + dy * dy);

    int hovered_sector = -1;
    if (dist >= r_inner && dist <= r_outer + 30.0f) {
        float ang = atan2f(dy, dx);
        if (ang < 0) ang += 2.0f * PI;
        hovered_sector = (int)(ang / (2.0f * PI / 6.0f)) % 6;
    }

    g_game.wheel_hovered_id = (hovered_sector >= 0) ? (hovered_sector + 1) : 0;

    for (int i = 0; i < 6; i++) {
        float a0 = i * (2.0f * PI / 6.0f);
        float a1 = (i + 1) * (2.0f * PI / 6.0f);
        float amid = (a0 + a1) * 0.5f;

        float tx = cx + cosf(amid) * 125.0f;
        float ty = cy + sinf(amid) * 125.0f;

        bool is_hov = (hovered_sector == i);
        Color pill_bg = is_hov ? (Color){ 242, 128, 48, 255 } : (Color){ 255, 250, 240, 240 };
        Color txt_col = is_hov ? WHITE : COL_TEXT_INK;

        char label[48];
        snprintf(label, sizeof(label), "[%d] %s", i + 1, QUICK_CHAT_TEXTS[i + 1]);
        int lw = MeasureText(label, 16);
        Rectangle pill = { tx - lw * 0.5f - 10.0f, ty - 15.0f, (float)(lw + 20), 30.0f };

        DrawRectangleRounded(pill, 0.4f, 6, pill_bg);
        DrawText(label, (int)(pill.x + 10), (int)(pill.y + 7), 16, txt_col);

        if (is_hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            g_game.pending_chat_id = (uint8_t)(i + 1);
        }
    }

    DrawCircle((int)cx, (int)cy, r_inner - 6.0f, (Color){ 255, 248, 231, 255 });
    const char *center_txt = "CHAT";
    DrawText(center_txt, (int)(cx - MeasureText(center_txt, 18) * 0.5f), (int)(cy - 9), 18, COL_TEXT_INK);
}

/* =========================================================================
 * 2. 2D 遊戲世界主繪製函式 (draw_ingame_world)
 * ========================================================================= */
void draw_ingame_world(ClientContext *ctx) {
    ClearBackground(COL_GAME_BG);

    uint8_t lvl_id = ctx->active_level_id;
    if (lvl_id < 1 || lvl_id > TOTAL_LEVELS) lvl_id = 1;
    const LevelMapData *map = &GAME_LEVELS[lvl_id - 1];
    const PktStateSync *snap = &ctx->current_snap;

    /* 1. 繪製靜態地形平台與牆壁 */
    for (int i = 0; i < map->platform_count; i++) {
        const MapRect *p = &map->platforms[i];
        DrawRectangle(p->x, p->y, p->w, p->h, COL_PLAT_FILL);
        DrawRectangleLines(p->x, p->y, p->w, p->h, COL_PLAT_BORDER);
    }

    /* 2. 繪製動態機關 (優先使用快照動態座標，若尚未收到快照則顯示初始位置) */
    if (snap->mechanism_count > 0) {
        for (int i = 0; i < snap->mechanism_count && i < MAX_MECHANISMS; i++) {
            draw_mechanism(&snap->mechanisms[i], snap->player_count);
        }
    } else {
        for (int i = 0; i < map->mechanism_count && i < MAX_INIT_MECHANISMS; i++) {
            MechanismNetState init_m = {
                .id        = map->mechanisms[i].id,
                .mech_type = map->mechanisms[i].mech_type,
                .x         = map->mechanisms[i].x,
                .y         = map->mechanisms[i].y,
                .w         = map->mechanisms[i].w,
                .h         = map->mechanisms[i].h,
                .required_players = map->mechanisms[i].required_players,
                .active_players   = 0,
                .value     = (map->mechanisms[i].mech_type == MECH_SYNC_BUTTON)
                             ? LEVEL2_COUNTDOWN_MS
                             : map->mechanisms[i].init_value
            };
            draw_mechanism(&init_m,
                           ctx->local_room_info.member_count > 0
                               ? ctx->local_room_info.member_count
                               : 1);
        }
    }

    /* 3. 繪製鑰匙與終點大門 */
    draw_key_and_door(map, ctx);

    /* 4. 繪製所有在線玩家貓咪與特效 (關卡 5 僅繪製單一共用角色避免重疊閃爍) */
    if (lvl_id == 5) {
        bool drew_shared = false;
        for (int i = 0; i < MAX_PLAYERS_PER_ROOM; i++) {
            if (!ctx->render_players[i].active) continue;
            if (!drew_shared) {
                draw_player_cat(ctx, i);
                drew_shared = true;
            } else {
                draw_player_ping(&ctx->render_players[i], PLAYER_CAT_COLORS[i % MAX_PLAYERS_PER_ROOM]);
            }
        }
    } else {
        for (int i = 0; i < MAX_PLAYERS_PER_ROOM; i++) {
            draw_player_cat(ctx, i);
        }
    }

    /* 5. 頂部 HUD 資訊列 */
    DrawRectangle(0, 0, WORLD_WIDTH, 38, (Color){ 65, 52, 42, 210 });
    char hud_left[96];
    snprintf(hud_left, sizeof(hud_left), "STAGE %u: %s", lvl_id, map->level_name);
    DrawText(hud_left, 20, 9, 20, WHITE);

    const char *hud_right = "[WASD/Arrows] Move & Jump   [TAB / 1-6] Quick Chat   [Right Click] Ping   [ESC] Menu";
    DrawText(hud_right, WORLD_WIDTH - MeasureText(hud_right, 16) - 20, 11, 16, (Color){ 240, 225, 195, 255 });

    if (lvl_id == 2) {
        draw_level2_timing_hud(ctx, map);
    }

    /* 5b. 關卡 5 操作比例 HUD */
    if (lvl_id == 5) {
        draw_level5_input_hud(ctx);
    }

    /* 6. Tab 快捷短語輪盤 (若按住 Tab) */
    draw_quick_chat_wheel();

    /* 7. 通關結算橫幅 (LEVEL CLEAR!) */
    if (ctx->clear_banner_timer > 0.0f) {
        DrawRectangle(0, WORLD_HEIGHT / 2 - 70, WORLD_WIDTH, 140, (Color){ 242, 128, 48, 235 });
        const char *clear_title = "LEVEL CLEAR!";
        DrawText(clear_title, (WORLD_WIDTH - MeasureText(clear_title, 56)) / 2, WORLD_HEIGHT / 2 - 46, 56, WHITE);

        char time_sub[64];
        snprintf(time_sub, sizeof(time_sub), "Clear Time: %.2f sec", ctx->clear_time_ms / 1000.0f);
        DrawText(time_sub, (WORLD_WIDTH - MeasureText(time_sub, 24)) / 2, WORLD_HEIGHT / 2 + 22, 24, (Color){ 255, 248, 220, 255 });
    }
}