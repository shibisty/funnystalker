#pragma once
// net197: GE_WORLD_SOUND - звук, запущенный логикой сервера (голос НПС из
// CSoundPlayer, звук скрипта через sound_object), клиентам. Сервер -> все
// удалённые клиенты (2D-звук актёра - только его владельцу), dest = объект
// звука или 0xffff. Клиент играет звук сам: на марионетке (за костью) или в
// точке. Звуки, которые клиент играет сам (выстрелы, шаги из анимаций),
// сюда не попадают.
#include "../core/ids.h"
#include "codec.h"

namespace mp::protocol
{
enum class WorldSoundOp : u8
{
    play = 1,      // запустить (id 0 - без обратной связи: остановить нельзя)
    stop,          // остановить сразу
    stop_deferred, // остановить с затуханием
    set_position,
    set_volume,
    set_frequency,
};

[[nodiscard]] constexpr bool wire_valid(WorldSoundOp op) noexcept
{
    switch (op)
    {
    case WorldSoundOp::play:
    case WorldSoundOp::stop:
    case WorldSoundOp::stop_deferred:
    case WorldSoundOp::set_position:
    case WorldSoundOp::set_volume:
    case WorldSoundOp::set_frequency: return true;
    }
    return false;
}

// Откуда звук на сервере (для переписи и для решения клиента).
enum class WorldSoundSource : u8
{
    voice = 0,  // CSoundPlayer: голоса и звуки ИИ сталкеров и монстров
    script = 1, // sound_object скрипта: темы, музыка, зацикленные звуки
};

[[nodiscard]] constexpr bool wire_valid(WorldSoundSource s) noexcept
{
    return s == WorldSoundSource::voice || s == WorldSoundSource::script;
}

struct WorldSound
{
    WorldSoundOp op{ WorldSoundOp::play };
    u32 id{ 0 }; // номер звука на сервере; 0 - только для play без обратной связи

    // play
    WorldSoundSource source{ WorldSoundSource::voice };
    ObjectId object{ ObjectId::none }; // объект звука (g_object)
    shared_str file;                   // путь в $game_sounds$ без расширения
    shared_str bone;                   // кость объекта, за которой идёт звук (голос)
    u32 flags{ 0 };                    // sm_Looped, sm_2D, ...
    bool music{ false };               // st_Music, иначе st_Effect
    float delay{ 0.f };
    float min_distance{ 0.f };
    float max_distance{ 0.f };

    // play, set_position / set_volume / set_frequency
    Fvector pos{ 0.f, 0.f, 0.f };
    float volume{ 1.f };
    float frequency{ 1.f };

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(op, id);
        switch (op)
        {
        case WorldSoundOp::play:
            ar(source, object, file, bone, flags, music, delay, min_distance, max_distance, pos, volume, frequency);
            if (!file.c_str() || !file.c_str()[0])
                ar.fail(); // звук без файла
            break;
        case WorldSoundOp::stop:
        case WorldSoundOp::stop_deferred: break;
        case WorldSoundOp::set_position:  ar(pos); break;
        case WorldSoundOp::set_volume:    ar(volume); break;
        case WorldSoundOp::set_frequency: ar(frequency); break;
        }
        if (op != WorldSoundOp::play && id == 0)
            ar.fail(); // управлять можно только звуком с номером
    }

    bool operator==(const WorldSound& o) const
    {
        return op == o.op &&
            id == o.id &&
            source == o.source &&
            object == o.object &&
            file == o.file &&
            bone == o.bone &&
            flags == o.flags &&
            music == o.music &&
            delay == o.delay &&
            min_distance == o.min_distance &&
            max_distance == o.max_distance &&
            pos.x == o.pos.x &&
            pos.y == o.pos.y &&
            pos.z == o.pos.z &&
            volume == o.volume &&
            frequency == o.frequency;
    }
};
} // namespace mp::protocol
