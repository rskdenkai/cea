<p align="center">
  <img src="modern/CEA_modern/Assets/Square150x150Logo.scale-200.png" width="96" alt="Crazy Error Asseter" />
</p>
<h1 align="center">Crazy Error Asseter</h1>
<p align="center">
  適用於 Windows 的整合式 Crazy Error 素材工具。
</p>
<p align="center">
  <a href="README.md">English</a> | 繁體中文
</p>

## 相容性

| 版本線 | 位元 | 支援系統 | 前端 |
| --- | --- | --- | --- |
| Modern | 僅 x64 | Windows 10 (1809+) / 11 | WinUI `core/modern/modern.exe` |
| Legacy | x86 與 x64 | Windows Vista ~ 10 (1809 以前) | Win32 `core/legacy/legacy.exe` |
| Relive | 僅 x86 | Windows 2000 / XP | Win32 `core/relive.exe` |
| ReliveEX | 僅 x86 | Windows 9x / NT 4.0 | 開發中 |

> Developer／Insider 版本未經詳細測試，並非主要開發目標。基本功能應可正常運作，但不保證完整。

## 預覽

| Modern | Legacy | Relive |
| :---: | :---: | :---: |
| <img src="preview/Modern.png" width="380" alt="Modern 預覽" /> | <img src="preview/Legacy.png" width="300" alt="Legacy 預覽" /> | <img src="preview/Relive.png" width="260" alt="Relive 預覽" /> |

## 執行

請至 Releases 下載。

> Windows 11，以及 Windows 2000 ~ Windows 10 (1809 以前)：
> 
> 直接下載 `CEA_x.xx.zip` 即可。

> Windows 10 (1809+)：
> 
> 建議使用 `CEA_x.xx_runtime.zip`，或手動安裝 `Windows App Runtime 2.x（MSIX 套件 ≥ 2.7.2.0）`。

執行 `CEA.exe`，三線共用 `config.ini`。

- `CEA.exe -modern` — 強制使用 WinUI 3
- `CEA.exe -win32` — 強制使用 Legacy 前端
- `CEA.exe -relive` — 強制使用 Relive 前端

## 防毒軟體誤報

Microsoft Defender 偶爾會將 `CEA.exe` 誤判為 `Trojan:Win32/Wacatac.C!ml` 或類似的機器學習偵測結果。

CEA 本身包含螢幕擷取、桌布與桌面圖示調整、登錄檔設定及權限提升協助程式等功能，這類行為較容易觸發啟發式或行為分析。

所有發行執行檔皆由本儲存庫的原始碼建置；若遭防毒軟體誤攔截，將該檔案加入排除或允許清單即可。

## 建置

需要 CMake 4.3+、Ninja、MinGW-w64（x86_64 與 i686），以及 MSVC＋Windows App SDK（供 WinUI 3 使用）。

```bash
./build.sh                                # Debug，全部目標（Git Bash）
./build.sh --target Modern --config Release
./build.sh --target Final                 # Release 發行包 -> releases/
```

Windows PowerShell 可執行 `.\build.ps1 -Target Final`。

## 目錄

- `src/core/` — 共用 C++11 核心
- `src/win32/`、`src/relive/`、`src/launcher/` — 原生應用層
- `modern/CEA_modern/` — WinUI 3 XAML 前端
- `resources/` — 內嵌語系、圖示、頭像與致謝名單（`RCDATA`）

## 貢獻

歡迎提交 Pull Request 參與貢獻；如需新增或更新翻譯，也歡迎透過 Pull Request 提交。

若要翻譯，在程式中依次按下設定 → 進階 → 匯出翻譯檔，選擇英文（作為範本）或其他社群貢獻的語言，之後在 `lang` 中依要翻譯的語言更改檔案名稱，再開始翻譯。

語言檔中的詮釋資料也請記得修改：

- `translator` — 譯者（若有多位，以半角逗號分開）
- `language` — 語言（在地化名稱）
- `font` — 介面所使用的字型
- `font-fallback` — 介面西文後備字型

如需除錯譯文，請在 `lang` 資料夾中放入對應 `xx-XX.json`，外置檔優先於內嵌檔。

## 授權

自行撰寫的程式碼採 [MIT License](LICENSE)。

本專案為重寫，上游僅作為行為規格參考。
