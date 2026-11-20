#pragma once
#include "Core/xrCore/common/xr_vector.h"

// messages
constexpr int REG_PRIORITY_LOW = 0x11111111;
constexpr int REG_PRIORITY_NORMAL = 0x22222222;
constexpr int REG_PRIORITY_HIGH = 0x33333333;
constexpr int REG_PRIORITY_CAPTURE = 0x7fffffff;
constexpr int REG_PRIORITY_INVALID = std::numeric_limits<int>::lowest();

#define DECLARE_MESSAGE(name)\
struct pure##name\
{\
    virtual void On##name() = 0;\
    static ICF void __fastcall OnPure(pure##name* self) { self->On##name(); }\
}

DECLARE_MESSAGE(Frame); // XXX: rename to FrameStart
DECLARE_MESSAGE(FrameEnd);
DECLARE_MESSAGE(Render);
DECLARE_MESSAGE(AppActivate);
DECLARE_MESSAGE(AppDeactivate);
DECLARE_MESSAGE(AppStart);
DECLARE_MESSAGE(AppEnd);
DECLARE_MESSAGE(DeviceReset);
DECLARE_MESSAGE(UIReset);

template<class T>
class MessageRegistry
{
    struct MessageObject
    {
        T* Object;
        int Prio;
    };

    xr_vector<MessageObject> messages;
    bool changed, inProcess;
    size_t passSize{}; // net401: проход по стадиям - длина отсортированной части в начале прохода
    bool passCapture{};

public:
    MessageRegistry() : changed(false), inProcess(false) {}

    void Clear() { messages.clear(); }

    constexpr void Add(T* object, const int priority = REG_PRIORITY_NORMAL)
    {
        Add({ object, priority });
    }

    void Add(MessageObject&& newMessage)
    {
#ifdef DEBUG
        VERIFY(newMessage.Object);
        VERIFY(newMessage.Prio != REG_PRIORITY_INVALID);

        // Verify that we don't already have the same object with valid priority
        for (size_t i = 0; i < messages.size(); ++i)
        {
            auto& message = messages[i];
            VERIFY(!(message.Prio != REG_PRIORITY_INVALID && message.Object == newMessage.Object));
        }
#endif
        messages.emplace_back(newMessage);

        if (inProcess)
            changed = true;
        else
            Resort();
    }

    void Remove(T* object)
    {
        for (size_t i = 0; i < messages.size(); ++i)
        {
            auto& message = messages[i];
            if (message.Object == object)
                message.Prio = REG_PRIORITY_INVALID;
        }

        if (inProcess)
            changed = true;
        else
            Resort();
    }

    void Process()
    {
        if (messages.empty())
            return;

        inProcess = true;

        if (messages[0].Prio == REG_PRIORITY_CAPTURE)
            messages[0].Object->OnPure(messages[0].Object);
        else
        {
            for (size_t i = 0; i < messages.size(); ++i)
            {
                const auto& message = messages[i];
                if (message.Prio != REG_PRIORITY_INVALID)
                    message.Object->OnPure(message.Object);
            }
        }

        if (changed)
            Resort();

        inProcess = false;
    }

    // net224: как Process, но каждый вызов - через fn(object): перепись кадра
    // (-frame_diag, xrCore/frame_census.h) меряет каждого подписчика отдельно.
    template <class Fn>
    void ProcessWith(Fn&& fn)
    {
        if (messages.empty())
            return;
        inProcess = true;
        if (messages[0].Prio == REG_PRIORITY_CAPTURE)
            fn(messages[0].Object);
        else
        {
            for (size_t i = 0; i < messages.size(); ++i)
            {
                if (messages[i].Prio == REG_PRIORITY_INVALID)
                    continue;
                T* object = messages[i].Object; // fn может добавить подписчика - вектор переедет
                fn(object);
            }
        }
        if (changed)
            Resort();
        inProcess = false;
    }
    // net401 (T1, doc/threads_plan.md): один проход Process, разрезанный на стадии графа кадра по
    // диапазонам приоритета. Порядок вызовов - как у Process: отсортированная часть по диапазонам подряд
    // (вызывающий идёт от старших приоритетов к младшим и покрывает все), добавленные за проход - в PassEnd.
    // Захват (REG_PRIORITY_CAPTURE первым) - как у Process: зовётся только он, в своём диапазоне.
    void PassBegin()
    {
        inProcess = true;
        passSize = messages.size();
        passCapture = !messages.empty() && messages[0].Prio == REG_PRIORITY_CAPTURE;
    }

    // [prio_min, prio_max] включительно
    template <class Fn>
    void PassRange(int prio_min, int prio_max, Fn&& fn)
    {
        if (passCapture)
        {
            if (prio_min <= REG_PRIORITY_CAPTURE && REG_PRIORITY_CAPTURE <= prio_max)
                fn(messages[0].Object);
            return;
        }
        for (size_t i = 0; i < passSize && i < messages.size(); ++i)
        {
            const int prio = messages[i].Prio;
            if (prio == REG_PRIORITY_INVALID || prio < prio_min || prio > prio_max)
                continue;
            T* object = messages[i].Object; // fn может добавить подписчика - вектор переедет
            fn(object);
        }
    }

    // добавленные за проход (как в конце цикла Process), затем пересортировка
    template <class Fn>
    void PassEnd(Fn&& fn)
    {
        if (!passCapture)
        {
            for (size_t i = passSize; i < messages.size(); ++i)
            {
                if (messages[i].Prio == REG_PRIORITY_INVALID)
                    continue;
                T* object = messages[i].Object;
                fn(object);
            }
        }
        if (changed)
            Resort();
        inProcess = false;
        passSize = 0;
        passCapture = false;
    }

    void Resort()
    {
        if (!messages.empty()) {
            // net1435: stable_sort - подписчики одного приоритета остаются в порядке регистрации. std::sort порядок
            // равных не сохраняет: при нескольких десятках подписчиков он менялся после любого Add/Remove.
            std::stable_sort(std::begin(messages), std::end(messages),
                [](const auto& a, const auto& b) { return a.Prio > b.Prio; });
        }

        while (!messages.empty() && messages.back().Prio == REG_PRIORITY_INVALID)
            messages.pop_back();

        if (messages.empty())
            messages.shrink_to_fit();

        changed = false;
    }
};
