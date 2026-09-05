"""Список действий и клавиш движка — для вкладки управления в настройках.

Привязки не консольные переменные: `xrsdk_settings_dump` их не отдаёт, потому
что живут они не в CConsole, а в g_key_bindings, и настраиваются командой
`bind <действие> <клавиша>`. Отсюда и этот модуль: настройки перечисляют
переменные, а управление приходится описывать отдельно.

Обе таблицы сняты с `src/xrEngine/xr_level_controller.cpp` — оттуда же их берёт
и сам движок. Только однопользовательские действия (_sp и _both): сетевых команд
здесь нет, играть по сети SDK не умеет.

Текущие привязки не отсюда: их читает `read_binds()` из user.ltx набора
ресурсов, то есть из того, что движок сохранил сам.
"""

from __future__ import annotations

from pathlib import Path


ACTIONS = (
    'look_around',
    'left',
    'right',
    'up',
    'down',
    'move_around',
    'forward',
    'back',
    'lstrafe',
    'rstrafe',
    'llookout',
    'rlookout',
    'jump',
    'crouch',
    'crouch_toggle',
    'accel',
    'sprint_toggle',
    'turn_engine',
    'cam_1',
    'cam_2',
    'cam_3',
    'cam_4',
    'cam_zoom_in',
    'cam_zoom_out',
    'cam_autoaim',
    'torch',
    'night_vision',
    'show_detector',
    'wpn_1',
    'wpn_2',
    'wpn_3',
    'wpn_4',
    'wpn_5',
    'wpn_6',
    'artefact',
    'wpn_next',
    'wpn_fire',
    'wpn_zoom',
    'wpn_zoom_inc',
    'wpn_zoom_dec',
    'wpn_reload',
    'wpn_func',
    'wpn_firemode_prev',
    'wpn_firemode_next',
    'pause',
    'drop',
    'use',
    'scores',
    'screenshot',
    'enter',
    'quit',
    'console',
    'inventory',
    'active_jobs',
    'map',
    'contacts',
    'ext_1',
    'next_slot',
    'prev_slot',
    'use_bandage',
    'use_medkit',
    'quick_use_1',
    'quick_use_2',
    'quick_use_3',
    'quick_use_4',
    'quick_save',
    'quick_load',
    'alife_command',
    'custom1',
    'custom2',
    'custom3',
    'custom4',
    'custom5',
    'custom6',
    'custom7',
    'custom8',
    'custom9',
    'custom10',
    'custom11',
    'custom12',
    'custom13',
    'custom14',
    'custom15',
    'pda_tab1',
    'pda_tab2',
    'pda_tab3',
    'pda_tab4',
    'pda_tab5',
    'pda_tab6',
    'kick',
    'editor',
    'ui_move',
    'ui_move_left',
    'ui_move_right',
    'ui_move_up',
    'ui_move_down',
    'ui_move_secondary',
    'ui_click_1',
    'ui_click_2',
    'ui_accept',
    'ui_back',
    'ui_action_1',
    'ui_action_2',
    'ui_tab_prev',
    'ui_tab_next',
    'ui_button_1',
    'ui_button_2',
    'ui_button_3',
    'ui_button_4',
    'ui_button_5',
    'ui_button_6',
    'ui_button_7',
    'ui_button_8',
    'ui_button_9',
    'ui_button_0',
    'pda_map_move',
    'pda_map_move_left',
    'pda_map_move_right',
    'pda_map_move_up',
    'pda_map_move_down',
    'pda_map_zoom_in',
    'pda_map_zoom_out',
    'pda_map_zoom_reset',
    'pda_map_show_actor',
    'pda_map_show_legend',
    'pda_filter_toggle',
    'talk_switch_to_trade',
    'talk_log_scroll',
    'talk_log_scroll_up',
    'talk_log_scroll_down',
)

