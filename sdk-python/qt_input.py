"""Qt -> SDL input bridge.

The engine reads input only from SDL's event queue, so instead of letting SDL
subclass the viewport's WndProc (which Qt owns and would fight over), the host
translates Qt events and posts them into that queue.

Only what the game actually reads is mapped: scancodes, text, mouse motion,
buttons and wheel. SDL_Scancode values are hardcoded here rather than pulled
from a binding, because they are a stable part of SDL's ABI.
"""

from __future__ import annotations

import ctypes
import sys

from PyQt6.QtCore import (QAbstractNativeEventFilter, QCoreApplication, QEvent, QObject, QPoint, Qt,
                          QTimer)
from PyQt6.QtGui import QCursor, QGuiApplication


# --- одиночный Alt не должен уводить окно в меню -------------------------
#
# На Windows отпускание Alt без другой клавиши шлёт окну WM_SYSCOMMAND с
# SC_KEYMENU: система переводит окно в режим меню. Пока он включён, колесо и
# щелчки тратятся на выход из него и до виджета не доходят.
#
# Раньше это било по Alt как модификатору клика - в _button об этом есть
# запись, и там от Alt отказались в пользу Ctrl. Теперь на Alt висит удержание
# режима правки, и мимо этого уже не пройти: само удержание работает (движок
# читает состояние клавиши асинхронно, мимо очереди сообщений), а колесо и
# щелчок поверх него - нет.
#
# Гасим ТОЛЬКО голый Alt: у Alt+буква lParam несёт код символа, и такие
# сообщения пропускаем, иначе перестали бы работать подчёркнутые буквы меню.
WM_SYSCOMMAND = 0x0112
SC_KEYMENU = 0xF100


class _MSG(ctypes.Structure):
    _fields_ = [("hwnd", ctypes.c_void_p),
                ("message", ctypes.c_uint),
                ("wParam", ctypes.c_size_t),
                ("lParam", ctypes.c_ssize_t),
                ("time", ctypes.c_uint),
                ("pt_x", ctypes.c_long),
                ("pt_y", ctypes.c_long)]


class AltMenuBlocker(QAbstractNativeEventFilter):
    """Ставится на QApplication: app.installNativeEventFilter(blocker).

    Ссылку на объект надо держать: Qt её себе не забирает, и собранный
    мусорщиком фильтр оставит за собой висящий указатель.
    """

    def nativeEventFilter(self, event_type, message):  # noqa: N802 - именование Qt
        if event_type != b"windows_generic_MSG":
            return False, 0
        try:
            msg = _MSG.from_address(int(message))
        except (TypeError, ValueError):
            return False, 0
        if (msg.message == WM_SYSCOMMAND
                and (msg.wParam & 0xFFF0) == SC_KEYMENU
                and msg.lParam == 0):
            return True, 0
        return False, 0


def install_alt_menu_blocker(app) -> "AltMenuBlocker | None":
    """Вернуть установленный фильтр (его надо сохранить) или None вне Windows."""
    if not sys.platform.startswith("win"):
        return None
    blocker = AltMenuBlocker()
    app.installNativeEventFilter(blocker)
    return blocker

# --- net665: захват мыши через Raw Input и ClipCursor (Windows) ------------
#
# Прежний захват держался на QCursor.setPos: указатель после каждого рывка
# возвращали в центр, приращение считали по событиям Qt. setPos асинхронен,
# события из старых позиций приходят после возврата (net458, net488 - заплатки
# на это), быстрый рывок уводил указатель за край вьюпорта, на другой монитор
# или панель, и захват «терялся». Теперь приращения - из WM_INPUT (сырые
# отсчёты мыши, без ускорения Windows и без зависимости от положения
# указателя), а указатель заперт ClipCursor в точке центра вьюпорта: уйти ему
# некуда, возвращать не нужно. Пока сырые события не пришли (удалённый рабочий
# стол, планшет - там движение абсолютное), работает прежний путь.
WM_INPUT = 0x00FF
RID_INPUT = 0x10000003
RIM_TYPEMOUSE = 0
MOUSE_MOVE_ABSOLUTE = 0x01


class _RAWINPUTDEVICE(ctypes.Structure):
    _fields_ = [("usUsagePage", ctypes.c_ushort),
                ("usUsage", ctypes.c_ushort),
                ("dwFlags", ctypes.c_uint),
                ("hwndTarget", ctypes.c_void_p)]


