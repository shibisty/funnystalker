#pragma once
// net771 (E6, doc/architecture_plan.md): аннотации Clang Thread Safety Analysis.
//
// Данные под замком помечаются, и забытый замок ловит компилятор (clang, -Wthread-safety - Linux-сборка, clang-cl):
//
//     Lock m_lock{"sound scene"};
//     xr_vector<Emitter*> m_emitters XR_GUARDED_BY(m_lock);
//     void add_locked(Emitter* e) XR_REQUIRES(m_lock);
//
// MSVC атрибуты не понимает - там макросы пустые и ничего не стоят.
#if defined(__clang__) && !defined(SWIG)
#   define XR_THREAD_ANNOTATION(x) __attribute__((x))
#else
#   define XR_THREAD_ANNOTATION(x)
#endif

#define XR_CAPABILITY(x) XR_THREAD_ANNOTATION(capability(x))
#define XR_SCOPED_CAPABILITY XR_THREAD_ANNOTATION(scoped_lockable)
#define XR_GUARDED_BY(x) XR_THREAD_ANNOTATION(guarded_by(x))
#define XR_PT_GUARDED_BY(x) XR_THREAD_ANNOTATION(pt_guarded_by(x))
#define XR_ACQUIRED_BEFORE(...) XR_THREAD_ANNOTATION(acquired_before(__VA_ARGS__))
#define XR_ACQUIRED_AFTER(...) XR_THREAD_ANNOTATION(acquired_after(__VA_ARGS__))
#define XR_REQUIRES(...) XR_THREAD_ANNOTATION(requires_capability(__VA_ARGS__))
#define XR_REQUIRES_SHARED(...) XR_THREAD_ANNOTATION(requires_shared_capability(__VA_ARGS__))
#define XR_ACQUIRE(...) XR_THREAD_ANNOTATION(acquire_capability(__VA_ARGS__))
#define XR_RELEASE(...) XR_THREAD_ANNOTATION(release_capability(__VA_ARGS__))
#define XR_TRY_ACQUIRE(...) XR_THREAD_ANNOTATION(try_acquire_capability(__VA_ARGS__))
#define XR_EXCLUDES(...) XR_THREAD_ANNOTATION(locks_excluded(__VA_ARGS__))
#define XR_RETURN_CAPABILITY(x) XR_THREAD_ANNOTATION(lock_returned(x))
#define XR_NO_THREAD_SAFETY_ANALYSIS XR_THREAD_ANNOTATION(no_thread_safety_analysis)
