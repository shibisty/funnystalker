#include "stdafx.h"

#include <SDL.h>
#include <atomic> // net507

#if defined(XR_PLATFORM_WINDOWS)
#include <Psapi.h>
#elif defined(XR_PLATFORM_LINUX)
#include <sys/sysinfo.h>
#include <sys/time.h>
#include <sys/resource.h>
#elif defined(XR_PLATFORM_BSD)
#include <sys/time.h>
#include <sys/resource.h>
#elif defined(XR_PLATFORM_HAIKU)
#include <OS.h>
#include <sys/time.h>
#include <sys/resource.h>
#endif

// On other platforms these options are controlled by CMake
#if defined(XR_PLATFORM_WINDOWS)
#   ifdef _DEBUG
#       define USE_PURE_ALLOC
#   else
#       define USE_MIMALLOC
#   endif
#endif

#if defined(USE_MIMALLOC)
    #include "mimalloc.h"

    static_assert(xrMemory::SMALL_SIZE_MAX <= MI_SMALL_SIZE_MAX, "Please, adjust SMALL_SIZE_ALLOC_MAX");

    // net507: разбор порчи кучи - режим выбирается ключом запуска один раз, до первого выделения:
    //   по умолчанию - mimalloc;
    //   -mem_check - mimalloc + проверка освобождения: указатель не из кучи mimalloc (чужой - выделен CRT другого
    //     модуля, или мусор) - строка в лог и стек, освобождение пропускается (иначе mi_free портит чужую страницу);
    //   -sysalloc - куча Windows (_aligned_malloc для всех): с PageHeap (gflags /p /enable python.exe) порча
    //     ловится на самой операции с кучей, со стеком виновника. Медленнее.
    namespace xr_mm
    {
    enum : int { mode_mi = 0, mode_check = 1, mode_sys = 2 };
    inline int mode() noexcept
    {
        static const int m = [] {
    #if defined(XR_PLATFORM_WINDOWS)
            const char* cl = GetCommandLineA();
            if (cl && strstr(cl, "-sysalloc"))
                return int(mode_sys);
            if (cl && strstr(cl, "-mem_check"))
                return int(mode_check);
            // net545: под SDK движок живёт в python.exe - ключи запуска приходят в xrsdk_start, а куча нужна раньше
            // (первое выделение - при загрузке DLL); хост ставит переменную окружения XRAY_MEM=sys|check до загрузки
            char env[16]{};
            if (GetEnvironmentVariableA("XRAY_MEM", env, sizeof(env)) > 0)
            {
                if (0 == _stricmp(env, "sys"))
                    return int(mode_sys);
                if (0 == _stricmp(env, "check"))
                    return int(mode_check);
            }
    #endif
            return int(mode_mi);
        }();
        return m;
    }
    #if defined(XR_PLATFORM_WINDOWS)
    constexpr size_t sys_align = 16;
    inline void* sys_alloc(size_t size, size_t alignment = sys_align) noexcept
    {
        return _aligned_malloc(size ? size : 1, alignment > sys_align ? alignment : sys_align);
    }
    inline void* sys_realloc(void* p, size_t size, size_t alignment = sys_align) noexcept
    {
        return _aligned_realloc(p, size ? size : 1, alignment > sys_align ? alignment : sys_align);
    }
    inline void sys_free(void* p) noexcept { _aligned_free(p); }
    #else
    inline void* sys_alloc(size_t size, size_t alignment = 16) noexcept { return mi_malloc_aligned(size, alignment); }
    inline void* sys_realloc(void* p, size_t size, size_t alignment = 16) noexcept { return mi_realloc_aligned(p, size, alignment); }
    inline void sys_free(void* p) noexcept { mi_free(p); }
    #endif
    void report_foreign(void* p, const char* what) noexcept;
    // true - освобождать (mimalloc); false - чужой указатель, пропустить (уже в логе)
    inline bool check(void* p, const char* what) noexcept
    {
        if (!p || mode() != mode_check || mi_is_in_heap_region(p))
            return true;
        report_foreign(p, what);
        return false;
    }
    } // namespace xr_mm

    #define xr_internal_malloc(size) (xr_mm::mode() == xr_mm::mode_sys ? xr_mm::sys_alloc(size) : mi_malloc(size))
    #define xr_internal_malloc_aligned(size, alignment) \
        (xr_mm::mode() == xr_mm::mode_sys ? xr_mm::sys_alloc(size, alignment) : mi_malloc_aligned(size, alignment))
    #define xr_internal_malloc_nothrow(size) xr_internal_malloc(size)
    #define xr_internal_malloc_nothrow_aligned(size, alignment) xr_internal_malloc_aligned(size, alignment)
    #define xr_internal_small_alloc(size) (xr_mm::mode() == xr_mm::mode_sys ? xr_mm::sys_alloc(size) : mi_malloc_small(size))
    #define xr_internal_small_free(ptr) xr_internal_free(ptr)

    #define xr_internal_realloc(ptr, size) \
        (xr_mm::mode() == xr_mm::mode_sys ? xr_mm::sys_realloc(ptr, size) : \
            (xr_mm::check(ptr, "realloc") ? mi_realloc(ptr, size) : nullptr))
    #define xr_internal_realloc_aligned(ptr, size, alignment) \
        (xr_mm::mode() == xr_mm::mode_sys ? xr_mm::sys_realloc(ptr, size, alignment) : \
            (xr_mm::check(ptr, "realloc") ? mi_realloc_aligned(ptr, size, alignment) : nullptr))

    #define xr_internal_free(ptr) \
        do { if (xr_mm::mode() == xr_mm::mode_sys) xr_mm::sys_free(ptr); \
             else if (xr_mm::check(ptr, "free")) mi_free(ptr); } while (0)
    #define xr_internal_free_size(ptr, size) xr_internal_free(ptr)
    #define xr_internal_free_aligned(ptr, alignment) xr_internal_free(ptr)
    #define xr_internal_free_size_aligned(ptr, size, alignment) xr_internal_free(ptr)
