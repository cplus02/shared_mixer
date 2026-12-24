# 依據與量測

## 核心 Release 驗證（2026-12-22）

依 [README 重跑指令](../README.md) 在獨立目錄建置，macOS arm64、AppleClang 21。以下是現有核心，不沿用第 1–6 節試作數據。

- [上游來源](../vendor/README.md)：採第 6 節兩個 Signalsmith commit 與官方 libbs2b 3.1.0，不含 Dragonfly。`vendor/SHA256SUMS` 當時的 23 個檔案全符（後續加入 libebur128 等檔案，2026-12-24 為 27 個，全符）；本次未重新下載壓縮檔。[CMake](../cmake/Dependencies.cmake) 在建置副本套用 `basics.patch`（清除 delay4）及 `libbs2b.patch`（浮點路徑不提前截幅，整數不變）。SwiftPM 另核對清單、補丁與修補結果雜湊。
- CTest 8/8：[上游回歸](../tests/upstream/) 2 項、[契約](../tests/contract/contract.cpp) 錯誤／旁路／串流／聲音 4 項、[執行期](../tests/runtime/README.md) 2 項。建立時 40 個配置失敗點逐一通過；保護與旁路監看區間均 0 配置、0 釋放，不涵蓋所有動態庫、鎖或 I/O。60 秒合成音訊 2,564 塊，耗時 1.1407 秒（52.60 倍即時），非裝置延遲保證。
- [互通](../tests/interop/run.sh)：48 kHz、Swift／Rust × 分離／交錯 × 1、64、333、4096 幀，16 組逐位元相同。輸入 16,391 幀，此例排出 192,240 幀（達上限）。[SwiftPM](../swiftpm/check.sh) 從原始碼獨立建置，8 組與 CMake 基準相同。兩腳本的延遲、尾音上限與交錯 PCM 合併 SHA-256 均為 `4aac31793b8561b26acd017782ae3af3c994ad78dd3b1dba9940c3bde6d81249`，不保證跨平台一致。SwiftPM 有上游 `dsp/envelopes.h:57` 亂數種子縮窄警告；`unsafeFlags` 限本機 path 用法。

### 尾音為何多等 150 ms

晚期反射的間隔可能長於限幅延遲 D，只等 D 會漏掉後續峰值。[實作](../src/shared_mixer.cpp) 在排空時對限幅前峰值超過 `1e-5` 的幀續留 D；殘響與音量未完全關閉時，峰值超過 `5e-6` 就重算 150 ms（多留約 6 dB 餘裕），另以殘響輸入保留早期反射。總長仍受 D + 4 秒限制。

