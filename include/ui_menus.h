/**
 * @file ui_menus.h
 * @brief Client 端前 4 個介面狀態 (登入、大廳、等待室、選關) 與全域彈窗繪製介面 (Step 3)
 */

#ifndef UI_MENUS_H
#define UI_MENUS_H

#include "client_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化 UI 相關本地狀態 (預設 IP/Port/暱稱與 raygui 樣式設定)
 */
void ui_menus_init(void);

/**
 * @brief 繪製介面 1：標題與連線登入畫面 (SCREEN_TITLE_LOGIN)
 */
void draw_screen_login(ClientContext *ctx);

/**
 * @brief 繪製介面 2：多人遊戲大廳與房間列表 (SCREEN_LOBBY)
 */
void draw_screen_lobby(ClientContext *ctx);

/**
 * @brief 繪製介面 3：房間等待室與成員清單 (SCREEN_WAITING_ROOM)
 */
void draw_screen_waiting(ClientContext *ctx);

/**
 * @brief 繪製介面 4：6 大關卡選擇介面 (SCREEN_LEVEL_SELECT)
 */
void draw_screen_level_select(ClientContext *ctx);

/**
 * @brief 繪製最上層全域訊息/錯誤彈窗 (當 ctx->popup_visible == true 時疊加顯示)
 */
void draw_global_popup(ClientContext *ctx);

#ifdef __cplusplus
}
#endif

#endif /* UI_MENUS_H */