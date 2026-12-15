# Toolchain for building Dormer with KDE Craft + the Rust OneNote converter.
# KDE's Windows binary cache from Craft 26.12 on is built with MSVC 2026 (windows-cl-msvc2026-x86_64), so this
# installs the VS 2026 Build Tools (major version 18). Rust links with whichever MSVC is present.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$dl = 'C:\dl'; New-Item -ItemType Directory -Force $dl | Out-Null

if (-not (Test-Path 'C:\Program Files\Python313\python.exe')) {
    "== Python 3.13"
    Invoke-WebRequest -UseBasicParsing 'https://www.python.org/ftp/python/3.13.9/python-3.13.9-amd64.exe' -OutFile "$dl\python.exe"
    Start-Process "$dl\python.exe" -Wait -ArgumentList '/quiet', 'InstallAllUsers=1', 'PrependPath=1', 'Include_test=0'
}
& 'C:\Program Files\Python313\python.exe' --version

$vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
$hasVC = (Test-Path $vswhere) -and (& $vswhere -products * -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
if (-not $hasVC) {
    "== VS 2026 Build Tools (C++), several GB, takes a while"
    # VS 2026's channel is "stable" (aka.ms/vs/18/release redirects to a Bing search page).
    Invoke-WebRequest -UseBasicParsing 'https://aka.ms/vs/18/stable/vs_buildtools.exe' -OutFile "$dl\vs_buildtools18.exe"
    $p = Start-Process "$dl\vs_buildtools18.exe" -Wait -PassThru -ArgumentList '--quiet', '--wait', '--norestart', '--nocache',
        '--add', 'Microsoft.VisualStudio.Workload.VCTools', '--includeRecommended'
    "vs_buildtools exit: $($p.ExitCode)"
}
& $vswhere -products * -property installationPath
& $vswhere -products * -property catalog_productDisplayVersion

if (-not (Test-Path "$env:USERPROFILE\.cargo\bin\cargo.exe")) {
    "== rustup (stable-x86_64-pc-windows-msvc)"
    Invoke-WebRequest -UseBasicParsing 'https://static.rust-lang.org/rustup/dist/x86_64-pc-windows-msvc/rustup-init.exe' -OutFile "$dl\rustup-init.exe"
    Start-Process "$dl\rustup-init.exe" -Wait -NoNewWindow -ArgumentList '-y', '--profile', 'minimal', '--default-toolchain', 'stable'
}
& "$env:USERPROFILE\.cargo\bin\cargo.exe" --version
