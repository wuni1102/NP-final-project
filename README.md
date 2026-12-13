# PIKO PARK 多人合作遊戲

以 C、Raylib 與 TCP 通訊實作的多人合作平台遊戲專題。Client 提供登入、大廳、等待室、選關與六個關卡；Server 使用權威式物理模擬與房間管理。

> **目前狀態**
> - `make client` 可建置 Client；`make server` 可建置無 Raylib 相依的純 C Authoritative Multi-Room Server。
> - `include/client_net.h` 預設 `ENABLE_MOCK_SERVER` 為 `0`，使用 TCP 連接 Server；Mock 模式可切換為 `1`，用於離線 UI 檢視。
> - 房間 `player_id` 同步、關卡 2 按鈕倒數 UI、通用單向進門機制（`PSTATE_IN_DOOR`）、關卡 5 單一共用角色與 `input_mask` 操作比例 HUD，以及關卡 6 單角色延遲交棒空中接力皆已實作；後續 GUI 美化、數值微調與端對端驗收列於 [`todo.md`](todo.md)。
> - 最新介面修正包含等待室提示移至畫面上方、房主皇冠避開暱稱、離開彈窗按鈕分開，以及關卡內統一使用 ESC 選單；詳見 [`changelog.md`](changelog.md)。
> - 關卡 1 兩個計數板皆以兩位玩家作為啟動門檻；關卡 2 失敗後全員重生並重設計時，畫面頂端顯示累計時間及人數門檻；關卡 3 鬼魂移動會受靜態平台阻擋，持鑰匙由上方進入水管會開門並消失；關卡 4 右側無地板，墜落後重生。

## 目錄與程式碼架構

```text
NP-final-project/
├── Makefile
├── README.md
├── changelog.md
├── todo.md
├── include/
│   ├── client_net.h
│   ├── client_state.h
│   ├── game_render.h
│   ├── maps.h
│   ├── protocol.h
│   ├── server_physics.h
│   ├── server_state.h
│   └── ui_menus.h
├── src/
│   ├── client_net.c
│   ├── client_state.c
│   ├── game_render.c
│   ├── main.c
│   ├── protocol.c
│   ├── server_main.c
│   ├── server_physics.c
│   ├── server_room.c
│   └── ui_menus.c
└── third_party/
    ├── raygui.h
    └── raylib/
```

### 專案程式碼

| 檔案 | 職責 |
| --- | --- |
| [`src/main.c`](src/main.c) | Client 進入點；建立 1280×720 視窗，初始化模組，執行 60 FPS 主迴圈並依畫面狀態呼叫 UI/遊戲繪製。 |
| [`src/client_net.c`](src/client_net.c) | Client 網路介面。Mock 模式提供本機房間與簡化物理；TCP 模式建立 socket、接收執行緒、封包分派與發送操作。 |
| [`src/client_state.c`](src/client_state.c) | 管理 `ClientContext`、畫面轉換、Mutex 保護的網路共享資料、遊戲快照同步與玩家座標插值。 |
| [`src/protocol.c`](src/protocol.c) | 封包框架、完整 TCP 讀寫及各類 Client/Server payload 的逐欄位序列化/反序列化。 |
| [`src/server_main.c`](src/server_main.c) | Server 進入點；TCP Listen (`SO_REUSEADDR`/`TCP_NODELAY`/`SIGPIPE` 忽略)、Client Reader Thread 與大廳登入分派。 |
| [`src/server_room.c`](src/server_room.c) | 無限多房生命週期管理、獨立 Room Thread (60 Hz `clock_nanosleep`) 與斷線強制關閉保護。 |
| [`src/server_physics.c`](src/server_physics.c) | 60 Hz X/Y 分離 AABB 碰撞、雙向玩家推擠、動態平台碰撞、Parent-Child Stacking Tree 疊羅漢與 6 大關卡 `ILevelRules` 策略。 |
| [`src/ui_menus.c`](src/ui_menus.c) | Raylib/raygui 登入、大廳、等待室、選關及全域提示視窗。 |
| [`src/game_render.c`](src/game_render.c) | 遊戲輸入採集、快捷短語/Ping，以及地圖、玩家、機關、鑰匙、大門和 HUD 繪製。 |

### 標頭與共享資料

