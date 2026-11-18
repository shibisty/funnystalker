"""Предпросмотр модели на OpenGL: уровень картинки просмотрщика gmv (net1404).

Прежний предпросмотр рисовал грани QPainter'ом: без буфера глубины, без карт
нормалей, с прореживанием граней на время поворота. Здесь модель лежит в
видеопамяти и рисуется целиком каждый кадр:

- скиннинг в вершинном шейдере (матрицы костей - в текстуре, как в gmv);
- текстуры DXT уходят в видеокарту как есть, с мип-уровнями из файла;
- карты рельефа X-Ray (`*_bump.dds`: нормаль в A, B, G, блеск в R);
- свет, фон и блик - формулы `@gmvjs/renderer`; сглаживание MSAA;
- каркас, скелет, сетка пола, виды «нормали» и «без света»;
- орбитальная камера: поворот, сдвиг, приближение.

Геометрию, кости и позу отдаёт xrPreview.dll (`xray_preview.Model`): библиотека
по-прежнему ничего не рисует, граница проходит по данным.

Зависимостей, кроме PyQt6, нет: QtOpenGL входит в то же колесо. PyQt6 даёт
функции OpenGL только для профилей 2.0, 2.1 и 4.1 Core - берём 4.1 Core. Если
контекст не создался или шейдеры не собрались, виджет сообщает об этом сигналом
`failed`, и вызывающий остаётся на прежнем пути.
"""

from __future__ import annotations

import array
import math
import struct
from pathlib import Path

from PyQt6.QtCore import Qt, pyqtSignal
from PyQt6.QtGui import QAction, QMatrix4x4, QSurfaceFormat, QVector3D, QVector4D
from PyQt6.QtOpenGL import (QOpenGLBuffer, QOpenGLShader, QOpenGLShaderProgram, QOpenGLTexture,
                            QOpenGLVersionFunctionsFactory, QOpenGLVersionProfile,
                            QOpenGLVertexArrayObject)
from PyQt6.QtOpenGLWidgets import QOpenGLWidget
from PyQt6.QtWidgets import QMenu

from . import dds
from .i18n import tr

# Константы OpenGL: функции PyQt6 принимают числа, а перечислений не даёт.
GL_TRIANGLES, GL_LINES, GL_POINTS = 0x0004, 0x0001, 0x0000
GL_UNSIGNED_SHORT, GL_FLOAT = 0x1403, 0x1406
GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_MULTISAMPLE = 0x0B71, 0x0BE2, 0x0B44, 0x809D
GL_COLOR_BUFFER_BIT, GL_DEPTH_BUFFER_BIT = 0x4000, 0x0100
GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA = 0x0302, 0x0303
GL_FRONT_AND_BACK, GL_LINE, GL_FILL = 0x0408, 0x1B01, 0x1B02
GL_POLYGON_OFFSET_FILL, GL_POLYGON_OFFSET_LINE = 0x8037, 0x2A02
GL_LEQUAL, GL_LESS = 0x0203, 0x0201
GL_PROGRAM_POINT_SIZE = 0x8642

FLOATS_PER_VERTEX = 20          # позиция 3, нормаль 3, UV 2, касательная 4, кости 4, веса 4
STRIDE = FLOATS_PER_VERTEX * 4
FOV = 45.0

BACKGROUND = (26 / 255.0, 26 / 255.0, 30 / 255.0)   # фон прежнего предпросмотра
GRID_COLOUR = (0.35, 0.40, 0.45, 0.35)
EXPOSURE = 2.4                                      # см. комментарий во фрагментном шейдере
SKELETON_COLOUR = (1.0, 0.85, 0.2, 1.0)
WIRE_COLOUR = (0.9, 0.95, 1.0, 0.35)
BASE_COLOUR = (0.70, 0.72, 0.76)                    # часть без текстуры

VIEW_LIT, VIEW_NORMALS, VIEW_NORMAL_MAP, VIEW_UNLIT = 0, 1, 2, 3

