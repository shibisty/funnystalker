"""Проверки чистой логики model_preview: без Qt, без DLL, без окна."""
import sys, types, ctypes, math
import pathlib
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "sdk-python"))
for name, attrs in (("PyQt6", []),
                    ("PyQt6.QtCore", ["QObject", "QPointF", "Qt", "QTimer", "pyqtSignal"]),
                    ("PyQt6.QtGui", ["QBrush", "QColor", "QImage", "QLinearGradient",
                                     "QPainter", "QPen", "QPolygonF", "QTransform"]),
                    ("PyQt6.QtWidgets", ["QComboBox", "QHBoxLayout", "QPushButton",
                                         "QVBoxLayout", "QWidget"])):
    m = types.ModuleType(name)
    for a in attrs:
        setattr(m, a, (lambda *args, **kw: None) if a == "pyqtSignal"
                else type(a, (object,), {}))
    sys.modules[name] = m
w = types.ModuleType("sdk.widgets"); w.searchable = lambda c: c
sys.modules["sdk.widgets"] = w

from types import SimpleNamespace
import sdk.model_preview as mp
MP = mp.ModelPreview
fail = 0
def ok(label, cond, extra=""):
    global fail
    if not cond: fail += 1
    print(f"  [{'OK ' if cond else 'FAIL'}] {label}{extra}")

# ---------------------------------------------------------------- текстуры
print("=== выборка текселя ===")
px = bytes([255,0,0,255, 0,255,0,255, 0,0,255,255, 255,255,255,255])
g = (2, 2, px)
ok("левый верхний", MP._texel(g, .1, .1) == (255,0,0))
ok("правый нижний", MP._texel(g, .9, .9) == (255,255,255))
ok("повтор: 3.1 == 0.1", MP._texel(g, 3.1, .1) == MP._texel(g, .1, .1))
ok("повтор: -0.9 == 0.1", MP._texel(g, -.9, .1) == MP._texel(g, .1, .1))
ok("ровно 1.0 не выходит за край", MP._texel(g, 1.0, 0.0) == (255,0,0))

print("\n=== нормировка яркости ===")
ok("тёмный поднимается", round(MP._gain((49,50,48)), 3) == round(205/50, 3))
ok("яркий не трогаем", MP._gain((250,240,230)) == 1.0)
ok("чёрный без деления на ноль", MP._gain((0,0,0)) == 1.0)
b = MP._brighten((49, 98, 48))
ok("оттенок сохраняется", b[1] > b[0] and b[1] > b[2])

# ------------------------------------------------------------ разбор мешей
print("\n=== _mesh_arrays: обе реализации ===")
class DllMesh:
    texture = "t"
    positions = (ctypes.c_float * 9)(1,2,3, 4,5,6, 7,8,9)
    normals   = (ctypes.c_float * 9)(0,0,1, 0,1,0, 1,0,0)
    uvs       = (ctypes.c_float * 6)(.1,.2, .3,.4, .5,.6)
    indices   = (ctypes.c_uint16 * 3)(0,1,2)
v, n, uv, tri = MP._mesh_arrays(DllMesh())
ok("вершины", v == [(1.,2.,3.),(4.,5.,6.),(7.,8.,9.)])
ok("нормали разобраны", n == [(0.,0.,1.),(0.,1.,0.),(1.,0.,0.)])
ok("треугольники", tri == [(0,1,2)])
ok("UV на вершину", len(uv) == 3)

class PyMesh:
    texture = "t"
    vertices = [(1,2,3)]
    triangles = [(0,0,0)]
v2, n2, uv2, tri2 = MP._mesh_arrays(PyMesh())
ok("старый парсер: нормалей нет", n2 is None)
ok("старый парсер: UV нет", uv2 is None)

# ------------------------------------------------------- пересборка граней
print("\n=== _rebuild: грань несёт вершины и нормали нужной части ===")
V0 = [(0.,0.,0.), (1.,0.,0.), (0.,1.,0.)]
V1 = [(9.,9.,9.), (8.,9.,9.), (9.,8.,9.)]
N0 = [(0.,0.,1.)]*3
N1 = [(0.,1.,0.)]*3
RED, BLUE = (255,0,0), (0,0,255)
defs = [(0,0,1,2,RED), (1,0,1,2,BLUE)]
s = SimpleNamespace(_vertices=[V0,V1], _normals=[N0,N1], _defs=defs,
                    _defs_coarse=defs[:1], _faces=None, _coarse=None)
