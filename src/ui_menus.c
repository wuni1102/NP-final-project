/**
 * @file ui_menus.c
 * @brief Client 端前 4 個介面狀態與全域彈窗實作 (Raylib + raygui.h) (Step 3)
 */

#include "ui_menus.h"
#include "client_net.h"
#include "maps.h"

#include "raylib.h"

#define RAYGUI_IMPLEMENTATION
#include "raygui.h" /* 編譯時請加上 -Ithird_party */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* =========================================================================
 * UI 內部表單輸入狀態 (僅供 Main Thread 使用)
 * ========================================================================= */
typedef struct {
    char ip_buf[64];
    char port_buf[16];
    char nick_buf[MAX_NICKNAME_LEN];
    int  login_focus; /* 0:無, 1:IP, 2:Port, 3:Nickname */

    char room_id_buf[16];
    bool room_id_edit;

    uint32_t lobby_room_id;
    uint8_t  lobby_member_count;
    float    lobby_x[MAX_PLAYERS_PER_ROOM];
    float    lobby_y[MAX_PLAYERS_PER_ROOM];
    float    lobby_vy[MAX_PLAYERS_PER_ROOM];
    int8_t   lobby_facing[MAX_PLAYERS_PER_ROOM];
    bool     lobby_grounded[MAX_PLAYERS_PER_ROOM];
} UiMenuState;

static UiMenuState g_ui = {
    .ip_buf       = "127.0.0.1",
    .port_buf     = "8888",
    .nick_buf     = "PlayerCat",
    .login_focus  = 3,
    .room_id_buf  = "",
    .room_id_edit = false
};

/* 暖色系 PIKO PARK 風格配色 */
static const Color COL_BG_CREAM     = { 255, 248, 231, 255 };
static const Color COL_PANEL_BG     = { 255, 255, 255, 245 };
static const Color COL_PANEL_LINE   = { 225, 175, 110, 255 };
static const Color COL_TITLE_ORANGE = { 242, 128, 48,  255 };
static const Color COL_TEXT_DARK    = { 72,  58,  48,  255 };
static const Color COL_TEXT_MUTED   = { 140, 125, 112, 255 };
static const Color COL_GOLD_CROWN   = { 250, 195, 25,  255 };

/* =========================================================================
 * 內部共用繪圖輔助函式：繪製迷你貓咪頭像與皇冠
 * ========================================================================= */
static void draw_cat_avatar(float cx, float cy, float size, Color body_col, bool is_host) {
    float half = size * 0.5f;
    Rectangle body = { cx - half, cy - half + 4.0f, size, size - 4.0f };

    /* 貓耳 */
    Vector2 ear_l1 = { cx - half + 2.0f,  cy - half + 6.0f };
    Vector2 ear_l2 = { cx - half + 12.0f, cy - half + 6.0f };
    Vector2 ear_l3 = { cx - half + 5.0f,  cy - half - 6.0f };
    DrawTriangle(ear_l1, ear_l2, ear_l3, body_col);

    Vector2 ear_r1 = { cx + half - 12.0f, cy - half + 6.0f };
    Vector2 ear_r2 = { cx + half - 2.0f,  cy - half + 6.0f };
    Vector2 ear_r3 = { cx + half - 5.0f,  cy - half - 6.0f };
    DrawTriangle(ear_r1, ear_r2, ear_r3, body_col);

    /* 身體方塊 */
    DrawRectangleRounded(body, 0.25f, 6, body_col);
    DrawRectangleRoundedLinesEx(body, 0.25f, 6, 2.0f, COL_TEXT_DARK);

    /* 眼睛 */
    DrawCircle((int)(cx - size * 0.18f), (int)(cy + 2.0f), 2.5f, COL_TEXT_DARK);
    DrawCircle((int)(cx + size * 0.18f), (int)(cy + 2.0f), 2.5f, COL_TEXT_DARK);

    /* 房主皇冠 */
    if (is_host) {
        float crown_y = cy - half - 9.0f;
        DrawTriangle(
            (Vector2){ cx - 10.0f, crown_y },
            (Vector2){ cx + 10.0f, crown_y },
            (Vector2){ cx,         crown_y - 10.0f },
            COL_GOLD_CROWN
        );
        DrawTriangle(
            (Vector2){ cx - 12.0f, crown_y },
            (Vector2){ cx - 2.0f,  crown_y },
            (Vector2){ cx - 10.0f, crown_y - 8.0f },
            COL_GOLD_CROWN
        );
        DrawTriangle(
            (Vector2){ cx + 2.0f,  crown_y },
            (Vector2){ cx + 12.0f, crown_y },
            (Vector2){ cx + 10.0f, crown_y - 8.0f },
            COL_GOLD_CROWN
        );
    }
}