#elif defined(USE_XR_ALIGNED_MALLOC)
    #include "Memory/xrMemory_align.h"

    #define xr_internal_malloc(size) malloc(size)
    #define xr_internal_malloc_aligned(size, alignment) xr_aligned_malloc(size, alignment)
    #define xr_internal_malloc_nothrow(size) xr_malloc(size)
    #define xr_internal_malloc_nothrow_aligned(size, alignment) mi_malloc_aligned(size, alignment)
    #define xr_internal_small_alloc(size) xr_aligned_malloc(size)
    #define xr_internal_small_free(ptr) xr_aligned_free(ptr)

    #define xr_internal_realloc(ptr, size) xr_aligned_realloc(ptr, size)
    #define xr_internal_realloc_aligned(ptr, size, alignment) xr_aligned_realloc(ptr, size, alignment)

    #define xr_internal_free(ptr) xr_aligned_free(ptr)
    #define xr_internal_free_size(ptr, size) xr_aligned_free(ptr)
    #define xr_internal_free_aligned(ptr, alignment) xr_aligned_free(ptr)
    #define xr_internal_free_size_aligned(ptr, size, alignment) xr_aligned_free(ptr)
#elif defined(USE_PURE_ALLOC)
    // Additional bytes of memory to hide memory problems on Release
    // But for Debug we don't need this if we want to find these problems
    #ifdef NDEBUG
        constexpr size_t xr_reserved_tail = 8;
    #else
        constexpr size_t xr_reserved_tail = 0;
    #endif

    #define xr_internal_malloc(size) malloc(size + xr_reserved_tail)
    #define xr_internal_malloc_aligned(size, alignment) malloc(size + xr_reserved_tail)
    #define xr_internal_malloc_nothrow(size) malloc(size + xr_reserved_tail)
    #define xr_internal_malloc_nothrow_aligned(size, alignment) malloc(size + xr_reserved_tail)
    #define xr_internal_small_alloc(size) malloc(size + xr_reserved_tail)
    #define xr_internal_small_free(ptr) free(ptr)

    #define xr_internal_realloc(ptr, size) realloc(ptr, size + xr_reserved_tail)
    #define xr_internal_realloc_aligned(ptr, size, alignment) realloc(ptr, size + xr_reserved_tail)

    #define xr_internal_free(ptr) free(ptr)
    #define xr_internal_free_size(ptr, size) free(ptr)
    #define xr_internal_free_aligned(ptr, alignment) free(ptr)
    #define xr_internal_free_size_aligned(ptr, size, alignment) free(ptr)
#else
    #error Please, define explicitly which allocator you want to use
#endif

xrMemory Memory;

#ifdef USE_MIMALLOC
// net507: чужой указатель в free/realloc (-mem_check): первые 16 - со стеком, дальше - счётчик раз в 256
// net545: какой распределитель в работе - в лог при старте (под SDK ключи командной строки процесса не те)
XRCORE_API const char* xr_memory_mode_name() noexcept
{
    switch (xr_mm::mode())
    {
    case xr_mm::mode_sys: return "windows heap (-sysalloc / XRAY_MEM=sys)";
    case xr_mm::mode_check: return "mimalloc + free check (-mem_check / XRAY_MEM=check)";
    default: return "mimalloc";
    }
}

