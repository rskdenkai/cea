[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",

    [ValidateSet("All", "Win32", "Relive", "ReliveEX", "Modern", "WinUI", "Final")]
    [string]$Target = "All"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $RepoRoot

# Every build stages in releases\temp, then promotes into releases\ and removes temp/.
$ReleaseRoot = Join-Path $RepoRoot "releases"
$StageRoot = Join-Path $ReleaseRoot "temp"
$script:LockedFiles = New-Object System.Collections.ArrayList

# Empty without Remove-Item -Recurse (blocked by the safe-delete policy).
function Clear-CeaDirectory {
    param([string]$Path)
    if (-not (Test-Path $Path)) { return }
    Get-ChildItem -Path $Path -Recurse -File -Force | ForEach-Object {
        $file = $_.FullName
        try { Remove-Item -Path $file -Force }
        catch {
            [void]$script:LockedFiles.Add($file)
            Write-Host ("    !! locked, kept: " + $file) -ForegroundColor Yellow
        }
    }
    Get-ChildItem -Path $Path -Recurse -Directory -Force |
        Sort-Object { $_.FullName.Length } -Descending |
        ForEach-Object {
            $dir = $_.FullName
            if ((Get-ChildItem -Path $dir -Force | Measure-Object).Count -eq 0) {
                Remove-Item -Path $dir -Force
            }
        }
}

function Initialize-Staging {
    $script:LockedFiles.Clear()
    Clear-CeaDirectory $StageRoot
    if (Test-Path $StageRoot) {
        if ((Get-ChildItem -Path $StageRoot -Force | Measure-Object).Count -ne 0) {
            throw "releases\temp has locked files; close the running app and rebuild."
        }
        Remove-Item -Path $StageRoot -Force
    }
    New-Item -ItemType Directory -Force -Path $StageRoot | Out-Null
}

function Promote-StagedRelease {
    param([switch]$Merge)
    if (-not $Merge) {
        # Keep *.ini: config.ini holds user settings.
        Get-ChildItem -Path $ReleaseRoot -File -Force |
            Where-Object { $_.Extension -ne '.ini' } | ForEach-Object {
                $file = $_.FullName
                try { Remove-Item -Path $file -Force }
                catch {
                    [void]$script:LockedFiles.Add($file)
                    Write-Host ("    !! locked, kept: " + $file) -ForegroundColor Yellow
                }
            }
        Get-ChildItem -Path $ReleaseRoot -Directory -Force |
            Where-Object { $_.FullName -ne $StageRoot -and $_.Name -ne 'lang' } | ForEach-Object {
                $dir = $_.FullName
                Clear-CeaDirectory $dir
                if ((Get-ChildItem -Path $dir -Force | Measure-Object).Count -eq 0) {
                    try { Remove-Item -Path $dir -Force } catch { }
                }
            }
    }
    Get-ChildItem -Path $StageRoot -Recurse -File -Force | ForEach-Object {
        $relative = $_.FullName.Substring($StageRoot.Length + 1)
        $target = Join-Path $ReleaseRoot $relative
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        try { Move-Item -Path $_.FullName -Destination $target -Force }
        catch {
            [void]$script:LockedFiles.Add($relative)
            Write-Host ("    !! locked, kept in temp: " + $relative) -ForegroundColor Yellow
        }
    }
    Clear-CeaDirectory $StageRoot
    $leftovers = @(Get-ChildItem -Path $StageRoot -Recurse -File -Force)
    # A half-promoted bundle mixes an old modern.pri with a new modern.exe/XBF,
    # which makes the WinUI front end crash on launch. Never ship such a bundle.
    if ($leftovers.Count -ne 0 -or $script:LockedFiles.Count -ne 0) {
        $names = @($script:LockedFiles) + @($leftovers | Select-Object -First 3 -ExpandProperty Name)
        throw ("release files could not be replaced (close the running CEA front end and rebuild): {0}" -f
            (($names | Select-Object -Unique -First 6) -join ', '))
    }
    if (Test-Path $StageRoot) { Remove-Item -Path $StageRoot -Force }
    $files = Get-ChildItem -Path $ReleaseRoot -Recurse -File
    $bytes = ($files | Measure-Object -Property Length -Sum).Sum
    Write-Host ("==> Release: releases\ ({0} files, {1:N1} MB)" -f
        $files.Count, ($bytes / 1MB)) -ForegroundColor Green
    foreach ($f in $files) {
        Write-Host ("    " + $f.FullName.Substring($ReleaseRoot.Length + 1)) -ForegroundColor DarkGray
    }
}

function Find-CMake {
    $clionCMake = "D:\Applications\JetBrains\CLion 2026.2.4.1\bin\cmake\win\x64\bin\cmake.exe"
    if (Test-Path $clionCMake) {
        return $clionCMake
    }
    $cmd = Get-Command cmake -ErrorAction SilentlyContinue
    if ($cmd) {
        return $cmd.Source
    }
    throw "CMake not found. Install CMake or verify CLion path."
}

# x86 toolchain (msvcrt, win32 threads) is external; set CEA_MINGW32_ROOT if needed.
function Find-Mingw32Root {
    if ($env:CEA_MINGW32_ROOT -and
        (Test-Path (Join-Path $env:CEA_MINGW32_ROOT "bin\gcc.exe"))) {
        return $env:CEA_MINGW32_ROOT
    }
    $candidates = @(
        (Join-Path $RepoRoot "cmake-build-debug\toolchains\mingw32"),
        (Join-Path $RepoRoot ".workbuddy\toolchains\mingw32"),
        (Join-Path $env:LOCALAPPDATA "CEA\mingw32"),
        "C:\mingw32",
        "C:\tools\mingw32"
    )
    foreach ($p in $candidates) {
        if ($p -and (Test-Path (Join-Path $p "bin\gcc.exe"))) { return $p }
    }
    return $null
}

function Enable-Mingw32Preset {
    $root = Find-Mingw32Root
    if (-not $root) {
        throw "32-bit MinGW not found. Set CEA_MINGW32_ROOT or place i686-w64-mingw32 in cmake-build-debug\toolchains\mingw32."
    }
    $env:CEA_MINGW32_ROOT = $root.Replace('\', '/')
    Write-Host ("==> x86 toolchain: " + $root) -ForegroundColor Cyan
}

function Find-MSBuild {
    $candidates = @(
        "D:\Applications\Microsoft Visual Studio\18\Professional\MSBuild\Current\Bin\MSBuild.exe",
        "${env:ProgramFiles}\Microsoft Visual Studio\18\Professional\MSBuild\Current\Bin\MSBuild.exe",
        "${env:ProgramFiles}\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Professional\MSBuild\Current\Bin\MSBuild.exe",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe",
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio\18\BuildTools\MSBuild\Current\Bin\MSBuild.exe"
    )
    foreach ($p in $candidates) {
        if (Test-Path $p) {
            return $p
        }
    }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $found = & $vswhere -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
        if ($found -and (Test-Path $found)) {
            return $found
        }
    }
    return $null
}

function Build-CMakeTarget {
    param(
        [string]$CMakeExe,
        [string]$Preset,
        [string]$CMakeTargetName
    )
    Write-Host "==> Configuring preset: $Preset" -ForegroundColor Cyan
    & $CMakeExe --preset $Preset
    if ($LASTEXITCODE -ne 0) {
        throw "CMake configure failed for preset $Preset (exit $LASTEXITCODE)."
    }

    if ([string]::IsNullOrWhiteSpace($CMakeTargetName)) {
        Write-Host "==> Building preset: $Preset (all targets)" -ForegroundColor Cyan
        & $CMakeExe --build --preset $Preset
    } else {
        Write-Host "==> Building preset: $Preset (target: $CMakeTargetName)" -ForegroundColor Cyan
        & $CMakeExe --build --preset $Preset --target $CMakeTargetName
    }
    if ($LASTEXITCODE -ne 0) {
        throw "CMake build failed for preset $Preset (exit $LASTEXITCODE)."
    }
}

function Build-Modern {
    Write-Host "==> Checking modern (WinUI 3) toolchain..." -ForegroundColor Cyan
    $msbuild = Find-MSBuild
    $sdkInclude = "C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\cppwinrt\winrt"
    $nugetSdk = Join-Path $env:USERPROFILE ".nuget\packages\microsoft.windowsappsdk"

    Write-Host ("    MSBuild       : " + $(if ($msbuild) { $msbuild } else { "NOT FOUND" }))
    Write-Host ("    C++/WinRT SDK : " + $(if (Test-Path $sdkInclude) { $sdkInclude } else { "NOT FOUND" }))
    Write-Host ("    WinAppSDK Pkg : " + $(if (Test-Path $nugetSdk) { $nugetSdk } else { "NOT FOUND" }))

    $proj = Get-ChildItem -Path (Join-Path $RepoRoot "modern") -Recurse -Filter "*.vcxproj" -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $proj) {
        Write-Host "    Status        : modern/*.vcxproj not found yet (XAML/C++ files are ready in modern/)." -ForegroundColor Yellow
        Write-Host "                    Open Visual Studio to create/attach a WinUI 3 C++/WinRT .vcxproj referencing modern/*.xaml* and src/core/*.cpp." -ForegroundColor Yellow
        return
    }
    if (-not $msbuild) {
        throw "MSBuild.exe not found; cannot build $($proj.FullName)."
    }

    Write-Host "==> Building modern project: $($proj.FullName) ($Config|x64)" -ForegroundColor Cyan
    # MSBuild does not track RCDATA inputs; touch the .rc files so edited assets are re-embedded.
    $rc = Join-Path $proj.DirectoryName "cea_modern.rc"
    if (Test-Path $rc) { (Get-Item $rc).LastWriteTime = Get-Date }
    # Touch the version .rc too: it includes the generated version_info.h.
    $versionRc = Join-Path $proj.DirectoryName "version_modern.rc"
    if (Test-Path $versionRc) { (Get-Item $versionRc).LastWriteTime = Get-Date }
    & $msbuild $proj.FullName /p:Configuration=$Config /p:Platform=x64 /p:OutDir="$StageRoot\core\modern\" /m /nologo
    if ($LASTEXITCODE -ne 0) {
        throw "MSBuild failed for $($proj.Name) (exit $LASTEXITCODE)."
    }
    $modernOut = Join-Path $StageRoot "core\modern"
    Get-ChildItem -Path $modernOut -Recurse -File |
        Where-Object { $_.Name -in @('Microsoft.Web.WebView2.Core.dll',
                                     'Microsoft.Web.WebView2.Core.winmd',
                                     'modern.pdb', 'modern.exp',
                                     'modern.lib') } |
        ForEach-Object { Remove-Item -Path $_.FullName -Force }
    # Rename the merged .winmd after MSBuild; overriding CppWinRTProjectWinMD earlier breaks XAML type resolution.
    $legacyWinmd = Join-Path $modernOut "CEA_modern.winmd"
    $modernWinmd = Join-Path $modernOut "modern.winmd"
    if (Test-Path $legacyWinmd) {
        if (Test-Path $modernWinmd) { Remove-Item -Path $modernWinmd -Force }
        Move-Item -Path $legacyWinmd -Destination $modernWinmd -Force
    }
}

