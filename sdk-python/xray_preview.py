"""ctypes-обёртка над xrPreview.dll — просмотр моделей без движка.

Отдельная библиотека, а не питоновский разбор .ogf: скелет и скиннинг в питоне
считаются медленнее, чем окно успевает перерисоваться, а раскладку вершин в
скиненной модели нельзя брать наугад — она зависит от числа костных связей.
В библиотеке она сверена со структурами движка и проверена на моделях всех трёх
игр (см. src/xrPreview/ogf.cpp).

Библиотека не зависит от xrCore.dll и ничего не инициализирует, поэтому окно
предпросмотра открывается до запуска игры и живёт независимо от неё.

Если DLL нет — например, движок ещё не пересобран, — конструктор бросает
OSError. Вызывающему стоит это поймать и откатиться на прежний путь, а не падать:
пользователь мог обновить питон, но не собрать C++.
"""

from __future__ import annotations

import ctypes
import os
from pathlib import Path


class PreviewError(RuntimeError):
    pass


class Library:
    """Одна загруженная xrPreview.dll на процесс."""

    _instance: "Library | None" = None

    @classmethod
    def instance(cls, bin_dir) -> "Library":
        if cls._instance is None:
            cls._instance = Library(bin_dir)
        return cls._instance

    def __init__(self, bin_dir) -> None:
        path = Path(bin_dir).resolve() / "xrPreview.dll"
        if not path.exists() and os.name != "nt":
            # net1404: библиотека собирается и не под Windows (g++) - так её проверяют тесты
            path = path.with_name("libxrPreview.so")
        if not path.exists():
            raise OSError(f"{path} не найдена — пересоберите xrPreview")

        # DLL самодостаточна, но каталог всё равно добавляем: рядом лежит
        # рантайм MSVC, которым её собрали.
        if hasattr(os, "add_dll_directory"):
            try:
                os.add_dll_directory(str(path.parent))
            except OSError:
                pass

        lib = ctypes.CDLL(str(path))
        f32, i32, u32, u16 = ctypes.c_float, ctypes.c_int, ctypes.c_uint32, ctypes.c_uint16
        pf, pu16 = ctypes.POINTER(f32), ctypes.POINTER(u16)

        for name, args, res in (
            ("xrp_load", [ctypes.c_char_p, ctypes.c_char_p], u32),
            ("xrp_free", [u32], None),
            ("xrp_bbox", [u32, pf], i32),
            ("xrp_mesh_count", [u32], i32),
            ("xrp_mesh_texture", [u32, i32, ctypes.c_char_p, i32], i32),
            ("xrp_vertex_count", [u32, i32], i32),
            ("xrp_index_count", [u32, i32], i32),
            ("xrp_bone_count", [u32], i32),
            ("xrp_motion_count", [u32], i32),
            ("xrp_motion_name", [u32, i32, ctypes.c_char_p, i32], i32),
            ("xrp_motion_length", [u32, i32], f32),
            ("xrp_motion_frames", [u32, i32], i32),
            ("xrp_motion_loops", [u32, i32], i32),
            ("xrp_pose", [u32, i32, f32], i32),
            ("xrp_mesh_geometry", [u32, i32, pf, pf, pf, pu16], i32),
            ("xrp_last_error", [], ctypes.c_char_p),
        ):
            fn = getattr(lib, name)
            fn.argtypes = args
            fn.restype = res

        # net1404: данные для рисования на GPU. В DLL, собранной до net1404, этих функций
        # нет - тогда предпросмотр остаётся на прежнем пути (xrp_pose + xrp_mesh_geometry).
        self.gpu = True
        for name, args, res in (
            ("xrp_mesh_shader", [u32, i32, ctypes.c_char_p, i32], i32),
            ("xrp_mesh_skin", [u32, i32, pf, pf, pf, pu16, pf], i32),
            ("xrp_bone_name", [u32, i32, ctypes.c_char_p, i32], i32),
            ("xrp_bone_parent", [u32, i32], i32),
            ("xrp_pose_bones", [u32, i32, f32], i32),
            ("xrp_bone_matrices", [u32, pf], i32),
            ("xrp_bone_positions", [u32, pf], i32),
        ):
            try:
                fn = getattr(lib, name)
            except AttributeError:
                self.gpu = False
                break
            fn.argtypes = args
            fn.restype = res

        self._lib = lib

    def last_error(self) -> str:
        raw = self._lib.xrp_last_error()
        return raw.decode("cp1251", "replace") if raw else ""

    def open(self, path, meshes_root=None) -> "Model":
        handle = self._lib.xrp_load(str(path).encode("cp1251"),
                                    str(meshes_root).encode("cp1251") if meshes_root else None)
        if not handle:
            raise PreviewError(self.last_error() or "модель не загрузилась")
        return Model(self._lib, handle, self.gpu)


class Mesh:
    """Часть модели: одна текстура и один набор треугольников.

    Буферы заводятся один раз и переиспользуются каждый кадр: ради этого
    библиотека и отдаёт геометрию пачкой, а не по вершине.
    """

    __slots__ = ("texture", "shader", "vertex_count", "index_count", "positions", "normals",
                 "uvs", "indices")

    def __init__(self, texture: str, vertex_count: int, index_count: int) -> None:
        self.texture = texture
        self.shader = ""   # имя шейдера движка ("models\\model_aref"); пусто у старой DLL
        self.vertex_count = vertex_count
        self.index_count = index_count
        self.positions = (ctypes.c_float * (vertex_count * 3))()
        self.normals = (ctypes.c_float * (vertex_count * 3))()
        self.uvs = (ctypes.c_float * (vertex_count * 2))()
        self.indices = (ctypes.c_uint16 * index_count)()


