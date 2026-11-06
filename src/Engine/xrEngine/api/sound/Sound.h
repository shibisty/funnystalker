#pragma once

#include "Core/xrCore/xr_types.h"
#include "Core/xrCore/xr_diag.h" // net750
#include "Core/xrCore/_flags.h"
#include "Core/xrCore/xr_resource.h"
#include "Core/xrCore/_vector3d.h"
#include "Core/xrCore/xr_token.h"
#include "Core/xrCore/common/xr_vector.h" // DEFINE_VECTOR

#ifdef XRAY_STATIC_BUILD
#   define XRSOUND_API
#else
#   ifdef XRSOUND_EXPORTS
#      define XRSOUND_API XR_EXPORT
#   else
#      define XRSOUND_API XR_IMPORT
#   endif
#endif

// net1175 (F3b): DefaultSoundScene определён в движке. Слой api не включает Engine/xrEngine (сторож
// upward-include), поэтому макрос экспорта движка объявлен здесь так же, как в engine_api.h.
#ifndef ENGINE_API
#   ifdef XRAY_STATIC_BUILD
#      define ENGINE_API
#   else
#      ifdef ENGINE_BUILD
#         define ENGINE_API XR_EXPORT
#      else
#         define ENGINE_API XR_IMPORT
#      endif
#   endif
#endif

constexpr pcstr SNDENV_FILENAME = "sEnvironment.xr";
#define OGG_COMMENT_VERSION 0x0003

// refs
class IGameObject;
struct CSound;
struct resptrcode_sound;
class ISoundScene;
class XRSOUND_API CSound_params;
class XRSOUND_API CSound_source;
class XRSOUND_API CSound_emitter;
class XRSOUND_API CSound_stream_interface;
class XRSOUND_API CSound_environment;
class XRSOUND_API SoundEnvironment_LIB; // editor only ref
class CSound_stats_ext;
struct SoundCensus; // net1175: ISoundManager::census() объявлен раньше структуры
struct xr_token;
class IReader;
template <class T>
struct _vector2;
using Fvector2 = _vector2<float>;
struct Fbox3;
using Fbox = Fbox3;