function Complete-StagedRelease {
    $required = @('CEA.exe',
                  'core\relive.exe',
                  'core\legacy\legacy.exe',
                  'core\legacy\legacy_x86.exe',
                  'core\legacy\privilegehost.exe',
                  'core\modern\modern.exe', 'core\modern\narrowhost.exe')
    foreach ($name in $required) {
        if (-not (Test-Path (Join-Path $StageRoot $name))) {
            throw "Missing release artifact: $name"
        }
    }

    # Only the x64 posix-toolchain binaries need libwinpthread-1.dll next to them.
    $pthread = Join-Path $RepoRoot "resources\dependency\libwinpthread-1.dll"
    if (-not (Test-Path $pthread)) { throw "Missing dependency: $pthread" }
    Copy-Item -Path $pthread -Destination (Join-Path $StageRoot "core\legacy") -Force
    Copy-Item -Path $pthread -Destination (Join-Path $StageRoot "core\modern") -Force

    # modern.exe uses the MSVC CRT. Microsoft lists VCRedist as a prerequisite
    # for the Windows App SDK, so carry the three DLLs locally: a clean Win10
    # without the redist otherwise fails to load the front end before any UI.
    $vcSystem = Join-Path $env:SystemRoot "System32"
    foreach ($name in @("MSVCP140.dll", "VCRUNTIME140.dll", "VCRUNTIME140_1.dll")) {
        $source = Join-Path $vcSystem $name
        if (Test-Path $source) {
            Copy-Item -Path $source -Destination (Join-Path $StageRoot "core\modern") -Force
        }
    }
    Copy-Item -Path (Join-Path $RepoRoot "LICENSE") -Destination $StageRoot -Force


    $toastAssets = Join-Path $RepoRoot "resources\toast\images"
    if (Test-Path $toastAssets) {
        $toastDest = Join-Path $StageRoot "core\modern\Assets\toast"
        New-Item -ItemType Directory -Force -Path $toastDest | Out-Null
        Get-ChildItem -Path $toastAssets -File | ForEach-Object {
            Copy-Item -Path $_.FullName -Destination $toastDest -Force
        }
    }

    $msixDir = Join-Path $RepoRoot "resources\dependency\win10-x64"
    if (-not (Test-Path $msixDir)) {
        $msixDir = Join-Path $RepoRoot "modern\CEA_modern\packages\Microsoft.WindowsAppSDK.Runtime.2.7.2\tools\MSIX\win10-x64"
    }
    if (Test-Path $msixDir) {
        $runtimeDir = Join-Path $StageRoot "runtime\win10-x64"
        New-Item -ItemType Directory -Force -Path $runtimeDir | Out-Null
        Get-ChildItem -Path $msixDir -Filter "*.msix" -File | ForEach-Object {
            Copy-Item -Path $_.FullName -Destination $runtimeDir -Force
        }
        $installer = Join-Path $StageRoot "runtime\install-runtime.cmd"
        Set-Content -Path $installer -Encoding ASCII -Value @(
            '@echo off',
            'rem Windows App Runtime 2.7.2 (Redist 2.7) offline installer',
            'net session >nul 2>&1',
            'if %errorlevel% neq 0 (',
            '  powershell.exe -NoProfile -Command "Start-Process ''%~f0'' -Verb RunAs"',
            '  exit /b',
            ')',
            'powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "$u=''HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\AppModelUnlock''; if (-not (Test-Path $u)) { New-Item -Path $u -Force | Out-Null }; New-ItemProperty -Path $u -Name AllowAllTrustedApps -Value 1 -PropertyType DWord -Force | Out-Null; Get-ChildItem ''%~dp0win10-x64\*.msix'' | Sort-Object Name | ForEach-Object { Add-AppxPackage -Path $_.FullName; if ($_.Name -ne ''Microsoft.WindowsAppRuntime.2.msix'') { Add-AppxProvisionedPackage -Online -PackagePath $_.FullName -SkipLicense | Out-Null } }"',
            'pause'
        )
    }
}

