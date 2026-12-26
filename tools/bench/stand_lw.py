#!/usr/bin/env python3
"""mm5 (doc/library_plan.md LW3c): стенд мира библиотеки мувимейкера одной командой.

    stand_lw.bat [проект] [ключи] [-- ключи движка]

Запускает xrFrame на уровне игры, открывает мир библиотеки командами lw_* (dg/dg_library.h), ждёт, пока он
прочитается вокруг камеры (с mm11 мир - локация: уровень игры под ним не рисуется, от движка в кадре небо и погода; ключ
-over - рисовать и уровень), и собирает из лога движка строки [LW] в tools/bench/last_lw.txt (весь лог - рядом,
last_lw_log.txt; у прогона -baseline - last_lw_baseline.txt и last_lw_baseline_log.txt). С mm8 мир рисуется: стенд кладёт
шейдеры мира (res/gamedata/shaders/dg/lw_*) в каталог шейдеров игры и снимает три кадра в tools/bench: last_lw_shot0.png -
до открытия мира, last_lw_shot1.png - мир из той же точки, last_lw_shot2.png - сверху. Раньше: мир только течёт и считает, что положил бы на видеокарту.

  проект        файл .smm, папка проекта или moviedata_<id>; без него - переменная XR_LW_PROJECT
  -world имя    мир библиотеки, если их несколько (по умолчанию первый)
  -at x y z     точка мира библиотеки, из которой смотрит камера (по умолчанию 6350 12 3556)
  -over         рисовать и уровень игры под миром (lw_level 1), как было до mm11
  -lift м       поднять мир библиотеки над уровнем игры на столько метров (камера движка выше на столько же, вид на мир
                тот же): проверить, что на снимке от уровня игры (его вода, земля), а что от мира
  -range м      дальность (160)
  -secs с       сколько ждать после открытия (25)
  -threads n    рабочих потоков чтения (по умолчанию решает движок: половина логических ядер, от 2 до 8)
  -queue n      сколько моделей и уровней может быть в работе на каждый поток (32)
  -budget n     бюджет треугольников кадра (25000000: при 6000000 движок выбрасывает по размеру на экране четыре
                объекта из пяти - замер mm11 в doc/library_plan.md)
  -ground м     дальность земли мира до края плитки (640)
  -noground     без земли (lw_ground 0), как до mm12
  -nodetail     земля без слоёв по маскам (lw_gdetail 0), как в mm12
  -noshadow     мир не рисуется в карты тени солнца (lw_shadow 0), как до mm14
  -gdetail С Р  смешивание слоёв земли по высоте и сила их нормалей (lw_gdetail 1 С Р; без ключа - как решит движок:
                12 и 1)
  -weather имя  погода игры на время прогона (default_clear, default_cloudy, default_rain, default_thunder): без ключа
                игра выбирает её сама, от прогона к прогону разную, и тени солнца в пасмурную не видны. Ставится
                командой run_string level.set_weather(...) - в настройки игры не пишется
  -tag имя      сохранить итог прогона под именем: сводка, лог и снимки копируются в tools/bench/last_lw_<имя>.txt,
                last_lw_<имя>_log.txt, last_lw_<имя>_shot<N>.png - несколько прогонов подряд не затирают друг друга
  -oldclouds    свет облаков движка как до mm15 (dg_clouds_floor 0, dg_clouds_tone 0, dg_clouds_day 0): с чем сравнивать
                пасмурный кадр
  -clouds П Т   «потолок темноты» света в облаке и доля уровня погоды в свете низа облаков (dg_clouds_floor П,
                dg_clouds_tone Т; без ключа - как решит движок: 0.15 и 1)
  -day Д В      свет дня под облачностью: доля солнца времени суток в яркости облаков и неба и доля света дня, что
                остаётся воздуху под сплошным слоем (dg_clouds_day Д, dg_clouds_under В; без ключа - 1 и 0.3).
                Все четыре настройки в файл настроек игры не сохраняются
  -sweep        после снимка мира - серия снимков той же точки с разными настройками света облаков
                (last_lw_sky_<имя>.png, список - SWEEP в этом файле): одна сборка и один прогон вместо нескольких
  -rt           трассировка лучей (mm16): когда мир прочитался - построить структуры ускорения его сеток (lw_rt 1),
                дождаться и записать в сводку, что умеет устройство, сколько структур построено, сколько видеопамяти
                они заняли и за сколько секунд; снимок после этого - last_lw_rt.png (картинка та же, что на shot1).
                mm19: затем - мир лучами (lw_rt_view 1-4) и рядом то же из G-буфера (r_view 1-3): снимки last_lw_rt_<вид>.png
                и last_lw_rt_<вид>_raster.png; доля точек, где луч и G-буфер сошлись, - в сводке
  -sun [N]      тень от солнца лучами (mm20, lw_rt_sun): та же точка с тенью от карт и лучами (N лучей на пиксель; без числа -
                1) - кадр и только свет (r_view 5): снимки last_lw_rt_sun_maps.png, last_lw_rt_sun_rays.png и те же с
                _light; время лучей - в сводке. Структуры ускорения строятся и без -rt
  -mats         материалы (mm21, lw_mat): та же точка без карт материалов и с ними - кадр, нормали, блеск и свет (r_view 2,
                4, 5): снимки last_lw_rt_mats_off.png, last_lw_rt_mats_on.png и те же с _normals, _gloss, _light
  -path [N]     кадр лучами с накоплением (mm22, lw_path, lw_shot): N путей на пиксель (без числа - 128). Рядом обычный кадр той
                же точки (last_lw_rt_path_raster.png), кадр лучами в файлы last_lw_rt_path.png и .exr, он же с вырезом
                по уровню размером с пиксель (last_lw_rt_path_hard.png), эталон - по самым подробным текстурам, вчетверо
                больше путей (last_lw_rt_path_exact.png), и он же в окне (last_lw_rt_path_window.png)
  -cmd "строка"  консольная команда движка перед снимками лучами (можно несколько раз); настройку игры, которую она меняет,
                стенд обратно не ставит
  -hpb Г Н      куда смотрит камера: поворот и наклон в градусах (без ключа - 0 и -10)
  -rtbudget N   сколько треугольников строить за шаг мира (без ключа - как решит движок, 400000)
  -rtsecs с     сколько ждать построения (20)
  -level имя    уровень игры (STAND_LEVEL или zaton)
  -render ключ  -rng или -rdg (STAND_RENDER или -rng)
  -cfg имя      конфигурация сборки (STAND_CFG или Mixed)
  -game папка   каталог игры (STAND_GAME или C:\\games\\stalker\\Call of Pripyat)
  -exe файл     другой xrFrame
  -baseline     тот же прогон без мира библиотеки (ни одной команды lw_*): с чем сравнивать код возврата движка
  -probe        после снимка мира - по снимку на каждый выключенный этап кадра движка (last_lw_probe_<этап>.png):
                видно, какой проход рисует то, чего в мире нет. Этапы включаются обратно, в настройки игры не пишутся
  -probe0       те же снимки, но до открытия мира - на уровне игры (после снимка last_lw_shot0.png): чей проход
                рисует то, что видно в небе и над горизонтом и без мира
  -noshaders    не копировать шейдеры мира в каталог игры (gamedata\\shaders\\dg)
  -noshot       без снимков кадра
  -nodraw       мир не рисовать (lw_draw 0): только поток данных, как до mm8
  -tex N        наибольшая сторона текстур (lw_tex; 0 - без текстур; без ключа - как решит движок, 4096); сколько нужно каждой,
                движок решает сам по расстоянию (mm24)
  -texmb N      сколько мегабайт видеопамяти можно занять текстурами мира (без ключа - четверть видеопамяти)
  -accept MS    сколько миллисекунд кадра можно тратить на приём прочитанного (lw_accept; без ключа - 2)
Код возврата: 0 - мир открылся и отчитался (с -baseline - движок дошёл до конца); 1 - нет; 2 - стенд не запустился."""
import filecmp
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BENCH = os.path.join(ROOT, "tools", "bench")
SUMMARY = os.path.join(BENCH, "last_lw.txt")
LOG_COPY = os.path.join(BENCH, "last_lw_log.txt")
SCRIPT = os.path.join(BENCH, "last_lw_bench.txt")
SHOT = os.path.join(BENCH, "last_lw_shot%d.png")       # снимки кадра: 0 - до мира, 1 - мир, 2 - сверху
PROBE_SHOT = os.path.join(BENCH, "last_lw_probe_%s.png")  # -probe: снимок с выключенным этапом кадра
SKY_SHOT = os.path.join(BENCH, "last_lw_sky_%s.png")      # -sweep: снимок с настройками света облаков
RT_SHOT = os.path.join(BENCH, "last_lw_rt.png")            # -rt: снимок после построения структур ускорения
RT_VIEW_SHOT = os.path.join(BENCH, "last_lw_rt_%s.png")    # -rt (mm19): проверочные виды лучами и те же виды G-буфера
RT_VIEWS = [("colour", 1), ("normals", 2), ("depth", 3), ("difference", 4), ("material", 5)]   # lw_rt_view N; r_view N - то же без лучей (кроме 4 и 5)
SUN_SHOTS = ["sun_%s%s" % (how, what) for how in ("maps", "rays") for what in ("", "_light")]   # -sun (mm20): last_lw_rt_<имя>.png
MAT_VIEWS = [("", 0), ("_normals", 2), ("_gloss", 4), ("_light", 5)]                            # -mats (mm21): r_view N
MAT_SHOTS = ["mats_%s%s" % (how, what) for how in ("off", "on") for what, _n in MAT_VIEWS]
PATH_SHOTS = ["path_raster", "path", "path_hard", "path_exact", "path_window"]                                # -path (mm22)
PATH_WAIT = 600                                                                                 # столько секунд ждать один кадр лучами
# -sweep (mm15): (имя снимка, dg_clouds_floor, dg_clouds_tone, dg_clouds_day, dg_clouds_under). Настройки не
# сохраняются (NoSave); после серии возвращаются значения движка - последняя строка списка.
SWEEP = [("old", 0.0, 0.0, 0.0, 0.3),          # как до mm15: свет облаков и яркость неба от солнца ключа погоды
         ("floor", 0.15, 0.0, 0.0, 0.3),       # только «потолок темноты» и диффузия сквозь толщу
         ("day", 0.15, 0.0, 1.0, 0.3),         # + свет дня: облака освещены солнцем времени суток
         ("day_tone_half", 0.15, 0.5, 1.0, 0.3),   # + низ облаков наполовину к уровню куба погоды
         ("floor30", 0.3, 0.0, 1.0, 0.3),      # свет дня и порог вдвое выше, без уровня погоды
         ("under10", 0.15, 1.0, 1.0, 0.1),     # воздуху под слоем - десятая света дня
         ("under100", 0.15, 1.0, 1.0, 1.0),    # воздуху под слоем - весь свет дня
         ("engine", 0.15, 1.0, 1.0, 0.3)]      # как решит движок: свет дня и уровень погоды целиком
