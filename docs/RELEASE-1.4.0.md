## 繁體中文

- **新增**：可設定的輸出天花板 `output_ceiling_db`（設定 v2，−6 至 0 dBFS，預設 0），在 `sm_settings` 尾端。用 `sm_set_settings`／`sm_update_settings` 在播放中改值，20 ms 平滑過渡。
- **新增**：天花板小於 0 時啟用真峰值偵測（48 kHz 以下 4 倍、96 kHz 2 倍過取樣，與 `sm_meter_read` 同一組內插係數），天花板即真峰值天花板，不是只有樣本峰值。偵測只補真峰值超出樣本峰值的差額，滿刻度正弦的樣本峰值貼齊天花板（如 −1 時 −1.00 dBFS），低於天花板的訊號與天花板 0 逐位元相同。延遲與尾音與未設天花板時相同。
- **相容**：預設天花板 0 dBFS 的輸出與 1.3.0 逐位元相同；舊版 v1 設定快照仍可直接送入，視為天花板 0。新欄位超界或非有限值回 `SM_ERR_ARGUMENT`，不默默夾限。完全旁路（`full_bypass`）不受天花板影響，仍是 No protection。

## 日本語

- **追加**：設定可能な出力天井 `output_ceiling_db`（設定 v2、−6〜0 dBFS、初期値 0）を `sm_settings` の末尾に追加しました。再生中に `sm_set_settings`／`sm_update_settings` で変更でき、20 ms で滑らかに遷移します。
- **追加**：天井が 0 未満の場合、トゥルーピーク検出（48 kHz 未満は 4 倍、96 kHz は 2 倍のオーバーサンプリング、`sm_meter_read` と同一の補間係数）が有効になります。天井はサンプルピークではなくトゥルーピークの天井です。検出はトゥルーピークがサンプルピークを超える分だけを補うため、フルスケール正弦のサンプルピークは天井に届き（−1 の場合 −1.00 dBFS）、天井以下の信号は天井 0 の出力とビット単位で同一です。遅延とテールは天井なしの場合と同一です。
- **互換性**：初期値 0 dBFS の出力は 1.3.0 とビット単位で同一です。旧 v1 の設定スナップショットもそのまま使用でき、天井 0 として扱われます。範囲外または非有限の値は `SM_ERR_ARGUMENT` を返し、自動的にクランプされません。完全バイパス（`full_bypass`）は天井の影響を受けず、引き続き保護なしです。

## English

- **Added:** A configurable output ceiling, `output_ceiling_db` (settings v2, −6 to 0 dBFS, default 0), appended to `sm_settings`. Change it during playback with `sm_set_settings`／`sm_update_settings`; transitions are smoothed over 20 ms.
- **Added:** When the ceiling is below 0, true-peak detection is enabled (4× oversampling below 96 kHz, 2× at 96 kHz, using the same interpolation coefficients as `sm_meter_read`), so the ceiling is a true-peak ceiling, not only a sample-peak one. Detection only makes up the excess of true peak over sample peak, so a full-scale sine's sample peak lands on the ceiling (−1.00 dBFS at −1), and signals below the ceiling are bit-identical to ceiling 0. Delay and tail length are unchanged.
- **Compatibility:** At the default 0 dBFS the output is bit-identical to 1.3.0. Existing v1 settings snapshots still work and are treated as ceiling 0. Out-of-range or non-finite values return `SM_ERR_ARGUMENT` and are never clamped silently. Full bypass (`full_bypass`) is unaffected and remains unprotected.

## Installation

Source only · Verified on macOS with Apple Silicon · Other platforms untested

- **CMake** — Requires CMake 3.18+, C and C++17 compilers, and `patch`. Clone the tag, then build. No network access is needed after cloning:

  ```sh
  git clone --branch v1.4.0 https://github.com/cplus02/shared_mixer.git
  cmake -S shared_mixer -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
  cmake --build build
  ```

  Include `shared_mixer.h` and link `libshared_mixer.a` with the C++ standard library.
- **SharedMixer-1.4.0-swiftpm.zip** — Download the ZIP and `SHA256SUMS` to the same folder. Run `shasum -a 256 -c SHA256SUMS` there, then unzip and add it as a local package: `.package(path: "../SharedMixer")`. Replace the whole folder when upgrading. Requires Swift 6 or later. It uses `unsafeFlags`, so it only works as a local dependency.

## Source & License

[Source code](https://github.com/cplus02/shared_mixer/archive/refs/tags/v1.4.0.tar.gz) · [Build instructions](https://github.com/cplus02/shared_mixer/blob/v1.4.0/README.md) · [API reference](https://github.com/cplus02/shared_mixer/blob/v1.4.0/docs/API.md) (both in Traditional Chinese)

Shared Mixer is released under the [MIT License](https://github.com/cplus02/shared_mixer/blob/v1.4.0/LICENSE). Third-party components keep [their own licenses](https://github.com/cplus02/shared_mixer/blob/v1.4.0/vendor/README.md).

## SHA-256

```text
ce031fb478c00c90ad778b4412520a55c0f5f015d979b65c1bd71d90b6794bfc  SharedMixer-1.4.0-swiftpm.zip
```

The exported tree inside that ZIP hashes to `0844f488f28ca8572037dca9ec8f0384e07b2952b005cc1aa6bd29e41e668d68` when computed the way consumers pin it (`find . -name .build -prune -o -type f ! -name .DS_Store -print0 | sort -z | xargs -0 shasum -a 256 | shasum -a 256`); see [docs/REPLY-true-peak-headroom.md](REPLY-true-peak-headroom.md).
