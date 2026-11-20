// net1435 (пакет 8): события и подписки xrEngine.
//
// MessageRegistry - списки подписчиков кадра (seqFrame, seqRender, seqAppStart и др.): на них висит весь кадр.
// CEventAPI - именованные события ядра («KERNEL:start», «KERNEL:disconnect», «KERNEL:quit»): запуск и остановка игры.
// Тест берёт свои экземпляры обоих; Engine.Event и Device.seq* не трогаются.
#include "tests.h"

#include "Engine/xrEngine/stdafx.h"

#include "Engine/xrEngine/EventAPI.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace
{
struct frame_listener : pureFrame
{
    std::vector<int>& calls;
    int number;
    std::function<void()> action;

    frame_listener(std::vector<int>& log, int id) : calls(log), number(id) {}

    void OnFrame() override
    {
        calls.push_back(number);
        if (action)
            action();
    }
};
} // namespace

TEST_SUITE("engine_messages")
{
    TEST_CASE("subscribers are called from the highest priority to the lowest")
    {
        std::vector<int> calls;
        frame_listener low(calls, 1), normal(calls, 2), high(calls, 3);
        MessageRegistry<pureFrame> registry;
        registry.Process(); // пустой список - ничего
        registry.Add(&low, REG_PRIORITY_LOW);
        registry.Add(&high, REG_PRIORITY_HIGH);
        registry.Add(&normal); // по умолчанию - обычный приоритет

        registry.Process();
        CHECK(calls == std::vector<int>{ 3, 2, 1 });

        calls.clear();
        registry.Remove(&normal);
        registry.Process();
        CHECK(calls == std::vector<int>{ 3, 1 });

        calls.clear();
        registry.Clear();
        registry.Process();
        CHECK(calls.empty());
    }

    TEST_CASE("subscribers of one priority keep their registration order")
    {
        // net1435: было - список сортировался std::sort, а он порядок равных не сохраняет: при нескольких десятках
        // подписчиков одного приоритета их порядок в кадре мог меняться после любого добавления или снятия.
        std::vector<int> calls;
        std::vector<std::unique_ptr<frame_listener>> listeners;
        MessageRegistry<pureFrame> registry;
        std::vector<int> expected_high, expected_normal, expected_low;
        for (int i = 0; i < 300; ++i)
        {
            listeners.push_back(std::make_unique<frame_listener>(calls, i));
            const int kind = (i * 7) % 3;
            registry.Add(listeners.back().get(), kind == 0 ? REG_PRIORITY_HIGH : kind == 1 ? REG_PRIORITY_NORMAL : REG_PRIORITY_LOW);
            (kind == 0 ? expected_high : kind == 1 ? expected_normal : expected_low).push_back(i);
        }
        std::vector<int> expected = expected_high;
        expected.insert(expected.end(), expected_normal.begin(), expected_normal.end());
        expected.insert(expected.end(), expected_low.begin(), expected_low.end());

        registry.Process();
        CHECK(calls == expected);

        // снятие одного подписчика остальных не переставляет
        calls.clear();
        registry.Remove(listeners[150].get());
        expected.erase(std::find(expected.begin(), expected.end(), 150));
        registry.Process();
        CHECK(calls == expected);
    }

    TEST_CASE("a capturing subscriber is the only one called")
    {
        std::vector<int> calls;
        frame_listener normal(calls, 1), high(calls, 2), capture(calls, 3);
        MessageRegistry<pureFrame> registry;
        registry.Add(&normal);
        registry.Add(&high, REG_PRIORITY_HIGH);
        registry.Add(&capture, REG_PRIORITY_CAPTURE);
        registry.Process();
        CHECK(calls == std::vector<int>{ 3 });

        calls.clear();
        registry.Remove(&capture);
        registry.Process();
        CHECK(calls == std::vector<int>{ 2, 1 });
    }

    TEST_CASE("changes made by a subscriber during the pass")
    {
        std::vector<int> calls;
        frame_listener first(calls, 1), second(calls, 2), third(calls, 3), late(calls, 4);
        MessageRegistry<pureFrame> registry;
        registry.Add(&first, REG_PRIORITY_HIGH);
        registry.Add(&second);
        registry.Add(&third, REG_PRIORITY_LOW);

        // снятый во время прохода в этом проходе уже не зовётся; добавленный - зовётся в конце этого же прохода
        first.action = [&]
        {
            registry.Remove(&second);
            registry.Add(&late, REG_PRIORITY_HIGH);
            first.action = nullptr;
        };
        registry.Process();
        CHECK(calls == std::vector<int>{ 1, 3, 4 });

        // со следующего прохода добавленный стоит по своему приоритету
        calls.clear();
        registry.Process();
        CHECK(calls == std::vector<int>{ 1, 4, 3 });

        // подписчик может снять сам себя
        calls.clear();
        third.action = [&]
        {
            registry.Remove(&third);
        };
        registry.Process();
        registry.Process();
        CHECK(calls == std::vector<int>{ 1, 4, 3, 1, 4 });
    }

    TEST_CASE("ProcessWith calls through a wrapper; a staged pass covers every subscriber once")
    {
        std::vector<int> calls;
        frame_listener low(calls, 1), normal(calls, 2), high(calls, 3), late(calls, 4);
        MessageRegistry<pureFrame> registry;
        registry.Add(&low, REG_PRIORITY_LOW);
        registry.Add(&normal);
        registry.Add(&high, REG_PRIORITY_HIGH);

        int wrapped = 0;
        registry.ProcessWith(
            [&](pureFrame* object)
            {
                ++wrapped;
                object->OnFrame();
            });
        CHECK(wrapped == 3);
        CHECK(calls == std::vector<int>{ 3, 2, 1 });

        // проход по стадиям: диапазоны приоритета подряд, добавленные за проход - в конце
        calls.clear();
        const auto call = [](pureFrame* object)
        {
            object->OnFrame();
        };
        normal.action = [&]
        {
            registry.Add(&late, REG_PRIORITY_HIGH);
            normal.action = nullptr;
        };
        registry.PassBegin();
        registry.PassRange(REG_PRIORITY_HIGH, REG_PRIORITY_CAPTURE, call);
        CHECK(calls == std::vector<int>{ 3 });
        registry.PassRange(REG_PRIORITY_NORMAL, REG_PRIORITY_HIGH - 1, call);
        CHECK(calls == std::vector<int>{ 3, 2 });
        registry.PassRange(REG_PRIORITY_INVALID + 1, REG_PRIORITY_NORMAL - 1, call);
        CHECK(calls == std::vector<int>{ 3, 2, 1 });
        registry.PassEnd(call);
        CHECK(calls == std::vector<int>{ 3, 2, 1, 4 }); // добавленный за проход - после всех, как в Process

        calls.clear();
        registry.Process();
        CHECK(calls == std::vector<int>{ 3, 4, 2, 1 });
    }
}