XRSOUND_API extern float psSoundVEffects;
XRSOUND_API extern float psSoundVFactor;
XRSOUND_API extern float psSoundVMusic;
XRSOUND_API extern float psSoundRolloff;
XRSOUND_API extern float psSoundOcclusionScale;
XRSOUND_API extern float psSoundTimeFactor; //--#SM+#--
XRSOUND_API extern Flags32 psSoundFlags;
// net198: голосов у бэкенда (одновременно звучащих звуков); 0 - сколько даст
// устройство, но не больше 128. Было snd_targets = 32: в тяжёлой сцене 88 %
// выдач голоса вытесняли чужой звук (замер net195).
XRSOUND_API extern int psSoundVoices;
// net203 (S5): среда слушателя по геометрии уровня (probe), где нет
// level.snd_env: snd_env_probe 1 - вкл (по умолчанию), 0 - выкл.
XRSOUND_API extern int psSoundEnvProbe;
XRSOUND_API extern int psSoundAsyncLoad; // net930: snd_async_load - разовые звуки грузятся на фоне
XRSOUND_API extern int psSoundAsyncLate; // net930: snd_async_late, мс
// net203b: громкость реверба среды поверх пресета, дБ (snd_env_gain, 0 - как
// в библиотеке сред). Пресеты ТЧ снаружи почти беззвучны (замер OpenAL Soft:
// open_space -32 дБ, yard -35 дБ мокрого сигнала к импульсу).
XRSOUND_API extern float psSoundEnvGain;
// net210 (S6): громкость эха громких звуков снаружи (miniaudio), дБ
// (snd_echo_gain, 0 - по калибровке, -40 - выкл).
XRSOUND_API extern float psSoundEchoGain;
// net211: оглушение от громких звуков - заложенные уши и писк (miniaudio),
// множитель дозы (snd_deafness: 0 - выкл, 1 - как задумано, 2 - вдвое быстрее).
XRSOUND_API extern float psSoundDeafness;
// net211: звук идёт до слушателя d/343 с (snd_propagation 1/0) - попадание
// в 50 м слышно через 0.15 с после выстрела, как в жизни.
XRSOUND_API extern int psSoundPropagation;
// net367: поглощение звука воздухом (miniaudio) - далёкий звук теряет высокие
// частоты по ISO 9613-1 (snd_air_absorption: 0 - выкл, 1 - как в жизни,
// 2 - как вдвое дальше).
XRSOUND_API extern float psSoundAirAbsorption;
// net370 (W1): условия воздуха в точке от мира (xrEngine/world) - температура,
// °C, и влажность, %. Нет поставщика - 20 °C и 50 %.
using SoundAirProvider = void (*)(const Fvector& P, float& temperature_c, float& humidity);
XRSOUND_API void sound_set_air_provider(SoundAirProvider provider);
// net375 (W3): ветер у слушателя, м/с (куда дует) - «тень» ветра (snd_wind_shadow). Нет
// поставщика - штиль.
using SoundWindProvider = void (*)(const Fvector& P, Fvector& wind);
XRSOUND_API void sound_set_wind_provider(SoundWindProvider provider);
XRSOUND_API extern float psSoundWindShadow; // net375: 0 - выкл, 1 - модель
// net219: каналы выхода miniaudio (snd_channels): 0 - как у устройства,
// 2 - стерео, 4 - квадро, 6 - 5.1, 8 - 7.1. Применяется snd_restart.
XRSOUND_API extern int psSoundOutputChannels;
// net203b: принудительная среда слушателя по имени пресета senvironment.xr
// (snd_env_force room) - проверить, что реверб вообще слышен; "off" -
// снять. false - нет такого пресета (в лог - список).
XRSOUND_API bool sound_env_force(pcstr name);
// net198: бэкенд звука (snd_backend). net201: применяется при старте и по
// snd_restart - на загруженном уровне, звуки продолжаются. Не открылся -
// следующий: miniaudio -> null.
// net223 (S7): по умолчанию miniaudio (свой микшер: реверб, эхо, оглушение,
// 5.1/7.1). net626: OpenAL убран; snd_backend openal (старые user.ltx) - miniaudio.
enum : u32
{
    snd_backend_openal = 0, // net626: только для старых настроек - открывается miniaudio
    snd_backend_null = 1, // без устройства: звуки симулируются, ИИ слышит
    snd_backend_miniaudio = 2, // net201 (S4): свой микшер на ma_device
};
XRSOUND_API extern u32 psSoundBackend;
XRSOUND_API extern u32 snd_device_id;

// net1175 (F3b): определён в движке (Engine.cpp), модуль звука только задаёт через set_default_scene -
// движок не линкует xrSound.
ENGINE_API extern ISoundScene* DefaultSoundScene;

// Flags
enum : u32
{
    // net223 (S7): бит 1 (ss_Hardware, snd_acceleration) убран - ни на что не влиял.
    ss_EFX = 1ul << 2ul, //!< Use efx
    ss_UseFloat32 = 1ul << 3ul, //!< Use 32-bit float sound instead of 16-bit
};

enum : u32
{
    sg_Undefined = 0,
    sg_SourceType = u32(-1),
};

enum : u32
{
    sm_Looped = 1ul << 0ul, //!< Looped
    sm_2D = 1ul << 1ul, //!< 2D mode
    sm_IgnoreTimeFactor = 1ul << 2ul
};

enum esound_type : u32
{
    st_Effect = 0,
    st_Music = 1,
};