VERTEX_SHADER = """#version 410 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNor;
layout(location=2) in vec2 aUV;
layout(location=3) in vec4 aTan;
layout(location=4) in vec4 aBone;
layout(location=5) in vec4 aWeight;
uniform mat4 uProj, uMV;
uniform sampler2D uBones;
uniform bool uSkinned;
out vec3 vN, vP;
out vec4 vT;
out vec2 vUV;
// Матрица кости: строка текстуры - кость, четыре текселя - четыре столбца.
mat4 bone(float f) {
    int i = int(f + 0.5);
    return mat4(texelFetch(uBones, ivec2(0, i), 0), texelFetch(uBones, ivec2(1, i), 0),
                texelFetch(uBones, ivec2(2, i), 0), texelFetch(uBones, ivec2(3, i), 0));
}
void main() {
    vec4 p = vec4(aPos, 1.0);
    vec3 n = aNor, t = aTan.xyz;
    if (uSkinned) {
        mat4 m = bone(aBone.x) * aWeight.x;
        if (aWeight.y != 0.0) m += bone(aBone.y) * aWeight.y;
        if (aWeight.z != 0.0) m += bone(aBone.z) * aWeight.z;
        if (aWeight.w != 0.0) m += bone(aBone.w) * aWeight.w;
        p = m * p; n = mat3(m) * n; t = mat3(m) * t;
    }
    vec4 q = uMV * p;
    vP = q.xyz;
    vN = mat3(uMV) * n;
    vT = vec4(mat3(uMV) * t, aTan.w);
    vUV = aUV;
    gl_Position = uProj * q;
}
"""

# Освещение - из @gmvjs/renderer (ветка без PBR): линейный цвет, полусферический
# фон, «геометрическая» тень, блик Блинна. Отличие одно: сила и ширина блика
# берутся из канала блеска карты рельефа X-Ray, а не постоянные.
FRAGMENT_SHADER = """#version 410 core
in vec3 vN, vP;
in vec4 vT;
in vec2 vUV;
out vec4 o;
uniform sampler2D uTex, uBump;
uniform bool uHasTex, uHasBump, uAlphaTest, uFlat;
uniform vec4 uFlatColor;
uniform vec3 uBase;
uniform float uAlpha, uMirror, uNormY, uExposure;
uniform int uView;
void main() {
    if (uFlat) { o = uFlatColor; return; }
    vec4 c = uHasTex ? texture(uTex, vUV) : vec4(uBase, 1.0);
    if (uAlphaTest && c.a < 0.5) discard;
    // Нормали моделей бывают развёрнуты как угодно: освещаем сторону, обращённую к камере.
    vec3 V = normalize(-vP), N = normalize(vN);
    float side = dot(N, V) < 0.0 ? -1.0 : 1.0;
    vec3 Ng = N * side, Nw = Ng, nt = vec3(0.0, 0.0, 1.0);
    float gloss = 0.0;
    if (uHasBump) {
        vec3 T = vT.xyz - N * dot(N, vT.xyz);
        if (dot(T, T) > 1e-10) {
            T = normalize(T);
            vec3 B = cross(N, T) * vT.w * uMirror;
            // Карта рельефа X-Ray: нормаль лежит в A, B, G (в шейдерах движка - Nu.wzy), блеск - в R.
            vec4 b = texture(uBump, vUV);
            nt = b.abg * 2.0 - 1.0;
            nt = vec3(nt.x, nt.y * uNormY, nt.z);
            nt = normalize(vec3(nt.xy, max(nt.z, 0.001)));
            Nw = normalize(mat3(T, B, N) * nt) * side;
            gloss = b.r;
        }
    }
    if (uView == 1) { o = vec4(Nw * 0.5 + 0.5, 1.0); return; }
    if (uView == 2) { o = vec4(nt * 0.5 + 0.5, 1.0); return; }
    if (uView == 3) { o = vec4(c.rgb, uAlpha); return; }
    vec3 L = normalize(vec3(0.4, 0.6, 1.0)), H = normalize(L + V);
    vec3 alb = pow(c.rgb, vec3(2.2));
    float ndl = max(dot(Nw, L), 0.0), geo = smoothstep(0.0, 0.15, dot(Ng, L));
    float sp = uHasBump ? pow(max(dot(Nw, H), 0.0), mix(12.0, 64.0, gloss)) * (0.08 + 0.6 * gloss) * geo * step(0.0, ndl) : 0.0;
    vec3 amb = mix(vec3(0.05, 0.05, 0.06), vec3(0.20, 0.22, 0.26), Nw.y * 0.5 + 0.5);
    vec3 col = alb * (amb + vec3(1.0, 0.97, 0.92) * ndl * geo * 1.2) + vec3(sp);
    // Текстуры X-Ray тёмные: движок домножает свет при сведении кадра. Поднимаем экспозицию и
    // мягко сводим яркое к единице, чтобы светлые места не выгорали в белое пятно.
    col *= uExposure;
    col = col / (1.0 + max(col - 0.6, 0.0));
    o = vec4(pow(col, vec3(1.0 / 2.2)), uAlpha);
}
"""

