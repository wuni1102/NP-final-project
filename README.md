# 📄 網路程式設計期末專題 — Client-Server 通訊協定規格書 (Protocol Spec v1.0)

> **架構模式**：Server-Authoritative (伺服器權威) + Client Dumb Terminal (客戶端純渲染與輸入採集)
> **傳輸協定**：Pure TCP (`AF_INET`, `SOCK_STREAM`) + `setsockopt(..., TCP_NODELAY, 1)`
> **語言與環境**：Pure C (C99/C11) + POSIX Threads (`pthread`) + Raylib / `raygui.h`

---

## 1. 封包基礎結構 (Packet Framing)

為解決 TCP 串流傳輸的**黏包 (Sticky Packet)** 與**拆包 (Partial Packet)** 問題，所有 Client 與 Server 之間傳遞的封包，皆必須遵守以下固定標頭格式：

### 1.1 固定標頭 (10 Bytes Header)
| 欄位名稱 | 型別 (C Type) | 長度 | 位元組序 | 說明 |
| :--- | :--- | :--- | :--- | :--- |
| `magic` | `uint32_t` | 4 Bytes | Network (`htonl`) | 固定魔術數字 `0x43415453` (`"CATS"`)，用於校驗封包邊界與防錯 |
| `type` | `uint16_t` | 2 Bytes | Network (`htons`) | 訊息類型代碼 (`PacketType` enum) |
| `length` | `uint32_t` | 4 Bytes | Network (`htonl`) | 後續 `Payload` 的位元組長度（不含此 10 Bytes Header） |

> ⚠️ **Client 實作注意**：Receiver Thread 必須實作 `recv_exact(int sock, void *buf, size_t len)` 迴圈讀取，確保讀滿 10 Bytes 解析出 `length` 後，再精確讀滿 `length` Bytes 的 Payload。

---

## 2. 訊息類型總覽 (Message Types)

### 2.1 Client -> Server (上行封包)
| Type ID | 名稱 | 觸發時機 | Payload 內容說明 |
| :--- | :--- | :--- | :--- |
| `0x0101` | `C2S_JOIN_LOBBY` | 連線後按下「進入大廳」 | `char nickname[16]` (以 `\0` 結尾) |
| `0x0102` | `C2S_CREATE_ROOM` | 在大廳按下「創建房間」 | 無 Payload (`length = 0`) |
| `0x0103` | `C2S_JOIN_ROOM` | 在大廳輸入房號並加入 | `uint32_t room_id` (`htonl`) |
| `0x0104` | `C2S_LIST_ROOMS` | 點擊「重新整理房間列表」 | 無 Payload (`length = 0`) |
| `0x0105` | `C2S_START_GAME` | 房主在等待室按下「開始遊戲」 | 無 Payload (`length = 0`) |
| `0x0106` | `C2S_SELECT_LEVEL` | 房主在選關畫面點擊某關卡 | `uint8_t level_id` (`1` ~ `6`) |
| `0x0107` | `C2S_INPUT_STATE` | 遊戲中 (30~60 Hz 固定發送) | 玩家按鍵遮罩、滑鼠 Ping 座標、快捷短語 ID |
| `0x0108` | `C2S_EXIT_LEVEL` | 遊戲中按下 ESC 放棄本關 | 無 Payload (`length = 0`) |