| 檔案 | 職責 |
| --- | --- |
| [`include/client_net.h`](include/client_net.h) | Client 網路 API 與 `ENABLE_MOCK_SERVER` 開關。 |
| [`include/client_state.h`](include/client_state.h) | 畫面狀態列舉、玩家渲染狀態、`SharedNetBuffer` 與 `ClientContext`。 |
| [`include/protocol.h`](include/protocol.h) | Client/Server 共用封包代碼、限制、payload 結構及序列化 API。 |
| [`include/maps.h`](include/maps.h) | 1280×720 世界尺寸、碰撞尺寸、大廳配置、關卡 2/關卡 6 可調參數與 6 個關卡的平台/機關初始資料。 |
| [`include/server_physics.h`](include/server_physics.h) | Server 關卡策略模式介面 (`ILevelRules`) 與物理模擬 API。 |
| [`include/server_state.h`](include/server_state.h) | Server 全域大廳狀態、雙層 ID (`conn_id`/`slot_id`)、房間狀態機與執行緒同步結構。 |
| [`include/ui_menus.h`](include/ui_menus.h) | 選單模組介面。 |
| [`include/game_render.h`](include/game_render.h) | 遊戲輸入及渲染模組介面。 |
| [`third_party/raygui.h`](third_party/raygui.h) | 內嵌 raygui 4.0 單一標頭 UI 函式庫。 |
| [`third_party/raylib/`](third_party/raylib/) | 內嵌 Raylib 5.5 原始碼；建置時產生靜態函式庫。 |

## 環境建置

目前建置指令以 Linux/POSIX 環境為主。Linux 桌面環境需要 GCC、Make 與 Raylib 使用的 X11/OpenGL/音效開發套件；無圖形介面的主機可編譯，但不能直接開啟 Client 視窗。

### Ubuntu / Debian / WSL2

```bash
sudo apt update
sudo apt install -y build-essential gcc make \
  libasound2-dev libx11-dev libxrandr-dev libxi-dev \
  libgl1-mesa-dev libglu1-mesa-dev libxcursor-dev libxinerama-dev
```

WSL2 執行 GUI Client 需有可用的 WSLg/X Server 圖形環境。

### 取得程式碼與建置

```bash
cd NP-final-project
make client
```

`make`/`make all` 預設建置 Client；首次建置會先從內嵌的 Raylib 原始碼產生 `third_party/raylib/src/libraylib.a`。目前驗證過的建置環境為 Linux。Makefile 雖含 macOS/Windows 的連結分支，但本專案使用 POSIX socket/thread 標頭，其他平台尚未完整驗證或保證可用。

常用目標：

| 指令 | 說明 |
| --- | --- |
| `make client` | 建置 Client。 |
| `make` 或 `make all` | 建置 Raylib 靜態庫與 Client。 |
| `make clean` | 移除 `client`/`server` 執行檔。 |
| `make clean-all` | 執行 `clean`，並呼叫 Raylib 的 clean。 |
| `make server` | 建置純 C Authoritative Multi-Room Server（不依賴 Raylib）。 |

## 執行與手動測試

### 啟動 Authoritative Server（Headless Linux 可直接執行）

```bash
make server
./server        # 預設監聽 Port 8888
./server 9000   # 或透過命令列參數指定 Port
```

### 離線 Mock 模式（選用）

需要離線檢視 UI 時，將 [`include/client_net.h`](include/client_net.h) 的 `ENABLE_MOCK_SERVER` 設為 `1`，重建 Client；恢復多人連線時設回 `0`。

```bash
./client
```

登入畫面可以使用預設暱稱與連線欄位，或自行輸入暱稱後按 **Connect & Enter Lobby**。Mock 模式不會建立 TCP 連線，IP/Port 不會連到實際伺服器。可依序手動檢查：

1. 登入後能進入大廳，檢視模擬房間列表。
2. 建立房間後進入等待室；Mock 允許單人開始遊戲。
3. 開始遊戲並開啟關卡卡片，檢查 6 張選關卡片及地圖初始繪製。
4. 在關卡中測試 `A`/`D` 或方向鍵移動、`W`/`Space`/上方向鍵跳躍。
5. 按住 `Tab` 開啟快捷短語輪盤，或用 `1`–`6` 發送短語；按滑鼠右鍵測試 Ping。
6. 在等待室確認房主開始提示與按鈕位於畫面上方，不會遮擋角色或地圖。
7. 確認房主皇冠位於暱稱上方；離開 Lobby 或選關的 ESC 彈窗中，`Leave` 與 `Cancel` 按鈕彼此分開且不重疊。
8. 按 `Esc` 檢查關卡選單；關卡中只能返回關卡選擇或取消，不提供直接回到 Lobby 的操作。
9. 確認關卡 1 兩個計數板皆須兩人啟動；關卡 2 檢查頂端累計時間與 `玩家數 × 0.5 秒` 門檻，失敗提示後所有玩家重生且按鈕計時重設。
10. 關卡 3 讓鬼魂朝平台移動，確認碰撞後不會穿越；關卡 4 從右側高台落下，確認角色重生至出生點。