LINE_VERTEX_SHADER = """#version 410 core
layout(location=0) in vec3 aPos;
uniform mat4 uProj, uMV;
uniform float uPoint;
void main() { gl_Position = uProj * uMV * vec4(aPos, 1.0); gl_PointSize = uPoint; }
"""

LINE_FRAGMENT_SHADER = """#version 410 core
uniform vec4 uColor;
out vec4 o;
void main() { o = uColor; }
"""


def surface_format(samples: int = 4) -> QSurfaceFormat:
    """Формат поверхности предпросмотра: OpenGL 4.1 Core, глубина 24 бита, MSAA."""
    fmt = QSurfaceFormat()
    fmt.setVersion(4, 1)
    fmt.setProfile(QSurfaceFormat.OpenGLContextProfile.CoreProfile)
    fmt.setDepthBufferSize(24)
    fmt.setSamples(samples)
    return fmt


def interleave(skin, uvs, vertex_count: int) -> bytes:
    """Собрать вершинный буфер части: 20 float на вершину (см. FLOATS_PER_VERTEX).

    Без numpy: срезы `array` с шагом копируются на скорости C, а номера костей
    (uint16) превращаются в float одним проходом.
    """
    out = array.array("f", bytes(vertex_count * STRIDE))

    def put(offset: int, width: int, source) -> None:
        values = array.array("f")
        values.frombytes(bytes(source))
        for i in range(width):
            out[offset + i::FLOATS_PER_VERTEX] = values[i::width]

    put(0, 3, skin.positions)
    put(3, 3, skin.normals)
    put(6, 2, uvs)
    put(8, 4, skin.tangents)
    bones = array.array("H")
    bones.frombytes(bytes(skin.bones))
    bones_f = array.array("f", bones)
    for i in range(4):
        out[12 + i::FLOATS_PER_VERTEX] = bones_f[i::4]
    put(16, 4, skin.weights)
    return out.tobytes()


def grid_step(radius: float) -> float:
    """Шаг сетки пола: «круглое» число метров, около десятой доли размера модели."""
    target = max(radius, 1e-3) / 5.0
    power = 10.0 ** math.floor(math.log10(target))
    for k in (1.0, 2.5, 5.0, 10.0):
        if target <= k * power:
            return k * power
    return 10.0 * power


class OrbitCamera:
    """Орбитальная камера - как `OrbitCamera` в @gmvjs/renderer (режим orbit)."""

    def __init__(self) -> None:
        self.yaw = math.pi
        self.pitch = 0.15
        self.dist = 3.0
        self.target = [0.0, 1.0, 0.0]

    def back(self) -> tuple[float, float, float]:
        """Единичное направление от цели к глазу."""
        cp = math.cos(self.pitch)
        return cp * math.sin(self.yaw), math.sin(self.pitch), cp * math.cos(self.yaw)

    def eye(self) -> tuple[float, float, float]:
        b = self.back()
        return tuple(self.target[i] + self.dist * b[i] for i in range(3))

    def rotate(self, dx: float, dy: float) -> None:
        self.yaw -= dx * 0.01
        self.pitch = max(-1.5, min(1.5, self.pitch + dy * 0.01))

    def zoom(self, factor: float) -> None:
        self.dist = max(0.01, self.dist * factor)

    def pan(self, dx: float, dy: float) -> None:
        e = self.eye()
        f = [self.target[i] - e[i] for i in range(3)]
        length = math.sqrt(sum(v * v for v in f)) or 1.0
        f = [v / length for v in f]
        r = [-f[2], 0.0, f[0]]
        rl = math.sqrt(sum(v * v for v in r)) or 1.0
        r = [v / rl for v in r]
        u = [r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]]
        k = self.dist * 0.0015
        for i in range(3):
            self.target[i] += (-r[i] * dx + u[i] * dy) * k

    def fit(self, centre, extents, aspect: float) -> None:
        """Поставить камеру так, чтобы коробка с полуразмерами extents входила в кадр.

        По коробке, а не по описанному шару: у человека в Т-позе шар вдвое шире
        роста, и модель занимала бы треть окна. Ширина берётся наибольшая из двух
        горизонтальных - модель крутят, и она не должна вылезать за края.
        """
        tangent = math.tan(math.radians(FOV) / 2.0)
        wide, deep = max(extents[0], extents[2]), min(extents[0], extents[2])
        by_height = extents[1] / tangent
        by_width = wide / (tangent * max(aspect, 0.05))
        self.target = list(centre)
        self.dist = max(0.05, max(by_height, by_width) * 1.12 + deep)

    def face(self, extents) -> None:
        """Исходный ракурс: спереди, а вытянутую вдоль Z модель (оружие) - сбоку."""
        self.yaw = math.pi / 2.0 if extents[2] > extents[0] * 1.5 else math.pi
        self.pitch = 0.15

    def view(self) -> QMatrix4x4:
        m = QMatrix4x4()
        m.lookAt(QVector3D(*self.eye()), QVector3D(*self.target), QVector3D(0.0, 1.0, 0.0))
        return m


