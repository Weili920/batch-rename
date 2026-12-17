# 批次改檔名（batch-rename）

一次改一堆檔名，改之前先在清單看到每個新檔名：尋找取代（含正規表示式）、名稱範本（編號、照片拍攝日期、修改日期、資料夾名）、大小寫，撞名和不合法的名稱會標出來並跳過，可以復原上一次改名。功能與規則見 [docs/PLAN.md](docs/PLAN.md)。共用規則在上層的 `CLAUDE.md`；這裡只寫本專案的結構和例外。

## 結構
- `src/main.cpp`：視窗、WebView2、加入檔案（`IFileOpenDialog`、拖放、命令列、第二次啟動用 `WM_COPYDATA` 把路徑交給第一個）、讀檔案資訊和同資料夾的檔名、兩段式改名（`MoveAll`：先改成暫存名再改成新名，絕不覆蓋）、`undo.txt`；頁面訊息一律 `Defer` 後在 `OnPage` 處理
  - 拖放：WebView2 要允許外部拖放（沒有 `put_AllowExternalDrop(FALSE)`），頁面在 `drop` 呼叫 `chrome.webview.postMessageWithAdditionalObjects('drop', files)`，`OnPageMessage` 從 `AdditionalObjects` 的 `ICoreWebView2File` 拿路徑
- `src/core.h`：不碰 Windows 的邏輯（settings.txt、檔名合法性 `NameProblem`、EXIF 拍攝日期、頁面送來的 JSON 字串陣列、undo.txt、送給頁面的 JSON），`tests/core_test.cpp` 測
- `src/ui.html`：介面，新檔名全在頁面算（`newName`、`preview`）。純函式區 `// ---------- core (pure: no DOM) ----------` 到 `// ---------- page ----------`，`tests/core.test.js` 測（別改這兩行）
  - `nameProblem` 要和 core.h 的 `NameProblem` 一致：兩邊測試用同一組例子
- 資料在 `%LOCALAPPDATA%\BatchRename`：`settings.txt`、`state.json`（規則）、`undo.txt`、`window.bin`、`EBWebView\`

## 建置與驗證
- 建置 → `out\batch-rename.exe`（約 310 KB）；視窗類別 `Weili920.BatchRename`
- 測試：`node tests/core.test.js`、`build.ps1 -Test`
- 實際 exe 測試：在暫存資料夾建測試檔（JPEG 只要 SOI + APP1 Exif 就讀得到日期），`--data <暫存資料夾> <檔案路徑>` 啟動，用遠端除錯送 `addPaths:[...]`、改規則欄位後呼叫 `readRules()`、按 `rename`／`undo`，再看磁碟上的檔名
  - PowerShell 5.1 傳給 node 的參數裡的雙引號會被吃掉：含 JSON 的訊息先轉 base64 再傳
  - PowerShell 5.1 的 `ConvertTo-Json` 會把只有一個元素的陣列寫成單一值；單一個 PSCustomObject 沒有 `.Count`，要包 `@()`
  - `--data` 的測試副本不檢查單一實例，所以第二次啟動交路徑（`WM_COPYDATA`）測不到；拖放、檔案對話框也只能請使用者手動試

## 慣例
- 介面語言：英文和繁體中文（預設跟隨 Windows 慣用語言清單第一個，可切換）。頁面的字放 `WORDS`（兩種語言鍵要一致），HTML 用 `data-t`／`data-tip`；main.cpp 自己說的字放 `Words`（`kEnglish`／`kChinese`）