KEYS = (
    ('kA', 'A'),
    ('kB', 'B'),
    ('kC', 'C'),
    ('kD', 'D'),
    ('kE', 'E'),
    ('kF', 'F'),
    ('kG', 'G'),
    ('kH', 'H'),
    ('kI', 'I'),
    ('kJ', 'J'),
    ('kK', 'K'),
    ('kL', 'L'),
    ('kM', 'M'),
    ('kN', 'N'),
    ('kO', 'O'),
    ('kP', 'P'),
    ('kQ', 'Q'),
    ('kR', 'R'),
    ('kS', 'S'),
    ('kT', 'T'),
    ('kU', 'U'),
    ('kV', 'V'),
    ('kW', 'W'),
    ('kX', 'X'),
    ('kY', 'Y'),
    ('kZ', 'Z'),
    ('k1', '1'),
    ('k2', '2'),
    ('k3', '3'),
    ('k4', '4'),
    ('k5', '5'),
    ('k6', '6'),
    ('k7', '7'),
    ('k8', '8'),
    ('k9', '9'),
    ('k0', '0'),
    ('kRETURN', 'Return'),
    ('kESCAPE', 'Escape'),
    ('kBACK', 'Backspace'),
    ('kTAB', 'Tab'),
    ('kSPACE', 'Space'),
    ('kMINUS', 'Minus'),
    ('kEQUALS', 'Equals'),
    ('kLBRACKET', 'Left bracket'),
    ('kRBRACKET', 'Right bracket'),
    ('kBACKSLASH', 'Backslash'),
    ('kNONUSHASH', 'Non US Hash'),
    ('kSEMICOLON', 'Semicolon'),
    ('kAPOSTROPHE', 'Apostrophe'),
    ('kGRAVE', 'Grave'),
    ('kCOMMA', 'Comma'),
    ('kPERIOD', 'Period'),
    ('kSLASH', 'Slash'),
    ('kCAPITAL', 'Caps Lock'),
    ('kF1', 'F1'),
    ('kF2', 'F2'),
    ('kF3', 'F3'),
    ('kF4', 'F4'),
    ('kF5', 'F5'),
    ('kF6', 'F6'),
    ('kF7', 'F7'),
    ('kF8', 'F8'),
    ('kF9', 'F9'),
    ('kF10', 'F10'),
    ('kF11', 'F11'),
    ('kF12', 'F12'),
    ('kPRINTSCREEN', 'Print Screen'),
    ('kSCROLL', 'Scroll Lock'),
    ('kPAUSE', 'Pause'),
    ('kINSERT', 'Insert'),
    ('kHOME', 'Home'),
    ('kPGUP', 'Page Up'),
    ('kDELETE', 'Delete'),
    ('kEND', 'End'),
    ('kPGDN', 'Page Down'),
    ('kRIGHT', 'Right'),
    ('kLEFT', 'Left'),
    ('kDOWN', 'Down'),
    ('kUP', 'Up'),
    ('kNUMLOCK', 'Num Lock'),
    ('kDIVIDE', 'Numpad Divide'),
    ('kMULTIPLY', 'Numpad Multiply'),
    ('kSUBTRACT', 'Numpad Minus'),
    ('kADD', 'Numpad Plus'),
    ('kNUMPADENTER', 'Numpad Enter'),
    ('kNUMPAD1', 'Numpad 1'),
    ('kNUMPAD2', 'Numpad 2'),
    ('kNUMPAD3', 'Numpad 3'),
    ('kNUMPAD4', 'Numpad 4'),
    ('kNUMPAD5', 'Numpad 5'),
    ('kNUMPAD6', 'Numpad 6'),
    ('kNUMPAD7', 'Numpad 7'),
    ('kNUMPAD8', 'Numpad 8'),
    ('kNUMPAD9', 'Numpad 9'),
    ('kNUMPAD0', 'Numpad 0'),
    ('kNUMPADPERIOD', 'Numpad Period'),
    ('kNONUSBACKSLASH', 'Non US Backslash'),
    ('kAPPLICATION', 'Application'),
    ('kPOWER', 'Power'),
    ('kNUMPADEQUALS', 'Numpad Equals'),
    ('kF13', 'F13'),
    ('kF14', 'F14'),
    ('kF15', 'F15'),
    ('kF16', 'F16'),
    ('kF17', 'F17'),
    ('kF18', 'F18'),
    ('kF19', 'F19'),
    ('kF20', 'F20'),
    ('kF21', 'F21'),
    ('kF22', 'F22'),
    ('kF23', 'F23'),
    ('kF24', 'F24'),
    ('kEXECUTE', 'Execute'),
    ('kHELP', 'Help'),
    ('kMENU', 'Menu'),
    ('kSELECT', 'Select'),
    ('kSTOP', 'Stop'),
    ('kREDO', 'Redo'),
    ('kUNDO', 'Undo'),
    ('kCUT', 'Cut'),
    ('kCOPY', 'Copy'),
    ('kPASTE', 'Paste'),
    ('kFIND', 'Find'),
    ('kMUTE', 'Mute'),
    ('kVOLUMEUP', 'Volume Up'),
    ('kVOLUMEDOWN', 'Volume Down'),
    ('kNUMPADCOMMA', 'Numpad Comma'),
    ('kNUMPADEQUALSAS400', 'Equals AS400'),
    ('kINTERNATIONAL1', 'kINTERNATIONAL1'),
    ('kINTERNATIONAL2', 'kINTERNATIONAL2'),
    ('kYEN', 'Yen'),
    ('kINTERNATIONAL4', 'kINTERNATIONAL4'),
    ('kINTERNATIONAL5', 'kINTERNATIONAL5'),
    ('kINTERNATIONAL6', 'kINTERNATIONAL6'),
    ('kINTERNATIONAL7', 'kINTERNATIONAL7'),
    ('kINTERNATIONAL8', 'kINTERNATIONAL8'),
    ('kINTERNATIONAL9', 'kINTERNATIONAL9'),
    ('kHANGUL', 'Hangul'),
    ('kHANJA', 'Hanja'),
    ('kKATAKANA', 'Katakana'),
    ('kHIRAGANA', 'Hiragana'),
    ('kZENHANKAKU', 'Zen-Han-kaku'),
    ('kLANG6', 'kLANG6'),
    ('kLANG7', 'kLANG7'),
    ('kLANG8', 'kLANG8'),
    ('kLANG9', 'kLANG9'),
    ('kALTERASE', 'Alterase'),
    ('kCANCEL', 'Cancel'),
    ('kCLEAR', 'Clear'),
    ('kPRIOR', 'Prior'),
    ('kRETURN2', 'Return 2'),
    ('kSEPARATOR', 'Separator'),
    ('kOUT', 'Out'),
    ('kOPER', 'Oper'),
    ('kCLEARAGAIN', 'Clear Again'),
    ('kCRSEL', 'Crsel'),
    ('kEXSEL', 'Excel'),
    ('kNUMPAD_00', 'Numpad 00'),
    ('kNUMPAD_000', 'Numpad 000'),
    ('kTHOUSANDSSEPARATOR', 'Thousand Separator'),
    ('kDECIMALSEPARATOR', 'Decimal Separator'),
    ('kCURRENCYUNIT', 'Currency Unit'),
    ('kCURRENCYSUBUNIT', 'Currency Subunit'),
    ('kNUMPAD_LEFTPAREN', 'Numpad Left Paren'),
    ('kNUMPAD_RIGHTPAREN', 'Numpad Right Paren'),
    ('kNUMPAD_LEFTBRACE', 'Numpad Left Brace'),
    ('kNUMPAD_RIGHTBRACE', 'Numpad Right Brace'),
    ('kNUMPAD_TAB', 'Numpad Tab'),
    ('kNUMPAD_BACKSPACE', 'Numpad Backspace'),
    ('kNUMPAD_A', 'Numpad A'),
    ('kNUMPAD_B', 'Numpad B'),
    ('kNUMPAD_C', 'Numpad C'),
    ('kNUMPAD_D', 'Numpad D'),
    ('kNUMPAD_E', 'Numpad E'),
    ('kNUMPAD_F', 'Numpad F'),
    ('kNUMPAD_XOR', 'Numpad XOR'),
    ('kNUMPAD_POWER', 'Numpad Power'),
    ('kNUMPAD_PERCENT', 'Numpad Percent'),
    ('kNUMPAD_LESS', 'Numpad Less'),
    ('kNUMPAD_GREATER', 'Numpad Greater'),
    ('kNUMPAD_AMPERSAND', 'Numpad Ampersand'),
    ('kNUMPAD_DBLAMPERSAND', 'Numpad Double Ampersand'),
    ('kNUMPAD_VERTICALBAR', 'Numpad Vertical Bar'),
    ('kNUMPAD_DBLVERTICALBAR', 'Numpad Double Vertical Bar'),
    ('kNUMPAD_COLON', 'Numpad Colon'),
    ('kNUMPAD_HASH', 'Numpad Hash'),
    ('kNUMPAD_SPACE', 'Numpad Space'),
    ('kNUMPAD_AT', 'Numpad At'),
    ('kNUMPAD_EXCLAM', 'Numpad Exclam'),
    ('kNUMPAD_MEMSTORE', 'Numpad Mem Store'),
    ('kNUMPAD_MEMRECALL', 'Numpad Mem Recall'),
    ('kNUMPAD_MEMCLEAR', 'Numpad Mem Clear'),
    ('kNUMPAD_MEMADD', 'Numpad Mem Add'),
    ('kNUMPAD_MEMSUBTRACT', 'Numpad Mem Subtract'),
    ('kNUMPAD_MEMMULTIPLY', 'Numpad Mem Multiply'),
    ('kNUMPAD_MEMDIVIDE', 'Numpad Mem Divide'),
    ('kNUMPAD_PLUSMINUS', 'Numpad Plus-Minus'),
    ('kNUMPAD_CLEAR', 'Numpad Clear'),
    ('kNUMPAD_CLEARENTRY', 'Numpad Clear Entry'),
    ('kNUMPAD_BINARY', 'Numpad Binary'),
    ('kNUMPAD_OCTAL', 'Numpad Octal'),
    ('kNUMPAD_DECIMAL', 'Numpad Decimal'),
    ('kNUMPAD_HEXADECIMAL', 'Numpad Hexadecimal'),
    ('kLCONTROL', 'Left Ctrl'),
    ('kLSHIFT', 'Left shift'),
    ('kLMENU', 'Left Alt'),
    ('kLWIN', 'Left Windows'),
    ('kRCONTROL', 'Right Ctrl'),
    ('kRSHIFT', 'Right Shift'),
    ('kRMENU', 'Right Alt'),
    ('kRWIN', 'Right Windows'),
    ('kMODE', 'Mode'),
    ('kAUDIONEXT', 'Audio Next'),
    ('kAUDIOPREV', 'Audio Prev'),
    ('kAUDIOSTOP', 'Audio Stop'),
    ('kAUDIOPLAY', 'Audio Play'),
    ('kAUDIOMUTE', 'Audio Mute'),
    ('kMEDIASELECT', 'Media Select'),
    ('kWWW', 'WWW'),
    ('kMAIL', 'Mail'),
    ('kCALCULATOR', 'Calculator'),
    ('kCOMPUTER', 'My Computer'),
    ('kNUMPAD_AC_SEARCH', 'AC Search'),
    ('kNUMPAD_AC_HOME', 'AC Home'),
    ('kNUMPAD_AC_BACK', 'AC Back'),
    ('kNUMPAD_AC_FORWARD', 'AC Forward'),
    ('kNUMPAD_AC_STOP', 'AC Stop'),
    ('kNUMPAD_AC_REFRESH', 'AC Refresh'),
    ('kNUMPAD_AC_BOOKMARKS', 'AC Bookmarks'),
    ('kBRIGHTNESSDOWN', 'Brightness Down'),
    ('kBRIGHTNESSUP', 'Brightness Up'),
    ('kDISPLAYSWITCH', 'Display Switch'),
    ('kKBDILLUMTOGGLE', 'Illum Toogle'),
    ('kKBDILLUMDOWN', 'Illum Down'),
    ('kKBDILLUMUP', 'Illum Up'),
    ('kEJECT', 'Eject'),
    ('kSLEEP', 'Sleep'),
    ('kAPP1', 'App 1'),
    ('kAPP2', 'App 2'),
    ('mouse1', 'Left mouse button'),
    ('mouse2', 'Right mouse button'),
    ('mouse3', 'Mouse wheel button'),
    ('mouse4', 'Mouse X1'),
    ('mouse5', 'Mouse X2'),
)


