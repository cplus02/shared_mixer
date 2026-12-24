# 耳機串音盲聽（EVIDENCE §8）

在 shared_mixer 根目錄執行（macOS、CMake、Swift、openmpt123、FluidSynth、FFmpeg、GNU shuf、shasum）：

```sh
bash tests/listening/run.sh ~/Downloads/tracker-modules-complex/01-pinball-dreams-beat-box.mod ~/Downloads/chopin_fantaisie-impromptu.mid ~/Downloads/TimGM6mb.sf2
```

可替換為熟悉的曲目（至少 35 秒）；第 4 參數可指定相鄰 midi_player 以外的原版 HeadphoneCrossfeed.swift。僅本機測試，不散布曲目或編譯產物。腳本成功結束才使用首行列出的新暫存目錄。

只提供 `blind/` 給聽者。兩曲各自洗牌，固定相同耳機音量、關閉額外音效。每曲先記下 A/B/C 各自的單耳壓迫感、樂器位置是否保留、具體時間點或無法分辨，再由負責人對照 `private/key.txt`。MIDI 熟悉程度請聽者確認。

截取 10–35 秒，MOD 左右分離 200%，三版共用相同輸入與預設共用庫保護、補償延遲；RMP 版先經原 Swift 串音，其餘為關閉或庫內 libbs2b。FFmpeg loudnorm 僅量測，整段固定增益至 −26 LUFS，複測容許 ±0.1 LU、峰值 ≤ −1 dBTP。非產品響度功能。於 `private/` 執行 `shasum -a 256 -c outputs.sha256` 核對輸出，`inputs.sha256` 核對來源；重跑盲碼會變。

# 殘響空間大小盲聽

在 shared_mixer 根目錄執行（macOS、CMake、C++ 編譯器、FFmpeg、GNU shuf、shasum；模組另需 openmpt123，MIDI 另需 FluidSynth）：

```sh
SOUNDFONT=~/Downloads/TimGM6mb.sf2 bash tests/listening/reverb.sh ~/Downloads/chopin_fantaisie-impromptu.mid ~/Music/song.flac
```

可給一首或多首：WAV／FLAC／MP3 等 FFmpeg 可讀的檔、`.mod/.xm/.s3m/.it`，或 `.mid`（必須設 `SOUNDFONT`）。每首至少 35 秒，取 10–35 秒，先衰減 12 dB。僅本機測試，不散布曲目。腳本成功結束才使用首行列出的新暫存目錄。

四個候選（其餘殘響參數用上游預設，`MIX=0.3`）：

| 名稱 | `roomMs` | `rt20` |
|---|---|---|
| small | 30 | 0.17 |
| medium | 60 | 0.4 |
| current（現有預設） | 80 | 1.0 |
| large | 120 | 1.2 |

這些參數只是盲聽候選，不是產品設定。

只提供 `blind/` 給聽者。`<序號>-reference.wav` 是公開標示的無殘響版；A–D 每首各自洗牌。固定相同耳機音量，關閉額外音效。每首記三件事：

1. 空間大小是否分得出來。
2. 是否糊掉細節。
3. 願不願意拿來聽歌。

聽完再由負責人對照 `private/key.txt`（代號、名稱與參數、響度）。序號對應的曲目在 `private/songs.txt`。

四版與參考版都經同一個預設共用庫保護、補償延遲。整段固定增益至 −26 LUFS，複測 ±0.1 LU、峰值 ≤ −1 dBTP。模組用 openmpt123 預設的左右分離。於 `private/` 執行 `shasum -a 256 -c outputs.sha256` 核對輸出，`inputs.sha256` 核對來源；重跑盲碼會變。
