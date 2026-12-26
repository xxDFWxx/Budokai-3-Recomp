#!/bin/bash
# get-tools.sh DIR: downloads the build tools and headers listed in downloads.txt into DIR, checks each one's sha256 and unpacks it.
# No root, nothing outside DIR. Re-runnable: finished downloads are kept until everything is unpacked; skipped when already done.
# B3_DOWNLOADS=<folder>: take files from there first (same names, still checked), for an offline test.
set -euo pipefail
T="${1:?usage: get-tools.sh DIR}"; HERE="$(cd "$(dirname "$0")" && pwd)"; LIST="$HERE/downloads.txt"
mkdir -p "$T"; T="$(cd "$T" && pwd)"
want=$(cat "$LIST" "$HERE/zcc" "$HERE/get-tools.sh" | sha256sum | cut -d' ' -f1)
if [ "$(cat "$T/tools.ok" 2>/dev/null)" = "$want" ]; then echo "build tools already here"; exit 0; fi
rm -f "$T/tools.ok"; mkdir -p "$T/downloads"
have() { [ -f "$1" ] && [ "$(sha256sum "$1" | cut -d' ' -f1)" = "$2" ]; }
n=0; total=$(grep -cE '^(tool:|headers )' "$LIST")
while read -r what sum bytes url; do
    case "$what" in tool:*|headers) ;; *) continue ;; esac
    n=$((n + 1)); name="${url##*/}"; f="$T/downloads/$name"
    if ! have "$f" "$sum"; then
        if [ -n "${B3_DOWNLOADS:-}" ] && have "$B3_DOWNLOADS/$name" "$sum"; then cp "$B3_DOWNLOADS/$name" "$f"
        else
            echo "downloading $n of $total: $name ($(( (bytes + 1048575) / 1048576 )) MB)"
            curl -fsSL --proto '=https' --tlsv1.2 --connect-timeout 20 --speed-limit 1000 --speed-time 60 --retry 3 -o "$f.part" "$url" \
                || { echo "could not download $url"; exit 1; }
            have "$f.part" "$sum" || { rm -f "$f.part"; echo "$name does not match its checksum; not used"; exit 1; }
            mv "$f.part" "$f"
        fi
    fi
done < "$LIST"
echo "all $total downloads checked; unpacking"
for d in zig cmake ninja pkgconf sysroot bin; do rm -rf "${T:?}/$d"; done
mkdir -p "$T/sysroot" "$T/bin"
while read -r what sum bytes url; do
    f="$T/downloads/${url##*/}"
    case "$what" in
        tool:*) python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' "$f" "$T/${what#tool:}" ;;
        headers) tar --zstd -xf "$f" -C "$T/sysroot" --force-local --exclude='.*' --exclude=usr/bin --exclude=usr/share/doc --exclude=usr/share/man \
                     --exclude=usr/share/licenses --exclude=usr/share/locale --exclude=usr/share/gtk-doc --warning=no-unknown-keyword ;;
    esac
done < "$LIST"
find_tool() { find "$T/$1" -type f -path "$2" | head -1; }
for t in "cmake */bin/cmake" "ninja */ninja" "pkgconf */pkgconf" "zig */ziglang/zig"; do
    p=$(find_tool "${t%% *}" "${t#* }"); [ -n "$p" ] || { echo "${t%% *} is missing after unpacking"; exit 1; }
    chmod +x "$p"; [ "${t%% *}" = zig ] || ln -sf "../${p#"$T"/}" "$T/bin/${t%% *}"
done
cp "$HERE/zcc" "$T/bin/zcc"; cp "$HERE/zcc" "$T/bin/zc++"; chmod +x "$T/bin/zcc" "$T/bin/zc++"
"$T/bin/zc++" --version | head -1; "$T/bin/cmake" --version | head -1; echo "ninja $("$T/bin/ninja" --version), pkgconf $("$T/bin/pkgconf" --version)"
rm -rf "${T:?}/downloads"
echo "$want" > "$T/tools.ok"
