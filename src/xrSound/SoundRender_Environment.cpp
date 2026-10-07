#include "stdafx.h"

#include "SoundRender.h"
#include "SoundRender_Environment.h"

// net626: OpenAL убран - пределы и умолчания полей среды (формат EAX 2.0, им пользуются ЗП и реверб miniaudio)
// свои, без eax.h
namespace
{
constexpr u32 env_generic = 0;
constexpr float env_min_room = -10000.f, env_max_room = 0.f, env_def_room = -1000.f;
constexpr float env_min_room_hf = -10000.f, env_max_room_hf = 0.f, env_def_room_hf = -100.f;
constexpr float env_min_rolloff = 0.f, env_max_rolloff = 10.f, env_def_rolloff = 0.f;
constexpr float env_min_decay = 0.1f, env_max_decay = 20.f, env_def_decay = 1.49f;
constexpr float env_min_decay_hf = 0.1f, env_max_decay_hf = 2.f, env_def_decay_hf = 0.83f;
constexpr float env_min_refl = -10000.f, env_max_refl = 1000.f, env_def_refl = -2602.f;
constexpr float env_min_refl_delay = 0.f, env_max_refl_delay = 0.3f, env_def_refl_delay = 0.007f;
constexpr float env_min_reverb = -10000.f, env_max_reverb = 2000.f, env_def_reverb = 200.f;
constexpr float env_min_reverb_delay = 0.f, env_max_reverb_delay = 0.1f, env_def_reverb_delay = 0.011f;
constexpr float env_min_size = 1.f, env_max_size = 100.f, env_def_size = 7.5f;
constexpr float env_min_diff = 0.f, env_max_diff = 1.f, env_def_diff = 1.f;
constexpr float env_min_air = -100.f, env_max_air = 0.f, env_def_air = -5.f;
} // namespace

CSoundRender_Environment::CSoundRender_Environment()
{
    version = sdef_env_version;
    set_default();
}

CSoundRender_Environment::~CSoundRender_Environment() {}
void CSoundRender_Environment::set_default()
{
    Environment = env_generic;
    Room = env_def_room;
    RoomHF = env_def_room_hf;
    RoomRolloffFactor = env_def_rolloff;
    DecayTime = env_def_decay;
    DecayHFRatio = env_def_decay_hf;
    Reflections = env_def_refl;
    ReflectionsDelay = env_def_refl_delay;
    Reverb = env_def_reverb;
    ReverbDelay = env_def_reverb_delay;
    EnvironmentSize = env_def_size;
    EnvironmentDiffusion = env_def_diff;
    AirAbsorptionHF = env_def_air;
}

void CSoundRender_Environment::set_identity()
{
    set_default();
    Room = env_min_room;
    clamp();
}

void CSoundRender_Environment::lerp(CSoundRender_Environment& A, CSoundRender_Environment& B, float f)
{
    float fi = 1.f - f;

    Room = fi * A.Room + f * B.Room;
    RoomHF = fi * A.RoomHF + f * B.RoomHF;
    RoomRolloffFactor = fi * A.RoomRolloffFactor + f * B.RoomRolloffFactor;
    DecayTime = fi * A.DecayTime + f * B.DecayTime;
    DecayHFRatio = fi * A.DecayHFRatio + f * B.DecayHFRatio;
    Reflections = fi * A.Reflections + f * B.Reflections;
    ReflectionsDelay = fi * A.ReflectionsDelay + f * B.ReflectionsDelay;
    Reverb = fi * A.Reverb + f * B.Reverb;
    ReverbDelay = fi * A.ReverbDelay + f * B.ReverbDelay;
    EnvironmentSize = fi * A.EnvironmentSize + f * B.EnvironmentSize;
    EnvironmentDiffusion = fi * A.EnvironmentDiffusion + f * B.EnvironmentDiffusion;
    AirAbsorptionHF = fi * A.AirAbsorptionHF + f * B.AirAbsorptionHF;

    clamp();
}

/*
void CSoundRender_Environment::get			(EAXLISTENERPROPERTIES& ep)
{
    ep.lRoom					= iFloor(Room)					;	// room effect level at low frequencies
    ep.lRoomHF					= iFloor(RoomHF)				;   // room effect high-frequency level re. low frequency level
    ep.flRoomRolloffFactor		= RoomRolloffFactor				;   // like DS3D flRolloffFactor but for room effect
    ep.flDecayTime				= DecayTime						;   // reverberation decay time at low frequencies
    ep.flDecayHFRatio			= DecayHFRatio					;   // high-frequency to low-frequency decay time ratio
    ep.lReflections				= iFloor(Reflections)			;   // early reflections level relative to room effect
    ep.flReflectionsDelay		= ReflectionsDelay				;   // initial reflection delay time
    ep.lReverb					= iFloor(Reverb)	 			;   // late reverberation level relative to room effect
    ep.flReverbDelay			= ReverbDelay					;   // late reverberation delay time relative to initial reflection
    ep.dwEnvironment			= EAXLISTENER_DEFAULTENVIRONMENT;  	// sets all listener properties
    ep.flEnvironmentSize		= EnvironmentSize				;  	// environment size in meters
    ep.flEnvironmentDiffusion	= EnvironmentDiffusion			; 	// environment diffusion
    ep.flAirAbsorptionHF		= AirAbsorptionHF				;	// change in level per meter at 5 kHz
    ep.dwFlags					= EAXLISTENER_DEFAULTFLAGS		;	// modifies the behavior of properties
}
*/
void CSoundRender_Environment::clamp()
{
    ::clamp(Room, env_min_room, env_max_room);
    ::clamp(RoomHF, env_min_room_hf, env_max_room_hf);
    ::clamp(RoomRolloffFactor, env_min_rolloff, env_max_rolloff);
    ::clamp(DecayTime, env_min_decay, env_max_decay);
    ::clamp(DecayHFRatio, env_min_decay_hf, env_max_decay_hf);
    ::clamp(Reflections, env_min_refl, env_max_refl);
    ::clamp(ReflectionsDelay, env_min_refl_delay, env_max_refl_delay);
    ::clamp(Reverb, env_min_reverb, env_max_reverb);
    ::clamp(ReverbDelay, env_min_reverb_delay, env_max_reverb_delay);
    ::clamp(EnvironmentSize, env_min_size, env_max_size);
    ::clamp(EnvironmentDiffusion, env_min_diff, env_max_diff);
    ::clamp(AirAbsorptionHF, env_min_air, env_max_air);
}

