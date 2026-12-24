# SwiftPM 離線原始碼套件

從 shared_mixer 根目錄執行（macOS，需 CMake ≥3.18、Clang、patch、shasum、Swift 6）：

```sh
out=$(mktemp -d /tmp/mixer.XXXXXX)
sh swiftpm/generate.sh "$out/SharedMixer"
swift build --package-path "$out/SharedMixer" --scratch-path "$out/build"
# 比對現有 CMake Release 產物，僅基準端連結該靜態庫
sh swiftpm/check.sh /absolute/path/to/libshared_mixer.a
```

`Package.swift` 是範本；使用產出的 SharedMixer 目錄，不是這個目錄。消費端用 `.package(path: "../SharedMixer")`、目標依賴 `.product(name: "SharedMixer", package: "SharedMixer")`、`import SharedMixer`，透過 C API 使用。相對位置依工作區調整。產物根目錄的 `LICENSE` 適用於自有程式；`Core/deps/` 保留第三方原授權。產物只含原始碼、授權與 manifest，勿編修或另行維護；每次來源改動後從鎖定的 shared_mixer 快照重新匯出到新目錄。腳本不覆寫既有目錄，manifest 不執行產生步驟。

Swift 6.4.4 的 build tool plugin 對生成的 `.cpp` 警告 `C source file generation not enabled`，因此重用 CMake configure 的離線副本與修補流程。升版須審查 vendor 清單、兩份補丁及套用結果，再更新 `inputs.sha256` 和 `generate.sh` 的結果雜湊。C 與 C++ 共用 `cSettings` 的三個旗標，對齊根目錄 CMake；因使用 `unsafeFlags`，僅支援本機 path 依賴，不當作版本化遠端產品。

RMP 使用 Swift tools 6.0、macOS 27；xcode-27 CI 只 checkout 自身，跑 fetch-deps、swift build、Release test，不保證存在相鄰專案。因此 RMP 把匯出的套件副本放在自身 `Packages/SharedMixer`；本庫更新後，須重新匯出並由 RMP 專案替換，不會自動同步。
