// net1435 (пакет 7): планировщик объектов и диспетчер камеры xrEngine.
//
// Планировщик (CSheduler) раздаёт shedule_Update всем объектам уровня: «быстрым» - каждый кадр, остальным - по
// очереди с интервалом от их собственной оценки важности. Диспетчер камеры (CCameraManager) ведёт список эффекторов
// камеры; новые эффекторы принимаются отложенно, в конце обновления - на этом уже спотыкалась свободная камера SDK
// (net1411, net1413).
//
// Тест берёт свои экземпляры обоих классов, а время и номер кадра выставляет в Device сам и возвращает как было.
#include "tests.h"

#include "Engine/xrEngine/stdafx.h"

#include "Engine/xrEngine/CameraBase.h"
#include "Engine/xrEngine/CameraManager.h"
#include "Engine/xrEngine/Effector.h"
#include "Engine/xrEngine/EffectorPP.h"
#include "Engine/xrEngine/ISheduled.h"
#include "Engine/xrEngine/xrSheduler.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace
{
// Время, номер кадра и размеры экрана в Device на время кейса.
struct device_clock
{
    u32 saved_time, saved_frame, saved_precache;
    float saved_delta, saved_w, saved_h;

    device_clock()
        : saved_time(Device.dwTimeGlobal), saved_frame(Device.dwFrame), saved_precache(Device.dwPrecacheFrame), saved_delta(Device.fTimeDelta),
          saved_w(Device.fWidth_2), saved_h(Device.fHeight_2)
    {
        Device.dwTimeGlobal = 1000;
        Device.dwFrame = 1000;
        Device.dwPrecacheFrame = 1; // «идёт прогрев»: планировщик не обрывает проход по бюджету времени кадра
        Device.fTimeDelta = 0.01f;
        Device.fWidth_2 = 512.f;
        Device.fHeight_2 = 384.f;
    }

    ~device_clock()
    {
        Device.dwTimeGlobal = saved_time;
        Device.dwFrame = saved_frame;
        Device.dwPrecacheFrame = saved_precache;
        Device.fTimeDelta = saved_delta;
        Device.fWidth_2 = saved_w;
        Device.fHeight_2 = saved_h;
    }

    static void advance(u32 ms)
    {
        Device.dwTimeGlobal += ms;
        ++Device.dwFrame;
    }
};

struct fake_sheduled : ISheduled
{
    SchedulerData data{};
    std::string name;
    int updates = 0;
    u32 last_dt = 0;
    bool needed = true;
    float scale = 0.f; // 0 - самый частый интервал, 1 - самый редкий
    std::function<void()> on_update;
    std::vector<std::string>* order = nullptr;

    explicit fake_sheduled(std::string object_name) : name(std::move(object_name))
    {
        data.t_min = 20;
        data.t_max = 1000;
    }

    SchedulerData& GetSchedulerData() override
    {
        return data;
    }

    float shedule_Scale() const override
    {
        return scale;
    }

    void shedule_Update(u32 dt) override
    {
        ++updates;
        last_dt = dt;
        if (order)
            order->push_back(name);
        if (on_update)
            on_update();
    }

    shared_str shedule_Name() const override
    {
        return shared_str(name.c_str());
    }

    bool shedule_Needed() override
    {
        return needed;
    }
};

struct sheduler_sandbox : device_clock
{
    std::vector<std::unique_ptr<fake_sheduled>> objects; // живут дольше планировщика
    CSheduler sheduler;

    sheduler_sandbox()
    {
        sheduler.Initialize();
    }

    ~sheduler_sandbox()
    {
        sheduler.Destroy();
    }

    fake_sheduled& make(const char* name)
    {
        objects.push_back(std::make_unique<fake_sheduled>(name));
        return *objects.back();
    }

    void frame(u32 ms)
    {
        advance(ms);
        sheduler.Update();
    }
};
} // namespace

