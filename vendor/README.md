# 離線依賴

Basics、DSP 與 libbs2b 的套件授權分別見 [MIT](basics/LICENSE.txt)、[MIT](dsp/LICENSE.txt)、[MIT](libbs2b/COPYING)。另依 `basics/include/stfx/stfx-library.h` 檔頭，在同目錄補入 [Boost Software License 1.0](basics/include/stfx/LICENSE.txt)（[官方全文](https://www.boost.org/LICENSE_1_0.txt)）。散布時保留各原始聲明。

官方壓縮檔與 SHA-256（版本見 `docs/EVIDENCE.md`）：

- libebur128 1.2.6（[MIT](libebur128/COPYING)，使用系統 `sys/queue.h`）https://codeload.github.com/jiixyj/libebur128/tar.gz/refs/tags/v1.2.6 `baa7fc293a3d4651e244d8022ad03ab797ca3c2ad8442c43199afe8059faa613`
- basics https://codeload.github.com/Signalsmith-Audio/basics/tar.gz/369e906e03760ec219d07b06fa06dc4fd099f377 `70c40cd9f3ebab2f7cc5c1b929bca4cb554370be82e255317469609ce09261e6`
- dsp https://codeload.github.com/Signalsmith-Audio/dsp/tar.gz/ca390d28c41ea5108a528e2e81faa4088f2f8ac8 `2fbf7ab385d4cfe6d6b381185bcb6cbc055bdabbb9faf5241576b60fce12f0a8`
- libbs2b https://downloads.sourceforge.net/project/bs2b/libbs2b/3.1.0/libbs2b-3.1.0.tar.gz `6aaafd81aae3898ee40148dd1349aab348db9bfae9767d0e66e0b07ddd4b2528`

只取需要的原檔與授權，去除壓縮檔頂層目錄。`SHA256SUMS` 逐檔鎖定。`cmake/Dependencies.cmake` 在建置目錄以 `patch` 套用 `patches/basics.patch`（重設第四段延遲，避免舊聲）與 `patches/libbs2b.patch`（float/double 含大小端保留超過 ±1 的峰值，整數不變）。另在 `basics.patch` 之後套用 `patches/basics-cache.patch`（參數未變時重用殘響係數與增益，不改輸出）；順序不可對調。再套用 `patches/stfx-fade.patch`（重設時歸零參數淡入淡出進度，避免沿用舊進度）。升級時重新核對來源及各修補的回歸，包含快取的逐位元測試 `sm_reverb_cache_test`。

## 上游問題與本庫處置

2026-12-24 以上述鎖定版本在 macOS arm64 重現。升級時逐列重測；上游修正後才移除對應處置。

| 問題 | 影響 | 本庫處置 | 上游 |
|---|---|---|---|
| Basics `ReverbSTFX::reset()` 漏清 `delay4` | 重設後有殘音 | `patches/basics.patch` | [已回報 #4](https://github.com/Signalsmith-Audio/basics/issues/4) |
| Basics `stfx::LibraryEffect::reset()` 漏歸零 `fadeRatio` | 參數淡入淡出中改參數再重設，輸出與新實例不同 | `patches/stfx-fade.patch` | 尚未回報 |
| Basics `StopDenormals` 在 ARM64 未還原 FPCR | 宿主執行緒的浮點模式被改變 | `src/shared_mixer.cpp` 的 `AudioScope` 儲存並還原 | [已回報 #5](https://github.com/Signalsmith-Audio/basics/issues/5) |
| DSP `PeakHold` 索引溢位 | 48 kHz 連續處理約 12.4 小時且未重設時，進入未定義行為 | CMake 與 SwiftPM 都用 `-fwrapv`，不可移除；MSVC 未驗證 | 未回報，DSP 儲存庫已關閉 issue，由本庫自行維護 |
| DSP `PeakHold` 長度為 2 的次方（2 以上）且用滿全長時漏掉峰值 | 限幅器可能漏看峰值 | 不受影響：44.1／48／96 kHz 的容量與長度為 4410／221、4800／240、9600／480。新增取樣率或改限幅延遲時須重查 | 同上，未回報 |
| libebur128 1.2.6 初始化有執行緒競爭 | 同時量測可能出錯 | `sm_measure_lufs` 與 `sm_meter_*` 共用鎖互斥 | [已修正](https://github.com/jiixyj/libebur128/commit/cb92483)，不在 1.2.6 |
| libebur128 1.2.6 `ebur128_init_resampler` 在輸出緩衝配置失敗時漏釋放內插器 | 只在記憶體不足時少量洩漏；不啟用真峰值也會發生 | 不修補 | 之後的版本已移除該緩衝，不在 1.2.6 |

從專案根目錄獨立驗證：

```sh
cmake -S tests/upstream -B build/upstream
cmake --build build/upstream
(cd build/upstream && ctest --output-on-failure)
```
