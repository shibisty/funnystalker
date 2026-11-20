// net1435 (пакет 9): таблицы управления и разбор кадра по зонам (xrEngine).
//
// Таблицы управления: имена действий игры («jump», «wpn_fire») и клавиш («kSPACE», «mouse1») - ими записаны
// раскладка в user.ltx и подсказки интерфейса; поиск «какое действие на клавише» идёт на каждое нажатие.
// FrameProfile - учёт времени по именованным зонам внутри одного обновления объекта (вывод rs_stats).
#include "tests.h"

#include "Engine/xrEngine/stdafx.h"

#include "Engine/xrEngine/FrameProfile.h"
#include "Engine/xrEngine/xr_level_controller.h"

#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace
{
// Раскладка на время кейса: таблица привязок глобальная, в тестах её никто не заполнял (это делает
// CCC_RegisterInput при старте игры). Заполняем как он, меняем что нужно и возвращаем как было.
struct bindings_sandbox
{
    std::vector<key_binding> saved;
    EKeyGroup saved_group;

    bindings_sandbox() : saved(g_key_bindings, g_key_bindings + kLASTACTION), saved_group(g_current_keygroup)
    {
        for (u32 i = 0; i < kLASTACTION; ++i)
        {
            g_key_bindings[i].m_action = &actions[i];
            for (keyboard_key*& key : g_key_bindings[i].m_keyboard)
                key = nullptr;
        }
        g_current_keygroup = _sp;
    }

    ~bindings_sandbox()
    {
        for (u32 i = 0; i < kLASTACTION; ++i)
            g_key_bindings[i] = saved[i];
        g_current_keygroup = saved_group;
    }

    static void bind(EGameActions action, int slot, pcstr key_name)
    {
        keyboard_key* key = KeynameToPtr(key_name, true);
        REQUIRE(key != nullptr);
        g_key_bindings[action].m_keyboard[slot] = key;
    }
};
} // namespace

