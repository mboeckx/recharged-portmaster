#!/bin/sh
# The AArch64 development files the handheld-arm64 preset links with, from
# Ubuntu 24.04's packages: SDL2 (the handheld's own is used at run time), and
# bzip2 and xz, which go inside the program.
# Usage: tools/handheld_sysroot.sh <folder>
set -eu
out=${1:?usage: $0 <folder>}
mirror=${UBUNTU_PORTS_MIRROR:-http://ports.ubuntu.com/ubuntu-ports}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"
for part in main universe; do
    curl -fsSL "$mirror/dists/noble/$part/binary-arm64/Packages.gz" | gzip -dc >> "$work/Packages"
done
for package in libsdl2-dev libsdl2-2.0-0 libbz2-dev liblzma-dev; do
    entry=$(awk -v p="$package" 'BEGIN{RS="";FS="\n"} $1=="Package: " p {print; exit}' "$work/Packages")
    file=$(printf '%s\n' "$entry" | sed -n 's/^Filename: //p')
    sum=$(printf '%s\n' "$entry" | sed -n 's/^SHA256: //p')
    curl -fsSL "$mirror/$file" -o "$work/package.deb"
    echo "$sum  $work/package.deb" | sha256sum -c - >/dev/null
    dpkg-deb -x "$work/package.deb" "$out"
done
# Debian's SDL_config.h includes this one as SDL2/_real_SDL_config.h, from the
# architecture's folder, which only a native compiler searches.
cp "$out/usr/include/aarch64-linux-gnu/SDL2/_real_SDL_config.h" "$out/usr/include/SDL2/"
# Only the static archives of bzip2 and xz: no such library is needed at run time.
rm -f "$out"/usr/lib/aarch64-linux-gnu/libbz2.so "$out"/usr/lib/aarch64-linux-gnu/liblzma.so
echo "$out"
