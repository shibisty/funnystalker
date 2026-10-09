#!/usr/bin/env python3
# net332 (B1): маркеры проходов в захвате RenderDoc (.rdc) без RenderDoc - для сравнения кадра
# до и после разрезки Render() на фазы (B2).
#
#   python3 rdc_markers.py capture.rdc [--src ../../src] [--json out.json]
#
# Имена маркеров берутся из исходников (PIX_EVENT(Name) / PIX_EVENT_CTX(C, Name), а с net333 -
# RenderMarkerScope(render, "name") и MarkerBegin("name")). Раздел кадра
# в .rdc - LZ4 блоками по 1 МБ (u32 длина + блок, словарь - хвост прошлого блока) или zstd;
# маркер лежит в потоке как строка UTF-8 с длиной u32 перед ней. Печатает, где начинаются команды кадра (всё до
# этого - содержимое ресурсов), число вхождений и порядок первых вхождений.
# Нужен пакет lz4 (pip install lz4); для zstd - zstandard.
import argparse, json, os, re, struct, sys, time

ap = argparse.ArgumentParser()
ap.add_argument('rdc')
ap.add_argument('--src', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src'))
ap.add_argument('--json')
a = ap.parse_args()

names = set()
engine_names = set()
rx = re.compile(r'PIX_EVENT(?:_CTX)?\(\s*(?:[^,()]+,\s*)?([A-Za-z_][A-Za-z0-9_]*)\s*\)')
# net333: маркеры движка - RenderMarkerScope x(render, "name") и MarkerBegin("name")
rx_engine = re.compile(r'(?:RenderMarkerScope\s+\w+\s*\([^,]+,\s*|MarkerBegin\s*\()"([A-Za-z_][A-Za-z0-9_]*)"')
# net334: фазы кадра рендера - таблицы frame_phase {"rp_...", ...}
rx_phase = re.compile(r'\{\s*"(rp_[A-Za-z0-9_]+)"\s*,')
# net350: подфазы - RPhaseSteps: steps.next("cb_...")
rx_steps = re.compile(r'\.next\(\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*\)')
for root, _, files in os.walk(a.src):
    for fn in files:
        if fn.endswith(('.cpp', '.h', '.hpp')):
            try:
                text = open(os.path.join(root, fn), encoding='utf-8', errors='replace').read()
                names.update(rx.findall(text))
                engine_names.update(rx_engine.findall(text))
                engine_names.update(rx_phase.findall(text))
                engine_names.update(rx_steps.findall(text))
            except OSError:
                pass
names.discard('Name')
engine_names -= names
pix_names = set(names)
names |= engine_names
if not names:
    sys.exit('no PIX_EVENT names found under ' + a.src)
pat = re.compile(b'(' + b'|'.join(re.escape(n.encode()) for n in sorted(names, key=len, reverse=True)) + b')')  # конец имени - по длине перед строкой (см. ниже): за строкой без выравнивания сразу идут данные

f = open(a.rdc, 'rb')
magic, ver, hlen = struct.unpack('<QII', f.read(16))
if magic & 0xFFFFFFFF != 0x434F4452:
    sys.exit('not an .rdc file')
f.seek(hlen)
isascii, _, _, _, stype, clen, ulen, sver, flags, nlen = struct.unpack('<BBBBIQQQII', f.read(40))
section = f.read(nlen).rstrip(b'\0').decode()
start = f.tell(); end = start + clen
if flags & 4:
    import zstandard
    dctx = zstandard.ZstdDecompressor()
    def unpack(block, prev):
        return dctx.decompressobj().decompress(block)
elif flags & 2:
    import lz4.block
    def unpack(block, prev):
        return lz4.block.decompress(block, uncompressed_size=16 << 20, dict=prev)
else:
    def unpack(block, prev):
        return block

counts = {}; seq = []; pos = 0; tail = b''; prev = b''; t0 = time.time()
while f.tell() < end:
    if flags & 6:
        n = struct.unpack('<I', f.read(4))[0]
        blob = unpack(f.read(n), prev)
    else:
        blob = f.read(min(1 << 20, end - f.tell()))
    prev = blob[-65536:]
    buf = tail + blob
    for m in pat.finditer(buf):
        if m.end() <= len(tail):
            continue
        # маркер в потоке - строка с длиной u32 перед ней (чанк BeginEvent / SetMarker);
        # без этой проверки короткие имена ("ui", "scene") находятся и в данных вершин
        if m.start() < 4 or struct.unpack_from('<I', buf, m.start() - 4)[0] != m.end() - m.start():
            continue
        k = m.group(1).decode()
        counts[k] = counts.get(k, 0) + 1
        seq.append((pos - len(tail) + m.start(), k))
    tail = buf[-64:]
    pos += len(blob)

first = seq[0][0] if seq else pos
print('%s: section %s, %.1f MB on disk, %.1f MB data, %.0f s' % (os.path.basename(a.rdc), section, clen / 1e6, pos / 1e6, time.time() - t0))
print('frame commands from %.1f MB: resources %.1f MB (%.1f%%), frame %.1f MB' % (first / 1e6, first / 1e6, 100.0 * first / max(pos, 1), (pos - first) / 1e6))
print('markers: %d, distinct %d of %d known' % (len(seq), len(counts), len(names)))
order = []
for _, k in seq:
    if k not in order:
        order.append(k)
for k in order:
    print('  %4d  %s' % (counts[k], k))
missing = sorted(names - set(counts))
print('not in this frame (%d): %s' % (len(missing), ' '.join(missing)))
if a.json:
    json.dump({'section': section, 'data': pos, 'frame_start': first, 'counts': counts, 'order': order, 'seq': seq}, open(a.json, 'w'))
