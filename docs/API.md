# shared_mixer C API v1

[標頭](../include/shared_mixer.h) 與[實作](../src/shared_mixer.cpp) 已可[建置及連結](../README.md)。依 [設計](DESIGN.md) 與 [RMP 分工](RMP.md)，只接收作品效果完成後的立體聲。兩端共用設定、平滑與保護，分離與交錯入口免宿主轉排。以下數值是 v1 規格，不是[試作](EVIDENCE.md)的量測保證。

## 建立與所有權

```c
#include "shared_mixer.h"
sm_status open_player(sm_mixer **out) {
    sm_settings initial = SM_SETTINGS_DEFAULT;
    return sm_create(SM_API_VERSION, 48000, 4096, 0, &initial, out);
}
```

- `sm_library_version()` 回傳庫編譯時的 `SM_LIBRARY_VERSION`（`0x00MMmmpp`），任何執行緒皆可呼叫。與標頭巨集比對，可發現連結到過期的二進位檔；它和 API、設定版本分開。
- `out` 必填，先寫 NULL。先比對 API 版本，再讀 `initial` 首欄設定版本，版本相符才讀其餘欄位。兩者各自精確匹配，否則 `SM_ERR_VERSION`。v1 凍結布局與簽名；持久化按欄位存設定及版本，不存結構記憶體或實例。
- 取樣率 44100、48000 或 96000 Hz；`max_frames` 1–65536；`full_bypass` 只收 0 或 1。建立時檢查所有容量運算及後端限制，不能讓後端偷偷套預設值。失敗回收部分資源，不交付半成品。
- 建立時配置並初始化所有工作區、延遲線與切換所需狀態，包含預設關閉的效果。只在非即時端建立、銷毀；`sm_destroy(NULL)` 無作用。除離線 `sm_measure_lufs` 與 `sm_meter_*` 外，其餘呼叫不配置、不釋放、不等鎖、不做 I/O。C++ 例外不得跨界，建立須能攔截配置失敗。
- 每條播放或離線串流獨占一個實例，含查詢在內不可並行或重入。宿主在音訊區段邊界依序送入快照；庫複製設定，不保留宿主指標。更換取樣率、容量或旁路模式須另建實例，安全交接後才回收舊實例。

## 設定與訊號

`initial`、`target` 都是完整快照，含旁路也要驗證。所有浮點欄位必須有限，範圍含端點；整份通過才接受，拒絕時保留原設定、進度與聲音狀態。

| 欄位 | 範圍 | 預設 |
|---|---|---|
| `version` | `SM_SETTINGS_VERSION`（2；舊版 1 快照仍接受，見下方天花板一節） | 2 |
| `eq_db[10]` | 各 −12 至 +12 dB；依序 31.25、62.5、125、250、500、1000、2000、4000、8000、16000 Hz | 全 0 |
| `reverb_mix` | 0–1，乾至濕 | 0 |
| `width` | 0–2，中側訊號的側聲倍率 | 1 |
| `crossfeed` | 0 關、1 開，固定 libbs2b 預設檔（700 Hz、4.5 dB） | 0 |
| `master_gain` | 線性倍率 0–2 | 1 |
| `output_ceiling_db` | 輸出天花板 −6.0 至 0.0 dBFS（v2，尾端欄位） | 0 |

受保護路徑：非有限樣本歸零、有限輸入限制在 ±16 → EQ → 殘響 → 寬度 → 選用耳機串音 → 曲目增益 → 主音量 → 一次保護限幅 → 最後硬上限 ±1。串音不得提前硬截斷。關閉聆聽效果仍有主音量、保護和延遲。音量 0 不代表曲終。

初值立即生效。`sm_set_settings` 從下一輸入幀起按幀平滑，10 ms（幀數向上取整）到達目標；主音量線性漸變，效果切換須平滑過渡，不能直接跳換係數。中途改值從當下狀態續接，未變目標不重啟；不得依呼叫長度重算時程。排空時繼續推進。

`sm_update_settings` 給排空期間改設定用，例如尾音還在響時調音量或 EQ。它的驗證、錯誤碼和平滑與 `sm_set_settings` 相同；唯一差別是排空中接受，`sm_set_settings` 仍回 `SM_ERR_STATE`。非排空時兩者等效。限制：

- 排空總長上限仍是 D+T。排空完成後呼叫仍回 `SM_OK`，但不會重新排空；設定在 `sm_reset` 後生效。
- 主音量減到 0 會讓排空提早完成。完成後調回音量，不會恢復尾音。
- 排空中不接受 `sm_set_track_loudness`，維持 `SM_ERR_STATE`。

`full_bypass=1` 成功處理時逐位元原樣通過，含 NaN、超幅與負零，不淨化、不套任何效果、音量或保護，延遲與尾音皆零。設定仍可更新但不作用。不可作為故障退路。