MP._rebuild(s, full=True)
ok("полный набор: 2 грани", len(s._faces) == 2)
ok("грань 0 из части 0", s._faces[0][:3] == (V0[0], V0[1], V0[2]))
ok("нормали грани 0", s._faces[0][3:6] == (N0[0], N0[1], N0[2]))
ok("грань 1 из части 1", s._faces[1][:3] == (V1[0], V1[1], V1[2]))
ok("цвет на месте", s._faces[0][6] == RED)
s2 = SimpleNamespace(_vertices=[V0,V1], _normals=[N0,N1], _defs=defs,
                     _defs_coarse=defs[:1], _faces=["СТАРОЕ"], _coarse=None)
MP._rebuild(s2, full=False)
ok("при проигрывании полный набор не трогается", s2._faces == ["СТАРОЕ"])

print("\n=== _busy ===")
class T:
    def __init__(self, a): self.a = a
    def isActive(self): return self.a
ok("играет -> занят", MP._busy(SimpleNamespace(_drag=None,_settle=T(False),_playing=True)))
ok("стоит -> свободен", not MP._busy(SimpleNamespace(_drag=None,_settle=T(False),_playing=False)))

# ------------------------------------------------------------------ Гуро
print("\n=== градиент воспроизводит затенение вершин точно ===")
def shade_at(axis, point):
    (sx, sy), (ex, ey), s0, s1 = axis
    dx, dy = ex - sx, ey - sy
    t = ((point[0]-sx)*dx + (point[1]-sy)*dy) / (dx*dx + dy*dy)
    return s0 + t * (s1 - s0)

for label, p0, p1, p2, a, b_, c in [
    ("обычный",   (10.,10.), (90.,30.), (40.,120.), .50, .95, .70),
    ("вытянутый", (0.,0.),   (300.,5.), (150.,40.), .46, 1.0, .62),
    ("два равных",(0.,0.),   (50.,0.),  (0.,50.),   .60, .60, .90),
    ("убывающий", (0.,0.),   (50.,0.),  (0.,50.),   .99, .55, .71)]:
    ax = MP._gradient_axis(p0, p1, p2, a, b_, c)
    got = [shade_at(ax, p) for p in (p0,p1,p2)] if ax else None
    ok(label, got is not None and all(abs(x-y) < 1e-9 for x, y in zip(got,(a,b_,c))),
       f"  -> {[round(x,4) for x in got] if got else 'None'}")

ax = MP._gradient_axis((10.,10.), (90.,30.), (40.,120.), .50, .95, .70)
ok("нижний конец = минимум грани", abs(min(ax[2],ax[3]) - .50) < 1e-9)
ok("верхний конец = максимум грани", abs(max(ax[2],ax[3]) - .95) < 1e-9)
ok("цвет не упрётся в потолок", max(ax[2],ax[3]) <= 1.0)

print("\n=== вырожденное уходит на плоскую заливку ===")
ok("постоянное затенение", MP._gradient_axis((0.,0.),(50.,0.),(0.,50.),.7,.7,.7) is None)
ok("точки на прямой", MP._gradient_axis((0.,0.),(10.,10.),(20.,20.),.5,.7,.9) is None)
ok("нулевая площадь", MP._gradient_axis((5.,5.),(5.,5.),(5.,5.),.5,.6,.7) is None)

print("\n=== текстурная кисть: аффинная карта развёртка -> экран ===")
mp.QTransform = lambda *a: a   # (m11, m12, m21, m22, dx, dy)
tex = (None, 512, 256)
uv = ((0.10, 0.20), (0.60, 0.25), (0.30, 0.90))
scr = ((100., 40.), (180., 55.), (120., 170.))
t = mp._RenderJob._mapping(tex, *uv, scr)
def apply(t, u, v):
    m11, m12, m21, m22, dx, dy = t
    tu, tv = u * 512, v * 256
    return (m11 * tu + m21 * tv + dx, m12 * tu + m22 * tv + dy)
for i in range(3):
    got = apply(t, *uv[i])
    ok(f"вершина {i} попадает в свою точку экрана",
       abs(got[0] - scr[i][0]) < 1e-6 and abs(got[1] - scr[i][1]) < 1e-6,
       f"  -> {tuple(round(x, 3) for x in got)}")
ok("вырожденная развёртка -> None",
   mp._RenderJob._mapping(tex, (0., 0.), (0.5, 0.), (1., 0.), scr) is None)

print("\n" + ("ВСЁ ПРОШЛО" if not fail else f"ПРОВАЛОВ: {fail}"))
sys.exit(1 if fail else 0)
