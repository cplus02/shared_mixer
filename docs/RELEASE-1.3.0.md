## 繁體中文

- **新增**：四種殘響音場：小房間、室內廳、中型廳、大廳，各有建議的殘響比例。用 `sm_reverb_preset` 取得，用 `sm_set_reverb_space` 套用。
- **新增**：可自訂音場，調整空間大小（10–200 毫秒）、殘響長度（0.3–4 秒）與殘響比例。
- **新增**：播放中與歌曲結束後的殘響期間都能切換音場，會平滑過渡。
- **相容**：預設音場為大廳、殘響比例為 0%。不使用新功能時，輸出與 1.2.0 逐位元相同。殘響比例為 0% 時，切換音場聽不到變化，需先調高比例。

## 日本語

- **追加**：4 種類のリバーブ空間（小部屋、室内ホール、中ホール、大ホール）を追加しました。それぞれに推奨ミックス量があります。`sm_reverb_preset` で取得し、`sm_set_reverb_space` で適用します。
- **追加**：空間の大きさ（10–200 ms）、残響の長さ（0.3–4 秒）、ミックス量を指定して、独自の空間を作れます。
- **追加**：再生中や、曲の終了後にリバーブが残っている間も空間を切り替えられます。切り替えは滑らかに行われます。
- **互換性**：初期値は大ホール、ミックス量 0% です。新機能を使わなければ、出力は 1.2.0 とビット単位で同一です。ミックス量が 0% のままでは、空間を切り替えても音は変わりません。

## English

- **Added:** Four reverb spaces: Small Room, Chamber Hall, Medium Hall and Large Hall, each with a suggested mix. Look one up with `sm_reverb_preset` and apply it with `sm_set_reverb_space`.
- **Added:** Custom spaces with adjustable size (10–200 ms), decay (0.3–4 s) and mix.
- **Added:** Switch spaces during playback or while the reverb tail is still playing after a song ends. Changes fade smoothly.
- **Compatibility:** The default is Large Hall at 0% mix. Output is bit-identical to 1.2.0 unless you use the new functions. At 0% mix, switching spaces has no audible effect; raise the mix first.

## Installation

Source only · Verified on macOS with Apple Silicon · Other platforms untested

- **CMake** — Requires CMake 3.18+, C and C++17 compilers, and `patch`. Clone the tag, then build. No network access is needed after cloning:

  ```sh
  git clone --branch v1.3.0 https://github.com/cplus02/shared_mixer.git
  cmake -S shared_mixer -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
  cmake --build build
  ```

  Include `shared_mixer.h` and link `libshared_mixer.a` with the C++ standard library.
- **SharedMixer-1.3.0-swiftpm.zip** — Download the ZIP and `SHA256SUMS` to the same folder. Run `shasum -a 256 -c SHA256SUMS` there, then unzip and add it as a local package: `.package(path: "../SharedMixer")`. Replace the whole folder when upgrading. Requires Swift 6 or later. It uses `unsafeFlags`, so it only works as a local dependency.

## Source & License

[Source code](https://github.com/cplus02/shared_mixer/archive/refs/tags/v1.3.0.tar.gz) · [Build instructions](https://github.com/cplus02/shared_mixer/blob/v1.3.0/README.md) · [API reference](https://github.com/cplus02/shared_mixer/blob/v1.3.0/docs/API.md) (both in Traditional Chinese)

Shared Mixer is released under the [MIT License](https://github.com/cplus02/shared_mixer/blob/v1.3.0/LICENSE). Third-party components keep [their own licenses](https://github.com/cplus02/shared_mixer/blob/v1.3.0/vendor/README.md).

## SHA-256

```text
47851c5a7818a8e7a8a64d8de84bdf83997cca4b90e0ca4b41b7ff8e322e3eaa  SharedMixer-1.3.0-swiftpm.zip
```