void xr_mm::report_foreign(void* p, const char* what) noexcept
{
    static std::atomic<u32> s_count{0};
    const u32 n = ++s_count;
    if (n <= 16)
    {
        Msg("! mem_check: %s of pointer %p not owned by mimalloc (#%u) - skipped, stack:", what, p, n);
        xrDebug::LogStackTrace("! mem_check stack");
    }
    else if ((n & 255) == 0)
        Msg("! mem_check: %u foreign frees so far", n);
}
#endif
// Also used in src\xrCore\xrDebug.cpp to prevent use of g_pStringContainer before it initialized
bool shared_str_initialized = false;

void xrMemory::_initialize()
{
    ZoneScoped;
    g_pStringContainer = xr_new<str_container>();
    shared_str_initialized = true;
    g_pSharedMemoryContainer = xr_new<smem_container>();
}

void xrMemory::_destroy()
{
    ZoneScoped;
    xr_delete(g_pSharedMemoryContainer);
    xr_delete(g_pStringContainer);
}

XRCORE_API void vminfo(size_t* _free, size_t* reserved, size_t* committed)
{
#if defined(XR_PLATFORM_WINDOWS)
    MEMORY_BASIC_INFORMATION memory_info;
    memory_info.BaseAddress = nullptr;
    *_free = *reserved = *committed = 0;
    while (VirtualQuery(memory_info.BaseAddress, &memory_info, sizeof(memory_info))) //-V575
    {
        switch (memory_info.State)
        {
        case MEM_FREE: *_free += memory_info.RegionSize; break;
        case MEM_RESERVE: *reserved += memory_info.RegionSize; break;
        case MEM_COMMIT: *committed += memory_info.RegionSize; break;
        }
        memory_info.BaseAddress = (char*)memory_info.BaseAddress + memory_info.RegionSize;
    }
#elif defined(XR_PLATFORM_LINUX)
    struct sysinfo si;
    sysinfo(&si);
    *_free = si.freeram * si.mem_unit;
    *reserved = si.bufferram * si.mem_unit;
    *committed = (si.totalram - si.freeram + si.totalswap - si.freeswap) * si.mem_unit;
#elif defined(XR_PLATFORM_HAIKU)
    *_free = *reserved = *committed = 0;
    system_info info;
    if (get_system_info(&info) == B_OK)
    {
        *_free = B_PAGE_SIZE * (uint64)(info.max_pages - info.used_pages);
        *reserved = B_PAGE_SIZE * (uint64)info.cached_pages;
        *committed = B_PAGE_SIZE * (uint64)info.used_pages;
    }
#endif
}

XRCORE_API void log_vminfo()
{
    size_t w_free, w_reserved, w_committed;
    vminfo(&w_free, &w_reserved, &w_committed);
    Msg("* [ %s ]: free[%zu K], reserved[%zu K], committed[%zu K]", SDL_GetPlatform(), w_free / 1024, w_reserved / 1024, w_committed / 1024);
}

size_t xrMemory::mem_usage()
{
#if defined(XR_PLATFORM_WINDOWS)
    PROCESS_MEMORY_COUNTERS pmc = {};
    if (HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, GetCurrentProcessId()))
    {
        GetProcessMemoryInfo(h, &pmc, sizeof(pmc));
        CloseHandle(h);
    }
    return pmc.PagefileUsage;
#elif defined(XR_PLATFORM_LINUX) || defined(XR_PLATFORM_BSD) || defined(XR_PLATFORM_APPLE)
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return (size_t)ru.ru_maxrss;
#elif defined(XR_PLATFORM_HAIKU)
    system_info info;
    get_system_info(&info);
    return B_PAGE_SIZE * (uint64)info.used_pages;
#else
    return 0;
#endif
}

void xrMemory::mem_compact()
{
#if defined(XR_PLATFORM_WINDOWS)
    RegFlushKey(HKEY_CLASSES_ROOT);
    RegFlushKey(HKEY_CURRENT_USER);
#endif

    /*
    Следующая команда, в целом, не нужна.
    Современные аллокаторы достаточно грамотно и когда нужно возвращают память операционной системе.
    Эта строчка нужна, скорее всего, в определённых ситуациях, вроде использования файлов отображаемых в память,
    которые требуют большие свободные области памяти.
    */
    //HeapCompact(GetProcessHeap(), 0);
    if (g_pStringContainer)
        g_pStringContainer->clean();
    if (g_pSharedMemoryContainer)
        g_pSharedMemoryContainer->clean();

#if defined(XR_PLATFORM_WINDOWS)
    if (strstr(Core.Params, "-swap_on_compact"))
        SetProcessWorkingSetSize(GetCurrentProcess(), size_t(-1), size_t(-1));
#endif
}

void* xrMemory::mem_alloc(size_t size)
{
    const auto result = xr_internal_malloc(size);
    //TracyAlloc(result, size);
    return result;
}