KEY_LABELS = dict(KEYS)

# Разделы — чтобы полторы сотни строк не лежали одной простынёй. Действие,
# не попавшее ни в один, уходит в «Прочее»: список движка длиннее любого
# нашего разбиения, и терять новое действие молча нельзя.
GROUPS: tuple[tuple[str, tuple[str, ...]], ...] = (
    ("Movement", (
        "forward", "back", "lstrafe", "rstrafe", "left", "right", "up", "down",
        "jump", "crouch", "crouch_toggle", "accel", "sprint_toggle",
        "llookout", "rlookout",
    )),
    ("Weapon", (
        "wpn_fire", "wpn_zoom", "wpn_reload", "wpn_func", "wpn_next",
        "wpn_firemode_prev", "wpn_firemode_next",
        "wpn_1", "wpn_2", "wpn_3", "wpn_4", "wpn_5", "wpn_6", "artefact",
    )),
    ("Camera", ("cam_1", "cam_2", "cam_3", "cam_4", "cam_zoom_in", "cam_zoom_out",
                "cam_autoaim")),
    ("Interface", (
        "inventory", "active_jobs", "map", "contacts", "scores", "talk",
        "quit", "console", "screenshot", "pause", "quick_save", "quick_load",
        "buy_menu", "skin_menu", "team_menu",
    )),
    ("Actions", (
        "use", "drop", "torch", "night_vision", "show_detector",
        "use_bandage", "use_medkit", "next_slot", "prev_slot",
    )),
)


