#!/usr/bin/env python3
# 02.11: выполнен (net1175). Вырезка snd_* из xr_ioc_cmd.cpp брала лишнее (до CCC_soundDevice) - исправлено руками по классам; при повторном запуске править cut().
# net1175 (F3b, doc/framework_plan.md §3.4): звук - модуль НАД фреймворком. xrEngine больше не линкует xrSound:
# интерфейс (Sound.h) переезжает в xrEngine/api/sound, модуль поднимается через ISoundModule (фабрика xrSound_Module()
# из xrSound, передаёт приложение в xr::Engine::Create), всё, что движок трогал напрямую (psSound*, DefaultSoundScene,
# провайдеры воздуха/ветра, перепись, snd_*-команды консоли) - через ISoundManager/ISoundModule; команды консоли
# регистрирует сам xrSound. Пути переписывает move_src.py.
#   python3 tools/restructure/f3b_sound.py --dry-run
#   python3 tools/restructure/f3b_sound.py
import os, re, io, sys, shutil
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import move_src as ms

DRY = '--dry-run' in sys.argv
ms.DRY = DRY
NET = 'net1175'
ROOT, SRC = ms.ROOT, ms.SRC
ms.MOVES = [('Engine/Sound/xrSound/Sound.h', 'Engine/xrEngine/api/sound/Sound.h'),
            ('Engine/Sound/xrSound/SoundRender_Probe.h', 'Engine/xrEngine/api/sound/SoundProbe.h')]
ms.DIR_ALIAS = {}
log = []

def P(*a):
    p = os.path.join(SRC, *a)
    if os.path.exists(p): return p
    new = ms.map_rel(ms.norm(os.path.join(*a)))
    return os.path.join(SRC, new) if new and os.path.exists(os.path.join(SRC, new)) else p
def rd(p):
    t, e = ms.read(p)
    if t is None: raise RuntimeError('не читается ' + p)
    return t, e
def wr(p, t, e, bak=True):
    if DRY: return
    if bak and os.path.exists(p) and not os.path.exists(p + '.bak_' + NET):
        shutil.copy2(p, p + '.bak_' + NET)
    ms.write(p, t, e)
def edit(p, fn, bak=True, must=True):
    if not os.path.exists(p):
        log.append('! нет файла ' + os.path.relpath(p, ROOT)); return False
    t, e = rd(p); n = fn(t)
    if n != t:
        wr(p, n, e, bak); log.append('правка ' + os.path.relpath(p, ROOT))
    elif must:
        log.append('! без изменений: ' + os.path.relpath(p, ROOT))
    return n != t
def must_replace(t, old, new, where):
    if old not in t: raise RuntimeError('не найдено в %s: %s' % (where, old[:70]))
    return t.replace(old, new, 1)

# ---------------------------------------------------------------- 1. перенос заголовков + переписывание путей
stats = {'includes': 0, 'proj': 0, 'sln': 0, 'cmake': 0, 'py': 0, 'files': 0, 'moved': 0}
for p in ms.iter_files():
    text, enc = ms.read(p)
    if text is None: continue
    old_dir = ms.norm(os.path.dirname(p)); new_abs = ms.map_abs(p)
    new_dir = ms.norm(os.path.dirname(new_abs)) if new_abs else old_dir
    fn = os.path.basename(p); ext = os.path.splitext(fn)[1].lower()
    if fn.endswith('.sln'): out = ms.rewrite_sln(text, stats)
    elif fn.endswith(('.vcxproj', '.filters', '.user')) or ext in ('.props', '.targets'): out = ms.rewrite_msbuild(text, old_dir, new_dir, stats)
    elif fn == 'CMakeLists.txt' or ext == '.cmake': out = ms.rewrite_cmake(text, old_dir, new_dir, stats)
    elif ext == '.py': out = ms.rewrite_py(text, stats)
    else: out = ms.rewrite_includes(text, old_dir, new_dir, stats)
    if out != text:
        stats['files'] += 1
        if not DRY: ms.write(p, out, enc)
for old, new in ms.MOVES:
    s, d = os.path.join(SRC, old), os.path.join(SRC, new)
    if os.path.exists(s) and not DRY:
        os.makedirs(os.path.dirname(d), exist_ok=True); os.rename(s, d)
    stats['moved'] += 1
