#pragma once
// net186 (R1, doc/refactor_mp.md §5.2): кодек сообщений модели 17a.
//
// Сообщение описывает свои поля одной функцией
//
//     template <class Ar> void serialize(Ar& ar) { ar(object, flags, list<u8>(lines, max_lines)); }
//
// и ею же пишется (Writer), читается (Reader) и измеряется (Sizer): порядок и
// ширина полей на двух сторонах совпадают по построению.
//
// Reader не доверяет пакету: каждое чтение проверяет остаток, строка должна
// кончаться нулём внутри пакета, число элементов списка - не больше заявленного
// предела, значение перечисления - допустимое (wire_valid). Первая ошибка
// выключает чтение до конца сообщения; read() возвращает false, и сообщение
// целиком отбрасывается. Лишние байты после сообщения - тоже ошибка
// (асимметрия записи и чтения видна сразу, а не мусором в полях).
//
// Writer не выходит за NET_PacketSizeLimit и при ошибке откатывает пакет к
// началу сообщения; write() возвращает false - такое сообщение не отправляют.
// net193 (R5): те же сообщения - в вектор байт и из байт (encode/decode):
// разделы ПДА больше пакета.
#ifdef _MSC_VER
#    pragma warning(push, 2)
#endif
#include "Core/xrCore/net_utils.h"
#include "Core/xrCore/xrCore.h"
#ifdef _MSC_VER
#    pragma warning(pop)
#endif

#include <concepts>
#include <cstring>
#include <limits>
#include <type_traits>
#include <utility>

namespace mp::protocol
{
// Перечисление в пакете: значение из сети проверяется функцией wire_valid(E),
// найденной по ADL рядом с перечислением. Нет функции - не соберётся.
template <class E>
concept WireEnum = std::is_enum_v<E> && requires(E e)
{
    { wire_valid(e) }->std::same_as<bool>;
};

// Числа - только фиксированной ширины (как их пишет NET_Packet).
template <class T>
concept WireScalar = std::same_as<T, u8> ||
    std::same_as<T, u16> ||
    std::same_as<T, u32> ||
    std::same_as<T, u64> ||
    std::same_as<T, s8> ||
    std::same_as<T, s16> ||
    std::same_as<T, s32> ||
    std::same_as<T, s64> ||
    std::same_as<T, float>;

// Список: [Count n][n элементов], n <= max (и влезает в Count).
template <class Count, class Vec>
struct ListRef
{
    Vec& items;
    u32 max;
};

template <class Count, class T>
[[nodiscard]] ListRef<Count, xr_vector<T>> list(xr_vector<T>& items, u32 max) noexcept
{
    static_assert(WireScalar<Count> && std::is_unsigned_v<Count>, "list count must be an unsigned scalar");
    return { items, max };
}

// Сырые байты: [Count n][n байт], n <= max.
template <class Count>
struct BytesRef
{
    xr_vector<u8>& bytes;
    u32 max;
};

template <class Count>
[[nodiscard]] BytesRef<Count> bytes(xr_vector<u8>& data, u32 max) noexcept
{
    static_assert(WireScalar<Count> && std::is_unsigned_v<Count>, "bytes count must be an unsigned scalar");
    return { data, max };
}

template <class Count>
[[nodiscard]] constexpr bool count_fits(size_t n, u32 max) noexcept
{
    return n <= max && n <= (std::numeric_limits<Count>::max)();
}

// ------------------------------------------------------------------ Writer

// Куда пишет Writer. net193 (R5): кроме пакета - вектор байт (разделы ПДА
// больше пакета, их режут на куски уже готовыми байтами).
struct PacketOut
{
    NET_Packet& packet;
    u32 start;

    explicit PacketOut(NET_Packet& p) noexcept : packet(p), start(p.B.count) {}

    // NET_Packet::w: B.count + size < NET_PacketSizeLimit.
    [[nodiscard]] bool put(const void* data, u32 size)
    {
        if (size >= NET_PacketSizeLimit - packet.B.count)
            return false;
        packet.w(data, size);
        return true;
    }

    void rollback() noexcept
    {
        packet.B.count = start;
    }
};

struct BytesOut
{
    xr_vector<u8>& out;
    size_t start;

    explicit BytesOut(xr_vector<u8>& o) noexcept : out(o), start(o.size()) {}

    [[nodiscard]] bool put(const void* data, u32 size)
    {
        const u8* p = static_cast<const u8*>(data);
        out.insert(out.end(), p, p + size);
        return true;
    }

    void rollback() noexcept
    {
        out.resize(start);
    }
};

template <class Out>
class BasicWriter
{
public:
    static constexpr bool reading = false;

    template <class Target>
    explicit BasicWriter(Target& target) noexcept : m_out(target)
    {}

    template <class... T>
    void operator()(const T&... values)
    {
        (put(values), ...);
    }

    // Проверка в serialize (например, недопустимая операция при записи).
    void fail() noexcept
    {
        m_ok = false;
    }

    [[nodiscard]] bool ok() const noexcept
    {
        return m_ok;
    }

