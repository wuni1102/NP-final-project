# 地圖物件位置與選單介面修改說明

本文說明如何調整 PIKO PARK 的地圖物件位置、出生點、平台與選單按鈕版面。

## 一、先確認座標系統

- 視窗與遊戲世界固定為 `1280 x 720`。
- 原點 `(0, 0)` 在左上角。
- X 軸向右增加；Y 軸向下增加。
- 玩家碰撞箱是 `32 x 36`；鑰匙是 `24 x 32`；大門是 `48 x 64`。
- 目前視窗沒有縮放變換，介面座標也直接使用實際像素座標。
- 不建議只調整圖形繪製座標而不調整碰撞座標。地圖資料應同時讓 Server、Client 與碰撞判定使用同一份設定。

地圖與尺寸常數集中在 [`include/maps.h`](include/maps.h)，視窗尺寸則由 [`src/main.c`](src/main.c) 建立。

## 二、調整地圖物件位置

### 1. 修改出生點、鑰匙與大門

在 [`include/maps.h`](include/maps.h) 的 `GAME_LEVELS` 內，每關都有：

```c
spawn_x
spawn_y
spawn_spacing_x
key_x
key_y
door_x
door_y
```

調整方式：

- `spawn_x / spawn_y`：變更玩家出生點基準位置。
- `spawn_spacing_x`：變更多人出生時左右錯開的距離。
- `key_x / key_y`：變更鑰匙左上角位置。
- `door_x / door_y`：變更大門左上角位置。
- 關卡沒有鑰匙時，維持 `key_x = -100`、`key_y = -100`。
- 出生點不要放在牆壁或平台內；建議至少保留 `24 px` 左右邊界距離。

Server 初始化出生點與鑰匙、大門時會直接讀取 `GAME_LEVELS`。因此修改 `maps.h` 後，同時重建 `server` 與 `client`。

### 2. 修改靜態平台

平台資料格式為：

```c
{ x, y, w, h, required_players, required_stack }
```

例如：

```c
{ 220, 460, 540, 24, 0, 0 }
```

代表：

- 左上角座標：`(220, 460)`
- 寬度：`540 px`
- 高度：`24 px`
- 無玩家數限制
- 無疊人限制

所有關卡的平台位於 `GAME_LEVELS[level_id - 1].platforms`；大廳平台位於 [`include/maps.h`](include/maps.h) 的 `LOBBY_MAP.platforms`。

調整平台時應注意：

- 平台頂面位置是 `y`，玩家站上時的理想座標是 `y - PLAYER_HEIGHT`。
- 平台底面位置是 `y + h`。
- 牆與地板的碰撞箱會由 Server 使用，不能只改 Client 的顯示矩形。
- 六關平台數量不能超過 `MAX_STATIC_PLATFORMS`；目前上限為 `20`。
- 大廳平台數量不能超過 `MAX_LOBBY_PLATFORMS`；目前上限為 `10`。

修改後要同步：

- 更新對應關卡的 `platform_count`。
- 確認平台與出生點、鑰匙、大門沒有重疊。
- 如需保留平台互動，檢查 `required_players` 與 `required_stack`。

### 3. 修改動態機關位置與範圍

動態機關使用 `MechanismInitDef`：

```c
{ id, type, x, y, w, h, min_bound, max_bound, speed, init_value, required_players }
```

主要調整項目：

- `x / y`：初始左上角位置。
- `w / h`：碰撞與繪製尺寸。
- `min_bound / max_bound`：上下或左右移動範圍。
- `speed`：移動速度，單位為像素/秒。
- `init_value`：依機關類型設定方向、門檻或初始數值。
- `required_players`：啟動機關所需玩家數；`255` 表示全員。

例如關卡 1 的移動平台：

```c
{ 2, MECH_MOVING_PLATFORM, 1080, 580, 140, 20,
  400, 680-PLAYER_HEIGHT, 120, 1, 0 }
```

`y` 與上下移動範圍都應以平台頂面和地板高度協調，不要讓平台出現在牆壁或天花板內。

動態機關順序與數量應由以下欄位一致維護：

