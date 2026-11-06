#pragma once
// net234 (M1.1, doc/physics_plan.md §4.5): наборы движений X-Ray (.omf) в формате
// ozz-animation, без офлайн-шага (решение M0, §8.8). Набор хранится в самом наборе
// движений (motions_value::m_backend); net236: движения переводятся при первом
// проигрывании в пределах бюджета кадра, а не всем набором сразу.
// Выборка ozz отдаёт то же, что Dequantize у X-Ray: локальные поворот и смещение
// кости в момент времени движения. Типы ozz наружу не выходят.
//
// Соответствие времени: у X-Ray движение из count ключей длится count/30 с, ключ k -
// в k/30 с, а между последним ключом и первым - кольцо ((frame + 1) % count). В ozz
// то же кольцо даёт ключ-замыкание: копия ключа 0 в момент count/30.

#include "Engine/xrEngine/animation/xrAnimation.h"
#include "Core/xrCore/Animation/SkeletonMotions.hpp"

#include <memory>

namespace xray::anim
{
// net235 (M1.2): anim_ozz - ключи блендов из ozz вместо Dequantize (0 - X-Ray).
// Ключ командной строки -anim_ozz включает независимо от сохранённого значения.
extern XRANIMATION_API int psAnimOzz;
XRANIMATION_API bool OzzSamplingEnabled();
// net236: anim_ozz_budget - мс перевода движений в ozz на кадр (0 - без предела). Что не
// уложилось, в этом кадре берёт ключи X-Ray; первое движение кадра переводится всегда.
extern XRANIMATION_API int psAnimOzzBudget;
// net330 (M2.1): anim_ozz_blend - смешивание блендов позы на ozz BlendingJob (0 - X-Ray по костям).
// Ключ командной строки -anim_ozz_blend включает независимо. Ключи блендов - как у anim_ozz.
// net331 (M2.3): anim_ozz и anim_ozz_blend по умолчанию 1; ключ -anim_xray выключает оба
// независимо от сохранённых значений.
extern XRANIMATION_API int psAnimOzzBlend;
XRANIMATION_API bool OzzBlendingEnabled();

// net330 (M2.1): смешивание слоёв позы на ozz BlendingJob в порядке костей модели. Слой - бленд:
// локальные ключи костей (действительны там, где маска 1), маска костей (кости, в списках блендов
// которых он есть: часть, поддерево FX) и вес (blendAmount). Слои одного канала смешиваются
// взвешенно с нормировкой, как MixInterlerp у X-Ray (ozz - nlerp, X-Ray - slerp по весам).
class XRANIMATION_API OzzPoseBlend
{
public:
    OzzPoseBlend();
    ~OzzPoseBlend();
    OzzPoseBlend(const OzzPoseBlend&) = delete;
    OzzPoseBlend& operator=(const OzzPoseBlend&) = delete;

    void Begin(u16 bones);
    void AddLayer(u8 channel, const CKey* keys, const u8* mask, float weight);
    // Смешать слои канала: out[кость] - единичный поворот и смещение; false - слоёв канала нет
    bool Run(u8 channel, CKey* out);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

struct OzzBuildParams
{
    bool optimize{true}; // оптимизатор ozz: ключи в пределах допуска выбрасываются
    float tolerance{0.001f}; // допуск, м: ошибка точки на расстоянии distance от сустава
    float distance{0.1f}; // м
};

// Контекст выборки ozz (кэш ключей между кадрами). Свой у каждого потребителя:
// один контекст - один поток и одно движение за раз, иначе кэш бесполезен.
class XRANIMATION_API OzzSampler
{
public:
    OzzSampler();
    ~OzzSampler();
    OzzSampler(const OzzSampler&) = delete;
    OzzSampler& operator=(const OzzSampler&) = delete;

private:
    friend class OzzMotionSet;
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

class XRANIMATION_API OzzMotionSet
{
public:
    struct Stats
    {
        u32 motions{}; // переведено
        u32 failed{}; // не собралось (выборка ozz для них недоступна)
        u32 tracks{};
        u64 bytes{}; // память анимаций ozz
        u64 source_bytes{}; // ключи X-Ray тех же движений
        float convert_ms{};
    };

    // Набор ozz для набора движений: строится при первом запросе и хранится в наборе.
    // Сразу - только скелет и дорожки; движение переводится при первом проигрывании
    // (Ensure, net236). Иерархия - кости запросившей модели (у всех моделей набора
    // имена костей те же; кость, которой в наборе нет, получит BI_NONE в TrackOf).
    static std::shared_ptr<OzzMotionSet> Get(const shared_motions& motions, const vecBones& bones);
    // Без кэша, все движения сразу и со своими параметрами - тесты и замеры.
    static std::shared_ptr<OzzMotionSet> Build(
        const shared_motions& motions, const vecBones& bones, const OzzBuildParams& params);

    // Движение готово к выборке? Если ещё не переводилось - переводит, пока не исчерпан
    // бюджет кадра frame (anim_ozz_budget). false - в этом кадре брать ключи X-Ray.
    bool Ensure(u16 motion, u32 frame);

    ~OzzMotionSet();
    OzzMotionSet(const OzzMotionSet&) = delete;
    OzzMotionSet& operator=(const OzzMotionSet&) = delete;

    [[nodiscard]] u16 TrackCount() const;
    [[nodiscard]] u16 TrackOf(const shared_str& bone_name) const; // BI_NONE - дорожки нет
    [[nodiscard]] const shared_str& TrackName(u16 track) const;
    [[nodiscard]] u32 MotionCount() const;
    [[nodiscard]] bool HasMotion(u16 motion) const; // переведено и собралось
    [[nodiscard]] float MotionLength(u16 motion) const; // с, как CMotion::GetLength
    [[nodiscard]] Stats stats() const; // копия: перевод может идти в другом потоке

    // Все дорожки движения motion в момент time (с, 0..MotionLength): out[дорожка] -
    // локальный поворот (единичный) и смещение кости. out_count >= TrackCount().
    void Sample(OzzSampler& sampler, u16 motion, float time, CKey* out, u16 out_count) const;

private:
    OzzMotionSet();
    static std::shared_ptr<OzzMotionSet> Create(
        const shared_motions& motions, const vecBones& bones, const OzzBuildParams& params);
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
} // namespace xray::anim
