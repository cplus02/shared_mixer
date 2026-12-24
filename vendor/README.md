# 離線依賴

Basics、DSP 與 libbs2b 的套件授權分別見 [MIT](basics/LICENSE.txt)、[MIT](dsp/LICENSE.txt)、[MIT](libbs2b/COPYING)。另依 `basics/include/stfx/stfx-library.h` 檔頭，在同目錄補入 [Boost Software License 1.0](basics/include/stfx/LICENSE.txt)（[官方全文](https://www.boost.org/LICENSE_1_0.txt)）。散布時保留各原始聲明。

官方壓縮檔與 SHA-256（版本見 `docs/EVIDENCE.md`）：

- libebur128 1.2.6（[MIT](libebur128/COPYING)，使用系統 `sys/queue.h`）https://codeload.github.com/jiixyj/libebur128/tar.gz/refs/tags/v1.2.6 `baa7fc293a3d4651e244d8022ad03ab797ca3c2ad8442c43199afe8059faa613`
- basics https://codeload.github.com/Signalsmith-Audio/basics/tar.gz/369e906e03760ec219d07b06fa06dc4fd099f377 `70c40cd9f3ebab2f7cc5c1b929bca4cb554370be82e255317469609ce09261e6`
- dsp https://codeload.github.com/Signalsmith-Audio/dsp/tar.gz/ca390d28c41ea5108a528e2e81faa4088f2f8ac8 `2fbf7ab385d4cfe6d6b381185bcb6cbc055bdabbb9faf5241576b60fce12f0a8`
- libbs2b https://downloads.sourceforge.net/project/bs2b/libbs2b/3.1.0/libbs2b-3.1.0.tar.gz `6aaafd81aae3898ee40148dd1349aab348db9bfae9767d0e66e0b07ddd4b2528`

只取需要的原檔與授權，去除壓縮檔頂層目錄。`SHA256SUMS` 逐檔鎖定。`cmake/Dependencies.cmake` 在建置目錄以 `patch` 套用 `patches/basics.patch`（重設第四段延遲，避免舊聲）與 `patches/libbs2b.patch`（float/double 含大小端保留超過 ±1 的峰值，整數不變）。升級時重新核對來源及兩項回歸。

從專案根目錄獨立驗證：

```sh
cmake -S tests/upstream -B build/upstream
cmake --build build/upstream
(cd build/upstream && ctest --output-on-failure)
```
