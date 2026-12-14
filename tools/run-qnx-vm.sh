#!/bin/bash
# run-qnx-vm.sh - I boot the QNX virtual machine, inside WSL, with KVM.
#
# mkqnximage builds the image on Windows, but QEMU on Windows can't give
# QNX proper networking. So I run QEMU in WSL Ubuntu, where KVM makes QNX
# run at near-native speed, and forward the ports Windows needs:
#
#   localhost:2222 -> QNX ssh        (deploy, slog2info, sqlite3)
#   localhost:7070 -> hg_gateway     (the car's live feed)
#   localhost:7071 -> hg_recorder.py (signatures and evidence)
#
#   bash tools/run-qnx-vm.sh            QNX console in this window (Ctrl-A X quits)
#   bash tools/run-qnx-vm.sh -h         headless: console goes to ~/hg-vm/console.log
#
# Needs: sudo apt install qemu-system-x86 && sudo usermod -aG kvm $USER
# Image: built by mkqnximage in C:\Users\<you>\Projects\hg-vm (set HG_VM to change)

set -e
HG_VM="${HG_VM:-/mnt/c/Users/$(cmd.exe /c 'echo %USERNAME%' 2>/dev/null | tr -d '\r')/Projects/hg-vm}"
RUN_DIR="$HOME/hg-vm"
headless=0
[ "$1" = "-h" ] && headless=1

if ! command -v qemu-system-x86_64 >/dev/null; then
    echo "QEMU is missing. Run: sudo apt install -y qemu-system-x86" >&2
    exit 1
fi
if [ ! -f "$HG_VM/output/ifs.bin" ]; then
    echo "No QNX image in $HG_VM/output. Build it with mkqnximage first." >&2
    exit 1
fi

# I copy the image onto Linux's own disk: QEMU is much faster there than
# on /mnt/c, and Windows can't lock the disk file under me.
mkdir -p "$RUN_DIR"
for f in ifs.bin disk-qemu disk-qemu.vmdk; do
    if [ ! -f "$RUN_DIR/$f" ] || [ "$HG_VM/output/$f" -nt "$RUN_DIR/$f" ]; then
        echo "copying $f ..."
        cp "$HG_VM/output/$f" "$RUN_DIR/$f"
    fi
done
cd "$RUN_DIR"

# Without KVM, QEMU emulates the CPU. "-cpu max" makes QNX's OpenSSL pick
# code paths the emulator gets wrong (ssh-keygen dies with a memory fault),
# so I use a plainer CPU there. HG_CPU overrides it.
accel=(-cpu "${HG_CPU:-Nehalem}")
if [ -w /dev/kvm ]; then
    accel=(-enable-kvm -cpu host)
else
    echo "warning: no KVM access, QNX will run slowly." >&2
    echo "  fix: sudo usermod -aG kvm \$USER, then 'wsl --shutdown' in Windows" >&2
fi

net="user,id=net0,hostfwd=tcp::2222-:22,hostfwd=tcp::7070-:7070,hostfwd=tcp::7071-:7071"
args=(-smp 2 "${accel[@]}" -m 1G
      -drive file=disk-qemu.vmdk,if=ide,id=drv0
      -netdev "$net" -device virtio-net-pci,netdev=net0
      -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0
      -kernel ifs.bin -pidfile "$RUN_DIR/qemu.pid")

if [ $headless = 1 ]; then
    # -nographic can't be mixed with -daemonize, so I switch the screen off
    # with -display none and send the serial console to a file instead.
    # The console is logged to console.log and also open on WSL port 4555,
    # so a script (or `nc localhost 4555`) can log in even without ssh.
    qemu-system-x86_64 "${args[@]}" -display none \
        -chardev socket,id=ser0,host=127.0.0.1,port=4555,server=on,wait=off,logfile="$RUN_DIR/console.log" \
        -serial chardev:ser0 -monitor none -daemonize
    echo "QNX is booting in the background (console: $RUN_DIR/console.log)."
    echo "In ~20 s: ssh -p 2222 root@localhost"
else
    echo "Booting QNX. Ctrl-A then X stops the VM."
    qemu-system-x86_64 "${args[@]}" -nographic -serial mon:stdio
fi
