#!/usr/bin/env bash
# Create and start the Dormer Windows 11 dev VM (libvirt user session: no root, no libvirt group).
#
#   tools/windows-vm/create-vm.sh /path/to/Win11_x64.iso
#
# Needs: qemu, libvirt, virt-install, swtpm, edk2-ovmf, xorriso. Disk + ISOs live in $DORMER_VM_DIR
# (default ~/VMs/dormer-win). Windows installs unattended (autounattend.xml), logs in as "dormer" (no password)
# and sets up OpenSSH (setup.ps1). Takes ~30-40 min; the VM powers off once mid-install and this script
# starts it again. Then:
#   SSH:  ssh -p 2222 -i ~/.ssh/dormer_vm_ed25519 dormer@127.0.0.1   (or tools/windows-vm/vmps.sh)
#   GUI:  virt-manager -c qemu:///session
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ISO="$(realpath "${1:?usage: create-vm.sh Win11.iso}")"
VM_DIR="${DORMER_VM_DIR:-$HOME/VMs/dormer-win}"
KEY="$HOME/.ssh/dormer_vm_ed25519"
CONN=qemu:///session
VIRSH=(virsh -c "$CONN")
mkdir -p "$VM_DIR"

[[ -f $KEY ]] || ssh-keygen -t ed25519 -N '' -C dormer-win-vm -f "$KEY" -q

# Unattend CD: autounattend.xml + setup.ps1 with this host's public key.
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
cp "$HERE/autounattend.xml" "$stage/"
sed "s|@SSH_PUBKEY@|$(cat "$KEY.pub")|" "$HERE/setup.ps1" > "$stage/setup.ps1"
xorriso -as mkisofs -quiet -J -r -V UNATTEND -o "$VM_DIR/unattend.iso" "$stage"

[[ -f $VM_DIR/dormer-win.qcow2 ]] || qemu-img create -q -f qcow2 "$VM_DIR/dormer-win.qcow2" 150G

# Notes on the hardware:
# - 1 socket x 4 cores: Windows 11 Home/Pro use at most 2 sockets, so 4 sockets would show 2 CPUs.
# - SATA disk + e1000e NIC + VGA: Windows has drivers for these built in (virtio needs virtio-win).
# - User-mode network with a host port forward for SSH (libvirt's session mode can't forward ports without passt).
# - The system python runs virt-install: a venv python3 earlier in PATH lacks python-gobject.
/usr/bin/python3 /usr/bin/virt-install --connect "$CONN" \
  --name dormer-win \
  --osinfo win11 \
  --memory 6144 --vcpus 4,sockets=1,cores=4,threads=1 --cpu host-passthrough \
  --machine q35 \
  --boot loader=/usr/share/edk2/x64/OVMF_CODE.4m.fd,loader.readonly=yes,loader.type=pflash,nvram.template=/usr/share/edk2/x64/OVMF_VARS.4m.fd,menu=on \
  --features hyperv.relaxed.state=on,hyperv.vapic.state=on,hyperv.spinlocks.state=on,hyperv.spinlocks.retries=8191 \
  --clock hypervclock_present=yes \
  --tpm backend.type=emulator,backend.version=2.0,model=tpm-crb \
  --disk path="$VM_DIR/dormer-win.qcow2",format=qcow2,bus=sata,discard=unmap \
  --cdrom "$ISO" \
  --disk path="$VM_DIR/unattend.iso",device=cdrom,bus=sata \
  --network none \
  --qemu-commandline="-netdev user,id=n0,hostfwd=tcp:127.0.0.1:2222-:22 -device e1000e,netdev=n0,bus=pcie.0,addr=0x10" \
  --graphics spice --video vga \
  --sound none \
  --noautoconsole

# "Press any key to boot from CD or DVD"
for _ in $(seq 15); do "${VIRSH[@]}" send-key dormer-win KEY_SPACE >/dev/null 2>&1 || true; sleep 1; done

echo "Installing Windows; waiting for SSH (30-40 min)..."
for _ in $(seq 360); do
    # virt-install's install phase ends at the first reboot: the VM powers off, so start it again.
    [[ $("${VIRSH[@]}" domstate dormer-win) == "shut off" ]] && "${VIRSH[@]}" start dormer-win >/dev/null
    if ssh -p 2222 -i "$KEY" -o StrictHostKeyChecking=accept-new -o BatchMode=yes -o ConnectTimeout=20 \
        dormer@127.0.0.1 'Test-Path C:\dormer-setup.done' 2>/dev/null | grep -q True; then
        echo "VM ready. Next: tools/windows-vm/vmps.sh tools/windows-vm/toolchain.ps1"
        exit 0
    fi
    sleep 10
done
echo "Timed out; look at the VM in virt-manager -c $CONN" >&2
exit 1