### 2.2 Server -> Client (下行封包)
| Type ID | 名稱 | 觸發時機 | Payload 內容說明 |
| :--- | :--- | :--- | :--- |
| `0x0201` | `S2C_LOGIN_OK` | 暱稱驗證通過 | `uint8_t my_player_id` (`0` ~ `9`) |
| `0x0202` | `S2C_ERROR_MSG` | 暱稱重複、房間已滿或不存在 | `uint16_t err_code` + `char msg[64]` |
| `0x0203` | `S2C_ROOM_LIST` | 回應 `C2S_LIST_ROOMS` | `uint8_t room_count` + 房間資訊陣列 |
| `0x0204` | `S2C_ROOM_UPDATE` | 有人加入/離開等待室時廣播 | `uint32_t room_id`, `uint8_t host_id`, 成員清單 |
| `0x0205` | `S2C_LEVEL_MENU` | 房主開始遊戲 / 關卡結算 / 中途退出 | `uint8_t cleared_levels[6]` (`0`:未過, `1`:已過) |
| `0x0206` | `S2C_GAME_START` | 房主選定關卡後廣播 | `uint8_t level_id` + 初始地圖/機關靜態資料 |
| `0x0207` | `S2C_STATE_SYNC` | 遊戲中 (30~60 Hz 固定廣播) | 全體玩家座標/狀態 + 機關動態狀態 + 鑰匙/大門狀態 |
| `0x0208` | `S2C_LEVEL_CLEAR` | 全員進入大門通關瞬間 | `uint8_t level_id` + `uint32_t clear_time_ms` |
| `0x0209` | `S2C_ROOM_FORCE_CLOSED`| 房內任一玩家斷線 (`recv == 0`) | `char reason[64]` (提示哪位玩家斷線) |

---

## 3. 核心遊戲封包詳細欄位定義 (In-Game Payloads)

### 3.1 `C2S_INPUT_STATE` (Client 每次發送操作)
Client 主執行緒每幀採集 Raylib 輸入，透過 Sender Thread（或非阻塞 `send`）傳給 Server：
* `uint8_t key_mask` (Bitmask 位元遮罩)：
  * `Bit 0 (0x01)`: `KEY_A` (向左移動)
  * `Bit 1 (0x02)`: `KEY_D` (向右移動)
  * `Bit 2 (0x04)`: `KEY_W` / `KEY_SPACE` (跳躍)
  * `Bit 3 (0x08)`: `KEY_S` (蹲下/互動)
* `uint8_t ping_active` (`1` 表示本幀剛按下滑鼠右鍵發出 Ping，否則 `0`)
* `int16_t ping_x`, `int16_t ping_y` (滑鼠點擊的世界座標，使用 `htons`)
* `uint8_t quick_chat_id` (`0` = 無；`1`~`6` = 對應 Tab 快捷短語，如 `1:"幫我踩頭!"`, `2:"等一下!"`)

### 3.2 `S2C_STATE_SYNC` (Server 廣播遊戲快照)
Client Receiver Thread 收到後解包寫入 `SharedBuffer`（需加 `pthread_mutex_lock`）：
* `uint32_t server_tick` (伺服器幀號，用於丟棄過期封包或計算插值)
* `uint8_t player_count` (目前房內玩家數 `N`, `1 <= N <= 10`)
* **玩家狀態陣列 `players[N]`**（每位玩家固定欄位）：
  * `uint8_t player_id` (`0`~`9`)
  * `int16_t x`, `int16_t y` (角色左上角世界座標)
  * `int8_t facing` (`1`: 面向右, `-1`: 面向左)
  * `uint8_t state_flags` (Bitmask 狀態旗標)：
    * `Bit 0 (0x01)`: `IS_GROUNDED` (是否在地面/人頭上，決定播放站立或跳躍動畫)
    * `Bit 1 (0x02)`: `IS_SQUASHED` (**被踩在頭下** -> Client 收到此旗標時，本地直接禁用跳躍輸入並顯示壓扁特效！)
    * `Bit 2 (0x04)`: `HAS_KEY` (是否正持有鑰匙)
    * `Bit 3 (0x08)`: `IN_DOOR` (是否已進入終點大門)
    * `Bit 4 (0x10)`: `IS_FROZEN` (關卡3鬼魂轉頭時被凍結狀態)
  * `uint8_t active_chat_id` (目前頭頂顯示的氣泡 ID，`0` 為不顯示)
  * `int16_t active_ping_x`, `int16_t active_ping_y` (若 `ping_timer > 0` 則顯示波紋)
