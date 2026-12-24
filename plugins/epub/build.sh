#!/bin/sh
# Build EPUB with Retro68 (the same pinned image as Mill): build/EPUB.bin, a MacBinary
# Plug-In file for the "Mill Plug-Ins" folder. The OPF/container/NCX parsing (epub.c) is
# plain C, tested on a host by tests/run.sh; the zip reading is Mill's own archive core,
# compiled from the pinned Mill source in ../../build/mill. The check at the end shows
# nothing but the host's calls is linked (no malloc, no printf).
set -e
cd "$(dirname "$0")"
mkdir -p build
python3 ../../tools/deps.py      # Mill 3.0.0's SDK, archive core, and core code, in ../../build/mill
{ cat ../../LICENSE; printf '\nnewlib\nThe C library in this Plug-In is newlib, as Retro68 builds it (memory and string\nfunctions). Its notices:\n\n'
  tail -n +6 ../../licences/newlib.txt; } | tr '\n' '\r' > build/License.txt   # a Mac TEXT resource has CR line ends
tr '\n' '\r' < about.txt > build/About.txt
cp "EPUB.r" build/
exec docker run --rm --platform linux/amd64 --network none -v "$PWD/../..":/src -w /src/plugins/epub \
	ghcr.io/autc04/retro68@sha256:dd923969100f408943f73c9618b3c7628686aae819583eecb0ddd1837da6943c sh -c '
	set -e
	M=/src/build/mill
	CC="m68k-apple-macos-gcc -m68000 -Os -Wall -Wextra -Wno-pointer-sign -Wno-unused-parameter -I$M/sdk/Interfaces -I$M/plugins/archive -I$M/plugins/gzhost -I$M/src/core -ffunction-sections -fdata-sections"
	$CC -c $M/sdk/Glue/MillGlue.c -o build/glue.o
	$CC -c $M/plugins/gzhost/gzhost.c -o build/gzhost.o
	$CC -c $M/src/core/inflate.c -o build/core-inflate.o
	$CC -c $M/plugins/archive/common.c -o build/common.o
	O="build/glue.o build/gzhost.o build/core-inflate.o build/common.o"
	for f in zip tar gzip macbinary binhex; do $CC -c $M/plugins/archive/$f.c -o build/$f.o; O="$O build/$f.o"; done
	for f in Plugin epub; do $CC -Werror -c $f.c -o build/$f.o; O="$O build/$f.o"; done
	for f in charset macenc filetypes; do $CC -c $M/src/core/$f.c -o build/core-$f.o; O="$O build/core-$f.o"; done
	m68k-apple-macos-gcc -m68000 $O -o "build/EPUB.flt" -Wl,--mac-flat -Wl,-eMILLMAIN -Wl,--gc-sections -nostartfiles \
		-Wl,-Map,build/epub.map
	sed -n "/^Linker script and memory map/,\$p" build/epub.map > build/linked.map
	if grep -q -E "malloc|printf" build/linked.map; then echo "malloc or printf is linked in"; exit 1; fi
	cd build && Rez -I/Retro68-build/toolchain/m68k-apple-macos/RIncludes -I$M/sdk/Interfaces "EPUB.r" -o "EPUB.bin" -t MPlg -c MiLL --cc "EPUB.bin"
	ls -l "EPUB.flt" EPUB.bin'