class _RECT(ctypes.Structure):
    _fields_ = [("left", ctypes.c_long), ("top", ctypes.c_long),
                ("right", ctypes.c_long), ("bottom", ctypes.c_long)]


class RawMouse(QAbstractNativeEventFilter):
    """Сырые приращения мыши (WM_INPUT) и запирание указателя (ClipCursor)."""

    def __init__(self):
        super().__init__()
        self.on_delta = None  # (dx, dy) в отсчётах мыши
        self.ok = False  # сырые события приходят - прежний путь не нужен
        self.events = 0
        self.clipped = False
        u = ctypes.windll.user32
        self._u = u
        u.GetRawInputData.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_void_p,
                                      ctypes.POINTER(ctypes.c_uint), ctypes.c_uint]
        u.GetRawInputData.restype = ctypes.c_uint
        u.RegisterRawInputDevices.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint]
        u.RegisterRawInputDevices.restype = ctypes.c_int
        u.ClipCursor.argtypes = [ctypes.c_void_p]
        u.ClipCursor.restype = ctypes.c_int
        u.GetWindowRect.argtypes = [ctypes.c_void_p, ctypes.POINTER(_RECT)]
        u.GetWindowRect.restype = ctypes.c_int
        u.SetCursorPos.argtypes = [ctypes.c_int, ctypes.c_int]
        u.SetCursorPos.restype = ctypes.c_int
        self._buf = ctypes.create_string_buffer(128)
        # RAWINPUTHEADER: dwType, dwSize, hDevice, wParam - 24 байта на x64
        self._hdr = 8 + 2 * ctypes.sizeof(ctypes.c_void_p)
        dev = _RAWINPUTDEVICE(1, 2, 0, None)  # Generic Desktop / Mouse, окно с фокусом
        self.registered = bool(u.RegisterRawInputDevices(ctypes.byref(dev), 1, ctypes.sizeof(dev)))

    def nativeEventFilter(self, event_type, message):  # noqa: N802 - именование Qt
        if event_type != b"windows_generic_MSG" or self.on_delta is None:
            return False, 0
        try:
            msg = _MSG.from_address(int(message))
        except (TypeError, ValueError):
            return False, 0
        if msg.message != WM_INPUT:
            return False, 0
        size = ctypes.c_uint(ctypes.sizeof(self._buf))
        n = self._u.GetRawInputData(ctypes.c_void_p(msg.lParam & 0xFFFFFFFFFFFFFFFF), RID_INPUT,
                                    self._buf, ctypes.byref(size), self._hdr)
        if n == 0xFFFFFFFF or n < self._hdr + 20:
            return False, 0
        raw = self._buf.raw
        if int.from_bytes(raw[0:4], "little") != RIM_TYPEMOUSE:
            return False, 0
        o = self._hdr
        # RAWMOUSE: usFlags(2) +2, кнопки(4), ulRawButtons(4), lLastX(4), lLastY(4)
        if int.from_bytes(raw[o:o + 2], "little") & MOUSE_MOVE_ABSOLUTE:
            return False, 0
        dx = int.from_bytes(raw[o + 12:o + 16], "little", signed=True)
        dy = int.from_bytes(raw[o + 16:o + 20], "little", signed=True)
        if dx or dy:
            self.ok = True
            self.events += 1
            self.on_delta(dx, dy)
        # WM_INPUT должен дойти до DefWindowProc - он освобождает данные
        return False, 0

    def clip_centre(self, hwnd: int) -> bool:
        """Запереть указатель в центре окна hwnd (физические пиксели - мимо масштаба Windows)."""
        r = _RECT()
        if not hwnd or not self._u.GetWindowRect(ctypes.c_void_p(hwnd), ctypes.byref(r)):
            return False
        cx, cy = (r.left + r.right) // 2, (r.top + r.bottom) // 2
        clip = _RECT(cx, cy, cx + 1, cy + 1)
        self._u.SetCursorPos(cx, cy)
        self.clipped = bool(self._u.ClipCursor(ctypes.byref(clip)))
        return self.clipped

    def unclip(self) -> None:
        self._u.ClipCursor(None)
        self.clipped = False


