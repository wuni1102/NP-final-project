# PIKO PARK 多人合作遊戲

以 C、Raylib 與 TCP 通訊實作的多人合作平台遊戲專題。Client 已有登入、大廳、等待室、選關與遊戲畫面；目前預設以內嵌 Mock Server 模式執行。真實 TCP Client 協定程式已建立，但 Server 尚未實作。

> **目前狀態**
> - `make client` 可建置 Client。
> - `include/client_net.h` 預設 `ENABLE_MOCK_SERVER` 為 `1`，可離線檢視 UI 及簡化版單人遊戲模擬。
> - 專案尚無 `src/server_main.c`，因此 Makefile 的 `server` target 目前無法成功建置；Mock 模式不代表多人連線已完成。
> - 尚無自動化測試或 `make test` target。手動測試方式見下方。

## 目錄與程式碼架構

```text
NP-final-project/
├── Makefile
├── README.md
├── todo.md
├── include/
│   ├── client_net.h
│   ├── client_state.h
│   ├── game_render.h
│   ├── maps.h
│   ├── protocol.h
│   └── ui_menus.h
├── src/
│   ├── client_net.c
│   ├── client_state.c
│   ├── game_render.c
│   ├── main.c
│   ├── protocol.c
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
| [`src/ui_menus.c`](src/ui_menus.c) | Raylib/raygui 登入、大廳、等待室、選關及全域提示視窗。 |
| [`src/game_render.c`](src/game_render.c) | 遊戲輸入採集、快捷短語/Ping，以及地圖、玩家、機關、鑰匙、大門和 HUD 繪製。 |

### 標頭與共享資料

| 檔案 | 職責 |
| --- | --- |
| [`include/client_net.h`](include/client_net.h) | Client 網路 API 與 `ENABLE_MOCK_SERVER` 開關。 |
| [`include/client_state.h`](include/client_state.h) | 畫面狀態列舉、玩家渲染狀態、`SharedNetBuffer` 與 `ClientContext`。 |
| [`include/protocol.h`](include/protocol.h) | Client/Server 共用封包代碼、限制、payload 結構及序列化 API。 |
| [`include/maps.h`](include/maps.h) | 1280×720 世界尺寸、碰撞尺寸、大廳配置與 6 個關卡的平台/機關初始資料。 |
| [`include/ui_menus.h`](include/ui_menus.h) | 選單模組介面。 |
| [`include/game_render.h`](include/game_render.h) | 遊戲輸入及渲染模組介面。 |
| [`third_party/raygui.h`](third_party/raygui.h) | 內嵌 raygui 4.0 單一標頭 UI 函式庫。 |
| [`third_party/raylib/`](third_party/raylib/) | 內嵌 Raylib 5.5 原始碼；建置時產生靜態函式庫。 |

Server 檔案目前尚未出現在 `src/`。Makefile 雖定義 `server` target，但它引用尚不存在的 `src/server_main.c`；請先完成 Server 再使用該 target。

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
| `make server` | **目前不可用**：缺少 `src/server_main.c`。 |

## 執行與手動測試

### 離線 Mock 模式（目前預設）

```bash
./client
```

登入畫面可以使用預設暱稱與連線欄位，或自行輸入暱稱後按 **Connect & Enter Lobby**。Mock 模式不會建立 TCP 連線，IP/Port 不會連到實際伺服器。可依序手動檢查：

1. 登入後能進入大廳，檢視模擬房間列表。
2. 建立房間後進入等待室；Mock 允許單人開始遊戲。
3. 開始遊戲並開啟關卡卡片，檢查 6 張選關卡片及地圖初始繪製。
4. 在關卡中測試 `A`/`D` 或方向鍵移動、`W`/`Space`/上方向鍵跳躍。
5. 按住 `Tab` 開啟快捷短語輪盤，或用 `1`–`6` 發送短語；按滑鼠右鍵測試 Ping。
6. 按 `Esc` 檢查關卡選單；從彈窗返回選關或離開房間。

Mock 物理是 `client_net.c` 內的簡化實作，主要用於介面與單機操作檢查；它不模擬完整的多人權威伺服器，也不代表所有關卡合作規則已完成。離線模式下按 `S` 會在大門已開時觸發模擬通關。

### 真實 TCP Client 編譯（待 Server 完成後整合）

將 [`include/client_net.h`](include/client_net.h) 中 `ENABLE_MOCK_SERVER` 改為 `0`，再重新建置：

```bash
make clean
make client
./client
```

此模式會依登入畫面輸入的 IPv4 與 Port 建立 TCP 連線，預設值為 `127.0.0.1:8888`。由於目前沒有 Server 程式，除非已有符合本專案協定的 Server 在該位址監聽，否則連線會失敗。改回離線操作時將開關設回 `1` 並重新建置。

### 測試狀態與建議驗收

目前沒有單元測試、整合測試或 `make test`。可執行 `make client` 確認編譯；之後需在有圖形環境的主機執行上述手動測試。Server 完成後，再以兩個 Client 分別連至同一 Server，驗證登入、建立/加入房間、房主權限、選關、輸入同步、通關、斷線及房間關閉等完整流程。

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
| Server → Client | `S2C_STATE_SYNC` | 伺服器 tick、玩家狀態、鑰匙/大門與機關快照。 |
| Server → Client | `S2C_LEVEL_CLEAR`, `S2C_ROOM_FORCE_CLOSED` | 通關結果與房間強制關閉通知。 |

遊戲狀態設計為由 Server 廣播權威快照、Client 負責輸入及渲染；但該 Server 行為目前仍待實作。各訊息 payload 欄位以 [`include/protocol.h`](include/protocol.h) 的結構與 [`src/protocol.c`](src/protocol.c) 的序列化順序為準。

## 地圖與關卡參數

地圖世界固定為 1280×720，座標原點在左上角，X 向右、Y 向下。`GAME_LEVELS` 和 `LOBBY_MAP` 定義於 [`include/maps.h`](include/maps.h)，包含出生點、靜態平台、鑰匙、大門和動態機關初始資料。修改地形或機關時同步檢查對應的 `platform_count`/`mechanism_count`，並以 `PLAYER_WIDTH`、`PLAYER_HEIGHT` 等常數檢查碰撞位置。

關卡目前仍需以實際遊玩調整跳躍距離、平台間距、機關觸發門檻、關卡 2 按鈕數量與選單提示；後續工作列於 [`todo.md`](todo.md)。

## 常見問題

- **`make server` 找不到 `src/server_main.c`**：這是目前尚未完成的 Server，不是 Raylib 安裝問題。
- **`./client` 無法開啟視窗**：確認主機有桌面圖形環境及 Raylib 所需的 OpenGL/X11 相依套件；WSL2 需有 WSLg/X Server。
- **使用 TCP 模式後連線失敗**：確認 `ENABLE_MOCK_SERVER` 已設為 `0`、Client 已重新建置，並且指定的 IPv4/Port 有相容 Server 正在監聽。
- **修改標頭檔後變更似乎未生效**：Makefile 的 Client target 以原始碼與 Raylib 靜態庫作為依賴，未完整追蹤所有標頭相依。可執行 `make clean && make client` 強制重建。
