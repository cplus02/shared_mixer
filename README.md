# shared_mixer：共用後期混音核心

`midi_player`（Swift）與 `tracker_music_player`（Rust）共用的後期混音專案。目標是聲音只在一處開發，兩邊編譯同一份原始碼。

> **2026-12-24：[C API v1](docs/API.md) 已建成，兩個播放器的原始碼都已接入。** 整合驗收由各播放器專案負責，本庫未代為驗證。實測與限制見 [EVIDENCE](docs/EVIDENCE.md)。
>
> v1.2.0 新增版本查詢、排尾音期間改設定、分段響度與真峰值量測（見 [API](docs/API.md)）；都是選用，既有呼叫與輸出不變。`midi_player` 2.2.3 已使用版本查詢與排尾音期間改設定；分段量測尚無播放器使用。
>
> v1.3.0 新增四種[殘響音場](docs/API.md#殘響音場)與自訂空間，預設輸出不變，播放器尚未使用。
>
> | 播放器 | 取用方式 | 曲目音量平衡 |
> |---|---|---|
> | `midi_player` | 專案內的 SwiftPM 副本 `Packages/SharedMixer`，更新須重新匯出 | 副本（1.2.0）已有 API，尚未使用 |
> | `tracker_music_player` | 預設直接編譯相鄰的本目錄，可用 `SHARED_MIXER_DIR` 改指定 | 已使用 |
>
> 本目錄的改動會直接進入 tracker 的下一次建置。需要固定版本時，把 `SHARED_MIXER_DIR` 指向某個 Git 標籤的獨立副本。

本專案只維護混音庫與公開 C API。播放器接入、驗收與舊鏈退役由各播放器專案負責，相關設計僅供參考。版本以 Git 標籤標示。

自有程式採 [MIT](LICENSE)。第三方程式依[各自授權](vendor/README.md)散布，請保留原聲明。

## 取得

```sh
git clone --branch v1.3.0 https://github.com/cplus02/shared_mixer.git
```

Swift 專案可改用[發行頁](https://github.com/cplus02/shared_mixer/releases)的 SwiftPM 原始碼包。

## 離線建置與重跑

從專案根目錄執行。以下用 macOS arm64、單一組態 CMake ≥ 3.18、Apple Clang、`patch`、`shasum`；後兩項驗證另需 Swift 6、`rustc`（edition 2021）及 libc++。

一鍵檢查（macOS，工具同上）：`sh tests/check.sh`，依序跑 vendor 校驗、Release 全部測試、互通、SwiftPM、ASan／UBSan 與 TSan；以下是手動指令。

```sh
b=$(mktemp -d /tmp/sm-doc.XXXXXX)
(cd vendor && shasum -a 256 -c SHA256SUMS)
cmake -S . -B "$b" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build "$b" -j 4
(cd "$b" && ctest -V)
sh tests/interop/run.sh "$b/libshared_mixer.a"
sh swiftpm/check.sh "$b/libshared_mixer.a"
```

使用 [shared_mixer.h](include/shared_mixer.h) 和 `$b/libshared_mixer.a`，連結 C++ 執行庫。依賴與修補見 [vendor](vendor/README.md)；[SwiftPM](swiftpm/README.md) 需先產生本機來源套件，不直接引用範本。

## 結論

- **做一套 C++ 共用核心**，對外只開小型 C 介面。
- **不自研聲音演算法。** 等化、殘響、限幅用 [Signalsmith](https://github.com/Signalsmith-Audio/basics)，耳機串音用 [libbs2b](https://bs2b.sourceforge.net/)。
- **自己只寫控制層和小修補**：切換、清空、延遲、尾音、預設值，以及修掉上游的坑。現成方案沒有的功能就先不做，不自己補一個。
- **曲目間音量平衡預設關閉。** 使用 libebur128 離線量測整首歌曲，播放時套用固定增益，不壓縮曲內強弱。見 [API 接法](docs/API.md#曲目間音量平衡選用)。
- **耳機串音是選用功能，預設關閉。** 兩端接入要求：一般匯出和分軌都不套用，只有明選「匯出耳機版」才套用。
- **優先順序**：穩定性 → 可維護性 → 速度。
- **只接管「作品已混成立體聲之後」的處理**。兩邊各自的音源、作品效果與分軌不搬。
- **RMP 不沿用舊音場。** RMP 專注作品還原；聆聽混音、主音量處理與輸出保護交給共用核心，不以舊音色相容為目標。

## 文件

| 文件 | 內容 | 什麼時候看 |
|---|---|---|
| [docs/DESIGN.md](docs/DESIGN.md) | 分工、接法、實作順序、驗收門檻 | 動手實作前 |
| [docs/RMP.md](docs/RMP.md) | RMP 需求、限制、接入風險與成本估算 | 設計 API、評估改造範圍時 |
| [docs/EVIDENCE.md](docs/EVIDENCE.md) | 盲聽、量測、已知漏洞、測試限制 | 想知道為什麼這樣選 |
| [docs/REPLY-true-peak-headroom.md](docs/REPLY-true-peak-headroom.md) | 輸出天花板與真峰值的下游交付說明、六項驗收 | 播放器換版時 |
| [docs/shared_mixer-tracker.html](docs/shared_mixer-tracker.html) | 專案進度追蹤頁（開瀏覽器看） | 想知道現在做到哪 |

## 待負責人決定

| 項目 | 建議 | 狀態 |
|---|---|---|
| 殘響最終定案 | Signalsmith | 2026-12-24 已定案：Signalsmith，四種音場加自訂 |
| 耳機串音聽感 | libbs2b | 已採用，待盲聽確認（做法見 [EVIDENCE](docs/EVIDENCE.md)） |