# голые include внутри xrSound и тестов: "Sound.h", "SoundRender_Probe.h"
for base in (P('Engine', 'Sound', 'xrSound'), P('Tests', 'xrTests'), P('Engine', 'xrEngine', 'api', 'sound')):
    if not os.path.isdir(base): continue
    for dp, dns, fns in os.walk(base):
        for fn in fns:
            if fn.endswith(('.cpp', '.h', '.hpp')) and '.bak_' not in fn:
                def bare(t):
                    t = re.sub(r'#include\s+"Sound\.h"', '#include "Engine/xrEngine/api/sound/Sound.h"', t)
                    return re.sub(r'#include\s+"SoundRender_Probe\.h"', '#include "Engine/xrEngine/api/sound/SoundProbe.h"', t)
                edit(os.path.join(dp, fn), bare, bak=False, must=False)

SND = P('Engine', 'xrEngine', 'api', 'sound', 'Sound.h')
XS = P('Engine', 'Sound', 'xrSound'); XE = P('Engine', 'xrEngine')

# ---------------------------------------------------------------- 2. Sound.h: ISoundModule и новые методы ISoundManager
def sound_h(t):
    t = must_replace(t, '''    // Текущее оглушение слушателя 0..1 (miniaudio; иначе 0) - для скриптов.
    virtual float listener_deafness() = 0;
};''', '''    // Текущее оглушение слушателя 0..1 (miniaudio; иначе 0) - для скриптов.
    virtual float listener_deafness() = 0;

    // net1175 (F3b): движок не линкует xrSound - то, что он трогал через экспорт модуля, идёт через интерфейс.
    // Новые методы - в конец (правило 17).
    virtual void set_time_factor(float factor) = 0; // psSoundTimeFactor (замедление времени)
    virtual void set_default_scene(ISoundScene* scene) = 0; // DefaultSoundScene (сцена уровня/меню)
    virtual void set_air_provider(SoundAirProvider provider) = 0; // температура/влажность в точке - от мира
    virtual void set_wind_provider(SoundWindProvider provider) = 0;
    virtual bool env_force(pcstr name) = 0; // принудительная среда слушателя (snd_env_force)
    virtual bool census_enabled() = 0; // net195: перепись (-snd_diag)
    virtual const SoundCensus* census() = 0;
};

// net1175 (F3b): модуль звука для фреймворка - поднимает/разбирает ISoundManager (GEnv.Sound), устройства, среду,
// регистрирует свои команды консоли. Реализация - CSoundManager в xrSound; приложение получает его фабрикой
// xrSound_Module() и передаёт в xr::Engine::Create. Движок знает только этот интерфейс (Engine.Sound).
class XR_NOVTABLE ISoundModule
{
public:
    virtual ~ISoundModule() = default;
    virtual void CreateDevicesList() = 0;
    virtual xr_vector<xr_token>& GetDevicesList() = 0;
    virtual void Create() = 0;
    virtual void Destroy() = 0;
    virtual void Restart() = 0; // snd_restart
    virtual bool IsSoundEnabled() const = 0;
    virtual void env_load() = 0;
    virtual void env_unload() = 0;
    virtual void refresh_env_library() = 0;
    virtual SoundEnvironment_LIB* get_env_library() const = 0;
    virtual void RegisterConsole() = 0; // snd_* - из CCC_Register движка, до чтения user.ltx
};
XRSOUND_API ISoundModule* xrSound_Module();''', 'Sound.h')
    # CSoundManager - внутренний класс xrSound, из интерфейсного заголовка уходит
    t = re.sub(r'class XRSOUND_API CSoundManager\s*\{.*?\n\};\n', '', t, count=1, flags=re.S)
    if 'class XRSOUND_API CSoundManager' in t:
        raise RuntimeError('CSoundManager остался в Sound.h')
    return t
edit(SND, sound_h)