/// definition (Sound Source)
class XRSOUND_API XR_NOVTABLE CSound_source
{
public:
    virtual ~CSound_source() = 0;
    [[nodiscard]] virtual float length_sec() const = 0;
    [[nodiscard]] virtual u32 game_type() const = 0;
    [[nodiscard]] virtual pcstr file_name() const = 0;
    [[nodiscard]] virtual u16 channels_num() const = 0;
    [[nodiscard]] virtual u32 bytes_total() const = 0;
};

inline CSound_source::~CSound_source() = default;

/// definition (Sound Source)
class XRSOUND_API CSound_environment
{};

/// definition (Sound Params)
class XRSOUND_API CSound_params
{
public:
    Fvector position;
    float base_volume;
    float volume;
    float freq;
    float min_distance;
    float max_distance;
    float max_ai_distance;
};

/// definition (Sound Interface)
class XRSOUND_API XR_NOVTABLE CSound_emitter
{
public:
    virtual ~CSound_emitter() = 0;

    virtual bool is_2D() = 0;
    virtual void switch_to_2D() = 0;
    virtual void switch_to_3D() = 0;
    virtual void set_position(const Fvector& pos) = 0;
    virtual void set_frequency(float freq) = 0;
    virtual void set_range(float min, float max) = 0;
    virtual void set_volume(float vol) = 0;
    virtual void set_priority(float vol) = 0;
    virtual void set_time(float t) = 0; //--#SM+#--
    virtual void stop(bool isDeffered) = 0;
    virtual void set_ignore_time_factor(bool ignore) = 0;
    virtual const CSound_params* get_params() = 0;
    virtual u32 play_time() = 0;
};

inline CSound_emitter::~CSound_emitter() = default;

/// definition (Sound Stream Interface)
class XRSOUND_API CSound_stream_interface
{};

/// definition (Sound Stream Interface)
class XRSOUND_API CSound_stats
{
public:
    u32 _rendered;
    u32 _simulated;
    u32 _events;
};

using ref_sound = resptr_core<CSound, resptrcode_sound>;

/// definition (Sound Callback)
typedef void sound_event(const ref_sound& S, float range);

namespace CDB
{
    class MODEL;
}

class XRSOUND_API XR_NOVTABLE ISoundScene
{
protected:
    friend struct resptrcode_sound;

public:
    virtual ~ISoundScene() = 0;

    virtual void play(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f) = 0;
    virtual void play_at_pos(ref_sound& S, IGameObject* O, const Fvector& pos, u32 flags = 0, float delay = 0.f) = 0;
    virtual void play_no_feedback(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f, Fvector* pos = nullptr,
        float* vol = nullptr, float* freq = nullptr, Fvector2* range = nullptr) = 0;

    virtual void stop_emitters() const = 0;
    virtual int pause_emitters(bool pauseState) = 0;

    virtual void set_handler(sound_event* E) = 0;
    virtual void set_geometry_env(IReader* I) = 0;
    virtual void set_geometry_som(IReader* I) = 0;
    virtual void set_geometry_occ(CDB::MODEL* M, const Fbox& aabb) = 0;
    // net394: материалы CFORM (индекс - TRI::material), прозрачные для лучей среды (probe, эхо): кусты, сетка
    // рабица, невидимые лестницы - по fSndOcclusionFactor из gamemtl. Пусто - все материалы отражают.
    virtual void set_probe_transparent_materials(xr_vector<u8> /*transparent*/) {}

    virtual void set_user_env(CSound_environment* E) = 0;
    virtual void set_environment(u32 id, CSound_environment** dst_env) = 0;
    virtual void set_environment_size(CSound_environment* src_env, CSound_environment** dst_env) = 0;
    virtual CSound_environment* get_environment(const Fvector& P) = 0;

    virtual float get_occlusion_to(const Fvector& hear_pt, const Fvector& snd_pt, float dispersion = 0.2f) = 0;
    virtual float get_occlusion(const Fvector& P, float R, Fvector* occ) = 0;

    virtual void object_relcase(IGameObject* obj) = 0;
};

