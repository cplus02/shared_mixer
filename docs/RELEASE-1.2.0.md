## 繁體中文

首次公開發行。Shared Mixer 是音樂播放器共用的後期混音庫，以 C++17 撰寫，提供 C API。

- **功能**：10 段等化、殘響、立體聲寬度、耳機串音、主音量與保護限幅，另有選用的曲目間音量平衡。聲音演算法採用 Signalsmith、libbs2b 和 libebur128。
- **新增**：歌曲結束後的殘響期間，可用 `sm_update_settings` 調整音量、等化等設定。
- **新增**：可用 `sm_meter_*` 分段量測整曲響度與真峰值，不必把整首歌放進記憶體，也可在分段之間取消。
- **新增**：`sm_library_version` 可查詢執行中的版本。
- **效能**：參數沒有改變時沿用殘響係數，處理速度比不沿用時快約三分之一（Apple M1 Max 高負載下量測，僅供參考），輸出逐位元相同。
- **測試**：加入隨機操作、多執行緒與記憶體檢查。在 macOS 上執行 `sh tests/check.sh` 即可跑完全部檢查（另需 Swift 6 與 `rustc`）。

## 日本語

初めての公開リリースです。Shared Mixer は、音楽プレーヤー向けの共用ポストミックスライブラリです。C++17 で実装し、C API を提供します。

- **機能**：10 バンド EQ、リバーブ、ステレオ幅、ヘッドホン用クロスフィード、マスター音量、保護リミッターを備え、オプションで曲間の音量差も調整できます。音声アルゴリズムには Signalsmith、libbs2b、libebur128 を使用しています。
- **追加**：曲の終了後、リバーブが残っている間も `sm_update_settings` で音量や EQ などを変更できます。
- **追加**：`sm_meter_*` で曲全体のラウドネスとトゥルーピークを分割して測定できます。曲全体をメモリに読み込む必要はなく、分割処理の合間に中止できます。
- **追加**：`sm_library_version` で実行中のバージョンを確認できます。
- **性能**：パラメーターが変わらない間はリバーブ係数を再利用します。再利用しない場合より処理速度が約 3 分の 1 向上し（Apple M1 Max、高負荷時の測定による参考値）、出力はビット単位で同一です。
- **テスト**：ランダム操作、マルチスレッド、メモリの検査を追加しました。macOS では `sh tests/check.sh` ですべて実行できます（Swift 6 と `rustc` も必要です）。

## English

First public release. Shared Mixer is a post-mix library shared by music players, written in C++17 with a C API.

- **Features:** 10-band EQ, reverb, stereo width, headphone crossfeed, master volume and a protective limiter, plus optional track-to-track loudness balancing. The audio algorithms come from Signalsmith, libbs2b and libebur128.
- **Added:** `sm_update_settings` changes volume, EQ and other settings while the reverb tail is still playing after a song ends.
- **Added:** `sm_meter_*` measures whole-track loudness and true peak in pieces, without holding the track in memory. You can cancel between pieces.
- **Added:** `sm_library_version` reports the version in use.
- **Performance:** Reverb coefficients are reused while parameters are unchanged, making processing about one third faster than without reuse (indicative, measured on a busy Apple M1 Max) with bit-identical output.
- **Tests:** Added randomized, concurrency and memory checks. Run them all on macOS with `sh tests/check.sh` (also needs Swift 6 and `rustc`).

## Installation

Source only · Verified on macOS with Apple Silicon · Other platforms untested

- **CMake** — Requires CMake 3.18+, C and C++17 compilers, and `patch`. Clone the tag, then build. No network access is needed after cloning:

  ```sh
  git clone --branch v1.2.0 https://github.com/cplus02/shared_mixer.git
  cmake -S shared_mixer -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
  cmake --build build
  ```

  Include `shared_mixer.h` and link `libshared_mixer.a` with the C++ standard library.
- **SharedMixer-1.2.0-swiftpm.zip** — Download the ZIP and `SHA256SUMS` to the same folder. Run `shasum -a 256 -c SHA256SUMS` there, then unzip and add it as a local package: `.package(path: "../SharedMixer")`. Requires Swift 6 or later. It uses `unsafeFlags`, so it only works as a local dependency.

## Source & License

[Source code](https://github.com/cplus02/shared_mixer/archive/refs/tags/v1.2.0.tar.gz) · [Build instructions](https://github.com/cplus02/shared_mixer/blob/v1.2.0/README.md) · [API reference](https://github.com/cplus02/shared_mixer/blob/v1.2.0/docs/API.md) (both in Traditional Chinese)

Shared Mixer is released under the [MIT License](https://github.com/cplus02/shared_mixer/blob/v1.2.0/LICENSE). Third-party components keep [their own licenses](https://github.com/cplus02/shared_mixer/blob/v1.2.0/vendor/README.md).

## SHA-256

```text
471eb175895e354f67878970ce2a455cdd7d83643b107b0a9f4ec1a378704d01  SharedMixer-1.2.0-swiftpm.zip
```
