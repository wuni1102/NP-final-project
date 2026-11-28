/**
 * @file main.c
 * @brief PIKO PARK 多人連線合作遊戲 - Client 端主程式進入點與 60 FPS 主迴圈 (Step 4)
 */

#include "raylib.h"
#include "maps.h"
#include "client_state.h"
#include "client_net.h"
#include "ui_menus.h"
#include "game_render.h"

int main(void) {
    /* 1. 初始化 Raylib 視窗與 60 FPS 幀率鎖定 */
    InitWindow(WORLD_WIDTH, WORLD_HEIGHT, "PIKO PARK - Network Programming");
    SetTargetFPS(60);
    SetExitKey(0); /* 停用預設 ESC 直接關閉視窗，改由關卡內發送 C2S_EXIT_LEVEL 處理 */

    /* 2. 初始化 Client 全域上下文、UI 樣式與遊戲內渲染狀態 */
    ClientContext ctx;
    client_state_init(&ctx);
    ui_menus_init();
    game_render_init();

    /* 3. 60 FPS 主渲染與事件調度迴圈 */
    while (!WindowShouldClose()) {
        float dt = GetFrameTime();

        /* A. 極短暫上鎖拷貝最新網路快照並執行 Lerp 插值 */
        client_state_sync_from_net(&ctx, dt);

        /* B. 若處於遊戲中，先採集本幀鍵盤/滑鼠輸入並送出 C2S_INPUT_STATE */
        if (ctx.current_screen == SCREEN_IN_GAME) {
            update_ingame_input(&ctx);
        }

        /* C. 開始繪製當前畫面 */
        BeginDrawing();

        switch (ctx.current_screen) {
            case SCREEN_TITLE_LOGIN:
                draw_screen_login(&ctx);
                break;
            case SCREEN_LOBBY:
                draw_screen_lobby(&ctx);
                break;
            case SCREEN_WAITING_ROOM:
                draw_screen_waiting(&ctx);
                break;
            case SCREEN_LEVEL_SELECT:
                draw_screen_level_select(&ctx);
                break;
            case SCREEN_IN_GAME:
                draw_ingame_world(&ctx);
                break;
            default:
                draw_screen_login(&ctx);
                break;
        }

        /* D. 最上層全域訊息/錯誤通知彈窗 */
        draw_global_popup(&ctx);

        EndDrawing();
    }

    /* 4. 視窗關閉時安全斷線、回收 Receiver Thread 並釋放 Mutex 資源 */
    net_disconnect(&ctx);
    client_state_destroy(&ctx);
    CloseWindow();

    return 0;
}