Mock 物理是 `client_net.c` 內的簡化實作，主要用於介面與單機操作檢查；它不模擬完整的多人權威伺服器，也不代表所有關卡合作規則已完成。離線模式下按 `S` 會在大門已開時觸發模擬通關；真實 TCP 模式下則由 Server 執行通用單向進門（`INPUT_KEY_DOWN` 邊緣觸發進入並鎖定 `PSTATE_IN_DOOR`）與全員進門通關判定。

### 真實 TCP 多人模式（預設）

啟動 Server 後，預設設定即可使用 TCP 連線：

```bash
make clean
make client
./client
```

Client 依登入畫面輸入的 IPv4 與 Port 建立 TCP 連線，預設值為 `127.0.0.1:8888`。請確認有相容 Server 正在該位址與 Port 監聽。

### 測試狀態與建議驗收

目前沒有專案內建的單元測試、整合測試或 `make test`。最近一次驗證以 `make clean && make client && make server` 建置成功，並以 Server 物理步進檢查左右雙向推擠。圖形與多人行為仍需在有 GUI 環境中，以兩個 Client 連至同一 Server，手動驗證登入、房間、玩家推擠、動態平台、關卡流程及斷線處理。

## 程式運行流程

1. `main()` 建立 Raylib 視窗並呼叫 `client_state_init()`、`ui_menus_init()`、`game_render_init()`。
2. 主迴圈每幀呼叫 `client_state_sync_from_net()`：短暫鎖定 `net_mutex`，將 Receiver Thread 寫入的資料複製至主執行緒狀態，處理畫面切換、遊戲快照、提示訊息與座標插值。
3. Client 依 `ClientScreenState` 繪製登入、大廳、等待室、選關或遊戲畫面。
4. 遊戲畫面中 `update_ingame_input()` 收集按鍵與一次性事件並呼叫網路 API 發送；Mock 模式則在本機執行簡化模擬並更新相同的狀態緩衝區。
5. TCP 模式的 Receiver Thread 讀取 Server 封包、解碼並呼叫 `client_netbuf_on_*()`，以 Mutex 將結果交給主迴圈；主執行緒不直接繪製網路執行緒資料。
6. 關閉視窗時呼叫 `net_disconnect()`、`client_state_destroy()` 並釋放視窗資源。

## Client / Server 溝通方式

### 傳輸與封包邊界

- 傳輸層為 IPv4 TCP (`SOCK_STREAM`)；Client TCP 模式會嘗試設定 `TCP_NODELAY`。
- 每個封包由 **10-byte header** 與可變長度 payload 組成：
  - `magic`: 4 bytes，網路位元組序，固定 `0x43415453`（`CATS`）。
  - `type`: 2 bytes，網路位元組序，代表 `PacketType`。
  - `length`: 4 bytes，網路位元組序，payload 位元組數，最大 `4096` bytes。
- TCP 是位元組串流，不保證一次 `read()` 就讀到完整封包。`proto_readn()`/`proto_writen()` 負責完整讀寫；接收端先讀滿 header、驗證後再按 `length` 讀取 payload。
- Payload 由 `protocol.c` 逐欄位編碼，避免直接傳送含 padding 的 C struct；多位元組整數使用 network byte order。
- `protocol.h` 是雙端協定合約。Server 必須使用相同的封包代碼、欄位順序、長度與 byte order。

### 訊息方向