* **關卡動態物件狀態**：
  * `int16_t key_x`, `int16_t key_y` (鑰匙座標；若有人持有則跟隨該玩家)
  * `uint8_t door_open` (`0`: 關閉, `1`: 開啟)
  * `uint8_t mechanism_count` (`M` 個機關)
  * **機關陣列 `mechanisms[M]`**：`uint8_t id`, `int16_t x`, `int16_t y`, `int16_t value` (例如計數板剩餘數字、移動平台目前座標、電風扇開關狀態)

---

## 4. Client 端畫面狀態機 (Client GUI State Machine)

你開發 Client 端時，建議將整個程式拆成明確的 5 個畫面狀態（`enum ClientScreenState`），收到特定封包就切換狀態：

1. `STATE_TITLE_LOGIN`：輸入 Server IP、Port、玩家暱稱 (`GuiTextBox`) -> 送出 `C2S_JOIN_LOBBY` -> 收到 `S2C_LOGIN_OK` 切換至下一狀態。
2. `STATE_LOBBY`：顯示房間列表 (`S2C_ROOM_LIST`)、輸入房號加入 (`C2S_JOIN_ROOM`) 或創建房間 (`C2S_CREATE_ROOM`) -> 收到 `S2C_ROOM_UPDATE` 切換。
3. `STATE_WAITING_ROOM`：顯示房號與目前成員名單，若 `my_player_id == host_id` 則顯示「開始遊戲」按鈕 (`C2S_START_GAME`) -> 收到 `S2C_LEVEL_MENU` 切換。
4. `STATE_LEVEL_SELECT`：顯示 6 大關卡按鈕（根據 `cleared_levels[]` 畫上通關皇冠/打勾標記），房主可點擊選關 (`C2S_SELECT_LEVEL`) -> 收到 `S2C_GAME_START` 切換。
5. `STATE_IN_GAME`：60 FPS 渲染地圖、玩家（含 Lerp 平滑插值）、Tab 快捷輪盤、滑鼠 Ping 波紋 -> 收到 `S2C_LEVEL_MENU` 返回選關，或收到 `S2C_ROOM_FORCE_CLOSED` 彈出斷線視窗並退回大廳。


---


# PIKO PARK 網路程式設計期末專題 — 開發環境建置與測試指南
**系統與環境架構、跨平台安裝步驟、編譯方式以及雙端連線驗收測試流程**。

## 1. 整體架構與環境設計理念

為確保團隊成員在不同作業系統（Ubuntu / WSL2 / macOS / Windows）下開發時，**編譯器標準、第三方圖形函式庫版本與連結參數 100% 一致**，本專案採用 **「專案內建鎖定版本原始碼（Vendored Source）＋ 跨平台 Makefile」** 架構：

1. **Client / Server 編譯目標徹底分離**：
* **Client 端 (`./client`)**：採用純 C (`-std=c11`) 結合 **Raylib 5.5** 與單一標頭檔 UI 擴充 **`raygui.h` (4.0)** 進行 60 FPS 2D 畫面渲染與大廳介面建置，並搭配 `pthread` 雙執行緒與 `pthread_mutex_t` 共享緩衝區處理非阻塞 TCP 收發。


* **Server 端 (`./server`)**：僅依賴純 C 標準函式庫與 POSIX Threads (`-lpthread`)，**完全不引入任何 `raylib.h` 或圖形相依套件**，確保能直接部署於無螢幕（Headless）之純終端機 Linux 工作站執行。




2. **第三方函式庫版本鎖定 (`third_party/`)**：
* 由於各作業系統套件庫（如 Ubuntu `apt` 與 macOS `brew`）收錄的 Raylib 版本差異極大，本專案直接將 **Raylib 5.5 原始碼**與 **`raygui.h`** 納入專案版控。
* 首次執行 `make` 時會自動於本地編譯出專屬靜態庫 `third_party/raylib/src/libraylib.a`，後續開發無需重複編譯且保證雙方 API 簽章完全相同。





### 專案目錄結構