### 輸出天花板（真峰值）

天花板是 v2 在 `sm_settings` 尾端追加的 `output_ceiling_db`（−6.0 至 0.0 dBFS，含端點）：

- **v1 快照仍可用**：`version == 1` 的結構不含此欄位（呼叫端配置較小的結構），庫視為 0.0，不讀取不存在的欄位；其餘版本回 `SM_ERR_VERSION`，超界或非有限回 `SM_ERR_ARGUMENT`，不默默夾限、不改預設值，拒絕時保留原設定。
- **預設 0 與舊版逐位元相同**：0.0（線性 1.0）時整條乘除路徑跳過，輸出與加入此欄位前逐位元相同（互通測試雜湊不變，見 [量測依據](EVIDENCE.md)）。
- **天花板 < 0 時啟用真峰值偵測**：訊號先除以天花板線性值 `c` 再進限幅器，限幅器自身的 `outputLimit` 永遠是 1.0（在前級域把樣本峰值壓到 1，乘回 `c` 即天花板）；之後乘回 `c` 與偵測增益，最後硬夾限在 ±`c`，所以任何樣本都不超過天花板。偵測增益只補「真峰值超出樣本峰值」的那一段相對比值，不會再與主限幅器重複壓縮。偵測在過取樣域運作：48 kHz 以下 4 倍、96 kHz 2 倍，內插係數與 `sm_meter_read` 同一組（49-tap Hann 窗 sinc），包絡沿用主限幅器同一套結構與參數（5 ms attack、50 ms release、通道連動）。天花板 ≥ 0 的預設路徑不做這些運算；樣本與真峰值都低於天花板的訊號，偵測增益為 1，在天花板 −1 與 0 之下輸出逐位元相同。
- **實測精度**：天花板 −1 dBFS、48 kHz 時，滿刻度 1 kHz 正弦樣本峰值實測 −1.0000 dBFS（貼齊天花板，沒有為了真峰值額外多壓約 1 dB）；1 kHz 滿刻度方波真峰值 −0.98 dBTP、四分之一取樣率正弦真峰值 −0.98 dBTP，均貼齊天花板；12 kHz 正弦真峰值 −1.0000 dBTP。天花板 −6 時正弦樣本峰值 −6.0000 dBFS、方波真峰值 −5.98 dBTP。這不是數學保證，偵測濾波器本身的量測精度約 ±0.2 dB，單一瞬態峰值仍可能略超天花板或保守過壓（例如 44.1 kHz 的 12 kHz 正弦實測真峰值 −1.79 dBTP）。最後的樣本硬夾限是絕對保證，保證的是樣本峰值不是真峰值。
- **過渡**：改天花板用 20 ms 線性 ramp，開始過渡時偵測已啟動，偵測增益也隨 ramp 混合進出，不在回呼重建任何東西。
- **延遲不變**：偵測器只讀未延遲的訊號、沒有新增延遲線，`sm_delay_frames` 與 `sm_max_tail_frames` 在天花板 0 與 −6 時相同。
- **即時安全**：係數、歷史與包絡都在建立（`prepare`）時配置好，處理、排空與改設定期間零配置、零釋放、不等鎖、不做 I/O。
- **旁路不受影響**：`full_bypass=1` 仍是 No protection、原樣通過，設定照常驗證但天花板不作用。

### 殘響音場

音場只決定空間的大小與長度。比例仍是 `sm_settings.reverb_mix`，**預設仍為 0**；只選音場不調比例就聽不到。建立時的空間是大廳（`SM_REVERB_SPACE_DEFAULT`）。

| 常數 | 介面名稱 | `room_ms` | `decay_s` | 建議比例 |
|---|---|---|---|---|
| `SM_REVERB_SMALL_ROOM` | 小房間 | 30 | 0.51 | 0.37 |
| `SM_REVERB_CHAMBER_HALL` | 室內廳 | 60 | 1.2 | 0.38 |
| `SM_REVERB_MEDIUM_HALL` | 中型廳 | 70 | 1.98 | 0.41 |
| `SM_REVERB_LARGE_HALL` | 大廳 | 80 | 3.0 | 0.44 |

自訂時可調三項：

| 項目 | 欄位 | 範圍（含端點） |
|---|---|---|
| 大小 | `sm_reverb_space.room_ms` | 10–200 ms |
| 長度 | `sm_reverb_space.decay_s` | 0.3–4 秒 |
| 比例 | `sm_settings.reverb_mix` | 0–1 |

`decay_s` 是衰減 60 dB 的標稱值。寬頻實測約短一成（大廳 3.0 實測 2.72 秒）。

