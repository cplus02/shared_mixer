# 執行期驗收

從專案根目錄，以單一組態 Release 建置（不開 sanitizer 或 LTO）：

```sh
build=$(mktemp -d /tmp/sm-runtime.XXXXXX)
cmake -S . -B "$build" -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --target sm_runtime sm_longplay -j 4
(cd "$build" && ctest -V -R '^sm_(runtime|longplay)$')
"$build/tests/runtime/sm_longplay" 600  # 可改 1–86400 秒
```

- `sm_runtime`：48 kHz、容量 4096。先記錄完整鏈建立配置次數，再逐次讓第 N 次配置失敗，檢查 `SM_ERR_MEMORY`、空指標與成功配置／釋放次數平衡（不是逐址漏洩檢查）。另從預設設定開始，在建立後、銷毀前計數，要求保護與完全旁路兩種模式的查詢、兩種 PCM 排列、平滑中改值、排空中重設、完整排空、錯誤時序及復原都零配置、零釋放。監看期間也查音場預設，並在處理、過渡與排空中改音場；監看外另印出改音場後第一幀的耗時（1,000 次的中位數與最大值），不當通過門檻。
- 單執行緒測試程式替換全域 C++ `new/delete`（含陣列、一般 nothrow、Apple/Linux 支援時含對齊版）。macOS 一般建置以 malloc zone 轉送、Linux 以連結器 `--wrap` 監看靜態連入的 `malloc/calloc/realloc/free`，預期至少捕捉 libbs2b 的配置；其他環境僅驗 C++。不保證涵蓋動態庫內部、其他配置介面、鎖或 I/O。
- `sm_longplay`：不載入攔截器，單一實例連續跑固定非預設十段 EQ、殘響、寬度、串音、增益與保護。48 kHz 雙聲道，預設 60 秒，交替分離／交錯及 1、64、333、4096 幀，最後一塊截至指定長度。單調時鐘包含可重現的雜訊產生、處理、逐樣本有限值與 ±1 檢查、RMS 累計；不含建立、銷毀、排空、裝置與檔案。回報音訊秒數／實耗秒數，非最壞回呼延遲，不用機器速度當通過門檻。

本次 macOS arm64、AppleClang 21、Release 實測：建立 40 次配置（其中 C 1 次），40 個失敗點全通過，兩種模式監看期間配置／釋放均 0。600 秒音訊共 25,636 塊，實耗 10.9897 秒（54.60 倍即時，RMS 0.349900）。僅代表本次核心與環境。