# ---------------------------------------------------------------- 3. xrSound: CSoundManager, фабрика, консоль, методы
MANAGER_H = '''#pragma once
// net1175 (F3b): менеджер звука - реализация ISoundModule (бывший CSoundManager из Sound.h). Внутренний заголовок xrSound.
#include "Engine/xrEngine/api/sound/Sound.h"

class CSoundManager final : public ISoundModule
{
    xr_vector<xr_token> soundDevices;
    SoundEnvironment_LIB* soundEnvironment{};

public:
    void CreateDevicesList() override;
    xr_vector<xr_token>& GetDevicesList() override { return soundDevices; }
    void Create() override;
    void Destroy() override;
    // net201 (S4): snd_restart - пересоздать устройство и голоса бэкенда snd_backend (сменить бэкенд, если он
    // другой); сцены, источники и эмиттеры остаются, звуки продолжаются с того же места.
    void Restart() override;
    [[nodiscard]] bool IsSoundEnabled() const override;
    void env_load() override;
    void env_unload() override;
    void refresh_env_library() override;
    SoundEnvironment_LIB* get_env_library() const override;
    void RegisterConsole() override; // sound_console.cpp
};
'''
if not DRY:
    with io.open(os.path.join(XS, 'SoundManager.h'), 'w', encoding='utf-8', newline='\n') as f: f.write(MANAGER_H)
log.append('новый Engine/Sound/xrSound/SoundManager.h')
def sound_cpp(t):
    t = must_replace(t, '#include "SoundRender_CoreM.h"    // net201', '#include "SoundManager.h" // net1175\n#include "SoundRender_CoreM.h"    // net201', 'Sound.cpp')
    if 'xrSound_Module()' not in t:
        t = t.rstrip('\n') + '''

// net1175 (F3b): фабрика модуля для приложения (xr::Engine::Create). Один на процесс.
ISoundModule* xrSound_Module()
{
    static CSoundManager s_manager;
    return &s_manager;
}
'''
    return t
edit(os.path.join(XS, 'Sound.cpp'), sound_cpp)
def core_h(t):
    return must_replace(t, '''    float listener_deafness() override { return 0.f; }''', '''    float listener_deafness() override { return 0.f; }
    // net1175 (F3b): через интерфейс - движок больше не трогает экспорт модуля
    void set_time_factor(float factor) override;
    void set_default_scene(ISoundScene* scene) override;
    void set_air_provider(SoundAirProvider provider) override;
    void set_wind_provider(SoundWindProvider provider) override;
    bool env_force(pcstr name) override;
    bool census_enabled() override;
    const SoundCensus* census() override;''', 'SoundRender_Core.h')
edit(os.path.join(XS, 'SoundRender_Core.h'), core_h)
def core_cpp(t):
    if 'CSoundRender_Core::set_time_factor' in t: return t
    return t.rstrip('\n') + '''

// net1175 (F3b): ISoundManager для движка (он не линкует xrSound)
void CSoundRender_Core::set_time_factor(float factor) { psSoundTimeFactor = factor; }
void CSoundRender_Core::set_default_scene(ISoundScene* scene) { DefaultSoundScene = scene; }
void CSoundRender_Core::set_air_provider(SoundAirProvider provider) { sound_set_air_provider(provider); }
void CSoundRender_Core::set_wind_provider(SoundWindProvider provider) { sound_set_wind_provider(provider); }
bool CSoundRender_Core::env_force(pcstr name) { return sound_env_force(name); }
bool CSoundRender_Core::census_enabled() { return sound_census_enabled(); }
const SoundCensus* CSoundRender_Core::census() { return &sound_census(); }
'''
edit(os.path.join(XS, 'SoundRender_Core.cpp'), core_cpp)

# команды консоли - из xr_ioc_cmd.cpp в xrSound/sound_console.cpp
IOC = os.path.join(XE, 'xr_ioc_cmd.cpp')
ioc_t, ioc_enc = rd(IOC)
def cut(t, start_marker, end_marker):
    i = t.index(start_marker); j = t.index(end_marker, i)
    return t[i:j], t[:i] + t[j:]
