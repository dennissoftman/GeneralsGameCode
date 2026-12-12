# Build Zero Hour (generalszh.exe) with modern MSVC, 32-bit (win32 preset, Ninja Multi-Config, Release).
# Usage: powershell -ExecutionPolicy Bypass -File ZH2\tools\build_zh.ps1 [-Configure] [-Preset win32-profile]
# Needs Visual Studio (or its Build Tools) with the C++ workload. GameNetworkingSockets: see
# ZH2/MULTIPLAYER_PLAN.md section 7; set ZH2_GNS_ROOT to its vcpkg install, or put it in
# <folder of the checkout>\vcpkg-installed-zh2\x86-windows-zh2. Without it the game builds with plain UDP.
param([switch]$Configure, [string]$Preset = 'win32')
$ErrorActionPreference = 'Stop'

$Repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw 'Visual Studio not found (no vswhere.exe)' }
$VS = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $VS) { throw 'Visual Studio with the C++ tools not found' }
$BT = "$VS\Common7\IDE\CommonExtensions\Microsoft\CMake"

# MSVC x86 environment (cl, link, Windows SDK) from vcvarsall
$vars = cmd /c "`"$VS\VC\Auxiliary\Build\vcvarsall.bat`" x86 >nul && set"
if ($LASTEXITCODE -ne 0) { throw "vcvarsall failed ($LASTEXITCODE)" }
foreach ($line in $vars) {
    if ($line -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] }
}
$env:PATH = "$BT\CMake\bin;$BT\Ninja;$env:PATH"
# The console in the system's OEM code page for the build. Ninja finds header dependencies by the
# compiler's "Note: including file:" prefix, which is localised (Russian MSVC without the English
# language pack, where VSLANG doesn't help) and which cmake records in the OEM code page at configure.
# Built from a UTF-8 console (65001), cl printed it in UTF-8, ninja didn't recognise it, and those
# objects got no header dependencies: a header change didn't rebuild them. Restored at the end.
$oldCodePage = ([string](chcp.com)) -replace '\D', ''
$oemCodePage = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Nls\CodePage').OEMCP
if ($oemCodePage) { chcp.com $oemCodePage | Out-Null }

try {
    Set-Location $Repo
    # GameNetworkingSockets (multiplayer, ZH2/MULTIPLAYER_PLAN.md): static x86 libraries built with vcpkg.
    # Without them the game builds with plain UDP. Reconfigure once if the cache doesn't have the path yet.
    $gnsRoot = if ($env:ZH2_GNS_ROOT) { $env:ZH2_GNS_ROOT } else { (Join-Path (Split-Path $Repo) 'vcpkg-installed-zh2\x86-windows-zh2') -replace '\\', '/' }
    $cache = "build\$Preset\CMakeCache.txt"
    if ((Test-Path $gnsRoot) -and (Test-Path $cache) -and -not (Select-String -Path $cache -Pattern '^ZH2_GNS_ROOT:PATH=.+' -Quiet)) { $Configure = $true }
    if ($Configure -or -not (Test-Path "build\$Preset\build.ninja")) {
        $gnsArg = if (Test-Path $gnsRoot) { "-DZH2_GNS_ROOT=$gnsRoot" } else { '-DZH2_GNS_ROOT=' }
        cmake --preset $Preset $gnsArg `
            -DRTS_BUILD_ZEROHOUR=ON -DRTS_BUILD_GENERALS=OFF `
            -DRTS_BUILD_CORE_TOOLS=OFF -DRTS_BUILD_ZEROHOUR_TOOLS=OFF `
            -DRTS_BUILD_CORE_EXTRAS=OFF -DRTS_BUILD_ZEROHOUR_EXTRAS=OFF `
            -DRTS_BUILD_OPTION_FFMPEG=OFF -DRTS_BUILD_OPTION_TESTS=OFF -DRTS_BUILD_OPTION_BENCHMARKS=OFF
        if ($LASTEXITCODE -ne 0) { throw "configure failed ($LASTEXITCODE)" }
    }
    $config = if ($Preset -eq 'win32-debug') { 'Debug' } else { 'Release' }
    cmake --build "build\$Preset" --config $config --target z_generals
    if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
} finally {
    if ($oldCodePage) { chcp.com $oldCodePage | Out-Null }
}
Get-ChildItem -Recurse "build\$Preset" -Filter 'generalszh.exe' | Select-Object FullName, Length, LastWriteTime
