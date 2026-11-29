#!/bin/sh
# Apply to a FRESH extracted QEMU 10.0.13 tree, with pinned submodules present.
set -eu
test "$#" = 2 || { echo "usage: $0 fresh-qemu-source build-directory" >&2; exit 2; }
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
source_dir=$(CDPATH= cd -- "$1" && pwd)
test "$(cat "$source_dir/VERSION")" = 10.0.13
mkdir -p "$2"
build_dir=$(CDPATH= cd -- "$2" && pwd)
test ! -e "$source_dir/hw/display/sm712-8089b.c"
for change in "$here/../qemu-8089b/cpu-64tlb.patch" "$here/../qemu-8089b/bonito-int0.patch" "$here/bonito-windows.patch" "$here/meson.patch"; do
    patch --batch -d "$source_dir" -p1 < "$change"
done
cp "$here/sm712-8089b.c" "$source_dir/hw/display/sm712-8089b.c"
cd "$build_dir"
"$source_dir/configure" --target-list=mips64el-softmmu \
    --disable-docs --disable-tools --disable-user --disable-guest-agent \
    --disable-cocoa --disable-sdl --disable-gtk --disable-vnc --disable-opengl \
    --audio-drv-list= --disable-slirp --disable-capstone --disable-libssh \
    --disable-curl --disable-werror --disable-fdt --disable-plugins --disable-tpm \
    --disable-virtfs --disable-libnfs --disable-install-blobs \
    --disable-nettle --disable-gnutls --disable-gcrypt
ninja -j "${BUILD_JOBS:-8}" qemu-system-mips64el
