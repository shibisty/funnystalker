#pragma once
// mm1 (doc/library_plan.md LW1): разбор JSON для заголовков файлов библиотеки мувимейкера (doc/formats/world_format.md).
//
// Заголовок каждого файла мира версии 0 - небольшой JSON в чанке 1. Здесь ровно то, что для него нужно: значение
// (число, строка, булево, null, массив, объект) и разбор из памяти. Только стандартная библиотека; не для больших
// документов (cells.json целого мира - 20 тысяч коротких записей, разбирается за миллисекунды).
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xray::library
{
struct Json
{
    enum class Type : std::uint8_t
    {
        Nil,
        Flag,
        Number,
        Text,
        Array,
        Object
    };
    Type type = Type::Nil;
    bool truth = false;
    double number = 0.0;
    std::string text;
    std::vector<Json> array;
    std::vector<std::string> keys; // объект: ключи и значения рядом, в порядке файла
    std::vector<Json> values;

    static const Json& null()
    {
        static const Json n;
        return n;
    }

    bool is_null() const
    {
        return type == Type::Nil;
    }

    bool is_array() const
    {
        return type == Type::Array;
    }

    bool is_object() const
    {
        return type == Type::Object;
    }

    std::size_t size() const
    {
        return type == Type::Array ? array.size() : (type == Type::Object ? keys.size() : 0);
    }

    // ключа нет или значение не объект - null(): цепочки вида j["a"]["b"].num() не падают
    const Json& operator[](std::string_view key) const
    {
        if (type == Type::Object)
            for (std::size_t i = 0; i < keys.size(); ++i)
                if (keys[i] == key)
                    return values[i];
        return null();
    }

    const Json& operator[](std::size_t i) const
    {
        return (type == Type::Array && i < array.size()) ? array[i] : null();
    }

    double num(double def = 0.0) const
    {
        return type == Type::Number ? number : (type == Type::Flag ? (truth ? 1.0 : 0.0) : def);
    }

    // целое: число вне int64 (испорченный файл) - def, а не неопределённое приведение
    std::int64_t integer(std::int64_t def = 0) const
    {
        return (type == Type::Number && number > -9.0e18 && number < 9.0e18) ? static_cast<std::int64_t>(number) : def;
    }

    bool flag(bool def = false) const
    {
        return type == Type::Flag ? truth : (type == Type::Number ? number != 0.0 : def);
    }

    const std::string& str() const
    {
        static const std::string empty;
        return type == Type::Text ? text : empty;
    }
};

namespace detail
{
struct JsonReader
{
    const char* p;
    const char* end;
    int depth = 0;

    void ws()
    {
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t'))
            ++p;
    }

    static void utf8(std::string& out, std::uint32_t c)
    {
        if (c < 0x80)
            out += static_cast<char>(c);
        else if (c < 0x800)
        {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
        else if (c < 0x10000)
        {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
        else
        {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }

    bool hex4(std::uint32_t& v)
    {
        if (end - p < 4)
            return false;
        v = 0;
        for (int i = 0; i < 4; ++i)
        {
            const char c = *p++;
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= static_cast<std::uint32_t>(c - 'A' + 10);
            else
                return false;
        }
        return true;
    }

    bool text(std::string& out)
    {
        if (p >= end || *p != '"')
            return false;
        ++p;
        while (p < end && *p != '"')
        {
            if (*p != '\\')
            {
                out += *p++;
                continue;
            }
            if (++p >= end)
                return false;
            const char c = *p++;
            switch (c)
            {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u':
            {
                std::uint32_t v = 0, lo = 0;
                if (!hex4(v))
                    return false;
                if (v >= 0xD800 && v < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u')
                {
                    p += 2;
                    if (!hex4(lo))
                        return false;
                    v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
                }
                utf8(out, v);
                break;
            }
            default: out += c; // \" \\ \/
            }
        }
        if (p >= end)
            return false;
        ++p;
        return true;
    }

    bool value(Json& out)
    {
        ws();
        if (p >= end || ++depth > 64)
            return false;
        bool ok = false;
        const char c = *p;
        if (c == '{')
        {
            ++p;
            out.type = Json::Type::Object;
            ws();
            ok = true;
            if (p < end && *p == '}')
                ++p;
            else
                for (;;)
                {
                    ws();
                    std::string key;
                    Json v;
                    if (!text(key))
                        return false;
                    ws();
                    if (p >= end || *p++ != ':' || !value(v))
                        return false;
                    out.keys.push_back(std::move(key));
                    out.values.push_back(std::move(v));
                    ws();
                    if (p < end && *p == ',')
                    {
                        ++p;
                        continue;
                    }
                    if (p >= end || *p++ != '}')
                        return false;
                    break;
                }
        }
        else if (c == '[')
        {
            ++p;
            out.type = Json::Type::Array;
            ws();
            ok = true;
            if (p < end && *p == ']')
                ++p;
            else
                for (;;)
                {
                    Json v;
                    if (!value(v))
                        return false;
                    out.array.push_back(std::move(v));
                    ws();
                    if (p < end && *p == ',')
                    {
                        ++p;
                        continue;
                    }
                    if (p >= end || *p++ != ']')
                        return false;
                    break;
                }
        }
        else if (c == '"')
        {
            out.type = Json::Type::Text;
            ok = text(out.text);
        }
        else if (end - p >= 4 && std::string_view(p, 4) == "true")
        {
            out.type = Json::Type::Flag;
            out.truth = true;
            p += 4;
            ok = true;
        }
        else if (end - p >= 5 && std::string_view(p, 5) == "false")
        {
            out.type = Json::Type::Flag;
            p += 5;
            ok = true;
        }
        else if (end - p >= 4 && std::string_view(p, 4) == "null")
        {
            p += 4;
            ok = true;
        }
        else
        {
            const char* s = p;
            while (p < end && ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '.' || *p == 'e' || *p == 'E'))
                ++p;
            if (p == s)
                return false;
            const std::string num(s, static_cast<std::size_t>(p - s));
            char* stop = nullptr;
            out.number = std::strtod(num.c_str(), &stop);
            out.type = Json::Type::Number;
            ok = stop && *stop == 0;
        }
        --depth;
        return ok;
    }
};
} // namespace detail

// Разбор документа целиком. false - текст не JSON (out при этом не определён).
inline bool parse_json(std::string_view text, Json& out)
{
    detail::JsonReader r{ text.data(), text.data() + text.size() };
    out = Json();
    if (!r.value(out))
        return false;
    r.ws();
    return r.p == r.end;
}
} // namespace xray::library
