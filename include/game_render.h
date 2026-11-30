/**
 * @file game_render.h
 * @brief Client 端遊戲內 (SCREEN_IN_GAME) 輸入採集與 60 FPS 2D 世界渲染介面 (Step 4)
 */

#ifndef GAME_RENDER_H
#define GAME_RENDER_H

#include "client_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化遊戲內渲染模組的本地狀態 (輪盤開啟狀態、粒子計時器等)
 */
void game_render_init(void);

/**
 * @brief Draw the shared player-cat body at its world-space top-left position.
 */
void game_render_draw_cat_body(float x, float y, int8_t facing, Color body_color);

/**
 * @brief 採集鍵盤與滑鼠輸入、執行本機狀態過濾並發送 C2S_INPUT_STATE
 *        (包含 Tab 快捷短語輪盤、滑鼠右鍵 Mouse Ping 與 ESC 退出關卡)
 */
void update_ingame_input(ClientContext *ctx);

/**
 * @brief 繪製 1280x720 遊戲世界 (靜態地形、8 種動態機關、鑰匙/大門、玩家貓咪、特效與 HUD)
 */
void draw_ingame_world(ClientContext *ctx);

#ifdef __cplusplus
}
#endif

#endif /* GAME_RENDER_H */