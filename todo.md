# TODO

統一追蹤 Server、Client、關卡功能與驗收工作。`[x]` 表示已完成或已通過對應的程式/回歸檢查；`[ ]` 表示尚待實作或人工驗證。

## 已完成

### Server、連線與玩家身分

- [x] 建立 Raylib Client 及登入、大廳、等待室、選關與關卡畫面。
- [x] 建立 TCP 封包格式、逐欄位序列化與 Client 接收執行緒介面。
- [x] 實作 Server TCP 監聽、多 Client 生命週期、玩家識別與權威遊戲迴圈。
- [x] 實作大廳/房間管理、開始遊戲、選關、通關結算、錯誤回覆與斷線處理。
- [x] 實作六關 Server 規則與狀態廣播，並核對 Client/Server 協定欄位。
- [x] 建立六關地圖初始配置及內嵌 Mock 模式；`make client`、`make server` 可建置。
- [x] 收到 `S2C_ROOM_UPDATE` 時依暱稱同步房內槽位 `player_id`；離房後重置，重新加入時重新指派。

### Lobby 與多人角色物理

- [x] Lobby 依房內 `player_id` 顯示角色顏色與朝向；每個 Client 只控制自己的角色。
- [x] Lobby 同步玩家移動、跳躍、朝向、平台承接及玩家碰撞/推動。
- [x] Lobby 與遊戲內共用貓咪本體繪製邏輯；疊羅漢時不壓縮下方角色的造型或碰撞高度。
- [x] 疊羅漢時上方玩家可跳躍、被踩住的下方玩家不可跳躍；層級改變時可重新計算。
- [x] 修正靜態及動態平台上下方穿透與側邊碰撞；平台移動可承載或推動玩家。
- [x] 修正遊戲內雙向玩家推擠；左右兩個方向的 Server 物理回歸檢查均通過。
- [x] 等待室房主開始提示與 `START GAME` 按鈕移至畫面上方；一般玩家等待提示也移至上方，避免遮擋遊戲畫面。
- [x] 房主皇冠調整至暱稱上方，避免兩者重疊。
- [x] Lobby 與選關 ESC 離開彈窗的 `Leave` 與 `Cancel` 按鈕分開顯示。
- [x] 關卡開始後移除底部 `Back to Room` 按鈕；遊戲內 ESC 選單統一使用返回關卡選擇或取消，不提供直接回到 Lobby 的操作。
- [x] 關卡 1 中央計數板初始對齊中央平台，滿員後下降超過一個角色高度；左側計數板初始略高於中央平台，滿員後上升至門平台上方約兩個角色高度。

## P0：關卡功能

### 關卡 2：動態倒數與同步按鈕

- [x] 在每個 `MECH_SYNC_BUTTON` 上方顯示基礎倒數小視窗（`src/game_render.c`）：
  - `value >= 0` 時顯示剩餘毫秒換算的秒數。
  - `value < 0` 時顯示鎖定剩餘時間 `(abs(value) - 1) / 1000.0f`。
  - 依 `active_players` 區分進行中（白底）、成功（綠框 `OK`）或失敗（紅框 `FAIL`）。
- [x] 依 Server 編碼正確處理狀態：
  - 未按下：剩餘時間由 `LEVEL2_COUNTDOWN_MS` 遞減至 `0`。
  - 已按下：負值鎖定碼 `-(locked_remaining_ms + 1)`。
  - 成功 `active_players = 1`、失敗 `= 2`、進行中 `= 0`。
- [ ] 實機調整 [`include/maps.h`](include/maps.h) 的 `LEVEL2_COUNTDOWN_MS` 與 `LEVEL2_MAX_SUM_ERROR_MS`，以 2–10 人房間驗證按鈕數量與成功難度，並視需要美化倒數視窗 GUI。

## P1：關卡規則與操作提示

### 關卡 3：鬼魂視線遲滯停動與順時針箭頭 GUI

- [x] Server 端實作 `MECH_GHOST` 視線遲滯停動與順時針箭頭 API（[`src/server_physics.c`](src/server_physics.c)）：
  - `MechanismNetState.value` 低 8 bits 為方向（`0:上 / 1:下 / 2:左 / 3:右`），bit 8 為 `1` 表示停止旋轉中、`0` 表示鎖定方向移動中；旋轉間隔常數為 [`include/maps.h`](include/maps.h) 的 `LEVEL3_ARROW_INTERVAL_SEC`。
  - 全員面向鬼魂時停止並依順時針（`0 -> 3 -> 1 -> 2 -> 0`）輪轉方向；全員背對時鎖定方向直線移動；部分人面向時維持原狀態。
  - 鬼魂可拾取鑰匙並於碰觸玩家時轉交，或直接碰觸大門開啟大門；已取消自動尋路與 `MECH_GOAL_PIPE` 傳送邏輯。
- [ ] **Client GUI 交接（關卡 3 鬼魂方向箭頭）**：請 Client GUI 組員設計並繪製鬼魂頭上的上下左右方向箭頭（停止時呈現順時針切換、移動時高亮鎖定方向），並評估是否移除 [`include/maps.h`](include/maps.h) 關卡 3 地圖上不再使用的 `MECH_GOAL_PIPE`。

### 關卡 5：全員同向與操作狀態 UI

