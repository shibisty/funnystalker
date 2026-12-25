#!/usr/bin/env python3
"""mm15: числа света облаков DG без видеокарты - что видит луч с земли сквозь ровный слой, до и после mm15.

    python3 tools/bench/dg_clouds_model.py

Повторяет формулы cl_march (src/Engine/Render/xrRender/dg/dg_passes.cpp, kCloudsSource): шесть шагов к солнцу, четыре
октавы рассеяния, «пудру», свет неба по толще над точкой - и добавки mm15: диффузию сквозь толщу, белый свет в
глубине и «потолок темноты». Единицы - таблицы вида неба (освещённость солнцем = 1). Свет неба и ясный зенит заданы
числами (таблицы неба здесь нет), поэтому верить стоит отношениям «стало / было» и цвету, а не долям зенита.

Вторая таблица - вторая часть mm15: свет дня (dg/dg_daylight.h) и уровень погоды для низа облаков
(cl_weather_level), в единицах куба окружения - тех, в которых куб неба погоды и которыми освещена сцена: свет
облака x dg_sky_scale x яркость солнца. Яркость куба погоды задана числом (кубы игры отсюда не видны)."""
import math

PI = math.pi
LUM = (0.2126, 0.7152, 0.0722)
SUN_ATM = (0.86, 0.80, 0.68)      # пропускание атмосферы к солнцу на 32 градусах (оценка)
SKY = (0.020, 0.035, 0.065)       # cl_sky(): средний свет неба на 30 градусах (оценка)
ZENITH = (0.012, 0.024, 0.052)    # ясный зенит (оценка)


def lum(v):
    return sum(a * b for a, b in zip(v, LUM))


def hg(c, g):
    k = 1.0 + g * g - 2.0 * g * c
    return (1.0 - g * g) / (4.0 * PI * k * math.sqrt(k))


def phase(c, s):                   # cl_phase
    return 0.75 * hg(c, 0.8 * s) + 0.25 * hg(c, -0.3 * s)


def lit(od, occ, sig, h, cth, mu, new, sun_k=2.0, dens0=30.0, floor=0.15, tone=0.0, level=0.0):
    """свет точки облака на единицу плотности: od - толща к солнцу, occ - облако над точкой, mu - синус высоты солнца;
    tone - доля уровня погоды (wlv.x), level - яркость куба погоды в единицах света точки (wlv.y)"""
    amb = 0.2 + 0.8 * math.exp(-occ * dens0 * 0.12)
    ms, a, b, c = 0.0, 1.0, 1.0, 1.0
    for _ in range(4):
        ms += b * math.exp(-od * a) * phase(cth, c)
        a *= 0.35
        b *= 0.6
        c *= 0.5
    powder = 1.0 - math.exp(-2.0 * (od + sig * 0.1))
    w = 0.7 * min(max(0.5 - 0.5 * cth, 0.0), 1.0) + 0.15
    ms *= (1.0 - w) + w * powder
    height = 0.6 + 0.4 * min(max(h, 0.0), 1.0)
    if not new or floor <= 0.0:
        return [SUN_ATM[k] * ms * sun_k + SKY[k] * amb * height for k in range(3)]
    top = [SUN_ATM[k] * max(mu, 0.0) + PI * SKY[k] for k in range(3)]
    topy = max(lum(top), 1e-6)
    deep = [top[k] * lum(SKY) / topy for k in range(3)]
    bare = min(max((amb - 0.2) / 0.8, 0.0), 1.0)
    fwc = 0.25 * (1.0 + cth) * (1.0 + cth)
    dfw = 0.7 + 1.3 * fwc ** 3
    diff = 0.12 * dfw * od * od / ((od * od + 1600.0) * (1.0 + 0.14 * od) ** 2)
    out = [SUN_ATM[k] * (ms + diff) * sun_k + (deep[k] + (SKY[k] - deep[k]) * bare) * amb * height for k in range(3)]
    fy = floor * (0.05 * lum(SUN_ATM) + 0.7 * lum(SKY))
    ry = lum(out) / max(fy, 1e-6)
    g = (ry ** 3 + 1.0) ** (1.0 / 3.0) - ry
    out = [out[k] + top[k] * fy / topy * g for k in range(3)]
    if tone > 0.0:                                         # уровень погоды: насыщающаяся прибавка вокруг порога
        ly = lum(out)
        add = 2.0 * tone * (max(level, 0.6 * fy) - fy) * ly / max(ly + fy, 1e-8)
        out = [out[k] + top[k] * add / topy for k in range(3)] if add >= 0.0 else [out[k] * (1.0 + add / max(ly, 1e-8)) for k in range(3)]
    return out