bool CSoundRender_Environment::load(IReader* fs)
{
    version = fs->r_u32();
    if (version < 0x0003)
        return false;

    // if (version >= 0x0003)
    {
        fs->r_stringZ(name);

        Room = fs->r_float();
        RoomHF = fs->r_float();
        RoomRolloffFactor = fs->r_float();
        DecayTime = fs->r_float();
        DecayHFRatio = fs->r_float();
        Reflections = fs->r_float();
        ReflectionsDelay = fs->r_float();
        Reverb = fs->r_float();
        ReverbDelay = fs->r_float();
        EnvironmentSize = fs->r_float();
        EnvironmentDiffusion = fs->r_float();
        AirAbsorptionHF = fs->r_float();
    }

    if (version >= 0x0004)
        Environment = fs->r_u32();

    return true;
}

void CSoundRender_Environment::save(IWriter* fs)
{
    fs->w_u32(sdef_env_version);
    fs->w_stringZ(name);

    fs->w_float(Room);
    fs->w_float(RoomHF);
    fs->w_float(RoomRolloffFactor);
    fs->w_float(DecayTime);
    fs->w_float(DecayHFRatio);
    fs->w_float(Reflections);
    fs->w_float(ReflectionsDelay);
    fs->w_float(Reverb);
    fs->w_float(ReverbDelay);
    fs->w_float(EnvironmentSize);
    fs->w_float(EnvironmentDiffusion);
    fs->w_float(AirAbsorptionHF);

    if (sdef_env_version >= 0x0004)
        fs->w_u32(Environment);
}

//////////////////////////////////////////////////////////////////////////
void SoundEnvironment_LIB::Load(pcstr name)
{
    R_ASSERT(library.empty());
    IReader* F = FS.r_open(name);
    IReader* C;
    library.reserve(256);
    for (u32 chunk = 0; nullptr != (C = F->open_chunk(chunk)); chunk++)
    {
        CSoundRender_Environment* E = xr_new<CSoundRender_Environment>();
        if (E->load(C))
            library.push_back(E);
        C->close();
    }
    FS.r_close(F);
}
bool SoundEnvironment_LIB::Save(pcstr name)
{
    IWriter* F = FS.w_open(name);
    if (F)
    {
        for (u32 chunk = 0; chunk < library.size(); chunk++)
        {
            F->open_chunk(chunk);
            library[chunk]->save(F);
            F->close_chunk();
        }
        FS.w_close(F);
        return true;
    }
    return false;
}
void SoundEnvironment_LIB::Unload()
{
    for (auto& lib : library)
        xr_delete(lib);
    library.clear();
}
int SoundEnvironment_LIB::GetID(pcstr name)
{
    for (auto it = library.begin(); it != library.end(); ++it)
        if (0 == xr_stricmp(name, (*it)->name.c_str()))
            return int(it - library.begin());
    return -1;
}
CSoundRender_Environment* SoundEnvironment_LIB::Get(pcstr name)
{
    for (const auto& it : library)
        if (0 == xr_stricmp(name, it->name.c_str()))
            return it;
    return nullptr;
}
CSoundRender_Environment* SoundEnvironment_LIB::Get(int id) { return library[id]; }
CSoundRender_Environment* SoundEnvironment_LIB::Append(CSoundRender_Environment* parent)
{
    library.push_back(parent ? xr_new<CSoundRender_Environment>(*parent) : xr_new<CSoundRender_Environment>());
    return library.back();
}
void SoundEnvironment_LIB::Remove(pcstr name)
{
    for (auto it = library.begin(); it != library.end(); ++it)
        if (0 == xr_stricmp(name, (*it)->name.c_str()))
        {
            xr_delete(*it);
            library.erase(it);
            break;
        }
}
void SoundEnvironment_LIB::Remove(int id)
{
    xr_delete(library[id]);
    library.erase(library.begin() + id);
}
SoundEnvironment_LIB::SE_VEC& SoundEnvironment_LIB::Library() { return library; }
