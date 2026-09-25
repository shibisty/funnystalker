////////////////////////////////////////////////////////////////////////////
//	Module 		: transport.h
//	Created 	: 08.09.2026
//	Description : Транспорт: два канала поверх одного соединения
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <cstdint>
#include <cstddef>

// Заголовок намеренно не включает xrCore. Транспорт не должен знать движок:
// это держит границу честной, и его можно проверять отдельно от игры
// (net175: вместо удалённого стенда из двух процессов - loopback-тест
// клиент<->сервер в одном процессе в xrTests, этап R0).

// Шаг 7 карты. Слой заменяет самодельный multipacket-слой xrNetServer (~4400
// строк) на Valve GameNetworkingSockets. Смысл замены не в производительности:
// надёжная доставка поверх UDP с управлением перегрузкой - это то, что мы как
// раз перестаём писать сами.
//
// Интерфейс намеренно узкий. Он должен закрывать ровно то, что нужно целевой
// модели, и ничего сверх: поток ключевых кадров вниз, дискретные события в обе
// стороны, ввод игрока вверх. Всё остальное - дело кодека шага 8, а не
// транспорта.
namespace transport
{
// Два канала, и разделение диктует модель, а не вкус.
//
// unreliable - поток ключевых кадров позы. Потеря лечится следующим кадром и
//   экстраполяцией на клиенте, а повтор вреден: он доставляет устаревшую позу.
//   Отсюда же NoNagle - склеивать кадры позы бессмысленно, они устаревают
//   быстрее, чем накопится пакет.
//
// reliable - появление и исчезновение объектов, смены дискретного состояния
//   (оружие в руках, поза в укрытии, бросок), команды. Пропуск такого сообщения
//   ломает картину до следующей полной сверки, поэтому доставка обязательна.
enum class channel : std::uint8_t
{
    unreliable = 0,
    reliable = 1,
};

using peer_id = std::uint32_t;
constexpr peer_id invalid_peer = 0;

// То, чем измеряется признак приёмки шага: RTT и потери. Берётся у транспорта,
// а не считается самостоятельно - GNS ведёт эту статистику по построению, и
// свой счётчик рядом с чужим давал бы два числа об одном и том же.
struct stats
{
    int ping_ms{ -1 };

    // Доля дошедших в порядке, 0..1. local - как видим мы, remote - как видит
    // тот конец. Различие важно: односторонняя потеря выглядит по-разному с
    // двух сторон, и без обоих чисел непонятно, чей канал плох.
    float quality_local{ 0.f };
    float quality_remote{ 0.f };

    float out_packets_per_sec{ 0.f };
    float out_bytes_per_sec{ 0.f };
    float in_packets_per_sec{ 0.f };
    float in_bytes_per_sec{ 0.f };

    // Сколько байт ждёт отправки. Растущая очередь - признак, что кодек
    // производит больше, чем канал уносит, и увидеть это надо раньше, чем
    // задержка станет заметной глазом.
    int pending_unreliable{ 0 };
    int pending_reliable{ 0 };
};

// Полученное сообщение. Буфер принадлежит транспорту и живёт до release();
// копии не делается сознательно - на потоке кадров лишнее копирование
// пришлось бы вычитать из бюджета шага 8.
struct message
{
    peer_id from{ invalid_peer };
    const void* data{ nullptr };
    std::uint32_t size{ 0 };
    channel via{ channel::unreliable };
    std::uint64_t receive_time_us{ 0 };

    void* internal{ nullptr };
};

enum class peer_event : std::uint8_t
{
    connected,
    disconnected,
};

using peer_callback = void (*)(peer_id peer, peer_event event, const char* reason, void* context);

class host
{
public:
    virtual ~host() = default;

    virtual bool listen(std::uint16_t port) = 0;
    virtual peer_id connect(const char* address, std::uint16_t port) = 0;
    virtual void disconnect(peer_id peer, const char* reason) = 0;

    virtual bool send(peer_id peer, channel via, const void* data, std::uint32_t size) = 0;

    // Забрать пришедшее. Каждое сообщение возвращается через release().
    virtual std::uint32_t receive(message* out, std::uint32_t max_messages) = 0;
    virtual void release(message& msg) = 0;

    // Обслужить соединения и разослать события. Зовётся раз в кадр.
    virtual void poll() = 0;

    virtual bool get_stats(peer_id peer, stats& out) const = 0;

    // Адрес пира текстом ("1.2.3.4", без порта) и порт отдельно. Серверу
    // нужен для бана и фильтра по подсети - то, что раньше давал
    // IDirectPlay8Address.
    virtual bool get_address(peer_id peer, char* out, std::uint32_t out_size, std::uint16_t* port) const = 0;

    virtual void set_peer_callback(peer_callback callback, void* context) = 0;
};

// Инициализация библиотеки. Обе функции идемпотентны.
bool initialize(char* error, std::size_t error_size);
void shutdown();

host* create_host();
void destroy_host(host* h);

} // namespace transport