- `.mechanism_count`
- `mechanisms[]`
- `MAX_MECHANISMS`
- `MAX_INIT_MECHANISMS`

### 4. 各關卡的主要物件位置可在一處集中調整

在 [`include/maps.h`](include/maps.h) 可直接搜尋關卡標題：

| 關卡 | 調整重點 |
| --- | --- |
| Level 1 | 出生點、計數平台、中央掃蕩桿、鑰匙平台、大門 |
| Level 2 | 十個同步按鈕、中央平台、鑰匙停用與右下大門 |
| Level 3 | 鬼魂起始位置、鑰匙、水管目標、房間牆與平台 |
| Level 4 | 彈簧床、疊羅漢高台、風扇範圍、鑰匙與左側大門 |
| Level 5 | 起點、中層平台、上層平台、左右輔助升降板 |
| Level 6 | 右側階梯平台、鑰匙、大門及出生點 |
| Waiting Lobby | 出生點、地板、裝飾平台與左右牆 |

關卡物件會由 [`src/server_physics.c`](src/server_physics.c) 初始化與模擬，也會由 [`src/game_render.c`](src/game_render.c) 依快照繪製。

## 三、調整選單與按鈕介面

所有選單繪製與互動矩形集中在 [`src/ui_menus.c`](src/ui_menus.c)。

### 1. 登入畫面

對應 `draw_screen_login()`：

- 主標題位置：第 116–123 行附近。
- 中央卡片：目前為 `480 x 365`，座標 `(400, 215)`。
- IP、Port、暱稱欄位：目前卡片內相對座標固定為 `x_input = card.x + 170`。
- 連線按鈕：目前在卡片底部，寬度為卡片寬度減 `80`。

建議修改：

```c
Rectangle card = { ... };
Rectangle rect_ip = { ... };
Rectangle rect_port = { ... };
Rectangle rect_nick = { ... };
Rectangle btn_conn = { ... };
```

每次調整時，文字標籌與輸入框的 `x`、`y` 需要保持對齊；按鈕高度至少建議 `48 px`，以確保滑鼠與觸控點擊容易。

### 2. 大廳畫面

對應 `draw_screen_lobby()`：

- 左側房間列表：`list_panel = { 50, 95, 800, 575 }`
- 房間列：`row = { 70, 160 + i * 58, 760, 50 }`
- 右側操作面板：`side_panel = { 880, 95, 350, 575 }`
- 建房、重新整理、輸入房號、加入房間與斷線按鈕都位於右側。

房間列高度與間距必須保持一致：

```c
float row_y = 160.0f + i * 58.0f;
Rectangle row = { 70.0f, row_y, 760.0f, 50.0f };
```

若增加房間數量顯示上限，需同步檢查 `MAX_ROOMS_LIST` 與面板高度，避免列超出畫面。

### 3. 等待室與開始按鈕

對應 `draw_screen_waiting()`：

- 離開房間：`{ 24, 670, 180, 36 }`
- 房主開始提示：`{ 430, 598, 420, 62 }`
- 房主開始按鈕：`{ 840, 598, 260, 62 }`

若移動角色出生點或地板，需同步修改 [`include/maps.h`](include/maps.h) 的 `LOBBY_MAP`，不能只移動等待室的繪製平台。

房主與一般玩家要保持不同但清楚的提示：

- 房主：顯示可按 Enter 或 **START GAME**。
- 非房主：顯示等待房主的文字。
- 人數不足：顯示等待其他玩家。

### 4. 選關卡片

對應 `draw_screen_level_select()`：

```c
float card_w  = 360.0f;
float card_h  = 230.0f;
float start_x = 70.0f;
float start_y = 115.0f;
float gap_x   = 30.0f;
float gap_y   = 30.0f;
```

卡片依 `i % 3` 分欄、`i / 3` 分列，卡片總數來自 `TOTAL_LEVELS`。

若要改成兩欄：

- 調整 `col_count`、`start_x`、`card_w` 或 `gap_x`。
- 確認卡片不超過 `1280` 寬度。
- 確認第三列沒有超過 `720` 高度。
- 保留房主權限判斷 `am_i_host`；一般玩家只能瀏覽，不能點擊卡片。

