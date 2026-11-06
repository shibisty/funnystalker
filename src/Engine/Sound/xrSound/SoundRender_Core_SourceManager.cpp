#include "stdafx.h"

#include "SoundRender_Core.h"
#include "SoundRender_Source.h"
#include "SoundRender_Scene.h"
#include "Core/xrCore/resources/Resources.h" // net930
#include <chrono>
#include <thread>

XRSOUND_API int psSoundAsyncLoad = 1; // net930: snd_async_load
XRSOUND_API int psSoundAsyncLate = 300; // net930: snd_async_late, мс - разовый звук, опоздавший больше, не звучит

static u64 async_now_ms()
{
    using namespace std::chrono;
    return u64(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

CSoundRender_Source* CSoundRender_Core::i_create_source(pcstr name)
{
    // Search
    string256 id;
    xr_strcpy(id, name);
    xr_strlwr(id);
    if (strext(id))
        * strext(id) = 0;

    for (;;) // net930: заготовка ещё грузится на фоне - дождаться (фон не зависит от этого потока)
    {
        {
            ScopeLock scope(&s_sources_lock);
            const auto it = s_sources.find(id);
            if (it == s_sources.end())
                break;
            if (!s_pending_sources.count(it->second))
                return it->second;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // Load a _new one
    CSoundRender_Source source;
    if (source.load(id))
    {
        ScopeLock scope(&s_sources_lock);
        CSoundRender_Source* S = xr_new<CSoundRender_Source>(std::move(source));
        s_sources.emplace(id, S);
        return S;
    }

    return nullptr;
}

CSoundRender_Source* CSoundRender_Core::i_create_source_async(pcstr name)
{
    if (!psSoundAsyncLoad || !xray::resources::on_main_thread() || xray::resources::loading())
        return i_create_source(name);
    string256 id;
    xr_strcpy(id, name);
    xr_strlwr(id);
    if (strext(id))
        *strext(id) = 0;
    {
        ScopeLock scope(&s_sources_lock);
        const auto it = s_sources.find(id);
        if (it != s_sources.end())
            return it->second; // готовая или уже грузящаяся заготовка
    }
    // нет файла (или он только на уровне) - по-старому, синхронно: ответ «нет звука» нужен сразу
    string_path fn;
    if (!sound_file_exist(fn, id))
        return i_create_source(name);

    CSoundRender_Source* S = xr_new<CSoundRender_Source>();
    {
        ScopeLock scope(&s_sources_lock);
        s_sources.emplace(id, S);
        s_pending_sources.insert(S);
    }
    s_async_jobs.fetch_add(1, std::memory_order_acq_rel);
    xray::resources::run_background([this, S, sid = xr_string(id)] {
        CSoundRender_Source loaded;
        const bool ok = loaded.load(sid.c_str());
        {
            ScopeLock scope(&s_sources_lock);
            if (ok)
            {
                *S = std::move(loaded);
                s_pending_sources.erase(S);
            }
            // не прочёлся - остаётся «грузящейся» навсегда: play молчит, синхронный поиск ждал бы вечно -
            // поэтому убрать из словаря (следующий create попробует заново, синхронно)
            else
            {
                for (auto it = s_sources.begin(); it != s_sources.end(); ++it)
                    if (it->second == S)
                    {
                        s_sources.erase(it);
                        break;
                    }
                // S не удаляем: на него могут ссылаться CSound; play по нему молчит (он в s_pending_sources)
            }
        }
        s_async_jobs.fetch_sub(1, std::memory_order_acq_rel);
    });
    return S;
}

bool CSoundRender_Core::source_ready(const CSound_source* src)
{
    if (!src)
        return false;
    ScopeLock scope(&s_sources_lock);
    return !s_pending_sources.count(const_cast<CSoundRender_Source*>(static_cast<const CSoundRender_Source*>(src)));
}

void CSoundRender_Core::async_refresh(CSound& S)
{
    if (S.dwBytesTotal || !S.handle || !S.fn_attached[0].empty())
        return;
    S.dwBytesTotal = S.handle->bytes_total();
    S.fTimeTotal = S.handle->length_sec();
    if (S.g_type == int(sg_SourceType))
        S.g_type = S.handle->game_type();
}

void CSoundRender_Core::async_play_pending(PendingPlay&& p)
{
    p.when_ms = async_now_ms();
    // повторный play той же звучки до готовности - вместо прежнего (кроме «выстрелил и забыл»)
    if (p.kind != PendingKind::no_feedback)
        for (auto& q : s_pending_plays)
            if (q.kind != PendingKind::no_feedback && q.sound._get() == p.sound._get())
            {
                q = std::move(p);
                return;
            }
    if (s_pending_plays.size() < 256)
        s_pending_plays.emplace_back(std::move(p));
}

void CSoundRender_Core::async_pump()
{
    if (s_pending_plays.empty())
        return;
    const u64 now = async_now_ms();
    for (size_t i = 0; i < s_pending_plays.size();)
    {
        PendingPlay& p = s_pending_plays[i];
        CSound* cs = p.sound._get();
        const bool looped = (p.flags & sm_Looped) != 0;
        const bool late = now - p.when_ms > u64(psSoundAsyncLate);
        // забыт игрой (держим только мы) - не играть; разовый опоздал - не играть
        if (!cs || cs->ref_count.load() <= 1 || (late && !looped))
        {
            if (cs && late && !looped)
                ++sound_census().async_late;
            s_pending_plays[i] = std::move(s_pending_plays.back());
            s_pending_plays.pop_back();
            continue;
        }
        if (!source_ready(cs->handle))
        {
            if (now - p.when_ms > 10000) // не дочитался за 10 с - бросить
            {
                s_pending_plays[i] = std::move(s_pending_plays.back());
                s_pending_plays.pop_back();
                continue;
            }
            ++i;
            continue;
        }
        PendingPlay q = std::move(p);
        s_pending_plays[i] = std::move(s_pending_plays.back());
        s_pending_plays.pop_back();
        ++sound_census().async_played;
        // объект не храним (мог исчезнуть за это время) - звук идёт без владельца, с запомненной позицией
        switch (q.kind)
        {
        case PendingKind::play:
            // net940: play без позиции (у объекта; объект не храним) - только 2D: у 3D позиции нет, событие ИИ
            // с неинициализированной позицией роняет IGame_Level::SoundEvent_Register (_valid(snd_position))
            if (!q.sound._feedback() && (q.flags & sm_2D))
                q.scene->play(q.sound, nullptr, q.flags, q.delay);
            else if (!(q.flags & sm_2D))
                ++sound_census().async_late;
            break;
        case PendingKind::at_pos:
            if (!q.sound._feedback())
                q.scene->play_at_pos(q.sound, nullptr, q.pos, q.flags, q.delay);
            break;
        case PendingKind::no_feedback:
            if (!q.has_pos && !(q.flags & sm_2D)) // net940: 3D без позиции - как play выше
            {
                ++sound_census().async_late;
                break;
            }
            q.scene->play_no_feedback(q.sound, nullptr, q.flags, q.delay, q.has_pos ? &q.pos : nullptr,
                q.has_vol ? &q.vol : nullptr, q.has_freq ? &q.freq : nullptr, nullptr);
            break;
        }
    }
}

void CSoundRender_Core::async_wait_all(bool leak_pending)
{
    while (s_async_jobs.load(std::memory_order_acquire) > 0)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    // net935: при сносе звука (_clear) отпускать CSound нельзя - ~CSound зовёт GEnv.Sound->destroy у сносимого ядра
    // (прогоны 18.10 03:22-04:29: 0xC0000005 в resptr_base<CSound>::_dec при выходе) - ссылки бросаем
    if (leak_pending)
        for (auto& p : s_pending_plays)
            p.sound._clear();
    s_pending_plays.clear();
}

void CSoundRender_Core::async_drop_scene(ISoundScene* scene)
{
    for (size_t i = 0; i < s_pending_plays.size();)
    {
        if (s_pending_plays[i].scene == scene)
        {
            s_pending_plays[i] = std::move(s_pending_plays.back());
            s_pending_plays.pop_back();
        }
        else
            ++i;
    }
}

void CSoundRender_Core::i_destroy_source(CSoundRender_Source* S)
{
    // No actual destroy at all
}