# -probe: (имя снимка, команда, команда обратно). r_view и этапы r_stage_* в настройки игры не сохраняются
# (NoSave); dg_water_debug - отладочный вид воды движка (обычно 0); lw_draw 0 - тот же миг без мира.
PROBES = [("view_depth", "r_view 3", "r_view 0"),          # разбор кадра движка: глубина, альбедо, нормали, свет
          ("view_albedo", "r_view 1", "r_view 0"),
          ("view_normal", "r_view 2", "r_view 0"),
          ("view_light", "r_view 5", "r_view 0"),
          ("forward", "r_stage_cb_forward 0", "r_stage_cb_forward 1"),
          ("scene_copy", "r_stage_cb_scene_copy 0", "r_stage_cb_scene_copy 1"),
          ("ssr", "r_stage_cb_ssr 0", "r_stage_cb_ssr 1"),
          ("fog", "r_stage_cb_fog 0", "r_stage_cb_fog 1"),
          ("sky", "r_stage_cb_sky 0", "r_stage_cb_sky 1"),
          ("distort", "r_stage_cb_distort 0", "r_stage_cb_distort 1"),
          ("volumetric", "r_stage_cb_volumetric 0", "r_stage_cb_volumetric 1"),
          ("wallmarks", "r_stage_rp_wallmarks 0", "r_stage_rp_wallmarks 1"),
          ("gbuffer_depth", "r_stage_rp_gbuffer_depth 0", "r_stage_rp_gbuffer_depth 1"),
          ("taa", "r_stage_cb_taa 0", "r_stage_cb_taa 1"),
          ("water_debug1", "dg_water_debug 1", "dg_water_debug 0"),
          ("water_debug3", "dg_water_debug 3", "dg_water_debug 0"),
          ("no_world", "lw_draw 0", "lw_draw 1"),
          # mm15: свет облаков движка - как до mm15 и без уровня погоды (настройки NoSave; ждать дольше: облака
          # сходятся к настройке несколько секунд)
          ("clouds_before_mm15", "dg_clouds_floor 0|dg_clouds_tone 0|dg_clouds_day 0", "dg_clouds_floor 0.15|dg_clouds_tone 1|dg_clouds_day 1", 6.0),
          ("clouds_no_weather_level", "dg_clouds_tone 0", "dg_clouds_tone 1", 6.0)]
