"""Предпросмотр .ogf: показать модель до того, как её применят.

Без движка и без OpenGL. Оказалось, что этого и не нужно: позиции вершин в
.ogf лежат уже в пространстве модели, так что от файла до картинки — поворот,
отсев задних граней, сортировка по глубине и заливка многоугольников. Всё это
делает обычный QPainter.

Геометрия берётся из xrPreview.dll. Питоновский разбор (sdk/ogf.py) UV не
отдавал: раскладка вершин в скиненной модели зависит от числа костных связей,
и брать смещение наугад нельзя. В библиотеке она сверена со структурами
движка, поэтому здесь появилась настоящая развёртка вместо среднего цвета
части. Если DLL нет — C++ не пересобран, у пользователя обновился только
питон — откатываемся на прежний парсер и прежний средний цвет: превью должно
открываться и без сборки, просто без текстур.

Анимации библиотека отдаёт вместе с моделью: у сталкера их две с половиной
тысячи, поэтому список сделан с поиском по подстроке, а не простым
выпадающим. Пока анимация играет, рисуется грубый набор граней — по той же
причине, по которой он рисуется при вращении.

Треугольников в моделях до девяноста тысяч, и рисовать их все незачем: на
превью в двести пикселей силуэт от шести тысяч и от девяноста неразличим, а
считается первый за шесть миллисекунд вместо пятидесяти. Поэтому грани
прореживаются равномерно — не первые N, а каждая k-я, иначе от модели остался
бы один рукав.
"""

from __future__ import annotations

import math
import threading
from pathlib import Path

from PyQt6.QtCore import QObject, QPointF, Qt, QTimer, pyqtSignal
from PyQt6.QtGui import (QBrush, QColor, QImage, QLinearGradient, QPainter, QPen,
                         QPolygonF, QTransform)
from PyQt6.QtWidgets import (QComboBox, QHBoxLayout, QPushButton, QVBoxLayout,
                             QWidget)

from . import dds, ogf
from .i18n import tr
from .widgets import searchable

# Два потолка, а не один. Проекция считается на КАЖДУЮ перерисовку, а не один
# раз на модель: поворот мышью — это поток кадров, и шестьдесят тысяч граней в
# питоновском цикле превращают его в слайд-шоу. Поэтому пока модель крутят,
# рисуется грубый набор, а как отпустили — полный. Стоя модель разглядывают
# долго, крутят секунду, и терять детали стоит только на эту секунду.
TRIANGLE_BUDGET = 24000
TRIANGLE_BUDGET_DRAG = 4000
LIGHT = (-0.4, 0.6, -0.7)   # направление света в пространстве камеры

# Тридцать кадров в секунду, а не шестьдесят: на кадр приходится пересборка
# вершин из позы плюс проекция, и запас надёжнее лишней плавности.
PLAY_INTERVAL = 33

# Текстуры S.T.A.L.K.E.R. тёмные сами по себе — их считает движок с освещением
# и тонмаппингом, которых здесь нет. Средний цвет комбинезона выходит (49,50,48),
# и модель на экране была почти чёрной. Поэтому яркость подтягивается к этому
# потолку. Коэффициент считается ОДИН раз на часть модели, по её среднему
# цвету, и применяется ко всем её граням: нормируй мы каждую грань отдельно,
# все они вышли бы одной яркости и рисунок текстуры пропал бы — ради него всё
# и затевалось.
COLOUR_TARGET = 205
AMBIENT = 0.45   # нижняя граница затенения: ниже неё грань уже не читается

# Ниже этого разброса затенения по грани градиент не строится: на плоском
# участке он дал бы ту же заливку, но с тремя лишними объектами Qt на каждый
# треугольник, а их тут десятки тысяч.
SHADE_STEP = 0.03

# Средний цвет части берётся сеткой мелких проб по всей площади: 3x3 квадрата
# по 32 пикселя. Один квадрат из угла врал — у головы там оказались волосы, у
# комбинезона фон атласа. Нужен он теперь не как цвет модели, а как опора для
# яркости и как запасной вариант, когда текстуры нет.
SWATCH = 32
SWATCH_GRID = 3

# Текстура раскладывается в маленькую сетку, и цвет берётся на грань — из
# середины её треугольника на развёртке. Треугольник на превью в двести
# пикселей занимает доли пикселя, так что цвет на грань визуально неотличим от
# попиксельной выборки, а стоит одно обращение к списку вместо аффинного
# преобразования с текстурной кистью на каждый треугольник. Сетка снимается
# через dds.thumbnail: он берёт по опорному цвету с блока DXT, не распаковывая
# индексы, и на атласе 2048x2048 это сотые доли секунды.
TEXTURE_GRID = 128

# Стоячая модель рисуется по-настоящему: текстура натягивается на каждую
# грань аффинной кистью, а затенение по Гуро накладывается умножением. Это
# картинка того же качества, что даёт движок без освещения, но стоит двух
# рисований на грань с кистью и преобразованием на каждой - секунды в
# питоновском цикле. Поэтому она считается в фоновом потоке в картинку, а
# виджет тем временем показывает быстрый вариант и подменяет его, когда
# картинка готова. Текстура для кисти - уменьшенная копия атласа: по опорному
# цвету на блок DXT, 2048 → 512, детали остаются, распаковка - доли секунды.
TEXTURE_IMAGE = 512
TRIANGLE_BUDGET_TEXTURED = 16000

_LIBRARY = None
_LIBRARY_TRIED = False


