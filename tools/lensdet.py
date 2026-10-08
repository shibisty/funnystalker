# net714 (dg_plan 3.14 «объём под поверхностью»): поиск круглых линз (фары, циферблаты) - светлые/тёмные круглые
# пятна на нескольких порогах: заполнение круга > 0.82, отношение сторон ~1, радиус в пределах
import numpy as np, cv2
from PIL import Image
def find_discs(rgb, rmin, rmax):
    g = cv2.cvtColor((rgb*255).astype(np.uint8), cv2.COLOR_RGB2GRAY)
    g = cv2.GaussianBlur(g, (3,3), 0.8)
    found = []
    for inv in (False, True):
        for t in range(60, 230, 15):
            m = (g > t) if not inv else (g < t)
            m = cv2.morphologyEx(m.astype(np.uint8), cv2.MORPH_OPEN, np.ones((3,3),np.uint8))
            n, lab, st, cen = cv2.connectedComponentsWithStats(m, 8)
            for i in range(1, n):
                x,y,w,h,a = st[i]
                r = 0.25*(w+h)
                if r < rmin or r > rmax or abs(w-h) > 0.15*max(w,h): continue
                if a/(np.pi*r*r) < 0.82 or a/(np.pi*r*r) > 1.08: continue
                cx, cy = cen[i]
                # граница должна быть контрастной: кольцо снаружи отличается от диска
                yy, xx = np.ogrid[:g.shape[0], :g.shape[1]]
                d = np.sqrt((xx-cx)**2+(yy-cy)**2)
                ring = g[(d > r*1.05) & (d < r*1.3)]; disc = g[d < r*0.9]
                if ring.size == 0 or abs(float(disc.mean()) - float(ring.mean())) < 25: continue
                if any(np.hypot(cx-f[0], cy-f[1]) < max(r, f[2])*0.6 for f in found): continue
                found.append((float(cx), float(cy), float(r)))
    return found
