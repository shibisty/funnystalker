#include "stdafx.h"
#include <atomic>

#include "SoundRender_Emitter.h"
#include "SoundRender_Core.h"
#include "SoundRender_Scene.h"
#include "SoundRender_Source.h"

#include "Core/xrCore/Threading/TaskManager.hpp"

extern float psSoundVEffects;

void CSoundRender_Emitter::set_position(const Fvector& pos)
{
    if (source()->channels_num() == 1 || bDownmix) // net202: сведённый в моно - в мире
        p_source.position = pos;
    else
        p_source.position.set(0, 0, 0);

    bMoved = true;
}

void CSoundRender_Emitter::set_frequency(float scale)
{
    VERIFY(_valid(scale));
    if (_valid(scale))
        p_source.freq = scale;
}

// Перемотка звука на заданную секунду [rewind snd to target time] --#SM+#--
void CSoundRender_Emitter::set_time(float t)
{
    VERIFY2(get_length_sec() >= t, "set_time: time is bigger than length of sound");
    clamp(t, 0.0f, get_length_sec());
    fTimeToRewind = t;
}

CSoundRender_Emitter::CSoundRender_Emitter(CSoundRender_Scene* s)
    : scene(s),
      priority_scale(1.f),
      smooth_volume(1.f),
      occluder_volume(1.f),
      fade_volume(1.f),
      m_current_state(stStopped),
      bMoved(true),
      marker(0xabababab) {}

CSoundRender_Emitter::~CSoundRender_Emitter()
{
    // try to release dependencies, events, for example
    Event_ReleaseOwner();
    wait_prefill();
    prefill_alive->store(false, std::memory_order_release);
}

//////////////////////////////////////////////////////////////////////
void CSoundRender_Emitter::Event_ReleaseOwner()
{
    if (!owner_data)
        return;

    auto& events = scene->get_events();

    for (u32 it = 0; it < events.size(); it++)
    {
        if (owner_data == events[it].first)
        {
            events.erase(events.begin() + it);
            it--;
        }
    }
}

void CSoundRender_Emitter::Event_Propagade()
{
    fTimeToPropagade += ::Random.randF(s_f_def_event_pulse - 0.030f, s_f_def_event_pulse + 0.030f);
    if (!owner_data)
        return;
    if (!owner_data->g_type)
        return;
    if (!owner_data->g_object)
        return;
    if (!scene->get_events_handler())
        return;

    VERIFY(_valid(p_source.volume));
    // Calculate range
    const float clip = p_source.max_ai_distance * p_source.volume;
    const float range = std::min(p_source.max_ai_distance, clip);
    if (range < 0.1f)
        return;

    // Inform objects
    scene->get_events().emplace_back(owner_data, range);
    ++sound_census().events; // net195
}

void CSoundRender_Emitter::switch_to_2D()
{
    b2D = true;
    set_priority(100.f);
}

void CSoundRender_Emitter::switch_to_3D()
{
    b2D = false;
}

u32 CSoundRender_Emitter::play_time()
{
    if (m_current_state == stPlaying || m_current_state == stPlayingLooped || m_current_state == stSimulating ||
        m_current_state == stSimulatingLooped)
        return iFloor((SoundRender->fTimer_Value - fTimeStarted) * 1000.0f);
    return 0;
}

void CSoundRender_Emitter::set_cursor(u32 p)
{
    m_stream_cursor = p;

    if (owner_data._get() && owner_data->fn_attached[0].size())
    {
        u32 bt = ((CSoundRender_Source*)owner_data->handle)->bytes_total();
        if (m_stream_cursor >= m_cur_handle_cursor + bt)
        {
            // net200: поток открыт на прежнем файле - fill_data переоткроет его
            // на новом (раньше читался старый файл по курсорам нового).
            ++m_source_generation;
            SoundRender->i_destroy_source((CSoundRender_Source*)owner_data->handle);
            owner_data->handle = SoundRender->i_create_source(owner_data->fn_attached[0].c_str());
            owner_data->fn_attached[0] = owner_data->fn_attached[1];
            owner_data->fn_attached[1] = "";
            m_cur_handle_cursor = get_cursor(true);
        }
    }
}

u32 CSoundRender_Emitter::get_cursor(bool b_absolute) const
{
    if (b_absolute)
        return m_stream_cursor;
    VERIFY(m_stream_cursor - m_cur_handle_cursor >= 0);
    return m_stream_cursor - m_cur_handle_cursor;
}

void CSoundRender_Emitter::move_cursor(int offset)
{
    set_cursor(get_cursor(true) + offset);
}

void CSoundRender_Emitter::fill_data(void* dest, u32 offset, u32 size)
{
    if (stream && m_stream_generation != m_source_generation)
        source()->close(stream); // net200: источник сменился (attach_tail)
    if (!stream)
    {
        stream = source()->open();
        m_stream_generation = m_source_generation;
    }
    source()->decompress(dest, offset, size, stream);
}

