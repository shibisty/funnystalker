#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
net1252 (G1b.20): разрез xrGame на два проекта - сторож состава.

  xrGameplay.vcxproj (статическая библиотека) - все .cpp, размеченные механизмом (game_layers.py: MECH);
  xrGame.vcxproj (DLL, включает xrGameplay.lib целиком) - домен.
Обоим нужны создатели PCH (StdAfx.cpp, entities/pch_script.cpp).

  gameplay_split.py --check         exit 1, если файл не в своём проекте или список CMake устарел
  gameplay_split.py --write-cmake   пересоздать src/Game/xrGame/xrGameplay_sources.cmake (net1253: список MECH .cpp
                                    из target_sources(xrGame) - CMakeLists выносит их в цель xrGameplay)
"""
import os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import game_layers as gl

PCH = {'stdafx.cpp', 'entities/pch_script.cpp'}


def compiles(path):
    t = open(path, encoding='utf-8-sig', errors='replace').read()
    return {m.replace('\\', '/').lower() for m in re.findall(r'<ClCompile Include="([^"]+)"', t)}


CMAKE_LIST = os.path.join(gl.GAME, 'xrGameplay_sources.cmake')
EXTRA_MECH = ('ik/aint.cxx', 'ik/eqn.cxx', 'ik/eulersolver.cxx', 'ik/jtlimits.cxx', 'ik/limb.cxx')  # net1257


def cmake_text(files):
    t = open(os.path.join(gl.GAME, 'CMakeLists.txt'), encoding='utf-8').read()
    body = t[t.index('target_sources(xrGame PRIVATE'):]
    body = body[:body.index('\n)\n')]
    lower = {k.lower(): k for k in files}
    srcs = []
    for line in body.splitlines()[1:]:
        f = line.strip()
        if not f.endswith('.cpp'):
            continue
        r = lower.get(f.lower())
        if r and r.lower() not in PCH and gl.side(r) == 'MECH':
            srcs.append(f)
    out = ['# net1253 (G1b.21): генерирует tools/deps/gameplay_split.py --write-cmake - не править руками.',
           '# .cpp механизмов xrGame (разметка tools/deps/game_layers.py: MECH) - цель xrGameplay (CMakeLists.txt).',
           'set(XRGAMEPLAY_SOURCES']
    out += ['    ' + f for f in srcs]
    out.append('    # net1257: IK-решатель (.cxx - game_layers их не размечает), его зовёт CIKLimb (механизм)')
    out += ['    ' + f for f in EXTRA_MECH]
    out.append(')')
    return '\n'.join(out) + '\n', len(srcs)


def main():
    files = gl.load()
    text, n = cmake_text(files)
    if '--write-cmake' in sys.argv:
        with open(CMAKE_LIST, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        print(f'[split] written {CMAKE_LIST}: {n} .cpp')
        return 0
    game = compiles(os.path.join(gl.GAME, 'xrGame.vcxproj'))
    play = compiles(os.path.join(gl.GAME, 'xrGameplay.vcxproj'))
    errors = []
    for r in sorted(files):
        if not r.endswith('.cpp'):
            continue
        k = r.lower()
        if k in PCH:
            continue
        want = 'xrGameplay' if gl.side(r) == 'MECH' else 'xrGame'
        where = [n for n, s in (('xrGame', game), ('xrGameplay', play)) if k in s]
        if not where:
            continue  # файл не в сборке (vcxproj его не перечисляет) - как раньше
        if where != [want]:
            errors.append(f'{r}: {gl.side(r)} -> must be in {want}.vcxproj, now in {where}')
    cur = open(CMAKE_LIST, encoding='utf-8').read() if os.path.exists(CMAKE_LIST) else ''
    if cur != text:
        errors.append('xrGameplay_sources.cmake устарел - gameplay_split.py --write-cmake')
    for e in errors:
        print('  ' + e)
    print(f'[split] {"FAIL" if errors else "OK"}: xrGame {len(game)} .cpp, xrGameplay {len(play)} .cpp, misplaced {len(errors)}')
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())
