#!/usr/bin/env bash
# Build Dormer for Windows inside the dev VM (see tools/windows-vm/README.md), with KDE Craft (MSVC 2026) and
# KDE's binary cache, so only Dormer itself compiles.
#
#   tools/windows-build.sh            sync the source, build, install into the Craft root
#   tools/windows-build.sh --package  also make the NSIS installer and copy it to build-windows/
#   tools/windows-build.sh --run      also (re)start dormer.exe on the VM's desktop
#   tools/windows-build.sh --sync     only copy the source over
#   tools/windows-build.sh --keep     (with any of the above) leave the VM running afterwards
#   tools/windows-build.sh --suspend  only save the VM's state and stop it
#
# The VM is started (or resumed from its saved state) if needed, and saved + stopped when the script exits,
# success or not, so it doesn't sit using 4 cores and 6 GB in the background. --run keeps it running so the
# app can be used; stop it later with --suspend. A saved VM resumes where it left off on the next start.
#
# VM: SSH on 127.0.0.1:2222 (key ~/.ssh/dormer_vm_ed25519). Source lands in C:\dormer, Craft root C:\CraftRoot.
set -euo pipefail
PROJECT="$(cd "$(dirname "$0")/.." && pwd)"
SSH=(ssh -p 2222 -i "$HOME/.ssh/dormer_vm_ed25519" -o BatchMode=yes -o ConnectTimeout=20 dormer@127.0.0.1)
SCP=(scp -q -P 2222 -i "$HOME/.ssh/dormer_vm_ed25519" -o BatchMode=yes)
OUT_DIR="$PROJECT/build-windows"
VIRSH=(virsh -q -c qemu:///session)
VM=dormer-win
mode=build keep=0
for arg in "$@"; do
    case "$arg" in
        --package) mode=package ;; --run) mode=run; keep=1 ;; --sync) mode=sync ;; --keep) keep=1 ;;
        --suspend) mode=suspend ;;
        *) echo "unknown option $arg" >&2; exit 2 ;;
    esac
done
log() { printf '\e[1;34m==>\e[0m %s\n' "$*"; }

vm_state() { "${VIRSH[@]}" domstate "$VM" 2>/dev/null | head -1; }
# managedsave writes RAM to disk and stops QEMU; the next `virsh start` resumes from it.
vm_suspend() {
    local st; st="$(vm_state)"
    if [[ $st == running || $st == paused ]]; then
        log "Saving the VM state and stopping it (resume: virsh -c qemu:///session start $VM)"
        "${VIRSH[@]}" managedsave "$VM" >/dev/null
    fi
}
vm_up() {
    case "$(vm_state)" in
        running) ;;
        paused) log "Resuming the paused VM"; "${VIRSH[@]}" resume "$VM" >/dev/null ;;
        *) log "Starting the VM"; "${VIRSH[@]}" start "$VM" >/dev/null ;;
    esac
    # A cold boot or a resume can take ~6 min before SSH answers (Defender is busy after either).
    local deadline=$((SECONDS + 600))
    while ((SECONDS < deadline)); do
        "${SSH[@]}" -o ConnectTimeout=5 exit 2>/dev/null && return 0
        sleep 3
    done
    echo "the VM's SSH (127.0.0.1:2222) didn't come up" >&2; exit 1
}

if [[ $mode == suspend ]]; then vm_suspend; exit 0; fi
# Run PowerShell from stdin in the VM. The script is copied over and run with -File: piping it into
# `powershell -Command -` breaks multi-line blocks in Windows PowerShell 5.1.
ps() {
    local tmp name="wb-$$-$RANDOM.ps1"
    tmp="$(mktemp --suffix=.ps1)"; cat > "$tmp"
    "${SCP[@]}" "$tmp" "dormer@127.0.0.1:C:/dl/$name"; rm -f "$tmp"
    "${SSH[@]}" "powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File C:\\dl\\$name; \$c = \$LASTEXITCODE; Remove-Item C:\\dl\\$name; exit \$c" | tr -d '\r'
}

tarball=""
cleanup() {
    rm -f "$tarball"
    if ((keep)); then log "VM left running; stop it with: tools/windows-build.sh --suspend"; else vm_suspend; fi
}
trap cleanup EXIT
vm_up

# 1. Source: tracked + untracked-but-not-ignored files (so local edits come along, build dirs and private/ don't).
log "Syncing source to C:\\dormer"
tarball="$(mktemp --suffix=.tar)"
(cd "$PROJECT" && git ls-files -co --exclude-standard -z | tar --null -T - -cf "$tarball")
"${SCP[@]}" "$tarball" dormer@127.0.0.1:C:/dl/dormer-src.tar
ps <<'EOF'
$ErrorActionPreference = 'Stop'
Remove-Item -Recurse -Force C:\dl\dormer-stage -ErrorAction SilentlyContinue
New-Item -ItemType Directory C:\dl\dormer-stage | Out-Null
tar.exe -xf C:\dl\dormer-src.tar -C C:\dl\dormer-stage
# /MIR copies only changed files (size/time), so incremental builds stay incremental.
robocopy C:\dl\dormer-stage C:\dormer /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy failed: $LASTEXITCODE" }
"source: " + (Get-ChildItem -Recurse -File C:\dormer).Count + " files"
EOF
[[ $mode == sync ]] && exit 0

