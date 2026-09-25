#include "stdafx.h"
#pragma hdrstop

#include "SoundRender_CoreA.h"
#include "SoundRender_TargetA.h"
#include "OpenALDeviceList.h"
#include "SoundRender_EffectsA_EAX.h"

CSoundRender_CoreA::CSoundRender_CoreA(CSoundManager& p)
    : CSoundRender_Core(p)
{
    pDevice = nullptr;
    pDeviceList = nullptr;
    pContext = nullptr;
}

CSoundRender_CoreA::~CSoundRender_CoreA() { xr_delete(pDeviceList); } // net198: после _clear - уже пусто

void CSoundRender_CoreA::_restart() { inherited::_restart(); }

void CSoundRender_CoreA::_initialize_devices_list()
{
    pDeviceList = xr_new<ALDeviceList>();

    if (0 == pDeviceList->GetNumDevices())
    {
        Log("! SOUND: OpenAL: No sound devices found.");
        bPresent = false;
        xr_delete(pDeviceList);
        return; // net198: было bPresent = true и после «устройств нет»
    }
    bPresent = true;
}

void CSoundRender_CoreA::_initialize()
{
    ZoneScoped;

    if (!pDeviceList)
    {
        VERIFY2(pDeviceList, "Probably incorrect initialization order. Make sure to call _initialize_devices_list() first.");
        bPresent = false;
        return;
    }

    pDeviceList->SelectBestDevice();
    R_ASSERT(snd_device_id >= 0 && snd_device_id < pDeviceList->GetNumDevices());
    const ALDeviceDesc& deviceDesc = pDeviceList->GetDeviceDesc(snd_device_id);

    // OpenAL device
    pDevice = alcOpenDevice(deviceDesc.name);
    if (!pDevice)
    {
        Log("! SOUND: OpenAL: Failed to create device.");
        bPresent = false;
        return;
    }

    // Get the device specifier.
    //const ALCchar* deviceSpecifier = alcGetString(pDevice, ALC_DEVICE_SPECIFIER);

    // Create context
    pContext = alcCreateContext(pDevice, nullptr);
    if (!pContext)
    {
        Log("! SOUND: OpenAL: Failed to create context.");
        bPresent = FALSE;
        alcCloseDevice(pDevice);
        pDevice = nullptr;
        return;
    }

    // clear errors
    alGetError();
    alcGetError(pDevice);

    // net201: как OpenAL Soft выводит звук. HRTF (на наушниках OpenAL Soft
    // включает его сам) меняет громкости и панораму - при сравнении с
    // miniaudio это надо знать.
    {
        constexpr ALCenum alc_hrtf_soft = 0x1992, alc_hrtf_specifier_soft = 0x1995, alc_output_mode_soft = 0x19AC;
        ALCint hrtf = 0, mode = 0;
        if (alcIsExtensionPresent(pDevice, "ALC_SOFT_HRTF"))
            alcGetIntegerv(pDevice, alc_hrtf_soft, 1, &hrtf);
        if (alcIsExtensionPresent(pDevice, "ALC_SOFT_output_mode"))
            alcGetIntegerv(pDevice, alc_output_mode_soft, 1, &mode);
        alcGetError(pDevice);
        pcstr mode_name = "unknown";
        switch (mode)
        {
        case 0x1500: mode_name = "mono"; break;
        case 0x1501: mode_name = "stereo"; break;
        case 0x19AE: mode_name = "stereo panpot"; break;
        case 0x19AF: mode_name = "stereo UHJ"; break;
        case 0x19B2: mode_name = "stereo HRTF"; break;
        case 0x1503: mode_name = "quad"; break;
        case 0x1504: mode_name = "5.1"; break;
        case 0x1505: mode_name = "6.1"; break;
        case 0x1506: mode_name = "7.1"; break;
        }
        const pcstr hrtf_name = hrtf ? alcGetString(pDevice, alc_hrtf_specifier_soft) : nullptr;
        Msg("* SOUND: OpenAL: output %s, HRTF %s", mode_name, hrtf ? (hrtf_name ? hrtf_name : "on") : "off");
    }

    // Set active context
    AC_CHK(alcMakeContextCurrent(pContext));

    // initialize listener
    A_CHK(alListener3f(AL_POSITION, 0.f, 0.f, 0.f));
    A_CHK(alListener3f(AL_VELOCITY, 0.f, 0.f, 0.f));
    Fvector orient[2] = {{0.f, 0.f, 1.f}, {0.f, 1.f, 0.f}};
    A_CHK(alListenerfv(AL_ORIENTATION, (const ALfloat*)&orient[0].x));
    A_CHK(alListenerf(AL_GAIN, 1.f));

    supports_float_pcm = alIsExtensionPresent("AL_EXT_FLOAT32")  // first is OpenAL Soft,
                      || alIsExtensionPresent("AL_EXT_float32"); // second is macOS

    supports_float_pcm &= psSoundFlags.test(ss_UseFloat32);
    init_formats(); // net200

#if defined(XR_HAS_EAX)
    // Check for EAX extension
    if (deviceDesc.props.eax && !m_effects)
    {
        m_effects = xr_new<CSoundRender_EffectsA_EAX>();
        if (!m_effects->initialized())
        {
            Log("SOUND: OpenAL: Failed to initialize EAX.");
            xr_delete(m_effects);
        }
    }
#endif
    inherited::_initialize();

    // net198: голосов - сколько даст устройство (snd_voices 0, не больше 128)
    // или сколько задано. OpenAL Soft по умолчанию даёт 255 моно + 1 стерео.
    ALCint mono_sources = 0, stereo_sources = 0;
    alcGetIntegerv(pDevice, ALC_MONO_SOURCES, 1, &mono_sources);
    alcGetIntegerv(pDevice, ALC_STEREO_SOURCES, 1, &stereo_sources);
    const u32 device_voices = u32(std::max(0, mono_sources) + std::max(0, stereo_sources));
    const u32 wanted_voices =
        psSoundVoices > 0 ? u32(psSoundVoices) : std::min<u32>(device_voices ? device_voices : 32, 128);

    // Pre-create targets
    CSoundRender_Target* T = nullptr;
    for (u32 tit = 0; tit < wanted_voices; tit++)
    {
        T = xr_new<CSoundRender_TargetA>();
        if (T->_initialize())
        {
            s_targets.emplace_back(T);
        }
        else
        {
            Log("! SOUND: OpenAL: Max targets - ", tit);
            T->_destroy();
            xr_delete(T);
            break;
        }
    }
    Msg("* SOUND: OpenAL: %u voices (device offers mono=%d stereo=%d, snd_voices %d)", u32(s_targets.size()),
        mono_sources, stereo_sources, psSoundVoices);
}

