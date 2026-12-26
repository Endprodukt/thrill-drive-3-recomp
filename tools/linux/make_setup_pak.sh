#!/bin/sh
# Makes data/launcher/setup-linux.pak: the PCSX2 fork for the first start as one file, with only what that run needs (the
# Linux counterpart of tools/make_setup_pak.py; the launcher unpacks it, launcher/readout.cpp).
#   tools/linux/make_setup_pak.sh <PCSX2-linux-QT-x64-AVX2-sha.b6fb42b.zip> <target file> [more names to leave out ...]
set -e
root=$(readlink -f "$(dirname "$0")/../..")
fork=$(readlink -f "$1")
target=$(readlink -f "$(dirname "$2")")/$(basename "$2")
shift 2
work=$(mktemp -d)
cd "$work"
python3 -I -c "import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall('.')" "$fork"
chmod +x ./*.AppImage
./*.AppImage --appimage-extract > /dev/null
cd squashfs-root
${CC:-clang-18} -shared -fPIC -O2 -o stand_ins.so "$root/tools/linux/stand_ins.c" -Wl,--no-as-needed -lGL
cp stand_ins.so usr/lib/libusb-1.0.so.0
cp stand_ins.so usr/lib/libOpenGL.so.0
# Found by trying: the program, Qt with its X11 plugin, what of the libraries these load, and of "resources" the list of
# games and of controllers, the fonts and the shaders for OpenGL.
{
    echo stand_ins.so
    echo usr/bin/qt.conf
    echo usr/lib/plugins/platforms/libqxcb.so
    echo usr/lib/plugins/xcbglintegrations/libqxcb-glx-integration.so
    find usr/bin/resources/GameIndex.yaml usr/bin/resources/game_controller_db.txt usr/bin/resources/fonts usr/bin/resources/shaders/opengl usr/bin/resources/shaders/common -type f
    for f in usr/bin/pcsx2-qt usr/lib/plugins/platforms/libqxcb.so usr/lib/plugins/xcbglintegrations/libqxcb-glx-integration.so; do
        echo $f
        ldd $f | grep -o "$PWD/[^ ]*" | xargs -r -n 1 realpath -s --relative-to=.
    done
} | sort -u > "$work/list"
for name; do grep -v "$name" "$work/list" > "$work/less" || true; mv "$work/less" "$work/list"; done
python3 -I - "$work/list" "$target" <<'P'
import sys, zipfile
with zipfile.ZipFile(sys.argv[2], 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as pak:
    for n in open(sys.argv[1]).read().split('\n')[:-1]:
        pak.writestr(zipfile.ZipInfo(n, (2005, 3, 16, 0, 0, 0)), open(n, 'rb').read(), zipfile.ZIP_DEFLATED, 9)
P
cd /
rm -r "$work"
ls -l "$target"