class Motion:
    __slots__ = ("index", "name", "frames", "length", "loops")

    def __init__(self, index, name, frames, length, loops) -> None:
        self.index = index
        self.name = name
        self.frames = frames
        self.length = length
        self.loops = loops


class SkinArrays:
    """Вершины части в позе привязки для скиннинга на видеокарте (см. xrp_mesh_skin)."""

    __slots__ = ("positions", "normals", "tangents", "bones", "weights")

    def __init__(self, vertex_count: int) -> None:
        self.positions = (ctypes.c_float * (vertex_count * 3))()
        self.normals = (ctypes.c_float * (vertex_count * 3))()
        self.tangents = (ctypes.c_float * (vertex_count * 4))()
        self.bones = (ctypes.c_uint16 * (vertex_count * 4))()
        self.weights = (ctypes.c_float * (vertex_count * 4))()


class Model:
    def __init__(self, lib, handle: int, gpu: bool = False) -> None:
        self._lib = lib
        self._handle = handle
        self.gpu = bool(gpu)   # есть ли в DLL данные для рисования на GPU (net1404)

        box = (ctypes.c_float * 6)()
        lib.xrp_bbox(handle, box)
        self.bbox_min = (box[0], box[1], box[2])
        self.bbox_max = (box[3], box[4], box[5])
        self.bone_count = lib.xrp_bone_count(handle)

        buffer = ctypes.create_string_buffer(512)

        self.meshes: list[Mesh] = []
        for i in range(lib.xrp_mesh_count(handle)):
            lib.xrp_mesh_texture(handle, i, buffer, 512)
            mesh = Mesh(buffer.value.decode("cp1251", "replace"),
                        lib.xrp_vertex_count(handle, i),
                        lib.xrp_index_count(handle, i))
            if self.gpu:
                lib.xrp_mesh_shader(handle, i, buffer, 512)
                mesh.shader = buffer.value.decode("cp1251", "replace")
            self.meshes.append(mesh)

        # Скелет: имена и родители - для линий кость-родитель.
        self.bone_names: list[str] = []
        self.bone_parents: list[int] = []
        if self.gpu:
            for i in range(self.bone_count):
                lib.xrp_bone_name(handle, i, buffer, 512)
                self.bone_names.append(buffer.value.decode("cp1251", "replace"))
                self.bone_parents.append(int(lib.xrp_bone_parent(handle, i)))
        self._matrices = (ctypes.c_float * (max(1, self.bone_count) * 16))()
        self._joints = (ctypes.c_float * (max(1, self.bone_count) * 3))()

        self.motions: list[Motion] = []
        for i in range(lib.xrp_motion_count(handle)):
            lib.xrp_motion_name(handle, i, buffer, 512)
            self.motions.append(Motion(
                i,
                buffer.value.decode("cp1251", "replace"),
                lib.xrp_motion_frames(handle, i),
                float(lib.xrp_motion_length(handle, i)),
                bool(lib.xrp_motion_loops(handle, i)),
            ))

        # UV и индексы от позы не зависят — забираем один раз.
        for i, mesh in enumerate(self.meshes):
            lib.xrp_mesh_geometry(handle, i, None, None, mesh.uvs, mesh.indices)
        self.pose(-1, 0.0)

    @property
    def triangle_count(self) -> int:
        return sum(m.index_count for m in self.meshes) // 3

    def pose(self, motion: int, time: float) -> None:
        """Поставить модель в позу и забрать вершины всех частей.

        Время заворачивается внутри библиотеки, поэтому вызывающему достаточно
        копить секунды и не помнить длину анимации.
        """
        if self._handle is None:
            return
        self._lib.xrp_pose(self._handle, int(motion), ctypes.c_float(time))
        for i, mesh in enumerate(self.meshes):
            self._lib.xrp_mesh_geometry(self._handle, i, mesh.positions, mesh.normals,
                                        None, None)

    # -- рисование на GPU (net1404) ------------------------------------------

    def skin(self, mesh_index: int) -> SkinArrays:
        """Вершины части в позе привязки, кости и веса. От позы не зависят."""
        arrays = SkinArrays(self.meshes[mesh_index].vertex_count)
        if self._handle is not None and self.gpu:
            self._lib.xrp_mesh_skin(self._handle, int(mesh_index), arrays.positions, arrays.normals,
                                    arrays.tangents, arrays.bones, arrays.weights)
        return arrays

    def pose_bones(self, motion: int, time: float):
        """Поставить в позу только кости и вернуть их матрицы: 16 float на кость.

        Буфер один на модель и переписывается каждым вызовом - его сразу
        отправляют в видеопамять, хранить его незачем.
        """
        if self._handle is not None and self.gpu:
            self._lib.xrp_pose_bones(self._handle, int(motion), ctypes.c_float(time))
            self._lib.xrp_bone_matrices(self._handle, self._matrices)
        return self._matrices

    def joints(self):
        """Положения суставов в текущей позе: 3 float на кость (тот же договор о буфере)."""
        if self._handle is not None and self.gpu:
            self._lib.xrp_bone_positions(self._handle, self._joints)
        return self._joints

    def close(self) -> None:
        if self._handle is not None:
            self._lib.xrp_free(self._handle)
            self._handle = None

    def __del__(self):
        try:
            self.close()
        except Exception:
            pass