namespace
{
struct event_record
{
    int receiver;
    EVENT event;
    u64 p1, p2;
};

struct event_receiver : IEventReceiver
{
    std::vector<event_record>& log;
    int number;
    std::function<void(EVENT)> action;

    event_receiver(std::vector<event_record>& shared, int id) : log(shared), number(id) {}

    void OnEvent(EVENT event, u64 p1, u64 p2) override
    {
        log.push_back({ number, event, p1, p2 });
        if (action)
            action(event);
    }
};

std::vector<int> receivers(const std::vector<event_record>& log)
{
    std::vector<int> result;
    for (const event_record& record : log)
        result.push_back(record.receiver);
    return result;
}
} // namespace

TEST_SUITE("engine_events")
{
    TEST_CASE("a named event reaches its receivers with both parameters; names ignore case")
    {
        std::vector<event_record> log;
        event_receiver first(log, 1), second(log, 2);
        CEventAPI events;

        EVENT start = events.Handler_Attach("TEST:start", &first);
        EVENT same = events.Handler_Attach("test:START", &second);
        REQUIRE(start != nullptr);
        CHECK(same == start); // одно событие на имя

        events.Signal(start, 11, 22);
        REQUIRE(log.size() == 2);
        CHECK(log[0].receiver == 1);
        CHECK(log[0].event == start);
        CHECK(log[0].p1 == 11);
        CHECK(log[0].p2 == 22);
        CHECK(log[1].receiver == 2);

        log.clear();
        events.Signal("Test:Start", 5); // по имени
        CHECK(receivers(log) == std::vector<int>{ 1, 2 });
        CHECK(log[0].p1 == 5);
        CHECK(log[0].p2 == 0);

        log.clear();
        events.Signal("TEST:nobody", 1, 2); // событие без получателей - никому
        CHECK(log.empty());

        events.Handler_Detach(same, &second);
        events.Signal("TEST:start");
        CHECK(receivers(log) == std::vector<int>{ 1 });
        events.Handler_Detach(start, &first);
        CHECK(start == nullptr); // последний получатель ушёл - события больше нет, указатель обнулён
        log.clear();
        events.Signal("TEST:start");
        CHECK(log.empty());
        events.Handler_Detach(start, &first); // повторное снятие с обнулённым указателем - ничего
    }

    TEST_CASE("a deferred event waits for the frame")
    {
        std::vector<event_record> log;
        event_receiver receiver(log, 1);
        CEventAPI events;
        EVENT quit = events.Handler_Attach("TEST:quit", &receiver);
        EVENT load = events.Handler_Attach("TEST:load", &receiver);

        CHECK_FALSE(events.Peek("TEST:quit"));
        events.Defer("TEST:quit", 7);
        events.Defer(load, 8, 9);
        events.Defer("test:quit", 10);
        CHECK(log.empty());
        CHECK(events.Peek("TEST:quit")); // отложенное событие видно заранее
        CHECK(events.Peek("test:load"));
        CHECK_FALSE(events.Peek("TEST:other"));

        events.OnFrame();
        REQUIRE(log.size() == 3); // в порядке постановки
        CHECK(log[0].event == quit);
        CHECK(log[0].p1 == 7);
        CHECK(log[1].event == load);
        CHECK(log[1].p2 == 9);
        CHECK(log[2].p1 == 10);
        CHECK_FALSE(events.Peek("TEST:quit"));

        events.OnFrame(); // второй раз не доставляется
        CHECK(log.size() == 3);

        events.Handler_Detach(quit, &receiver);
        events.Handler_Detach(load, &receiver);
    }

    TEST_CASE("a receiver attached twice gets the event once but must detach twice")
    {
        std::vector<event_record> log;
        event_receiver receiver(log, 1);
        CEventAPI events;
        EVENT first = events.Handler_Attach("TEST:twice", &receiver);
        EVENT second = events.Handler_Attach("TEST:twice", &receiver);
        events.Signal(first);
        CHECK(log.size() == 1);

        events.Handler_Detach(first, &receiver);
        CHECK(first != nullptr); // вторая ссылка ещё держит событие...
        log.clear();
        events.Signal("TEST:twice");
        CHECK(log.empty()); // ...но получатель снят уже первым вызовом
        events.Handler_Detach(second, &receiver);
        CHECK(second == nullptr);
    }

    TEST_CASE("a receiver may detach itself while handling the event")
    {
        // net1435: было - список получателей обходился по номерам прямо во время вызовов: получатель, снявший себя
        // в обработчике, сдвигал список, и следующий за ним событие пропускал; а если снимался последний получатель,
        // событие удалялось прямо под обходом.
        std::vector<event_record> log;
        event_receiver first(log, 1), second(log, 2), third(log, 3);
        CEventAPI events;
        EVENT e1 = events.Handler_Attach("TEST:self", &first);
        EVENT e2 = events.Handler_Attach("TEST:self", &second);
        EVENT e3 = events.Handler_Attach("TEST:self", &third);

        first.action = [&](EVENT)
        {
            events.Handler_Detach(e1, &first);
        };
        events.Signal("TEST:self");
        CHECK(receivers(log) == std::vector<int>{ 1, 2, 3 }); // соседи событие не пропустили

        log.clear();
        events.Signal("TEST:self");
        CHECK(receivers(log) == std::vector<int>{ 2, 3 });

        // получатель снимает другого, ещё не вызванного: тот в этой рассылке уже не зовётся
        log.clear();
        second.action = [&](EVENT)
        {
            events.Handler_Detach(e3, &third);
        };
        events.Signal("TEST:self");
        CHECK(receivers(log) == std::vector<int>{ 2 });

        // последний получатель снимает себя: событие исчезает, рассылка заканчивается без обращения к удалённому
        log.clear();
        second.action = [&](EVENT)
        {
            events.Handler_Detach(e2, &second);
        };
        events.Signal("TEST:self");
        CHECK(receivers(log) == std::vector<int>{ 2 });
        // как есть: указатель e2 у получателя при этом не обнуляется - на время рассылки событие держит сама
        // рассылка, и удаляется оно уже после возврата из обработчика
        log.clear();
        events.Signal("TEST:self");
        CHECK(log.empty());
    }
}