CAMERA = (0.0, 60.0, 0.0)                                # где камера стоит в мире движка
NT_STATUS = {0xC0000005: "нарушение доступа", 0xC0000135: "не найдена DLL", 0xC0000409: "переполнение стека или abort",
             0xC000001D: "недопустимая инструкция", 0x80000003: "точка останова (assert)", 0xC00000FD: "переполнение стека"}


class Usage(Exception):
    pass


def parse(argv):
    o = {"project": os.environ.get("XR_LW_PROJECT", ""), "world": "", "at": (6350.0, 12.0, 3556.0), "range": 160.0, "secs": 25.0,
         "threads": 0, "queue": 0, "tex": -1, "texmb": 0, "accept": 0.0, "budget": 25000000, "ground": 640.0, "noground": False, "nodetail": False, "gdetail": None, "noshadow": False, "level": os.environ.get("STAND_LEVEL") or "zaton",
         "render": os.environ.get("STAND_RENDER") or "-rng", "cfg": os.environ.get("STAND_CFG") or "Mixed",
         "game": os.environ.get("STAND_GAME") or r"C:\games\stalker\Call of Pripyat", "mode": os.environ.get("STAND_MODE") or "-cop",
         "exe": "", "extra": [], "hpb": (0.0, -10.0), "sun": 0, "path": 0, "cmd": [], "mats": False, "rt": False, "rtbudget": 0, "rtsecs": 20.0, "lift": 0.0, "weather": "", "tag": "", "oldclouds": False, "clouds": None, "day": None, "sweep": False, "probe": False, "probe0": False, "over": False, "baseline": False, "noshaders": False, "noshot": False, "nodraw": False}
    i = 0
    while i < len(argv):
        a = argv[i]

        def take(n=1):
            nonlocal i
            if i + n >= len(argv):
                raise Usage("ключу %s нужно значений: %d" % (a, n))
            got = argv[i + 1:i + 1 + n]
            i += n
            return got
        if a == "--":
            o["extra"] = argv[i + 1:]
            break
        if a in ("-h", "--help", "/?"):
            raise Usage("")
        if a in ("-baseline", "-noshaders", "-noshot", "-nodraw", "-probe", "-probe0", "-over", "-noground", "-nodetail", "-noshadow", "-oldclouds", "-sweep", "-rt", "-mats"):
            o[a[1:]] = True
        elif a == "-at":
            try:
                o["at"] = tuple(float(v) for v in take(3))
            except ValueError:
                raise Usage("-at x y z: нужны три числа")
        elif a == "-hpb":
            try:
                o["hpb"] = tuple(float(v) for v in take(2))
            except ValueError:
                raise Usage("-hpb поворот наклон: нужны два числа")
        elif a == "-sun":                                     # mm20: число лучей можно не называть
            o["sun"] = 1
            if i + 1 < len(argv) and argv[i + 1].isdigit():
                o["sun"] = max(1, min(int(take()[0]), 64))
        elif a == "-path":                                    # mm22: и число путей
            o["path"] = 128
            if i + 1 < len(argv) and argv[i + 1].isdigit():
                o["path"] = max(1, min(int(take()[0]), 65536))
        elif a == "-cmd":
            o["cmd"].append(take()[0])
        elif a == "-clouds":
            try:
                o["clouds"] = tuple(float(v) for v in take(2))
            except ValueError:
                raise Usage("-clouds потолок тон: нужны два числа")
        elif a == "-day":
            try:
                o["day"] = tuple(float(v) for v in take(2))
            except ValueError:
                raise Usage("-day доля под_слоем: нужны два числа")
        elif a == "-gdetail":
            try:
                o["gdetail"] = tuple(float(v) for v in take(2))
            except ValueError:
                raise Usage("-gdetail смешивание рельеф: нужны два числа")
        elif a in ("-range", "-secs", "-accept", "-lift", "-ground", "-rtsecs"):
            try:
                o[a[1:]] = float(take()[0])
            except ValueError:
                raise Usage("%s: нужно число" % a)
        elif a in ("-threads", "-budget", "-queue", "-tex", "-texmb", "-rtbudget"):
            try:
                o[a[1:]] = int(take()[0])
            except ValueError:
                raise Usage("%s: нужно целое" % a)
        elif a in ("-world", "-level", "-cfg", "-game", "-exe"):
            o[a[1:]] = take()[0]
        elif a == "-tag":
            o["tag"] = take()[0]
            if not o["tag"].replace("_", "").isalnum():       # имя идёт в имена файлов
                raise Usage("-tag: имя - буквы, цифры и подчёркивания")
        elif a == "-weather":
            o["weather"] = take()[0]
            if not o["weather"].replace("_", "").isalnum():   # имя уходит в строку скрипта игры
                raise Usage("-weather: имя погоды - буквы, цифры и подчёркивания")
        elif a == "-render":
            v = take()[0]
            o["render"] = v if v.startswith("-") else "-" + v
        elif a.startswith("-"):
            raise Usage("неизвестный ключ %s" % a)
        else:
            o["project"] = a
        i += 1
    return o


