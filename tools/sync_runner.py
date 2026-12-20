"""Gleicht erzeugten Code und src/ mit dem runner-Ordner von PS2Recomp ab; unveränderte Dateien bleiben unberührt."""
import os
import sys


def put(src, dst):
    with open(src, 'rb') as f:
        data = f.read()
    if os.path.exists(dst):
        with open(dst, 'rb') as f:
            if f.read() == data:
                return 0
    with open(dst, 'wb') as f:
        f.write(data)
    return 1


def main(cpp, src, runtime):
    runner, include = os.path.join(runtime, 'src', 'runner'), os.path.join(runtime, 'include')
    os.makedirs(runner, exist_ok=True)
    keep, changed = set(), 0
    for d in (cpp, src):
        for n in os.listdir(d):
            if n.endswith('.cpp'):
                keep.add(n)
                changed += put(os.path.join(d, n), os.path.join(runner, n))
            elif n.endswith(('.rc', '.ico', '.png')):
                changed += put(os.path.join(d, n), os.path.join(runner, n))
            elif n.endswith('.h'):
                changed += put(os.path.join(d, n), os.path.join(include, n))
    # SDL3 (Gamepads): Header zu den übrigen, die DLL neben die EXE
    sdl = os.path.join(src, '..', 'third_party', 'SDL3')
    os.makedirs(os.path.join(include, 'SDL3'), exist_ok=True)
    for n in os.listdir(os.path.join(sdl, 'include', 'SDL3')):
        changed += put(os.path.join(sdl, 'include', 'SDL3', n), os.path.join(include, 'SDL3', n))
    out = os.path.join(runtime, '..', 'out', 'ninja', 'ps2xRuntime')
    os.makedirs(out, exist_ok=True)
    put(os.path.join(sdl, 'bin', 'SDL3.dll'), os.path.join(out, 'SDL3.dll'))
    for n in os.listdir(runner):
        if n.endswith('.cpp') and n not in keep:
            os.remove(os.path.join(runner, n))
            changed += 1
    print('%d Dateien geändert' % changed)


if __name__ == '__main__':
    main(*sys.argv[1:4])