- [x] 在 `PlayerNetState.input_mask` 傳送每位玩家清理後的 4-bit 按鍵遮罩（`player_entry_size = 14` bytes），並同步更新 `src/protocol.c`、`src/client_net.c` Mock 模式與 `src/client_state.c`。
- [x] 於畫面左上角加入基礎 `W / A / S / D` 方向比例長條與 `k/N` 人數計數 HUD，並區分 `NO INPUT` / `MISMATCH` / `UNISON MOVE!` 狀態提示（`src/game_render.c`）。
- [x] 實作單一共用角色物理與全員同向規則：單人同時按左右視為無效（`0`）、僅全員純左或純右才水平移動、唯有全員同時按下跳躍才可起跳、關閉互推與疊羅漢、Client 僅繪製第一位活躍角色。
- [ ] 進一步美化關卡 5 虛擬十字操作桿與 HUD 版面（GUI 美化由組員接手）。

### 關卡 6：輪流接力跳躍

- [x] 畫面同時只顯示目前輪到操作的單一共用角色（`S2C_STATE_SYNC` 在關卡 6 僅輸出 `player_count = 1`，填入 `l6_turn_slot` 座標與 `player_id`）。
- [x] 實作單角色延遲交棒與空中接力跳躍：開局由第一位在線玩家操作，開始移動或跳躍後啟動 `LEVEL6_TURN_HOLD_SEC`（預設 `0.25f`，定義於 [`include/maps.h`](include/maps.h)）倒數，歸零後無縫切換至下一位在線玩家；每回合提供一次無論地面或空中皆可觸發的跳躍邊緣加速（不使用 `PSTATE_FROZEN`）。
- [x] 掉落峽谷時重置共用角色、鑰匙與控制權回第一位在線玩家；當前操作者離線時無縫切換下一位在線玩家。
- [ ] 實機調整 `LEVEL6_TURN_HOLD_SEC`，並於 GUI 環境驗證雙人/多人接力越過峽谷與斷線情境。

### 開啟大門後的單向進門規則（全關卡通用）

- [x] 實作通用單向進門狀態切換（`ServerPlayerPhys.prev_raw_key_mask`）：`door_open == true` 且與大門重疊時，偵測 `INPUT_KEY_DOWN` 邊緣觸發即設定 `PSTATE_IN_DOOR`（一旦進門後不可再按鍵離開，僅掉落重生或關卡重置時清除）。
- [x] 門內行為隔離：帶有 `PSTATE_IN_DOOR` 的玩家停止移動與跳躍（`vx = 0, vy = 0`）、不參與玩家互推與疊羅漢、不受掃蕩桿/電風扇/計數板計算影響。
- [x] Client 端偵測 `PSTATE_IN_DOOR` 後直接隱藏該角色（[`src/game_render.c`](src/game_render.c)），Server 端維持廣播 `PSTATE_IN_DOOR` 並在所有在線角色皆進門時觸發 `S2C_LEVEL_CLEAR`。
- [ ] 實機多人驗證單人先進門、多人輪流進門與全員進門通關流程，並於大門上擴充進門人數顯示或進門特效。

## P1：地圖、物理與體驗調整

- [ ] 依 Server 重力/跳躍參數試玩，調整六關出生點、平台間距、鑰匙/大門位置及機關速度。
- [ ] 確認 2–10 人房間的機關門檻合理；特別檢查關卡 1 `MECH_COUNT_PLATFORM`，中央板滿員下降、左側板滿員上升且人數不足時會退回初始高度。
- [ ] 關卡 2 檢查同步按鈕數量與人數需求；必要時增加至最多 10 個，並讓 Server/Client 只處理啟用按鈕。
- [x] 修正關卡 4 中央高台穿牆問題：將 [`include/maps.h`](include/maps.h) 關卡 4 中央高台 `required_stack` 設為 `0`，並移除 [`src/server_physics.c`](src/server_physics.c) 跳過 `required_stack` 碰撞的邏輯，確保靜態地形一律具備完整 X/Y 軸實體碰撞。
- [ ] 調整關卡 4 電風扇參數，避免角色卡住或被吹過天花板。
- [ ] 實際驗證碰撞箱、平台承接、跳躍高度、多人堆疊、掉落重生與動態平台隨動。
- [ ] 依操作回饋調整登入、大廳、等待室、選關和彈窗的版面、文字、按鈕狀態及錯誤提示。
- [ ] 驗證房主/一般玩家權限、返回/離房流程、ESC 行為，以及 1280×720 和不同視窗尺寸/DPI 下的顯示與點擊位置。
- [ ] 確認選關卡片、通關標記、快捷短語輪盤及 Ping 在真實多人快照下顯示正確。

## P2：測試與整合驗收

- [ ] 新增協定序列化/反序列化測試，涵蓋短讀寫、錯誤 magic、超長 payload 及各封包欄位。
- [ ] 增加可重複執行的建置/測試指令；目前沒有測試目錄或 `make test` target。
- [ ] 執行 `make clean && make server && make client`，啟動 `./server`，以至少兩個真實 Client 加入同一房間。
- [ ] 端對端驗證登入、建房/加入、房主啟動、選關、操作同步、通關、退出及斷線。
- [ ] Lobby 驗收：各視窗只控制自己的角色，且朝向、移動、跳躍、平台承接及玩家推動可跨 Client 看見。
- [ ] 遊戲驗收：房內槽位/角色顏色正確；左右雙向推擠、疊羅漢及平台碰撞不發生瞬移、壓扁或穿透。
- [ ] 關卡 2 驗收倒數、鎖定、成功與失敗狀態；關卡 5 驗收多人操作比例；關卡 6 驗收單一角色輪替及接力抵達。
- [ ] 測試無效封包、重複暱稱、滿房、未知房號，以及 Client/Server 非正常結束等錯誤路徑。
- [ ] 記錄並評估編譯警告；目前已知 Client 建置會出現 vendored `raygui.h` 的 unused-parameter warnings。
