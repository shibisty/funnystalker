// Чтение чанкового файла X-Ray без xrCore.
//
// Формат простой: подряд идут записи [u32 id][u32 size][size байт]. Старший бит
// id - метка сжатия. Сжатых чанков в .ogf и .omf не встречается, но если такой
// попадётся, мы честно скажем "не умею", а не прочитаем мусор.

#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "xrp_math.h"

namespace xrp
{

constexpr uint32_t COMPRESS_MARK = 1u << 31;

class reader
{
public:
    reader() = default;
    reader(const uint8_t* data, size_t size) : m_data(data), m_size(size) {}

    const uint8_t* data() const { return m_data; }
    size_t size() const { return m_size; }
    size_t tell() const { return m_pos; }
    size_t left() const { return m_pos <= m_size ? m_size - m_pos : 0; }
    bool eof() const { return m_pos >= m_size; }
    bool ok() const { return !m_bad; }

    void seek(size_t p) { m_pos = p; }
    void rewind() { m_pos = 0; }

    // Любое чтение за границей ставит флаг и возвращает нули. Так один битый
    // файл даёт пустую модель, а не падение хоста.
    void advance(size_t n)
    {
        if (n > left())
        {
            m_bad = true;
            m_pos = m_size;
            return;
        }
        m_pos += n;
    }

    bool read(void* dst, size_t n)
    {
        if (n > left())
        {
            m_bad = true;
            if (dst)
                std::memset(dst, 0, n);
            m_pos = m_size;
            return false;
        }
        if (dst)
            std::memcpy(dst, m_data + m_pos, n);
        m_pos += n;
        return true;
    }

    const uint8_t* pointer() const { return m_data + m_pos; }

    uint8_t r_u8() { uint8_t v = 0; read(&v, 1); return v; }
    uint16_t r_u16() { uint16_t v = 0; read(&v, 2); return v; }
    uint32_t r_u32() { uint32_t v = 0; read(&v, 4); return v; }
    int32_t r_s32() { int32_t v = 0; read(&v, 4); return v; }
    float r_float() { float v = 0.f; read(&v, 4); return v; }

    vec3 r_vec3()
    {
        vec3 v{ 0.f, 0.f, 0.f };
        read(&v, sizeof(float) * 3);
        return v;
    }

    std::string r_stringZ()
    {
        std::string s;
        while (!eof())
        {
            const char c = char(m_data[m_pos++]);
            if (!c)
                return s;
            s.push_back(c);
        }
        m_bad = true;
        return s;
    }

    // Найти чанк с начала файла. Возвращает подчитатель на его содержимое;
    // пустой (size==0, ok()==false) - если чанка нет или он сжат.
    bool find_chunk(uint32_t id, reader& out) const
    {
        size_t p = 0;
        while (p + 8 <= m_size)
        {
            uint32_t cid, csize;
            std::memcpy(&cid, m_data + p, 4);
            std::memcpy(&csize, m_data + p + 4, 4);
            p += 8;
            if (csize > m_size - p)
                break; // заголовок врёт - дальше идти незачем
            if ((cid & ~COMPRESS_MARK) == id)
            {
                if (cid & COMPRESS_MARK)
                    return false; // сжатый чанк мы не разжимаем
                out = reader(m_data + p, csize);
                return true;
            }
            p += csize;
        }
        return false;
    }

    bool has_chunk(uint32_t id) const
    {
        reader tmp;
        return find_chunk(id, tmp);
    }

    // Перебрать все чанки верхнего уровня. Нужно для OGF_CHILDREN и OGF_S_MOTIONS,
    // где идентификатор чанка - это порядковый номер, а не имя.
    void enumerate(std::vector<std::pair<uint32_t, reader>>& out) const
    {
        size_t p = 0;
        while (p + 8 <= m_size)
        {
            uint32_t cid, csize;
            std::memcpy(&cid, m_data + p, 4);
            std::memcpy(&csize, m_data + p + 4, 4);
            p += 8;
            if (csize > m_size - p)
                break;
            if (!(cid & COMPRESS_MARK))
                out.emplace_back(cid, reader(m_data + p, csize));
            p += csize;
        }
    }

private:
    const uint8_t* m_data = nullptr;
    size_t m_size = 0;
    size_t m_pos = 0;
    bool m_bad = false;
};

} // namespace xrp
