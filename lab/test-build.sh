#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p .lab/run
docker run --rm --network none -v "$PWD/lab:/src:ro" -v "$PWD/.lab/sysroot:/sysroot:ro" -v "$PWD/.lab/run:/out" --entrypoint sh local/ch7-course-full:2 -ec '
    cp "$(riscv64-unknown-elf-gcc -march=rv64gc -mabi=lp64d -print-libgcc-file-name)" /out/libgcc.a
    for test in pipe_atomic pipe_interrupt pipe_resize pipe_combined pipe_analysis; do
        riscv64-unknown-elf-gcc -O1 -Wall -march=rv64gc -mabi=lp64d \
            -isystem /sysroot/usr/include -c "/src/$test.c" -o "/out/$test.o"
    done
'
lib=.lab/sysroot/usr/lib
linker=.lab/prefix/lib/rustlib/aarch64-apple-darwin/bin/rust-lld
for test in pipe_atomic pipe_interrupt pipe_resize pipe_combined pipe_analysis; do
    "$linker" -flavor gnu -static -o ".lab/root/$test" \
        "$lib/crt1.o" "$lib/crti.o" ".lab/run/$test.o" .lab/run/libgcc.a "$lib/libc.a" "$lib/crtn.o"
done
cp lab/pipe_test.sh .lab/root/pipe_test
chmod +x .lab/root/pipe_test
docker run --rm --network none -v "$PWD/.lab/root:/rootfs:ro" -v "$PWD/.lab/run:/out" --entrypoint mke2fs local/ch7-course-full:2 \
    -q -t ext4 -F -b 4096 -O ^metadata_csum,^64bit -d /rootfs /out/test.img 8192