inline ISoundScene::~ISoundScene() = default;

/// definition (Sound Manager Interface)
class XRSOUND_API XR_NOVTABLE ISoundManager
{
protected:
    friend struct CSound;
    friend struct resptrcode_sound;

    virtual CSound* create(pcstr fName, esound_type sound_type, u32 game_type) = 0;
    virtual void destroy(CSound& S) = 0;

    virtual void attach_tail(CSound& S, pcstr fName) = 0;

public:
    virtual ~ISoundManager() = default;

    // Decode the file header into the shared source cache and drop the result.
    // Safe to call from a worker thread: the cache takes its own lock and the
    // decode itself works on a stack object (SoundRender_Core_SourceManager).
    // A later create() of the same name is then a cache hit.
    virtual void prefetch(pcstr fName) = 0;

    virtual ISoundScene* create_scene() = 0;
    virtual void destroy_scene(ISoundScene*&) = 0;

    virtual void _restart() = 0;
    virtual bool i_locked() = 0;

    virtual void stop_emitters() = 0;
    virtual int pause_emitters(bool pauseState) = 0;

    virtual void set_master_volume(float f = 1.f) = 0;

    virtual void update(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R) = 0;
    virtual void render() = 0;
    virtual void statistic(CSound_stats* s0, CSound_stats_ext* s1) = 0;
    virtual void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) = 0;

    virtual const Fvector& listener_position() = 0;

    virtual void refresh_sources() = 0;

    // net221 (S6): оглушение - геймплей.
    // Доля «снаружи» в точке P по probe среды (0 - помещение, 1 - открыто);
    // -1 - неизвестно (нет геометрии, среда задана уровнем). Работает и на
    // null-бэкенде (сервер): доза оглушения НПС в помещении больше.
    virtual float outdoor_at(const Fvector& P) = 0;
    // Защита слуха слушателя от снаряжения (0..0.95): доза оглушения x (1 - p).
    virtual void set_hearing_protection(float protection) = 0;
    // Текущее оглушение слушателя 0..1 (miniaudio; иначе 0) - для скриптов.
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
XRSOUND_API ISoundModule* xrSound_Module();

// Учёт незавершённых фоновых предзагрузок.
//
// prefetch() безопасно звать с воркера, но задача, поставленная в очередь, живёт
// своей жизнью и не держит звуковую подсистему. Destroy() обнуляет GEnv.Sound и
// удаляет рендер - и задача, добравшаяся до вызова после этого, падает на
// нулевом указателе. В SDK движок останавливается и стартует постоянно, так что
// окно открывается на каждой пересборке.
//
// begin() зовётся на игровом потоке ДО постановки задачи, а не внутри неё:
// иначе Destroy() успевает пройти в промежутке между постановкой и стартом,
// увидеть ноль и снести всё под уже стоящей в очереди работой.
XRSOUND_API void sound_prefetch_begin();
XRSOUND_API void sound_prefetch_end();
// net157: дождаться, пока все поставленные задачи подкачки закончатся (не
// дольше timeout_sec). true - очередь пуста. Нужна перед сносом уровня:
// задача прогрева голосов сталкера перебирает файлы через FS на воркере, а
// главный поток при выгрузке уровня меняет таблицу путей CLocatorAPI.
XRSOUND_API bool sound_prefetch_drain(float timeout_sec);

// net200 (S3): есть ли звук name (путь в $game_sounds$ без расширения) в любом
// из форматов .wav, .flac, .mp3, .ogg - именно в этом порядке (мод перекрывает
// архивный .ogg файлом другого формата). fn - полный путь
// найденного файла; не нашёлся - путь с .ogg (для сообщения об ошибке).
// Замена FS.exist(fn, "$game_sounds$", name, ".ogg") в игровом коде.
XRSOUND_API bool sound_file_exist(string_path& fn, pcstr name);

