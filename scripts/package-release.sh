#!/usr/bin/env bash
set -euo pipefail
umask 022

if [[ $# != 3 || ! $1 =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    printf 'Usage: %s VERSION SYMFIND_BINARY OUTPUT_DIR\n' "$0" >&2
    exit 1
fi

version=$1
binary=$2
output=$3
repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)

if [[ $("$binary" --version) != "symfind version: $version" ]]; then
    printf 'The symfind binary must report version %s\n' "$version" >&2
    exit 1
fi

machine=$(uname -m)
deb_arch=$(dpkg --print-architecture)
archive="symfind-${version}-linux-${machine}"
workspace=$(mktemp -d)
trap 'rm -rf -- "$workspace"' EXIT

mkdir -p -- "$output"
tree="$workspace/$archive"
install -Dm755 -- "$binary" "$tree/bin/symfind"
install -Dm644 -- "$repo_dir/README.md" "$tree/share/doc/symfind/README.md"
install -Dm644 -- "$repo_dir/LICENSE" "$tree/share/doc/symfind/LICENSE"
install -Dm644 -- "$repo_dir/conf/symfind.conf" "$tree/share/doc/symfind/examples/symfind.conf"

tar --owner=0 --group=0 -czf "$output/$archive.tar.gz" -C "$workspace" "$archive"

deb_root="$workspace/debian"
install -d -m755 -- "$deb_root/usr" "$deb_root/DEBIAN" "$deb_root/var/lib/symfind"
mv -- "$tree/bin" "$tree/share" "$deb_root/usr/"
mv -- "$deb_root/usr/share/doc/symfind/LICENSE" "$deb_root/usr/share/doc/symfind/copyright"
install -Dm644 -- "$repo_dir/conf/symfind.conf" "$deb_root/etc/symfind/symfind.conf"
printf '/etc/symfind/symfind.conf\n' > "$deb_root/DEBIAN/conffiles"

cat > "$deb_root/DEBIAN/control" <<EOF
Package: symfind
Version: $version
Architecture: $deb_arch
Maintainer: TheSudoer <thesudoer2@gmail.com>
Section: utils
Priority: optional
Homepage: https://github.com/thesudoer2/symfind
Description: Find symbols in ELF files and static archives
 Search symbol names directly or use a compressed index for repeated lookups.
EOF

dpkg-deb --root-owner-group -Zxz --build "$deb_root" "$output/symfind_${version}_${deb_arch}.deb"