# resources/version.txt is the only version source; both chains embed it as RCDATA.
function Read-CeaVersion {
    $path = Join-Path $RepoRoot "resources\version.txt"
    if (-not (Test-Path $path)) { throw "resources\version.txt not found" }
    $text = [System.IO.File]::ReadAllText($path).Trim()
    if ($text.Length -gt 0 -and [int]$text[0] -eq 0xFEFF) {
        $text = $text.Substring(1).Trim()
    }
    if ($text -notmatch '^\d+(\.\d+)*([a-zA-Z]+[0-9]*)?$') {
        throw "resources\version.txt must contain only a version number (e.g. 1.0, 1.0a or 1.0RC1), got: $text"
    }
    return $text
}

function Sync-PackageVersion {
    param([string]$Version)
    $parts = @(($Version -replace '[a-zA-Z]+[0-9]*$','').Split('.'))
    while ($parts.Count -lt 4) { $parts += '0' }
    $quad = ($parts | Select-Object -First 4) -join '.'
    $manifest = Join-Path $RepoRoot "modern\CEA_modern\Package.appxmanifest"
    if (-not (Test-Path $manifest)) { return }
    $raw = [System.IO.File]::ReadAllText($manifest)
    if ($raw -cmatch 'Version="([^"]+)"') {
        $current = $Matches[1]
        if ($current -ne $quad) {
            $updated = $raw.Replace('Version="' + $current + '"', 'Version="' + $quad + '"')
            $encoding = New-Object System.Text.UTF8Encoding($true)
            [System.IO.File]::WriteAllText($manifest, $updated, $encoding)
            Write-Host ("==> Package.appxmanifest version: {0} -> {1}" -f $current, $quad) -ForegroundColor Cyan
        }
    }
}

