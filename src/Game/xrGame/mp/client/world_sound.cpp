// net197: звук мира с сервера на клиенте - см. world_sound.h
#include "StdAfx.h"

#include "mp/client/world_sound.h"
#include "mp/diag/diag.h"
#include "mp/protocol/world_sound.h"

#include "Engine/xrEngine/api/render/Kinematics.h"
#include "level/Level.h"
#include "Core/xrCore/Animation/Bone.hpp"

namespace mp::client::world_sound
{
namespace
{
using protocol::WorldSound;
using protocol::WorldSoundOp;

struct Playing
{
    ref_sound sound;
    u16 object{ u16(-1) };
    u16 bone{ BI_NONE };
};

xr_unordered_map<u32, Playing> s_playing;

struct Census
{
    u32 play{}, play_no_feedback{}, missing_file{}, no_object{}, stop{}, change{}, unknown_id{}, bad_packet{};
    u32 suppressed{};
    u32 last_report{};
} s_census;

void report()
{
    if (!diag::enabled(diag::Channel::sound))
        return;
    if (Device.dwTimeGlobal - s_census.last_report < 5000)
        return;
    s_census.last_report = Device.dwTimeGlobal;
    diag::log(diag::Channel::sound,
        "client: play=%u no_feedback=%u missing_file=%u no_object=%u stop=%u change=%u unknown_id=%u "
        "bad_packet=%u puppet_voices_suppressed=%u playing=%u",
        s_census.play, s_census.play_no_feedback, s_census.missing_file, s_census.no_object, s_census.stop, s_census.change, s_census.unknown_id,
        s_census.bad_packet, s_census.suppressed, u32(s_playing.size()));
}

[[nodiscard]] bool bone_position(IGameObject& object, u16 bone, Fvector& out)
{
    IKinematics* K = object.Visual() ? smart_cast<IKinematics*>(object.Visual()) : nullptr;
    if (!K || bone == BI_NONE || bone >= K->LL_BoneCount())
        return false;
    Fmatrix m;
    m.mul_43(object.XFORM(), K->LL_GetBoneInstance(bone).mTransform);
    out = m.c;
    return true;
}

void play(const WorldSound& msg)
{
    ref_sound sound;
    if (!sound.create(msg.file.c_str(), msg.music ? st_Music : st_Effect, SOUND_TYPE_NO_SOUND))
    {
        ++s_census.missing_file;
        return;
    }

    IGameObject* object = valid(msg.object) ? Level().Objects.net_Find(raw(msg.object)) : nullptr;
    if (valid(msg.object) && !object)
        ++s_census.no_object; // объект не в онлайне у клиента - играем в точке

    Fvector pos = msg.pos;
    u16 bone = BI_NONE;
    if (object && msg.bone.c_str() && msg.bone.c_str()[0])
    {
        if (IKinematics* K = object->Visual() ? smart_cast<IKinematics*>(object->Visual()) : nullptr)
            bone = K->LL_BoneID(msg.bone);
        if (!bone_position(*object, bone, pos))
            bone = BI_NONE;
    }

    if (msg.id == 0)
    {
        float volume = msg.volume;
        float frequency = msg.frequency;
        Fvector2 range{ msg.min_distance, msg.max_distance };
        sound.play_no_feedback(object, msg.flags, msg.delay, &pos, &volume, &frequency, msg.max_distance > 0.f ? &range : nullptr);
        ++s_census.play_no_feedback;
        return;
    }

    sound.play_at_pos(object, pos, msg.flags, msg.delay);
    if (msg.max_distance > 0.f)
        sound.set_range(msg.min_distance, msg.max_distance);
    sound.set_volume(msg.volume);
    sound.set_frequency(msg.frequency);

    Playing& entry = s_playing[msg.id];
    if (entry.sound._feedback())
        entry.sound.stop(); // тот же номер - новый запуск
    entry.sound = sound;
    entry.object = object ? object->ID() : u16(-1);
    entry.bone = bone;
    ++s_census.play;
}

void control(const WorldSound& msg)
{
    const auto it = s_playing.find(msg.id);
    if (it == s_playing.end())
    {
        ++s_census.unknown_id; // отыграл, не дошёл или клиент подключился позже
        return;
    }
    Playing& entry = it->second;
    switch (msg.op)
    {
    case WorldSoundOp::play: break;
    case WorldSoundOp::stop:
        entry.sound.stop();
        s_playing.erase(it);
        ++s_census.stop;
        return;
    case WorldSoundOp::stop_deferred:
        entry.sound.stop_deferred(); // запись уйдёт в update, когда затухнет
        ++s_census.stop;
        return;
    case WorldSoundOp::set_position:
        entry.bone = BI_NONE; // положение теперь задаёт сервер
        entry.sound.set_position(msg.pos);
        break;
    case WorldSoundOp::set_volume:    entry.sound.set_volume(msg.volume); break;
    case WorldSoundOp::set_frequency: entry.sound.set_frequency(msg.frequency); break;
    }
    ++s_census.change;
}
} // namespace

void on_event(const ClientView&, u16, NET_Packet& packet)
{
    WorldSound msg;
    if (!protocol::read(packet, msg))
    {
        ++s_census.bad_packet;
        return;
    }
    if (msg.op == WorldSoundOp::play)
        play(msg);
    else
        control(msg);
    report();
}

void update(const ClientView&)
{
    for (auto it = s_playing.begin(); it != s_playing.end();)
    {
        Playing& entry = it->second;
        if (!entry.sound._feedback())
        {
            it = s_playing.erase(it);
            continue;
        }
        if (entry.bone != BI_NONE)
        {
            Fvector pos;
            IGameObject* object = Level().Objects.net_Find(entry.object);
            if (object && bone_position(*object, entry.bone, pos))
                entry.sound.set_position(pos);
            else
                entry.bone = BI_NONE; // марионетка ушла - звук остаётся на месте
        }
        ++it;
    }
    report();
}

void reset()
{
    for (auto& [id, entry] : s_playing)
        entry.sound.stop();
    s_playing.clear();
}

bool suppress_puppet_voice(const ClientView&, const IGameObject& object)
{
    if (object.Local())
        return false;
    ++s_census.suppressed;
    return true;
}
} // namespace mp::client::world_sound