def read_binds(gamedata_root) -> dict[str, str]:
    """Что сейчас привязано, по данным самого движка.

    Читаем user.ltx набора ресурсов — файл, который движок пишет сам, — и
    только если его нет, откатываемся на default_controls.ltx. Порядок именно
    такой: user.ltx это текущее состояние, default_controls.ltx это то, с чего
    всё начиналось, и показать второе вместо первого значит соврать.
    """
    root = Path(gamedata_root)
    candidates = [
        root / "_appdata_" / "user.ltx",
        root / "user.ltx",
        root / "gamedata" / "config" / "default_controls.ltx",
        root / "gamedata" / "configs" / "default_controls.ltx",
    ]
    for path in candidates:
        try:
            text = path.read_text(encoding="cp1251", errors="replace")
        except OSError:
            continue
        binds = {}
        for line in text.splitlines():
            parts = line.strip().split()
            if len(parts) >= 3 and parts[0] == "bind":
                binds.setdefault(parts[1], parts[2])
        if binds:
            return binds
    return {}


# Раскладка SDK: то, чем она отличается от штатной. Применяется поверх
# default_controls.ltx, а не вместо него, — иначе пришлось бы держать здесь
# копию всех девяноста привязок и ронять её при каждой правке игры.
#
# Пустая клавиша означает «снять привязку»:
#   * scores снят с Tab — так было, пока режим правки висел на Tab. Сейчас
#     он на левом Alt (Tab в Qt служебная, её забирает обход фокуса), и Tab
#     свободен: захотите вернуть счёт — впишите сюда ("scores", "kTAB");
#   * llookout/rlookout сняты совсем — выглядывание из-за угла стало
#     автоматическим, и две клавиши освободились под use и active_jobs.
SDK_SCHEME: tuple[tuple[str, str], ...] = (
    ("forward", "kW"),
    ("back", "kS"),
    ("lstrafe", "kA"),
    ("rstrafe", "kD"),
    ("accel", "kLCONTROL"),        # медленная ходьба удержанием
    ("sprint_toggle", "kLSHIFT"),  # бег удержанием: движок под -sdk трактует его так
    ("crouch", "kC"),
    ("crouch_toggle", ""),
    ("use", "kE"),
    ("active_jobs", "kQ"),
    ("llookout", ""),
    ("rlookout", ""),
    ("scores", ""),
    ("jump", "kSPACE"),
    ("inventory", "kI"),
    ("map", "kM"),
    ("torch", "kL"),
    ("night_vision", "kN"),
    ("wpn_reload", "kR"),
    ("drop", "kG"),
    ("console", "kGRAVE"),
)