# 2. Craft root (first run only).
log "Craft"
ps <<'EOF'
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
if (-not (Test-Path C:\CraftRoot\craft\craftenv.ps1)) {
    # A root without craftenv.ps1 is a broken/interrupted one: start over.
    if (Test-Path C:\CraftRoot) { "Removing incomplete C:\CraftRoot"; cmd /c rmdir /s /q C:\CraftRoot }
    "Bootstrapping Craft into C:\CraftRoot (windows-cl-msvc2026-x86_64)"
    Invoke-WebRequest -UseBasicParsing https://invent.kde.org/packaging/craft/-/raw/master/setup/CraftBootstrap.py -OutFile C:\dl\CraftBootstrap.py
    # KDE's binary cache (files.kde.org/craft/Qt6/<CacheVersion>/windows/cl/) is built with MSVC 2026 since
    # 26.12, but --use-defaults still picks MSVC 2022, which misses the cache and compiles everything (Qt
    # included) from source. The bootstrap has no option for it, so switch its default.
    $boot = Get-Content C:\dl\CraftBootstrap.py -Raw
    $boot = $boot -replace '\("msvc2022", "cl"\),(\s+returnDefaultWithoutPrompt)', '("msvc2026", "cl"),$1'
    if ($boot -notmatch '\("msvc2026", "cl"\),\s+returnDefaultWithoutPrompt') { throw 'could not set the MSVC 2026 default in CraftBootstrap.py' }
    Set-Content -Path C:\dl\CraftBootstrap.py -Value $boot -NoNewline
    & 'C:\Program Files\Python313\python.exe' C:\dl\CraftBootstrap.py --prefix C:\CraftRoot --use-defaults
}
$ini = 'C:\CraftRoot\etc\CraftSettings.ini'
$text = Get-Content $ini -Raw
if ($text -notmatch '(?m)^Locations = C:\\dormer\\android\\craft-blueprints') {
    $text = $text -replace '(?m)^#?Locations = .*$', 'Locations = C:\dormer\android\craft-blueprints'
    Set-Content -Path $ini -Value $text -NoNewline
    "Registered C:\dormer\android\craft-blueprints"
}
EOF

# 3. Dependencies from the binary cache, then Dormer itself.
log "Building (craft --install-deps, craft -i dormer)"
steps='craft $opts --install-deps dormer; if ($LASTEXITCODE) { exit 1 }
craft $opts -i dormer; if ($LASTEXITCODE) { exit 1 }'
[[ $mode == package ]] && steps+='
craft $opts --package dormer; if ($LASTEXITCODE) { exit 1 }'
ps <<EOF
\$ErrorActionPreference = 'Continue'
. C:\CraftRoot\craft\craftenv.ps1 | Out-Null
\$opts = @('--options', 'dormer.srcDir=C:\dormer')
$steps
EOF

if [[ $mode == package ]]; then
    mkdir -p "$OUT_DIR"
    inst=$(ps <<<'(Get-ChildItem C:\CraftRoot\tmp\dormer-*.exe | Sort-Object LastWriteTime | Select-Object -Last 1).FullName')
    [[ -n $inst ]] || { echo "no installer found in C:\\CraftRoot\\tmp" >&2; exit 1; }
    "${SCP[@]}" "dormer@127.0.0.1:${inst//\\//}" "$OUT_DIR/"
    log "Installer: $OUT_DIR/$(basename "${inst//\\//}")"
fi

if [[ $mode == run ]]; then
    log "Starting dormer.exe on the VM desktop"
    # A scheduled task with the Interactive logon type runs it in the logged-in desktop session (SSH sessions
    # have no desktop, and the default logon type starts it invisibly). Output goes to C:\dl\dormer-run.log.
    ps <<'EOF'
Get-Process dormer -ErrorAction SilentlyContinue | Stop-Process -Force
$a = New-ScheduledTaskAction -Execute 'cmd.exe' -Argument '/c C:\CraftRoot\bin\dormer.exe > C:\dl\dormer-run.log 2>&1' -WorkingDirectory 'C:\CraftRoot\bin'
$p = New-ScheduledTaskPrincipal -UserId dormer -LogonType Interactive -RunLevel Limited
Register-ScheduledTask -TaskName DormerRun -Action $a -Principal $p -Force | Out-Null
Start-ScheduledTask -TaskName DormerRun
EOF
fi
