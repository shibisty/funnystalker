#ifndef ParticleCustom_included
#define ParticleCustom_included
#pragma once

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
};

#endif //	ParticleCustom_included