    // Ошибка: пакет (вектор) - как до начала сообщения.
    void rollback_on_failure() noexcept
    {
        if (!m_ok)
            m_out.rollback();
    }

private:
    template <class T>
    void put(const T& value)
    {
        if constexpr (std::same_as<T, bool>)
        {
            const u8 b = static_cast<u8>(value ? 1 : 0);
            raw(&b, 1);
        }
        else if constexpr (std::is_enum_v<T>)
        {
            static_assert(WireEnum<T>, "enum in a message needs wire_valid(E) next to it");
            if (!wire_valid(value))
                m_ok = false;
            put(static_cast<std::underlying_type_t<T>>(value));
        }
        else if constexpr (WireScalar<T>)
            raw(&value, sizeof(T));
        else if constexpr (std::same_as<T, Fvector>)
            raw(&value, sizeof(Fvector));
        else if constexpr (std::same_as<T, shared_str>)
        {
            pcstr s = value.c_str();
            if (!s)
                s = "";
            raw(s, u32(std::strlen(s) + 1));
        }
        else
            const_cast<T&>(value).serialize(*this); // Writer поля только читает
    }

    template <class Count, class Vec>
    void put(const ListRef<Count, Vec>& l)
    {
        if (!count_fits<Count>(l.items.size(), l.max))
        {
            m_ok = false;
            return;
        }
        put(static_cast<Count>(l.items.size()));
        for (const auto& item : l.items)
            put(item);
    }

    template <class Count>
    void put(const BytesRef<Count>& b)
    {
        if (!count_fits<Count>(b.bytes.size(), b.max))
        {
            m_ok = false;
            return;
        }
        put(static_cast<Count>(b.bytes.size()));
        if (!b.bytes.empty())
            raw(b.bytes.data(), u32(b.bytes.size()));
    }

    void raw(const void* data, u32 size)
    {
        if (m_ok && !m_out.put(data, size))
            m_ok = false;
    }

    Out m_out;
    bool m_ok{ true };
};

using Writer = BasicWriter<PacketOut>;
using BytesWriter = BasicWriter<BytesOut>;

// ------------------------------------------------------------------ Reader

// Откуда читает Reader: пакет или байты (раздел ПДА).
struct PacketIn
{
    NET_Packet& packet;

    explicit PacketIn(NET_Packet& p) noexcept : packet(p) {}

    [[nodiscard]] u32 left() const noexcept
    {
        return packet.r_pos < packet.B.count ? packet.B.count - packet.r_pos : 0;
    }

    [[nodiscard]] const u8* cursor() const noexcept
    {
        return &packet.B.data[packet.r_pos];
    }

    void read(void* data, u32 size)
    {
        packet.r(data, size);
    }

    void skip(u32 size)
    {
        packet.r_advance(size);
    }
};

struct BytesIn
{
    const u8* data;
    u32 size;
    u32 pos{ 0 };

    BytesIn(const u8* d, u32 s) noexcept : data(d), size(s) {}

    [[nodiscard]] u32 left() const noexcept
    {
        return size - pos;
    }

    [[nodiscard]] const u8* cursor() const noexcept
    {
        return data + pos;
    }

    void read(void* out, u32 n)
    {
        std::memcpy(out, data + pos, n);
        pos += n;
    }

    void skip(u32 n)
    {
        pos += n;
    }
};

template <class In>
class BasicReader
{
public:
    static constexpr bool reading = true;

    template <class... Source>
    explicit BasicReader(Source&&... source) noexcept : m_in(std::forward<Source>(source)...)
    {}

    // Всё прочитано до конца.
    [[nodiscard]] bool at_end() const noexcept
    {
        return m_in.left() == 0;
    }

    template <class... T>
    void operator()(T&&... values)
    {
        (get(std::forward<T>(values)), ...);
    }

    // Проверка в serialize: прочитанное недопустимо (сочетание полей и т.п.).
    void fail() noexcept
    {
        m_ok = false;
    }

    [[nodiscard]] bool ok() const noexcept
    {
        return m_ok;
    }

private:
    [[nodiscard]] u32 left() const noexcept
    {
        return m_in.left();
    }

    template <class T>
    void get(T& value)
    {
        if constexpr (std::same_as<T, bool>)
        {
            u8 b = 0;
            raw(&b, 1);
            value = b != 0;
        }
        else if constexpr (std::is_enum_v<T>)
        {
            static_assert(WireEnum<T>, "enum in a message needs wire_valid(E) next to it");
            std::underlying_type_t<T> u{};
            get(u);
            value = static_cast<T>(u);
            if (m_ok && !wire_valid(value))
                m_ok = false;
        }
        else if constexpr (WireScalar<T>)
            raw(&value, sizeof(T));
        else if constexpr (std::same_as<T, Fvector>)
            raw(&value, sizeof(Fvector));
        else if constexpr (std::same_as<T, shared_str>)
            string(value);
        else
            value.serialize(*this);
    }

    template <class Count, class Vec>
    void get(ListRef<Count, Vec> l)
    {
        Count n{};
        get(n);
        if (!m_ok)
            return;
        if (!count_fits<Count>(n, l.max))
        {
            m_ok = false;
            return;
        }
        l.items.clear();
        l.items.resize(n);
        for (auto& item : l.items)
        {
            get(item);
            if (!m_ok)
                return;
        }
    }