TEST_SUITE("engine_input")
{
    TEST_CASE("the action table matches the action numbers; names are unique and found in any case")
    {
        std::set<std::string> names;
        u32 count = 0;
        for (; actions[count].action_name; ++count)
        {
            CAPTURE(count);
            // место в таблице равно номеру действия: по нему индексируется таблица привязок
            REQUIRE(static_cast<u32>(actions[count].id) == count);
            CHECK(names.insert(actions[count].action_name).second);
            CHECK(ActionNameToId(actions[count].action_name) == actions[count].id);
            CHECK(std::string(IdToActionName(actions[count].id)) == actions[count].action_name);
        }
        CHECK(count == static_cast<u32>(kLASTACTION)); // в таблице все действия, конец помечен

        CHECK(ActionNameToId("jump") == kJUMP);
        CHECK(ActionNameToId("JUMP") == kJUMP);
        CHECK(ActionNameToPtr("wpn_fire") == &actions[kWPN_FIRE]);
        CHECK(ActionNameToId("no_such_action", true) == kNOTBINDED);
        CHECK(ActionNameToPtr("no_such_action", true) == nullptr);
    }

    TEST_CASE("the key table: names are unique, a name gives a code and the code gives a key back")
    {
        std::set<std::string> names;
        u32 count = 0;
        u32 shared_codes = 0;
        for (; keyboards[count].key_name; ++count)
        {
            CAPTURE(keyboards[count].key_name);
            CHECK(names.insert(keyboards[count].key_name).second);
            CHECK(KeynameToDik(keyboards[count].key_name) == keyboards[count].dik);
            CHECK(KeynameToPtr(keyboards[count].key_name) == &keyboards[count]);
            // обратный поиск отдаёт клавишу с тем же кодом (первую в таблице, если их несколько)
            keyboard_key* back = DikToPtr(keyboards[count].dik, true);
            REQUIRE(back != nullptr);
            CHECK(back->dik == keyboards[count].dik);
            if (back != &keyboards[count])
                ++shared_codes;
        }
        CHECK(count > 100);
        WARN(shared_codes == 0); // два имени на один код: обратный поиск вернёт только первое

        CHECK(KeynameToDik("kSPACE") == SDL_SCANCODE_SPACE);
        CHECK(KeynameToDik("kspace") == SDL_SCANCODE_SPACE); // без учёта регистра
        CHECK(std::string(DikToKeyname(SDL_SCANCODE_W)) == "kW");
        CHECK(KeynameToDik("no_such_key", true) == SDL_SCANCODE_UNKNOWN);
        CHECK(KeynameToPtr("no_such_key", true) == nullptr);
        CHECK(DikToKeyname(-12345) == nullptr);
    }

    TEST_CASE("key groups and contexts: when two bindings of one key do not conflict")
    {
        CHECK(IsGroupNotConflicted(_sp, _mp)); // одиночная и сетевая раскладки одну клавишу делят
        CHECK(IsGroupNotConflicted(_mp, _sp));
        CHECK_FALSE(IsGroupNotConflicted(_sp, _sp));
        CHECK_FALSE(IsGroupNotConflicted(_both, _sp));
        CHECK_FALSE(IsGroupNotConflicted(_both, _both));
        CHECK(IsContextNotConflicted(EKeyContext::UI, EKeyContext::PDA));
        CHECK(IsContextNotConflicted(EKeyContext::Undefined, EKeyContext::UI));
        CHECK_FALSE(IsContextNotConflicted(EKeyContext::UI, EKeyContext::UI));
    }

    TEST_CASE_FIXTURE(bindings_sandbox, "bindings: which keys an action has and which action a key triggers")
    {
        bind(kJUMP, 0, "kSPACE");
        bind(kJUMP, 2, "gpAXIS_TRIGGER_LEFT"); // третья ячейка - геймпад
        bind(kWPN_FIRE, 1, "mouse1");
        const int trigger = KeynameToDik("gpAXIS_TRIGGER_LEFT");

        CHECK(IsBinded(kJUMP, SDL_SCANCODE_SPACE));
        CHECK(IsBinded(kJUMP, trigger));
        CHECK_FALSE(IsBinded(kJUMP, SDL_SCANCODE_W));
        CHECK_FALSE(IsBinded(kWPN_FIRE, SDL_SCANCODE_SPACE));
        CHECK_FALSE(IsBinded(kJUMP, SDL_SCANCODE_SPACE, EKeyContext::UI)); // действие игры - не действие интерфейса

        CHECK(GetActionDik(kJUMP) == SDL_SCANCODE_SPACE); // без номера ячейки - первая занятая
        CHECK(GetActionDik(kJUMP, 0) == SDL_SCANCODE_SPACE);
        CHECK(GetActionDik(kJUMP, 1) == SDL_SCANCODE_UNKNOWN);
        CHECK(GetActionDik(kJUMP, 2) == trigger);
        CHECK(GetActionDik(kWPN_FIRE) == KeynameToDik("mouse1"));
        CHECK(GetActionDik(kCROUCH) == SDL_SCANCODE_UNKNOWN); // не привязано

        std::vector<int> keys;
        ForAllActionKeys(kJUMP,
            [&](size_t, int key)
            {
                keys.push_back(key);
            });
        CHECK(keys == std::vector<int>{ SDL_SCANCODE_SPACE, trigger });

        CHECK(GetBindedAction(SDL_SCANCODE_SPACE) == kJUMP);
        CHECK(GetBindedAction(KeynameToDik("mouse1")) == kWPN_FIRE);
        CHECK(GetBindedAction(SDL_SCANCODE_W) == kNOTBINDED);

        // net1435: было - граница проверялась по kNOTBINDED, а таблица привязок на один элемент короче:
        // с номером kLASTACTION читалась память за её концом
        CHECK_FALSE(IsBinded(kLASTACTION, SDL_SCANCODE_SPACE));
        CHECK(GetActionDik(kLASTACTION) == SDL_SCANCODE_UNKNOWN);
        CHECK_FALSE(IsBinded(kNOTBINDED, SDL_SCANCODE_SPACE));
        CHECK(GetActionDik(kNOTBINDED) == SDL_SCANCODE_UNKNOWN);
    }

    TEST_CASE_FIXTURE(bindings_sandbox, "one key can serve a game action and an interface action at once")
    {
        // действие с контекстом интерфейса ищем в таблице, не зашивая конкретное имя
        const game_action* ui_action = nullptr;
        for (u32 i = 0; actions[i].action_name && !ui_action; ++i)
            if (actions[i].key_context == EKeyContext::UI && actions[i].key_group == _both)
                ui_action = &actions[i];
        REQUIRE(ui_action != nullptr);

        bind(kJUMP, 0, "kSPACE");
        bind(ui_action->id, 0, "kSPACE");
        CHECK(GetBindedAction(SDL_SCANCODE_SPACE) == kJUMP);
        CHECK(GetBindedAction(SDL_SCANCODE_SPACE, EKeyContext::UI) == ui_action->id);
        CHECK(GetBindedAction(SDL_SCANCODE_SPACE, EKeyContext::PDA) == kNOTBINDED);
        CHECK(IsBinded(ui_action->id, SDL_SCANCODE_SPACE, EKeyContext::UI));
        CHECK_FALSE(IsBinded(ui_action->id, SDL_SCANCODE_SPACE));
    }
}