// net195 (S0, doc/sound_plan.md): перепись звука - сколько звуков просили
// создать и сыграть, сколько отсеяно (нет устройства, нет файла), сколько
// получили голос и сколько событий ушло ИИ. Счётчики накопительные за
// процесс; строку "~ snd.census: ..." печатает уровень (IGame_Level) раз в
// 5 с при ключе -snd_diag. Нужна замеру «слышит ли ИИ на сервере без
// звукового устройства» и базовой статистике перед сменой бэкенда.
struct SoundCensus
{
    u32 create{}, create_no_device{}, create_no_source{};
    u32 play{}, play_no_device{}, play_no_handle{};
    u32 to_target{}, steals{}; // эмиттер получил голос / вытеснил чужой звук
    u32 events{};              // Event_Propagade: событие для ИИ поставлено
    u32 targets{}, targets_busy_max{}, emitters_max{};
    u32 updates{};
    u64 update_us{}, update_us_max{};
    u32 async_created{}, async_waiting{}, async_played{}, async_late{}; // net930
};
XRSOUND_API SoundCensus& sound_census();
#if XR_DIAG
XRSOUND_API bool sound_census_enabled();
#else // net750: Release и Master Gold - без -snd_diag
[[nodiscard]] constexpr bool sound_census_enabled() noexcept { return false; }
#endif


class CSound_UserDataVisitor;

class CSound_UserData : public xr_resource
{
public:
    virtual ~CSound_UserData() = default;
    virtual void accept(CSound_UserDataVisitor*) = 0;
    virtual void invalidate() = 0;
};

using CSound_UserDataPtr = resptr_core<CSound_UserData, resptr_base<CSound_UserData>>;

struct CSound final : public xr_resource
{
public:
    //shared_str nm;
    CSound_source* handle{}; //!< Pointer to wave-source interface
    CSound_emitter* feedback{}; //!< Pointer to emitter, automatically clears on emitter-stop

    esound_type s_type{ st_Effect };
    int g_type{}; //!< Sound type, usually for AI

    IGameObject* g_object{}; //!< Game object that emits ref_sound
    CSound_UserDataPtr g_userdata{};
    shared_str fn_attached[2];

    u32 dwBytesTotal{};
    float fTimeTotal{};

    CSound(CSound_source* src) : handle(src) { VERIFY(src); }
    ~CSound() override { GEnv.Sound->destroy(*this); }
};

/*! \class ref_sound
\brief Sound source + control

The main class representing source/emitter interface
This class in fact just hides internals and redirect calls to
specific sub-systems
*/
struct resptrcode_sound : public resptr_base<CSound>
{
    [[nodiscard]]
    ICF CSound_source*     _handle()     const { return p_ ? p_->handle   : nullptr; }

    [[nodiscard]]
    ICF CSound_emitter*    _feedback()   const { return p_ ? p_->feedback : nullptr; }

    [[nodiscard]]
    ICF IGameObject*       _g_object()   const { VERIFY(p_); return p_ ? p_->g_object : nullptr; }

    [[nodiscard]]
    ICF int                _g_type()     const { VERIFY(p_); return p_ ? p_->g_type : 0; }

    [[nodiscard]]
    ICF esound_type        _sound_type() const { VERIFY(p_); return p_ ? p_->s_type : st_Effect; }

    [[nodiscard]]
    ICF CSound_UserDataPtr _g_userdata() const { VERIFY(p_); return p_ ? p_->g_userdata : nullptr; }

    ICF bool create(pcstr name, esound_type sound_type, u32 game_type)
    {
        VerSndUnlocked();
        _set(GEnv.Sound->create(name, sound_type, game_type));
        return _get();
    }

    ICF void destroy()
    {
        _set(nullptr);
    }

    ICF void attach_tail(pcstr name) const
    {
        VerSndUnlocked();
        if (!p_)
            return;
        GEnv.Sound->attach_tail(*p_, name);
    }

