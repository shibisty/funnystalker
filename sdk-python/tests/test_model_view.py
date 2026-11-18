"""net1404: предпросмотр модели на OpenGL (sdk/model_view_gl.py) и чтение текстур (sdk/dds.py).

    python -m unittest discover -s tests -t .        (из каталога sdk-python; pytest тоже подхватит)

Файлы игры и xrPreview.dll не нужны: текстуры и «модель» собираются в тесте. Тесты рисования
пропускаются, если OpenGL 4.1 в окружении нет (например, сервер без дисплея).
"""

from __future__ import annotations

import array
import ctypes
import math
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from sdk import dds  # noqa: E402


def dds_file(width: int, height: int, *, fourcc: bytes = b"", bits: int = 0, alpha: bool = False,
             mips: int = 1, cube: bool = False, body: bytes | None = None) -> bytes:
    """Собрать .dds: заголовок 128 байт и тело (по умолчанию - нужного размера, из нулей)."""
    head = bytearray(128)
    head[:4] = b"DDS "
    struct.pack_into("<4I", head, 4, 124, 0, height, width)
    struct.pack_into("<I", head, 28, mips)
    flags = 0x4 if fourcc else (0x40 | (0x1 if alpha else 0))
    struct.pack_into("<I4sI", head, 80, flags, fourcc or b"\0\0\0\0", bits)
    struct.pack_into("<4I", head, 92, 0xFF0000, 0xFF00, 0xFF, 0xFF000000 if alpha else 0)
    struct.pack_into("<I", head, 112, 0x200 if cube else 0)
    if body is None:
        size, w, h = 0, width, height
        for _ in range(mips):
            if fourcc:
                size += ((w + 3) // 4) * ((h + 3) // 4) * (8 if fourcc == b"DXT1" else 16)
            else:
                size += w * h * bits // 8
            w, h = max(1, w // 2), max(1, h // 2)
        body = bytes(size)
    return bytes(head) + body


class Files(unittest.TestCase):
    def setUp(self) -> None:
        self._dir = tempfile.TemporaryDirectory()
        self.dir = Path(self._dir.name)

    def tearDown(self) -> None:
        self._dir.cleanup()

    def write(self, name: str, data: bytes) -> Path:
        path = self.dir / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path


class ReadTexture(Files):
    def test_dxt_with_mips(self) -> None:
        for fourcc, block in ((b"DXT1", 8), (b"DXT3", 16), (b"DXT5", 16)):
            with self.subTest(fourcc=fourcc):
                texture = dds.read_texture(self.write("t.dds", dds_file(16, 8, fourcc=fourcc, mips=5)))
                self.assertEqual((texture.width, texture.height, texture.format), (16, 8, fourcc.decode()))
                self.assertEqual([(w, h) for w, h, _ in texture.mips], [(16, 8), (8, 4), (4, 2), (2, 1), (1, 1)])
                self.assertEqual([len(d) for _, _, d in texture.mips], [8 * block, 2 * block, block, block, block])

    def test_uncompressed(self) -> None:
        self.assertEqual(dds.read_texture(self.write("a.dds", dds_file(4, 4, bits=32, alpha=True))).format, "BGRA")
        self.assertEqual(dds.read_texture(self.write("x.dds", dds_file(4, 4, bits=32))).format, "BGRX")
        texture = dds.read_texture(self.write("b.dds", dds_file(4, 2, bits=24)))
        self.assertEqual((texture.format, len(texture.mips[0][2])), ("BGR", 24))

    def test_header_promises_more_mips_than_the_file_has(self) -> None:
        data = dds_file(16, 16, fourcc=b"DXT1", mips=5)
        texture = dds.read_texture(self.write("cut.dds", data[:128 + 128 + 32 + 4]))   # два уровня и обрывок
        self.assertEqual(len(texture.mips), 2)

    def test_refused(self) -> None:
        cases = {
            "not dds": b"hello",
            "cube map": dds_file(4, 4, fourcc=b"DXT1", cube=True),
            "unknown fourcc": dds_file(4, 4, fourcc=b"ATI2"),
            "16 bit": dds_file(4, 4, bits=16),
            "no pixels": dds_file(4, 4, fourcc=b"DXT1")[:130],
            "zero size": dds_file(0, 4, fourcc=b"DXT1"),
        }
        for name, data in cases.items():
            with self.subTest(name), self.assertRaises(ValueError):
                dds.read_texture(self.write("bad.dds", data))


class ThmBump(Files):
    @staticmethod
    def thm(mode: int, name: bytes, *, before: bool = True) -> bytes:
        chunk = lambda cid, body: struct.pack("<II", cid, len(body)) + body   # noqa: E731
        data = chunk(0x0810, b"\x12\x00") if before else b""
        return data + chunk(0x0817, struct.pack("<fI", 0.05, mode) + name + b"\0") + chunk(0x0818, b"\0")

    def test_name_from_thm(self) -> None:
        path = self.write("act_stalker.thm", self.thm(2, b"act\\act_stalker_bump"))
        self.assertEqual(dds.thm_bump(path), "act\\act_stalker_bump")
        self.assertEqual(dds.thm_bump(self.write("first.thm", self.thm(2, b"a_bump", before=False))), "a_bump")

    def test_no_bump(self) -> None:
        self.assertEqual(dds.thm_bump(self.write("none.thm", self.thm(1, b"act\\some_bump"))), "")   # режим «нет»
        self.assertEqual(dds.thm_bump(self.dir / "absent.thm"), "")
        self.assertEqual(dds.thm_bump(self.write("empty.thm", b"")), "")
        lying = struct.pack("<II", 0x0817, 1000) + b"abc"   # размер чанка больше файла
        self.assertEqual(dds.thm_bump(self.write("lying.thm", lying)), "")


def _gl_module():
    try:
        from sdk import model_view_gl
    except Exception as error:   # нет PyQt6 - тестам вида нечего проверять
        raise unittest.SkipTest(f"PyQt6 недоступен: {error}")
    return model_view_gl


class FakeSkin:
    def __init__(self, positions, normals, tangents, bones, weights) -> None:
        self.positions = (ctypes.c_float * len(positions))(*positions)
        self.normals = (ctypes.c_float * len(normals))(*normals)
        self.tangents = (ctypes.c_float * len(tangents))(*tangents)
        self.bones = (ctypes.c_uint16 * len(bones))(*bones)
        self.weights = (ctypes.c_float * len(weights))(*weights)


class Geometry(unittest.TestCase):
    def test_interleave_layout(self) -> None:
        view = _gl_module()
        skin = FakeSkin([1, 2, 3, 4, 5, 6], [0, 1, 0, 0, 0, 1], [1, 0, 0, 1, 0, 1, 0, -1],
                        [7, 8, 9, 10, 11, 12, 13, 14], [0.5, 0.25, 0.125, 0.125, 1, 0, 0, 0])
        uvs = (ctypes.c_float * 4)(0.25, 0.75, 1.0, 0.0)
        data = array.array("f")
        data.frombytes(view.interleave(skin, uvs, 2))
        self.assertEqual(len(data), 2 * view.FLOATS_PER_VERTEX)
        first, second = list(data[:20]), list(data[20:])
        self.assertEqual(first, [1, 2, 3, 0, 1, 0, 0.25, 0.75, 1, 0, 0, 1, 7, 8, 9, 10, 0.5, 0.25, 0.125, 0.125])
        self.assertEqual(second, [4, 5, 6, 0, 0, 1, 1.0, 0.0, 0, 1, 0, -1, 11, 12, 13, 14, 1, 0, 0, 0])

    def test_grid_step_is_a_round_number(self) -> None:
        view = _gl_module()
        for radius, step in ((1.3, 0.5), (0.5, 0.1), (0.1, 0.025), (12.0, 2.5), (40.0, 10.0)):
            with self.subTest(radius=radius):
                self.assertAlmostEqual(view.grid_step(radius), step)
        self.assertGreater(view.grid_step(0.0), 0.0)


class Camera(unittest.TestCase):
    def test_fit_keeps_the_box_in_view(self) -> None:
        view = _gl_module()
        camera = view.OrbitCamera()
        tangent = math.tan(math.radians(view.FOV) / 2.0)
        for extents, aspect in (((0.9, 0.9, 0.3), 0.75), ((0.05, 0.15, 0.45), 1.8), ((2.0, 0.2, 2.0), 1.0)):
            with self.subTest(extents=extents, aspect=aspect):
                camera.fit((1.0, 2.0, 3.0), extents, aspect)
                self.assertEqual(camera.target, [1.0, 2.0, 3.0])
                near = camera.dist - min(extents[0], extents[2])     # до ближней грани коробки
                self.assertGreaterEqual(near * tangent, extents[1])                               # по высоте
                self.assertGreaterEqual(near * tangent * aspect, max(extents[0], extents[2]))     # по ширине

    def test_long_models_are_shown_from_the_side(self) -> None:
        view = _gl_module()
        camera = view.OrbitCamera()
        camera.face((0.05, 0.15, 0.45))    # автомат: вытянут вдоль Z
        self.assertAlmostEqual(camera.yaw, math.pi / 2.0)
        camera.face((0.9, 0.9, 0.3))       # человек
        self.assertAlmostEqual(camera.yaw, math.pi)

    def test_orbit_limits(self) -> None:
        view = _gl_module()
        camera = view.OrbitCamera()
        camera.rotate(0.0, 1e6)
        self.assertLessEqual(camera.pitch, 1.5)
        camera.rotate(0.0, -1e6)
        self.assertGreaterEqual(camera.pitch, -1.5)
        for _ in range(200):
            camera.zoom(0.5)
        self.assertGreaterEqual(camera.dist, 0.01)
        eye, back = camera.eye(), camera.back()
        self.assertAlmostEqual(math.sqrt(sum(v * v for v in back)), 1.0)
        self.assertAlmostEqual(eye[1] - camera.target[1], camera.dist * back[1])

    def test_pan_moves_the_target_across_the_view(self) -> None:
        view = _gl_module()
        camera = view.OrbitCamera()
        camera.pitch, camera.dist = 0.0, 2.0
        before = list(camera.target)
        camera.pan(100.0, 0.0)
        moved = [camera.target[i] - before[i] for i in range(3)]
        back = camera.back()
        self.assertAlmostEqual(sum(moved[i] * back[i] for i in range(3)), 0.0)   # не вдоль взгляда
        self.assertAlmostEqual(moved[1], 0.0)                                    # и не по высоте
        self.assertGreater(math.sqrt(sum(v * v for v in moved)), 0.1)


class FakeMesh:
    def __init__(self) -> None:
        self.texture, self.shader = "", "models\\model"
        self.vertex_count, self.index_count = 4, 6
        self.uvs = (ctypes.c_float * 8)(0, 0, 1, 0, 0, 1, 1, 1)
        self.indices = (ctypes.c_uint16 * 6)(0, 1, 2, 2, 1, 3)


class FakeModel:
    """Квадрат метр на метр на одной кости - то, что окно ждёт от `xray_preview.Model`."""

    gpu = True
    bbox_min, bbox_max = (-0.5, 0.0, -0.1), (0.5, 1.0, 0.1)
    bone_count = 2
    bone_parents = [-1, 0]

    def __init__(self) -> None:
        self.meshes = [FakeMesh()]
        self.shift = 0.0
        self.posed = []
        self._matrices = (ctypes.c_float * 32)()
        self._joints = (ctypes.c_float * 6)(0, 0, 0, 0, 1, 0)

    def skin(self, _index):
        return FakeSkin([-0.5, 0, 0, 0.5, 0, 0, -0.5, 1, 0, 0.5, 1, 0], [0, 0, -1] * 4, [1, 0, 0, 1] * 4,
                        [0, 0, 0, 0] * 4, [1, 0, 0, 0] * 4)

    def pose_bones(self, motion, time):
        self.posed.append((motion, time))
        for bone in range(2):
            for i in range(16):
                self._matrices[bone * 16 + i] = 1.0 if i % 5 == 0 else 0.0
            self._matrices[bone * 16 + 12] = self.shift   # перенос по X - в четвёртой строке
        return self._matrices

    def joints(self):
        return self._joints


class Drawing(unittest.TestCase):
    """Окно на настоящем OpenGL: шейдеры собираются, модель видна, поза двигает её."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.view = _gl_module()
        if sys.platform.startswith("linux") and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
            raise unittest.SkipTest("нет дисплея")
        from PyQt6.QtWidgets import QApplication

        cls.app = QApplication.instance() or QApplication(sys.argv[:1])

    def make(self, model, **options):
        widget = self.view.ModelViewGL()
        errors = []
        widget.failed.connect(errors.append)
        widget.resize(200, 200)
        for name, value in options.items():
            widget.set_option(name, value)
        widget.set_model(model)
        widget.show()
        self.app.processEvents()
        if errors or not widget.available:
            widget.close()
            raise unittest.SkipTest(f"OpenGL 4.1 недоступен: {errors or widget.error}")
        self.addCleanup(widget.close)
        return widget

    @staticmethod
    def lit(image, x: int, y: int) -> bool:
        """Отличается ли пиксель от фона."""
        colour = image.pixelColor(x, y)
        background = [round(c * 255) for c in Drawing.view.BACKGROUND]
        return max(abs(colour.red() - background[0]), abs(colour.green() - background[1]),
                   abs(colour.blue() - background[2])) > 12

    def test_model_is_drawn_and_follows_the_pose(self) -> None:
        model = FakeModel()
        widget = self.make(model, grid=False)
        image = widget.grabFramebuffer()
        self.assertEqual(widget.triangle_count(), 2)
        self.assertTrue(self.lit(image, image.width() // 2, image.height() // 2), "квадрат в центре кадра")
        self.assertFalse(self.lit(image, 3, 3), "угол кадра - фон")

        # Кость уносит квадрат далеко вбок: центр кадра пустеет. Значит, скиннинг идёт в шейдере.
        model.shift = 50.0
        widget.set_pose(3, 1.5)
        image = widget.grabFramebuffer()
        self.assertFalse(self.lit(image, image.width() // 2, image.height() // 2))
        self.assertIn((3, 1.5), model.posed)

    def test_overlays_and_views_do_not_break_the_frame(self) -> None:
        model = FakeModel()
        widget = self.make(model, grid=True, skeleton=True, wireframe=True)
        for view in (self.view.VIEW_LIT, self.view.VIEW_UNLIT, self.view.VIEW_NORMALS, self.view.VIEW_NORMAL_MAP):
            widget.set_option("view", view)
            image = widget.grabFramebuffer()
            self.assertTrue(self.lit(image, image.width() // 2, image.height() // 2), f"вид {view}")
        # Каркас и скелет не должны «протекать» в следующий кадр: без них квадрат снова залит целиком.
        widget.set_option("wireframe", False)
        widget.set_option("skeleton", False)
        widget.set_option("view", self.view.VIEW_UNLIT)
        image = widget.grabFramebuffer()
        cx, cy = image.width() // 2, image.height() // 2
        filled = sum(self.lit(image, cx + dx, cy + dy) for dx in range(-10, 11, 5) for dy in range(-10, 11, 5))
        self.assertEqual(filled, 25)

    def test_no_model_and_model_without_gpu_data(self) -> None:
        widget = self.make(None)
        self.assertFalse(self.lit(widget.grabFramebuffer(), 100, 100))
        old = FakeModel()
        old.gpu = False            # DLL до net1404: рисовать нечем, но и падать нельзя
        widget.set_model(old)
        self.assertEqual(widget.triangle_count(), 0)
        self.assertFalse(self.lit(widget.grabFramebuffer(), 100, 100))
        widget.set_model(FakeModel())
        widget.set_option("grid", False)
        self.assertTrue(self.lit(widget.grabFramebuffer(), 100, 100))


if __name__ == "__main__":
    unittest.main()