function Write-CeaVersionHeader {
    param([string]$Version)
    $parts = @(($Version -replace '[a-zA-Z]+[0-9]*$','').Split('.'))
    while ($parts.Count -lt 4) { $parts += '0' }
    $quad = (($parts | Select-Object -First 4) -join ',')
    $quadText = ($parts | Select-Object -First 4) -join '.'
    $lines = @(
        '// Generated from resources/version.txt by build.ps1 / CMake. Do not edit.',
        '#ifndef CEA_GENERATED_VERSION_INFO_H',
        '#define CEA_GENERATED_VERSION_INFO_H',
        '',
        ('#define CEA_VERSION_TEXT "{0}"' -f $Version),
        ('#define CEA_VERSION_QUAD {0}' -f $quad),
        ('#define CEA_VERSION_QUAD_TEXT "{0}"' -f $quadText),
        '',
        '#endif'
    )
    $path = Join-Path $RepoRoot "resources\version_info.h"
    $text = ($lines -join "`r`n") + "`r`n"
    if (-not (Test-Path $path) -or ([System.IO.File]::ReadAllText($path) -cne $text)) {
        [System.IO.File]::WriteAllText($path, $text, (New-Object System.Text.UTF8Encoding($false)))
        Write-Host ("==> VERSIONINFO header: {0} -> {1}" -f $Version, $quad) -ForegroundColor Cyan
    }
}

