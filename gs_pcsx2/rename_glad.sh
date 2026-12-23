#!/bin/sh
# Budokai 3 recomp: raylib links its own glad (OpenGL loader) with the same global symbol names as PCSX2's.
# Prefix every global symbol defined in PCSX2's glad archive with p2gs_, in that archive and in the GS archive
# that uses it, so the two loaders cannot clash. Usage: rename_glad.sh GLAD_ARCHIVE GS_ARCHIVE
set -e
glad="$1"; gs="$2"; map="$glad.rename"
# Works whether or not the glad archive was already renamed by an earlier build.
nm --defined-only -g "$glad" | awk 'NF==3 {n=$3; sub(/^p2gs_/, "", n); print n" p2gs_"n}' | sort -u > "$map"
objcopy --redefine-syms="$map" "$glad"
objcopy --redefine-syms="$map" "$gs"
