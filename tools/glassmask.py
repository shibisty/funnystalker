# net704 (dg_plan 3.14, A0): маска стекла окон - тёмные ровные малонасыщенные прямоугольники внутри рам;
# у текстур с прозрачностью (стекло - альфа < 0,5) - по альфе. Несколько порогов яркости, берутся прямоугольные пятна
import sys, os, struct
import numpy as np
from PIL import Image
from scipy import ndimage as nd

def glass_mask(path):
    im = np.asarray(Image.open(path).convert('RGBA')).astype(np.float32) / 255
    rgb, a = im[..., :3], im[..., 3]
    h, w = a.shape
    use_alpha = (a < 0.1).mean() > 0.1
    if use_alpha:
        cands = [a < 0.5]
    else:
        L = rgb @ np.array([0.299, 0.587, 0.114], np.float32)
        sat = (rgb.max(-1) - rgb.min(-1)) / (rgb.max(-1) + 1e-3)
        Ls, Ss = nd.uniform_filter(L, 5), nd.uniform_filter(sat, 7)
        cands = [(Ls < np.percentile(Ls, q)) & (Ss < 0.4) for q in (25, 35, 45, 55, 65)]
    mask = np.zeros((h, w), np.float32)
    rects = []
    for cand in cands:
        cand = nd.binary_fill_holes(nd.binary_opening(cand, iterations=2))
        lab, n = nd.label(cand)
        for i, sl in enumerate(nd.find_objects(lab), 1):
            y0, y1, x0, x1 = sl[0].start, sl[0].stop, sl[1].start, sl[1].stop
            hh, ww = y1 - y0, x1 - x0
            fill = (lab[sl] == i).sum() / (hh * ww)
            if hh * ww < h * w * 0.004 or fill < 0.8 or min(hh, ww) < max(h, w) * 0.03:
                continue
            if (ww > 0.9 * w and hh < 0.25 * h) or (hh > 0.9 * h and ww < 0.25 * w):
                continue  # полоса вдоль края - не стекло
            if mask[y0:y1, x0:x1].mean() > 0.3:
                continue  # уже есть с другого порога
            mask[y0 + 1:y1 - 1, x0 + 1:x1 - 1] = 1
            rects.append((x0 / w, y0 / h, x1 / w, y1 / h))
    return rgb, mask, rects, use_alpha

def save_l8_dds(path, mask):
    h, w = mask.shape
    hdr = struct.pack('<4sIIIIIII44sIIIIIIIIIIIII', b'DDS ', 124, 0x1 | 0x2 | 0x4 | 0x1000 | 0x8, h, w, w, 0, 1,
                      b'\0' * 44, 32, 0x20000, 0, 8, 0xff, 0, 0, 0, 0x1000, 0, 0, 0, 0)
    open(path, 'wb').write(hdr + (mask * 255).astype(np.uint8).tobytes())

if __name__ == '__main__':
    for p in sys.argv[1:]:
        rgb, m, r, ua = glass_mask(p)
        print(os.path.basename(p), 'glass %.2f' % m.mean(), 'rects', len(r), 'alpha' if ua else '')

def _intervals(prof, minlen):
    t = prof.mean(); on = prof < t; res = []; i = 0; n = len(prof)
    while i < n:
        if on[i]:
            j = i
            while j < n and on[j]:
                j += 1
            if j - i >= minlen:
                res.append((i, j))
            i = j
        else:
            i += 1
    return res

def grid_mask(rgb):
    # рамы светлее и цветнее стекла: профили «рамности» по строкам и столбцам -> клетки решётки
    h, w, _ = rgb.shape
    L = rgb @ np.array([0.299, 0.587, 0.114], np.float32)
    sat = (rgb.max(-1) - rgb.min(-1)) / (rgb.max(-1) + 1e-3)
    fr = L + sat
    cx = _intervals(nd.uniform_filter1d(fr.mean(0), 3), w * 0.03)
    cy = _intervals(nd.uniform_filter1d(fr.mean(1), 3), h * 0.03)
    m = np.zeros((h, w), np.float32); med = np.median(L)
    for x0, x1 in cx:
        for y0, y1 in cy:
            if L[y0:y1, x0:x1].mean() < med * 1.05 and sat[y0:y1, x0:x1].mean() < 0.35:
                m[y0 + 1:y1 - 1, x0 + 1:x1 - 1] = 1
    return m

def final_mask(path):
    rgb, m, r, ua = glass_mask(path)
    if not ua:
        m = np.maximum(m, grid_mask(rgb))
    # мелкие обрывки - прочь, края смягчить на 1 тексель (фильтрация на стыке стекла и рамы)
    lab, n = nd.label(m > 0.5)
    sizes = nd.sum(m > 0.5, lab, range(1, n + 1))
    keep = np.isin(lab, 1 + np.flatnonzero(sizes >= m.size * 0.002))
    return rgb, nd.uniform_filter(keep.astype(np.float32), 3), ua