TEST_SUITE("engine_sheduler")
{
    TEST_CASE_FIXTURE(sheduler_sandbox, "a scheduled object is updated when its time has passed, with the elapsed time")
    {
        fake_sheduled& object = make("object");
        sheduler.Register(&object);
        CHECK(object.updates == 0); // регистрация отложена до обновления планировщика

        sheduler.Update(); // время 1000: объект принят, срок - «сейчас», а нужен срок строго в прошлом
        CHECK(object.updates == 0);

        frame(10); // 1010
        REQUIRE(object.updates == 1);
        CHECK(object.last_dt == 10);

        // следующий срок = сейчас + интервал; при оценке 0 интервал наименьший: 30 мс
        frame(20); // 1030
        CHECK(object.updates == 1);
        frame(10); // 1040: срок ровно сейчас - ещё нет
        CHECK(object.updates == 1);
        frame(1); // 1041
        REQUIRE(object.updates == 2);
        CHECK(object.last_dt == 31); // время с прошлого обновления, а не длина кадра
    }

    TEST_CASE_FIXTURE(sheduler_sandbox, "the interval follows the object's own scale; a long gap is clamped")
    {
        fake_sheduled& fast = make("fast");
        fake_sheduled& slow = make("slow");
        slow.scale = 1.f;
        sheduler.Register(&fast);
        sheduler.Register(&slow);
        sheduler.Update();

        for (int i = 0; i < 100; ++i) // секунда кадрами по 10 мс: 1010 ... 2000
            frame(10);
        CHECK(fast.updates == 25); // срок через 30 мс, строго в прошлом - каждые 40 мс
        CHECK(slow.updates == 1);  // интервал при оценке 1 - 1000 мс: второй раз срок наступит после 2010

        frame(5000);
        CHECK(slow.updates == 2);
        CHECK(slow.last_dt == 1000); // очередному объекту больше t_max (и не меньше секунды) не отдаётся
    }

    TEST_CASE_FIXTURE(sheduler_sandbox, "realtime objects are updated every frame, in registration order")
    {
        std::vector<std::string> order;
        fake_sheduled& first = make("first");
        fake_sheduled& second = make("second");
        first.order = second.order = &order;
        sheduler.Register(&first, true);
        sheduler.Register(&second, true);

        sheduler.Update(); // принят и сразу обновлён, прошло 0 мс
        CHECK(first.updates == 1);
        CHECK(first.last_dt == 0);
        frame(16);
        CHECK(first.updates == 2);
        CHECK(first.last_dt == 16);
        frame(5000);
        CHECK(first.last_dt == 5000); // «быстрым» время отдаётся как есть, без ограничения
        CHECK(order == std::vector<std::string>{ "first", "second", "first", "second", "first", "second" });

        // порядок можно потребовать: «second раньше first»
        order.clear();
        sheduler.EnsureOrder(&second, &first);
        frame(16);
        CHECK(order == std::vector<std::string>{ "second", "first" });
    }

    TEST_CASE_FIXTURE(sheduler_sandbox, "an object that does not need updates: realtime waits, scheduled is dropped")
    {
        fake_sheduled& realtime = make("realtime");
        fake_sheduled& scheduled = make("scheduled");
        sheduler.Register(&realtime, true);
        sheduler.Register(&scheduled);
        sheduler.Update();
        frame(10);
        CHECK(realtime.updates == 2);
        CHECK(scheduled.updates == 1);

        realtime.needed = false;
        scheduled.needed = false;
        frame(100);
        frame(100);
        CHECK(realtime.updates == 2);
        CHECK(scheduled.updates == 1);

        realtime.needed = true;
        scheduled.needed = true;
        frame(100);
        CHECK(realtime.updates == 3);
        CHECK(realtime.last_dt == 100); // время простоя «быстрому» не засчитывается
        // как есть: обычный объект, отказавшийся от обновления в свой срок, из очереди выброшен и сам не вернётся -
        // ему надо регистрироваться заново
        for (int i = 0; i < 20; ++i)
            frame(100);
        CHECK(scheduled.updates == 1);
    }

    TEST_CASE_FIXTURE(sheduler_sandbox, "unregistering: before the first update, later, and from inside an update")
    {
        fake_sheduled& never = make("never");
        sheduler.Register(&never);
        sheduler.Unregister(&never); // пара «принять - снять» до обновления гасится
        fake_sheduled& later = make("later");
        fake_sheduled& self = make("self");
        fake_sheduled& killer = make("killer");
        fake_sheduled& victim = make("victim");
        fake_sheduled& realtime = make("realtime");
        sheduler.Register(&later);
        sheduler.Register(&self);
        sheduler.Register(&killer);
        sheduler.Register(&victim);
        sheduler.Register(&realtime, true);
        self.on_update = [&]
        {
            sheduler.Unregister(&self);
        };
        bool kill = false;
        killer.on_update = [&]
        {
            if (kill)
            {
                sheduler.Unregister(&victim);
                kill = false;
            }
        };

        sheduler.Update();
        frame(10);
        CHECK(never.updates == 0);
        CHECK(later.updates == 1);
        CHECK(self.updates == 1);
        CHECK(victim.updates == 1);

        sheduler.Unregister(&later);
        sheduler.Unregister(&realtime);
        const int realtime_before = realtime.updates;
        kill = true;
        for (int i = 0; i < 10; ++i)
            frame(50);
        CHECK(never.updates == 0);
        CHECK(later.updates == 1);
        CHECK(self.updates == 1); // снялся сам во время своего обновления
        CHECK(realtime.updates == realtime_before);
        CHECK(killer.updates == 11);
        // снят другим объектом в том же проходе: успел он обновиться в этом кадре или нет - зависит от порядка
        // в очереди, но после этого кадра обновлений нет
        CHECK(victim.updates <= 2);
        const int victim_after = victim.updates;
        for (int i = 0; i < 10; ++i)
            frame(50);
        CHECK(victim.updates == victim_after);
    }

    TEST_CASE_FIXTURE(sheduler_sandbox, "destroy empties the scheduler")
    {
        fake_sheduled& scheduled = make("scheduled");
        fake_sheduled& realtime = make("realtime");
        sheduler.Register(&scheduled);
        sheduler.Register(&realtime, true);
        sheduler.Update();
        frame(10);
        CHECK(scheduled.updates == 1);
        CHECK(realtime.updates == 2);

        sheduler.Destroy();
        sheduler.Initialize();
        for (int i = 0; i < 5; ++i)
            frame(100);
        CHECK(scheduled.updates == 1);
        CHECK(realtime.updates == 2);
    }
}