def _library():
    """xrPreview.dll, если она собрана. Ищется один раз на процесс.

    Молча не откатываемся: без библиотеки не будет текстур, и причину стоит
    увидеть в консоли, а не гадать, почему превью серое.
    """
    global _LIBRARY, _LIBRARY_TRIED
    if _LIBRARY_TRIED:
        return _LIBRARY
    _LIBRARY_TRIED = True
    try:
        import xray_preview

        from . import settings as app_settings

        bin_dir = app_settings.bin_dir(app_settings.open_settings())  # net754
        if bin_dir:
            _LIBRARY = xray_preview.Library.instance(bin_dir)
    except Exception as error:
        print(f"model_preview: xrPreview недоступна, превью без текстур: {error}")
        _LIBRARY = None
    return _LIBRARY


class _RenderDone(QObject):
    """Мост из фонового потока в виджет: сигнал доставляется очередью Qt."""
    ready = pyqtSignal(object, object)


class _RenderJob:
    """Текстурированная картинка одного вида. Живёт в своём потоке.

    Всё, что нужно, берётся при создании: списки вершин и граней виджет не
    меняет, пока модель стоит, а стоячая - единственная, для которой картинка
    считается. Результат уходит сигналом; устаревший (вид сменился) виджет
    выбросит по ключу.
    """

    def __init__(self, *, key, width, height, yaw, pitch, zoom, bbox, vertices,
                 normals, uvs, defs, mesh_textures, textures_root, images,
                 images_lock, done) -> None:
        self.key, self.width, self.height = key, width, height
        self.yaw, self.pitch, self.zoom = yaw, pitch, zoom
        self.bbox = bbox
        self.vertices, self.normals, self.uvs = vertices, normals, uvs
        self.defs, self.mesh_textures = defs, mesh_textures
        self.textures_root = textures_root
        self.images, self.images_lock = images, images_lock
        self.done = done

    def run(self) -> None:
        try:
            image = self._render()
        except Exception as error:   # поток не должен умирать молча
            print(f"model_preview: textured render: {error}")
            return
        self.done.ready.emit(self.key, image)

    # -- текстуры ------------------------------------------------------------

    def _image(self, texture: str, gain: float):
        """Уменьшенный атлас как QImage с уже поднятой яркостью.

        Кисть умеет только умножать (затенение), поднять яркость ей нечем,
        поэтому она поднимается в самих пикселях - таблицей через
        bytes.translate, это C-скорость. Кэш общий с виджетом: части одной
        модели и разные модели одной фракции делят атласы.
        """
        key = (texture.lower(), round(gain, 2))
        with self.images_lock:
            cached = self.images.get(key)
        if cached is not None or key in self.images:
            return cached
        image = None
        try:
            path = self.textures_root / (texture.replace("\\", "/") + ".dds")
            width, height, pixels = dds.thumbnail(path, TEXTURE_IMAGE)
            if width > 0 and height > 0:
                if gain > 1.001:
                    table = bytes(min(255, int(i * gain)) for i in range(256))
                    pixels = pixels.translate(table)
                image = (QImage(pixels, width, height, width * 4,
                                QImage.Format.Format_RGBA8888).copy(), width, height)
        except (OSError, ValueError):
            image = None
        with self.images_lock:
            self.images[key] = image
        return image

    # -- кадр ------------------------------------------------------------------

    def _render(self):
        width, height = self.width, self.height
        image = QImage(width, height, QImage.Format.Format_RGB32)
        image.fill(QColor(26, 26, 30))

        low, high = self.bbox
        centre = tuple((low[i] + high[i]) / 2 for i in range(3))
        size = max(high[i] - low[i] for i in range(3)) or 1.0
        scale = min(width, height) * 0.42 * self.zoom / size
        ox, oy = width / 2, height / 2
        cy, sy = math.cos(self.yaw), math.sin(self.yaw)
        cp, sp = math.cos(self.pitch), math.sin(self.pitch)

        def to_camera(v):
            x, y, z = v[0] - centre[0], v[1] - centre[1], v[2] - centre[2]
            x, z = x * cy + z * sy, -x * sy + z * cy
            y, z = y * cp - z * sp, y * sp + z * cp
            return x, y, z

        def shade_of(n):
            x, y, z = n
            x, z = x * cy + z * sy, -x * sy + z * cy
            y, z = y * cp - z * sp, y * sp + z * cp
            return max(AMBIENT, min(1.0, (x * LIGHT[0] + y * LIGHT[1] + z * LIGHT[2])
                                    * 0.5 + 0.62))

        textures = [self._image(texture, gain) if texture else None
                    for texture, gain in self.mesh_textures]
        vertices, normals, uvs = self.vertices, self.normals, self.uvs

        step = max(1, len(self.defs) // TRIANGLE_BUDGET_TEXTURED)
        faces = []
        for m, a, b, c, colour in self.defs[::step]:
            pa, pb, pc = to_camera(vertices[m][a]), to_camera(vertices[m][b]), to_camera(vertices[m][c])
            ux, uy = pb[0] - pa[0], pb[1] - pa[1]
            vx, vy = pc[0] - pa[0], pc[1] - pa[1]
            cross = ux * vy - uy * vx
            if cross <= 0:
                continue
            screen = ((ox + pa[0] * scale, oy - pa[1] * scale),
                      (ox + pb[0] * scale, oy - pb[1] * scale),
                      (ox + pc[0] * scale, oy - pc[1] * scale))
            na, nb, nc = normals[m][a], normals[m][b], normals[m][c]
            if na is None:
                shades = None
            else:
                shades = (shade_of(na), shade_of(nb), shade_of(nc))
            faces.append((pa[2] + pb[2] + pc[2], m, a, b, c, colour, screen, shades))
        faces.sort(key=lambda row: row[0])

        painter = QPainter(image)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, False)
        for _depth, m, a, b, c, colour, screen, shades in faces:
            (ax, ay), (bx, by), (cx, cy2) = screen
            polygon = QPolygonF([QPointF(ax, ay), QPointF(bx, by), QPointF(cx, cy2)])
            texture = textures[m]
            mapping = None
            if texture is not None:
                mapping = self._mapping(texture, uvs[m][a], uvs[m][b], uvs[m][c], screen)

            painter.setCompositionMode(QPainter.CompositionMode.CompositionMode_SourceOver)
            if mapping is None:
                # Без текстуры или вырожденная развёртка - цвет грани, как в
                # быстром варианте, но с затенением ниже.
                brush = QBrush(QColor(*colour))
            else:
                brush = QBrush(texture[0])
                brush.setTransform(mapping)
            painter.setBrush(brush)
            painter.setPen(QPen(brush, 1))
            painter.drawPolygon(polygon)

            if shades is None:
                continue
            sa, sb, sc = shades
            if max(shades) - min(shades) < SHADE_STEP:
                level = int(255 * (sa + sb + sc) / 3.0)
                if level >= 253:
                    continue
                fill = QBrush(QColor(level, level, level))
            else:
                axis = ModelPreview._gradient_axis(*screen, sa, sb, sc)
                if axis is None:
                    level = int(255 * (sa + sb + sc) / 3.0)
                    fill = QBrush(QColor(level, level, level))
                else:
                    start, end, s_start, s_end = axis
                    gradient = QLinearGradient(QPointF(*start), QPointF(*end))
                    l0, l1 = int(255 * s_start), int(255 * s_end)
                    gradient.setColorAt(0.0, QColor(l0, l0, l0))
                    gradient.setColorAt(1.0, QColor(l1, l1, l1))
                    fill = QBrush(gradient)
            painter.setCompositionMode(QPainter.CompositionMode.CompositionMode_Multiply)
            painter.setBrush(fill)
            painter.setPen(QPen(fill, 1))
            painter.drawPolygon(polygon)
        painter.end()
        return image

    @staticmethod
    def _mapping(texture, uv0, uv1, uv2, screen):
        """Аффинное преобразование текстура → экран по трём вершинам.

        Три пары точек задают аффинную карту однозначно; кисть с ней кладёт
        текстуру на грань как GPU без перспективной коррекции - для превью в
        двести пикселей разница невидима. Повтор за пределами [0,1] кисть даёт
        сама: текстурная кисть замощает плоскость. Строки картинки идут сверху
        вниз, как и v в Direct3D, переворачивать нечего.
        """
        _image, w, h = texture
        tu0, tv0 = uv0[0] * w, uv0[1] * h
        du1, dv1 = uv1[0] * w - tu0, uv1[1] * h - tv0
        du2, dv2 = uv2[0] * w - tu0, uv2[1] * h - tv0
        det = du1 * dv2 - du2 * dv1
        if abs(det) < 1e-6:
            return None
        (x0, y0), (x1, y1), (x2, y2) = screen
        dx1, dy1, dx2, dy2 = x1 - x0, y1 - y0, x2 - x0, y2 - y0
        m11 = (dx1 * dv2 - dx2 * dv1) / det
        m21 = (du1 * dx2 - du2 * dx1) / det
        m12 = (dy1 * dv2 - dy2 * dv1) / det
        m22 = (du1 * dy2 - du2 * dy1) / det
        dx = x0 - m11 * tu0 - m21 * tv0
        dy = y0 - m12 * tu0 - m22 * tv0
        return QTransform(m11, m12, m21, m22, dx, dy)