blk_envforce, ioc_t = cut(ioc_t, '// net203b (S5): принудительная среда слушателя', 'class CCC_soundDevice')
blk_device, ioc_t = cut(ioc_t, 'class CCC_soundDevice', '\n};\n')
blk_device += '\n};\n'
ioc_t = ioc_t.replace('\n};\n', '\n', 1)
i = ioc_t.index('    // Sound\n    CMD2(CCC_Float, "snd_volume_eff"')
j = ioc_t.index('#ifdef DEBUG', i)
blk_reg = ioc_t[i:j]
ioc_t = ioc_t[:i] + '    // net1175 (F3b): snd_* регистрирует модуль звука (xrSound/sound_console.cpp) - движок его не линкует\n    if (Engine.Sound)\n        Engine.Sound->RegisterConsole();\n\n' + ioc_t[j:]
tok_line = 'const xr_token snd_backend_token[] = {{"miniaudio", snd_backend_miniaudio}, {"null", snd_backend_null}, // net201\n    {"openal", snd_backend_openal}, {0, 0}};\n'
if tok_line not in ioc_t: raise RuntimeError('snd_backend_token')
ioc_t = ioc_t.replace(tok_line, '')
ioc_t = re.sub(r'\n// net198: бэкенд звука \(Sound\.h\)[^\n]*\n', '\n', ioc_t)
m = re.search(r'\n *// psSoundRolloff = pSettings[^\n]*\n *psSoundOcclusionScale = pSettings->r_float\("sound", "occlusion_scale"\);\n *clamp\(psSoundOcclusionScale, 0\.1f, \.5f\);\n', ioc_t)
if not m: raise RuntimeError('occlusion_scale')
ioc_t = ioc_t.replace(m.group(0), '\n')
dev_line = '        CMD1(CCC_soundDevice, "snd_device");\n'
if dev_line not in ioc_t: raise RuntimeError('snd_device reg')
ioc_t = ioc_t.replace(dev_line, '')
if '    CMD1(CCC_SND_Restart, "snd_restart");\n' in ioc_t: ioc_t = ioc_t.replace('    CMD1(CCC_SND_Restart, "snd_restart");\n', '')
wr(IOC, ioc_t, ioc_enc); log.append('правка ' + os.path.relpath(IOC, ROOT))
blk_envforce = blk_envforce.replace('Engine.Sound.Restart();', 'xrSound_Module()->Restart();')
blk_device = blk_device.replace('Engine.Sound.GetDevicesList().data()', 'xrSound_Module()->GetDevicesList().data()')
blk_reg = blk_reg.replace('    // Sound\n', '').replace('    CMD1(CCC_SND_Restart, "snd_restart");\n', '')
CONSOLE_CPP = '''#include "stdafx.h"
// net1175 (F3b): команды консоли звука - в модуле звука (были в xrEngine/xr_ioc_cmd.cpp). Регистрирует
// CSoundManager::RegisterConsole из CCC_Register движка - до чтения user.ltx, значения не теряются.
#include "SoundManager.h"
#include "Engine/xrEngine/XR_IOConsole.h"
#include "Engine/xrEngine/xr_ioc_cmd.h"

// net198: бэкенд звука
const xr_token snd_backend_token[] = {{"miniaudio", snd_backend_miniaudio}, {"null", snd_backend_null}, // net201
    {"openal", snd_backend_openal}, {0, 0}};

namespace
{
''' + blk_envforce + '''
''' + blk_device + '''
} // namespace

void CSoundManager::RegisterConsole()
{
    CMD1(CCC_SND_Restart, "snd_restart");
''' + blk_reg + '''    CMD1(CCC_soundDevice, "snd_device");
    // было в xr_ioc_cmd.cpp после регистрации: настройка из system.ltx
    psSoundOcclusionScale = pSettings->r_float("sound", "occlusion_scale");
    clamp(psSoundOcclusionScale, 0.1f, .5f);
}
'''
if not DRY:
    with io.open(os.path.join(XS, 'sound_console.cpp'), 'w', encoding='utf-8', newline='\n') as f: f.write(CONSOLE_CPP)
log.append('новый Engine/Sound/xrSound/sound_console.cpp')