// net200: форматы буфера. Моно и стерео - ядро OpenAL (float - AL_EXT_FLOAT32),
// квадро / 5.1 / 7.1 - AL_EXT_MCFORMATS (у OpenAL Soft есть всегда): их
// значения берутся у библиотеки по имени, alext.h может не быть.
void CSoundRender_CoreA::init_formats()
{
    for (auto& row : m_formats)
        for (auto& format : row)
            format = 0;

    m_formats[0][1] = AL_FORMAT_MONO16;
    m_formats[0][2] = AL_FORMAT_STEREO16;
    if (supports_float_pcm)
    {
        m_formats[1][1] = AL_FORMAT_MONO_FLOAT32;
        m_formats[1][2] = AL_FORMAT_STEREO_FLOAT32;
    }

    const bool mc = alIsExtensionPresent("AL_EXT_MCFORMATS");
    if (mc)
    {
        const auto query = [](pcstr name) -> ALenum {
            const ALenum value = alGetEnumValue(name);
            alGetError(); // неизвестное имя - AL_INVALID_VALUE, не ошибка
            return value == -1 ? 0 : value;
        };
        m_formats[0][4] = query("AL_FORMAT_QUAD16");
        m_formats[0][6] = query("AL_FORMAT_51CHN16");
        m_formats[0][8] = query("AL_FORMAT_71CHN16");
        if (supports_float_pcm)
        {
            m_formats[1][4] = query("AL_FORMAT_QUAD32");
            m_formats[1][6] = query("AL_FORMAT_51CHN32");
            m_formats[1][8] = query("AL_FORMAT_71CHN32");
        }
    }

    channel_counts = 0;
    string64 list{};
    for (u32 n = 1; n < 9; ++n)
    {
        if (!al_format(n, supports_float_pcm))
            continue;
        channel_counts |= 1u << n;
        string16 item;
        xr_sprintf(item, list[0] ? " %u" : "%u", n);
        xr_strcat(list, item);
    }
    Msg("* SOUND: OpenAL: channels %s (AL_EXT_MCFORMATS %s), %s PCM", list, mc ? "yes" : "no",
        supports_float_pcm ? "float32" : "s16");
}

void CSoundRender_CoreA::set_master_volume(float f)
{
    if (bPresent)
        A_CHK(alListenerf(AL_GAIN, f));
}

void CSoundRender_CoreA::_clear()
{
    inherited::_clear();
    release_device();
    xr_delete(pDeviceList);
}

// net201: голоса, эффекты, контекст и устройство - то, что пересоздаёт смена
// бэкенда; источники и сцены остаются (_clear - выход из игры - удаляет и их).
void CSoundRender_CoreA::release_device()
{
    xr_delete(m_effects);
    // remove targets
    for (auto& T : s_targets)
    {
        T->_destroy();
        xr_delete(T);
    }
    s_targets.clear();
    // Reset the current context to NULL.
    alcMakeContextCurrent(nullptr);
    // Release the context and the device.
    if (pContext)
        alcDestroyContext(pContext);
    pContext = nullptr;
    if (pDevice)
        alcCloseDevice(pDevice);
    pDevice = nullptr;
}

void CSoundRender_CoreA::update_listener(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R, float dt)
{
    inherited::update_listener(P, D, N, R, dt);

    const auto listener = Listener.ToRHS();

    A_CHK(alListener3f(AL_POSITION, listener.position.x, listener.position.y, listener.position.z));
    A_CHK(alListener3f(AL_VELOCITY, 0.f, 0.f, 0.f));
    A_CHK(alListenerfv(AL_ORIENTATION, &listener.orientation[0].x));
}