def game_setting(o, name, default):
    """значение настройки игры из _appdata_/user.ltx; default - нет файла или строки"""
    try:
        with open(os.path.join(o["game"], "_appdata_", "user.ltx"), encoding="cp1251", errors="replace") as f:
            for s in f:
                w = s.split()
                if len(w) == 2 and w[0] == name and re.fullmatch(r"-?[0-9.]+", w[1]):
                    return w[1]
    except OSError:
        pass
    return default


def bench_text(o):
    """скрипт стенда xrFrame (tools/bench/README.md): камера, команды lw_*, ожидание, отчёт"""
    camera = (CAMERA[0], CAMERA[1] + o["lift"], CAMERA[2])   # -lift: мир и камера выше над уровнем игры
    # -weather: погода прогона - до снимков; несколько секунд на то, чтобы небо и облака движка сошлись к ней
    weather = ['cmd run_string level.set_weather("%s", true)' % o["weather"], "wait 8"] if o["weather"] else []
    # mm21: погода до этого была случайной - дождь при старте оставлял бы всё мокрым (цвет G-буфера темнее в 0,7 раза);
    # при dg_wet_time 0 мокро только под дождём. Настройка сохраняется игрой - сразу вернуть прежнюю
    weather += ["cmd dg_wet_time 0", "wait 1", "cmd dg_wet_time %s" % game_setting(o, "dg_wet_time", "2")] if weather else []
    # mm15: свет облаков движка (настройки не сохраняются): как до mm15 или свои числа - до погоды и снимков
    clouds = (0.0, 0.0) if o["oldclouds"] else o["clouds"]
    day = (0.0, 0.3) if o["oldclouds"] else o["day"]
    if day:
        weather = ["cmd dg_clouds_day %g" % day[0], "cmd dg_clouds_under %g" % day[1]] + weather
    if clouds:
        weather = ["cmd dg_clouds_floor %g" % clouds[0], "cmd dg_clouds_tone %g" % clouds[1]] + weather
    if o["baseline"]:
        return "\n".join(["# написан tools/bench/stand_lw.py (-baseline): прогон без мира библиотеки",
                          "cam %g,%g,%g hpb 0,-10,0" % camera, "warm 30"] + weather + ["wait %g" % o["secs"], "quit"]) + "\n"
    anchor = tuple(o["at"][k] - camera[k] for k in range(3))
    world = ' "" %s' % o["world"] if o["world"] else ""
    shot = (lambda k: ["shot %s" % SHOT % k]) if not o["noshot"] else (lambda k: [])
    sweep = []
    if o["sweep"] and not o["noshot"]:                    # mm15: та же точка, разные настройки света облаков
        for name, floor, tone, dayk, under in SWEEP:
            sweep += ["cmd dg_clouds_floor %g" % floor, "cmd dg_clouds_tone %g" % tone, "cmd dg_clouds_day %g" % dayk,
                      "cmd dg_clouds_under %g" % under, "wait 6", "shot %s" % SKY_SHOT % name]
        if clouds or day:                                 # серия кончается настройками движка: вернуть свои
            sweep += ["cmd dg_clouds_floor %g" % (clouds or (0.15, 1.0))[0], "cmd dg_clouds_tone %g" % (clouds or (0.15, 1.0))[1],
                      "cmd dg_clouds_day %g" % (day or (1.0, 0.3))[0], "cmd dg_clouds_under %g" % (day or (1.0, 0.3))[1], "wait 2"]
    probe = []
    if (o["probe"] or o["probe0"]) and not o["noshot"]:
        for name, on, back, *rest in PROBES:              # несколько команд - через |, четвёртое поле - сколько ждать
            if o["probe0"] and name == "no_world":
                continue                                  # мира ещё нет
            wait = rest[0] if rest else 1.5
            probe += ["cmd %s" % c for c in on.split("|")] + ["wait %g" % wait, "shot %s" % PROBE_SHOT % name] + ["cmd %s" % c for c in back.split("|")]
            if wait > 1.5:
                probe += ["wait %g" % wait]               # и обратно сойтись - до следующего снимка
        probe += ["wait 1.5"]
    probe0, probe = (probe, []) if o["probe0"] else ([], probe)
    rt = []
    if o["rt"]:                                           # mm16: структуры ускорения сеток - когда мир уже прочитан
        rt = ["cmd lw_rt 1 %d" % o["rtbudget"] if o["rtbudget"] > 0 else "cmd lw_rt 1", "wait %g" % o["rtsecs"], "cmd lw_stat"]
        rt += [] if o["noshot"] else ["shot %s" % RT_SHOT]
        for name, n in RT_VIEWS:                          # mm19: вид лучами и тот же вид из G-буфера
            if n < 4 and not o["noshot"]:
                rt += ["cmd lw_rt_view 0", "cmd r_view %d" % n, "wait 1.5", "shot %s" % RT_VIEW_SHOT % (name + "_raster"), "cmd r_view 0"]
            rt += ["cmd lw_rt_view %d" % n, "wait 4"] + ([] if o["noshot"] else ["shot %s" % RT_VIEW_SHOT % name])
        rt += ["cmd lw_rt_view 0", "wait 1.5", "cmd lw_stat"]
    if o["sun"]:                                          # mm20: одна точка, тень от карт и лучами: кадр и только свет
        if not o["rt"]:
            rt = ["cmd lw_rt 1 %d" % o["rtbudget"] if o["rtbudget"] > 0 else "cmd lw_rt 1", "wait %g" % o["rtsecs"]]
        for how in ("maps", "rays"):
            rt += ["cmd lw_rt_sun %d %d" % (how == "rays", o["sun"]), "wait %d" % (10 if how == "rays" else 3)]
            rt += [] if o["noshot"] else ["shot %s" % RT_VIEW_SHOT % ("sun_" + how), "cmd r_view 5", "wait 1.5",
                                          "shot %s" % RT_VIEW_SHOT % ("sun_%s_light" % how), "cmd r_view 0"]
        rt += ["cmd lw_stat", "cmd lw_rt_sun 0"]
    if o["path"] and not o["noshot"]:                     # mm22: обычный кадр и кадр лучами: в файлы и в окне
        if not (o["rt"] or o["sun"]):
            rt = ["cmd lw_rt 1 %d" % o["rtbudget"] if o["rtbudget"] > 0 else "cmd lw_rt 1", "wait %g" % o["rtsecs"]]
        at = lambda name: RT_VIEW_SHOT % name
        exr = at("path")[:-4] + ".exr"
        rt += ["cmd %s" % c for c in o["cmd"]] + (["wait 4"] if o["cmd"] else [])
        rt += ["shot %s" % at("path_raster"),
               'cmd lw_shot "%s" %d' % (at("path"), o["path"]), "file %d %s" % (PATH_WAIT, at("path")),
               "cmd lw_path_light 1 0.003 8 0",
               'cmd lw_shot "%s" %d' % (at("path_hard"), o["path"]), "file %d %s" % (PATH_WAIT, at("path_hard")),
               "cmd lw_path_light 1 0.003 8 1 0",
               'cmd lw_shot "%s" %d' % (at("path_exact"), 4 * o["path"]), "file %d %s" % (PATH_WAIT, at("path_exact")),
               "cmd lw_path_light 1 0.003 8 1 0.5",
               'cmd lw_shot "%s" 16' % exr, "file %d %s" % (PATH_WAIT, exr),
               "cmd lw_path 1", "wait 8", "shot %s" % at("path_window"), "cmd lw_stat", "cmd lw_path 0", "wait 1"]
    if o["mats"] and not o["noshot"]:                     # mm21: одна точка без карт материалов и с ними
        for how in ("off", "on"):
            rt += ["cmd lw_mat %d" % (how == "on"), "wait 3"]
            for what, n in MAT_VIEWS:
                rt += ["cmd r_view %d" % n, "wait 1.5", "shot %s" % RT_VIEW_SHOT % ("mats_" + how + what)]
            rt += ["cmd r_view 0"]
    lines = ["# написан tools/bench/stand_lw.py - не править: перезаписывается каждым запуском",
             "cam %g,%g,%g hpb %g,%g,0" % (camera + o["hpb"]),
             "warm 30"] + weather + shot(0) + probe0 + [
             "cmd lw_draw %d" % (0 if o["nodraw"] else 1),
             "cmd lw_level %d" % (1 if o["over"] else 0),      # mm11: 0 - мир и есть локация
             "cmd lw_threads %d" % o["threads"] if o["threads"] else "cmd lw_threads",
             "cmd lw_queue %d" % o["queue"] if o["queue"] else "cmd lw_queue",
             ("cmd lw_tex %d %d" % (max(o["tex"], 0), o["texmb"]) if o["texmb"] else "cmd lw_tex %d" % o["tex"]) if o["tex"] >= 0
             else ("cmd lw_tex 4096 %d" % o["texmb"] if o["texmb"] else "cmd lw_tex"),
             "cmd lw_accept %g" % o["accept"] if o["accept"] else "cmd lw_accept",
             "cmd lw_range %g" % o["range"],
             "cmd lw_budget %d" % o["budget"],
             "cmd lw_ground %d %g" % (0 if o["noground"] else 1, o["ground"]),   # mm12: земля мира
             "cmd lw_shadow %d" % (0 if o["noshadow"] else 1),                    # mm14: мир в картах тени солнца
             ("cmd lw_gdetail %d %g %g" % ((0 if o["nodetail"] else 1,) + o["gdetail"])) if o["gdetail"]
             else "cmd lw_gdetail %d" % (0 if o["nodetail"] else 1),              # mm13: слои земли по маскам
             "cmd lw_anchor %.3f %.3f %.3f" % anchor,
             "cmd lw_log 600",
             "cmd lw_open%s" % world,                      # путь - из XR_LW_PROJECT: консоли он не нужен
             "wait %g" % o["secs"],
             "cmd lw_stat"] + shot(1) + rt + sweep + probe + ([
             "cam %g,%g,%g hpb 0,-40,0" % (camera[0], camera[1] + 90.0, camera[2]),     # тот же участок сверху
             "wait 8",
             "cmd lw_stat"] + shot(2) if not o["noshot"] else []) + [
             "cmd lw_close",
             "quit"]
    return "\n".join(lines) + "\n"