class _Part:
    """Часть модели в видеопамяти."""

    __slots__ = ("vao", "vbo", "ibo", "index_count", "texture", "bump", "alpha_test", "blend")

    def __init__(self) -> None:
        self.vao = None
        self.vbo = None
        self.ibo = None
        self.index_count = 0
        self.texture = None
        self.bump = None
        self.alpha_test = False
        self.blend = False


class ModelViewGL(QOpenGLWidget):
    """Окно модели. Данные - `set_model`, поза - `set_pose`, флаги показа - `options`."""

    failed = pyqtSignal(str)

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.setFormat(surface_format())
        self.setMinimumSize(120, 120)
        self.setFocusPolicy(Qt.FocusPolicy.ClickFocus)

        self.options = {
            "textures": True,
            "normal_maps": True,
            "wireframe": False,
            "skeleton": False,
            "grid": True,
            "view": VIEW_LIT,
        }
        self.camera = OrbitCamera()
        self.normal_y = -1.0         # знак зелёного канала карты рельефа (см. paintGL)

        self._gl = None
        self._ok = False
        self._error = ""
        self._program = None
        self._lines = None
        self._parts: list[_Part] = []
        self._textures: dict[str, object] = {}     # путь -> QOpenGLTexture | None
        self._bones_texture = None
        self._bone_count = 0
        self._grid = None            # (vao, vbo, число вершин)
        self._skeleton = None        # (vao, vbo)

        self._model = None
        self._pending = None         # (модель, корень текстур): ждёт контекста
        self._textures_root: Path | None = None
        self._centre = (0.0, 1.0, 0.0)
        self._radius = 1.0
        self._extents = (1.0, 1.0, 1.0)
        self._floor = 0.0
        self._motion = -1
        self._time = 0.0
        self._drag = None

    # -- внешний интерфейс ---------------------------------------------------

    @property
    def available(self) -> bool:
        """Работает ли рисование. До первого показа неизвестно - считаем, что да."""
        return self._gl is None or self._ok

    @property
    def error(self) -> str:
        return self._error

    def set_model(self, model, textures_root=None) -> None:
        """Показать модель (`xray_preview.Model` с данными для GPU) или убрать её (None)."""
        self._model = model
        self._textures_root = Path(textures_root) if textures_root else None
        self._motion, self._time = -1, 0.0
        if self._gl is None:
            self._pending = (model, self._textures_root)   # контекста ещё нет - загрузим в initializeGL
            self.update()
            return
        if not self._ok:
            return
        self.makeCurrent()
        try:
            self._upload_model()
        finally:
            self.doneCurrent()
        self.update()

    def set_pose(self, motion: int, time: float) -> None:
        self._motion, self._time = int(motion), float(time)
        self.update()

    def set_option(self, name: str, value) -> None:
        if name in self.options and self.options[name] != value:
            self.options[name] = value
            self.update()

    def reset_camera(self) -> None:
        self.camera.face(self._extents)
        self.camera.fit(self._centre, self._extents, self._aspect())
        self.update()

    def triangle_count(self) -> int:
        return sum(part.index_count for part in self._parts) // 3

    # -- OpenGL ---------------------------------------------------------------

    def initializeGL(self) -> None:  # noqa: N802 - именование Qt
        try:
            profile = QOpenGLVersionProfile()
            profile.setVersion(4, 1)
            profile.setProfile(QSurfaceFormat.OpenGLContextProfile.CoreProfile)
            gl = QOpenGLVersionFunctionsFactory.get(profile, self.context())
            if gl is None:
                raise RuntimeError("OpenGL 4.1 Core недоступен")
            self._gl = gl
            self._program = self._build(VERTEX_SHADER, FRAGMENT_SHADER)
            self._lines = self._build(LINE_VERTEX_SHADER, LINE_FRAGMENT_SHADER)
            self._ok = True
            # Текстуры и буферы живут в контексте: отдаём их, пока он ещё есть.
            self.context().aboutToBeDestroyed.connect(self._context_closing)
        except Exception as error:   # драйвер без 4.1, ошибка шейдера - остаёмся без GL
            self._gl = self._gl or False
            self._ok = False
            self._error = str(error)
            self.failed.emit(self._error)
            return

        # Контекст пересоздаётся при смене окна верхнего уровня (док отцепили): всё, что
        # жило в старом контексте, пропало - загружаем текущую модель заново.
        self._parts, self._textures = [], {}
        self._bones_texture, self._grid, self._skeleton = None, None, None
        if self._pending is not None:
            self._model, self._textures_root = self._pending
            self._pending = None
        if self._model is not None:
            self._upload_model()

    def _context_closing(self) -> None:
        self.makeCurrent()
        try:
            self._release_model()
        finally:
            self.doneCurrent()

    def _build(self, vertex: str, fragment: str) -> QOpenGLShaderProgram:
        program = QOpenGLShaderProgram(self)
        if not program.addShaderFromSourceCode(QOpenGLShader.ShaderTypeBit.Vertex, vertex):
            raise RuntimeError("вершинный шейдер: " + program.log())
        if not program.addShaderFromSourceCode(QOpenGLShader.ShaderTypeBit.Fragment, fragment):
            raise RuntimeError("фрагментный шейдер: " + program.log())
        if not program.link():
            raise RuntimeError("сборка шейдеров: " + program.log())
        return program

    def _release_model(self) -> None:
        for part in self._parts:
            for item in (part.vao, part.vbo, part.ibo):
                if item is not None:
                    item.destroy()
        self._parts = []
        for texture in self._textures.values():
            if texture is not None:
                texture.destroy()
        self._textures = {}
        if self._bones_texture is not None:
            self._bones_texture.destroy()
            self._bones_texture = None
        for pair in (self._grid, self._skeleton):
            if pair is not None:
                pair[0].destroy()
                pair[1].destroy()
        self._grid, self._skeleton = None, None

    def _upload_model(self) -> None:
        """Перенести модель в видеопамять. Контекст должен быть текущим."""
        self._release_model()
        model = self._model
        if model is None or not getattr(model, "gpu", False):
            return

        for number, mesh in enumerate(model.meshes):
            part = _Part()
            data = interleave(model.skin(number), mesh.uvs, mesh.vertex_count)
            indices = bytes(mesh.indices)

            part.vao = QOpenGLVertexArrayObject(self)
            part.vao.create()
            part.vao.bind()
            part.vbo = QOpenGLBuffer(QOpenGLBuffer.Type.VertexBuffer)
            part.vbo.create()
            part.vbo.bind()
            part.vbo.allocate(data, len(data))
            for location, offset, width in ((0, 0, 3), (1, 3, 3), (2, 6, 2), (3, 8, 4), (4, 12, 4), (5, 16, 4)):
                self._program.enableAttributeArray(location)
                self._program.setAttributeBuffer(location, GL_FLOAT, offset * 4, width, STRIDE)
            part.ibo = QOpenGLBuffer(QOpenGLBuffer.Type.IndexBuffer)
            part.ibo.create()
            part.ibo.bind()
            part.ibo.allocate(indices, len(indices))
            part.vao.release()
            part.index_count = mesh.index_count

            shader = (mesh.shader or "").lower()
            part.alpha_test = "aref" in shader
            part.blend = "glass" in shader or "window" in shader
            part.texture = self._texture(mesh.texture)
            part.bump = self._texture(self._bump_name(mesh.texture)) if part.texture is not None else None
            self._parts.append(part)

        # Кости: текстура RGBA32F шириной 4 - по строке на кость.
        self._bone_count = max(1, int(model.bone_count))
        texture = QOpenGLTexture(QOpenGLTexture.Target.Target2D)
        texture.setFormat(QOpenGLTexture.TextureFormat.RGBA32F)
        texture.setSize(4, self._bone_count)
        texture.setMipLevels(1)
        texture.setMinMagFilters(QOpenGLTexture.Filter.Nearest, QOpenGLTexture.Filter.Nearest)
        texture.setWrapMode(QOpenGLTexture.WrapMode.ClampToEdge)
        texture.allocateStorage(QOpenGLTexture.PixelFormat.RGBA, QOpenGLTexture.PixelType.Float32)
        self._bones_texture = texture

        # Габарит и камера. Z отражается: движок левосторонний, OpenGL - правосторонний.
        lo, hi = model.bbox_min, model.bbox_max
        self._centre = ((lo[0] + hi[0]) / 2.0, (lo[1] + hi[1]) / 2.0, -(lo[2] + hi[2]) / 2.0)
        self._extents = tuple(max(1e-3, (hi[i] - lo[i]) / 2.0) for i in range(3))
        self._radius = max(1e-3, math.sqrt(sum(e * e for e in self._extents)))
        self._floor = lo[1]
        self.camera.face(self._extents)
        self.camera.fit(self._centre, self._extents, self._aspect())
        self._build_grid()
        self._build_skeleton()

    def _aspect(self) -> float:
        return max(1, self.width()) / max(1, self.height())

    # -- текстуры -------------------------------------------------------------

    def _bump_name(self, texture: str) -> str:
        """Имя карты рельефа: из .thm рядом с текстурой, иначе по правилу «имя_bump»."""
        if self._textures_root is None or not texture:
            return ""
        name = dds.thm_bump(self._textures_root / (texture.replace("\\", "/") + ".thm"))
        return name or texture + "_bump"

    def _texture(self, name: str):
        """QOpenGLTexture по имени из модели ("act\\\\act_stalker_hero") или None."""
        if self._textures_root is None or not name:
            return None
        path = self._textures_root / (name.replace("\\", "/") + ".dds")
        key = str(path).lower()
        if key in self._textures:
            return self._textures[key]
        texture = None
        try:
            if path.is_file():
                texture = self._upload_texture(dds.read_texture(path))
        except Exception as error:   # незнакомый формат - часть остаётся серой, причина в консоли
            print(f"model_view_gl: {path.name}: {error}")
        self._textures[key] = texture
        return texture

    @staticmethod
    def _upload_texture(source):
        formats = QOpenGLTexture.TextureFormat
        compressed = {"DXT1": formats.RGBA_DXT1, "DXT3": formats.RGBA_DXT3, "DXT5": formats.RGBA_DXT5}
        texture = QOpenGLTexture(QOpenGLTexture.Target.Target2D)
        texture.setSize(source.width, source.height)
        texture.setMipLevels(len(source.mips))
        if source.format in compressed:
            texture.setFormat(compressed[source.format])
            texture.allocateStorage()
            for level, (_w, _h, data) in enumerate(source.mips):
                texture.setCompressedData(level, len(data), data)
        else:
            texture.setFormat(formats.RGBA8_UNorm)
            texture.allocateStorage(QOpenGLTexture.PixelFormat.BGRA, QOpenGLTexture.PixelType.UInt8)
            for level, (w, h, data) in enumerate(source.mips):
                if source.format == "BGR":       # 24 бита - дополняем альфой
                    data = b"".join(data[i:i + 3] + b"\xff" for i in range(0, w * h * 3, 3))
                elif source.format == "BGRX":    # альфы в файле нет - непрозрачная
                    pixels = bytearray(data)
                    pixels[3::4] = b"\xff" * (len(pixels) // 4)
                    data = bytes(pixels)
                texture.setData(level, QOpenGLTexture.PixelFormat.BGRA, QOpenGLTexture.PixelType.UInt8, data)
        many = len(source.mips) > 1
        texture.setMinMagFilters(QOpenGLTexture.Filter.LinearMipMapLinear if many else QOpenGLTexture.Filter.Linear,
                                 QOpenGLTexture.Filter.Linear)
        texture.setWrapMode(QOpenGLTexture.WrapMode.Repeat)
        if texture.hasFeature(QOpenGLTexture.Feature.AnisotropicFiltering):
            texture.setMaximumAnisotropy(8.0)
        return texture

    # -- вспомогательная геометрия --------------------------------------------

    def _line_buffer(self, data: bytes):
        vao = QOpenGLVertexArrayObject(self)
        vao.create()
        vao.bind()
        vbo = QOpenGLBuffer(QOpenGLBuffer.Type.VertexBuffer)
        vbo.setUsagePattern(QOpenGLBuffer.UsagePattern.DynamicDraw)
        vbo.create()
        vbo.bind()
        vbo.allocate(data, len(data))
        self._lines.enableAttributeArray(0)
        self._lines.setAttributeBuffer(0, GL_FLOAT, 0, 3, 12)
        vao.release()
        return vao, vbo

    def _build_grid(self) -> None:
        """Сетка пола под моделью, в координатах модели (до отражения Z)."""
        step = grid_step(self._radius)
        half = 8
        cx = round(self._centre[0] / step) * step
        cz = round(-self._centre[2] / step) * step
        y = self._floor
        points = array.array("f")
        for i in range(-half, half + 1):
            a = i * step
            points.extend((cx + a, y, cz - half * step, cx + a, y, cz + half * step))
            points.extend((cx - half * step, y, cz + a, cx + half * step, y, cz + a))
        vao, vbo = self._line_buffer(points.tobytes())
        self._grid = (vao, vbo, len(points) // 3)

    def _build_skeleton(self) -> None:
        count = max(1, int(self._model.bone_count))
        self._skeleton = self._line_buffer(bytes(count * 2 * 12))

    def _skeleton_data(self) -> tuple[bytes, int, int]:
        """(байты, число вершин линий, число точек суставов): пары «кость - родитель», затем сами суставы."""
        model = self._model
        joints = model.joints()
        count = int(model.bone_count)
        lines = array.array("f")
        for bone, parent in enumerate(model.bone_parents[:count]):
            if parent < 0 or parent >= count:
                continue
            lines.extend(joints[bone * 3:bone * 3 + 3])
            lines.extend(joints[parent * 3:parent * 3 + 3])
        points = array.array("f", joints[:count * 3])
        return lines.tobytes() + points.tobytes(), len(lines) // 3, count

    # -- кадр -----------------------------------------------------------------

    def paintGL(self) -> None:  # noqa: N802 - именование Qt
        gl = self._gl
        if not self._ok or not gl:
            return
        gl.glClearColor(BACKGROUND[0], BACKGROUND[1], BACKGROUND[2], 1.0)
        gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT)
        model = self._model
        if model is None or not self._parts:
            return

        gl.glEnable(GL_DEPTH_TEST)
        gl.glDepthFunc(GL_LESS)
        gl.glDepthMask(True)
        gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL)
        gl.glDisable(GL_BLEND)
        gl.glEnable(GL_MULTISAMPLE)
        gl.glDisable(GL_CULL_FACE)   # как в gmv: обе стороны, освещается обращённая к камере

        projection = QMatrix4x4()
        near = max(0.01, self.camera.dist - self._radius * 4.0, self.camera.dist * 0.01)
        projection.perspective(FOV, self._aspect(), near, self.camera.dist + self._radius * 30.0)
        model_view = self.camera.view()
        model_view.scale(1.0, 1.0, -1.0)   # левосторонние координаты движка -> OpenGL

        # Кости текущей позы - в текстуру.
        matrices = model.pose_bones(self._motion, self._time)
        self._bones_texture.setData(QOpenGLTexture.PixelFormat.RGBA, QOpenGLTexture.PixelType.Float32,
                                    bytes(matrices)[:self._bone_count * 64])

        options = self.options
        program = self._program
        program.bind()
        program.setUniformValue("uProj", projection)
        program.setUniformValue("uMV", model_view)
        program.setUniformValue("uSkinned", True)
        program.setUniformValue("uBones", 2)
        program.setUniformValue("uTex", 0)
        program.setUniformValue("uBump", 1)
        program.setUniformValue("uView", int(options["view"]))
        program.setUniformValue("uMirror", -1.0)   # матрица модели - отражение: бинормаль меняет знак
        program.setUniformValue("uNormY", float(self.normal_y))
        program.setUniformValue("uExposure", EXPOSURE)
        program.setUniformValue("uBase", QVector3D(*BASE_COLOUR))
        program.setUniformValue("uFlat", False)
        self._bones_texture.bind(2)

        def draw(part: _Part, flat: bool = False) -> None:
            if not flat:
                textured = options["textures"] and part.texture is not None
                bumped = options["normal_maps"] and part.bump is not None
                program.setUniformValue("uHasTex", bool(textured))
                program.setUniformValue("uHasBump", bool(bumped))
                program.setUniformValue("uAlphaTest", bool(textured and part.alpha_test))
                program.setUniformValue("uAlpha", 0.45 if part.blend else 1.0)
                if textured:
                    part.texture.bind(0)
                if bumped:
                    part.bump.bind(1)
            part.vao.bind()
            gl.glDrawElements(GL_TRIANGLES, part.index_count, GL_UNSIGNED_SHORT, None)
            part.vao.release()

        gl.glEnable(GL_POLYGON_OFFSET_FILL)
        gl.glPolygonOffset(1.0, 1.0)
        for part in self._parts:
            if not part.blend:
                draw(part)
        gl.glDisable(GL_POLYGON_OFFSET_FILL)

        blended = [part for part in self._parts if part.blend]
        if blended:
            gl.glEnable(GL_BLEND)
            gl.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA)
            gl.glDepthMask(False)
            for part in blended:
                draw(part)
            gl.glDepthMask(True)
            gl.glDisable(GL_BLEND)

        if options["wireframe"]:
            gl.glEnable(GL_BLEND)
            gl.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA)
            gl.glDepthFunc(GL_LEQUAL)
            gl.glPolygonMode(GL_FRONT_AND_BACK, GL_LINE)
            program.setUniformValue("uFlat", True)
            program.setUniformValue("uFlatColor", QVector4D(*WIRE_COLOUR))
            for part in self._parts:
                draw(part, flat=True)
            gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL)
            gl.glDepthFunc(GL_LESS)
            gl.glDisable(GL_BLEND)
        program.release()

        lines = self._lines
        lines.bind()
        lines.setUniformValue("uProj", projection)
        lines.setUniformValue("uMV", model_view)
        lines.setUniformValue("uPoint", 1.0)
        if options["grid"] and self._grid is not None:
            gl.glEnable(GL_BLEND)
            gl.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA)
            lines.setUniformValue("uColor", QVector4D(*GRID_COLOUR))
            self._grid[0].bind()
            gl.glDrawArrays(GL_LINES, 0, self._grid[2])
            self._grid[0].release()
            gl.glDisable(GL_BLEND)
        if options["skeleton"] and self._skeleton is not None and model.bone_parents:
            data, line_vertices, joints = self._skeleton_data()
            vao, vbo = self._skeleton
            vbo.bind()
            vbo.allocate(data, len(data))
            vbo.release()
            gl.glDisable(GL_DEPTH_TEST)   # скелет виден сквозь модель
            gl.glEnable(GL_PROGRAM_POINT_SIZE)
            lines.setUniformValue("uColor", QVector4D(*SKELETON_COLOUR))
            vao.bind()
            if line_vertices:
                gl.glDrawArrays(GL_LINES, 0, line_vertices)
            lines.setUniformValue("uPoint", 5.0)
            gl.glDrawArrays(GL_POINTS, line_vertices, joints)
            vao.release()
            gl.glEnable(GL_DEPTH_TEST)
        lines.release()

    # -- мышь и меню ------------------------------------------------------------

    def mousePressEvent(self, event) -> None:  # noqa: N802 - именование Qt
        point = event.position()
        self._drag = (point.x(), point.y(), event.button())

    def mouseMoveEvent(self, event) -> None:  # noqa: N802 - именование Qt
        if self._drag is None:
            return
        point = event.position()
        dx, dy = point.x() - self._drag[0], point.y() - self._drag[1]
        button = self._drag[2]
        shift = bool(event.modifiers() & Qt.KeyboardModifier.ShiftModifier)
        if button == Qt.MouseButton.MiddleButton or (button == Qt.MouseButton.LeftButton and shift):
            self.camera.pan(dx, dy)
        elif button == Qt.MouseButton.LeftButton:
            self.camera.rotate(dx, dy)
        self._drag = (point.x(), point.y(), button)
        self.update()

    def mouseReleaseEvent(self, _event) -> None:  # noqa: N802 - именование Qt
        self._drag = None

    def mouseDoubleClickEvent(self, _event) -> None:  # noqa: N802 - именование Qt
        self.reset_camera()

    def wheelEvent(self, event) -> None:  # noqa: N802 - именование Qt
        self.camera.zoom(1 / 1.15 if event.angleDelta().y() > 0 else 1.15)
        self.update()

    def contextMenuEvent(self, event) -> None:  # noqa: N802 - именование Qt
        menu = QMenu(self)
        for key, title in (("textures", tr("Textures")), ("normal_maps", tr("Normal maps")),
                           ("wireframe", tr("Wireframe")), ("skeleton", tr("Skeleton")),
                           ("grid", tr("Grid"))):
            action = QAction(title, menu, checkable=True)
            action.setChecked(bool(self.options[key]))
            action.toggled.connect(lambda on, name=key: self.set_option(name, bool(on)))
            menu.addAction(action)
        menu.addSeparator()
        for view, title in ((VIEW_LIT, tr("Lit")), (VIEW_UNLIT, tr("Unlit")),
                            (VIEW_NORMALS, tr("Normals")), (VIEW_NORMAL_MAP, tr("Normal map"))):
            action = QAction(title, menu, checkable=True)
            action.setChecked(self.options["view"] == view)
            action.triggered.connect(lambda _on, value=view: self.set_option("view", value))
            menu.addAction(action)
        menu.addSeparator()
        menu.addAction(tr("Reset camera"), self.reset_camera)
        menu.exec(event.globalPos())


def pack_floats(values) -> bytes:
    """Список float в байты - для тестов и отладки."""
    return struct.pack("<%df" % len(values), *values)