def seen(dens, thick, el_sun, el_view, az, new, dens0=30.0, steps=64, **kw):
    """свет, который видит луч с земли сквозь слой толщиной thick км ровной плотности dens (0..1); az - от солнца"""
    sun = (math.cos(el_sun), math.sin(el_sun))
    d = (math.cos(el_view) * math.cos(az), math.sin(el_view))
    cth = d[0] * sun[0] + d[1] * sun[1]
    sig = dens * dens0
    ds = min(thick / math.sin(el_view), 25.0) / steps
    t_left, colour = 1.0, [0.0, 0.0, 0.0]
    for i in range(steps):
        z = (i + 0.5) * ds * math.sin(el_view)
        if z > thick:
            break
        od, before = 0.0, 0.0
        for j in range(6):                                  # к солнцу: 0,06 x 2,2^(j + 0,5) км, до верха слоя
            lt = 0.06 * 2.2 ** (j + 0.5)
            seg, before = lt - before, lt
            if z + lt * sun[1] > thick:
                break
            od += dens * seg
        od *= dens0
        occ = (dens * 0.25 if z + 0.25 <= thick else 0.0) + (dens * 0.55 if z + 0.8 <= thick else 0.0)
        s = lit(od, occ, sig, z / thick, cth, sun[1], new, dens0=dens0, **kw)
        tr = math.exp(-sig * ds)
        for k in range(3):
            colour[k] += t_left * s[k] * (1.0 - tr)
        t_left *= tr
        if t_left < 0.01:
            break
    return colour


def main():
    print("слой                вид            было (синее/красное)   стало (синее/красное)    раз   доля ясного зенита: было -> стало")
    for name, dens, thick in (("тонкая пелена", 0.05, 0.4), ("кучевые", 0.6, 1.2), ("сплошной слой", 0.7, 2.5), ("дождевой слой", 1.0, 2.5)):
        for el_view, az, what in ((80.0, 0.0, "над головой"), (30.0, 0.0, "к солнцу"), (30.0, PI, "от солнца")):
            a = seen(dens, thick, math.radians(32.0), math.radians(el_view), az, False)
            b = seen(dens, thick, math.radians(32.0), math.radians(el_view), az, True)
            print("%-19s %-14s %.4f (%.1f)           %.4f (%.1f)            x%.2f  %.2f -> %.2f" % (
                name, what, lum(a), a[2] / max(a[0], 1e-9), lum(b), b[2] / max(b[0], 1e-9), lum(b) / max(lum(a), 1e-9), lum(a) / lum(ZENITH), lum(b) / lum(ZENITH)))
    # вторая часть: дождь днём (солнце ключа 0, высота солнца 32 градуса), в единицах куба окружения
    scale, floor_sun = 8.0, 0.05                           # dg_sky_scale и нижний предел яркости солнца у атмосферы
    clear = 1.05 * math.exp(-0.12 / math.sin(math.radians(32.0)))    # dg_daylight.h: солнце ясного дня
    cube = 0.30                                            # яркость куба неба погоды в дождь (оценка)
    print()
    print("дождь днём, над головой, в единицах куба окружения (куб погоды принят за %.2f, ясный зенит - %.2f):" % (cube, lum(ZENITH) * scale * clear))
    print("слой                до mm15   порог и диффузия   + свет дня   + уровень погоды 0,5   + уровень погоды 1")
    for name, dens, thick in (("сплошной слой", 0.7, 2.5), ("дождевой слой", 1.0, 2.5)):
        el, view = math.radians(32.0), math.radians(80.0)
        old = lum(seen(dens, thick, el, view, 0.0, False)) * scale * floor_sun
        part1 = lum(seen(dens, thick, el, view, 0.0, True)) * scale * floor_sun
        day = lum(seen(dens, thick, el, view, 0.0, True)) * scale * clear
        level = cube / (scale * clear)                     # куб погоды в единицах света точки облака
        half = lum(seen(dens, thick, el, view, 0.0, True, tone=0.5, level=level)) * scale * clear
        full = lum(seen(dens, thick, el, view, 0.0, True, tone=1.0, level=level)) * scale * clear
        print("%-19s %.4f    %.4f             %.3f        %.3f                  %.3f" % (name, old, part1, day, half, full))


if __name__ == "__main__":
    main()