| 方向 | 類型 | 用途 |
| --- | --- | --- |
| Client → Server | `C2S_JOIN_LOBBY` | 以暱稱登入。 |
| Client → Server | `C2S_CREATE_ROOM`, `C2S_JOIN_ROOM`, `C2S_LIST_ROOMS`, `C2S_LEAVE_ROOM` | 建立/加入/列出/離開房間。 |
| Client → Server | `C2S_START_GAME`, `C2S_SELECT_LEVEL`, `C2S_EXIT_LEVEL` | 開始遊戲、選關與離開關卡。 |
| Client → Server | `C2S_INPUT_STATE` | 傳送方向/跳躍等按鍵遮罩、Ping 座標及快捷短語 ID。 |
| Server → Client | `S2C_LOGIN_OK`, `S2C_ERROR_MSG` | 登入結果與錯誤訊息。 |
| Server → Client | `S2C_ROOM_LIST`, `S2C_ROOM_UPDATE` | 房間列表與房間成員/房主資訊。 |
| Server → Client | `S2C_LEVEL_MENU`, `S2C_GAME_START` | 已通關關卡及開始關卡通知。 |
| Server → Client | `S2C_STATE_SYNC` | 伺服器 tick、玩家狀態（含 `14` bytes 玩家快照與 `input_mask`）、鑰匙/大門與機關快照。 |
| Server → Client | `S2C_LEVEL_CLEAR`, `S2C_ROOM_FORCE_CLOSED` | 通關結果與房間強制關閉通知。 |

遊戲狀態由 Server 的獨立 Room Thread 以 60 Hz 步進並廣播權威快照、Client 負責輸入及渲染。各訊息 payload 欄位以 [`include/protocol.h`](include/protocol.h) 的結構與 [`src/protocol.c`](src/protocol.c) 的序列化順序為準。其中 `PlayerNetState` 新增 1 byte 欄位 `input_mask`（清理後的 `INPUT_KEY_*` 4-bit 遮罩，若同時按下左與右則清除左右 bit），`S2C_STATE_SYNC` 每位玩家的序列化長度更新為 **14 bytes**。

### Multi-Room `slot_id` 分配規範

Server 採用雙層 ID 生命週期解耦，支援無限多房並行（單房最多 10 人）：

1. **大廳層級 (`conn_id`)**：Client 送出 `C2S_JOIN_LOBBY` 且暱稱非空白、未與在線玩家重複時，Server 配發全域唯一 `conn_id`，將狀態設為 `CLIENT_STATE_LOBBY`，回傳 `S2C_LOGIN_OK`（`my_player_id` 為佔位值 `0`，此時尚未進入房間）並立即下發 `S2C_ROOM_LIST`。
2. **房間層級 (`slot_id`: `0 ~ 9`)**：當玩家 `C2S_CREATE_ROOM` 或 `C2S_JOIN_ROOM` 時，從該房間獨立的 `0 ~ 9` 槽位池配發**最小可用槽位**作為該成員於房內的 `player_id`（同時對應 Client 端 `PLAYER_CAT_COLORS` 貓咪顏色），並廣播 `S2C_ROOM_UPDATE` 給全房成員。
3. **房間狀態機與房主權限**：`host_slot`（`S2C_ROOM_UPDATE.host_id`）專屬 `C2S_START_GAME`、`C2S_SELECT_LEVEL`、`C2S_EXIT_LEVEL` 權限；若房內任一成員 Socket 斷線或發生協定錯誤，立即向其餘成員發送 `S2C_ROOM_FORCE_CLOSED`、保留其餘成員 TCP 連線退回大廳並推播更新後的 `S2C_ROOM_LIST`。

### 關卡 2 `MechanismNetState` 倒數編碼 API

關卡 2（Time Sync）的可調整參數定義於 [`include/maps.h`](include/maps.h)：
- `LEVEL2_COUNTDOWN_MS`（暫定 `10000`）：按鈕初始倒數毫秒數。
- `LEVEL2_MAX_SUM_ERROR_MS_PER_PLAYER`（`500`）：總和通過門檻為房間玩家數 × 500 毫秒。
- 地圖共預置 10 個 `MECH_SYNC_BUTTON`（上層平台 5 個、下層地板 5 個），開局依房內人數 $N$ 啟用前 $N$ 個（`mechanism_count = N`）。

`S2C_STATE_SYNC` 中各 `MECH_SYNC_BUTTON` 欄位定義如下：
- `MechanismNetState.value >= 0`：按鈕尚未踩下（紅燈倒數中），數值為剩餘毫秒數（由 `LEVEL2_COUNTDOWN_MS` 遞減至 `0`）。
- `MechanismNetState.value < 0`：玩家踩下按鈕瞬間鎖定剩餘時間並轉綠燈，編碼為 `-(locked_remaining_ms + 1)`（例如剩 `250 ms` 踩下則 `value = -251`；壓在 `0 ms` 則 `value = -1`）。
- `MechanismNetState.active_players`：本輪挑戰狀態（`0` = 倒數進行中、`1` = 挑戰成功已開門、`2` = 挑戰失敗；顯示 1.0 秒後全員重生並重設按鈕倒數）。

