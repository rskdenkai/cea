<p align="center">
  <img src="modern/CEA_modern/Assets/Square150x150Logo.scale-200.png" width="96" alt="Crazy Error Asseter" />
</p>
<h1 align="center">Crazy Error Asseter</h1>
<p align="center">
  An all-in-one Crazy Error assets tool for Windows.
</p>
<p align="center">
  English | <a href="README_zh.md">繁體中文</a>
</p>

## Compatibility

| Line | Bit | Supported OS | Front end |
| --- | --- | --- | --- |
| Modern | x64 Only | Windows 10 (1809+) / 11 | WinUI `core/modern/modern.exe` |
| Legacy | Both x86 and x64 | Windows Vista - 10 (1809-) | Win32 `core/legacy/legacy.exe` |
| Relive | x86 Only | Windows 2000 / XP | Win32 `relive.exe` |
| ReliveEX | x86 Only | Windows 9x / NT 4.0 | In development |

> Developer / Insider builds receive limited testing and are not the primary target. Basic functionality is expected but not guaranteed.

## Preview

| Modern | Legacy | Relive |
| :---: | :---: | :---: |
| <img src="preview/ModernEN.png" width="380" alt="Modern preview" /> | <img src="preview/LegacyEN.png" width="300" alt="Legacy preview" /> | <img src="preview/ReliveEN.png" width="260" alt="Relive preview" /> |

## How to use

Download `CEA_x.xx.zip` from Releases and run `CEA.exe`. One archive covers Windows 2000 through Windows 11: the universal x86 launcher dispatches Modern, Legacy or Relive for the running system.

On Windows 10 (1809+), the launcher downloads Microsoft's official Windows App Runtime installer when needed. No MSIX packages are bundled.

All editions share the same `config.ini`.

- `CEA.exe -modern` — force WinUI 3
- `CEA.exe -win32` — force Win32
- `CEA.exe -relive` — force Relive

## Antivirus False Positives

Microsoft Defender may occasionally flag `CEA.exe` as `Trojan:Win32/Wacatac.C!ml` or a similar machine-learning detection.

CEA includes screen capture, wallpaper and desktop icon changes, registry updates, and elevation helpers—behaviors that commonly trigger heuristic or behavioral analysis.

All release binaries are built from the source in this repository; if blocked, add the file to your exclusion or allowlist.

## Build

Requires CMake 4.3+, MSVC (VS 18 2026 / v145) + Windows App SDK for WinUI 3, and i686 MinGW-w64 for the Relive lines.

```bash
./build.sh                                # Debug, all targets (Git Bash)
./build.sh --target Modern --config Release
./build.sh --target Final                 # Release bundle -> releases/
```

On Windows PowerShell, use `./build.ps1 -Target Final`.

## Layout

- `src/core/` — shared C++11 core
- `src/win32/`, `src/relive/`, `src/launcher/` — native app layers
- `modern/CEA_modern/` — WinUI 3 XAML front end
- `resources/` — embedded locales, icons, avatars, and credits (`RCDATA`)

## Contributing

Contributions are welcome via Pull Requests, including new translations and translation updates.

To translate, open Settings → Advanced → Export Translation in the app, pick English (as a template) or another community-contributed language, then rename the file in `lang/` to the language you are translating and start translating.

Also update the metadata in the language file:

- `translator` — Translator (separate multiple names with commas)
- `language` — Language (localized name)
- `font` — UI font
- `font-fallback` — Fallback font for Western text

To debug a translation, put `xx-XX.json` in `lang/` folder, external files take precedence over embedded ones.

## License

Self-written code is licensed under the [MIT License](LICENSE).

This project is a rewrite; upstream projects serve as behavioral references only.
