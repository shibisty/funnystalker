"""Мелкие доводки виджетов Qt, которых не хватает из коробки."""

from __future__ import annotations

from PyQt6.QtCore import QEvent, QObject, QRunnable, Qt, QThreadPool, QTimer, pyqtSignal
from PyQt6.QtWidgets import (
    QAbstractSpinBox, QComboBox, QCompleter, QListWidget, QSlider, QWidget,
)

from .i18n import tr


def searchable(combo: QComboBox) -> QComboBox:
    """Поиск по подстроке в выпадающем списке.

    Свой дополнитель у редактируемого QComboBox ищет только по началу строки:
    набрав «ВОГ», список из трёх сотен артефактов и патронов не сузишь, потому
    что ни одна подпись с этого не начинается. А искать хочется по чему угодно
    из подписи разом - по игровому названию, по секции, по любому куску.

    Дополнитель заводится один раз и живёт на модели самого списка, поэтому
    переживает clear() с последующим наполнением: модель при этом та же.
    """
    combo.setEditable(True)
    combo.setInsertPolicy(QComboBox.InsertPolicy.NoInsert)

    completer = QCompleter(combo.model(), combo)
    completer.setCaseSensitivity(Qt.CaseSensitivity.CaseInsensitive)
    completer.setFilterMode(Qt.MatchFlag.MatchContains)
    completer.setCompletionMode(QCompleter.CompletionMode.PopupCompletion)
    combo.setCompleter(completer)

    # Иначе Qt при потере фокуса подставляет первый попавшийся пункт поверх
    # набранного, и выдать секцию, которой нет в списке, становится нельзя.
    combo.lineEdit().setClearButtonEnabled(True)
    return combo


# Тип груза при перетаскивании секции в кадр. Свой, а не text/plain: на вьюпорт
# можно уронить что угодно из проводника, и принимать оттуда имя файла за
# секцию - верный способ уронить движок.
#
# Живёт здесь, а не в панели каталога, чтобы вьюпорту не приходилось тянуть за
# собой целую панель ради одной строки.
SECTION_MIME = "application/x-xray-section"


def fill_icons_later(widget, entries, icons, batch: int = 24) -> QTimer:
    """Дорисовать иконки после того, как список уже показан.

    Иконка предмета — это распаковка куска сжатого атласа, и стоит она около
    восьми миллисекунд. На триста предметов это две с половиной секунды
    замершего окна ровно в тот момент, когда пользователь открыл вкладку.

    Список появляется сразу, текстом, и остаётся рабочим; иконки приезжают
    порциями по таймеру с нулевой задержкой, то есть между обработкой событий.
    Возвращённый таймер нужно держать живым — иначе Qt соберёт его на первом
    же цикле сборки мусора, и иконки не приедут.
    """
    pending = list(enumerate(entries))
    timer = QTimer(widget)
    timer.setInterval(0)

    def step() -> None:
        if not pending:
            timer.stop()
            return
        for _ in range(batch):
            if not pending:
                break
            index, entry = pending.pop(0)
            icon = icons.icon(entry)
            if icon is None:
                continue
            if isinstance(widget, QListWidget):
                item = widget.item(index)
                if item is not None:
                    item.setIcon(icon)
            else:
                widget.setItemIcon(index, icon)

    timer.timeout.connect(step)
    timer.start()
    return timer


class _Done(QObject):
    ready = pyqtSignal(object)


class _Job(QRunnable):
    def __init__(self, work, done: _Done) -> None:
        super().__init__()
        self._work = work
        self._done = done

    def run(self) -> None:  # noqa: D102 - контракт QRunnable
        try:
            result = self._work()
        except Exception as error:  # noqa: BLE001 - в поток исключение не отдать
            result = error
        self._done.ready.emit(result)


def in_background(work, then):
    """Выполнить `work()` в потоке и вызвать `then(результат)` в главном.

    Обход gamedata — это десятки тысяч обращений к файловой системе: список
    звуков Тени Чернобыля собирается сорок секунд, и всё это время окно не
    отвечает, потому что делается в обработчике showEvent.

    Возвращённый объект нужно держать живым до вызова `then`: Qt соберёт
    приёмник сигнала мусором, и результат придёт в никуда. Исключение из потока
    приходит в `then` как значение — пробросить его наружу неоткуда.
    """
    done = _Done()
    done.ready.connect(then)
    QThreadPool.globalInstance().start(_Job(work, done))
    return done