    template <class Count>
    void get(BytesRef<Count> b)
    {
        Count n{};
        get(n);
        if (!m_ok)
            return;
        if (!count_fits<Count>(n, b.max) || n > left())
        {
            m_ok = false;
            return;
        }
        b.bytes.resize(n);
        if (n)
            raw(b.bytes.data(), u32(n));
    }

    void string(shared_str& value)
    {
        if (!m_ok)
            return;
        const u32 n = left();
        const char* s = reinterpret_cast<const char*>(m_in.cursor());
        const void* zero = n ? std::memchr(s, 0, n) : nullptr;
        if (!zero)
        {
            m_ok = false;
            return;
        }
        const u32 size = u32(static_cast<const char*>(zero) - s) + 1;
        value = s;
        m_in.skip(size);
    }

    void raw(void* data, u32 size)
    {
        if (!m_ok)
            return;
        if (size > left())
        {
            m_ok = false;
            return;
        }
        m_in.read(data, size);
    }

    In m_in;
    bool m_ok{ true };
};

using Reader = BasicReader<PacketIn>;
using BytesReader = BasicReader<BytesIn>;

// ------------------------------------------------------------------ Sizer

// Сколько байт займёт сообщение (или его часть) - без пакета.
class Sizer
{
public:
    static constexpr bool reading = false;

    template <class... T>
    void operator()(const T&... values)
    {
        (put(values), ...);
    }

    void fail() noexcept
    {
        m_ok = false;
    }

    [[nodiscard]] bool ok() const noexcept
    {
        return m_ok;
    }

    [[nodiscard]] u32 size() const noexcept
    {
        return m_size;
    }

private:
    template <class T>
    void put(const T& value)
    {
        if constexpr (std::same_as<T, bool>)
            m_size += 1;
        else if constexpr (std::is_enum_v<T>)
        {
            static_assert(WireEnum<T>, "enum in a message needs wire_valid(E) next to it");
            if (!wire_valid(value))
                m_ok = false;
            m_size += u32(sizeof(std::underlying_type_t<T>));
        }
        else if constexpr (WireScalar<T>)
            m_size += u32(sizeof(T));
        else if constexpr (std::same_as<T, Fvector>)
            m_size += u32(sizeof(Fvector));
        else if constexpr (std::same_as<T, shared_str>)
            m_size += u32(value.c_str() ? std::strlen(value.c_str()) : 0) + 1;
        else
            const_cast<T&>(value).serialize(*this);
    }

    template <class Count, class Vec>
    void put(const ListRef<Count, Vec>& l)
    {
        if (!count_fits<Count>(l.items.size(), l.max))
            m_ok = false;
        m_size += u32(sizeof(Count));
        for (const auto& item : l.items)
            put(item);
    }

    template <class Count>
    void put(const BytesRef<Count>& b)
    {
        if (!count_fits<Count>(b.bytes.size(), b.max))
            m_ok = false;
        m_size += u32(sizeof(Count) + b.bytes.size());
    }

    u32 m_size{ 0 };
    bool m_ok{ true };
};

// ------------------------------------------------------------------ API

template <class M>
concept Serializable = std::is_default_constructible_v<M> && requires(M & m, Writer& w, Reader& r, Sizer& s, BytesWriter& bw, BytesReader& br)
{
    m.serialize(w);
    m.serialize(r);
    m.serialize(s);
    m.serialize(bw);
    m.serialize(br);
};

// Дописать сообщение в пакет (после заголовка события). false - не записано,
// пакет как до вызова.
template <Serializable M>
[[nodiscard]] bool write(NET_Packet& packet, const M& message)
{
    Writer w(packet);
    const_cast<M&>(message).serialize(w);
    w.rollback_on_failure();
    return w.ok();
}

// Прочитать сообщение до конца пакета. false - пакет повреждён или не того
// типа; message тогда не использовать.
template <Serializable M>
[[nodiscard]] bool read(NET_Packet& packet, M& message)
{
    Reader r(packet);
    message.serialize(r);
    return r.ok() && packet.r_pos == packet.B.count;
}

// net193: сообщение (раздел ПДА) - в конец вектора байт, без предела пакета.
template <Serializable M>
[[nodiscard]] bool encode(const M& message, xr_vector<u8>& out)
{
    BytesWriter w(out);
    const_cast<M&>(message).serialize(w);
    w.rollback_on_failure();
    return w.ok();
}

// net193: сообщение из байт; все байты должны уйти на него.
template <Serializable M>
[[nodiscard]] bool decode(const u8* data, u32 size, M& message)
{
    BytesReader r(data, size);
    message.serialize(r);
    return r.ok() && r.at_end();
}

// Размер в байтах; 0 - сообщение нельзя записать (превышен предел списка,
// недопустимое значение).
template <class M>
[[nodiscard]] u32 encoded_size(const M& message)
{
    Sizer s;
    const_cast<M&>(message).serialize(s);
    return s.ok() ? s.size() : 0;
}
} // namespace mp::protocol