namespace
{
struct effector_log
{
    int deleted = 0;
    int removed_callbacks = 0;
    std::vector<int> processed; // номера эффекторов в порядке обработки

    void on_removed()
    {
        ++removed_callbacks;
    }
};

struct test_effector : CEffectorCam
{
    effector_log& log;
    int number;
    bool alive = true;     // что вернёт ProcessCam
    bool valid = true;     // что вернёт Valid
    bool absolute = false; // «задаёт камеру целиком»: такие обрабатываются последними
    bool allow_if_invalid = false;
    int processed = 0;
    int* on_invalid = nullptr;
    float set_fov = 0.f;

    test_effector(effector_log& shared, ECamEffectorType type, int id) : CEffectorCam(type, 100.f), log(shared), number(id)
    {
        m_on_b_remove_callback.bind(&log, &effector_log::on_removed);
    }

    ~test_effector() override
    {
        ++log.deleted;
    }

    bool Valid() override
    {
        return valid;
    }

    bool ProcessCam(SCamEffectorInfo& info) override
    {
        ++processed;
        log.processed.push_back(number);
        if (set_fov > 0.f)
            info.fFov = set_fov;
        return alive;
    }

    void ProcessIfInvalid(SCamEffectorInfo&) override
    {
        if (on_invalid)
            ++*on_invalid;
    }

    bool AllowProcessingIfInvalid() override
    {
        return allow_if_invalid;
    }

    bool AbsolutePositioning() override
    {
        return absolute;
    }
};

struct test_pp : CEffectorPP
{
    int& deleted;
    bool valid = true;

    test_pp(int& counter, EEffectorPPType type, bool free_on_remove) : CEffectorPP(type, 100.f, free_on_remove), deleted(counter) {}

    ~test_pp() override
    {
        ++deleted;
    }

    bool Valid() override
    {
        return valid;
    }
};

const ECamEffectorType type_a = static_cast<ECamEffectorType>(effCustomEffectorStartID);
const ECamEffectorType type_b = static_cast<ECamEffectorType>(effCustomEffectorStartID + 1);
const ECamEffectorType type_c = static_cast<ECamEffectorType>(effCustomEffectorStartID + 2);

struct camera_sandbox : device_clock
{
    effector_log log;
    Fvector position, direction, normal;

    camera_sandbox()
    {
        position.set(1, 2, 3);
        direction.set(0, 0, 2); // не единичный: диспетчер нормирует сам
        normal.set(0, 1, 0);
    }

    void update(CCameraManager& cameras, float fov = 60.f)
    {
        advance(10);
        cameras.Update(position, direction, normal, fov, 1.f, 100.f, CCameraBase::flPositionRigid | CCameraBase::flDirectionRigid);
    }
};
} // namespace