# --- SDL_Scancode subset (SDL_scancode.h) ---------------------------------
SC = {
    Qt.Key.Key_A: 4, Qt.Key.Key_B: 5, Qt.Key.Key_C: 6, Qt.Key.Key_D: 7,
    Qt.Key.Key_E: 8, Qt.Key.Key_F: 9, Qt.Key.Key_G: 10, Qt.Key.Key_H: 11,
    Qt.Key.Key_I: 12, Qt.Key.Key_J: 13, Qt.Key.Key_K: 14, Qt.Key.Key_L: 15,
    Qt.Key.Key_M: 16, Qt.Key.Key_N: 17, Qt.Key.Key_O: 18, Qt.Key.Key_P: 19,
    Qt.Key.Key_Q: 20, Qt.Key.Key_R: 21, Qt.Key.Key_S: 22, Qt.Key.Key_T: 23,
    Qt.Key.Key_U: 24, Qt.Key.Key_V: 25, Qt.Key.Key_W: 26, Qt.Key.Key_X: 27,
    Qt.Key.Key_Y: 28, Qt.Key.Key_Z: 29,
    Qt.Key.Key_1: 30, Qt.Key.Key_2: 31, Qt.Key.Key_3: 32, Qt.Key.Key_4: 33,
    Qt.Key.Key_5: 34, Qt.Key.Key_6: 35, Qt.Key.Key_7: 36, Qt.Key.Key_8: 37,
    Qt.Key.Key_9: 38, Qt.Key.Key_0: 39,
    Qt.Key.Key_Return: 40, Qt.Key.Key_Enter: 40,
    Qt.Key.Key_Escape: 41, Qt.Key.Key_Backspace: 42, Qt.Key.Key_Tab: 43,
    Qt.Key.Key_Space: 44, Qt.Key.Key_Minus: 45, Qt.Key.Key_Equal: 46,
    Qt.Key.Key_BracketLeft: 47, Qt.Key.Key_BracketRight: 48,
    Qt.Key.Key_Backslash: 49, Qt.Key.Key_Semicolon: 51,
    Qt.Key.Key_Apostrophe: 52, Qt.Key.Key_QuoteLeft: 53,
    Qt.Key.Key_Comma: 54, Qt.Key.Key_Period: 55, Qt.Key.Key_Slash: 56,
    Qt.Key.Key_CapsLock: 57,
    Qt.Key.Key_F1: 58, Qt.Key.Key_F2: 59, Qt.Key.Key_F3: 60, Qt.Key.Key_F4: 61,
    Qt.Key.Key_F5: 62, Qt.Key.Key_F6: 63, Qt.Key.Key_F7: 64, Qt.Key.Key_F8: 65,
    Qt.Key.Key_F9: 66, Qt.Key.Key_F10: 67, Qt.Key.Key_F11: 68, Qt.Key.Key_F12: 69,
    Qt.Key.Key_Print: 70, Qt.Key.Key_ScrollLock: 71, Qt.Key.Key_Pause: 72,
    Qt.Key.Key_Insert: 73, Qt.Key.Key_Home: 74, Qt.Key.Key_PageUp: 75,
    Qt.Key.Key_Delete: 76, Qt.Key.Key_End: 77, Qt.Key.Key_PageDown: 78,
    Qt.Key.Key_Right: 79, Qt.Key.Key_Left: 80, Qt.Key.Key_Down: 81, Qt.Key.Key_Up: 82,
    Qt.Key.Key_Control: 224, Qt.Key.Key_Shift: 225,
    Qt.Key.Key_Alt: 226, Qt.Key.Key_Meta: 227,
}

# Обратная таблица: по SDL-скану - «латинская» клавиша Qt. Нужна маршрутизатору
# (полёт камеры смотрит на W/A/S/D), когда раскладка не английская.
QT_FROM_SC = {code: key for key, code in SC.items()}

