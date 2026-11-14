#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "control_combase.h"

#include "Engine/xrEngine/api/render/RenderVisual.h"
#include "Engine/xrEngine/api/render/KinematicsAnimated.h"

struct XRGAMEPLAY_API SAnimationPart
{
    CBlend* blend;
    bool actual;
    u32 time_started;
    // net151: номер запуска слота. play_part увеличивает его на каждом
    // старте, в том числе когда MotionID тот же: удар собаки - одна и та же
    // анимация, запускаемая заново на каждый укус. Марионетка сравнивала
    // только id и второй укус не проигрывала - собака замирала в последнем
    // кадре, а здоровье уходило.
    u8 seq;

    void init()
    {
        motion.invalidate();
        blend = 0;
        actual = true;
        time_started = 0;
        seq = 0;
    }

    void set_motion(MotionID const& m);
    MotionID const& get_motion() const { return motion; }
private:
    MotionID motion;
};

struct SControlAnimationData : public ControlCom::IComData
{
    float _speed;
    IC void set_speed(float v)
    {
        _speed = v;
        VERIFY2(_abs(_speed) < 1000, "SControlAnimationData::set_speed too big");
    };
    IC float get_speed() { return _speed; };
    SAnimationPart global;
    SAnimationPart legs;
    SAnimationPart torso;
};

struct SAnimationSignalEventData : public ControlCom::IEventData
{
    MotionID motion;
    float time_perc;
    u32 event_id;
    IC SAnimationSignalEventData(MotionID m, float perc, u32 id) : time_perc(perc), event_id(id), motion(m) {}
};

class XRGAMEPLAY_API CControlAnimation : public CControl_ComPure<SControlAnimationData>
{
    typedef CControl_ComPure<SControlAnimationData> inherited;

    IKinematicsAnimated* m_skeleton_animated;

    // animation events
    struct SAnimationEvent
    {
        float time_perc;
        u32 event_id;
        bool handled;
    };

    using ANIMATION_EVENT_VEC = xr_vector<SAnimationEvent>;
    using ANIMATION_EVENT_MAP = xr_map<MotionID, ANIMATION_EVENT_VEC>;
    ANIMATION_EVENT_MAP m_anim_events;

    bool m_freeze;
    float m_saved_global_speed;
    float m_saved_legs_speed;
    float m_saved_torso_speed;

public:
    bool m_global_animation_end;
    bool m_legs_animation_end;
    bool m_torso_animation_end;

public:
    virtual void reinit();
    virtual void update_frame();
    virtual void reset_data();

    void add_anim_event(MotionID, float, u32);

    CBlend* current_blend() { return m_data.global.blend; }
    void restart();

    void freeze();
    void unfreeze();

    // Services
    float motion_time(MotionID motion_id, IRenderVisual* visual);

    // net132: кодек кадра для монстров - то же, что уже сделано для сталкеров
    // (CStalkerAnimationManager::set_remote_animations), только слотов три:
    // global, legs, torso. Хост отдаёт готовый выбор - MotionID::val, - а
    // марионетка его проигрывает. Выбирать ей нечем: на клиенте у монстра нет
    // ни построителя пути, ни целей, и CControlAnimationBase::SelectAnimation
    // крутится там вхолостую, поэтому монстры и ездили не по анимациям.
    //
    // MotionID - это (slot, idx), индексы в наборах анимаций визуала, поэтому
    // в обоих процессах они означают одно и то же (см. report_animation_census
    // в ai_stalker.cpp, который это и сторожит).
    void get_remote_animations(u32 (&animations)[3], u8 (&seqs)[3], float& speed);
    void set_remote_animations(const u32 (&animations)[3], const u8 (&seqs)[3], float speed);
    bool remote_animations() const { return m_remote_animations; }

    // net148: зонд - что реально крутится в глобальном слоте марионетки и
    // сколько раз мы его перезапускали (play_part по присланному id).
    CBlend* remote_global_blend() const { return m_data.global.blend; }
    float remote_speed() const { return m_remote_speed; }
    u32 m_remote_restarts{0};

private:
    void play();
    void play_part(SAnimationPart& part, PlayCallback callback);
    void check_events(SAnimationPart& part);
    void check_callbacks();

    void restart(SAnimationPart& part, PlayCallback callback);

    // net132
    void play_remote();
    void play_remote_part(
        SAnimationPart& part, u32 animation, u8 seq, u32& played, u8& played_seq, PlayCallback callback);

    u32 m_remote_animation[3]{u32(-1), u32(-1), u32(-1)}; // что прислал хост
    u32 m_remote_played[3]{u32(-1), u32(-1), u32(-1)};    // что уже запущено
    u8 m_remote_seq[3]{0, 0, 0};                          // net151: номер запуска с хоста
    u8 m_remote_played_seq[3]{0, 0, 0};
    float m_remote_speed{-1.f};
    bool m_remote_animations{false};

public:
    enum EAnimationEventType
    {
        eAnimationHit = u32(0),
        eAnimationCustom
    };
};