def put_shaders(game, out):
    """шейдеры мира - в каталог шейдеров игры (движок читает их из $game_shaders$\\dg). -> можно ли рисовать"""
    src = sorted(glob.glob(os.path.join(ROOT, "res", "gamedata", "shaders", "dg", "lw_*")))
    dst = os.path.join(game, "gamedata", "shaders", "dg")
    if not src:
        out.append("шейдеры мира: нет res/gamedata/shaders/dg/lw_* в движке")
        return False
    if not os.path.isdir(dst):
        out.append("шейдеры мира: нет каталога %s - движок берёт шейдеры из другого места, скопируйте lw_* туда сами" % dst)
        return False
    copied, same = [], []
    for p in src:
        to = os.path.join(dst, os.path.basename(p))
        with open(p, "rb") as f:
            data = f.read()
        try:
            with open(to, "rb") as f:
                if f.read() == data:
                    same.append(os.path.basename(p))
                    continue
        except OSError:
            pass
        try:
            with open(to, "wb") as f:
                f.write(data)
        except OSError as e:
            out.append("шейдеры мира: %s не записан: %s" % (to, e))
            return False
        copied.append(os.path.basename(p))
    out.append("шейдеры мира в %s: скопированы %s; уже были те же %s" % (dst, ", ".join(copied) or "-", ", ".join(same) or "-"))
    return True


