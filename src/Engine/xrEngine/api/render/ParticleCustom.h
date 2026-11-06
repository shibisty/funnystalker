#ifndef ParticleCustom_included
#define ParticleCustom_included
#pragma once

// net410 (F3, doc/fx_plan.md): частица, которую считает игра (частицы событий), - мировые координаты
struct DrivenParticle
{
    Fvector pos;
    Fvector vel; // для эффектов «вдоль пути» и «растяжение по скорости»
    float size;
    u32 color; // ARGB
    u32 seed; // кадр и поворот спрайта - постоянные у частицы
};

class IParticleCustom
{
public:
    virtual ~IParticleCustom() { ; }
    virtual void OnDeviceCreate() = 0;
    virtual void OnDeviceDestroy() = 0;

    virtual void UpdateParent(const Fmatrix& m, const Fvector& velocity, BOOL bXFORM) = 0;
    virtual void OnFrame(u32 dt) = 0;

    virtual void Play() = 0;
    virtual void Stop(BOOL bDefferedStop = TRUE) = 0;
    virtual BOOL IsPlaying() = 0;

    virtual u32 ParticlesCount() = 0;

    virtual float GetTimeLimit() = 0;
    virtual BOOL IsLooped() { return GetTimeLimit() < 0.f; }
    virtual const shared_str Name() = 0;
    virtual void SetHudMode(BOOL b) = 0;
    virtual BOOL GetHudMode() = 0;

    // Родительская матрица эффекта живёт ЗДЕСЬ, внутри визуала, а не в объекте:
    // CParticlesObject::play_at_pos() отдаёт её через UpdateParent() и
    // renderable.xform НЕ трогает. Поэтому у аномалий и костров - у всего, что
    // ставится один раз на старте уровня, - объект знает только единичную
    // матрицу, а настоящее место знает визуал. Пересоздать визуал (смена
    // рендера) без этого геттера значит собрать весь уровень партиклов в начало
    // координат.
    //
    // Новые методы - строго в конец класса: заголовок видят xrGame и все
    // renderer-модули, и сдвиг таблицы виртуальных методов ломает те, что не
    // пересобрали (правило 17).
    virtual void GetParent(Fmatrix& m, BOOL& bXFORM) const = 0;

    // net410 (F3): визуал эффекта как пачка спрайтов - частицы задаёт игра, действия эффекта не идут (не Play).
    // Шейдер, текстура, кадры, «вдоль пути» - из описания эффекта. false - не поддерживается (группа)
    virtual bool SetDrivenParticles(const DrivenParticle* /*particles*/, u32 /*count*/) { return false; }
};

#endif //	ParticleCustom_included