void ui_menus_init(void) {
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
    GuiSetStyle(BUTTON, BORDER_WIDTH, 2);
    GuiSetStyle(TEXTBOX, BORDER_WIDTH, 2);
}

/* =========================================================================
 * 介面 1：標題與連線登入畫面 (SCREEN_TITLE_LOGIN)
 * ========================================================================= */
void draw_screen_login(ClientContext *ctx) {
    ClearBackground(COL_BG_CREAM);

    /* 背景裝飾平台與小貓 */
    DrawRectangle(0, 640, WORLD_WIDTH, 80, (Color){ 238, 198, 138, 255 });
    DrawRectangle(0, 640, WORLD_WIDTH, 6, COL_PANEL_LINE);
    for (int i = 0; i < 6; i++) {
        draw_cat_avatar(160.0f + i * 190.0f, 618.0f, 40.0f, PLAYER_CAT_COLORS[i], (i == 0));
    }

    /* 主標題 LOGO */
    const char *title = "PIKO PARK";
    int title_w = MeasureText(title, 76);
    DrawText(title, (WORLD_WIDTH - title_w) / 2 + 4, 84, 76, (Color){ 210, 160, 100, 140 });
    DrawText(title, (WORLD_WIDTH - title_w) / 2,     80, 76, COL_TITLE_ORANGE);

    const char *subtitle = "Multi-Player Cooperative Puzzle Platformer";
    int sub_w = MeasureText(subtitle, 22);
    DrawText(subtitle, (WORLD_WIDTH - sub_w) / 2, 165, 22, COL_TEXT_MUTED);

    /* 中央登入卡片 */
    Rectangle card = { (WORLD_WIDTH - 480) / 2.0f, 215.0f, 480.0f, 365.0f };
    DrawRectangleRounded(card, 0.06f, 8, COL_PANEL_BG);
    DrawRectangleRoundedLinesEx(card, 0.06f, 8, 3.0f, COL_PANEL_LINE);

    float x_label = card.x + 40.0f;
    float x_input = card.x + 170.0f;
    float input_w = 270.0f;
    float input_h = 40.0f;

    /* Server IP */
    DrawText("Server IP:", (int)x_label, (int)(card.y + 48), 20, COL_TEXT_DARK);
    Rectangle rect_ip = { x_input, card.y + 40.0f, input_w, input_h };
    if (GuiTextBox(rect_ip, g_ui.ip_buf, sizeof(g_ui.ip_buf), g_ui.login_focus == 1)) {
        g_ui.login_focus = (g_ui.login_focus == 1) ? 0 : 1;
    }

    /* Port */
    DrawText("Port:", (int)x_label, (int)(card.y + 108), 20, COL_TEXT_DARK);
    Rectangle rect_port = { x_input, card.y + 100.0f, input_w, input_h };
    if (GuiTextBox(rect_port, g_ui.port_buf, sizeof(g_ui.port_buf), g_ui.login_focus == 2)) {
        g_ui.login_focus = (g_ui.login_focus == 2) ? 0 : 2;
    }

    /* Nickname */
    DrawText("Nickname:", (int)x_label, (int)(card.y + 168), 20, COL_TEXT_DARK);
    Rectangle rect_nick = { x_input, card.y + 160.0f, input_w, input_h };
    if (GuiTextBox(rect_nick, g_ui.nick_buf, sizeof(g_ui.nick_buf), g_ui.login_focus == 3)) {
        g_ui.login_focus = (g_ui.login_focus == 3) ? 0 : 3;
    }

#if ENABLE_MOCK_SERVER
    DrawText("[Offline Mock Server Mode Enabled]", (int)(card.x + 85), (int)(card.y + 222), 18, (Color){ 46, 155, 85, 255 });
#endif

    /* 連線按鈕 (或彈窗未開啟時按 Enter 觸發) */
    Rectangle btn_conn = { card.x + 40.0f, card.y + 265.0f, card.width - 80.0f, 54.0f };
    bool trigger_connect = GuiButton(btn_conn, "Connect & Enter Lobby");
    if (!ctx->popup_visible && IsKeyPressed(KEY_ENTER)) {
        trigger_connect = true;
    }

    if (trigger_connect && !ctx->popup_visible) {
        if (strlen(g_ui.nick_buf) == 0) {
            client_netbuf_on_error(ctx, "Please enter a nickname before connecting.");
        } else {
            int port = atoi(g_ui.port_buf);
            if (net_connect_server(ctx, g_ui.ip_buf, port)) {
                strncpy(ctx->my_nickname, g_ui.nick_buf, MAX_NICKNAME_LEN - 1);
                ctx->my_nickname[MAX_NICKNAME_LEN - 1] = '\0';
                if (!net_send_join_lobby(ctx, ctx->my_nickname)) {
                    client_netbuf_on_error(ctx, "Failed to send JOIN_LOBBY packet.");
                }
            }
        }
    }
}