class KeyedTabs:
    """Вкладки QTabWidget, адресуемые неизменным ключом, а не номером.

    Примесь, а не базовый класс: наследоваться нужно вместе с QTabWidget -
    `class Panel(KeyedTabs, QTabWidget)`. Ключ нужен, потому что вкладки можно
    прятать поштучно, а после первого же скрытия любой расчёт «третья слева»
    начинает врать. Он же служит ключом перевода и ключом в settings.ini.
    """

    def _init_tabs(self) -> None:
        self._tabs: list[tuple[str, QWidget]] = []
        self._hidden: set[str] = set()

    def _add_tab(self, key: str, widget: QWidget) -> None:
        self._tabs.append((key, widget))
        self.addTab(widget, tr(key))

    def take_tabs(self) -> list[tuple[str, QWidget]]:
        """Вынуть все страницы из QTabWidget и отдать их вместе с ключами (net1406).

        Панели переехали из вкладок одного дока в отдельные доки по зонам окна
        (sdk/zones.py). Сам объект остаётся владельцем страниц и их логики -
        перевод, смена движка и набора ресурсов идут через него, как раньше, -
        но на экране его больше нет.
        """
        for _key, widget in self._tabs:
            index = self.indexOf(widget)
            if index >= 0:
                self.removeTab(index)
        return list(self._tabs)

    def tab_keys(self) -> list[str]:
        return [key for key, _ in self._tabs]

    def hidden_tabs(self) -> list[str]:
        return sorted(self._hidden)

    def set_tab_visible(self, key: str, visible: bool) -> None:
        widget = next((w for k, w in self._tabs if k == key), None)
        if widget is None:
            return

        if visible:
            self._hidden.discard(key)
        else:
            self._hidden.add(key)

        index = self.indexOf(widget)
        if not visible:
            if index >= 0:
                self.removeTab(index)
            return
        if index >= 0:
            return

        # Возвращаем на исходное место: порядок вкладок задаётся регистрацией,
        # а не тем, в каком порядке их включали обратно.
        position = 0
        for other_key, other in self._tabs:
            if other_key == key:
                break
            if self.indexOf(other) >= 0:
                position += 1
        self.insertTab(position, widget, tr(key))

    def apply_hidden_tabs(self, keys) -> None:
        keys = set(keys)
        # Все вкладки разом не прячем: пустой QTabWidget выглядит поломкой, а
        # не настройкой, и вернуть его обратно из интерфейса уже нечем.
        if not set(self.tab_keys()) - keys:
            keys = set()
        for key in self.tab_keys():
            self.set_tab_visible(key, key not in keys)

    def retranslate_tabs(self) -> None:
        """Подписи вкладок и, если панель это умеет, её собственный перевод."""
        for key, widget in self._tabs:
            index = self.indexOf(widget)
            if index >= 0:
                self.setTabText(index, tr(key))
            if hasattr(widget, "retranslate"):
                widget.retranslate()


class InputGuard(QObject):
    """Гасит колесо над списками, счётчиками и ползунками. Ставится на QApplication.

    Штатное поведение QComboBox: навёл мышь, крутанул — значение сменилось. В
    обычной программе это мелочь, здесь — молча изменённая настройка движка,
    которую никто не выбирал. Открытый список крутится как обычно: это уже
    другой виджет.

    Клавиши этот сторож НЕ трогает, и это важно. Ввод доходит до движка не
    через SDL, а через мост `qt_input.InputBridge` — фильтр событий на самом
    вьюпорте, который ловит KeyPress и отдаёт скан-код в `xrsdk_push_key`.
    Фильтры на QApplication работают РАНЬШЕ объектных, поэтому попытка гасить
    здесь игровые клавиши забрала их у моста и выключила в игре всё разом.
    Tab, если он уходит в обход фокуса, — это признак того, что фокус не на
    картинке движка; лечится это возвратом фокуса вьюпорту, а не глушением
    клавиатуры на весь процесс.
    """

    def __init__(self, viewport=None, parent=None) -> None:
        super().__init__(parent)
        self._viewport = viewport

    def eventFilter(self, obj, event):  # noqa: N802 - именование Qt
        if (event.type() == QEvent.Type.Wheel
                and isinstance(obj, (QComboBox, QAbstractSpinBox, QSlider))):
            event.ignore()
            return True
        return False