```c
/* 預設音場：取值、套用空間，再寫入建議比例。 */
sm_status use_preset(sm_mixer *m, sm_settings *settings, uint32_t preset) {
    sm_reverb_space space;
    float mix;
    sm_status status = sm_reverb_preset(preset, &space, &mix);
    if (status == SM_OK) status = sm_set_reverb_space(m, &space);
    if (status != SM_OK) return status;
    settings->reverb_mix = mix;
    return sm_update_settings(m, settings);
}

/* 自訂音場：大小 45 ms、長度 1.5 秒、比例 0.3。 */
sm_status use_custom(sm_mixer *m, sm_settings *settings) {
    sm_reverb_space space = SM_REVERB_SPACE_DEFAULT;
    space.room_ms = 45.0f;
    space.decay_s = 1.5f;
    sm_status status = sm_set_reverb_space(m, &space);
    if (status != SM_OK) return status;
    settings->reverb_mix = 0.3f;
    return sm_update_settings(m, settings);
}
```

- `sm_reverb_preset` 是純查表，任何執行緒皆可呼叫。未知編號或任一輸出指標為 NULL 回 `SM_ERR_ARGUMENT`，不寫輸出。
- `sm_set_reverb_space` 是即時呼叫，和其他呼叫一樣依序送入。mixer 或 `target` 為 NULL 回 `SM_ERR_ARGUMENT`；版本不符回 `SM_ERR_VERSION`；超界或非有限回 `SM_ERR_ARGUMENT`；故障回 `SM_ERR_FAULT`。拒絕時不改任何狀態。
- **過渡**：用上游內建的 20 ms 淡入淡出。過渡中再改，會先完成目前這段，再轉到最新值。
- **重設**：`sm_reset` 立即採用最後接受的空間，不會改回大廳。要從第一幀就用新空間，設定後呼叫 `sm_reset`。
- **排空中可改**。排空上限仍是 D+T；排空完成後再改，不會重新排空。
- **排空長度**：空間真的改變（大小或長度不同）且尚未排完時，安靜觀察窗從改變當下重新計算，因為舊回音可能晚一點才出現；即使當時已靜音，也會再觀察一個窗長。重複送同一空間回 `SM_OK`，不改任何狀態。`reverb_mix` 為 0 時，輸出與排空長度和不切換逐位元相同。
- `full_bypass=1` 接受呼叫但不作用。
- **持久化**：存選項編號（預設常數或「自訂」）。自訂時另存大小、長度、比例各欄位。不存結構記憶體。

## 曲目間音量平衡（選用）

1. 在非即時執行緒呼叫 `sm_measure_lufs(rate, lr, frames, &measured)`，傳入整曲混音前的立體聲交錯 PCM（至少一幀，取樣率同上）。輸入先依受保護路徑淨化，再由 libebur128 量測整體響度。靜音、低於閘值或不足 400 ms 回 `SM_OK` 和負無限大。分析會配置記憶體並上鎖，不可在音訊回呼執行。可快取結果，不要平均分段 LUFS。
2. 逐曲呼叫 `sm_set_track_loudness(m, measured, -18.0f)`，只在量測成功時使用結果。實測值接受 −70 至 +60 LUFS，負無限大表示關閉（預設）。目標 −36 至 −10 LUFS，−18 是範例。增益為目標減實測，最多提升 12 dB。曲內不追蹤強弱；增益上限、聆聽效果、主音量與限幅都可能讓實際輸出偏離目標。
3. 設定獨立於 `sm_settings`，沿用 10 ms 平滑、旁路與排空規則。`sm_reset` 保留並立即套用目標，適合跳播。換歌若正在排空，先重設再設定新值；若希望從第一幀就生效，設定後再重設。未分析的歌也要明確送 `-INFINITY` 關閉，避免沿用前曲增益。

### 分段量測與真峰值

長曲或需要可取消時改用 meter。邊解碼邊加入，不必把整首放進記憶體。

```c
float lr[2 * 4096];
uint32_t frames;
sm_meter *meter = NULL;
float lufs, true_peak_dbtp;
sm_status status = sm_meter_create(48000, &meter);
while (status == SM_OK && (frames = decode(lr)) > 0) /* decode: 宿主提供 */
    status = sm_meter_add(meter, lr, frames);
if (status == SM_OK)
    status = sm_meter_read(meter, &lufs, &true_peak_dbtp);
sm_meter_destroy(meter);
```

