#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
case "${1:-current}" in
    base) kernel=base ;;
    current) cp .lab/kernel.bin .lab/run/current.bin; kernel=current ;;
    *) exit 2 ;;
esac
docker run --rm --network none -v "$PWD/.lab/run:/work:ro" --entrypoint timeout local/arceos-lab6-qemu:10 30 \
    qemu-system-riscv64 -machine virt -cpu rv64 -smp 1 -m 1G -nographic -no-reboot -nic none -bios default \
    -kernel "/work/$kernel.bin" -drive id=disk0,if=none,format=raw,snapshot=on,file=/work/test.img \
    -device virtio-blk-pci,drive=disk0 > ".lab/$kernel.log"
grep -E 'nonblock:|two writers:|interrupt:|resize:|combined:|PIPE_TEST|SPACE room=|MIXED size=|BLOCK |ANALYSIS_COMPLETE' ".lab/$kernel.log"
grep -q ANALYSIS_COMPLETE ".lab/$kernel.log"
if [ "$kernel" = current ]; then
    grep -q 'PIPE_TEST nonblock=1 atomic=1 short_one=1 exact=1 large=1' .lab/current.log
    grep -q 'PIPE_TEST before=1 after=1 closed=1' .lab/current.log
    grep -q 'PIPE_TEST resize=1' .lab/current.log
    grep -q 'PIPE_TEST writers_resize=1 small_interrupt=1' .lab/current.log
fi