`sm_contract_sound` 的 `tails()` 用左聲道 0.5 單幀脈衝、全濕殘響，比對排空與另送 D + 4 秒零樣本的共同前綴，要求完全相同。44.1／48／96 kHz 排空後未輸出部分的最大絕對值依序為 `3.11989e-6`、`3.21955e-6`、`3.70722e-6`，均低於 `1e-5`。只驗此刺激，不保證所有曲目到硬上限時皆無聲。以上是當日紀錄，觀察窗的後續變更見 [v1.3.0 殘響音場](#v130-殘響音場2026-12-24)。

### RMP 接入前反例（外部證據）

核對相鄰 `midi_player/docs/RAW_BASELINE.md`、`Tests/MidiSequencerTests/RawBaselineTests.swift` 與既有測試輸出，非本次 CTest。GS 原音與 cathedral 倍率 1 同為 221,184 幀、雜湊相同；舊 `songReverbScale` 改為 0 會回寫作品殘響，Raw 變成 137,728 幀，連共同區間樣本也改變。這是舊鏈反例，不是新基準。接入時須隔離回寫並驗證以 Raw 判斷音源曲終；此為接入前紀錄；RMP 之後已切換播放與匯出，本庫未重驗。

### 殘響係數快取（2026-12-24）

- 原因：核心每次只送一幀給殘響，讓輸出不受分塊影響，但上游每次呼叫都重算係數。
- 實測：Apple M1 Max、Release、`sm_longplay 60`，修補前後交錯各 3 次，即時倍率中位數 49.34× → 66.36×（各次 51.78／49.34／48.06 對 76.28／60.64／66.36）。量測時系統負載高，load average 約 12–20，只可看趨勢。
- 互通與 SwiftPM 雜湊不變。
- 負結果：另試過不採用的手段，同機 256 幀分塊、各 7 次中位數，相對原版耗時：`-mcpu=native` −1%、PGO −1%、LTO −4%，輸出相同但效益小；fast-math −3% 且會改變輸出，禁用。

### v1.2.0 新函式（2026-12-24）

- 排空中改設定，與改送明確零樣本並在同一幀改設定，共同前綴逐位元相同（三種取樣率，主音量與 EQ）。
- 真峰值：取樣率 1/4、45 度、振幅 1 的正弦波，樣本峰值 −3.01 dBFS、理論 0 dBTP。實測 44.1／48 kHz 為 −0.0332、96 kHz 為 +0.0042；容許範圍參考 EBU Tech 3341 的 +0.2／−0.4 dB。
- 耗時：Apple M1 Max、Release、180 秒 48 kHz，各 3 次。`sm_measure_lufs` 改前 207.3／205.5／206.7 ms、改後 206.2／205.8／204.0 ms；meter 含真峰值 669.3／672.3／670.6 ms。量測時 load average 約 36。
- 互通與 SwiftPM 雜湊不變。

### 殘響空間與份量調研（2026-12-24）

**第一輪盲聽**

- 一位聽者、三首曲子：蕭邦即興幻想曲 MIDI、Second Reality S3M、Melancholy S3M。`MIX=0.3`，無補償。
- 四種空間（`roomMs`／`rt20`：30／0.17、60／0.4、80／1.0、120／1.2）都能明顯分辨，品質可接受。
- 限制：`MIX=0.3` 是自訂值，沒有依據；不代表其他比例。

**本庫量測**

[工具](../tests/listening/reverb_measure.cpp)，48 kHz。RT60 取 −5 至 −35 dB 外推。響度差是全濕輸出減乾聲輸入，粉紅噪音左右相同。

| 空間 | `roomMs` | `rt20` | RT60（秒） | 響度差（LU） | 對大廳要補（dB） |
|---|---|---|---|---|---|
| 小房間 | 30 | 0.17 | 0.471 | −3.464 | +3.9 |
| 中型房間 | 60 | 0.40 | 1.076 | −1.494 | +1.9 |
| 中型廳 | 70 | 0.66 | 1.789 | −0.492 | +0.9 |
| 大廳（現有預設） | 80 | 1.00 | 2.717 | +0.431 | 0 |

- 粉紅噪音左右不相關時，中型廳為 +1.0；候選採 +1.0。
- 白噪音下，小房間／中型房間／中型廳為 +3.8／+1.9／+0.9。
- 工具校正：已知 RT60 誤差最大 0.25%。

**其他產品的殘響長度（秒）**

| 來源 | 性質 | 數值 |
|---|---|---|
| [Apple `AVAudioUnitReverb`](https://developer.apple.com/documentation/avfaudio/avaudiounitreverb) | macOS 實測 | smallRoom 0.27、mediumRoom 0.56、largeRoom 2.39、mediumHall 3.36、largeHall 3.04、cathedral 8.29 |
| [VLC spatializer](https://github.com/videolan/vlc/blob/master/modules/audio_filter/spatializer/spatializer.cpp) | 預設參數實測 | 0.73 |
| [Dragonfly Hall](https://github.com/michaelwillis/dragonfly-reverb/blob/master/plugins/dragonfly-hall-reverb/DistrhoPluginInfo.h) | 原始碼預設檔（設定值） | 房間 0.6–0.7、chamber 0.8–1.0、小廳 1.1–1.5、中廳 1.2–1.8、大廳 2.4–3.0、Great Hall 3.8 |
| [Android 預設檔](https://android.googlesource.com/platform/frameworks/av/+/refs/heads/android14-release/media/libeffects/lvm/wrapper/Reverb/EffectReverb.cpp) | 原始碼設定值 | 小／中／大房間 1.1／1.3／1.5、中／大廳 1.8 |

**份量**

- VLC 預設（wet 0.4、dry 0.5）：殘響對原音約 −14.2 dB（白噪音實測）。
- Dragonfly Hall 各預設檔皆為 dry 80%、late 20%（係數比 −12 dB，不含引擎增益）。
- Android 預設檔 late reverb 位準（room 加 reverb，設定值）：小／中／大房間 +1／−6／−14 dB、中／大廳 −12／−18 dB。wrapper 送進引擎前另有固定偏移，不可當成實際比例。
- 本庫大廳在 20% 時，以同一白噪音方法約 −14.4 dB。因此以 20% 作第二輪盲聽比例。此基準後來證實太淡。

**第二輪結果**

- 四種空間補償拉平，`MIX=0.2`。一位聽者認為 20% 不明顯。
- 聽者指出殘響比例應依音場種類而定，不應拉平。
- 決定：取消補償，每種音場有自己的比例。

**大廳份量依據**

- Griesinger《[Phase Coherence as a Measure of Acoustic Quality, part three: Hall Design](https://www.akutek.info/Papers/DG_Hall_Design.pdf)》指出，他量過的古典混音中，早期反射加殘響的總能量比直達聲低 4 至 6 dB。
- 文中認為錄音中殘響的位準比殘響時間重要。
- 換算到本庫大廳（量測工具的白噪音響度差），約為 `MIX` 0.41–0.47。改用未加權能量則約 0.40–0.45；此算法的程式是暫存的，沒有入庫。

**C80**

`reverb_measure --c80`，寬頻，原音加殘響，dB。

| `MIX` | 小房間 | 中型房間 | 中型廳 | 大廳 |
|---|---|---|---|---|
| 0.20 | 29.7 | 21.2 | 18.4 | 16.4 |
| 0.30 | 25.1 | 16.7 | 13.9 | 11.8 |
| 0.40 | 21.5 | 13.1 | 10.3 | 8.2 |
| 0.50 | 18.4 | 10.1 | 7.3 | 5.2 |
| 只有殘響 | 11.1 | 3.2 | 0.1 | −2.4 |

數值越高越乾。校正誤差最大 0.06 dB。

**第三輪候選**

每種音場淡／中／濃三級，彼此差約 3 dB。「中」的殘響對原音（白噪音響度換算）：

| 音場 | 大廳 | 中型廳 | 中型房間 | 小房間 |
|---|---|---|---|---|
| 殘響對原音（dB） | −5 | −7 | −9 | −11 |

只有大廳有文獻依據。其餘每級差 2 dB 是設計假設。比例見 [tests/listening/README.md](../tests/listening/README.md)。

**第三輪結果**

- 一位聽者，公開標示、非盲聽。
- 四種音場一律採用「中」：小房間 0.37、中型房間 0.38、中型廳 0.41、大廳 0.44。
- `medium`（上表的「中型房間」）定名「室內廳」。

**限制**

- 百分比定義各家不同，不可直接比。
- 噪音量測不等於音樂聽感。
- Apple 與 VLC 的量測程式是暫存的，沒有入庫。
- 商業播放器（foobar2000、Poweramp、JRiver）找不到可靠的預設數值。
- 第一、二輪均只有一位聽者。
- 第三輪只有一位聽者，公開標示、非盲聽。

### v1.3.0 殘響音場（2026-12-24）

- 不呼叫新函式時，三種取樣率、比例 0／0.44／1 的輸出與排空長度，與舊版逐位元相同。
- 四個預設與第三輪試聽程式最大差 2.98e-8（大廳為 0，48 kHz）。
- 安靜觀察窗改為隨空間放大：80 ms 以下維持 150 ms，200 ms 為 375 ms。
- 發現上游在淡入淡出中重設的錯誤，已修補。見 [vendor/README.md](../vendor/README.md#上游問題與本庫處置)。

---

以下第 1–6 節為 2026-12-22 歷史試作，Apple M1 Max、macOS，預設 48 kHz 雙聲道。負載偏高，數字只適合看比例；拋棄式試作未入庫，含 sanitizer 結果均非本次 Release 驗證。

## 1. 盲聽

同一段 23 秒音樂，整體響度一致，只比較殘響。

| 代號 | 引擎 | 結果 |
|---|---|---|
| A | Dragonfly Hall | — |
| B | Signalsmith（空間 90 ms、衰減 2.1 秒） | 負責人覺得「好像比較好一點」 |
| C | `midi_player` 現況（concertHall、中間座位） | — |

限制：只有一段音樂、一位聽者，參數沒有逐一調到最佳。限幅器沒有盲聽。

## 2. 殘響比較（衰減約 2.1 秒）

| 項目 | midi_player 現況 | Dragonfly Hall | Signalsmith |
|---|---|---|---|
| 第一個反射聲 | 43.7 ms | 12.0 ms | 1.7 ms |
| 之後多久變綿密 | 約 46 ms | 約 33 ms | 約 33 ms |
| 尾音共振起伏（理想約 5.5 dB，越低越平滑） | 8.1 dB | 6.2 dB | 6.3 dB |
| 每幀耗時 | 74 ns | 約 165 ns | 101 ns |
| 授權 | GPL-3.0 | GPL-3.0 | MIT |

## 3. 限幅器

- 每幀耗時：Signalsmith 約 30 ns；`midi_player` 現況在音量偶爾超標時 461 ns。後者是演算法造成，留在 Swift 也能改善。
- 失真（低音加中音、超標約 7 dB）：同樣 5 ms 延遲時，Signalsmith 低約 6 dB；放寬到 20 ms 時低約 31 dB。

## 4. 共用核心試作（殘響＋限幅，5 ms 延遲＝240 幀）

- 同一份 C++ 分別由 Swift（左右分離）和 Rust（左右交錯）呼叫，每塊 1、64、333、4096 幀，輸出逐位元相同。
- 每塊 256 幀約 120–135 ns／幀，約占單核心 0.6%。每塊 1 幀約 320–380 ns。
- 把殘響內逐樣本的 sin／cos 改成遞推，約快 7%，測試音樂輸出逐位元相同。
- 記憶體與未定義行為檢查（ASan／UBSan）沒有報告問題。

### 發現的漏洞（試作中都已修好）

| 問題 | 原因或現象 | 修法 | 重測 |
|---|---|---|---|
| 清空後仍有舊聲 | `ReverbSTFX::reset()` 漏清 `delay4` | 補一行，見下 | 40 組弄髒再清空，都與全新實例相同 |
| 一個 NaN 讓輸出一直壞掉 | 異常值留在回授延遲線 | 處理前淨化輸入 | NaN、±無限大、±3e38 都能恢復 |
| 輸出極輕微超出上限 | 最多 0.00008；原因未深入確認 | 最後加硬上限 | 壓力測試 0 次超標 |

```diff
 // include/signalsmith-basics/reverb.h，reset()
 		delay3.reset();
+		delay4.reset();
 		delayFeedback.reset();
```

清空耗時：中位數 23 µs、最大 123 µs（2,000 次）。

## 5. 全開源完整鏈試作

等化 10 段 → 殘響 → 寬度 → 耳機串音 → 限幅，48 kHz、每塊 256 幀。五段都呼叫現成函式庫，試作的串接程式共 35 行（寫法很密，正式版會更長）。

| 處理 | 每幀耗時（中位數） |
|---|---|
| 等化 10 段 | 54 ns |
| 殘響 | 99 ns |
| 寬度 | 2 ns |
| 耳機串音 | 5 ns |
| 限幅 | 31 ns |
| **完整鏈** | **170 ns**，約占單核心 0.8% |

各段是分開量的，相加不等於完整鏈。殘響未套用 sin／cos 加速，只保留必要修補。

- Swift 與 Rust 在每塊 1、64、333、4096 幀時輸出逐位元相同。
- 清空後與全新實例比對，40 組全部相同。
- 異常值輸入後都能恢復，壓力測試（44.1／48／96 kHz）0 次超標。
- 播放與清空期間記憶體配置 0 次。ASan／UBSan 0 個報告。
- 等化曲線與 RBJ 標準公式比對，20 Hz–20 kHz 最大誤差小於 0.00001 dB。測的是一組 10 段設定。

### libbs2b 的坑：浮點聲音被截斷

官方 3.1.0 在串音處理後把樣本硬截在 ±1.0，會在限幅器之前先產生失真。單聲道 200 Hz、峰值 2.0 的測試音：官方版輸出 1.00，修補後 1.96。

修法是刪掉浮點路徑的截斷，整數路徑保留。社群版本已有[同樣的修正](https://github.com/alexmarsev/libbs2b/commit/5ca2d59888df047f1e4b028e3a2fd5be8b5a7277)（2014 年）；用測試音樂比對，兩者輸出逐位元相同。

## 6. 試作使用的版本

| 來源 | Commit | 日期 |
|---|---|---|
| [Signalsmith Basics](https://github.com/Signalsmith-Audio/basics) | `369e906e03760ec219d07b06fa06dc4fd099f377` | 2026-09-30 |
| [Signalsmith DSP](https://github.com/Signalsmith-Audio/dsp) | `ca390d28c41ea5108a528e2e81faa4088f2f8ac8` | 2026-10-13 |
| [libbs2b 3.1.0](https://bs2b.sourceforge.net/) 官方發行版 | SourceForge 壓縮檔 | 2009 |
| [Dragonfly Reverb](https://github.com/michaelwillis/dragonfly-reverb)（只作對照） | `faf0322` | 2026-11-14 |

## 7. tracker 現況量測（由 Astra 提供）

- 現有 `ListeningChain` 全開約 88 ns／幀（256 幀），約占即時時限 0.42%。每塊 64 幀時 P95 為 434.7 ns，原因未確認。
- 它還沒接進正式播放或匯出，只有測試使用。
- tracker 目前的效能瓶頸在聲部運算、跳播掃描與重採樣，不在後期混音。共用核心不會解決那些問題。

## 8. 下一輪盲聽：耳機串音（尚未執行）

第 1 節的盲聽比的是殘響，不能證明串音好聽。

- **曲目**：一首左右分得很開的 MOD，一首負責人熟悉的 MIDI。
- **比較**：關閉、原 RMP、libbs2b。其他效果固定，響度對齊，用耳機聽。
- **判斷**：能否減少單耳壓迫，又保住樂器的位置。

## 9. 還沒測

- 接進兩個專案後的真實播放、換歌、跳播與長時間穩定性
- 完整鏈的試聽（等化、寬度、耳機串音只驗證數值，沒有聽過）
- 自動切換參數時的聲音
- macOS arm64 以外的平台
- 殘響各音場比例的盲聽（第三輪為公開標示，腳本見 [tests/listening/README.md](../tests/listening/README.md)）