/* =========================================================================
 * 介面 2：多人遊戲大廳與房間列表 (SCREEN_LOBBY)
 * ========================================================================= */
void draw_screen_lobby(ClientContext *ctx) {
    ClearBackground(COL_BG_CREAM);

    /* 頂部標題列 */
    DrawText("GAME LOBBY", 50, 32, 40, COL_TITLE_ORANGE);
    char player_badge[96];
    snprintf(player_badge, sizeof(player_badge), "Player: %s (ID: %u)", ctx->my_nickname, ctx->my_player_id);
    DrawText(player_badge, WORLD_WIDTH - MeasureText(player_badge, 22) - 50, 44, 22, COL_TEXT_DARK);

    /* 左側房間列表面板 */
    Rectangle list_panel = { 50.0f, 95.0f, 800.0f, 575.0f };
    DrawRectangleRounded(list_panel, 0.03f, 8, COL_PANEL_BG);
    DrawRectangleRoundedLinesEx(list_panel, 0.03f, 8, 2.5f, COL_PANEL_LINE);

    DrawText("Room ID",  80,  115, 20, COL_TEXT_MUTED);
    DrawText("Host",     230, 115, 20, COL_TEXT_MUTED);
    DrawText("Players",  480, 115, 20, COL_TEXT_MUTED);
    DrawText("Status",   630, 115, 20, COL_TEXT_MUTED);
    DrawLine(70, 145, 830, 145, COL_PANEL_LINE);

    int count = ctx->local_room_list.room_count;
    if (count == 0) {
        DrawText("No rooms available. Click 'Create Room' or 'Refresh'!", 175, 340, 22, COL_TEXT_MUTED);
    } else {
        for (int i = 0; i < count && i < MAX_ROOMS_LIST; i++) {
            const RoomSummary *r = &ctx->local_room_list.rooms[i];
            Rectangle row = { 70.0f, 160.0f + i * 58.0f, 760.0f, 50.0f };

            bool is_full    = (r->current_players >= r->max_players);
            bool joinable   = (!r->is_playing && !is_full);
            bool hovered    = CheckCollisionPointRec(GetMousePosition(), row) && !ctx->popup_visible;

            Color row_bg = joinable
                ? (hovered ? (Color){ 255, 236, 195, 255 } : (Color){ 252, 248, 238, 255 })
                : (Color){ 238, 235, 230, 255 };

            DrawRectangleRounded(row, 0.15f, 6, row_bg);
            DrawRectangleRoundedLinesEx(row, 0.15f, 6, 1.5f, hovered && joinable ? COL_TITLE_ORANGE : COL_PANEL_LINE);

            char id_str[32], cnt_str[32];
            snprintf(id_str, sizeof(id_str), "#%u", r->room_id);
            snprintf(cnt_str, sizeof(cnt_str), "%u / %u", r->current_players, r->max_players);

            DrawText(id_str,       85,  (int)(row.y + 15), 20, COL_TEXT_DARK);
            DrawText(r->host_name, 230, (int)(row.y + 15), 20, COL_TEXT_DARK);
            DrawText(cnt_str,      485, (int)(row.y + 15), 20, COL_TEXT_DARK);

            if (r->is_playing) {
                DrawText("IN GAME", 630, (int)(row.y + 15), 20, (Color){ 210, 75, 65, 255 });
            } else if (is_full) {
                DrawText("FULL",    630, (int)(row.y + 15), 20, (Color){ 180, 110, 50, 255 });
            } else {
                DrawText("WAITING (Click)", 630, (int)(row.y + 15), 20, (Color){ 46, 155, 85, 255 });
                if (hovered && IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                    net_send_join_room(ctx, r->room_id);
                }
            }
        }
    }

    /* 右側操作控制面板 */
    Rectangle side_panel = { 880.0f, 95.0f, 350.0f, 575.0f };
    DrawRectangleRounded(side_panel, 0.04f, 8, COL_PANEL_BG);
    DrawRectangleRoundedLinesEx(side_panel, 0.04f, 8, 2.5f, COL_PANEL_LINE);

    if (GuiButton((Rectangle){ 910, 130, 290, 52 }, "Create New Room") && !ctx->popup_visible) {
        net_send_create_room(ctx);
    }

    if (GuiButton((Rectangle){ 910, 200, 290, 48 }, "Refresh Room List") && !ctx->popup_visible) {
        net_send_list_rooms(ctx);
    }

    DrawLine(910, 275, 1200, 275, COL_PANEL_LINE);
    DrawText("Join by Room ID:", 910, 295, 20, COL_TEXT_DARK);

    if (GuiTextBox((Rectangle){ 910, 330, 290, 44 }, g_ui.room_id_buf, sizeof(g_ui.room_id_buf), g_ui.room_id_edit)) {
        g_ui.room_id_edit = !g_ui.room_id_edit;
    }

    if (GuiButton((Rectangle){ 910, 390, 290, 48 }, "Join Room") && !ctx->popup_visible) {
        uint32_t target_id = (uint32_t)strtoul(g_ui.room_id_buf, NULL, 10);
        if (target_id > 0) {
            net_send_join_room(ctx, target_id);
        } else {
            client_netbuf_on_error(ctx, "Please enter a valid numeric Room ID.");
        }
    }

    if (GuiButton((Rectangle){ 910, 585, 290, 48 }, "Disconnect") && !ctx->popup_visible) {
        net_disconnect(ctx);
        ctx->current_screen = SCREEN_TITLE_LOGIN;
    }
}