def unregistered_commands():
    """команды lw_*, которые модуль мира понимает, а консоль движка не знает (нет строки RenderCVar::A в
    xrRender_console.cpp): такая команда в прогоне даст Unknown command - так было с lw_rt в первом прогоне mm16"""
    render = os.path.join(ROOT, "src", "Engine", "Render", "xrRender")
    try:
        with open(os.path.join(render, "dg", "dg_library.cpp"), encoding="utf-8", errors="replace") as f:
            module = f.read()
        with open(os.path.join(render, "xrRender_console.cpp"), encoding="utf-8", errors="replace") as f:
            console = f.read()
    except OSError:
        return []
    names = sorted(set(part.split('"')[0] for part in module.split('what == "')[1:]))
    return ["lw_" + n for n in names if 'RenderCVar::A("lw_%s"' % n not in console]


def keep_game(game):
    """настройки и сохранения игры - в сторону: переход на другой уровень делает автосохранение поверх прежнего (mm22). ->
    (временная папка, [(файл игры, его копия)])"""
    root = os.path.join(game, "_appdata_")
    aside, kept = tempfile.mkdtemp(prefix="stand_lw_keep_"), []
    files = [os.path.join(root, "user.ltx")] + glob.glob(os.path.join(root, "savedgames", "**", "*.*"), recursive=True)
    for src in files:
        if os.path.isfile(src):
            dst = os.path.join(aside, os.path.relpath(src, root))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(src, dst)
            kept.append((src, dst))
    return aside, kept


def give_back(aside, kept):
    """вернуть то, что прогон изменил; новых файлов не трогает. -> имена возвращённых"""
    back = []
    for src, dst in kept:
        if not os.path.isfile(src) or not filecmp.cmp(src, dst, shallow=False):
            shutil.copy2(dst, src)
            back.append(os.path.basename(src))
    shutil.rmtree(aside, ignore_errors=True)
    return back


def newest_log(game, since):
    logs = [p for p in glob.glob(os.path.join(game, "_appdata_", "logs", "openxray_*.log")) if os.path.getmtime(p) >= since - 2]
    return max(logs, key=os.path.getmtime) if logs else ""


def read_lines(path):
    with open(path, "rb") as f:
        data = f.read()
    for enc in ("utf-8", "cp1251"):
        try:
            return data.decode(enc).splitlines()
        except UnicodeDecodeError:
            continue
    return data.decode("utf-8", "replace").splitlines()


def digest(lines):
    """что из лога идёт в сводку: строки мира, ход скрипта, признаки падения"""
    world, bench, trouble, quit_seen = [], [], [], False
    shader = []                                           # строки о шейдерах мира и то, что компилятор сказал над ними
    for n, ln in enumerate(lines):
        s = ln.strip()
        if any(k in s for k in ("lw_static", "lw_ground", "lw_shadow", "lw_sun", "cs_lw_", "ps_lw_", "vs_lw_")) and "[LW]" not in s and not s.startswith("* bench:"):
            for prev in lines[max(0, n - 14):n + 1]:
                if prev.strip() and prev.strip() not in shader:
                    shader.append(prev.strip())
        if "[LW]" in s:
            world.append(s)
        elif s.startswith("* bench:") or s.startswith("! bench:"):
            bench.append(s)
        elif "KERNEL:QUIT" in s:
            quit_seen = True
        elif any(k in s for k in ("FATAL ERROR", "stack trace:", "Unhandled exception", "Expression    :", "Description   :", "device removed",
                                  "! SDK-only command:  lw_", "! Unknown command:  lw_", "DEVICE_REMOVED", "DXGI_ERROR",
                                  "! screenshot:", "Failed to make a screenshot",
                                  # mm15: шейдеры облаков движка не собрались, настройки облаков или погода стенда не приняты
                                  "! dg: shader 'cs_c", "! dg: shader 'cs_env", "! Unknown command:  dg_clouds_", "! SDK-only command:  dg_clouds_",
                                  "! Unknown command:  run_string", "! SDK-only command:  run_string",
                                  # mm16: Diligent о структурах ускорения (строки не модуля мира)
                                  "BLAS", "acceleration structure", "BIND_RAY_TRACING")):
            trouble.append(s)
    return world, bench, trouble, quit_seen, shader


