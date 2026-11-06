// net194 (R6): прогрев голосов сталкеров - см. stalker_voice_warmup.h
#include "StdAfx.h"

#include "stalker_voice_warmup.h"
#include "ai/sound/sound_player.h" // net227

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace stalker_voice_warmup
{
namespace
{
std::mutex s_mutex;
std::condition_variable s_cv;
std::deque<std::function<void()>> s_queue;
bool s_started{false};

std::atomic<bool> s_cancel{false};
// net161: поставлено / завершено / вышло по стоп-крану.
std::atomic<u32> s_queued{0};
std::atomic<u32> s_finished{0};
std::atomic<u32> s_cancelled{0};

void worker()
{
    for (;;)
    {
        std::function<void()> next;
        {
            std::unique_lock<std::mutex> lock(s_mutex);
            s_cv.wait(lock, [] { return !s_queue.empty(); });
            next = std::move(s_queue.front());
            s_queue.pop_front();
        }
        next();
    }
}
} // namespace

void enqueue(std::function<void()> job)
{
    s_queued.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_queue.emplace_back(std::move(job));
        if (!s_started)
        {
            s_started = true;
            Threading::SpawnThread(Threading::ThreadRole::loader, "voice-warmup", [] { worker(); }); // net758: было безымянное std::thread
        }
    }
    s_cv.notify_one();
}

bool cancel_requested()
{
    if (!s_cancel.load(std::memory_order_acquire))
        return false;
    s_cancelled.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void finished() { s_finished.fetch_add(1, std::memory_order_relaxed); }

void on_level_create()
{
    s_cancel.store(false, std::memory_order_release);
    CSoundPlayer::CSoundCollection::prefetch_reset(); // net227
}

void on_level_destroy()
{
    s_cancel.store(true, std::memory_order_release);
    const bool drained = sound_prefetch_drain(10.f);
    Msg("%s net161 voice warm-up at level destroy: queued=%u finished=%u cancelled=%u drained=%d",
        drained ? "~" : "!", s_queued.load(), s_finished.load(), s_cancelled.load(), drained ? 1 : 0);
}
} // namespace stalker_voice_warmup
