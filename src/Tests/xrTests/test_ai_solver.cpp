// net1435 (пакет 13): xrAICore - планировщик действий (CProblemSolver) и его кирпичи.
//
// На планировщике стоит поведение НПС: мир описан свойствами «да/нет» (есть оружие, враг убит), действие - это
// условия и последствия, цель - набор свойств. План - цепочка действий от нынешнего мира к цели, её ищет тот же
// A*, что и пути. Свойства мира спрашиваются у «вычислителей» лениво: только те, что понадобились поиску.
// Тест собирает маленький мир (взять оружие - зарядить - выстрелить) и прогоняет настоящий solve() в обе стороны
// поиска: от мира к цели (так работает игра) и от цели к миру.
#include "tests.h"

#if defined(XR_PLATFORM_WINDOWS) // нужна xrAICore.dll: ссылка на неё есть только в проекте Visual Studio

// clang-format off
#include "Engine/xrEngine/stdafx.h"
#include "Engine/xrEngine/profiler.h"
#include "Game/xrAICore/AISpaceBase.hpp"
#include "Game/xrAICore/Navigation/game_graph.h"
#include "Game/xrAICore/Navigation/level_graph.h"
#include "Game/xrAICore/Navigation/graph_engine.h"
#include "ai_test_space.h"
// clang-format on

#    include <initializer_list>
#    include <utility>
#    include <vector>

// Имена короткие (state, property, action) - в своём пространстве имён, чтобы не спорить с именами движка.
namespace ai_solver_test
{
using property = GraphEngineSpace::CWorldProperty;
using state = GraphEngineSpace::CWorldState;
using base_action = GraphEngineSpace::CWorldOperator;

enum : u32
{
    has_weapon = 1,
    weapon_loaded = 2,
    enemy_dead = 3,
    property_count
};

enum : u32
{
    take_weapon = 10,
    load_weapon = 20,
    shoot = 30,
    use_knife = 40
};

state make_state(std::initializer_list<std::pair<u32, bool>> values)
{
    state result;
    for (const auto& [id, value] : values)
        result.add_condition(property(id, value));
    return result;
}

// Действие с назначенной ценой (в игре цену действию тоже задают явно - CActionBase::set_weight).
struct action : base_action
{
    u16 cost;

    action(const state& conditions, const state& effects, u16 cost) : base_action(conditions, effects), cost(cost) {}

    u16 weight(const state&, const state&) const override
    {
        return cost;
    }
};

// Вычислитель свойства мира: читает флаг из «мира» теста и считает, сколько раз его спросили.
struct evaluator
{
    const bool* value;
    int* calls;

    evaluator(const bool* value, int* calls) : value(value), calls(calls) {}

    virtual ~evaluator() = default;

    bool evaluate()
    {
        ++*calls;
        return *value;
    }
};

template <bool reverse>
struct planner : CProblemSolver<property, state, base_action, evaluator, u32, reverse>
{
    bool failed() const
    {
        return this->m_failed;
    }

    bool changed() const
    {
        return this->m_solution_changed;
    }
};

// Мир теста: три свойства, три действия. Планировщик владеет вычислителями и действиями и удаляет их сам.
template <bool reverse>
struct world
{
    ai_test::ai_space_stub space; // решатель для solve()
    bool values[property_count]{};
    int calls[property_count]{};
    planner<reverse> brain;

    world()
    {
        brain.setup();
        for (const u32 id : { u32(has_weapon), u32(weapon_loaded), u32(enemy_dead) })
            brain.add_evaluator(id, xr_new<evaluator>(&values[id], &calls[id]));

        add(take_weapon,
            {
                { has_weapon, false }
        },
            { { has_weapon, true } });
        add(load_weapon,
            {
                {    has_weapon,  true },
                { weapon_loaded, false }
        },
            { { weapon_loaded, true } });
        add(shoot,
            {
                {    has_weapon, true },
                { weapon_loaded, true }
        },
            { { enemy_dead, true } });
        brain.set_target_state(make_state({
            { enemy_dead, true }
        }));
    }

    void add(u32 id, std::initializer_list<std::pair<u32, bool>> conditions, std::initializer_list<std::pair<u32, bool>> effects, u16 cost = 1)
    {
        brain.add_operator(id, xr_new<action>(make_state(conditions), make_state(effects), cost));
    }