```text
piko-park-project/
├── Makefile                    # 跨平台自動化建置腳本（自動偵測 Linux / macOS / Windows）
├── README.md                   # 本說明文件
├── include/                    # 共用標頭檔與合約定義
│   ├── protocol.h              # 雙端二進位封包格式與序列化介面
│   ├── maps.h                  # 6 大關卡 1280x720 靜態地形與機關座標
│   ├── client_state.h          # Client 狀態機、玩家色票與 Mutex 緩衝區結構
│   └── client_net.h            # Client 網路收發執行緒介面
├── src/                        # C 語言原始碼
│   ├── protocol.c              # 封包打包/解包與 readn/writen 實作
│   ├── main.c                  # Client 端進入點與 60 FPS 主迴圈
│   ├── client_state.c          # 狀態更新與座標線性插值 (Lerp)
│   ├── client_net.c            # TCP Socket 連線與背景接收執行緒
│   ├── ui_menus.c              # 大廳、等待室與選關介面 (raygui)
│   ├── game_render.c           # 遊戲關卡、貓咪與機關渲染
│   └── server_main.c           # Server 端主程式與物理判定引擎
└── third_party/                # 鎖定版本之第三方依賴
    ├── raygui.h                # raygui 4.0 單一標頭檔
    └── raylib/                 # Raylib 5.5 原始碼

```

---

## 2. 開發環境設置步驟

### 步驟一：取得專案程式碼

請所有組員將專案倉庫複製到本地端（專案內已包含 `third_party/raylib` 與 `raygui.h`，無需額外下載）：

```bash
git clone <你們的專案 Git 網址>
cd piko-park-project

```

### 步驟二：安裝作業系統底層圖形相依套件（僅需執行一次）

Raylib 編譯靜態庫時需連結作業系統底層的視窗與 OpenGL 介面，請依各自電腦的作業系統執行對應指令：

* **Ubuntu / Debian / Windows WSL2 (Linux)**：
```bash
sudo apt update
sudo apt install -y build-essential gcc make \
    libasound2-dev libx11-dev libxrandr-dev libxi-dev \
    libgl1-mesa-dev libglu1-mesa-dev libxcursor-dev libxinerama-dev

```


* **macOS**：
* 系統內建的 Xcode Command Line Tools 已包含所需的 `OpenGL`、`Cocoa` 與 `IOKit` 框架，**不需透過 Homebrew 安裝任何套件**。若系統尚未安裝編譯器，請執行：


```bash
xcode-select --install

```


* **Windows 原生環境 (MSYS2 / MinGW-w64 UCRT64 終端機)**：
```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc make

```



### 步驟三：編譯專案 (`make`)

在專案根目錄執行 `make` 指令：

```bash
make

```

* **首次編譯**：系統會自動編譯 `third_party/raylib/src/libraylib.a`（約需 15～20 秒），隨後編譯並連結出 `./client` 與 `./server` 兩個可執行檔。


* **日常開發編譯**：修改 `src/` 或 `include/` 內的程式碼後再次執行 `make`，會自動跳過已建置的 `libraylib.a`，於 **1 秒內**完成增量編譯。


* **清除指令**：
* `make clean`：僅刪除 `client` 與 `server` 執行檔（保留 `libraylib.a`）。
* `make clean-all`：連同第三方靜態庫一併清除，用於完全重新建置。



---

## 3. 環境安裝驗證與雙端測試流程

完成編譯後，請依序執行以下 3 項測試，確認編譯器、圖形視窗與本機網路迴路（Loopback）皆運作正常：

### 測試一：確認執行檔與靜態庫產出

在專案根目錄執行：

```bash
ls -lh third_party/raylib/src/libraylib.a client server

```

* **通過標準**：三個檔案皆存在且編譯過程無任何 `undefined reference` 或 `fatal error` 錯誤訊息。

### 測試二：啟動 Server 並驗證監聽埠口（Socket Listening）

開啟第一個終端機視窗，啟動伺服器（可選擇背景執行或前景觀察 Log）：

```bash
./server &

```

驗證 Server Socket 是否正常進入 `LISTEN` 狀態（依你們設定的 Port，例如 `8888` 或 `9877`）：

