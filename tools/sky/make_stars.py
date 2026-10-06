# net557 (doc/dg_plan.md 3.12, «ночь»): каталог звёзд неба DG - shaders\dg\dg_stars.bin.
# Линии созвездий (net557): тот же пакет, data/constellations.lines.json (89 созвездий IAU).
# Источник: d3-celestial 0.7.35 (npm, Olaf Frohn, BSD-3-Clause), data/stars.8.json - звёзды Hipparcos до 8^m
# (id - номер HIP, coordinates - прямое восхождение и склонение J2000, град; mag - видимая величина; bv - B-V).
# Берём до 6,5^m (видно глазом, ~8,9 тыс.). Формат (little-endian):
#   char[8] "XRSTARS1"; u32 count; u32 lines (net557: отрезков линий созвездий, 0 - нет);
#   count x { float x, y, z;  // единичный вектор в экваториальных J2000: x - на точку весны, z - на полюс мира
#             float mag;      // видимая величина
#             float r, g, b;  // цвет по B-V (тело с температурой по Ballesteros), max = 1, наполовину к белому
#             float 0 }
#   lines x { float ax, ay, az, 0, bx, by, bz, 0 }  // отрезок линии созвездия (data/constellations.lines.json)
# Запуск: python make_stars.py stars.8.json dg_stars.bin [constellations.lines.json]
import json, math, struct, sys

def bv_rgb(bv):
    t = 4600.0 * (1.0 / (0.92 * bv + 1.7) + 1.0 / (0.92 * bv + 0.62))
    t = max(1000.0, min(40000.0, t)) / 100.0
    # Tanner Helland, приближение чёрного тела
    r = 255.0 if t <= 66 else 329.698727446 * (t - 60) ** -0.1332047592
    g = 99.4708025861 * math.log(t) - 161.1195681661 if t <= 66 else 288.1221695283 * (t - 60) ** -0.0755148492
    b = 255.0 if t >= 66 else (0.0 if t <= 19 else 138.5177312231 * math.log(t - 10) - 305.0447927307)
    c = [max(0.0, min(255.0, v)) / 255.0 for v in (r, g, b)]
    m = max(c)
    c = [v / m for v in c]
    return [0.5 + 0.5 * v for v in c]  # глаз ночью видит цвета звёзд слабо

def eq(ra_deg, dec_deg):
    ra, dec = math.radians(ra_deg), math.radians(dec_deg)
    return math.cos(dec) * math.cos(ra), math.cos(dec) * math.sin(ra), math.sin(dec)

def main(src, dst, lines_src=None, limit=6.5):
    feats = json.load(open(src, encoding='utf-8'))['features']
    out = []
    for f in feats:
        p = f['properties']
        mag = float(p['mag'])
        if mag > limit:
            continue
        try:
            bv = float(p.get('bv') or 0.6)
        except ValueError:
            bv = 0.6
        ra, dec = (math.radians(v) for v in f['geometry']['coordinates'])
        x, y, z = math.cos(dec) * math.cos(ra), math.cos(dec) * math.sin(ra), math.sin(dec)
        out.append((mag, x, y, z, *bv_rgb(bv)))
    out.sort()  # яркие первыми
    segs = []
    if lines_src:
        for f in json.load(open(lines_src, encoding='utf-8'))['features']:
            for line in f['geometry']['coordinates']:
                for a, b in zip(line, line[1:]):
                    segs.append((eq(*a), eq(*b)))
    with open(dst, 'wb') as fo:
        fo.write(b'XRSTARS1' + struct.pack('<II', len(out), len(segs)))
        for mag, x, y, z, r, g, b in out:
            fo.write(struct.pack('<8f', x, y, z, mag, r, g, b, 0.0))
        for a, b in segs:
            fo.write(struct.pack('<8f', *a, 0.0, *b, 0.0))
    print(len(out), 'stars,', len(segs), 'constellation segments ->', dst)

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
