# 依據與量測

## 核心 Release 驗證（2026-12-22）

依 [README 重跑指令](../README.md) 在獨立目錄建置，macOS arm64、AppleClang 21。以下是現有核心，不沿用第 1–6 節試作數據。

- [上游來源](../vendor/README.md)：採第 6 節兩個 Signalsmith commit 與官方 libbs2b 3.1.0，不含 Dragonfly。`vendor/SHA256SUMS` 當時的 23 個檔案全符（後續加入 libebur128 等檔案，2026-12-24 為 27 個，全符）；本次未重新下載壓縮檔。[CMake](../cmake/Dependencies.cmake) 在建置副本套用 `basics.patch`（清除 delay4）及 `libbs2b.patch`（浮點路徑不提前截幅，整數不變）。SwiftPM 另核對清單、補丁與修補結果雜湊。
- CTest 8/8：[上游回歸](../tests/upstream/) 2 項、[契約](../tests/contract/contract.cpp) 錯誤／旁路／串流／聲音 4 項、[執行期](../tests/runtime/README.md) 2 項。建立時 40 個配置失敗點逐一通過；保護與旁路監看區間均 0 配置、0 釋放，不涵蓋所有動態庫、鎖或 I/O。60 秒合成音訊 2,564 塊，耗時 1.1407 秒（52.60 倍即時），非裝置延遲保證。
- [互通](../tests/interop/run.sh)：48 kHz、Swift／Rust × 分離／交錯 × 1、64、333、4096 幀，16 組逐位元相同。輸入 16,391 幀，此例排出 192,240 幀（達上限）。[SwiftPM](../swiftpm/check.sh) 從原始碼獨立建置，8 組與 CMake 基準相同。兩腳本的延遲、尾音上限與交錯 PCM 合併 SHA-256 均為 `4aac31793b8561b26acd017782ae3af3c994ad78dd3b1dba9940c3bde6d81249`，不保證跨平台一致。SwiftPM 有上游 `dsp/envelopes.h:57` 亂數種子縮窄警告；`unsafeFlags` 限本機 path 用法。

### 尾音為何多等 150 ms

晚期反射的間隔可能長於限幅延遲 D，只等 D 會漏掉後續峰值。[實作](../src/shared_mixer.cpp) 在排空時對限幅前峰值超過 `1e-5` 的幀續留 D；殘響與音量未完全關閉時，峰值超過 `5e-6` 就重算 150 ms（多留約 6 dB 餘裕），另以殘響輸入保留早期反射。總長仍受 D + 4 秒限制。

`sm_contract_sound` 的 `tails()` 用左聲道 0.5 單幀脈衝、全濕殘響，比對排空與另送 D + 4 秒零樣本的共同前綴，要求完全相同。44.1／48／96 kHz 排空後未輸出部分的最大絕對值依序為 `3.11989e-6`、`3.21955e-6`、`3.70722e-6`，均低於 `1e-5`。只驗此刺激，不保證所有曲目到硬上限時皆無聲。

### RMP 接入前反例（外部證據）

核對相鄰 `midi_player/docs/RAW_BASELINE.md`、`Tests/MidiSequencerTests/RawBaselineTests.swift` 與既有測試輸出，非本次 CTest。GS 原音與 cathedral 倍率 1 同為 221,184 幀、雜湊相同；舊 `songReverbScale` 改為 0 會回寫作品殘響，Raw 變成 137,728 幀，連共同區間樣本也改變。這是舊鏈反例，不是新基準。接入時須隔離回寫並驗證以 Raw 判斷音源曲終；此為接入前紀錄；RMP 之後已切換播放與匯出，本庫未重驗。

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