/* =========================================================================
 * 介面 3：房間等待室與成員清單 (SCREEN_WAITING_ROOM)
 * ========================================================================= */
void draw_screen_waiting(ClientContext *ctx) {
    ClearBackground(COL_BG_CREAM);

    const PktRoomUpdate *room = &ctx->local_room_info;
    bool am_i_host = (ctx->my_player_id == room->host_id);
    const LobbyMapData *lobby = &LOBBY_MAP;

    if (IsKeyPressed(KEY_ESCAPE) && !ctx->popup_visible) {
        ctx->popup_visible = true;
        ctx->exit_menu_mode = EXIT_MENU_LOBBY;
        ctx->exit_menu_escape_held = true;
        strncpy(ctx->popup_text, "Leave this room?", MAX_ERROR_MSG_LEN - 1);
        ctx->popup_text[MAX_ERROR_MSG_LEN - 1] = '\0';
    }

    if (g_ui.lobby_room_id != room->room_id ||
        g_ui.lobby_member_count != room->member_count) {
        g_ui.lobby_room_id = room->room_id;
        g_ui.lobby_member_count = room->member_count;
        memset(g_ui.lobby_vy, 0, sizeof(g_ui.lobby_vy));

        for (uint8_t i = 0; i < room->member_count && i < MAX_PLAYERS_PER_ROOM; i++) {
            uint8_t pid = room->members[i].player_id;
            if (pid >= MAX_PLAYERS_PER_ROOM) continue;
            g_ui.lobby_x[pid] = (float)(lobby->spawn_x + i * lobby->spawn_spacing_x);
            g_ui.lobby_y[pid] = (float)(lobby->spawn_y);
            g_ui.lobby_vy[pid] = 0.0f;
            g_ui.lobby_facing[pid] = (pid == room->host_id) ? 1 : -1;
            g_ui.lobby_grounded[pid] = true;
        }
    }

    /* 本地玩家在等待場內移動與跳躍 */
    uint8_t me = ctx->my_player_id;
    if (me < MAX_PLAYERS_PER_ROOM) {
        float dt = GetFrameTime();
        float vx = 0.0f;
        if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) {
            vx -= (float)lobby->move_speed;
            g_ui.lobby_facing[me] = -1;
        }
        if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) {
            vx += (float)lobby->move_speed;
            g_ui.lobby_facing[me] = 1;
        }

        if ((IsKeyPressed(KEY_W) || IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_SPACE)) &&
            g_ui.lobby_grounded[me]) {
            g_ui.lobby_vy[me] = (float)lobby->jump_velocity;
            g_ui.lobby_grounded[me] = false;
        }

        g_ui.lobby_x[me] += vx * dt;
        if (g_ui.lobby_x[me] < 24.0f) g_ui.lobby_x[me] = 24.0f;
        if (g_ui.lobby_x[me] + 32.0f > WORLD_WIDTH - 24.0f) {
            g_ui.lobby_x[me] = (float)(WORLD_WIDTH - 24 - 32);
        }

        g_ui.lobby_vy[me] += (float)lobby->gravity * dt;
        g_ui.lobby_y[me] += g_ui.lobby_vy[me] * dt;

        const float floor_y = (float)lobby->floor.y;
        g_ui.lobby_grounded[me] = false;

        for (int p = 0; p < lobby->platform_count && p < MAX_LOBBY_PLATFORMS; p++) {
            const MapRect *platform = &lobby->platforms[p];
            float px = (float)platform->x;
            float py = (float)platform->y;
            float pw = (float)platform->w;
            float ph = (float)platform->h;
            bool overlap_x = g_ui.lobby_x[me] + 32.0f > px &&
                             g_ui.lobby_x[me] < px + pw;
            bool overlap_y = g_ui.lobby_y[me] + 36.0f >= py &&
                             g_ui.lobby_y[me] + 36.0f <= py + ph + 12.0f;
            if (overlap_x && overlap_y && g_ui.lobby_vy[me] >= 0.0f) {
                g_ui.lobby_y[me] = py - 36.0f;
                g_ui.lobby_vy[me] = 0.0f;
                g_ui.lobby_grounded[me] = true;
            }
        }

        if (g_ui.lobby_y[me] + 36.0f >= floor_y) {
            g_ui.lobby_y[me] = floor_y - 36.0f;
            g_ui.lobby_vy[me] = 0.0f;
            g_ui.lobby_grounded[me] = true;
        }
    }

    /* 頂部參考圖風格：房間 ID 與人數 */
    const char *title = "LOBBY";
    DrawText(title, WORLD_WIDTH - MeasureText(title, 34) - 60, 16, 34, COL_TITLE_ORANGE);

    char room_id[32];
    snprintf(room_id, sizeof(room_id), "ID:%u", room->room_id);
    int room_id_w = MeasureText(room_id, 28);
    DrawText(room_id, (WORLD_WIDTH - room_id_w) / 2, 58, 28, COL_TEXT_DARK);

    char count_info[32];
    snprintf(count_info, sizeof(count_info), "%u / %d", room->member_count, MAX_PLAYERS_PER_ROOM);
    int count_w = MeasureText(count_info, 20);
    DrawRectangleRounded((Rectangle){ 24.0f, 18.0f, (float)(count_w + 28), 34.0f }, 0.3f, 6, WHITE);
    DrawRectangleRoundedLinesEx((Rectangle){ 24.0f, 18.0f, (float)(count_w + 28), 34.0f }, 0.3f, 6, 2.0f, COL_PANEL_LINE);
    DrawText(count_info, 38, 25, 20, COL_TEXT_DARK);

    /* 等待場地形：完整地板與高處裝飾平台 */
    DrawRectangle(lobby->floor.x,
                  lobby->floor.y,
                  lobby->floor.w,
                  lobby->floor.h,
                  (Color){ 238, 198, 138, 255 });
    DrawRectangle(lobby->floor.x,
                  lobby->floor.y,
                  lobby->floor.w,
                  6,
                  COL_PANEL_LINE);

    for (int p = 0; p < lobby->platform_count && p < MAX_LOBBY_PLATFORMS; p++) {
        const MapRect *platform = &lobby->platforms[p];
        Rectangle box = {
            (float)platform->x,
            (float)platform->y,
            (float)platform->w,
            (float)platform->h
        };
        DrawRectangleRounded(box, 0.2f, 6, (Color){ 246, 218, 171, 255 });
        DrawRectangleRoundedLinesEx(box, 0.2f, 6, 2.0f, COL_PANEL_LINE);
    }

    /* 繪製等待中的玩家，僅本地角色可由鍵盤控制 */
    for (uint8_t i = 0; i < room->member_count && i < MAX_PLAYERS_PER_ROOM; i++) {
        const RoomMemberInfo *m = &room->members[i];
        if (m->player_id >= MAX_PLAYERS_PER_ROOM) continue;

        uint8_t pid = m->player_id;
        if (pid != me &&
            g_ui.lobby_x[pid] == 0.0f &&
            g_ui.lobby_y[pid] == 0.0f) {
            g_ui.lobby_x[pid] = (float)(lobby->spawn_x + i * lobby->spawn_spacing_x);
            g_ui.lobby_y[pid] = (float)lobby->spawn_y;
        }

        bool is_me = (pid == ctx->my_player_id);
        bool is_host = (pid == room->host_id);
        draw_cat_avatar(g_ui.lobby_x[pid] + 16.0f,
                        g_ui.lobby_y[pid] + 20.0f,
                        40.0f,
                        PLAYER_CAT_COLORS[pid % MAX_PLAYERS_PER_ROOM],
                        is_host);

        int label_w = MeasureText(m->nickname, 16);
        DrawText(m->nickname,
                 (int)(g_ui.lobby_x[pid] + 16.0f - label_w * 0.5f),
                 (int)(g_ui.lobby_y[pid] - 22.0f),
                 16,
                 is_me ? COL_TITLE_ORANGE : COL_TEXT_DARK);
    }

    /* 離開房間 */
    if (GuiButton((Rectangle){ 24, 670, 180, 36 }, "Leave Room") && !ctx->popup_visible) {
        ctx->popup_visible = true;
        ctx->exit_menu_mode = EXIT_MENU_LOBBY;
        ctx->exit_menu_escape_held = false;
        strncpy(ctx->popup_text, "Leave this room?", MAX_ERROR_MSG_LEN - 1);
        ctx->popup_text[MAX_ERROR_MSG_LEN - 1] = '\0';
    }

    bool enough_players = ENABLE_MOCK_SERVER
                          ? room->member_count >= 1
                          : room->member_count >= 2;
    if (am_i_host && enough_players) {
        Rectangle start = { 430.0f, 598.0f, 420.0f, 62.0f };
        DrawRectangleRounded(start, 0.25f, 8, (Color){ 255, 244, 218, 255 });
        DrawRectangleRoundedLinesEx(start, 0.25f, 8, 3.0f, COL_TITLE_ORANGE);

        const char *prompt = "Press Enter or START";
        DrawText(prompt, (int)(start.x + (start.width - MeasureText(prompt, 22)) * 0.5f),
                 (int)(start.y + 18), 22, COL_TITLE_ORANGE);

        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
            net_send_start_game(ctx);
        }

        if (GuiButton((Rectangle){ 840.0f, 598.0f, 260.0f, 62.0f }, "START GAME  >>") &&
            !ctx->popup_visible) {
            net_send_start_game(ctx);
        }
    } else if (!am_i_host && enough_players) {
        const char *wait_msg = "Waiting for Host to press Enter...";
        DrawText(wait_msg, (int)((WORLD_WIDTH - MeasureText(wait_msg, 20)) * 0.5f),
                 610, 20, COL_TEXT_MUTED);
    } else {
        const char *wait_msg = "Waiting for another player...";
        DrawText(wait_msg, (int)((WORLD_WIDTH - MeasureText(wait_msg, 20)) * 0.5f),
                 610, 20, COL_TEXT_MUTED);
    }
}

