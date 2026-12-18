#!/bin/sh
set -eu
cd "$(dirname "$0")/../.lab"
export PATH="$PWD/prefix/bin:$PWD/wrappers:$PATH" CARGO_HOME="$PWD/cargo" AX_CONFIG_PATH="$PWD/config.toml" AX_ARCH=riscv64 AX_LOG=warn AX_PLATFORM=riscv64-qemu-virt AX_MODE=release
export CC_riscv64gc_unknown_none_elf=clang CFLAGS_riscv64gc_unknown_none_elf='--target=riscv64-unknown-elf' AR_riscv64gc_unknown_none_elf=ar
printf '[source.crates-io]\nreplace-with="local"\n[source.local]\ndirectory="%s/vendor"\n' "$PWD" > cargo/config.toml
cd ..
export RUSTFLAGS="-C link-arg=-T$PWD/target/riscv64gc-unknown-none-elf/release/linker_riscv64-qemu-virt.lds -C link-arg=-no-pie -C link-arg=-znostart-stop-gc"
cargo build --offline --locked --release --target riscv64gc-unknown-none-elf --features qemu
.lab/prefix/lib/rustlib/aarch64-apple-darwin/bin/rust-objcopy -O binary target/riscv64gc-unknown-none-elf/release/starryos .lab/kernel.bin