void* xrMemory::mem_alloc(size_t size, size_t alignment)
{
    const auto result = xr_internal_malloc_aligned(size, alignment);
    //TracyAlloc(result, size);
    return result;
}

void* xrMemory::mem_alloc(size_t size, const std::nothrow_t&) noexcept
{
    const auto result = xr_internal_malloc_nothrow(size);
    //TracyAlloc(result, size);
    return result;
}

void* xrMemory::mem_alloc(size_t size, size_t alignment, const std::nothrow_t&) noexcept
{
    const auto result = xr_internal_malloc_nothrow_aligned(size, alignment);
    //TracyAlloc(result, size);
    return result;
}

void* xrMemory::small_alloc(size_t size) noexcept
{
    const auto result = xr_internal_small_alloc(size);
    //TracyAllocN(result, size, "small alloc");
    return result;
}

void xrMemory::small_free(void* ptr) noexcept
{
    //TracyFree(ptr);
    xr_internal_small_free(ptr);
}

void* xrMemory::mem_realloc(void* ptr, size_t size)
{
    //TracyFree(ptr);
    const auto result = xr_internal_realloc(ptr, size);
    //TracyAllocN(result, size, "realloc");
    return result;
}

void* xrMemory::mem_realloc(void* ptr, size_t size, size_t alignment)
{
    //TracyFree(ptr);
    const auto result = xr_internal_realloc_aligned(ptr, size, alignment);
    //TracyAllocN(result, size, "realloc");
    return result;
}

void xrMemory::mem_free(void* ptr)
{
    //TracyFree(ptr);
    xr_internal_free(ptr);
}

void xrMemory::mem_free(void* ptr, size_t alignment)
{
    //TracyFree(ptr);
    xr_internal_free_aligned(ptr, alignment);
}

// xr_strdup
XRCORE_API pstr xr_strdup(pcstr string)
{
#ifdef USE_MIMALLOC
    if (xr_mm::mode() != xr_mm::mode_sys) // net507: в -sysalloc - своей кучей, как остальное
        return mi_strdup(string);
    VERIFY(string);
    const size_t len = xr_strlen(string) + 1;
    auto memory = static_cast<char*>(xr_malloc(len));
    CopyMemory(memory, string, len);
    return memory;
#else
    VERIFY(string);
    size_t len = xr_strlen(string) + 1;
    auto memory = static_cast<char*>(xr_malloc(len));
    CopyMemory(memory, string, len);
    return memory;
#endif
}

[[nodiscard]] void* operator new(size_t size)
{
    return Memory.mem_alloc(size);
}

[[nodiscard]] void* operator new[](size_t size)
{
    return Memory.mem_alloc(size);
}

[[nodiscard]] void* operator new(size_t size, const std::nothrow_t&) noexcept
{
    return Memory.mem_alloc(size);
}

[[nodiscard]] void* operator new[](size_t size, const std::nothrow_t&) noexcept
{
    return Memory.mem_alloc(size);
}

[[nodiscard]] void* operator new(size_t size, std::align_val_t alignment)
{
    return Memory.mem_alloc(size, static_cast<size_t>(alignment));
}

[[nodiscard]] void* operator new[](size_t size, std::align_val_t alignment)
{
    return Memory.mem_alloc(size, static_cast<size_t>(alignment));
}

[[nodiscard]] void* operator new(size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return Memory.mem_alloc(size, static_cast<size_t>(alignment));
}

[[nodiscard]] void* operator new[](size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    return Memory.mem_alloc(size, static_cast<size_t>(alignment));
}

void operator delete(void* ptr) noexcept
{
    Memory.mem_free(ptr);
}

void operator delete[](void* ptr) noexcept
{
    Memory.mem_free(ptr);
}

void operator delete(void* ptr, std::align_val_t alignment) noexcept
{
    Memory.mem_free(ptr, static_cast<size_t>(alignment));
}

void operator delete[](void* ptr, std::align_val_t alignment) noexcept
{
    Memory.mem_free(ptr, static_cast<size_t>(alignment));
}

void operator delete(void* ptr, size_t) noexcept
{
    Memory.mem_free(ptr);
}

void operator delete[](void* ptr, size_t) noexcept
{
    Memory.mem_free(ptr);
}

void operator delete(void* ptr, size_t, std::align_val_t alignment) noexcept
{
    Memory.mem_free(ptr, static_cast<size_t>(alignment));
}

void operator delete[](void* ptr, size_t, std::align_val_t alignment) noexcept
{
    Memory.mem_free(ptr, static_cast<size_t>(alignment));
}

XRCORE_API void* xr_malloc(size_t size)
{
    return Memory.mem_alloc(size);
}

XRCORE_API void* xr_realloc(void* ptr, size_t size)
{
    return Memory.mem_realloc(ptr, size);
}