void CSoundRender_Emitter::fill_block(void* ptr, u32 size)
{
    ZoneScoped;

    // Msg			("stream: %10s - [%X]:%d, p=%d, t=%d",*source->fname,ptr,size,position,source->dwBytesTotal);
    u8* dest = (u8*)(ptr);
    const u32 dwBytesTotal = get_bytes_total();

    if ((get_cursor(true) + size) > dwBytesTotal)
    {
        // We are reaching the end of data, what to do?
        switch (m_current_state)
        {
        case stPlaying:
        { // Fill as much data as we can, zeroing remainder
            if (get_cursor(true) >= dwBytesTotal)
            {
                // ??? We requested the block after remainder - just zero
                memset(dest, 0, size);
            }
            else
            {
                // Calculate remainder
                const u32 sz_data = dwBytesTotal - get_cursor(true);
                const u32 sz_zero = (get_cursor(true) + size) - dwBytesTotal;
                VERIFY(size == (sz_data + sz_zero));
                fill_data(dest, get_cursor(false), sz_data);
                memset(dest + sz_data, 0, sz_zero);
            }
            move_cursor(size);
        }
        break;
        case stPlayingLooped:
        {
            u32 hw_position = 0;
            do
            {
                u32 sz_data = dwBytesTotal - get_cursor(true);
                const u32 sz_write = std::min(size - hw_position, sz_data);
                fill_data(dest + hw_position, get_cursor(true), sz_write);
                hw_position += sz_write;
                move_cursor(sz_write);
                set_cursor(get_cursor(true) % dwBytesTotal);
            } while (0 != (size - hw_position));
        }
        break;
        default: FATAL("SOUND: Invalid emitter state"); break;
        }
    }
    else
    {
        const u32 bt_handle = ((CSoundRender_Source*)owner_data->handle)->bytes_total();
        if (get_cursor(true) + size > m_cur_handle_cursor + bt_handle)
        {
            R_ASSERT(owner_data->fn_attached[0].size());

            u32 rem = 0;
            if ((m_cur_handle_cursor + bt_handle) > get_cursor(true))
            {
                rem = (m_cur_handle_cursor + bt_handle) - get_cursor(true);

#ifdef DEBUG
                Msg("reminder from prev source %d", rem);
#endif // #ifdef DEBUG
                fill_data(dest, get_cursor(false), rem);
                move_cursor(rem);
            }
#ifdef DEBUG
            Msg("recurce from next source %d", size - rem);
#endif // #ifdef DEBUG
            fill_block(dest + rem, size - rem);
        }
        else
        {
            // Everything OK, just stream
            fill_data(dest, get_cursor(false), size);
            move_cursor(size);
        }
    }
}

std::pair<u8*, size_t> CSoundRender_Emitter::obtain_block()
{
    wait_prefill();
    const std::pair result = { temp_buf[current_block].data(), temp_buf[current_block].size() };
    ++current_block;
    if (current_block >= sdef_target_count_prefill)
        current_block = 0;
    --filled_blocks;
    return std::move(result);
}

void CSoundRender_Emitter::fill_all_blocks()
{
    current_block = 0;
    for (size_t i = 0; i < sdef_target_count_prefill; ++i)
        fill_block(temp_buf[i].data(), temp_buf[i].size());
    filled_blocks = sdef_target_count_prefill;
}

// Общий стоп-кран для задач подкачки: CSoundManager::Destroy() опускает его
// до разбора звука. Задача, которая после этого всё же дошла до исполнения
// (~TaskManager в xrCore::_destroy доигрывает очередь), выходит, не трогая
// ни эмиттер, ни источник - они к тому моменту могут быть разобраны, даже
// если сам эмиттер почему-то не удалён (флаг alive у него ещё поднят).
std::atomic<bool> g_sound_prefill_enabled{true};

void CSoundRender_Emitter::dispatch_prefill()
{
    wait_prefill();
    if (filled_blocks >= sdef_target_count_prefill)
        return;
    if (!g_sound_prefill_enabled.load(std::memory_order_acquire))
        return;

    // Указатель на задачу хранит эмиттер, а не задача: раньше задача сама
    // обнуляла prefill_task в конце, и если воркер успевал доиграть её до
    // store() ниже, в поле оставался указатель на уже законченную задачу.
    // Здесь задача поле не трогает - его снимает wait_prefill() после Wait.
    const auto alive = prefill_alive;
    const auto task = &TaskScheduler->AddTask([this, alive]
    {
        if (!alive->load(std::memory_order_acquire) || !g_sound_prefill_enabled.load(std::memory_order_acquire))
            return; // эмиттер уже удалён или звук разбирается (выход из игры: ~TaskManager доигрывает очередь)

        size_t next_block_to_fill = (current_block + filled_blocks) % sdef_target_count_prefill;

        while (filled_blocks < sdef_target_count_prefill && alive->load(std::memory_order_acquire) &&
            g_sound_prefill_enabled.load(std::memory_order_acquire))
        {
            auto& block = temp_buf[next_block_to_fill];

            fill_block(block.data(), block.size());

            next_block_to_fill = (next_block_to_fill + 1) % sdef_target_count_prefill;
            filled_blocks++;
        }
    });

    prefill_task.store(task, std::memory_order_release);
}

void CSoundRender_Emitter::wait_prefill() const
{
    if (const auto task = prefill_task.exchange(nullptr, std::memory_order_acq_rel))
        TaskScheduler->Wait(*task);
}

u32 CSoundRender_Emitter::get_bytes_total() const
{
    return owner_data->dwBytesTotal;
}

float CSoundRender_Emitter::get_length_sec() const
{
    return owner_data->fTimeTotal;
}
