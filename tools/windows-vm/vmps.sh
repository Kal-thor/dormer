#!/usr/bin/env bash
# Run PowerShell in the dormer-win VM over SSH.
#   vmps.sh script.ps1      runs a local script file
#   vmps.sh <<'EOF' ... EOF  runs PowerShell from stdin
#   vmps.sh -c 'Get-Date'   runs one command
# Scripts are copied over and run with -File (piping into `-Command -` breaks multi-line blocks in PS 5.1).
set -euo pipefail
KEY="$HOME/.ssh/dormer_vm_ed25519"
SSH=(ssh -p 2222 -i "$KEY" -o BatchMode=yes -o ConnectTimeout=20 dormer@127.0.0.1)
SCP=(scp -q -P 2222 -i "$KEY" -o BatchMode=yes -o ConnectTimeout=20)
tmp="$(mktemp --suffix=.ps1)"
trap 'rm -f "$tmp"' EXIT
if [[ ${1:-} == -c ]]; then shift; printf '%s\n' "$*" > "$tmp"
elif [[ -n ${1:-} ]]; then cp "$1" "$tmp"
else cat > "$tmp"; fi
name="vmps-$$-$RANDOM.ps1"
"${SCP[@]}" "$tmp" "dormer@127.0.0.1:C:/dl/$name"
"${SSH[@]}" "powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File C:\\dl\\$name; \$c = \$LASTEXITCODE; Remove-Item C:\\dl\\$name; exit \$c" | tr -d '\r'
