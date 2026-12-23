"""Baut data/launcher/setup.pak: den PCSX2-Fork für den ersten Start als eine Datei, nur mit dem, was dieser Lauf braucht.

  python tools/make_setup_pak.py <Fork-ZIP> <Ziel> [weitere Dateien des ZIPs ...]

Der Launcher (launcher/readout.cpp, unpack) packt die Datei für den Lauf in einen Ordner, der danach wieder verschwindet.
"""
import sys
import zipfile

# Durch Ausprobieren ermittelt (fehlt eine dieser Dateien, erreicht der Fork das Spiel nicht): das Programm, Qt mit dem
# Windows-Plugin, die zwei Dateien, die es portabel machen, und aus "resources" Spieleliste, Schriften, Controllerliste und
# die Shader für Direct3D 11. Nicht nötig: Übersetzungen, Symbole, Töne, übrige Qt-Plugins, Shader für OpenGL und Vulkan.
KEEP = [
    'pcsx2-qtx64-avx2.exe',
    'Qt6Core.dll',
    'Qt6Gui.dll',
    'Qt6Widgets.dll',
    'Qt6Network.dll',
    'QtPlugins/platforms/qwindows.dll',
    'qt.conf',
    'portable.ini',
    'resources/GameIndex.yaml',
    'resources/game_controller_db.txt',
    'resources/fonts/',
    'resources/shaders/dx11/',
    'resources/shaders/common/',
]


def main(source, target, extra):
    keep = KEEP + extra
    with zipfile.ZipFile(source) as fork, zipfile.ZipFile(target, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as pak:
        names = set(fork.namelist())
        done = set()
        for name in keep:
            matches = sorted(n for n in names if n == name or (name.endswith('/') and n.startswith(name) and not n.endswith('/')))
            if not matches:
                raise SystemExit(f'{name} fehlt in {source}')
            for n in matches:
                if n in done:
                    continue
                done.add(n)
                pak.writestr(zipfile.ZipInfo(n, (2005, 3, 16, 0, 0, 0)), fork.read(n), zipfile.ZIP_DEFLATED, 9)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[3:]))