/* =========================================================================
 * 介面 4：6 大關卡選擇介面 (SCREEN_LEVEL_SELECT)
 * ========================================================================= */
void draw_screen_level_select(ClientContext *ctx) {
    ClearBackground(COL_BG_CREAM);

    bool am_i_host = (ctx->my_player_id == ctx->local_room_info.host_id);

    if (IsKeyPressed(KEY_ESCAPE) && !ctx->popup_visible) {
        ctx->popup_visible = true;
        ctx->exit_menu_mode = EXIT_MENU_LOBBY;
        ctx->exit_menu_escape_held = true;
        strncpy(ctx->popup_text, "Leave this room?", MAX_ERROR_MSG_LEN - 1);
        ctx->popup_text[MAX_ERROR_MSG_LEN - 1] = '\0';
    }

    DrawText("SELECT A STAGE", 60, 36, 42, COL_TITLE_ORANGE);
    if (!am_i_host) {
        const char *hint = "Waiting for Host to select a level...";
        DrawText(hint, WORLD_WIDTH - MeasureText(hint, 24) - 60, 48, 24, COL_TEXT_MUTED);
    } else {
        const char *hint = "Click any stage card to begin!";
        DrawText(hint, WORLD_WIDTH - MeasureText(hint, 24) - 60, 48, 24, (Color){ 46, 155, 85, 255 });
    }

    /* 3 欄 x 2 列關卡卡片 */
    float card_w  = 360.0f;
    float card_h  = 230.0f;
    float start_x = 70.0f;
    float start_y = 115.0f;
    float gap_x   = 30.0f;
    float gap_y   = 30.0f;

    for (int i = 0; i < TOTAL_LEVELS; i++) {
        int col = i % 3;
        int row = i / 3;
        Rectangle card = {
            start_x + col * (card_w + gap_x),
            start_y + row * (card_h + gap_y),
            card_w,
            card_h
        };

        bool cleared = (ctx->local_cleared_levels[i] != 0);
        bool hovered = CheckCollisionPointRec(GetMousePosition(), card) && !ctx->popup_visible;

        Color bg = (hovered && am_i_host)
            ? (Color){ 255, 236, 190, 255 }
            : COL_PANEL_BG;
        Color border = cleared
            ? COL_GOLD_CROWN
            : ((hovered && am_i_host) ? COL_TITLE_ORANGE : COL_PANEL_LINE);

        DrawRectangleRounded(card, 0.08f, 8, bg);
        DrawRectangleRoundedLinesEx(card, 0.08f, 8, cleared ? 4.0f : 2.5f, border);

        /* 關卡編號 */
        char stage_num[32];
        snprintf(stage_num, sizeof(stage_num), "STAGE %d", i + 1);
        DrawText(stage_num, (int)(card.x + 24), (int)(card.y + 22), 28, COL_TITLE_ORANGE);

        /* 關卡名稱 */
        DrawText(GAME_LEVELS[i].level_name, (int)(card.x + 24), (int)(card.y + 68), 22, COL_TEXT_DARK);

        /* 通關皇冠標記 */
        if (cleared) {
            float cx = card.x + card.width - 48.0f;
            float cy = card.y + 38.0f;
            DrawTriangle((Vector2){ cx - 16, cy + 8 }, (Vector2){ cx + 16, cy + 8 }, (Vector2){ cx, cy - 12 }, COL_GOLD_CROWN);
            DrawTriangle((Vector2){ cx - 18, cy + 8 }, (Vector2){ cx - 4,  cy + 8 }, (Vector2){ cx - 14, cy - 8 }, COL_GOLD_CROWN);
            DrawTriangle((Vector2){ cx + 4,  cy + 8 }, (Vector2){ cx + 18, cy + 8 }, (Vector2){ cx + 14, cy - 8 }, COL_GOLD_CROWN);
            DrawText("CLEARED!", (int)(card.x + 24), (int)(card.y + 175), 20, (Color){ 215, 155, 10, 255 });
        } else {
            DrawText("NOT CLEARED", (int)(card.x + 24), (int)(card.y + 175), 18, COL_TEXT_MUTED);
        }

        /* 房主點擊卡片進入關卡 */
        if (am_i_host && hovered && IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            net_send_select_level(ctx, (uint8_t)(i + 1));
        }
    }

    /* 底部返回等待室按鈕 */
    if (GuiButton((Rectangle){ 70, 625, 240, 48 }, "<< Back to Room") && !ctx->popup_visible) {
        ctx->current_screen = SCREEN_WAITING_ROOM;
    }
}

