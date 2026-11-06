#include "stdafx.h"
#include "Resources.h"

#include "Core/xrCore/frame_census.h"
#include "Core/xrCore/Threading/Jobs.hpp" // net913: стадия кадра в строке подгрузки
#include "Core/xrCore/Threading/Lock.hpp"
#include "Core/xrCore/Threading/ScopeLock.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <list>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <map>
#include <string>
#include <thread>
#include <vector>

// net911 (RS1, doc/resources_plan.md): реестр ресурсов и учёт загрузок - см. Resources.h
namespace xray::resources
{
namespace
{
struct Record
{
    std::uint32_t loads{}, fails{}, in_frame{}, releases{}, worker{};
    std::uint64_t bytes{}; // последний итог владельца
    std::uint64_t read{}; // прочитано с диска (open), всего
    std::uint64_t ns{}, in_frame_ns{}, worst_ns{};
};

struct Registry
{
    Lock lock{"resources", LockRank::resources};
    std::map<std::string, Record> records[size_t(Kind::count)];
    std::atomic<int> loading{1}; // net912: 1 - старт движка до первого кадра (startup_done)
    std::atomic<bool> started{false};
    std::thread::id main_thread{}; // net913: поток кадра (startup_done); загрузки на других - фоновые, не «в кадре»
    std::atomic<std::uint32_t> logged{0}; // строк «подгрузка в кадре» с конца последней загрузки
};

Registry& reg()
{
    static Registry r;
    return r;
}

std::uint64_t clock_ns() noexcept
{
    return std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

std::string key_of(const char* name)
{
    std::string k = name ? name : "";
    for (char& c : k)
    {
        if (c == '/')
            c = '\\';
        else if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    }
    // net918: ключ - без расширения (владельцы зовут то с ним, то без: модель "x" и "x.ogf")
    const size_t dot = k.find_last_of('.');
    const size_t slash = k.find_last_of('\\');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
        k.resize(dot);
    return k;
}

// net918 (RS2): кэш файлов - фоновый поток читает заказанное в память, open() отдаёт из неё
class OwnedReader final : public IReader
{
    std::vector<std::uint8_t> m_buf;

public:
    explicit OwnedReader(std::vector<std::uint8_t>&& buf) : m_buf(std::move(buf))
    {
        data = reinterpret_cast<char*>(m_buf.data());
        Size = m_buf.size();
        Pos = 0;
        iterpos = 0;
    }
};

struct FileCache
{
    struct Job
    {
        Kind kind{};
        std::string name, ext, key;
        std::function<void()> fn; // net919: произвольная фоновая задача (run_background)
    };
    struct Entry
    {
        std::vector<std::uint8_t> buf;
        std::list<std::string>::iterator age;
    };
    static constexpr std::uint64_t kBudget = 256ull * 1024 * 1024;

    std::mutex m;
    std::condition_variable cv;
    std::deque<Job> queue;
    std::unordered_set<std::string> requested; // вид + ключ
    std::unordered_map<std::string, Entry> files; // вид + ключ
    std::list<std::string> ages; // старые - в начале
    std::uint64_t bytes{};
    std::uint32_t epoch{}; // prefetch_reset - задачи прошлого уровня не кладут результат
    std::thread worker;
    bool stop{};
    std::atomic<std::uint64_t> hits{0}, misses{0}, read_bytes{0}, read_ns{0}, done{0};

    ~FileCache()
    {
        {
            std::lock_guard l(m);
            stop = true;
            queue.clear();
        }
        cv.notify_all();
        // не join: статический объект DLL разрушается под замком загрузчика (DLL_PROCESS_DETACH) - ожидание выхода
        // потока там зависает; поток простаивает (очередь пуста) и сам выйдет по stop
        if (worker.joinable())
            worker.detach();
    }

    void start()
    {
        if (!worker.joinable())
            worker = std::thread([this] { run(); });
    }

    void run()
    {
        for (;;)
        {
            Job job;
            std::uint32_t ep;
            {
                std::unique_lock l(m);
                cv.wait(l, [this] { return stop || !queue.empty(); });
                if (stop)
                    return;
                job = std::move(queue.front());
                queue.pop_front();
                ep = epoch;
            }
            if (job.fn) // net919
            {
                job.fn();
                continue;
            }
            const std::uint64_t t0 = clock_ns();
            string_path path;
            std::vector<std::uint8_t> buf;
            if (resolve(job.kind, job.name.c_str(), job.ext.c_str(), path))
            {
                if (IReader* r = FS.r_open(path))
                {
                    buf.resize(size_t(r->length()));
                    if (!buf.empty())
                        std::memcpy(buf.data(), r->pointer(), buf.size());
                    FS.r_close(r);
                }
            }
            read_ns.fetch_add(clock_ns() - t0, std::memory_order_relaxed);
            done.fetch_add(1, std::memory_order_relaxed);
            if (buf.empty())
                continue;
            read_bytes.fetch_add(buf.size(), std::memory_order_relaxed);
            std::lock_guard l(m);
            if (ep != epoch || files.count(job.key))
                continue;
            bytes += buf.size();
            ages.push_back(job.key);
            files.emplace(job.key, Entry{std::move(buf), std::prev(ages.end())});
            while (bytes > kBudget && !ages.empty())
            {
                const auto it = files.find(ages.front());
                if (it != files.end())
                {
                    bytes -= it->second.buf.size();
                    files.erase(it);
                }
                ages.pop_front();
            }
        }
    }

    // взять из кэша (и забыть: владелец разберёт и закэширует объект у себя)
    bool take(const std::string& key, std::vector<std::uint8_t>& out)
    {
        std::lock_guard l(m);
        const auto it = files.find(key);
        if (it == files.end())
            return false;
        out = std::move(it->second.buf);
        bytes -= out.size();
        ages.erase(it->second.age);
        files.erase(it);
        return true;
    }
};

FileCache& cache()
{
    // намеренно не разрушается: поток-загрузчик живёт до конца процесса (разрушение статики DLL - под замком
    // загрузчика, ждать поток там нельзя, а отпущенный поток не должен трогать разрушенный объект)
    static FileCache* c = new FileCache;
    return *c;
}

thread_local bool t_cache_hit = false; // net918: файл загрузки этого потока взят из кэша (для строки подгрузки)

std::string cache_key(Kind kind, const char* name) { return std::string(1, char('0' + int(kind))) + key_of(name); }

size_t idx(Kind kind) noexcept { return std::min(size_t(kind), size_t(Kind::other)); }

constexpr const char* kLoadsName[] = {"texture_loads", "model_loads", "sound_loads", "other_loads"};
constexpr const char* kLoadTimeName[] = {"texture_load", "model_load", "sound_load", "other_load"};
constexpr unsigned kInFrameLogMax = 64;
} // namespace

const char* kind_name(Kind kind) noexcept
{
    switch (kind)
    {
    case Kind::texture: return "texture";
    case Kind::model: return "model";
    case Kind::sound: return "sound";
    default: return "other";
    }
}

bool resolve(Kind kind, const char* name, const char* ext, string_path& out)
{
    if (!name || !name[0])
        return false;
    switch (kind)
    {
    case Kind::texture:
        for (const char* folder : {"$level$", "$game_saves$", "$game_textures$"})
            if (FS.exist(out, folder, name, ext))
                return true;
        return false;
    case Kind::model:
        for (const char* folder : {"$level$", "$game_meshes$"})
            if (FS.exist(out, folder, name, ext))
                return true;
        return false;
    case Kind::sound:
        for (const char* folder : {"$level$", "$game_sounds$"})
            if (FS.exist(out, folder, name, ext))
                return true;
        return false;
    default: return !!FS.exist(out, "$game_data$", name, ext);
    }
}

IReader* open(Kind kind, const char* name, const char* path)
{
    if (!path || !path[0])
        return nullptr;
    // net918 (RS2): заказанное заранее - из памяти
    {
        std::vector<std::uint8_t> buf;
        if (cache().take(cache_key(kind, name ? name : path), buf))
        {
            cache().hits.fetch_add(1, std::memory_order_relaxed);
            t_cache_hit = true;
            if (frame_census::enabled())
                frame_census::add_count("res", "cache_hits", 1);
            return xr_new<OwnedReader>(std::move(buf));
        }
        cache().misses.fetch_add(1, std::memory_order_relaxed);
    }
    IReader* r = FS.r_open(path);
    if (r)
    {
        Registry& R = reg();
        const std::string k = key_of(name ? name : path);
        ScopeLock scope(&R.lock);
        R.records[idx(kind)][k].read += std::uint64_t(r->length());
    }
    return r;
}

void close(IReader*& reader)
{
    if (reader)
        FS.r_close(reader);
    reader = nullptr;
}

LoadScope::LoadScope(Kind kind, const char* name) noexcept : m_start(clock_ns()), m_kind(kind)
{
    t_cache_hit = false;
    if (name)
        xr_strcpy(m_name, name);
}

LoadScope::~LoadScope()
{
    const std::uint64_t ns = clock_ns() - m_start;
    Registry& R = reg();
    // net913: «в кадре» - только на потоке кадра вне загрузки; прогрев голосов и прочие фоновые - отдельно
    const bool on_main = !R.started.load(std::memory_order_acquire) || std::this_thread::get_id() == R.main_thread;
    const bool in_frame = on_main && R.loading.load(std::memory_order_relaxed) <= 0;
    {
        const std::string k = key_of(m_name);
        ScopeLock scope(&R.lock);
        Record& rec = R.records[idx(m_kind)][k];
        ++rec.loads;
        rec.ns += ns;
        rec.worst_ns = std::max(rec.worst_ns, ns);
        if (m_failed)
            ++rec.fails;
        else
            rec.bytes = m_bytes;
        if (in_frame)
        {
            ++rec.in_frame;
            rec.in_frame_ns += ns;
        }
        if (!on_main)
            ++rec.worker;
    }
    if (frame_census::enabled())
    {
        frame_census::add_count("res", kLoadsName[idx(m_kind)], 1);
        frame_census::add_time("res", kLoadTimeName[idx(m_kind)], ns);
        if (in_frame)
            frame_census::add_count("res", "in_frame_loads", 1);
        if (!on_main)
            frame_census::add_count("res", "async_loads", 1);
    }
    if (in_frame && R.logged.fetch_add(1, std::memory_order_relaxed) < kInFrameLogMax)
    {
        const char* stage = xrJobs::CurrentStageName();
        Msg("~ res: in-frame %s load '%s' %.2f ms%s%s (stage %s)", kind_name(m_kind), m_name, double(ns) * 1e-6,
            m_failed ? " (failed)" : "", t_cache_hit ? " (file from cache)" : "", stage ? stage : "-");
    }
}

void prefetch(Kind kind, const char* name, const char* ext)
{
    if (!name || !name[0])
        return;
    FileCache& C = cache();
    FileCache::Job job{kind, name, ext ? ext : "", cache_key(kind, name)};
    {
        std::lock_guard l(C.m);
        if (C.stop || !C.requested.insert(job.key).second)
            return;
        C.queue.push_back(std::move(job));
        C.start();
    }
    C.cv.notify_one();
    if (frame_census::enabled())
        frame_census::add_count("res", "prefetch_requests", 1);
}

void run_background(std::function<void()> job)
{
    if (!job)
        return;
    FileCache& C = cache();
    {
        std::lock_guard l(C.m);
        FileCache::Job j;
        j.fn = std::move(job);
        C.queue.push_back(std::move(j));
        C.start();
    }
    C.cv.notify_one();
}

bool on_main_thread() noexcept
{
    Registry& R = reg();
    return !R.started.load(std::memory_order_acquire) || std::this_thread::get_id() == R.main_thread;
}

void prefetch_reset()
{
    FileCache& C = cache();
    std::lock_guard l(C.m);
    // net919: фоновые задачи (run_background) не выбрасываются - их ждут владельцы (текстуры)
    std::deque<FileCache::Job> keep;
    for (auto& j : C.queue)
        if (j.fn)
            keep.push_back(std::move(j));
    C.queue.swap(keep);
    C.requested.clear();
    C.files.clear();
    C.ages.clear();
    C.bytes = 0;
    ++C.epoch;
}

void released(Kind kind, const char* name) noexcept
{
    Registry& R = reg();
    const std::string k = key_of(name);
    ScopeLock scope(&R.lock);
    auto& map = R.records[idx(kind)];
    const auto it = map.find(k);
    if (it != map.end())
        ++it->second.releases;
}

void loading_begin() noexcept { reg().loading.fetch_add(1, std::memory_order_relaxed); }

void loading_end() noexcept
{
    Registry& R = reg();
    if (R.loading.fetch_sub(1, std::memory_order_relaxed) == 1)
        R.logged.store(0, std::memory_order_relaxed); // новый уровень - свои 64 строки
}

bool loading() noexcept { return reg().loading.load(std::memory_order_relaxed) > 0; }

void startup_done() noexcept
{
    Registry& R = reg();
    if (R.started.load(std::memory_order_relaxed))
        return;
    R.main_thread = std::this_thread::get_id();
    R.started.store(true, std::memory_order_release);
    loading_end();
}

void dump(unsigned top)
{
    Registry& R = reg();
    struct Slow
    {
        Kind kind;
        std::string name;
        std::uint32_t count;
        std::uint64_t ns;
    };
    std::vector<Slow> slow;
    Msg("* res: registry (loading %d)", R.loading.load());
    {
        FileCache& C = cache();
        std::lock_guard l(C.m);
        Msg("* res: file cache %zu files, %.1f MB; queue %zu; prefetched %llu (%.1f MB, %.1f ms on loader), hits %llu, "
            "misses %llu", C.files.size(), double(C.bytes) / (1024.0 * 1024.0), C.queue.size(),
            (unsigned long long)C.done.load(), double(C.read_bytes.load()) / (1024.0 * 1024.0),
            double(C.read_ns.load()) * 1e-6, (unsigned long long)C.hits.load(), (unsigned long long)C.misses.load());
    }
    {
        ScopeLock scope(&R.lock);
        for (size_t k = 0; k < size_t(Kind::count); ++k)
        {
            std::uint32_t loads = 0, fails = 0, in_frame = 0, worker = 0;
            std::uint64_t bytes = 0, read = 0, ns = 0, in_frame_ns = 0;
            for (const auto& [name, rec] : R.records[k])
            {
                loads += rec.loads;
                fails += rec.fails;
                in_frame += rec.in_frame;
                worker += rec.worker;
                bytes += rec.bytes;
                read += rec.read;
                ns += rec.ns;
                in_frame_ns += rec.in_frame_ns;
                if (rec.in_frame)
                    slow.push_back({Kind(k), name, rec.in_frame, rec.in_frame_ns});
            }
            Msg("* res: %-7s %6zu assets, %6u loads (%u failed), %8.1f MB resident, %8.1f MB read, %9.1f ms; "
                "in frame %u loads, %.1f ms; background %u", kind_name(Kind(k)), R.records[k].size(), loads, fails,
                double(bytes) / (1024.0 * 1024.0), double(read) / (1024.0 * 1024.0), double(ns) * 1e-6, in_frame,
                double(in_frame_ns) * 1e-6, worker);
        }
    }
    std::sort(slow.begin(), slow.end(), [](const Slow& a, const Slow& b) { return a.ns > b.ns; });
    if (slow.size() > top)
        slow.resize(top);
    for (const Slow& s : slow)
        Msg("* res:   in frame %-7s '%s' x%u, %.2f ms", kind_name(s.kind), s.name.c_str(), s.count, double(s.ns) * 1e-6);
}
} // namespace xray::resources
