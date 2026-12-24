# 耳機串音盲聽（EVIDENCE §8）

在 shared_mixer 根目錄執行（macOS、CMake、Swift、openmpt123、FluidSynth、FFmpeg、GNU shuf、shasum）：

```sh
bash tests/listening/run.sh ~/Downloads/tracker-modules-complex/01-pinball-dreams-beat-box.mod ~/Downloads/chopin_fantaisie-impromptu.mid ~/Downloads/TimGM6mb.sf2
```

可替換為熟悉的曲目（至少 35 秒）；第 4 參數可指定相鄰 midi_player 以外的原版 HeadphoneCrossfeed.swift。僅本機測試，不散布曲目或編譯產物。腳本成功結束才使用首行列出的新暫存目錄。

只提供 `blind/` 給聽者。兩曲各自洗牌，固定相同耳機音量、關閉額外音效。每曲先記下 A/B/C 各自的單耳壓迫感、樂器位置是否保留、具體時間點或無法分辨，再由負責人對照 `private/key.txt`。MIDI 熟悉程度請聽者確認。

截取 10–35 秒，MOD 左右分離 200%，三版共用相同輸入與預設共用庫保護、補償延遲；RMP 版先經原 Swift 串音，其餘為關閉或庫內 libbs2b。FFmpeg loudnorm 僅量測，整段固定增益至 −26 LUFS，複測容許 ±0.1 LU、峰值 ≤ −1 dBTP。非產品響度功能。於 `private/` 執行 `shasum -a 256 -c outputs.sha256` 核對輸出，`inputs.sha256` 核對來源；重跑盲碼會變。

# 殘響強度試聽（公開標示）

目的：殘響比例依音場種類而定。每種音場有三個強度，由聽者挑。這是公開標示的調校，不是盲聽。

第三輪已定案（2026-12-24）：四種音場一律採用 mid。腳本保留供日後調校。

在 shared_mixer 根目錄執行（macOS、CMake、C++ 編譯器、FFmpeg、shasum；模組另需 openmpt123，MIDI 另需 FluidSynth）：

```sh
SOUNDFONT=~/Downloads/TimGM6mb.sf2 bash tests/listening/reverb.sh ~/Downloads/chopin_fantaisie-impromptu.mid ~/Music/song.flac
```

可給一首或多首：WAV／FLAC／MP3 等 FFmpeg 可讀的檔、`.mod/.xm/.s3m/.it`，或 `.mid`（必須設 `SOUNDFONT`）。每首至少 35 秒，取 10–35 秒，先衰減 12 dB。MIDI 渲染時關閉 FluidSynth 自己的殘響與合唱。僅本機測試，不散布曲目。腳本成功結束才使用首行列出的新暫存目錄。

三個強度欄是 `MIX`（其餘殘響參數用上游預設）：

| 音場 | 正式名稱 | `roomMs` | `rt20` | light | mid | strong |
|---|---|---|---|---|---|---|
| small | 小房間 | 30 | 0.17 | 0.30 | 0.37 | 0.46 |
| medium | 室內廳 | 60 | 0.40 | 0.30 | 0.38 | 0.46 |
| midhall | 中型廳 | 70 | 0.66 | 0.33 | 0.41 | 0.49 |
| hall（現有預設的空間） | 大廳 | 80 | 1.00 | 0.35 | 0.44 | 0.52 |

mid 欄是各[正式音場](../../docs/API.md#殘響音場)的建議比例。light 與 strong 只供試聽，不是產品設定。

`reverb_measure.cpp` 量測各組參數的 RT60，以及全濕相對原音的響度差。用法是 `reverb_measure ROOM_MS RT20 [ROOM_MS RT20 ...]`。第一個參數加 `--c80`，改印各比例原音／殘響混合的清晰度 C80，以及純殘響的 C80。編譯指令見檔頭。

檔案在 `listen/<序號>/`，檔名標示音場與強度，同一音場排在一起。序號對應的曲目在 `private/songs.txt`。固定相同耳機音量，關閉額外音效。聽法：

1. 先聽 `00-reference.wav`（無殘響）。
2. 再聽同一音場，由淡到濃：light、mid、strong。
3. 每種音場回答：「哪個強度最合適，或需要更淡／更濃」。
4. 不同曲子答案不同，就分開記。

各版與參考版都經同一個預設共用庫保護、補償延遲。整段固定增益至 −26 LUFS，複測 ±0.1 LU、峰值 ≤ −1 dBTP。模組用 openmpt123 預設的左右分離。每檔參數與響度在 `private/levels.txt`。於 `private/` 執行 `shasum -a 256 -c outputs.sha256` 核對輸出，`inputs.sha256` 核對來源。