/* =========================================================================
 * 全域彈窗繪製 (draw_global_popup)
 * ========================================================================= */
void draw_global_popup(ClientContext *ctx) {
    if (!ctx || !ctx->popup_visible) return;

    /* 半透明背景遮罩阻擋底層點擊 */
    DrawRectangle(0, 0, WORLD_WIDTH, WORLD_HEIGHT, (Color){ 0, 0, 0, 130 });

    Rectangle box = { (WORLD_WIDTH - 460) / 2.0f, (WORLD_HEIGHT - 200) / 2.0f, 460.0f, 200.0f };

    bool esc_pressed = false;
    if (ctx->exit_menu_escape_held) {
        if (IsKeyReleased(KEY_ESCAPE)) {
            ctx->exit_menu_escape_held = false;
        }
    } else if (IsKeyPressed(KEY_ESCAPE)) {
        esc_pressed = true;
    }

    if (ctx->exit_menu_mode == EXIT_MENU_LOBBY) {
        int res = GuiMessageBox(box, "#191#Leave Room", ctx->popup_text, "Cancel");
        Rectangle leave_btn = { box.x + 250.0f, box.y + box.height - 58.0f, 170.0f, 38.0f };

        bool leave_clicked = GuiButton(leave_btn, "Leave");
        if (res >= 0 || esc_pressed) {
            ctx->popup_visible = false;
            ctx->exit_menu_mode = EXIT_MENU_NONE;
            ctx->exit_menu_escape_held = false;
            ctx->popup_text[0] = '\0';
        } else if (leave_clicked) {
            net_leave_room(ctx);
            memset(&ctx->local_room_info, 0, sizeof(ctx->local_room_info));
            ctx->popup_visible = false;
            ctx->exit_menu_mode = EXIT_MENU_NONE;
            ctx->exit_menu_escape_held = false;
            ctx->popup_text[0] = '\0';
            ctx->current_screen = SCREEN_LOBBY;
        }
        return;
    }

    if (ctx->exit_menu_mode == EXIT_MENU_GAME) {
        const char *title = "Match Menu";
        DrawRectangleRounded(box, 0.08f, 8, COL_PANEL_BG);
        DrawRectangleRoundedLinesEx(box, 0.08f, 8, 3.0f, COL_TITLE_ORANGE);
        DrawText(title, (int)(box.x + 24), (int)(box.y + 18), 24, COL_TITLE_ORANGE);
        DrawText(ctx->popup_text, (int)(box.x + 24), (int)(box.y + 58), 20, COL_TEXT_DARK);

        Rectangle stage_btn = { box.x + 24.0f, box.y + 108.0f, 205.0f, 44.0f };
        Rectangle leave_btn = { box.x + 24.0f, box.y + 158.0f, 205.0f, 44.0f };
        Rectangle cancel_btn = { box.x + 250.0f, box.y + 108.0f, 186.0f, 44.0f };

        if (GuiButton(stage_btn, "Back to Stage Select")) {
            ctx->popup_visible = false;
            ctx->exit_menu_mode = EXIT_MENU_NONE;
            ctx->exit_menu_escape_held = false;
            ctx->popup_text[0] = '\0';
            net_send_exit_level(ctx);
        }
        if (GuiButton(leave_btn, "Leave & Close Room")) {
            char nickname[MAX_NICKNAME_LEN];
            strncpy(nickname, ctx->my_nickname, sizeof(nickname) - 1);
            nickname[sizeof(nickname) - 1] = '\0';

            net_leave_room(ctx);
            char reason[MAX_ERROR_MSG_LEN];
            snprintf(reason, sizeof(reason), "%s left the game. Room closed.", nickname);

            ctx->popup_visible = true;
            ctx->exit_menu_mode = EXIT_MENU_NONE;
            ctx->exit_menu_escape_held = false;
            strncpy(ctx->popup_text, reason, MAX_ERROR_MSG_LEN - 1);
            ctx->popup_text[MAX_ERROR_MSG_LEN - 1] = '\0';
            ctx->popup_kick_to_lobby = true;
            ctx->current_screen = SCREEN_LOBBY;
        }
        if (GuiButton(cancel_btn, "Cancel") || esc_pressed) {
            ctx->popup_visible = false;
            ctx->exit_menu_mode = EXIT_MENU_NONE;
            ctx->exit_menu_escape_held = false;
            ctx->popup_text[0] = '\0';
        }
        return;
    }

    int res = GuiMessageBox(box, "#191#Notice", ctx->popup_text, "OK");

    /* 點擊 OK (1)、視窗右上角 X (0) 或按下 Enter / Space 關閉彈窗 */
    if (res >= 0 || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE)) {
        ctx->popup_visible = false;
        ctx->popup_text[0] = '\0';
    }
}