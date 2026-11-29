#!/bin/sh
# Apply the opt-in fixture patches to a fresh upstream QEMU 10.0.13 tree.
# Requires Meson, Ninja, pkg-config, GLib and a C compiler. See README.md.
set -eu
if [ "$#" -ne 2 ]; then
    echo "Usage: $0 fresh-qemu-10.0.13-source build-directory" >&2
    exit 2
fi
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
source_dir=$(CDPATH= cd -- "$1" && pwd)
test "$(cat "$source_dir/VERSION")" = 10.0.13
mkdir -p "$2"
build_dir=$(CDPATH= cd -- "$2" && pwd)
for change in cpu-64tlb.patch bonito-int0.patch; do
    patch -d "$source_dir" -p1 --dry-run < "$here/$change"
done
for change in cpu-64tlb.patch bonito-int0.patch; do
    patch -d "$source_dir" -p1 < "$here/$change"
done
cd "$build_dir"
"$source_dir/configure" --target-list=mips64el-softmmu \
    --disable-docs --disable-tools --disable-user --disable-guest-agent \
    --disable-cocoa --disable-sdl --disable-gtk --disable-vnc --disable-opengl \
    --audio-drv-list= --disable-slirp --disable-capstone --disable-libssh \
    --disable-curl --disable-werror --disable-fdt --disable-plugins --disable-tpm \
    --disable-virtfs --disable-libnfs --disable-install-blobs \
    --disable-nettle --disable-gnutls --disable-gcrypt
ninja -j "${BUILD_JOBS:-8}" qemu-system-mips64el