# ---------------------------------------------------------------- 4. xrEngine: Engine.Sound - указатель на модуль
edit(os.path.join(XE, 'Engine.h'), lambda t: must_replace(t, '    CSoundManager Sound;', '    ISoundModule* Sound{}; // net1175 (F3b): модуль звука приложения (xrSound_Module()), движок его не линкует', 'Engine.h'))
def xray_cpp(t):
    t = t.replace('Engine.Sound.', 'Engine.Sound->')
    t = must_replace(t, 'CApplication::CApplication(pcstr commandLine, GameModule* game, const RendererModuleList& modules)\n{',
        'CApplication::CApplication(pcstr commandLine, GameModule* game, const RendererModuleList& modules, ISoundModule* sound)\n{\n    // net1175 (F3b): модуль звука - от приложения, до консоли (snd_* регистрирует он) и списка устройств\n    R_ASSERT2(sound, "sound module is required (xrSound_Module())");\n    Engine.Sound = sound;', 'x_ray.cpp ctor')
    return t
edit(os.path.join(XE, 'x_ray.cpp'), xray_cpp)
edit(os.path.join(XE, 'x_ray.h'), lambda t: must_replace(t, '    CApplication(pcstr commandLine, GameModule* game, const RendererModuleList& modules);', '    CApplication(pcstr commandLine, GameModule* game, const RendererModuleList& modules, ISoundModule* sound); // net1175', 'x_ray.h'))
edit(os.path.join(XE, 'device.cpp'), lambda t: must_replace(t, '        psSoundTimeFactor = time_factor; //--#SM+#--', '        GEnv.Sound->set_time_factor(time_factor); // net1175: через интерфейс', 'device.cpp'))
def level_cpp(t):
    t = t.replace('    DefaultSoundScene = Sound;', '    GEnv.Sound->set_default_scene(Sound); // net1175')
    t = t.replace('    DefaultSoundScene = g_pGamePersistent->m_pSound;', '    GEnv.Sound->set_default_scene(g_pGamePersistent->m_pSound); // net1175')
    t = must_replace(t, '    if (!sound_census_enabled())\n        return;', '    if (!GEnv.Sound || !GEnv.Sound->census_enabled()) // net1175: через интерфейс\n        return;', 'IGame_Level census')
    t = must_replace(t, '    const SoundCensus& s = sound_census();', '    const SoundCensus& s = *GEnv.Sound->census();', 'IGame_Level census2')
    return t
edit(os.path.join(XE, 'IGame_Level.cpp'), level_cpp)
def pers_cpp(t):
    t = t.replace('    DefaultSoundScene = m_pSound;', '    GEnv.Sound->set_default_scene(m_pSound); // net1175')
    return t.replace('    DefaultSoundScene = nullptr;', '    GEnv.Sound->set_default_scene(nullptr); // net1175')
edit(os.path.join(XE, 'IGame_Persistent.cpp'), pers_cpp)
def world_cpp(t):
    t = t.replace('        sound_set_air_provider(&sound_air);', '        GEnv.Sound->set_air_provider(&sound_air); // net1175')
    return t.replace('        sound_set_wind_provider(&sound_wind); // net375', '        GEnv.Sound->set_wind_provider(&sound_wind); // net375, net1175')
edit(os.path.join(XE, 'world', 'World.cpp'), world_cpp)
def embed_h(t):
    t = must_replace(t, 'class CApplication;', 'class CApplication;\nclass ISoundModule;', 'embed.h')
    t = must_replace(t, '    static Engine* Create(const EngineDesc& desc, GameModule* game, const RendererModuleList& modules);',
        '    // sound - модуль звука приложения (xrSound_Module() из xrSound; CoreNull внутри него при -nosound)\n    static Engine* Create(const EngineDesc& desc, GameModule* game, const RendererModuleList& modules, ISoundModule* sound);', 'embed.h Create')
    return t
edit(os.path.join(XE, 'embed', 'embed.h'), embed_h)
def embed_cpp(t):
    t = must_replace(t, 'Engine* Engine::Create(const EngineDesc& desc, GameModule* game, const RendererModuleList& modules)', 'Engine* Engine::Create(const EngineDesc& desc, GameModule* game, const RendererModuleList& modules, ISoundModule* sound)', 'embed.cpp')
    return must_replace(t, 'xr_new<CApplication>(e->m_command_line.c_str(), desc.game ? game : nullptr, modules);', 'xr_new<CApplication>(e->m_command_line.c_str(), desc.game ? game : nullptr, modules, sound);', 'embed.cpp new')