# --- Windows scan code (set 1, как отдаёт QKeyEvent.nativeScanCode) -> SDL ----
#
# Клавиши идут в движок по ФИЗИЧЕСКОМУ положению, а не по букве. Раньше брался
# Qt::Key события, а он зависит от раскладки: на русской W приходит как
# Key_Cyrillic_tse, в таблице SC его нет, и в игру не уходило ничего - «игра
# понимает только английскую раскладку». Скан-код клавиатуры от раскладки не
# зависит; таблица - из SDL (scancodes_windows.h). Расширенные клавиши (E0)
# Qt отдаёт с битом 0x100.
WIN_SC = {
    0x01: 41, 0x02: 30, 0x03: 31, 0x04: 32, 0x05: 33, 0x06: 34, 0x07: 35,
    0x08: 36, 0x09: 37, 0x0A: 38, 0x0B: 39, 0x0C: 45, 0x0D: 46, 0x0E: 42,
    0x0F: 43, 0x10: 20, 0x11: 26, 0x12: 8, 0x13: 21, 0x14: 23, 0x15: 28,
    0x16: 24, 0x17: 12, 0x18: 18, 0x19: 19, 0x1A: 47, 0x1B: 48, 0x1C: 40,
    0x1D: 224, 0x1E: 4, 0x1F: 22, 0x20: 7, 0x21: 9, 0x22: 10, 0x23: 11,
    0x24: 13, 0x25: 14, 0x26: 15, 0x27: 51, 0x28: 52, 0x29: 53, 0x2A: 225,
    0x2B: 49, 0x2C: 29, 0x2D: 27, 0x2E: 6, 0x2F: 25, 0x30: 5, 0x31: 17,
    0x32: 16, 0x33: 54, 0x34: 55, 0x35: 56, 0x36: 229, 0x37: 85, 0x38: 226,
    0x39: 44, 0x3A: 57, 0x3B: 58, 0x3C: 59, 0x3D: 60, 0x3E: 61, 0x3F: 62,
    0x40: 63, 0x41: 64, 0x42: 65, 0x43: 66, 0x44: 67, 0x45: 83, 0x46: 71,
    0x47: 95, 0x48: 96, 0x49: 97, 0x4A: 86, 0x4B: 92, 0x4C: 93, 0x4D: 94,
    0x4E: 87, 0x4F: 89, 0x50: 90, 0x51: 91, 0x52: 98, 0x53: 99, 0x56: 100,
    0x57: 68, 0x58: 69,
    0x11C: 88, 0x11D: 228, 0x135: 84, 0x137: 70, 0x138: 230, 0x147: 74,
    0x148: 82, 0x149: 75, 0x14B: 80, 0x14D: 79, 0x14F: 77, 0x150: 81,
    0x151: 78, 0x152: 73, 0x153: 76, 0x15B: 227, 0x15C: 231, 0x15D: 101,
}


def scancode_of(event) -> int | None:
    """SDL-скан клавиши события: по физическому положению, если система его
    отдаёт, иначе по Qt::Key (не Windows или экранная клавиатура)."""
    native = event.nativeScanCode() if sys.platform.startswith("win") else 0
    if native:
        code = WIN_SC.get(native & 0x1FF)
        if code is not None:
            return code
    return SC.get(Qt.Key(event.key()))


BUTTON = {
    Qt.MouseButton.LeftButton: 1,
    Qt.MouseButton.MiddleButton: 2,
    Qt.MouseButton.RightButton: 3,
}


