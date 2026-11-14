#!/usr/bin/env python3
"""Symbol-level dependency check for static libraries (COFF .lib archives).

Lists the symbols a library *needs* (undefined externals of its objects) that
are *defined* by another library. That is the ground truth of a link-level
dependency, independent of #include hygiene.

  python3 tools/deps/link_deps.py build/lib/x64/Release/xrRender_R4.lib build/lib/x64/Release/xrEngine.lib

Objects compiled with /GL (LTCG, "anonymous object" format) carry no symbol
table; the tool reports them and the check degrades to defined-symbols only.
"""
import struct, sys, re
from collections import defaultdict

def read_archive(path):
    with open(path, 'rb') as f:
        data = f.read()
    assert data[:8] == b'!<arch>\n', f'{path}: not an ar archive'
    pos = 8
    longnames = b''
    members = []
    while pos + 60 <= len(data):
        hdr = data[pos:pos+60]
        name = hdr[:16].decode('latin1').rstrip()
        size = int(hdr[48:58].decode().strip() or 0)
        body = data[pos+60:pos+60+size]
        if name == '//':
            longnames = body
        elif name not in ('/', '/<ECSYMBOLS>'):
            if name.startswith('/') and name[1:].isdigit():
                off = int(name[1:])
                end = longnames.find(b'\0', off)
                name = longnames[off:end].decode('latin1')
            members.append((name.rstrip('/'), body))
        pos += 60 + size + (size & 1)
    return members

def coff_symbols(obj):
    """Return (defined, undefined, is_ltcg) for one COFF object."""
    if len(obj) < 20:
        return set(), set(), False
    machine, nsect = struct.unpack_from('<HH', obj, 0)
    if machine == 0 and nsect == 0xFFFF:
        return set(), set(), True  # anonymous object (/GL) - no symbol table
    symptr, nsyms = struct.unpack_from('<II', obj, 8)
    if symptr == 0 or nsyms == 0:
        return set(), set(), False
    strtab_off = symptr + nsyms * 18
    defined, undefined = set(), set()
    i = 0
    while i < nsyms:
        off = symptr + i * 18
        raw = obj[off:off+8]
        value, section, typ, sclass, naux = struct.unpack_from('<IhHBB', obj, off + 8)
        if raw[:4] == b'\0\0\0\0':
            soff = struct.unpack_from('<I', raw, 4)[0]
            end = obj.find(b'\0', strtab_off + soff)
            name = obj[strtab_off + soff:end].decode('latin1')
        else:
            name = raw.rstrip(b'\0').decode('latin1')
        if sclass == 2:  # IMAGE_SYM_CLASS_EXTERNAL
            if section > 0:
                defined.add(name)
            elif section == 0 and value == 0:
                undefined.add(name)
        i += 1 + naux
    return defined, undefined, False

def lib_symbols(path):
    defined, undefined = defaultdict(set), defaultdict(set)
    ltcg = []
    for name, body in read_archive(path):
        d, u, is_ltcg = coff_symbols(body)
        if is_ltcg:
            ltcg.append(name)
        for s in d: defined[s].add(name)
        for s in u: undefined[s].add(name)
    return defined, undefined, ltcg

def demangle_hint(sym):
    # crude readable hint: pull the identifier chain out of an MSVC decorated name
    m = re.match(r'\?(\??[A-Za-z_0-9$]+)@([A-Za-z_0-9@$]*)', sym)
    if not m:
        return sym
    name, scope = m.group(1), [p for p in m.group(2).split('@') if p]
    return '::'.join(list(reversed(scope)) + [name]) if scope else name

def main():
    if len(sys.argv) < 3:
        print(__doc__); sys.exit(2)
    consumer, provider = sys.argv[1], sys.argv[2]
    show_all = '--all' in sys.argv
    c_def, c_undef, c_ltcg = lib_symbols(consumer)
    p_def, p_undef, p_ltcg = lib_symbols(provider)
    if c_ltcg:
        print(f'[link] WARNING: {len(c_ltcg)} object(s) in {consumer} are /GL (LTCG) - no symbol table, results incomplete')
    needed = sorted(s for s in c_undef if s in p_def and s not in c_def)
    print(f'[link] {consumer}: {len(c_undef)} undefined external(s); {len(needed)} resolved by {provider}')
    by_obj = defaultdict(list)
    for s in needed:
        for o in sorted(c_undef[s]):
            by_obj[o].append(s)
    for o in sorted(by_obj):
        print(f'\n  {o}  ({len(by_obj[o])})')
        for s in by_obj[o]:
            print(f'    {demangle_hint(s):60s}  {s if show_all else ""}'.rstrip())
    return 1 if needed else 0

if __name__ == '__main__':
    sys.exit(main())