edit(os.path.join(XE, 'embed', 'embed.cpp'), embed_cpp)
for rel in ('Game/xrGame/level/GamePersistent.cpp', 'Game/xrGame/script/script_sound.cpp', 'Game/xrGame/ui/UIGameTutorial.cpp'):
    edit(P(*rel.split('/')), lambda t: t.replace('Engine.Sound.IsSoundEnabled()', 'Engine.Sound->IsSoundEnabled()'))
def app(t, inc_anchor):
    if 'xrSound_Module()' in t: return t
    t = re.sub(r'xr::Engine::Create\(desc, ([^,]+), (s_render_modules)\)', r'xr::Engine::Create(desc, \1, \2, xrSound_Module())', t)
    if '#include "Engine/xrEngine/api/sound/Sound.h"' not in t:
        t = t.replace(inc_anchor, inc_anchor + '\n#include "Engine/xrEngine/api/sound/Sound.h" // net1175: xrSound_Module()', 1)
    return t
edit(P('Apps', 'xr_3da', 'entry_point.cpp'), lambda t: app(t, '#include "Engine/xrEngine/embed/embed.h" // net1172'))
edit(P('Apps', 'xrServer', 'main.cpp'), lambda t: app(t, '#include "Engine/xrEngine/embed/embed.h"'))
edit(P('Apps', 'xrFrame', 'main.cpp'), lambda t: app(t, '#include "Engine/xrEngine/embed/embed.h"'))
edit(P('Apps', 'xrSdk', 'xrSdk.cpp'), lambda t: app(t, '#include "Engine/xrEngine/embed/embed.h" // net1172'))

# ---------------------------------------------------------------- 5. проекты
def xrsound_vcx(t):
    t = re.sub(r'\s*<ClInclude Include="[^"]*Sound\.h" />', '\n    <ClInclude Include="SoundManager.h" />', t, count=1)
    t = re.sub(r'\s*<ClInclude Include="[^"]*SoundProbe\.h" />', '', t, count=1)
    t = must_replace(t, '    <ClCompile Include="Sound.cpp" />', '    <ClCompile Include="Sound.cpp" />\n    <ClCompile Include="sound_console.cpp" /><!-- net1175: snd_* из xr_ioc_cmd.cpp -->', 'xrSound.vcxproj')
    if 'xrEngine.vcxproj' not in t:
        t = must_replace(t, '    <ProjectReference Include="$(SolutionDir)Core\\xrCore\\xrCore.vcxproj">', '    <ProjectReference Include="$(SolutionDir)Engine\\xrEngine\\xrEngine.vcxproj"><!-- net1175 (F3b): звук - модуль над фреймворком -->\n      <Project>{2578c6d8-660d-48ae-9322-7422f8664f06}</Project>\n    </ProjectReference>\n    <ProjectReference Include="$(SolutionDir)Core\\xrCore\\xrCore.vcxproj">', 'xrSound ref')
    return t
edit(os.path.join(XS, 'xrSound.vcxproj'), xrsound_vcx)
def xrsound_flt(t):
    t = re.sub(r'\s*<ClInclude Include="[^"]*(?:Sound|SoundProbe)\.h">\s*<Filter>[^<]*</Filter>\s*</ClInclude>', '', t)
    return t.replace('</Project>', '  <ItemGroup>\n    <ClInclude Include="SoundManager.h" />\n    <ClCompile Include="sound_console.cpp" />\n  </ItemGroup>\n</Project>', 1)
edit(os.path.join(XS, 'xrSound.vcxproj.filters'), xrsound_flt)
def xrengine_vcx(t):
    t = re.sub(r'\s*<ProjectReference Include="[^"]*xrSound\.vcxproj"[^>]*>.*?</ProjectReference>', '', t, flags=re.S)
    if 'api\\sound\\Sound.h' not in t:
        t = must_replace(t, '    <ClInclude Include="embed\\embed.h" />', '    <ClInclude Include="embed\\embed.h" />\n    <ClInclude Include="api\\sound\\Sound.h" /><!-- net1175: интерфейс звука -->\n    <ClInclude Include="api\\sound\\SoundProbe.h" />', 'xrEngine.vcxproj')
    return t