def verdict(world):
    opened = any(s.startswith("* [LW] open:") and "cells" in s for s in world)
    settled = any("settled 1" in s for s in world)
    reported = any(s.startswith("* [LW] stat:") and "view commands" in s for s in world)
    failed = [s for s in world if s.startswith("! [LW]")]
    return opened, settled, reported, failed


def settle_seconds(world):
    """за сколько секунд после открытия мир прочитался вокруг камеры (первая строка settled)"""
    for s in world:
        if s.startswith("* [LW] settled:") and " s since open" in s:
            try:
                return float(s.split(" s since open")[0].split(",")[-1])
            except ValueError:
                return None
    return None


def rt_view_shots():
    return [RT_VIEW_SHOT % (name + tail) for name, n in RT_VIEWS for tail in (("_raster", "") if n < 4 else ("",))]


def pair_shots(names):
    return [RT_VIEW_SHOT % n for n in names]


def exit_text(code):
    if code in (0, None):
        return "0"
    u = code & 0xFFFFFFFF
    return "%d (0x%08X%s)" % (code, u, ", " + NT_STATUS[u] if u in NT_STATUS else "")


def main(argv):
    try:
        o = parse(argv)
    except Usage as e:
        print(__doc__)
        if str(e):
            print("stand_lw: %s" % e)
        return 2
    out = ["stand_lw %s" % time.strftime("%Y-%m-%d %H:%M:%S")]
    begun = time.time()
    # базовый прогон пишет в свои файлы: его итог нужен рядом с итогом прогона с миром
    summary, log_copy, script = (p.replace("last_lw", "last_lw_baseline") if o["baseline"] else p for p in (SUMMARY, LOG_COPY, SCRIPT))

    def finish(code, *more):
        out.extend(more)
        os.makedirs(BENCH, exist_ok=True)
        with open(summary, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(out) + "\n")
        print("\n".join(out))
        print("сводка: %s" % os.path.relpath(summary, ROOT))
        if o["tag"]:                                      # -tag: копии итога под своим именем
            kept = []
            for src in [summary, log_copy] + [SHOT % k for k in range(3)] + [RT_SHOT] + rt_view_shots() + pair_shots(SUN_SHOTS + MAT_SHOTS + PATH_SHOTS) + [RT_VIEW_SHOT[:-4] % "path" + ".exr"] + [SKY_SHOT % v[0] for v in SWEEP] + [PROBE_SHOT % v[0] for v in PROBES]:
                dst = os.path.join(BENCH, os.path.basename(src).replace("last_lw", "last_lw_" + o["tag"], 1))
                try:
                    if os.path.isfile(src) and os.path.getmtime(src) >= begun - 1.0:
                        shutil.copyfile(src, dst)
                        kept.append(os.path.basename(dst))
                except OSError:
                    pass
            print("под именем %s: %s" % (o["tag"], ", ".join(kept) if kept else "нечего сохранять"))
        return code

    exe = o["exe"] or os.path.join(ROOT, "bin", "x64", o["cfg"], "xrFrame.exe")
    if not os.path.isfile(exe):
        return finish(2, "нет %s - соберите: stand_build.bat frame" % exe)
    if not os.path.isdir(o["game"]):
        return finish(2, "нет каталога игры %s - задайте STAND_GAME или ключ -game" % o["game"])
    project = ""
    if not o["baseline"]:
        if not o["project"]:
            return finish(2, "не задан проект: stand_lw.bat <файл .smm | папка проекта | moviedata_<id>> или переменная XR_LW_PROJECT")
        project = os.path.abspath(o["project"])
        if not os.path.exists(project):
            return finish(2, "нет проекта %s" % project)
    if not o["baseline"] and not o["nodraw"] and not o["noshaders"]:
        put_shaders(o["game"], out)
    if not o["baseline"]:
        missing = unregistered_commands()
        if missing:
            return finish(2, "команды мира не записаны в консоль движка (xrRender_console.cpp, RenderCVar::A): %s - прогон не начат" % ", ".join(missing))
    shots = [] if o["baseline"] or o["noshot"] else [SHOT % k for k in range(3)]
    if shots and o["rt"]:
        shots += [RT_SHOT] + rt_view_shots()
    if shots and o["sun"]:
        shots += pair_shots(SUN_SHOTS)
    if shots and o["mats"]:
        shots += pair_shots(MAT_SHOTS)
    if shots and o["path"]:
        shots += pair_shots(PATH_SHOTS) + [RT_VIEW_SHOT[:-4] % "path" + ".exr"]
    if shots and o["sweep"]:
        shots += [SKY_SHOT % v[0] for v in SWEEP]
    if shots and (o["probe"] or o["probe0"]):
        shots += [PROBE_SHOT % v[0] for v in PROBES if not (o["probe0"] and v[0] == "no_world")]
    for p in shots:                                       # прежние снимки не выдать за новые
        try:
            if os.path.basename(p).startswith(("last_lw_probe_", "last_lw_sky_", "last_lw_rt_")):
                os.remove(p)                              # снимков этапов много: прежние не храним
            else:
                os.replace(p, p[:-4] + "_prev.png")
        except OSError:
            pass
    with open(script, "w", encoding="utf-8", newline="\n") as f:
        f.write(bench_text(o))
    cmd = [exe, o["mode"], o["render"], "-frame_diag", "--level", o["level"], "--bench", script] + o["extra"]
    env = dict(os.environ)
    if o["baseline"]:
        out.append("базовый прогон: без мира библиотеки")
    else:
        env["XR_LW_PROJECT"] = project
        out.append("проект: %s" % project)
        out.append("камера в мире библиотеки: %g %g %g, дальность %g м, потоков %s, бюджет %d" % (
            o["at"] + (o["range"], o["threads"] or "сколько решит движок", o["budget"])))
        if o["lift"]:
            out.append("мир поднят над уровнем игры на %g м (ключ -lift)" % o["lift"])
    out.append("запуск: %s" % " ".join('"%s"' % c if " " in c else c for c in cmd))
    aside, kept = keep_game(o["game"])
    started = time.time()
    try:
        code = subprocess.run(cmd, cwd=o["game"], env=env, timeout=o["secs"] + 900).returncode
    except subprocess.TimeoutExpired:
        code = None
        out.append("xrFrame не завершился за %d с - остановлен" % int(o["secs"] + 900))
    except OSError as e:
        return finish(2, "xrFrame не запустился: %s" % e)
    finally:
        try:
            back = give_back(aside, kept)
        except OSError as e:                              # копия цела - сказать, где она
            back = []
            out.append("! настройки и сохранения игры не возвращены (%s), их копия: %s" % (e, aside))
    if back:
        out.append("вернул как было до прогона: %s" % ", ".join(back))
    out.append("xrFrame: код %s, %d с" % (exit_text(code), int(time.time() - started)))
    log = newest_log(o["game"], started)
    if not log:
        return finish(1, "лог не найден в %s" % os.path.join(o["game"], "_appdata_", "logs"))
    out.append("лог: %s" % log)
    try:
        shutil.copyfile(log, log_copy)
    except OSError as e:
        out.append("копия лога не записана: %s" % e)
    world, bench, trouble, quit_seen, shader = digest(read_lines(log))
    opened, settled, reported, failed = verdict(world)
    if not o["baseline"]:
        out.append("--- мир библиотеки (%d строк)" % len(world))
        out.extend(world[:200])
        if o["rt"] or o["sun"] or o["path"]:              # mm16: строки о трассировке - отдельно, они в конце прогона
            rt_lines = [s for s in world if "[LW] rt" in s or ": rt " in s or "[LW] path" in s or "[LW] shot" in s]
            out.append("--- трассировка лучей (%d строк)" % len(rt_lines))
            out.extend(rt_lines[-40:])
        if shader:
            out.append("--- шейдеры мира в логе (%d строк)" % len(shader))
            out.extend(s[:400] for s in shader[:80])
        if shots:
            out.append("--- снимки: " + "; ".join("%s %s" % (os.path.basename(p), "%d КБ" % (os.path.getsize(p) >> 10) if os.path.isfile(p)
                                                                 else "НЕТ") for p in shots))
    out.append("--- скрипт стенда (%d строк)" % len(bench))
    out.extend(bench[:60])
    if trouble:
        out.append("--- признаки падения (%d строк)" % len(trouble))
        out.extend(trouble[:40])
    # код возврата после того, как движок сам дошёл до конца (KERNEL:QUIT в логе), - это уже выгрузка процесса
    if code == 0:
        how = "чисто"
    elif quit_seen:
        how = "движок дошёл до конца своего завершения (KERNEL:QUIT в логе), код %s - уже при выгрузке процесса" % exit_text(code)
    else:
        how = "движок НЕ дошёл до конца: код %s" % exit_text(code)
    out.append("выход: %s" % how)
    if o["baseline"]:
        return finish(0 if quit_seen else 1, "ИТОГО (базовый прогон): %s" % ("движок отработал до конца" if quit_seen else "НЕ ПРОШЛО"))
    secs = settle_seconds(world)
    ok = opened and reported and not failed and (code == 0 or quit_seen)
    traced = ""
    if o["rt"]:                                           # mm16: чем кончилось построение структур ускорения
        built = [s for s in world if s.startswith("* [LW] rt: built - ")]
        device = [s for s in world if s.startswith("* [LW] rt: device")]
        if built:
            traced = "; трассировка: " + built[0][len("* [LW] rt: built - "):]
        elif device:
            traced = "; трассировка: структуры НЕ построены (" + device[0][len("* [LW] rt: "):] + ")"
        else:
            traced = "; трассировка: движок о ней ничего не сказал (нет строк [LW] rt)"
        ok = ok and bool(built)
        agree = [s for s in world if s.startswith("* [LW] rt view: ")]      # mm19: сколько точек сошлось с G-буфером
        if agree:
            traced += "; лучи и G-буфер: " + agree[-1][len("* [LW] rt view: "):].split(";")[0]
        elif device and "with ray query" in device[0]:
            traced += "; проверочный вид лучами НЕ нарисован"
            ok = False
    if o["sun"]:                                          # mm20: нарисована ли тень лучами и сколько она стоит
        timed = [s for s in world if s.startswith("* [LW] rt sun: ") and " rays a pixel at " in s]
        traced += "; тень от солнца лучами: " + timed[-1][len("* [LW] rt sun: "):] if timed else "; тень от солнца лучами НЕ нарисована"
        ok = ok and bool(timed)
    if o["path"]:                                         # mm22: кадр лучами - написан ли и сколько стоил
        written = [s for s in world if s.startswith("* [LW] shot: ") and " written - " in s]
        ready = [s for s in world if s.startswith("* [LW] path: ready - ")]
        traced += "; кадр лучами: " + ready[0][len("* [LW] path: ready - "):] if ready else "; кадр лучами НЕ посчитан"
        ok = ok and len(written) == 4
    return finish(0 if ok else 1, "ИТОГО: %s (мир открылся: %s, прочитался до покоя: %s%s, отчитался: %s%s%s)" % (
        "ok" if ok else "НЕ ПРОШЛО", "да" if opened else "нет", "да" if settled else "нет", " за %.1f с" % secs if secs is not None else "",
        "да" if reported else "нет", ", ошибок мира: %d" % len(failed) if failed else "", traced))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