class InputBridge(QObject):
    """Install on the viewport widget: viewport.installEventFilter(bridge).

    Two modes:

    * released (default) - the pointer behaves normally, Qt keeps it, and the
      engine only sees motion while it is over the viewport;
    * captured - entered by clicking the viewport. The pointer is hidden and
      warped back to the centre after every move, so look-around is unbounded
      instead of stopping at the window edge. Escape releases it.

    Capture is done host-side with QCursor.setPos rather than SDL's relative
    mouse mode: SDL does not own this window's pointer, and mixing the two
    would double-count every movement.
    """

    # A size change makes the engine run a full device Reset
    # (CRenderDevice::ProcessEvent -> Reset -> D3DXRenderBase::Reset), which
    # tears down and rebuilds every shader. Needed once the viewport lives among
    # dockable panels, but only ever for the final size - see the debounce below.
    resize_enabled = True

    def __init__(self, engine, viewport, on_capture_changed=None, observer=None):
        super().__init__(viewport)
        self._engine = engine
        self._viewport = viewport
        # Called with (kind, args) for every event actually forwarded to the
        # engine. The step recorder hangs off this.
        self._observer = observer
        self._last_pos = None
        self._captured = False
        self._warping = False
        # net458: захват - приращения от прошлой позиции (дробные, с накоплением), а не от центра
        self._cap_last = None  # QPointF прошлого события в захвате; None - следующее событие задаёт опору
        self._cap_acc = [0.0, 0.0]
        # net488: после возврата в центр - сколько ещё событий ждать того, что пришло из центра (опора)
        self._cap_wait = 0
        self._restore_pos = None
        self._on_capture_changed = on_capture_changed
        # net665: сырой ввод мыши (Windows); None - прежний захват по QCursor.setPos
        self._raw = None
        self._raw_acc = [0.0, 0.0]
        if sys.platform.startswith("win"):
            try:
                raw = RawMouse()
                if raw.registered:
                    QCoreApplication.instance().installNativeEventFilter(raw)
                    raw.on_delta = self._raw_delta
                    self._raw = raw
            except (OSError, AttributeError):
                self._raw = None
        # Необязательный перехватчик (свободная камера). Пока он есть и берёт
        # событие себе, движок его не видит — иначе на WASD актёр разгуливал бы
        # под неподвижной камерой, пока оператор летает.
        self.router = None
        # Выбор объекта: вызывается с координатами клика в пикселях вьюпорта.
        # Пустой по умолчанию — без него клики ведут себя как раньше.
        self.on_pick = None
        # Режим выбора: пока включён, левый клик выбирает, а не стреляет.
        self.select_mode = False
        # Перетаскивание выбранного. on_drag_begin(x, y, axis) -> bool решает,
        # началось ли оно; пока идёт, движение мыши уходит только туда.
        self.on_drag_begin = None
        self.on_drag_to = None
        self.on_drag_end = None
        self._dragging = False
        # Куда писать отчёт о решении по клику. Терминал у пользователя есть не
        # всегда, а консоль программы — всегда.
        self.on_click_report = None

        # A size change makes the engine tear the swapchain down and rebuild it
        # (CRenderDevice::ProcessEvent -> Reset()). Doing that for every pixel of
        # a drag-resize is both slow and a good way to catch it mid-teardown, so
        # only the final size is reported.
        self._pending_size = None
        self._resize_timer = QTimer(self)
        self._resize_timer.setSingleShot(True)
        self._resize_timer.setInterval(250)
        self._resize_timer.timeout.connect(self._flush_resize)

    def sync_capture(self) -> None:
        """Call once per frame from the host loop.

        While the game draws its own cursor, that cursor follows the real system
        pointer (CUICursor::UpdateCursorPosition reads SDL_GetMouseState unless
        input is exclusive). Holding the pointer warped to the viewport centre
        would therefore pin the in-game cursor to the centre and make dialog
        options unclickable - so capture is dropped for as long as a game UI is
        up, and the pointer behaves normally over it.
        """
        if self._captured and self._engine.ui_cursor_visible:
            self.set_captured(False)
            return
        if not self._captured:
            return
        # net665: окно ушло из фокуса (Alt+Tab, другое окно поверх) - захват снимаем сами и явно. Раньше он
        # оставался «включённым» без мыши: grabMouse и возврат в центр не действуют без фокуса, и после возврата
        # камера то слушалась, то нет
        if QGuiApplication.applicationState() != Qt.ApplicationState.ApplicationActive:
            self.set_captured(False)
            return
        # Windows снимает ClipCursor при смене активного окна и по своим причинам - ставим каждый кадр (дёшево).
        # Только когда сырые события уже идут: иначе запертый указатель лишил бы прежний путь движения
        if self._raw is not None and self._raw.ok:
            self._raw.clip_centre(int(self._viewport.winId()))

    # -- capture -----------------------------------------------------------

    @property
    def captured(self) -> bool:
        return self._captured

    def _centre_global(self) -> QPoint:
        r = self._viewport.rect()
        return self._viewport.mapToGlobal(QPoint(r.width() // 2, r.height() // 2))

    def cancel_drag(self) -> None:
        """Снять перетаскивание извне: выход из режима выбора, потеря фокуса."""
        if not self._dragging:
            return
        self._dragging = False
        if self.on_drag_end is not None:
            self.on_drag_end()

    def set_captured(self, captured: bool) -> None:
        if captured:
            self.cancel_drag()
        if captured == self._captured:
            return
        self._captured = captured

        if not captured and self.router is not None:
            # Клавиши отпускаются вместе с захватом: иначе камера продолжит
            # лететь по зажатой W, которую Qt уже не увидит.
            self.router.release_all()

        if captured:
            # Запоминаем, где указатель был до захвата: иначе после Esc он
            # остаётся в центре вьюпорта, куда его телепортировал захват.
            self._restore_pos = QCursor.pos()
            self._viewport.grabMouse()
            self._viewport.grabKeyboard()
            self._viewport.setCursor(Qt.CursorShape.BlankCursor)
            self._warp_to_centre()
            self._cap_last = None  # net458
            self._cap_acc = [0.0, 0.0]
            self._cap_wait = 12  # net488
            self._raw_acc = [0.0, 0.0]  # net665
            if self._raw is not None and self._raw.ok:
                self._raw.clip_centre(int(self._viewport.winId()))
        else:
            if self._raw is not None:
                self._raw.unclip()  # net665
            self._viewport.releaseMouse()
            self._viewport.releaseKeyboard()
            self._viewport.unsetCursor()
            self._last_pos = None
            if self._restore_pos is not None:
                self._warping = True
                QCursor.setPos(self._restore_pos)
                self._warping = False
                self._restore_pos = None

        if self._on_capture_changed:
            self._on_capture_changed(captured)

    def _warp_to_centre(self) -> None:
        # setPos synthesises a MouseMove; the flag makes us skip it instead of
        # feeding the engine a delta it did not cause.
        self._warping = True
        QCursor.setPos(self._centre_global())
        self._warping = False

    def eventFilter(self, obj, event):  # noqa: N802 - Qt naming
        t = event.type()

        # ShortcutOverride Qt рассылает ДО KeyPress, и кто его примет, тот
        # клавишу и получит. Не примешь - её заберут раньше обработчика: меню
        # по Alt, QAction по своей комбинации. Ровно так уходил Tab, поэтому
        # режим правки и переехал; чтобы Alt не увели тем же путём, забираем
        # его здесь.
        #
        # Только пока картинка захвачена и только те клавиши, которые мы и так
        # уводим в движок: вне захвата пользователь работает с панелями, и
        # горячие клавиши хоста должны действовать.
        if t == QEvent.Type.ShortcutOverride:
            if not self._captured:
                return False
            try:
                known = Qt.Key(event.key()) in SC
            except ValueError:
                known = False
            if not known:
                return False
            event.accept()
            return True

        if t == QEvent.Type.KeyPress and not event.isAutoRepeat():
            self._key(event, True)
        elif t == QEvent.Type.KeyRelease and not event.isAutoRepeat():
            self._key(event, False)
        elif t == QEvent.Type.MouseMove:
            self._motion(event)
        elif t in (QEvent.Type.MouseButtonPress, QEvent.Type.MouseButtonDblClick):
            self._button(event, True)
        elif t == QEvent.Type.MouseButtonRelease:
            self._button(event, False)
        elif t == QEvent.Type.Wheel:
            d = event.angleDelta()
            # net733: копим доли щелчка (тачпад, мышь с мелким шагом дают < 120 - целочисленное деление вниз давало
            # 0 для прокрутки вверх и -1 для вниз); шаг - целое число щелчков к нулю
            self._wheel_acc_x = getattr(self, "_wheel_acc_x", 0) + d.x()
            self._wheel_acc_y = getattr(self, "_wheel_acc_y", 0) + d.y()
            dx = int(self._wheel_acc_x / 120)
            dy = int(self._wheel_acc_y / 120)
            self._wheel_acc_x -= dx * 120
            self._wheel_acc_y -= dy * 120
            # Подстраховка: с зажатым модификатором Windows и Qt в некоторых
            # сочетаниях отдают прокрутку по горизонтальной оси. Для нас ось
            # одна, так что если по вертикали пусто - берём горизонталь.
            if dy == 0 and dx != 0:
                dx, dy = 0, dx
            if self.router is None or not self.router.handle_wheel(dy):
                self._engine.push_mouse_wheel(dx, dy)
                self._emit("wheel", (dx, dy))
        elif t == QEvent.Type.Resize:
            if not self.resize_enabled:
                return False
            size = event.size()
            self._pending_size = (size.width(), size.height())
            self._resize_timer.start()
        elif t == QEvent.Type.Leave:
            self._last_pos = None
        else:
            return False

        # The engine consumed it; do not let Qt act on the same event.
        return True

    def _flush_resize(self) -> None:
        if self._pending_size:
            self._engine.resize(*self._pending_size)
            self._pending_size = None

    def _emit(self, kind: str, args: tuple) -> None:
        if self._observer:
            self._observer(kind, args)

    def _key(self, event, down: bool) -> None:
        if self._captured and down and event.key() == Qt.Key.Key_Escape:
            # Escape belongs to the host: it hands the pointer back to Qt and is
            # deliberately not forwarded, so it never opens the in-game menu.
            self.set_captured(False)
            return

        # Клавиша - по положению на клавиатуре, не по букве раскладки: и в
        # движок, и маршрутизатору (полёт камеры смотрит на латинские W/A/S/D).
        scancode = scancode_of(event)
        logical = QT_FROM_SC.get(scancode, event.key()) if scancode is not None else event.key()
        if self.router is not None and self.router.handle_key(logical, down):
            return

        if scancode is not None:
            self._engine.push_key(scancode, down)
            self._emit("key", (scancode, down))
        if down and event.text():
            self._engine.push_text(event.text())
            self._emit("text", (event.text(),))

    def _motion(self, event) -> None:
        if self._warping:
            return

        pos = event.position().toPoint()
        x, y = pos.x(), pos.y()

        # Перетаскивание идёт первым: пока объект под курсором, ни камера, ни
        # игровой UI движение видеть не должны.
        if self._dragging:
            if self.on_drag_to is not None:
                self.on_drag_to(float(x), float(y))
            return

        if self._captured and self._raw is not None and self._raw.ok:
            return  # net665: в захвате движение - из WM_INPUT (_raw_delta)

        if self._captured:
            # net458: было «позиция минус центр» и возврат в центр после каждого события. При масштабе Windows
            # (125/150 %) QCursor.setPos попадает в центр с ошибкой округления на 1 логический пиксель, а
            # отражённое движение приходит позже флага _warping - и каждое событие несло лишний dy (+1): при
            # повороте влево-вправо камеру уводило вниз. Теперь приращение - от прошлого события (дробное,
            # остаток копится), а в центр возвращаем, только когда курсор ушёл на четверть вьюпорта; первое
            # событие после возврата - новая опора без приращения
            r = self._viewport.rect()
            cx, cy = r.width() // 2, r.height() // 2
            pf = event.position()
            if self._cap_last is None:
                # net488: setPos асинхронен - после возврата в центр ещё приходят события со старых (дальних)
                # позиций, а отражённое событие из центра - позже флага _warping. Раньше опорой становилось первое
                # же (дальнее) событие, и следующее, из центра, давало приращение на четверть вьюпорта назад -
                # камера «отскакивала». Опора - только событие у центра (до 3 пикселей; масштаб Windows даёт
                # ошибку в 1), дальние до него отбрасываем; не дождались за 12 событий - берём как есть
                if self._cap_wait > 0 and (abs(pf.x() - cx) > 3 or abs(pf.y() - cy) > 3):
                    self._cap_wait -= 1
                    return
                self._cap_wait = 0
                self._cap_last = pf
                return
            self._cap_acc[0] += pf.x() - self._cap_last.x()
            self._cap_acc[1] += pf.y() - self._cap_last.y()
            self._cap_last = pf
            dx, dy = int(self._cap_acc[0]), int(self._cap_acc[1])
            self._cap_acc[0] -= dx
            self._cap_acc[1] -= dy
            if dx or dy:
                if self.router is None or not self.router.handle_motion(dx, dy):
                    self._engine.push_mouse_motion(cx, cy, dx, dy)
                    self._emit("motion", (cx, cy, dx, dy))
            if abs(pf.x() - cx) > r.width() / 4 or abs(pf.y() - cy) > r.height() / 4:
                self._warp_to_centre()
                self._cap_last = None
                self._cap_wait = 12  # net488
            return

        # Без захвата движение уходит в движок только когда игра показывает свой
        # курсор, то есть в диалогах и инвентаре. Иначе каждое движение мыши над
        # вьюпортом продолжало бы доворачивать камеру: CInput::MouseUpdate
        # копит xrel/yrel в IR_OnMouseMove независимо от того, захвачен ли
        # указатель, и заданное направление уезжало бы само по себе.
        if not self._engine.ui_cursor_visible:
            self._last_pos = (x, y)
            return

        dx, dy = (0, 0) if self._last_pos is None else (x - self._last_pos[0], y - self._last_pos[1])
        self._last_pos = (x, y)
        self._engine.push_mouse_motion(x, y, dx, dy)
        self._emit("motion", (x, y, dx, dy))

    def _raw_delta(self, dx: int, dy: int) -> None:
        """net665: сырое приращение мыши - в захвате в движок (или полёту камеры)."""
        if not self._captured or self._dragging:
            return
        if not self._raw.clipped:
            # первые сырые события - указатель ещё не заперт (прежний путь его водил): запереть сразу
            self._raw.clip_centre(int(self._viewport.winId()))
        # Отсчёты мыши - в логические пиксели, как давал прежний путь (при масштабе Windows 150 % иначе
        # чувствительность выросла бы в полтора раза); остаток копится
        k = 1.0 / max(self._viewport.devicePixelRatioF(), 1.0)
        self._raw_acc[0] += dx * k
        self._raw_acc[1] += dy * k
        ix, iy = int(self._raw_acc[0]), int(self._raw_acc[1])
        self._raw_acc[0] -= ix
        self._raw_acc[1] -= iy
        if not (ix or iy):
            return
        r = self._viewport.rect()
        cx, cy = r.width() // 2, r.height() // 2
        if self.router is None or not self.router.handle_motion(ix, iy):
            self._engine.push_mouse_motion(cx, cy, ix, iy)
            self._emit("motion", (cx, cy, ix, iy))

    def _button(self, event, down: bool) -> None:
        # Выбор объекта в мире: либо включён режим выбора, либо Ctrl зажат.
        # Клик до движка не доходит — ни захвата мыши, ни выстрела.
        #
        # Alt здесь был и не работал, причём не по нашей вине: на Windows Alt
        # переводит окно в режим меню (WM_SYSCOMMAND / SC_KEYMENU), и следующий
        # клик тратится на выход из него, до виджета не доходя. Ctrl никакого
        # системного смысла не имеет.
        if down and event.button() == Qt.MouseButton.LeftButton:
            ctrl = bool(event.modifiers() & Qt.KeyboardModifier.ControlModifier)
            # net672: выбор щелчком - по удержанию Alt (режим правки), не по Ctrl: Ctrl в игре - присед, и присед со
            # стрельбой уводил в выбор объекта. Одиночный Alt больше не уводит окно в меню (AltMenuBlocker)
            alt = bool(event.modifiers() & Qt.KeyboardModifier.AltModifier)
            # Печатаем решение по каждому левому клику: когда «ничего не
            # происходит», важно знать, какая из трёх причин сработала, а не
            # перебирать их по очереди.
            if self.on_click_report is not None:
                self.on_click_report(
                    f"[input] left click: select_mode={self.select_mode} alt={alt} "
                    f"on_pick={'set' if self.on_pick else 'None'} captured={self._captured}")
            if self.on_pick is not None and (self.select_mode or alt):
                at = event.position()
                self.on_pick(at.x(), at.y())
                # Тот же жест сразу начинает перетаскивание: нажал на объекте,
                # потянул, отпустил. Shift переключает плоскость с
                # горизонтальной на высоту.
                if self.on_drag_begin is not None:
                    # Shift — вторая ось (высота / тангаж), Ctrl — третья (крен).
                    # Ctrl тут свободен только в режиме выбора: без него он сам
                    # и включает выбор, и занимать его вторым смыслом нельзя.
                    mods = event.modifiers()
                    if mods & Qt.KeyboardModifier.ShiftModifier:
                        axis = 1
                    elif self.select_mode and (mods & Qt.KeyboardModifier.ControlModifier):
                        axis = 2
                    else:
                        axis = 0
                    self._dragging = bool(self.on_drag_begin(at.x(), at.y(), axis))
                return

        if self._dragging and not down and event.button() == Qt.MouseButton.LeftButton:
            self._dragging = False
            if self.on_drag_end is not None:
                self.on_drag_end()
            return

        if not self._captured:
            # A click while a game UI is up belongs to that UI, not to capture.
            if self._engine.ui_cursor_visible:
                button = BUTTON.get(event.button())
                if button is not None:
                    pos = event.position().toPoint()
                    self._engine.push_mouse_button(button, down, pos.x(), pos.y())
                    self._emit("button", (button, down, pos.x(), pos.y()))
                return

            # Otherwise the first click grabs the pointer and is swallowed, so
            # that entering the viewport does not also fire the weapon.
            if down:
                self.set_captured(True)
            return

        button = BUTTON.get(event.button())
        if button is None:
            return
        pos = event.position().toPoint()
        self._engine.push_mouse_button(button, down, pos.x(), pos.y())
