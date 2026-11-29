# TODO

依目前程式碼現況整理；`[x]` 為已存在的基礎功能，`[ ]` 為尚待完成或驗證的工作。

## 已有基礎

- [x] 建立 Raylib Client 視窗、60 FPS 主迴圈及五個畫面狀態。
- [x] 建立登入、大廳、等待室、選關與關卡渲染介面。
- [x] 建立 TCP 封包格式、逐欄位序列化與 Client 接收執行緒介面。
- [x] 建立 6 個關卡的靜態地圖及機關初始配置。
- [x] 建立可供 UI/操作檢查的內嵌 Mock 模式。
- [x] `make client` 可在 Linux 環境建置。

## 待完成工作

### P0：完成 Server 與真實連線

- [x] 實作 `src/server_main.c`：TCP 監聽、接受多個 Client、連線生命週期與玩家識別。
- [x] 實作大廳/房間管理：登入暱稱驗證、房間建立/列表/加入/離開、房主權限及人數上限。
- [x] 實作 Server 權威遊戲迴圈：處理 `C2S_INPUT_STATE`，更新物理、碰撞、玩家、鑰匙、大門與機關狀態。
- [x] 實作關卡規則及狀態廣播：覆蓋 6 關合作機制，定義各機關在 `S2C_STATE_SYNC` 中的數值含義。
- [x] 實作開始遊戲、選關、通關結算、退出關卡、錯誤回覆及玩家斷線時的房間處理。
- [x] 讓 `make server` 有效：補上 Server 原始碼，並驗證 Server 不依賴 Raylib、可在 headless Linux 執行。
- [x] 逐項核對 Client/Server 對 [`include/protocol.h`](include/protocol.h) 的封包類型、長度、欄位順序、byte order 與錯誤處理。

### P0（Client 組員接手對接項目）

- [ ] **同步房內槽位 `player_id`**：於 [`src/client_state.c`](src/client_state.c) 收到 `S2C_ROOM_UPDATE` 時比對 `my_nickname`，更新本地 `ctx->my_player_id`（對應房內 `0~9` 槽位與貓咪顏色）。
- [ ] **關卡 2 按鈕倒數小視窗 UI**：於 [`src/game_render.c`](src/game_render.c) 為 `MECH_SYNC_BUTTON` 繪製按鈕上方的動態倒數小視窗（讀取 `abs(value)` 顯示秒數，並依 `active_players` 顯示成功/失敗狀態），並依實際遊玩手感調整 [`include/maps.h`](include/maps.h) 的 `LEVEL2_COUNTDOWN_MS` 與 `LEVEL2_MAX_SUM_ERROR_MS`。

### P1：調整關卡地圖與參數

- [ ] 以 Server 實際重力/跳躍參數試玩，調整 6 關出生點、平台間距、鑰匙/大門位置及機關速度。
- [ ] 確認 2–10 人房間的機關門檻合理；特別檢查關卡 1 `MECH_COUNT_PLATFORM` 的固定 `init_value`，避免人數不足時無法啟動。
- [ ] 關卡 2 目前配置 6 個同步按鈕；確認需求的人數範圍，必要時補足至最多 10 個，並讓 Server 與 Client 依房間人數一致處理。
- [ ] 驗證關卡 3 鬼魂的方向/凍結狀態如何編碼至 `MechanismNetState.value`，並與 Server 規則對齊。
- [ ] 定義關卡 5 全員同向、關卡 6 輪流操作的狀態資料及畫面提示。
- [ ] 實際試玩後檢查碰撞箱、平台承接、多人堆疊及掉落重生位置。

### P1：微調選單與操作體驗

- [ ] 依實際操作回饋調整登入、大廳、等待室、選關和彈窗的版面、文字、按鈕狀態及錯誤提示。
- [ ] 驗證房主/一般玩家在等待室與選關畫面的操作權限、返回/離房流程及 ESC 行為。
- [ ] 確認 1280×720 座標與不同視窗尺寸/DPI 下的顯示及滑鼠點擊位置。
- [ ] 確認選關卡片、通關標記、快捷短語輪盤及 Ping 在實際多人快照下顯示正確。

### P2：測試與整合

- [ ] 新增協定序列化/反序列化測試，涵蓋短讀寫、錯誤 magic、超長 payload 及各封包欄位。
- [ ] 增加可重複執行的建置/測試指令；目前沒有測試目錄或 `make test` target。
- [ ] 以至少兩個真實 Client 完成端對端測試：登入、開房/加入、房主啟動、操作同步、通關、退出及斷線。
- [ ] 測試無效封包、重複暱稱、滿房、未知房號、Client/Server 非正常結束等錯誤路徑。
- [ ] 記錄並修正編譯警告；目前 `make client` 成功，但 vendored `raygui.h` 有 unused-parameter warnings。