```bash
# Linux / WSL2 使用 ss 或 netstat：
ss -tuln | grep -E "8888|9877"

# macOS 使用 lsof：
lsof -iTCP -sTCP:LISTEN -P | grep server

```

* **通過標準**：終端機輸出顯示 `server` 行程正在監聽指定 TCP Port。



### 測試三：啟動多開 Client 驗證 GUI 渲染與連線互動

開啟第二個終端機視窗（或在原終端機啟動兩個 Client 模擬雙人同房連線）：

```bash
./client &
./client &

```

在跳出的兩個 `1280 x 720` Raylib 視窗中進行以下操作驗證：

1. **GUI 渲染與輸入框檢查**：確認畫面清晰無破圖，且能正常點擊 `raygui` 輸入框鍵入玩家暱稱與伺服器 IP (`127.0.0.1`)。


2. **大廳開房與加入房間**：Client 1 點擊建立房間後，Client 2 刷新房間列表能看見該房間並成功加入。


3. **60 FPS 畫面與按鍵同步**：進入關卡後按 `A` / `D` 左右移動與 `W` 跳躍，確認兩個視窗皆能流暢顯示兩隻貓咪的即時位置，且視窗左上角（或狀態列）能正常顯示網路延遲（RTT）數值，代表 `pthread` 背景接收執行緒與 Mutex 狀態同步運作正常。



---

## 4. 常見問題排除 (Troubleshooting)

* **Windows WSL2 執行 `./client` 時出現 `GLFW: Failed to initialize GLFW` 或無法開啟視窗**：
* 請確認 Windows 已更新至支援 **WSLg** 的版本（Windows 11 內建），並在 WSL 終端機輸入 `echo $DISPLAY` 確認輸出為 `:0`（若為空值，可執行 `export DISPLAY=:0` 後再啟動 `./client`）。


* **macOS 執行時感覺畫面解析度模糊或滑鼠點擊位置偏移**：
* 若使用 Retina 螢幕，請確認 `main.c` 初始化視窗時有正確處理邏輯解析度（`1280 x 720`）與螢幕 DPI 縮放比例（`GetWindowScaleDPI()`），避免滑鼠右鍵 Ping 標記座標偏移。




* **編譯 Server 時出現找不到 `raylib.h**`：
* 請檢查 `server_main.c` 引入的標頭檔（如 `protocol.h`、`maps.h`）是否誤引入了 `raylib.h` 或 `client_state.h`。Server 端應維持純 C 實作，不依賴任何圖形標頭檔。


---

 **PIKO PARK Client 端與雙端整合的完整分階段測試流程**，依序從「編譯與環境確認」→「離線單機模擬驗證」→「真實雙端多人連線與異常處理驗收」進行：

---

### 階段一：編譯與環境就緒檢查

1. **確認第三方依賴與目錄結構**：在專案根目錄檢查 `include/`、`src/` 與 `third_party/` 檔案是否齊全：
```bash
ls -lh third_party/raygui.h third_party/raylib/src/raylib.h Makefile

```


* **通過標準**：三個路徑皆存在且無錯誤提示。




2. **執行 Client 編譯**：
```bash
make client

```


* **通過標準**：首次編譯會先建置 `third_party/raylib/src/libraylib.a`，隨後產出 `./client` 執行檔，終端機無 `error` 或 `undefined reference` 訊息。





---

### 階段二：離線單機模擬驗證（Mock Server 模式）

在隊友的 Server 尚未啟動前，先利用 `include/client_net.h` 預設的 `#define ENABLE_MOCK_SERVER 1` 驗證所有 UI 狀態機、6 大關卡地圖渲染與本機操作回饋：

1. **啟動程式與登入畫面 (`SCREEN_TITLE_LOGIN`)**：
* 執行 `./client`，確認跳出 `1280 x 720` 視窗且畫面無破圖。


* 測試清空 `Nickname` 輸入框並點擊 **Connect & Enter Lobby**，確認最上層跳出半透明遮罩與 `Notice` 錯誤彈窗。


* 關閉彈窗並輸入暱稱後點擊連線，確認畫面切換至遊戲大廳。