TEST_SUITE("engine_profile")
{
    TEST_CASE("zones add up by name; the snapshot gives the biggest first")
    {
        static const char zone_a[] = "test zone a";
        static const char zone_b[] = "test zone b";
        static const char zone_c[] = "test zone c";
        FrameProfile::Reset();
        FrameProfile::Zone out[8];
        CHECK(FrameProfile::Snapshot(out, 8) == 0);

        FrameProfile::Add(zone_a, 1.0f, 0.5f);
        FrameProfile::Add(zone_b, 3.0f, -1.f); // -1: время процессора неизвестно
        FrameProfile::Add(zone_a, 2.5f, 0.25f);
        FrameProfile::Add(zone_c, 0.5f, 0.5f);
        FrameProfile::Add(zone_b, 0.25f, 0.25f);

        REQUIRE(FrameProfile::Snapshot(out, 8) == 3);
        CHECK(out[0].id == zone_a);
        CHECK(out[0].ms == doctest::Approx(3.5f));
        CHECK(out[0].cpuMs == doctest::Approx(0.75f));
        CHECK(out[0].count == 2);
        CHECK(out[1].id == zone_b);
        CHECK(out[1].ms == doctest::Approx(3.25f));
        CHECK(out[1].cpuMs == -1.f); // одно неизвестное слагаемое делает неизвестной всю сумму
        CHECK(out[2].id == zone_c);

        // места меньше, чем зон: остаются самые большие
        FrameProfile::Zone top[1];
        REQUIRE(FrameProfile::Snapshot(top, 1) == 1);
        CHECK(top[0].id == zone_a);
        CHECK(FrameProfile::Snapshot(nullptr, 8) == 0);
        CHECK(FrameProfile::Snapshot(out, 0) == 0);

        FrameProfile::Reset();
        CHECK(FrameProfile::Snapshot(out, 8) == 0);
    }

    TEST_CASE("only the worst detail is kept; more zones than slots are dropped, not overflowed")
    {
        FrameProfile::Reset();
        CHECK(FrameProfile::WorstDetail().kind == nullptr);
        static const char kind[] = "evaluator";
        FrameProfile::NoteDetail(kind, 7, 2.f);
        FrameProfile::NoteDetail(kind, 8, 5.f);
        FrameProfile::NoteDetail(kind, 9, 3.f);
        CHECK(FrameProfile::WorstDetail().id == 8);
        CHECK(FrameProfile::WorstDetail().ms == 5.f);
        CHECK(FrameProfile::WorstDetail().kind == kind);

        // зона опознаётся по адресу своего имени; мест в таблице 256
        static char names[300][16];
        for (int i = 0; i < 300; ++i)
            FrameProfile::Add(names[i], float(i + 1), 0.f);
        static FrameProfile::Zone all[300];
        CHECK(FrameProfile::Snapshot(all, 300) == 256);
        CHECK(all[0].ms == 256.f); // принятые первыми 256 зон; самая большая из них - первая в снимке

        FrameProfile::Reset();
        CHECK(FrameProfile::WorstDetail().kind == nullptr);
        CHECK(FrameProfile::Snapshot(all, 300) == 0);
    }

    TEST_CASE("a scope records its zone only while statistics are gathered; cycle time is calibrated upwards")
    {
        static const char zone[] = "test scope";
        const bool saved = g_bEnableStatGather;
        FrameProfile::Zone out[4];

        FrameProfile::Reset();
        g_bEnableStatGather = false;
        {
            FrameProfileScope scope(zone);
        }
        CHECK(FrameProfile::Snapshot(out, 4) == 0);

        g_bEnableStatGather = true;
        {
            FrameProfileScope scope(zone);
        }
        {
            FrameProfileScope scope(zone);
        }
        g_bEnableStatGather = saved;
        REQUIRE(FrameProfile::Snapshot(out, 4) == 1);
        CHECK(out[0].id == zone);
        CHECK(out[0].count == 2);
        CHECK(out[0].ms >= 0.f);
        FrameProfile::Reset();

        // счётчик тактов потока не убывает
        const u64 before = FrameProfile::ThreadCycles();
        const u64 after = FrameProfile::ThreadCycles();
        CHECK(after >= before);

        // скорость «тактов в миллисекунду» только растёт: после образца «миллион тактов за 1 мс» два миллиона
        // тактов - не больше 2 мс (меньше, если уже был образец быстрее)
        FrameProfile::CalibrateCycles(1000000, 1.f);
        const float ms = FrameProfile::CyclesToMs(2000000);
        CHECK(ms > 0.f);
        CHECK(ms <= 2.0001f);
        FrameProfile::CalibrateCycles(10, 0.1f); // короткий образец (меньше 0,25 мс) не учитывается
        CHECK(FrameProfile::CyclesToMs(2000000) == ms);
    }
}