- 同一段輸入不論如何分段，`lufs` 與整首呼叫一次 `sm_measure_lufs` 逐位元相同；真峰值也不受分段影響。
- 全部只在非即時端使用，不可在音訊回呼呼叫。要取消就直接 `sm_meter_destroy`；`sm_meter_destroy(NULL)` 無作用。
- 同一個 meter 不可並行使用。不同 meter 與 mixer 可並行；每 1024 幀上鎖一次，量測可交錯進行，但不保證輪流。
- `sm_meter_create`：取樣率限制同上。`out` 必填，先寫 NULL。配置失敗回 `SM_ERR_MEMORY`。
- `sm_meter_add`：`frames` 至少 1，不修改輸入，淨化規則同上。參數錯誤回 `SM_ERR_ARGUMENT`，meter 照常可用。其他失敗回實際錯誤，之後 `add`、`read` 一律回 `SM_ERR_FAULT`，只能銷毀重建。
- `sm_meter_read`：兩個輸出指標都必填，失敗時不寫入。可重複讀，之後仍可繼續加入。`lufs` 規則同 `sm_measure_lufs`。
- `true_peak_dbtp` 是兩聲道真峰值的最大值（dBTP）。沒有資料或全靜音回負無限大。
- 真峰值量的是**混音前輸入**，不是核心輸出。要量成品，就把成品 PCM 送進 meter。
- 真峰值是估計值：44.1／48 kHz 四倍、96 kHz 兩倍超取樣。最後幾個樣本之間的峰值可能漏算。

## 處理、排空與重設

- 所有指標除上述例外均必填且有效。PCM 是原地 IEEE 754 Float32；分離各 `frames` 個樣本，交錯為 `2 × frames` 個 LRLR…；排空以 `capacity` 計。各緩衝區與輸出欄位須可寫、互不重疊。兩種入口可交替，長度任選 1 至 `max_frames`。相同建置、初態、PCM 與逐幀事件下，排列與分塊不得改變輸出位元或尾長。
- 建立或 `sm_reset` 後可處理與改設定。`process` 每次產出等長 PCM。遇到區塊內事件，在切點分段呼叫。暫停不推進；宿主按實際接受的世代，在換歌、跳播或中止時重設，不排舊尾音。
- `sm_delay_frames` 回傳實際固定總延遲 D；`sm_max_tail_frames` 回傳不含 D 的固定效果尾音上限 T（最多取樣率 × 4 幀，即 4 秒）。兩者於實例存續期間不變，查詢須傳有效實例。宿主用 D 對齊時鐘及補償處理後匯出的開頭，不能寫死 240 幀。
- 音源結束只送最後有效幀，不送宿主補零。第一個 `drain` 開始以零輸入推進，可直接填最後區塊剩餘空間；沒空間就等下一塊。每次寫滿容量或排完為止，`written` 是有效前綴幀數，其餘清零。`done=1` 表示本次有效前綴之後無後續，須先消費前綴；否則 `done=0` 且 `written=capacity`。
- 非空輸入累計排出 D 至 D+T 幀，包含延遲中的最後樣本；空串流或旁路立即完成。完成後再排回傳零幀、完成並清零緩衝區。排空開始後，直到重設前拒絕 `process`、`sm_set_settings` 與 `sm_set_track_loudness`；設定只能用 `sm_update_settings` 更新。宿主決定音源結束、整體時間上限與匯出策略；庫不依輸出目的自動切換設定。
- `sm_reset` 可中斷排空，清除全部歷史（含殘響 `delay4`、串音、限幅延遲、平滑與排空進度），立即採用最後接受的目標與殘響音場，後續結果與同設定新實例逐位元相同。

目前受保護路徑的 D 在 44.1／48／96 kHz 分別為 221／240／480 幀，T 為 4 秒。排空不只看限幅器延遲：可能有殘響時，另保留安靜觀察窗，避免把反射間的空隙當結束；仍可能到達 D+T 硬上限。窗長是 150 ms 與 `room_ms` × 1.875 的較大者（大廳及更小的空間為 150 ms，200 ms 為 375 ms）。空間真的改變且尚未排完時，觀察窗從改變當下重新計算；窗長只加長不縮短，`sm_reset` 依最後接受的空間重算。重複送同一空間不影響任何狀態。這是[當前實作](EVIDENCE.md)，不是宿主的音源曲終規則。請以查詢與 `done` 為準。

## 錯誤與靜音

`SM_OK` 成功；版本不符見上。空指標、非法數值或長度回 `SM_ERR_ARGUMENT`，時序錯誤回 `SM_ERR_STATE`，建立配置失敗回 `SM_ERR_MEMORY`。上述拒絕不推進實例。內部故障或受保護路徑產生非有限輸出回 `SM_ERR_FAULT`，實例停止處理，直到成功重設或換新。

`process`／`drain` 失敗時，若輸出指標和長度合法，整段清零，排空有效的 `written`、`done` 欄位均寫 0。無法確認範圍時不得猜測寫入。宿主須先檢查狀態，失敗時自行確保裝置收到靜音並回報，不能送出原始 PCM 或把錯誤當曲終。懸空指標、容量不足或重疊不在可檢測範圍。
