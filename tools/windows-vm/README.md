# Windows dev VM

A Windows 11 VM on the Linux dev machine, used to build and test Dormer for Windows. It runs in the libvirt user
session (`qemu:///session`), so it needs no root or group changes once the packages are installed.

## One-time setup

1. Packages (Arch): `qemu-desktop libvirt virt-manager virt-install swtpm edk2-ovmf xorriso`.
2. Download the Windows 11 x64 ISO from <https://www.microsoft.com/software-download/windows11>.
3. `tools/windows-vm/create-vm.sh ~/VMs/dormer-win/Win11_x64_en-us.iso` installs Windows unattended, which takes
   30–40 min. The script returns once SSH works.
   - The disk is 150 GB (qcow2, grows as used) in `~/VMs/dormer-win` (`DORMER_VM_DIR`).
   - The account is `dormer` with no password and logs in automatically. Windows stays unactivated (generic Pro
     key), which is fine for development.
4. `tools/windows-vm/vmps.sh tools/windows-vm/toolchain.ps1` installs Python 3.13, the VS 2026 Build Tools (C++
   workload) and Rust. This takes about 30 min. KDE's Windows binary cache is built with MSVC 2026 from Craft 26.12
   on. With any other compiler the cache misses, and Craft compiles Qt and everything else from source.
5. `tools/windows-build.sh` copies the source over and builds it with KDE Craft. The first run bootstraps Craft
   (ABI `windows-cl-msvc2026-x86_64`) and pulls Qt/KF6 from KDE's binary cache.

## Daily use

- `tools/windows-build.sh [--run | --package]` syncs the source and builds. `--run` starts the app on the VM
  desktop; `--package` makes the NSIS installer in `build-windows/`. The script starts (or resumes) the VM itself
  and **saves + stops it on exit** (`virsh managedsave`, ~3 GB in `~/.config/libvirt/qemu/save`), so it doesn't
  idle on 4 cores / 6 GB. `--run` and `--keep` leave it running; `tools/windows-build.sh --suspend` stops it.
- `tools/windows-vm/vmps.sh -c 'Get-Process dormer'` runs one PowerShell command; it also runs a script file, or
  a script from stdin.
- To see the screen: `virt-manager -c qemu:///session` (or `virsh -c qemu:///session screenshot dormer-win x.ppm`).
- `tools/windows-vm/vmtype.py` types text or key chords into the VM's console through `virsh send-key`. It's a
  fallback for when SSH isn't up.
- Start or stop: `virsh -c qemu:///session start|managedsave|shutdown dormer-win` (`start` resumes a saved VM).
  Don't leave it running when not in use.

## Pitfalls

- An SSH login takes ~13 s (the OpenSSH for Windows handshake), ~25 s for a few minutes after a resume while
  Defender is busy, and SSH can take ~6 min to answer after a start or resume. Use generous timeouts.
- PowerShell 5.1 breaks multi-line blocks piped into `powershell -Command -`, so the helpers copy the script over
  and run it with `-File` instead.
- SSH sessions have no desktop. GUI apps are started through a scheduled task (`windows-build.sh --run`).