    void clone(const ref_sound& from, esound_type sound_type, u32 game_type)
    {
        if (!from._get())
            return;
        _set(xr_new<CSound>(from->handle));
        p_->dwBytesTotal = from->dwBytesTotal;
        p_->fTimeTotal = from->fTimeTotal;
        p_->fn_attached[0] = from->fn_attached[0];
        p_->fn_attached[1] = from->fn_attached[1];
        p_->g_type = (game_type == sg_SourceType) ? p_->handle->game_type() : game_type;
        p_->s_type = sound_type;
    }

    ICF void play(IGameObject* O, u32 flags = 0, float delay = 0.f)
    {
        if (!p_ || !DefaultSoundScene)
            return;
        VerSndUnlocked();
        DefaultSoundScene->play(static_cast<ref_sound&>(*this), O, flags, delay);
    }

    ICF void play_at_pos(IGameObject* O, const Fvector& pos, u32 flags = 0, float delay = 0.f)
    {
        if (!p_ || !DefaultSoundScene)
            return;
        VerSndUnlocked();
        DefaultSoundScene->play_at_pos(static_cast<ref_sound&>(*this), O, pos, flags, delay);
    }

    ICF void play_no_feedback(IGameObject* O, u32 flags = 0, float delay = 0.f, Fvector* pos = nullptr, float* vol = nullptr, float* freq = nullptr, Fvector2* range = nullptr)
    {
        if (!p_ || !DefaultSoundScene)
            return;
        VerSndUnlocked();
        DefaultSoundScene->play_no_feedback(static_cast<ref_sound&>(*this), O, flags, delay, pos, vol, freq, range);
    }

    ICF void stop()                           const { VerSndUnlocked(); if (_feedback()) _feedback()->stop(false); }
    ICF void stop_deferred()                  const { VerSndUnlocked(); if (_feedback()) _feedback()->stop(true ); }

    ICF void set_position(const Fvector& pos) const { VerSndUnlocked(); if (_feedback()) _feedback()->set_position(pos); }
    ICF void set_frequency(float freq)        const { VerSndUnlocked(); if (_feedback()) _feedback()->set_frequency(freq); }
    ICF void set_range(float min, float max)  const { VerSndUnlocked(); if (_feedback()) _feedback()->set_range(min, max); }
    ICF void set_volume(float vol)            const { VerSndUnlocked(); if (_feedback()) _feedback()->set_volume(vol); }
    ICF void set_priority(float p)            const { VerSndUnlocked(); if (_feedback()) _feedback()->set_priority(p); }
    ICF void set_time(float t)                const { VerSndUnlocked(); if (_feedback()) _feedback()->set_time(t); }; //--#SM+#--

    [[nodiscard]]
    ICF const CSound_params* get_params() const
    {
        VerSndUnlocked();
        return _feedback() ? _feedback()->get_params() : nullptr;
    }

    ICF void set_params(CSound_params* p) const
    {
        VerSndUnlocked();
        if (CSound_emitter* const feedback = _feedback())
        {
            feedback->set_position(p->position);
            feedback->set_frequency(p->freq);
            feedback->set_range(p->min_distance, p->max_distance);
            feedback->set_volume(p->volume);
        }
    }

    [[nodiscard]]
    ICF float get_length_sec() const { return p_ ? p_->fTimeTotal : 0.0f; }

    static void VerSndUnlocked()
    {
        VERIFY(!GEnv.Sound->i_locked());
    }
};

class CSound_stats_ext // net1175: без экспорта - всё inline
{
public:
    struct SItem
    {
        shared_str name;
        CSound_params params;
        float volume;
        esound_type type;
        u32 game_type;
        IGameObject* game_object;

        struct
        {
            u32 _3D : 1;
            u32 _rendered : 1;
        };
    };

    using item_vec = xr_vector<SItem>;
    item_vec items;

    void clear() { items.clear(); }
    void append(const SItem& itm) { items.push_back(itm); }
};
