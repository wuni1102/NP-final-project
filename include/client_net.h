/**
 * @file client_net.h
 * @brief Client 端 TCP 網路連線管理、Receiver Thread 與 C2S 發送介面 (Step 2)
 */

#ifndef CLIENT_NET_H
#define CLIENT_NET_H

#include <stdint.h>
#include <stdbool.h>
#include "protocol.h"
#include "client_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * 離線模擬測試開關
 *   1 = 啟用 Mock Server (無需啟動真實 Server 即可單機完整測試 UI 與 6 大關卡)
 *   0 = 啟用真實 TCP Socket 連線與 pthread Receiver Thread
 * ========================================================================= */
#ifndef ENABLE_MOCK_SERVER
#define ENABLE_MOCK_SERVER 1
#endif

/* =========================================================================
 * 1. 連線與斷線生命週期管理
 * ========================================================================= */

/**
 * @brief 連線至指定 Server IP 與 Port，設定 TCP_NODELAY 並啟動 Receiver Thread
 * @return true 連線並啟動成功；false 連線失敗 (會自動設定錯誤提示彈窗)
 */
bool net_connect_server(ClientContext *ctx, const char *ip, int port);

/**
 * @brief 安全關閉 TCP Socket (shutdown + close) 並回收 Receiver Thread
 */
void net_disconnect(ClientContext *ctx);

/* =========================================================================
 * 2. C2S (Client -> Server) 封包發送輔助函式
 * ========================================================================= */
bool net_send_join_lobby(ClientContext *ctx, const char *nickname);
bool net_send_create_room(ClientContext *ctx);
bool net_send_join_room(ClientContext *ctx, uint32_t room_id);
bool net_send_list_rooms(ClientContext *ctx);
bool net_send_start_game(ClientContext *ctx);
bool net_send_select_level(ClientContext *ctx, uint8_t level_id);
bool net_send_input_state(ClientContext *ctx, const PktInputState *input);
bool net_send_exit_level(ClientContext *ctx);
bool net_leave_room(ClientContext *ctx);

#ifdef __cplusplus
}
#endif

#endif /* CLIENT_NET_H */