edit(os.path.join(XE, 'xrEngine.vcxproj'), xrengine_vcx)
SOUND_REF = '    <ProjectReference Include="$(SolutionDir)Engine\\Sound\\xrSound\\xrSound.vcxproj"><!-- net1175: модуль звука приложения -->\n      <Project>{%s}</Project>\n    </ProjectReference>\n'
snd_guid = re.search(r'ProjectGuid>\{([0-9A-Fa-f-]+)\}', rd(os.path.join(XS, 'xrSound.vcxproj'))[0]).group(1).lower()
for rel in ('Apps/xr_3da/xr_3da.vcxproj', 'Apps/xrSdk/xrSdk.vcxproj', 'Apps/xrServer/xrServer.vcxproj', 'Apps/xrFrame/xrFrame.vcxproj', 'Tests/xrTests/xrTests.vcxproj'):
    def addref(t):
        if 'xrSound.vcxproj' in t: return t
        m = re.search(r'( *)<ProjectReference Include="[^"]*xrEngine\.vcxproj"[^>]*>.*?</ProjectReference>\r?\n', t, flags=re.S)
        if not m: raise RuntimeError('нет ссылки на xrEngine в ' + rel)
        return t[:m.end()] + (SOUND_REF % snd_guid) + t[m.end():]
    edit(P(*rel.split('/')), addref)
# CMake
def xe_cmake(t):
    t = re.sub(r'^\s*xrSound\s*$\n', '', t, flags=re.M)
    if 'api/sound/Sound.h' not in t:
        t += '\ntarget_sources_grouped(TARGET xrEngine NAME "api/sound" FILES api/sound/Sound.h api/sound/SoundProbe.h) # net1175\n'
    return t
edit(os.path.join(XE, 'CMakeLists.txt'), xe_cmake, must=False)
def xs_cmake(t):
    t = t.replace('    Sound.h\n', '    SoundManager.h\n    sound_console.cpp\n').replace('    SoundRender_Probe.h\n', '')
    if 'xrEngine' not in t: t += '\ntarget_link_libraries(xrSound PRIVATE xrEngine) # net1175\n'
    return t
edit(os.path.join(XS, 'CMakeLists.txt'), xs_cmake, must=False)
for rel in ('Apps/xr_3da/CMakeLists.txt', 'Apps/xrServer/CMakeLists.txt', 'Apps/xrFrame/CMakeLists.txt'):
    edit(P(*rel.split('/')), lambda t: t if 'xrSound' in t else t.replace('    xrEngine\n', '    xrEngine\n    xrSound # net1175\n', 1).replace('xrEngine xr', 'xrEngine xrSound xr', 1), must=False)
# scan_includes: звук - над фреймворком
def scan(t):
    t = must_replace(t, '    ("framework",  ["Engine/UI/xrUI", "Engine/Physics/xrPhysics",', '    ("framework",  ["Engine/UI/xrUI", "Engine/Physics/xrPhysics", "Engine/Sound/xrSound",  # net1175: звук - модуль над фреймворком', 'scan')
    # хвосты F2/F3: подкаталоги xrEngine и xrCore/resources в слоях - не проекты (project_of даёт xrEngine/xrCore)
    t = re.sub(r'    \("subsystems", \["Engine/xrEngine/api",[^\n]*\n(?:[^\n]*\n){0,3}?[^\n]*"Engine/xrEngine/animation"\]\),\n',
               '    ("subsystems", ["Engine/xrEngine/api"]),  # net1167: интерфейсы фреймворка; net1168/1175: остальное - внутри xrEngine или над ним\n', t, count=1)
    t = re.sub(r'    \("resources",  \["Core/xrCore/resources"\]\),[^\n]*\n', '', t, count=1)
    if '"Engine/Sound/xrSound"]' in t or 'Core/xrCore/resources' in t: raise RuntimeError('LAYERS не вычищены')
    return t
edit(os.path.join(ROOT, 'tools', 'deps', 'scan_includes.py'), scan)

print('dry-run' if DRY else 'done', stats)
with io.open(os.path.join(ROOT, 'tools', 'restructure', 'f3b_sound_log.txt'), 'w', encoding='utf-8') as f: f.write('\n'.join(log))
print('\n'.join(log))