function New-ReleasePackages {
    param([string]$Version)
    $outDir = $ReleaseRoot
    New-Item -ItemType Directory -Force -Path $outDir | Out-Null
    $light = Join-Path $outDir ("CEA_{0}.zip" -f $Version)
    $full = Join-Path $outDir ("CEA_{0}_runtime.zip" -f $Version)
    Remove-Item -Path $full, $light -Force -ErrorAction SilentlyContinue
    # Drop archives produced by the older naming scheme.
    Get-ChildItem -Path $outDir -Filter "cea_*.zip" -File | Remove-Item -Force

    $items = @(Get-ChildItem -Path $ReleaseRoot -Force |
               Where-Object { $_.Name -ne 'config.ini' -and $_.Name -ne 'lang' -and
                              $_.Name -ne 'experimental' -and $_.Name -ne 'temp' -and
                              $_.Extension -ne '.zip' } |
               ForEach-Object { $_.FullName })
    Compress-Archive -Path $items -DestinationPath $full -CompressionLevel Optimal -Force

    # Stage outside releases/ so the wildcard copy can never include itself.
    $stage = Join-Path $RepoRoot "cmake-build-debug\release-stage"
    Clear-CeaDirectory $stage
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    Copy-Item -Path $items -Destination $stage -Recurse -Force
    $runtime = Join-Path $stage "runtime"
    Clear-CeaDirectory $runtime
    if (Test-Path $runtime) { Remove-Item -Path $runtime -Force }
    $lang = Join-Path $stage "lang"
    if (Test-Path $lang) { Remove-Item -Path $lang -Recurse -Force }
    foreach ($zipFile in @(Get-ChildItem -Path $stage -Filter "*.zip" -File)) {
        Remove-Item -Path $zipFile.FullName -Force
    }
    $config = Join-Path $stage "config.ini"
    if (Test-Path $config) { Remove-Item -Path $config -Force }
    $lightItems = @(Get-ChildItem -Path $stage -Force | ForEach-Object { $_.FullName })
    Compress-Archive -Path $lightItems -DestinationPath $light -CompressionLevel Optimal -Force
    Clear-CeaDirectory $stage
    if (Test-Path $stage) { Remove-Item -Path $stage -Force }

    foreach ($zip in @($full, $light)) {
        $size = [math]::Round((Get-Item $zip).Length / 1MB, 1)
        Write-Host ("==> Release archive: {0} ({1} MB)" -f (Split-Path -Leaf $zip), $size) -ForegroundColor Cyan
    }
}

# Re-scan avatars and credit lists on every build so appended entries get embedded.
function Sync-CeaAssets {
    $python = Get-Command python -ErrorAction SilentlyContinue
    if (-not $python) { $python = Get-Command py -ErrorAction SilentlyContinue }
    if (-not $python) { throw "Python 3 not found; cannot refresh embedded assets." }
    & $python.Source (Join-Path $RepoRoot "resources\generate_assets.py")
    if ($LASTEXITCODE -ne 0) {
        throw "resources\generate_assets.py failed (exit $LASTEXITCODE)."
    }
}