class ModelPreview(QWidget):
    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self._model = None
        self._faces: list = []
        self._error = ""
        self._yaw = 0.5
        self._pitch = 0.1
        self._zoom = 1.0
        self._drag: tuple[int, int] | None = None
        self._textures: Path | None = None
        self._coarse: list = []
        self._grids: dict = {}

        # Грани хранятся описаниями — часть, три номера вершин и цвет, — а не
        # готовыми координатами. При анимации вершины меняются каждый кадр, а
        # цвет и отбор граней остаются: пересобирать надо только координаты.
        self._defs: list = []
        self._defs_coarse: list = []
        self._vertices: list = []
        self._normals: list = []

        self._motion = -1
        self._time = 0.0
        self._playing = False

        # Текстурированная картинка стоячей модели и ключ вида, для которого
        # она посчитана. Поворот, приближение, поза, размер окна - любой из них
        # меняет ключ, и картинка считается заново в фоне.
        self._uvs: list = []
        self._mesh_textures: list = []
        self._images: dict = {}
        self._images_lock = threading.Lock()
        self._settled_image: QImage | None = None
        self._settled_key = None
        self._render_key = None
        self._generation = 0
        self._done = _RenderDone()
        self._done.ready.connect(self._on_rendered)

        # Пока крутят или приближают, рисуем грубо. Возврат к деталям — по
        # таймеру молчания: колесо крутят очередями, и переключаться на полный
        # набор между щелчками значило бы подвешивать окно на каждом из них.
        self._settle = QTimer(self)
        self._settle.setSingleShot(True)
        self._settle.setInterval(200)
        self._settle.timeout.connect(self.update)

        self._play = QTimer(self)
        self._play.setInterval(PLAY_INTERVAL)
        self._play.timeout.connect(self._advance)

        # Список анимаций и кнопка поверх картинки, снизу. Модель нарисована
        # по центру с запасом у краёв, так что полоса в двадцать пять пикселей
        # её не закрывает, зато не требует места от панели, которая нас
        # разместила: обе панели кладут превью одним виджетом.
        self._motions = searchable(QComboBox())
        self._motions.lineEdit().setPlaceholderText(tr("filter animations"))
        self._motions.currentIndexChanged.connect(self._motion_chosen)

        # Кнопки «Играть» здесь нет намеренно. Выбрал анимацию — она играет;
        # отдельное нажатие ничего не решает, потому что других намерений у
        # выбора анимации не бывает. Остановка — это возврат к «без анимации».
        row = QHBoxLayout()
        row.setContentsMargins(0, 0, 0, 0)
        row.addWidget(self._motions, 1)
        self._controls_row = row

        self._controls = QWidget(self)
        self._controls.setLayout(row)
        self._controls.setVisible(False)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(4, 4, 4, 4)
        layout.addStretch(1)
        layout.addWidget(self._controls)

        # net1404: рисование на OpenGL (sdk/model_view_gl.py) - уровень картинки gmv. Окно создаётся
        # при первой модели, которая это умеет (нужна xrPreview.dll с данными для GPU). Не вышло -
        # старая DLL, нет OpenGL 4.1, не собрался шейдер - остаёмся на QPainter, как раньше.
        self._gl = None
        self._gl_broken = False
        self._gl_active = False

        self.setMinimumSize(180, 220)
        self.setToolTip(tr("Drag to turn, wheel to zoom"))

    # -- данные ------------------------------------------------------------

    # -- OpenGL (net1404) ----------------------------------------------------

    def _gl_view(self):
        """Окно OpenGL или None, если им пользоваться нельзя."""
        if self._gl_broken:
            return None
        if self._gl is None:
            try:
                from .model_view_gl import ModelViewGL

                view = ModelViewGL(self)
                view.failed.connect(self._gl_failed)
                view.setToolTip(tr("Drag to turn, Shift+drag to move, wheel to zoom, right click for options"))
                self.layout().insertWidget(0, view, 1)
                view.hide()
                self._gl = view
            except Exception as error:
                print(f"model_preview: OpenGL недоступен, предпросмотр на QPainter: {error}")
                self._gl_broken = True
                return None
        return self._gl

    def _gl_show(self, on: bool) -> None:
        """Показать окно OpenGL вместо картинки QPainter или вернуть её."""
        self._gl_active = bool(on)
        if self._gl is None:
            return
        self._gl.setVisible(self._gl_active)
        # Пружина делит высоту с окном OpenGL - пока оно показано, места ей не нужно.
        self.layout().setStretch(1, 0 if self._gl_active else 1)
        self._play.setInterval(16 if self._gl_active else PLAY_INTERVAL)

    def _gl_failed(self, error: str) -> None:
        """Контекст или шейдеры не поднялись: дальше работаем по-старому."""
        print(f"model_preview: OpenGL не заработал, предпросмотр на QPainter: {error}")
        self._gl_broken = True
        self._gl_show(False)
        if self._model is not None:
            self._prepare()
            self._apply_pose()
            self.update()

    def clear(self) -> None:
        self._close_model()
        self._faces, self._coarse, self._error = [], [], ""
        self._defs, self._defs_coarse, self._vertices = [], [], []
        self._fill_motions()
        self.update()

    def _close_model(self) -> None:
        """Модель из библиотеки держит хэндл в C++ — его надо отдать."""
        self._halt()
        if self._gl is not None:
            self._gl.set_model(None)   # окно держит модель и зовёт её в кадре - отдаём до закрытия
        self._gl_show(False)
        self._generation += 1   # картинки, которые ещё считаются, - выбросить
        self._settled_image, self._settled_key, self._render_key = None, None, None
        close = getattr(self._model, "close", None)
        if close is not None:
            try:
                close()
            except Exception:
                pass
        self._model = None

    def show_model(self, path) -> bool:
        path = Path(path)
        if not path.suffix:
            path = path.with_suffix(".ogf")

        self._close_model()
        model, error = self._load(path)
        if model is None:
            self._faces, self._coarse = [], []
            self._error = error
            self.update()
            return False

        self._model = model
        self._error = ""
        view = self._gl_view() if getattr(model, "gpu", False) else None
        if view is not None:
            # Модель целиком в видеопамяти: списки граней для QPainter не нужны.
            self._faces, self._coarse, self._defs, self._defs_coarse = [], [], [], []
            view.set_model(model, self._textures)
            self._gl_show(True)
        else:
            self._prepare()
        self._fill_motions()
        self.update()
        return True

    def _load(self, path: Path):
        """Сначала библиотека — она даёт UV; при её отсутствии старый разбор."""
        library = _library()
        if library is not None:
            try:
                return library.open(path, self._meshes_root(path)), ""
            except Exception as error:
                print(f"model_preview: {path.name}: {error}")
        try:
            return ogf.read(path), ""
        except ogf.OgfError as error:
            return None, str(error)

    @staticmethod
    def _meshes_root(path: Path):
        """Корень meshes: пути к внешним .omf и дочерним моделям записаны
        внутри .ogf относительно него, сам по себе файл их не находит."""
        for parent in path.parents:
            if parent.name.lower() == "meshes":
                return parent
        return None

    def set_textures_root(self, root) -> None:
        """Где искать .dds. Это `gamedata/textures` набора ресурсов."""
        self._textures = Path(root) if root else None
        self._grids = {}
        with self._images_lock:
            self._images.clear()

    def _prepare(self) -> None:
        """Отбор граней и цвет — один раз на модель.

        Цвет грани зависит от развёртки, а она от позы не зависит: при смене
        кадра меняются только координаты вершин. Поэтому здесь считается всё
        дорогое — выборка из текстуры и прореживание, — а на кадр остаётся
        сборка координат в `_rebuild`.
        """
        self._defs, self._vertices, self._normals = [], [], []
        self._uvs, self._mesh_textures = [], []
        self._settled_image, self._settled_key = None, None
        model = self._model
        if model is None:
            self._faces, self._coarse, self._defs_coarse = [], [], []
            return

        total = max(1, model.triangle_count)
        step = max(1, total // TRIANGLE_BUDGET)

        for number, mesh in enumerate(model.meshes):
            vertices, normals, uvs, triangles = self._mesh_arrays(mesh)
            self._vertices.append(vertices)
            # Массив нормалей держим той же длины даже когда их нет: так грань
            # разбирается без ветвления по каждому мешу, а отсутствие нормали
            # проверяется один раз на грань уже в проекции.
            self._normals.append(normals if normals is not None
                                 else [None] * len(vertices))
            average = self._mesh_colour(mesh)
            gain = self._gain(average)
            plain = self._brighten(average)
            grid = self._grid(getattr(mesh, "texture", "")) if uvs else None
            self._uvs.append(uvs)
            self._mesh_textures.append(
                (getattr(mesh, "texture", "") if (uvs and grid is not None) else "", gain))

            for a, b, c in triangles[::step]:
                if grid is None:
                    colour = plain
                else:
                    # Проба берётся в КАЖДОЙ вершине и усредняется, а не одна в
                    # середине развёртки. Соседние грани делят ребро, то есть
                    # две пробы из трёх, и их цвета расходятся заметно меньше -
                    # мозаика из одноцветных треугольников тем и держалась, что
                    # каждая грань бралась независимо.
                    #
                    # Усредняем именно ПРОБЫ, а не координаты: на стыке
                    # повторяющейся текстуры середина отрезка между 0.98 и 0.02
                    # попадает в середину атласа, где лежит что угодно.
                    red = green = blue = 0
                    for index in (a, b, c):
                        tr_, tg, tb = self._texel(grid, uvs[index][0], uvs[index][1])
                        red += tr_
                        green += tg
                        blue += tb
                    colour = (min(255, int(red / 3.0 * gain)),
                              min(255, int(green / 3.0 * gain)),
                              min(255, int(blue / 3.0 * gain)))
                self._defs.append((number, a, b, c, colour))

        # Грубый набор для вращения и проигрывания: каждая k-я из отобранных.
        step = max(1, len(self._defs) // TRIANGLE_BUDGET_DRAG)
        self._defs_coarse = self._defs[::step]
        self._rebuild(full=True)

    def _rebuild(self, full: bool) -> None:
        """Собрать координаты граней из текущих вершин.

        Пока анимация играет, полный набор не собирается: всё равно рисуется
        грубый, а двадцать четыре тысячи кортежей на кадр — это те же
        потерянные кадры, из-за которых грубый набор и появился. Полный
        досчитывается один раз, когда проигрывание остановили.
        """
        if self._gl_active:
            return   # рисует видеокарта, грани не собираются
        vertices, normals = self._vertices, self._normals
        self._coarse = [(vertices[m][a], vertices[m][b], vertices[m][c],
                         normals[m][a], normals[m][b], normals[m][c], colour)
                        for m, a, b, c, colour in self._defs_coarse]
        if full:
            self._faces = [(vertices[m][a], vertices[m][b], vertices[m][c],
                            normals[m][a], normals[m][b], normals[m][c], colour)
                           for m, a, b, c, colour in self._defs]

    # -- анимация ----------------------------------------------------------

    def _fill_motions(self) -> None:
        """Наполнить список анимациями модели.

        Список прячется целиком, когда анимаций нет: у ящика или у дерева их
        не бывает, и пустая полоса под ними только занимала бы место.
        """
        self._halt()
        self._motion, self._time = -1, 0.0

        self._motions.blockSignals(True)
        self._motions.clear()
        self._motions.addItem(tr("bind pose"), -1)
        motions = list(getattr(self._model, "motions", None) or [])
        for motion in motions:
            self._motions.addItem(motion.name, motion.index)
        self._motions.setCurrentIndex(0)
        self._motions.blockSignals(False)

        self._controls.setVisible(bool(motions))

    def motion_name(self) -> str:
        """Имя выбранной анимации; пусто для позы привязки."""
        data = self._motions.currentData()
        if data is None or int(data) < 0:
            return ""
        return self._motions.currentText()

    def add_control(self, widget) -> None:
        """Поставить кнопку в ту же полосу, где список анимаций.

        Панель, которая нас разместила, хочет действие «применить к живому
        персонажу» рядом с выбором - там, где на него смотрят, - а не в отдельной
        коробке ниже, где его искали. Полоса показывается и прячется вместе со
        списком: без анимаций применять нечего.
        """
        self._controls_row.addWidget(widget)

    def _motion_chosen(self, row: int) -> None:
        data = self._motions.itemData(row)
        self._motion = -1 if data is None else int(data)
        self._time = 0.0
        if self._motion < 0:
            self._halt()
        elif not self._playing:
            self._playing = True
            self._play.start()
        self._apply_pose()
        self.update()

    def _halt(self) -> None:
        """Просто остановить часы, ничего не пересобирая."""
        if not self._playing:
            return
        self._playing = False
        self._play.stop()

    def _stop_play(self) -> None:
        """Остановиться и вернуть детали.

        Полный набор граней при проигрывании не пересобирался, поэтому на
        остановке он устарел на все проигранные кадры — досчитываем, иначе
        модель прыгнула бы в позу, с которой начали.

        Там, где сразу за остановкой всё равно идёт пересборка — смена модели,
        возврат к исходной позе — зовётся `_halt`: досчитывать набор, который
        через мгновение выбросят, это те же двадцать четыре тысячи кортежей
        впустую.
        """
        if not self._playing:
            return
        self._halt()
        self._rebuild(full=True)

    def _advance(self) -> None:
        if self._model is None or self._motion < 0:
            self._stop_play()
            return
        self._time += self._play.interval() / 1000.0
        self._apply_pose()
        self.update()

    def _apply_pose(self) -> None:
        """Поставить модель в позу и пересобрать грани.

        Время библиотека заворачивает сама, поэтому здесь его достаточно
        копить. Модель из старого парсера поз не умеет — тогда список анимаций
        и не показан, но проверка дешевле, чем разбираться потом.
        """
        model = self._model
        if self._gl_active:
            # Кости считает библиотека прямо в кадре, вершины скиннит шейдер.
            self._gl.set_pose(self._motion, self._time)
            return
        pose = getattr(model, "pose", None)
        if pose is None:
            return
        try:
            pose(self._motion, self._time)
        except Exception as error:
            print(f"model_preview: поза {self._motion}: {error}")
            self._stop_play()
            return

        for number, mesh in enumerate(model.meshes):
            flat = list(mesh.positions)
            self._vertices[number] = [(flat[i], flat[i + 1], flat[i + 2])
                                      for i in range(0, len(flat), 3)]
            # Нормали поза меняет так же, как вершины: библиотека скиннит и их.
            flat = list(mesh.normals)
            self._normals[number] = [(flat[i], flat[i + 1], flat[i + 2])
                                     for i in range(0, len(flat), 3)]
        self._rebuild(full=not self._playing)

    @staticmethod
    def _mesh_arrays(mesh):
        """Вершины, UV и треугольники в одном виде для обеих реализаций.

        У питоновского разбора UV нет — возвращаем None, и часть рисуется
        средним цветом, как и раньше.
        """
        if hasattr(mesh, "triangles"):
            return mesh.vertices, getattr(mesh, "normals", None) or None, None, mesh.triangles

        # xray_preview.Mesh отдаёт плоские ctypes-массивы. Разворачиваем их
        # один раз на модель: обращение к ctypes-массиву в питоновском цикле
        # заметно дороже, чем к списку, а цикл здесь на десятки тысяч граней.
        flat = list(mesh.positions)
        vertices = [(flat[i], flat[i + 1], flat[i + 2])
                    for i in range(0, len(flat), 3)]
        flat = list(mesh.normals)
        normals = [(flat[i], flat[i + 1], flat[i + 2])
                   for i in range(0, len(flat), 3)]
        flat = list(mesh.uvs)
        uvs = [(flat[i], flat[i + 1]) for i in range(0, len(flat), 2)]
        flat = list(mesh.indices)
        triangles = [(flat[i], flat[i + 1], flat[i + 2])
                     for i in range(0, len(flat), 3)]
        return vertices, normals, uvs, triangles

    def _grid(self, texture: str):
        """Уменьшенная копия текстуры части. Кэш на модель: части делят атласы."""
        if not texture or self._textures is None:
            return None
        key = texture.lower()
        if key in self._grids:
            return self._grids[key]

        path = self._textures / (texture.replace("\\", "/") + ".dds")
        grid = None
        try:
            width, height, pixels = dds.thumbnail(path, TEXTURE_GRID)
            if width > 0 and height > 0:
                grid = (width, height, pixels)
        except (OSError, ValueError):
            grid = None
        self._grids[key] = grid
        return grid

    @staticmethod
    def _texel(grid, u: float, v: float) -> tuple[int, int, int]:
        """Цвет из сетки по координатам развёртки.

        UV в моделях регулярно выходят за [0,1] — так задан повтор текстуры,
        поэтому координата заворачивается, а не обрезается: обрезка размазала
        бы весь повторяющийся участок в одну кромку атласа.

        Строки идут сверху вниз, и v=0 — верх картинки: это соглашение
        Direct3D, в котором игра и сделана, переворачивать не нужно.
        """
        width, height, pixels = grid
        x = int((u % 1.0) * width)
        y = int((v % 1.0) * height)
        if x >= width:
            x = width - 1
        if y >= height:
            y = height - 1
        i = (y * width + x) * 4
        return pixels[i], pixels[i + 1], pixels[i + 2]

    @staticmethod
    def _flat(base, shade) -> QColor:
        return QColor(min(255, int(base[0] * shade)),
                      min(255, int(base[1] * shade)),
                      min(255, int(base[2] * shade)))

    @staticmethod
    def _gradient_axis(p0, p1, p2, s0, s1, s2):
        """Ось, вдоль которой затенение растёт, и его значения на её концах.

        Барицентрическая интерполяция скаляра по треугольнику — аффинная
        функция экранных координат, а её линейный градиент воспроизводит ТОЧНО.
        Значит это не приближение к затенению по Гуро, а оно само, просто
        нарисованное средствами QPainter: своего растеризатора здесь нет и
        numpy в окружении тоже нет.

        Ищем вектор g, для которого приращение затенения вдоль ребра равно
        скалярному произведению ребра на g. Ось — направление g; концы ставим
        на крайние значения ПО ЭТОЙ ГРАНИ. Растяни мы их дальше, цвет на конце
        упёрся бы в 255, и наклон внутри грани перестал бы быть верным.

        None — грань вырождена на экране или затенение на ней постоянно.
        """
        e1x, e1y = p1[0] - p0[0], p1[1] - p0[1]
        e2x, e2y = p2[0] - p0[0], p2[1] - p0[1]
        det = e1x * e2y - e1y * e2x
        if abs(det) < 1e-9:
            return None

        d1, d2 = s1 - s0, s2 - s0
        gx = (d1 * e2y - d2 * e1y) / det
        gy = (e1x * d2 - e2x * d1) / det
        length = math.sqrt(gx * gx + gy * gy)
        if length < 1e-6:
            return None

        ux, uy = gx / length, gy / length
        ts = (0.0, e1x * ux + e1y * uy, e2x * ux + e2y * uy)
        low, high = min(ts), max(ts)
        return ((p0[0] + ux * low, p0[1] + uy * low),
                (p0[0] + ux * high, p0[1] + uy * high),
                s0 + low * length,
                s0 + high * length)

    @classmethod
    def _gouraud(cls, base, p0, p1, p2, s0, s1, s2):
        axis = cls._gradient_axis(p0, p1, p2, s0, s1, s2)
        if axis is None:
            return cls._flat(base, (s0 + s1 + s2) / 3.0)
        start, end, s_start, s_end = axis
        gradient = QLinearGradient(QPointF(*start), QPointF(*end))
        gradient.setColorAt(0.0, cls._flat(base, s_start))
        gradient.setColorAt(1.0, cls._flat(base, s_end))
        return QBrush(gradient)

    @staticmethod
    def _gain(colour: tuple[int, int, int]) -> float:
        """Во сколько раз поднять яркость части, чтобы она читалась.

        Нормируем по самому светлому каналу, а не по каждому отдельно:
        поканально серое стало бы белым, а цветное выцвело бы — у бандита
        пропала бы разница между курткой и головой.
        """
        peak = max(colour)
        if peak <= 0:
            return 1.0
        return max(1.0, COLOUR_TARGET / peak)

    @classmethod
    def _brighten(cls, colour: tuple[int, int, int]) -> tuple[int, int, int]:
        gain = cls._gain(colour)
        if gain <= 1.0:
            return colour
        return tuple(min(255, int(channel * gain)) for channel in colour)

    def _mesh_colour(self, mesh) -> tuple[int, int, int]:
        """Средний цвет диффузной текстуры этой части модели.

        Нужен для двух вещей: задать яркость, общую на всю часть (см.
        COLOUR_TARGET), и заменить текстуру целиком, когда её нет на диске или
        модель загрузилась старым парсером без UV.

        Здесь, в отличие от выборки на грань, читается настоящая альфа:
        прозрачное не в счёт, иначе у листвы и ремней половина проб — дырки, и
        усреднение вместе с ними тянет цвет в чёрный.
        """
        fallback = (150, 150, 158)
        texture = getattr(mesh, "texture", "")
        if not texture or self._textures is None:
            return fallback

        path = self._textures / (texture.replace("\\", "/") + ".dds")
        try:
            width, height, _fourcc, _off = dds.header(path)
        except (OSError, ValueError):
            return fallback

        red = green = blue = count = 0
        for row in range(SWATCH_GRID):
            for column in range(SWATCH_GRID):
                x = int(width * (column + 0.5) / SWATCH_GRID) - SWATCH // 2
                y = int(height * (row + 0.5) / SWATCH_GRID) - SWATCH // 2
                try:
                    _w, _h, pixels = dds.decode_rect(path, max(0, x), max(0, y),
                                                     SWATCH, SWATCH)
                except (OSError, ValueError):
                    return fallback

                for i in range(0, len(pixels), 4):
                    if pixels[i + 3] < 128:
                        continue
                    red += pixels[i]
                    green += pixels[i + 1]
                    blue += pixels[i + 2]
                    count += 1

        if not count:
            return fallback
        return (red // count, green // count, blue // count)

    # -- рисование ---------------------------------------------------------

    def _busy(self) -> bool:
        return self._drag is not None or self._settle.isActive() or self._playing

    # -- текстурированная картинка -----------------------------------------

    def _view_key(self):
        return (self._generation, round(self._yaw, 4), round(self._pitch, 4),
                round(self._zoom, 4), self._motion, round(self._time, 3),
                self.width(), self.height())

    def _start_render(self) -> None:
        """Посчитать текстурированную картинку для текущего вида в фоне."""
        if self._textures is None or not any(t for t, _g in self._mesh_textures):
            return
        key = self._view_key()
        if key == self._settled_key or key == self._render_key:
            return
        self._render_key = key
        model = self._model
        job = _RenderJob(
            key=key, width=self.width(), height=self.height(),
            yaw=self._yaw, pitch=self._pitch, zoom=self._zoom,
            bbox=(model.bbox_min, model.bbox_max),
            vertices=self._vertices, normals=self._normals, uvs=self._uvs,
            defs=self._defs, mesh_textures=self._mesh_textures,
            textures_root=self._textures, images=self._images,
            images_lock=self._images_lock, done=self._done)
        threading.Thread(target=job.run, name="preview-render", daemon=True).start()

    def _on_rendered(self, key, image) -> None:
        if key != self._render_key:
            return   # вид успел смениться, картинка устарела
        self._render_key = None
        if key[0] != self._generation:
            return
        self._settled_image, self._settled_key = image, key
        self.update()

    def paintEvent(self, _event):  # noqa: N802 - именование Qt
        painter = QPainter(self)
        painter.fillRect(self.rect(), QColor(26, 26, 30))
        if self._gl_active:
            return   # модель рисует дочернее окно OpenGL

        if self._error:
            painter.setPen(QColor(190, 120, 120))
            painter.drawText(self.rect(), Qt.AlignmentFlag.AlignCenter, self._error)
            return
        if self._model is None:
            painter.setPen(QColor(110, 110, 118))
            painter.drawText(self.rect(), Qt.AlignmentFlag.AlignCenter,
                             tr("no model selected"))
            return

        painter.setRenderHint(QPainter.RenderHint.Antialiasing, False)

        # Стоячая модель - готовой картинкой, если она есть для этого вида;
        # иначе быстрый вариант, а картинка считается в фоне.
        if not self._busy():
            key = self._view_key()
            if self._settled_image is not None and self._settled_key == key:
                painter.drawImage(0, 0, self._settled_image)
                return
            self._start_render()

        for _depth, polygon, fill in self._project():
            # Кисть и перо одного цвета: разный дал бы сетку по швам между
            # гранями, а это и читалось как «модель в артефактах». Для
            # растянутой заливки перо берёт ту же кисть, чтобы шов не выпал из
            # градиента.
            painter.setBrush(fill)
            painter.setPen(QPen(fill, 1) if isinstance(fill, QBrush) else fill)
            painter.drawPolygon(polygon)

    def _project(self):
        model = self._model
        low, high = model.bbox_min, model.bbox_max
        centre = tuple((low[i] + high[i]) / 2 for i in range(3))
        size = max(high[i] - low[i] for i in range(3)) or 1.0

        scale = min(self.width(), self.height()) * 0.42 * self._zoom / size
        ox, oy = self.width() / 2, self.height() / 2

        cy, sy = math.cos(self._yaw), math.sin(self._yaw)
        cp, sp = math.cos(self._pitch), math.sin(self._pitch)

        def to_camera(v):
            x, y, z = v[0] - centre[0], v[1] - centre[1], v[2] - centre[2]
            x, z = x * cy + z * sy, -x * sy + z * cy
            y, z = y * cp - z * sp, y * sp + z * cp
            return x, y, z

        # Пока крутят ИЛИ приближают — грубый набор, иначе полный.
        #
        # Раньше здесь стоял только self._drag, и колесо оставалось на полном
        # наборе: каждый щелчок пересчитывал двадцать четыре тысячи граней в
        # питоновском цикле, отсюда и «зум подвешивает окно». Колесо крутят
        # очередями, поэтому детали возвращаются не сразу, а по таймеру
        # молчания.
        faces = self._coarse if self._busy() else self._faces

        def shade_of(n):
            """Затенение по нормали ВЕРШИНЫ, повёрнутой в пространство камеры.

            Нормаль приходит из библиотеки уже скиненной и единичной, поэтому
            нормировать нечего.
            """
            x, y, z = n
            x, z = x * cy + z * sy, -x * sy + z * cy
            y, z = y * cp - z * sp, y * sp + z * cp
            return max(AMBIENT, min(1.0, (x * LIGHT[0] + y * LIGHT[1] + z * LIGHT[2])
                                    * 0.5 + 0.62))

        # Растяжка затенения по грани стоит трёх объектов Qt на треугольник,
        # поэтому только когда модель стоит: в движении разница не видна, а
        # кадры считаются.
        smooth = not self._busy()

        out = []
        for a, b, c, na, nb, nc, base in faces:
            pa, pb, pc = to_camera(a), to_camera(b), to_camera(c)
            # Отсев задних граней по знаку площади на экране: дешевле, чем
            # считать нормаль, и работает без нормалей вовсе.
            ux, uy = pb[0] - pa[0], pb[1] - pa[1]
            vx, vy = pc[0] - pa[0], pc[1] - pa[1]
            cross = ux * vy - uy * vx
            if cross <= 0:
                continue

            ax, ay = ox + pa[0] * scale, oy - pa[1] * scale
            bx, by = ox + pb[0] * scale, oy - pb[1] * scale
            cx, cy2 = ox + pc[0] * scale, oy - pc[1] * scale
            polygon = QPolygonF([QPointF(ax, ay), QPointF(bx, by), QPointF(cx, cy2)])

            if na is None:
                # Старый питоновский парсер нормалей не даёт - светим по нормали
                # грани, как было раньше. Модель выйдет фасетчатой, но это
                # запасной путь: с библиотекой сюда не попадают.
                nz = cross
                nx = uy * (pc[2] - pa[2]) - (pb[2] - pa[2]) * vy
                ny = (pb[2] - pa[2]) * vx - ux * (pc[2] - pa[2])
                length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
                fill = self._flat(base, max(AMBIENT, min(1.0,
                    (nx * LIGHT[0] + ny * LIGHT[1] + nz * LIGHT[2]) / length * 0.5 + 0.62)))
            else:
                sa, sb, sc = shade_of(na), shade_of(nb), shade_of(nc)
                if not smooth or max(sa, sb, sc) - min(sa, sb, sc) < SHADE_STEP:
                    fill = self._flat(base, (sa + sb + sc) / 3.0)
                else:
                    fill = self._gouraud(base, (ax, ay), (bx, by), (cx, cy2),
                                         sa, sb, sc)

            out.append(((pa[2] + pb[2] + pc[2]), polygon, fill))

        # Дальние первыми: художник рисует задник до переднего плана. Сортировка
        # общая на всю модель, а не по частям: части пересекаются в
        # пространстве (голова внутри капюшона, ремень поверх куртки), и
        # рисовать их по очереди значит показывать капюшон сквозь голову.
        out.sort(key=lambda row: row[0])
        return out

    # -- мышь --------------------------------------------------------------

    def mousePressEvent(self, event):  # noqa: N802 - именование Qt
        point = event.position().toPoint()
        self._drag = (point.x(), point.y())

    def mouseMoveEvent(self, event):  # noqa: N802 - именование Qt
        if self._drag is None:
            return
        point = event.position().toPoint()
        self._yaw += (point.x() - self._drag[0]) * 0.01
        self._pitch = max(-1.4, min(1.4, self._pitch + (point.y() - self._drag[1]) * 0.01))
        self._drag = (point.x(), point.y())
        self.update()

    def mouseReleaseEvent(self, _event):  # noqa: N802 - именование Qt
        self._drag = None

    def wheelEvent(self, event):  # noqa: N802 - именование Qt
        self._zoom = max(0.3, min(6.0, self._zoom *
                                  (1.15 if event.angleDelta().y() > 0 else 1 / 1.15)))
        self._settle.start()
        self.update()