    std::vector<u32> plan()
    {
        brain.solve();
        return std::vector<u32>(brain.solution().begin(), brain.solution().end());
    }
};

using plan_t = std::vector<u32>;

TEST_SUITE("ai_solver")
{
    TEST_CASE("world state: properties stay sorted; equality and hash do not depend on the order of adding")
    {
        state first;
        first.add_condition(property(enemy_dead, true));
        first.add_condition(property(has_weapon, true));
        first.add_condition(property(weapon_loaded, false));
        REQUIRE(first.conditions().size() == 3);
        CHECK(first.conditions()[0].condition() == has_weapon);
        CHECK(first.conditions()[1].condition() == weapon_loaded);
        CHECK(first.conditions()[2].condition() == enemy_dead);
        CHECK_FALSE(first.conditions()[1].value());

        const state second = make_state({
            {    has_weapon,  true },
            { weapon_loaded, false },
            {    enemy_dead,  true }
        });
        CHECK(first == second);
        CHECK(first.hash_value() == second.hash_value());
        CHECK_FALSE(first < second);
        CHECK_FALSE(second < first);

        // значение свойства входит и в сравнение, и в хеш (по хешу решатель узнаёт уже пройденные состояния)
        const state other = make_state({
            {    has_weapon, true },
            { weapon_loaded, true },
            {    enemy_dead, true }
        });
        CHECK_FALSE(first == other);
        CHECK(first.hash_value() != other.hash_value());
        CHECK(first < other); // false < true во втором свойстве
        CHECK_FALSE(other < first);
        CHECK(property(has_weapon, true) == property(has_weapon, true));
        CHECK_FALSE(property(has_weapon, true) == property(has_weapon, false));
        CHECK(property(has_weapon, true) < property(weapon_loaded, false)); // сначала номер, потом значение

        // короткое состояние - начало длинного: оно «меньше»
        CHECK(make_state({
                  { has_weapon, true }
        }) < first);
        CHECK_FALSE(first < make_state({
                                { has_weapon, true }
        }));

        // поиск свойства по номеру
        REQUIRE(first.property(enemy_dead) != nullptr);
        CHECK(first.property(enemy_dead)->value());
        REQUIRE(first.property(weapon_loaded) != nullptr);
        CHECK_FALSE(first.property(weapon_loaded)->value());
        CHECK(first.property(100) == nullptr);

        first.remove_condition(weapon_loaded);
        CHECK(first ==
            make_state({
                { has_weapon, true },
                { enemy_dead, true }
        }));
        CHECK(first.hash_value() ==
            make_state({
                           { has_weapon, true },
                           { enemy_dead, true }
        })
                .hash_value());

        first.clear();
        CHECK(first.conditions().empty());
        CHECK(first.hash_value() == 0);
        CHECK(first == state());
    }

    TEST_CASE("world state: 'includes' asks whether a state satisfies a set of demands")
    {
        const state now = make_state({
            {    has_weapon,  true },
            { weapon_loaded, false },
            {    enemy_dead,  true }
        });

        CHECK(now.includes(state())); // без требований годится любое состояние
        CHECK(now.includes(make_state({
            { has_weapon, true }
        })));
        CHECK(now.includes(make_state({
            { has_weapon, true },
            { enemy_dead, true }
        })));
        CHECK(now.includes(now));
        CHECK_FALSE(now.includes(make_state({
            { has_weapon, false }
        }))); // значение другое
        CHECK_FALSE(now.includes(make_state({
            { 100, true }
        }))); // свойства нет вовсе
        CHECK_FALSE(now.includes(make_state({
            { has_weapon, true },
            {          0, true }
        }))); // одно из требований неизвестно
        CHECK_FALSE(make_state({
                                   { has_weapon, true }
        })
                .includes(now));

        // вычитание оставляет то, в чём состояния расходятся: общие свойства с разными значениями
        state difference = now;
        difference -= make_state({
            {    has_weapon, true },
            { weapon_loaded, true },
            {           100, true }
        });
        CHECK(difference ==
            make_state({
                { weapon_loaded, false }
        }));
        CHECK(difference.hash_value() ==
            make_state({
                           { weapon_loaded, false }
        })
                .hash_value());

        state same = now;
        same -= now;
        CHECK(same.conditions().empty());
        CHECK(same.hash_value() == 0);
    }

    TEST_CASE("action: its least price is the number of world properties it changes")
    {
        // последствие меняет значение условия
        CHECK(base_action(make_state({
                              { has_weapon, false }
        }),
                  make_state({ { has_weapon, true } }))
                  .min_weight() == 1);
        // последствие совпадает с условием - ничего не меняет
        CHECK(base_action(make_state({
                              { has_weapon, true }
        }),
                  make_state({ { has_weapon, true } }))
                  .min_weight() == 0);
        // последствия, о которых условия молчат, считаются изменениями
        CHECK(base_action(make_state({
                              { has_weapon, true }
        }),
                  make_state({ { has_weapon, true }, { weapon_loaded, true }, { enemy_dead, false } }))
                  .min_weight() == 2);
        CHECK(base_action(make_state({
                              { enemy_dead, true }
        }),
                  make_state({ { has_weapon, true } }))
                  .min_weight() == 1);
        CHECK(base_action(state(),
                  make_state({
                      { has_weapon, true },
                      { enemy_dead, true }
        }))
                  .min_weight() == 2);
        CHECK(base_action(make_state({
                              { has_weapon, true }
        }),
                  state())
                  .min_weight() == 0);

        // цена по умолчанию - эта же наименьшая цена
        const base_action take(make_state({
                                   { has_weapon, false }
        }),
            make_state({ { has_weapon, true } }));
        CHECK(take.weight(state(), state()) == 1);
        CHECK(take.conditions() ==
            make_state({
                { has_weapon, false }
        }));
        CHECK(take.effects() ==
            make_state({
                { has_weapon, true }
        }));

        // применение действия к состоянию «в лоб»: последствия перекрывают прежние значения
        state result;
        take.apply(make_state({
                       { has_weapon, false },
                       { enemy_dead, false }
        }),
            take.effects(), result);
        CHECK(result ==
            make_state({
                { has_weapon,  true },
                { enemy_dead, false }
        }));
        take.apply(state(), take.effects(), result);
        CHECK(result == take.effects());

        // правка условий и последствий сбрасывает признак актуальности плана у владельца
        base_action edited;
        bool actual = true;
        edited.setup(&actual);
        CHECK_FALSE(actual);
        actual = true;
        edited.add_condition(property(has_weapon, true));
        CHECK_FALSE(actual);
        actual = true;
        edited.add_effect(property(enemy_dead, true));
        CHECK_FALSE(actual);
        actual = true;
        edited.remove_effect(enemy_dead);
        CHECK_FALSE(actual);
        actual = true;
        edited.remove_condition(has_weapon);
        CHECK_FALSE(actual);
        CHECK(edited.conditions().conditions().empty());
        CHECK(edited.effects().conditions().empty());
    }

    TEST_CASE("planner: finds the chain of actions from the world to the goal")
    {
        world<false> w;

        CHECK(w.plan() == plan_t{ take_weapon, load_weapon, shoot });
        CHECK_FALSE(w.brain.failed());
        CHECK(w.brain.changed());
        // каждое свойство мира спрошено один раз, сколько бы состояний ни перебрал поиск
        CHECK(w.calls[has_weapon] == 1);
        CHECK(w.calls[weapon_loaded] == 1);
        CHECK(w.calls[enemy_dead] == 1);
        // что планировщик узнал о мире
        CHECK(w.brain.current_state() ==
            make_state({
                {    has_weapon, false },
                { weapon_loaded, false },
                {    enemy_dead, false }
        }));
        CHECK(w.brain.target_state() ==
            make_state({
                { enemy_dead, true }
        }));
    }

    TEST_CASE("planner: an unchanged world keeps the plan; a changed one gets a new plan")
    {
        world<false> w;
        REQUIRE(w.plan() == plan_t{ take_weapon, load_weapon, shoot });

        // мир тот же: поиск не запускается, свойства только перепроверены
        CHECK(w.plan() == plan_t{ take_weapon, load_weapon, shoot });
        CHECK_FALSE(w.brain.changed());
        CHECK(w.calls[has_weapon] == 2);
        CHECK(w.calls[weapon_loaded] == 2);
        CHECK(w.calls[enemy_dead] == 2);

        // оружие уже в руках - план короче
        w.values[has_weapon] = true;
        CHECK(w.plan() == plan_t{ load_weapon, shoot });
        CHECK(w.brain.changed());
        CHECK_FALSE(w.brain.failed());

        w.values[weapon_loaded] = true;
        CHECK(w.plan() == plan_t{ shoot });

        // цель достигнута - план пуст, и это не неудача
        w.values[enemy_dead] = true;
        CHECK(w.plan().empty());
        CHECK(w.brain.changed());
        CHECK_FALSE(w.brain.failed());

        // смена цели тоже требует нового плана
        w.brain.set_target_state(make_state({
            {    enemy_dead, true },
            { weapon_loaded, true }
        }));
        CHECK(w.plan().empty());
        w.values[weapon_loaded] = false;
        w.values[enemy_dead] = false;
        CHECK(w.plan() == plan_t{ load_weapon, shoot });
        w.brain.set_target_state(make_state({
            { weapon_loaded, true }
        }));
        CHECK(w.plan() == plan_t{ load_weapon });
        CHECK(w.brain.changed());
    }

    TEST_CASE("planner: no chain of actions - the plan fails")
    {
        world<false> w;
        REQUIRE(w.plan() == plan_t{ take_weapon, load_weapon, shoot });

        w.brain.remove_operator(load_weapon); // зарядить нечем - выстрела не будет
        w.plan();
        CHECK(w.brain.failed());
        CHECK(w.brain.changed());

        // действие вернули - план снова есть
        w.add(load_weapon,
            {
                {    has_weapon,  true },
                { weapon_loaded, false }
        },
            { { weapon_loaded, true } });
        CHECK(w.plan() == plan_t{ take_weapon, load_weapon, shoot });
        CHECK_FALSE(w.brain.failed());
    }

    TEST_CASE("planner: of two ways the cheaper one is chosen")
    {
        {
            world<false> w;
            w.add(use_knife,
                {
            },
                { { enemy_dead, true } }, 5); // нож дороже трёх шагов с оружием
            CHECK(w.plan() == plan_t{ take_weapon, load_weapon, shoot });
        }
        {
            world<false> w;
            w.add(use_knife,
                {
            },
                { { enemy_dead, true } }, 2); // нож дешевле
            CHECK(w.plan() == plan_t{ use_knife });
        }
        {
            world<false> w;
            w.add(use_knife,
                {
                    { has_weapon, false }
            },
                { { enemy_dead, true } }, 2);
            w.values[has_weapon] = true; // нож годится только без оружия в руках
            CHECK(w.plan() == plan_t{ load_weapon, shoot });
        }
    }

    TEST_CASE("planner: registry of actions and evaluators")
    {
        world<false> w;

        REQUIRE(w.brain.operators().size() == 3);
        CHECK(w.brain.operators()[0].m_operator_id == take_weapon); // по возрастанию номера
        CHECK(w.brain.operators()[2].m_operator_id == shoot);
        CHECK(w.brain.get_operator(load_weapon) == w.brain.operators()[1].get_operator());
        CHECK(w.brain.get_operator(shoot)->effects() ==
            make_state({
                { enemy_dead, true }
        }));

        REQUIRE(w.brain.evaluators().size() == 3);
        w.values[weapon_loaded] = true;
        CHECK(w.brain.evaluator(weapon_loaded)->evaluate());
        CHECK_FALSE(w.brain.evaluator(has_weapon)->evaluate());

        w.add(use_knife,
            {
        },
            { { enemy_dead, true } });
        CHECK(w.brain.operators().back().m_operator_id == use_knife);
        w.brain.remove_operator(take_weapon);
        REQUIRE(w.brain.operators().size() == 3);
        CHECK(w.brain.operators()[0].m_operator_id == load_weapon);

        w.brain.clear(); // удаляет и действия, и вычислители
        CHECK(w.brain.operators().empty());
        CHECK(w.brain.evaluators().empty());
    }

    TEST_CASE("planner: the search from the goal to the world gives the same plans")
    {
        world<true> w;

        CHECK(w.plan() == plan_t{ take_weapon, load_weapon, shoot });
        CHECK_FALSE(w.brain.failed());

        CHECK(w.plan() == plan_t{ take_weapon, load_weapon, shoot });
        CHECK_FALSE(w.brain.changed());

        w.values[has_weapon] = true;
        CHECK(w.plan() == plan_t{ load_weapon, shoot });

        w.values[weapon_loaded] = true;
        w.values[enemy_dead] = true;
        CHECK(w.plan().empty());
        CHECK_FALSE(w.brain.failed());

        w.values[enemy_dead] = false;
        w.brain.remove_operator(shoot);
        w.plan();
        CHECK(w.brain.failed());
    }
}
} // namespace ai_solver_test

#endif // XR_PLATFORM_WINDOWS
