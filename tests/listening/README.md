# 耳機串音盲聽（EVIDENCE §8）

在 shared_mixer 根目錄執行（macOS、CMake、Swift、openmpt123、FluidSynth、FFmpeg、GNU shuf、shasum）：

```sh
bash tests/listening/run.sh ~/Downloads/tracker-modules-complex/01-pinball-dreams-beat-box.mod ~/Downloads/chopin_fantaisie-impromptu.mid ~/Downloads/TimGM6mb.sf2
```

可替換為熟悉的曲目（至少 35 秒）；第 4 參數可指定相鄰 midi_player 以外的原版 HeadphoneCrossfeed.swift。僅本機測試，不散布曲目或編譯產物。腳本成功結束才使用首行列出的新暫存目錄。

只提供 `blind/` 給聽者。兩曲各自洗牌，固定相同耳機音量、關閉額外音效。每曲先記下 A/B/C 各自的單耳壓迫感、樂器位置是否保留、具體時間點或無法分辨，再由負責人對照 `private/key.txt`。MIDI 熟悉程度請聽者確認。

截取 10–35 秒，MOD 左右分離 200%，三版共用相同輸入與預設共用庫保護、補償延遲；RMP 版先經原 Swift 串音，其餘為關閉或庫內 libbs2b。FFmpeg loudnorm 僅量測，整段固定增益至 −26 LUFS，複測容許 ±0.1 LU、峰值 ≤ −1 dBTP。非產品響度功能。於 `private/` 執行 `shasum -a 256 -c outputs.sha256` 核對輸出，`inputs.sha256` 核對來源；重跑盲碼會變。