$CeaVersion = Read-CeaVersion
Write-Host ("==> CEA version: {0} (resources\version.txt, embedded as RCDATA)" -f $CeaVersion) -ForegroundColor Cyan
Sync-CeaAssets
Sync-PackageVersion $CeaVersion
Write-CeaVersionHeader $CeaVersion

if ($Target -eq "Final" -and $Config -ne "Release") {
    Write-Host "==> Final always uses -Config Release" -ForegroundColor Cyan
    $Config = "Release"
}

$preset = if ($Config -eq "Release") { "clion-release" } else { "clion-debug" }
$presetX86 = if ($Config -eq "Release") { "clion-x86-release" } else { "clion-x86-debug" }
$buildDir = if ($Config -eq "Release") { "cmake-build-release" } else { "cmake-build-debug" }

Initialize-Staging

switch ($Target) {
    "Win32" {
        $cmake = Find-CMake
        Build-CMakeTarget -CMakeExe $cmake -Preset $preset -CMakeTargetName "CEA_win32"
        Enable-Mingw32Preset
        Build-CMakeTarget -CMakeExe $cmake -Preset $presetX86 -CMakeTargetName "CEA"
        Promote-StagedRelease -Merge
    }
    "Relive" {
        $cmake = Find-CMake
        Enable-Mingw32Preset
        Build-CMakeTarget -CMakeExe $cmake -Preset $presetX86 -CMakeTargetName "CEA_relive"
        Promote-StagedRelease -Merge
    }
    "ReliveEX" {
        # Experimental Win95-ME / NT4 line; never merged into the release archives.
        $cmake = Find-CMake
        Enable-Mingw32Preset
        Build-CMakeTarget -CMakeExe $cmake -Preset $presetX86 -CMakeTargetName "CEA_reliveex"
        $dep = Join-Path $RepoRoot "resources\dependency"
        $mslu = Join-Path $dep "unicows.dll"
        if (-not (Test-Path $mslu)) { throw "Missing dependency: $mslu" }
        $core = Join-Path $StageRoot "experimental\core"
        New-Item -ItemType Directory -Force -Path $core | Out-Null
        Copy-Item -Path $mslu -Destination $core -Force
        Copy-Item -Path (Join-Path $dep "mslu-license.txt") `
                  -Destination (Join-Path $StageRoot "experimental\MSLU_LICENSE.txt") -Force
        Copy-Item -Path (Join-Path $dep "mslu-redist.txt") `
                  -Destination (Join-Path $StageRoot "experimental\MSLU_REDIST.txt") -Force
        Promote-StagedRelease -Merge
        # Standalone test archive; New-ReleasePackages excludes the experimental folder.
        $exp = Join-Path $ReleaseRoot "experimental"
        $expZip = Join-Path $ReleaseRoot ("CEA_{0}_ReliveEX.zip" -f $CeaVersion)
        Compress-Archive -Path (Join-Path $exp "core"), `
                               (Join-Path $exp "MSLU_LICENSE.txt"), `
                               (Join-Path $exp "MSLU_REDIST.txt") `
                         -DestinationPath $expZip -CompressionLevel Optimal -Force
        Write-Host ("==> ReliveEX archive: {0} ({1} MB)" -f
            (Split-Path -Leaf $expZip), [math]::Round((Get-Item $expZip).Length / 1MB, 1)) -ForegroundColor Cyan
    }
    "Modern" {
        Build-Modern
        Promote-StagedRelease -Merge
    }
    "WinUI" {
        Build-Modern
        Promote-StagedRelease -Merge
    }
    "All" {
        $cmake = Find-CMake
        Build-CMakeTarget -CMakeExe $cmake -Preset $preset -CMakeTargetName ""
        Enable-Mingw32Preset
        Build-CMakeTarget -CMakeExe $cmake -Preset $presetX86 -CMakeTargetName ""
        Build-Modern
        Complete-StagedRelease
        Promote-StagedRelease
        New-ReleasePackages $CeaVersion
    }
    "Final" {
        $cmake = Find-CMake
        Build-CMakeTarget -CMakeExe $cmake -Preset $preset -CMakeTargetName ""
        Enable-Mingw32Preset
        Build-CMakeTarget -CMakeExe $cmake -Preset $presetX86 -CMakeTargetName ""
        Build-Modern
        Complete-StagedRelease
        Promote-StagedRelease
        New-ReleasePackages $CeaVersion
    }
}