# Клавиши, которые движок держит за собой сам и в раскладке не участвуют:
# F осматривает оружие, левый Alt держит режим правки, средняя кнопка мыши
# переключает то, что делает колесо. Показываем это в интерфейсе, чтобы их
# никто не назначил на что-то ещё и потом не искал, почему «не работает».
#
# Режим правки был на Tab и переехал: Tab в Qt — клавиша обхода фокуса, хост
# забирает её раньше обработчика, и стоило фокусу уйти на поле формы, как Tab
# уводил его дальше по форме. У Alt такой службы нет.
RESERVED: tuple[tuple[str, str], ...] = (
    ("F", "Inspect weapon"),
    ("Left Alt", "Hold to edit"),
    ("Left Alt + RMB", "Grab the object under the cursor"),
    ("Left Alt + LMB", "Throw what is held"),
    ("Left Alt + wheel", "Distance, scale or turn"),
    ("Left Alt + wheel click", "Switch what the wheel does"),
)


def default_scheme(gamedata_root) -> list[tuple[str, str]]:
    """Штатная раскладка игры — то, что лежит в default_controls.ltx."""
    root = Path(gamedata_root)
    for name in ("gamedata/config/default_controls.ltx",
                 "gamedata/configs/default_controls.ltx"):
        path = root / name
        try:
            text = path.read_text(encoding="cp1251", errors="replace")
        except OSError:
            continue
        out = []
        for line in text.splitlines():
            parts = line.strip().split()
            if len(parts) >= 3 and parts[0] == "bind":
                out.append((parts[1], parts[2]))
        if out:
            return out
    return []


def sdk_scheme(gamedata_root) -> list[tuple[str, str]]:
    """Штатная раскладка плюс наши отличия. Порядок важен: наши идут после."""
    return default_scheme(gamedata_root) + list(SDK_SCHEME)