2. **大廳與等待室 (`SCREEN_LOBBY` → `SCREEN_WAITING_ROOM`)**：
* 確認大廳列表顯示模擬房間 `#1001` 與 `#1002`。


* 點擊 **Create New Room**，確認進入等待室、貓咪頭像旁顯示金色皇冠與 `(HOST)` 標記，且右下角 **START GAME >>** 按鈕可點擊。




3. **6 大關卡選關與關卡內互動 (`SCREEN_LEVEL_SELECT` → `SCREEN_IN_GAME`)**：
* 點擊 **START GAME >>** 進入 3x2 關卡卡片畫面，依序點選 Stage 1 ~ Stage 6 確認所有靜態平台、鑰匙、大門與 8 種動態機關位置皆正常繪製。


* 在關卡內驗證以下操作：
* **移動與跳躍**：按 `A`/`D` 或方向鍵左右移動、`W` 或 `Space` 跳躍，碰撞平台無穿透。


* **快捷短語輪盤**：按住 `Tab` 顯示六方位圓形選單，滑鼠點擊或直接按數字鍵 `1~6`，確認貓咪頭頂跳出對應對話氣泡且不會無限重複觸發。


* **Mouse Ping**：在畫面任意處點擊滑鼠右鍵，確認該座標出現擴散圓環波紋特效。


* **鑰匙與通關紀錄**：碰觸鑰匙後鑰匙跟隨貓咪移動，觸碰終點大門使大門變為 `OPEN` 狀態，按 `S` 鍵觸發模擬通關，確認顯示 `LEVEL CLEAR!` 橫幅並返回選關畫面，該關卡卡片右上角出現通關皇冠標記。


* **ESC 退出關卡**：在關卡中按 `ESC`，確認視窗不會直接關閉，而是返回選關畫面。







---

### 階段三：切換真實 TCP 模式與雙端連線驗收

當 Server 端程式碼完成後，進行真實多開與異常斷線測試：

1. **關閉 Mock 模式並重新編譯雙端**：
* 將 `include/client_net.h` 中的 `#define ENABLE_MOCK_SERVER 1` 改為 `0`。


* 在專案根目錄執行 `make all server`，產出真實連線版 `./client` 與 `./server`。




2. **啟動 Server 並確認 TCP 監聽狀態**：
* 在第一個終端機啟動 `./server`，並開啟另一終端機檢查 Port 監聽（依設定的 Port，如 `8888`）：



```bash
ss -tuln | grep 8888   # Linux / WSL2
lsof -iTCP -sTCP:LISTEN -P | grep server   # macOS

```

* **通過標準**：顯示 `server` 行程處於 `LISTEN` 狀態。



3. **多開 Client 同步與權限驗證**：
* 同時啟動兩個 Client 視窗（`./client & ./client &`），分別以不同暱稱連線至 `127.0.0.1`。


* **重複暱稱測試**：嘗試用相同暱稱登入第二個 Client，確認收到 `S2C_ERROR_MSG` 並跳出全域通知彈窗。


* **房主權限隔離**：Client 1 創建房間後，Client 2 刷新列表並點擊該房間加入；確認 Client 1 畫面有 **START GAME** 按鈕，而 Client 2 僅顯示 `Waiting for Host to start the game...`。


* **即時座標插值與雙人協作**：進入關卡後同時操作兩隻貓咪跳躍、踩踏計數板或同步按鈕，確認對方貓咪移動平滑（Lerp 插值生效，無明顯卡頓或瞬移抖動）。




4. **異常斷線與強制關房測試 (`S2C_ROOM_FORCE_CLOSED`)**：
* 在遊戲進行中直接關閉 Client 2 視窗（或 `Ctrl+C` 強制終止 `./server`）。


* **通過標準**：存活的 Client 端 `net_receiver_thread` 偵測到 `proto_readn() <= 0` 或收到 `S2C_ROOM_FORCE_CLOSED` 封包，畫面立即跳出斷線原因彈窗並安全退回初始畫面，無 Segmentation Fault 或執行緒卡死。