卡片內文字目前使用固定位置：

- 關卡編號：`card.y + 22`
- 關卡名稱：`card.y + 68`
- 通關狀態：`card.y + 175`

變更卡片高度時應同步調整這些相對位置。

### 5. 彈窗與退出選單

對應 `draw_global_popup()`：

```c
Rectangle box = {
    (WORLD_WIDTH - 460) / 2.0f,
    (WORLD_HEIGHT - 200) / 2.0f,
    460.0f,
    200.0f
};
```

目前彈窗置中，關卡選單分為：

- **Back to Stage Select**
- **Leave & Close Room**
- **Cancel**

調整大小時應保持遮罩、標題、文字與三個按鈕之間的垂直間距。

若重新命名按鈕文字，請同步檢查對應的網路動作：

- 返回選關：`net_send_exit_level()`
- 離開房間：`net_leave_room()`
- 取消：只關閉彈窗，不送網路操作
- 房主離開：目前會將房間回到大廳並設定踢回提示

## 四、建議的統一版面方式

目前介面大量使用固定像素座標。若要調整成更容易維護的版面，可新增以下結構與常數，而不要到處直接寫數字：

```c
typedef struct {
    float x;
    float y;
    float w;
    float h;
} UiLayoutRect;
```

建議集中定義：

- `UI_GUTTER`：畫面邊距。
- `UI_CARD_GAP`：卡片間距。
- `UI_BUTTON_HEIGHT`：主要按鈕高度。
- `UI_PANEL_RADIUS`：面板圓角。
- `UI_FONT_TITLE`、`UI_FONT_BODY`：標題與內文字型大小。
- `UI_WORLD_WIDTH`、`UI_WORLD_HEIGHT`：對應世界尺寸。

不建議直接修改 `GetMousePosition()` 的座標。Raylib 的滑鼠座素座標目前直接對應固定視窗座標；若未來加入視窗縮放，應同時為按鈕矩形與滑鼠座標套用相同縮放計算。

## 五、修改後的驗收步驟

### 地圖驗收

1. 修改 [`include/maps.h`](include/maps.h)。
2. 執行：

```bash
make clean
make server
make client
```

3. 啟動 Server：

```bash
./server
```

4. 以至少兩個 Client 進入房間並選擇關卡。
5. 檢查：
   - 出生點是否站在地板上。
   - 玩家是否卡在牆內或平台內。
   - 平台頂面是否可正常承接跳躍。
   - 鑰匙與大門是否可碰到。
   - 動態機關是否被限制在預期範圍內。
   - 多人出生點是否互相重疊過度。

### 選單驗收

在 `1280 x 720` 視窗中逐一檔查：

- 登入欄位與連線按鈕不重疊。
- 房間列文字與狀態欄對齊。
- 右側操作按鈕不超出面板。
- 等待室開始按鈕只有房主可操作。
- 選關卡片六張全部可見且不超出畫面。
- 非房主卡片沒有誤觸網路動作。
- 彈窗置中，背景無法誤點。
- ESC 可正常開啟或關閉離開選單。

修改視窗尺寸、DPI 或加入縮放後，應額外驗證滑鼠點擊範圍是否與畫面上的按鈕一致。

## 六、不要只改這些文件

完整調整地圖或介面時，至少檔查：

- [`include/maps.h`](include/maps.h)：地圖資料與尺寸。
- [`src/server_physics.c`](src/server_physics.c)：實際碰撞、出生點、鑰匙與機關規則。
- [`src/game_render.c`](src/game_render.c)：遊戲物件、HUD、輪盤與快照繪製。
- [`src/ui_menus.c`](src/ui_menus.c)：選單矩形與按鈕點擊。
- [`src/main.c`](src/main.c)：視窗大小與主迴圈畫面切換。
- [`include/server_physics.h`](include/server_physics.h)：重力、跳躍、移動與風力物理常數。
- [`todo.md`](todo.md)：記錄仍需人工驗證或待完成的調整項目。