### 通用單向進門規則（全關卡）

- 當 `door_open == 1` 時，玩家角色與終點大門矩形重疊且觸發下鍵邊緣（`(raw_key_mask & INPUT_KEY_DOWN) && !(prev_raw_key_mask & INPUT_KEY_DOWN)`），Server 即為該玩家加上 `PSTATE_IN_DOOR`。
- 一旦進入門內後不可再按鍵離開門（僅於掉落重生或關卡重置時清除 `PSTATE_IN_DOOR`）。
- 門內玩家停止移動與跳躍（`vx = 0, vy = 0`）、不參與互推與疊羅漢、亦不受掃蕩桿或電風扇影響；Client 端以半透明與頭頂 `"IN DOOR"` 標記顯示。當場上所有在線角色皆進入門內時觸發 `S2C_LEVEL_CLEAR`。

### 關卡 5（單一共用角色 + 全員同向）

- 場上僅模擬一隻共用物理角色（以第一位在線槽位計算位置、速度與面向後同步給全房玩家，並關閉玩家互推與疊羅漢；Client 僅繪製第一位活躍角色）。
- 只有當所有在線玩家同時輸入純左（`-1`）或同時輸入純右（`+1`）時共用角色才水平移動；單一玩家同時按左右視為無效（`0`），方向不一致或無輸入時水平速度為 `0`。跳躍維持只要任一玩家在地面按下即可觸發。
- 每位玩家的 `PlayerNetState.input_mask` 保留各自清理後的按鍵遮罩，Client 於左上角 HUD 顯示 `W / A / S / D` 操作比例長條、`k/N` 計數與 `NO INPUT` / `MISMATCH` / `UNISON MOVE!` 狀態。

### 關卡 6（單角色延遲交棒空中接力）

- 關卡參數定義於 [`include/maps.h`](include/maps.h)：`LEVEL6_TURN_HOLD_SEC`（預設 `0.25f`，開始操作後維持控制權的延遲秒數）。
- 場上僅維持一位共用角色，`S2C_STATE_SYNC` 在關卡 6 僅輸出 `player_count = 1`（`players[0]` 填入當前操作者 `l6_turn_slot` 的 `player_id` 與座標，實現無縫換色與交棒），不使用 `PSTATE_FROZEN`。
- 當前操作者每次輪次內可使用一次跳躍邊緣觸發（無論地面或空中皆賦予 `PHYS_JUMP_VELOCITY`，支援跨峽谷空中接力）；一旦開始移動或跳躍即啟動 `l6_hold_timer = LEVEL6_TURN_HOLD_SEC`，歸零後自動交棒給下一位在線玩家。若角色掉落深淵，重置位置、鑰匙與控制權回第一位在線玩家。

## 地圖與關卡參數

地圖世界固定為 1280×720，座標原點在左上角，X 向右、Y 向下。`GAME_LEVELS`、`LOBBY_MAP` 與關卡可調巨集（`LEVEL2_COUNTDOWN_MS`、`LEVEL2_MAX_SUM_ERROR_MS_PER_PLAYER`、`LEVEL6_TURN_HOLD_SEC`）皆定義於 [`include/maps.h`](include/maps.h)，包含出生點、靜態平台、鑰匙、大門和動態機關初始資料。修改地形或機關時同步檢查對應的 `platform_count`/`mechanism_count`，並以 `PLAYER_WIDTH`、`PLAYER_HEIGHT` 等常數檢查碰撞位置。

關卡目前仍需以實際遊玩調整跳躍距離、平台間距、機關觸發門檻、關卡 2 按鈕數量與選單提示；後續工作列於 [`todo.md`](todo.md)。

## 常見問題

- **`make server` 失敗**：確認在專案根目錄執行，並檢查 GCC 與 Make 是否安裝。
- **`./client` 無法開啟視窗**：確認主機有桌面圖形環境及 Raylib 所需的 OpenGL/X11 相依套件；WSL2 需有 WSLg/X Server。
- **使用 TCP 模式後連線失敗**：確認 `ENABLE_MOCK_SERVER` 已設為 `0`、Client 已重新建置，並且指定的 IPv4/Port 有相容 Server 正在監聽。
- **修改標頭檔後變更似乎未生效**：Makefile 的 Client target 以原始碼與 Raylib 靜態庫作為依賴，未完整追蹤所有標頭相依。可執行 `make clean && make client` 強制重建。
