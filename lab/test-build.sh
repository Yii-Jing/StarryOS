#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p .lab/run
docker run --rm --network none -v "$PWD/lab:/src:ro" -v "$PWD/.lab/sysroot:/sysroot:ro" -v "$PWD/.lab/run:/out" --entrypoint sh local/ch7-course-full:2 -ec '
    cp "$(riscv64-unknown-elf-gcc -march=rv64gc -mabi=lp64d -print-libgcc-file-name)" /out/libgcc.a
    riscv64-unknown-elf-gcc \
    -O1 -Wall -march=rv64gc -mabi=lp64d -isystem /sysroot/usr/include -c /src/pipe_test.c -o /out/pipe_test.o
'
lib=.lab/sysroot/usr/lib
.lab/prefix/lib/rustlib/aarch64-apple-darwin/bin/rust-lld -flavor gnu -static -o .lab/root/pipe_test "$lib/crt1.o" "$lib/crti.o" .lab/run/pipe_test.o "$lib/libc.a" .lab/run/libgcc.a "$lib/crtn.o"
docker run --rm --network none -v "$PWD/.lab/root:/rootfs:ro" -v "$PWD/.lab/run:/out" --entrypoint mke2fs local/ch7-course-full:2 \
    -q -t ext4 -F -b 4096 -O ^metadata_csum,^64bit -d /rootfs /out/test.img 8192
