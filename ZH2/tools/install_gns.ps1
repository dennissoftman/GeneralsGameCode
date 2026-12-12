# ZH2: builds GameNetworkingSockets (multiplayer, with the native ICE client) and miniupnpc (UPnP port forward)
# for 32-bit with vcpkg: triplet x86-windows-zh2 (ZH2/vcpkg-triplets: static libraries, /MD, release), the
# libraries cmake/gns.cmake links. Used by the fork CI and for a local setup:
#   powershell -ExecutionPolicy Bypass -File ZH2\tools\install_gns.ps1 -VcpkgRoot <dev>\vcpkg
# Installs into <folder of the checkout>\vcpkg-installed-zh2 (where cmake/gns.cmake and build_zh.ps1 look),
# or into -InstallRoot; ZH2_GNS_ROOT is then <install root>\x86-windows-zh2. The first build takes 10-20 minutes.
# After changing the triplet vcpkg says "already installed": remove the ports (or the install root) first.
param(
    [Parameter(Mandatory)][string]$VcpkgRoot,
    [string]$InstallRoot = (Join-Path (Split-Path (Resolve-Path "$PSScriptRoot\..\..").Path) 'vcpkg-installed-zh2')
)
$ErrorActionPreference = 'Stop'

$vcpkg = Join-Path $VcpkgRoot 'vcpkg.exe'
if (-not (Test-Path $vcpkg)) { throw "vcpkg.exe not found in $VcpkgRoot (clone microsoft/vcpkg and run bootstrap-vcpkg.bat)" }
$triplets = (Resolve-Path "$PSScriptRoot\..\vcpkg-triplets").Path
$env:VCPKG_DISABLE_METRICS = '1'

# --classic: the repository's vcpkg.json (upstream's manifest) is not for these packages
& $vcpkg install --classic 'gamenetworkingsockets[ice]:x86-windows-zh2' 'miniupnpc:x86-windows-zh2' `
    "--vcpkg-root=$VcpkgRoot" "--overlay-triplets=$triplets" "--x-install-root=$InstallRoot"
if ($LASTEXITCODE -ne 0) { throw "vcpkg install failed ($LASTEXITCODE)" }
Write-Host "ZH2_GNS_ROOT=$(Join-Path $InstallRoot 'x86-windows-zh2')"