TEST_SUITE("engine_camera")
{
    TEST_CASE_FIXTURE(camera_sandbox, "the camera takes position and axes from the update")
    {
        CCameraManager cameras(false); // false: не писать результат в Device
        update(cameras, 55.f);
        CHECK(cameras.Position().similar(position));
        CHECK(cameras.Direction().similar(Fvector().set(0, 0, 1)));
        CHECK(cameras.Up().similar(Fvector().set(0, 1, 0)));
        CHECK(cameras.Right().similar(Fvector().set(1, 0, 0)));
        CHECK(cameras.Fov() == 55.f); // поле зрения - сразу к цели, без доводки
    }

    TEST_CASE_FIXTURE(camera_sandbox, "a new effector is accepted at the end of the update and works from the next one")
    {
        CCameraManager cameras(false);
        auto* effector = xr_new<test_effector>(log, type_a, 1);
        effector->set_fov = 33.f;
        CHECK(cameras.AddCamEffector(effector) == effector);

        CHECK(cameras.Count() == 1);
        // как есть: до первого обновления эффектор найти нельзя - он в списке ожидающих (см. net1411, net1413)
        CHECK(cameras.GetCamEffector(type_a) == nullptr);

        update(cameras);
        CHECK(cameras.GetCamEffector(type_a) == effector);
        CHECK(effector->processed == 0); // принят после обработки эффекторов этого кадра
        CHECK(cameras.Fov() == 60.f);

        update(cameras);
        CHECK(effector->processed == 1);
        CHECK(cameras.Fov() == 33.f); // эффектор правит итог камеры
        CHECK(log.deleted == 0);
    }

    TEST_CASE_FIXTURE(camera_sandbox, "an effector of the same type replaces the old one; removal deletes and notifies")
    {
        CCameraManager cameras(false);
        auto* old_effector = xr_new<test_effector>(log, type_a, 1);
        cameras.AddCamEffector(old_effector);
        update(cameras);

        auto* new_effector = xr_new<test_effector>(log, type_a, 2);
        cameras.AddCamEffector(new_effector);
        CHECK(cameras.Count() == 2); // до обновления числятся оба
        CHECK(cameras.GetCamEffector(type_a) == old_effector);
        update(cameras);
        CHECK(cameras.Count() == 1);
        CHECK(cameras.GetCamEffector(type_a) == new_effector);
        CHECK(log.deleted == 1); // старый удалён диспетчером
        CHECK(log.removed_callbacks == 1);

        cameras.RemoveCamEffector(type_a);
        CHECK(cameras.Count() == 0);
        CHECK(cameras.GetCamEffector(type_a) == nullptr);
        CHECK(log.deleted == 2);
        CHECK(log.removed_callbacks == 2);
        cameras.RemoveCamEffector(type_a); // снять то, чего нет, - ничего не происходит
        CHECK(log.deleted == 2);
    }

    TEST_CASE_FIXTURE(camera_sandbox, "an effector removed before it was accepted does not come back")
    {
        // net1435: было - RemoveCamEffector смотрел только список действующих; эффектор, добавленный и снятый в одном
        // кадре, оставался в списке ожидающих и включался на следующем обновлении.
        CCameraManager cameras(false);
        cameras.AddCamEffector(xr_new<test_effector>(log, type_a, 1));
        cameras.RemoveCamEffector(type_a);
        CHECK(cameras.Count() == 0);
        CHECK(log.deleted == 1);
        CHECK(log.removed_callbacks == 1);

        update(cameras);
        update(cameras);
        CHECK(cameras.GetCamEffector(type_a) == nullptr);
        CHECK(log.processed.empty());

        // снятие по типу убирает и действующий, и ожидающий эффектор этого типа, другие типы не трогает
        cameras.AddCamEffector(xr_new<test_effector>(log, type_a, 2));
        cameras.AddCamEffector(xr_new<test_effector>(log, type_b, 3));
        update(cameras);
        cameras.AddCamEffector(xr_new<test_effector>(log, type_a, 4));
        cameras.RemoveCamEffector(type_a);
        CHECK(cameras.Count() == 1);
        CHECK(log.deleted == 3);
        update(cameras);
        CHECK(cameras.GetCamEffector(type_a) == nullptr);
        CHECK(cameras.GetCamEffector(type_b) != nullptr);
    }

    TEST_CASE_FIXTURE(camera_sandbox, "finished and invalid effectors are released during the update")
    {
        CCameraManager cameras(false);
        auto* finishing = xr_new<test_effector>(log, type_a, 1);
        auto* invalid = xr_new<test_effector>(log, type_b, 2);
        auto* last_word = xr_new<test_effector>(log, type_c, 3);
        cameras.AddCamEffector(finishing);
        cameras.AddCamEffector(invalid);
        cameras.AddCamEffector(last_word);
        update(cameras);
        update(cameras);
        CHECK(cameras.Count() == 3);
        CHECK(log.deleted == 0);

        finishing->alive = false; // отработает этот кадр и уйдёт
        invalid->valid = false;   // уйдёт без обработки
        last_word->valid = false; // уйдёт, но ему дадут «последнее слово»
        last_word->allow_if_invalid = true;
        int last_words = 0;
        last_word->on_invalid = &last_words;
        log.processed.clear();
        update(cameras); // все три удалены диспетчером: к указателям больше не обращаемся
        CHECK(cameras.Count() == 0);
        CHECK(log.deleted == 3);
        CHECK(log.removed_callbacks == 3);
        CHECK(log.processed == std::vector<int>{ 1 }); // обработан только «уходящий»
        CHECK(last_words == 1);
    }

    TEST_CASE_FIXTURE(camera_sandbox, "effectors run from the newest to the oldest; whole-camera effectors run last")
    {
        CCameraManager cameras(false);
        cameras.AddCamEffector(xr_new<test_effector>(log, type_a, 1));
        cameras.AddCamEffector(xr_new<test_effector>(log, type_b, 2));
        auto* absolute = xr_new<test_effector>(log, type_c, 3);
        absolute->absolute = true;
        cameras.AddCamEffector(absolute);
        update(cameras);
        log.processed.clear();
        update(cameras);
        CHECK(log.processed == std::vector<int>{ 2, 1, 3 });
    }

    TEST_CASE_FIXTURE(camera_sandbox, "free effector ids start at 10000 and skip the ones in use")
    {
        CCameraManager cameras(false);
        const ECamEffectorType first = cameras.RequestCamEffectorId();
        CHECK(first == type_a);
        cameras.AddCamEffector(xr_new<test_effector>(log, first, 1));
        // как есть: до обновления номер считается свободным - два запроса подряд в одном кадре дадут один номер
        CHECK(cameras.RequestCamEffectorId() == type_a);
        update(cameras);
        CHECK(cameras.RequestCamEffectorId() == type_b);
        CHECK(cameras.RequestPPEffectorId() == static_cast<EEffectorPPType>(effCustomEffectorStartID));
    }

    TEST_CASE_FIXTURE(camera_sandbox, "the manager deletes the effectors it still holds, accepted or not")
    {
        {
            CCameraManager cameras(false);
            cameras.AddCamEffector(xr_new<test_effector>(log, type_a, 1));
            update(cameras);
            cameras.AddCamEffector(xr_new<test_effector>(log, type_b, 2)); // так и не дождётся обновления
            CHECK(cameras.Count() == 2);
        }
        // net1435: было - ожидающие эффекторы деструктор не удалял (утечка)
        CHECK(log.deleted == 2);
    }

    TEST_CASE_FIXTURE(camera_sandbox, "post-process effectors are accepted at once and dropped when they end")
    {
        int deleted = 0;
        const auto type = static_cast<EEffectorPPType>(effCustomEffectorStartID);
        const auto other = static_cast<EEffectorPPType>(effCustomEffectorStartID + 1);
        test_pp* kept_by_owner = nullptr;
        {
            CCameraManager cameras(false);
            auto* first = xr_new<test_pp>(deleted, type, true);
            CHECK(cameras.AddPPEffector(first) == first);
            CHECK(cameras.GetPPEffector(type) == first); // в отличие от эффекторов камеры - сразу
            CHECK(cameras.RequestPPEffectorId() == other);

            auto* second = xr_new<test_pp>(deleted, type, true);
            cameras.AddPPEffector(second); // тот же тип: прежний удалён
            CHECK(deleted == 1);
            CHECK(cameras.GetPPEffector(type) == second);

            update(cameras);
            CHECK(cameras.GetPPEffector(type) == second);
            second->valid = false; // закончился
            update(cameras);
            CHECK(cameras.GetPPEffector(type) == nullptr);
            CHECK(deleted == 2);

            // эффектор «не удалять при снятии»: диспетчер его отпускает, удаляет владелец
            kept_by_owner = xr_new<test_pp>(deleted, other, false);
            cameras.AddPPEffector(kept_by_owner);
            cameras.RemovePPEffector(other);
            CHECK(cameras.GetPPEffector(other) == nullptr);
            CHECK(deleted == 2);
        }
        CHECK(deleted == 2);
        xr_delete(kept_by_owner);
        CHECK(deleted == 3);
    }
}
