#pragma once
// mm1 (doc/library_plan.md LW1): чтение библиотеки мувимейкера - архивы rawdata<N>.zstd и папка rawdata поверх них
// (doc/formats/rawdata_archive.md).
//
// Библиотека проекта - папка moviedata_<id>: архивы rawdata<N>.zstd и рядом папка rawdata/ с файлами россыпью.
// Файл ищется сначала в папке, потом в архивах, больший номер первым - как игра ищет файл в gamedata и в .db.
// Архив - правильный поток Zstandard: служебное лежит в пропускаемых кадрах, каждый файл - свой кадр (способ 1),
// общий кадр на несколько мелких (способ 2) или пропускаемый кадр как есть (способ 0). Оглавление - последний
// zstd-кадр, его место - в хвосте (последние 48 байт файла).
// Стандартная библиотека и распаковщик Zstandard (Externals/zstd/zstddeclib.c). Пути - UTF-8.
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "zstd/zstd.h"

namespace xray::library
{
constexpr std::uint32_t archive_head_magic = 0x184D2A50; // пропускаемый кадр: "SMRAWDAT", версия, флаги, имя группы
constexpr std::uint32_t archive_raw_magic = 0x184D2A51;  // пропускаемый кадр: файл как есть (способ 0)
constexpr std::uint32_t archive_tail_magic = 0x184D2A5F; // пропускаемый кадр: "SMRAWEND", место оглавления
constexpr std::uint32_t archive_version = 1;
constexpr std::uint64_t archive_max_file = std::uint64_t(1) << 32; // файл библиотеки больше 4 ГиБ - признак порчи

enum ArchiveMethod : std::uint8_t
{
    ARCHIVE_RAW = 0,   // offset - пропускаемый кадр, файл с offset + 8
    ARCHIVE_FRAME = 1, // offset - zstd-кадр с одним файлом, packed байт
    ARCHIVE_BLOCK = 2  // offset - zstd-кадр с несколькими файлами, файл - size байт с inner распакованного
};

struct ArchiveEntry
{
    std::string path; // от корня библиотеки, через '/', регистр как на диске
    std::uint8_t method = 0;
    std::uint64_t offset = 0;
    std::uint64_t packed = 0;
    std::uint64_t size = 0;
    std::uint64_t inner = 0;
    std::uint32_t crc = 0; // crc32 (zlib) содержимого
};

inline std::uint32_t crc32_ieee(const void* data, std::size_t n, std::uint32_t crc = 0)
{
    static const auto table = []
    {
        std::vector<std::uint32_t> t(256);
        for (std::uint32_t i = 0; i < 256; ++i)
        {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    const auto* p = static_cast<const std::uint8_t*>(data);
    crc = ~crc;
    for (std::size_t i = 0; i < n; ++i)
        crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

// Путь из UTF-8: на Windows имя файла - в широких символах (проект может лежать в папке с кириллицей).
inline std::filesystem::path fs_path(const std::string& utf8)
{
#if defined(__cpp_lib_char8_t)
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
#else
    return std::filesystem::u8path(utf8);
#endif
}

// Имя из пути файловой системы - в UTF-8 (string() под Windows даёт кодовую страницу и бросает на чужих буквах).
inline std::string fs_utf8(const std::filesystem::path& p)
{
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

// Ключ пути: без учёта регистра (ASCII), '\' как '/'.
inline std::string path_key(std::string_view path)
{
    std::string k(path);
    for (char& c : k)
        c = c == '\\' ? '/' : ((c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c);
    return k;
}

class Archive
{
public:
    // Открыть архив и прочитать оглавление. false - не архив библиотеки или он повреждён (причина - в error()).
    bool open(const std::string& file)
    {
        m_file = file;
        m_entries.clear();
        m_index.clear();
        {
            std::lock_guard<std::mutex> lock(m_cache);
            m_blocks.clear();
            m_block_bytes = 0;
        }
        m_unpacked = 0;
        m_in = std::make_unique<std::ifstream>(fs_path(file), std::ios::binary);
        if (!*m_in)
            return fail("cannot open");
        m_in->seekg(0, std::ios::end);
        const std::uint64_t total = static_cast<std::uint64_t>(m_in->tellg());
        std::uint8_t head[8 + 8 + 4 + 4 + 2];
        if (total < sizeof(head) + 48 || !at(0, head, sizeof(head)))
            return fail("too short");
        if (rd32(head) != archive_head_magic || std::memcmp(head + 8, "SMRAWDAT", 8) != 0)
            return fail("no head");
        if (rd32(head + 16) > archive_version)
            return fail("made by a newer version");
        const std::uint16_t name_len = static_cast<std::uint16_t>(head[24] | (head[25] << 8));
        m_group.resize(name_len);
        if (name_len && !at(sizeof(head), m_group.data(), name_len))
            return fail("head is cut short");
        std::uint8_t tail[48];
        if (!at(total - 48, tail, 48) || rd32(tail) != archive_tail_magic || rd32(tail + 4) != 40 || std::memcmp(tail + 8, "SMRAWEND", 8) != 0)
            return fail("no tail (the archive was not finished)");
        const std::uint64_t off = rd64(tail + 16), packed = rd64(tail + 24), size = rd64(tail + 32);
        const std::uint32_t count = rd32(tail + 40), crc = rd32(tail + 44);
        if (off + packed > total || size > (std::uint64_t(1) << 31))
            return fail("bad index place");
        std::vector<std::uint8_t> pk(static_cast<std::size_t>(packed)), raw(static_cast<std::size_t>(size));
        if (!at(off, pk.data(), pk.size()))
            return fail("index is cut short");
        const std::size_t got = ZSTD_decompress(raw.data(), raw.size(), pk.data(), pk.size());
        if (ZSTD_isError(got) || got != raw.size() || crc32_ieee(raw.data(), raw.size()) != crc || raw.size() < 4 || rd32(raw.data()) != count)
            return fail("index is damaged");
        std::size_t p = 4;
        m_entries.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i)
        {
            if (p + 2 > raw.size())
                return fail("index is damaged");
            const std::size_t n = static_cast<std::size_t>(raw[p] | (raw[p + 1] << 8));
            p += 2;
            if (p + n + 37 > raw.size())
                return fail("index is damaged");
            ArchiveEntry e;
            e.path.assign(reinterpret_cast<const char*>(raw.data() + p), n);
            p += n;
            e.method = raw[p];
            e.offset = rd64(raw.data() + p + 1);
            e.packed = rd64(raw.data() + p + 9);
            e.size = rd64(raw.data() + p + 17);
            e.inner = rd64(raw.data() + p + 25);
            e.crc = rd32(raw.data() + p + 33);
            p += 37;
            // запись указывает внутрь файла и не просит памяти больше разумного: иначе оглавление испорчено
            const std::uint64_t body = e.method == ARCHIVE_RAW ? e.size + 8 : e.packed;
            if (e.method > ARCHIVE_BLOCK || e.offset > total || body > total - e.offset || e.size > archive_max_file || e.inner > archive_max_file)
                return fail("index is damaged");
            m_index.emplace(path_key(e.path), m_entries.size());
            m_entries.push_back(std::move(e));
        }
        return true;
    }

    const std::string& file() const
    {
        return m_file;
    }

    const std::string& group() const
    {
        return m_group;
    } // что в архиве: "textures", "extra/<набор>/worlds/zone/props"...

    const std::string& error() const
    {
        return m_error;
    }

    const std::vector<ArchiveEntry>& entries() const
    {
        return m_entries;
    }

    const ArchiveEntry* find(std::string_view path) const
    {
        const auto it = m_index.find(path_key(path));
        return it == m_index.end() ? nullptr : &m_entries[it->second];
    }

    // Сколько байт распаковано с открытия: у файла в общем кадре распаковывается весь кадр (если его нет в памяти).
    std::uint64_t unpacked_bytes() const
    {
        return m_unpacked.load();
    }

    // Сколько байт распакованных общих кадров держать в памяти (по умолчанию 32 МиБ).
    void set_block_cache(std::size_t bytes)
    {
        std::lock_guard<std::mutex> lock(m_cache);
        m_block_cache = bytes;
    }

    // Содержимое файла. Можно звать из нескольких потоков: чтение с диска под замком, распаковка - вне его.
    // check - сверить crc32 с оглавлением.
    bool read(const ArchiveEntry& e, std::vector<std::uint8_t>& out, bool check = false) const
    {
        out.clear();
        if (e.method == ARCHIVE_RAW)
        {
            out.resize(static_cast<std::size_t>(e.size));
            if (!at(e.offset + 8, out.data(), out.size()))
                return false;
        }
        else if (e.method == ARCHIVE_FRAME)
        {
            std::vector<std::uint8_t> pk(static_cast<std::size_t>(e.packed));
            out.resize(static_cast<std::size_t>(e.size));
            if (!at(e.offset, pk.data(), pk.size()))
                return false;
            const std::size_t got = ZSTD_decompress(out.data(), out.size(), pk.data(), pk.size());
            if (ZSTD_isError(got) || got != out.size())
                return false;
            m_unpacked += out.size();
        }
        else if (e.method == ARCHIVE_BLOCK)
        {
            std::shared_ptr<const std::vector<std::uint8_t>> blk = block(e);
            if (!blk || e.inner + e.size > blk->size())
                return false;
            out.assign(blk->begin() + static_cast<std::ptrdiff_t>(e.inner), blk->begin() + static_cast<std::ptrdiff_t>(e.inner + e.size));
        }
        else
            return false;
        return !check || crc32_ieee(out.data(), out.size()) == e.crc;
    }

private:
    static std::uint32_t rd32(const std::uint8_t* p)
    {
        return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
    }

    static std::uint64_t rd64(const std::uint8_t* p)
    {
        return std::uint64_t(rd32(p)) | (std::uint64_t(rd32(p + 4)) << 32);
    }

    bool fail(const char* why)
    {
        m_error = m_file + ": " + why;
        m_in.reset();
        return false;
    }

    bool at(std::uint64_t offset, void* to, std::size_t n) const
    {
        std::lock_guard<std::mutex> lock(m_io);
        if (!m_in)
            return false;
        m_in->clear();
        m_in->seekg(static_cast<std::streamoff>(offset));
        m_in->read(static_cast<char*>(to), static_cast<std::streamsize>(n));
        return static_cast<std::size_t>(m_in->gcount()) == n;
    }

    // Общий кадр мелких файлов. Распакованные кадры держатся, пока их байт не больше block_cache (последние
    // использованные); кадр, который уже распаковывает другой поток, ждут, а не распаковывают второй раз.
    std::shared_ptr<const std::vector<std::uint8_t>> block(const ArchiveEntry& e) const
    {
        std::unique_lock<std::mutex> lock(m_cache);
        for (;;)
        {
            for (std::size_t k = 0; k < m_blocks.size(); ++k)
                if (m_blocks[k].first == e.offset)
                {
                    auto found = m_blocks[k];
                    m_blocks.erase(m_blocks.begin() + static_cast<std::ptrdiff_t>(k));
                    m_blocks.push_back(found); // последний использованный - в конец
                    return found.second;
                }
            if (std::find(m_loading.begin(), m_loading.end(), e.offset) == m_loading.end())
                break;
            m_loaded.wait(lock);
        }
        m_loading.push_back(e.offset);
        lock.unlock();
        std::shared_ptr<std::vector<std::uint8_t>> out;
        std::vector<std::uint8_t> pk(static_cast<std::size_t>(e.packed));
        if (at(e.offset, pk.data(), pk.size()))
        {
            unsigned long long n = ZSTD_getFrameContentSize(pk.data(), pk.size());
            if (n == ZSTD_CONTENTSIZE_UNKNOWN)
                n = 8u << 20; // кадр - около 4 МиБ мелких файлов
            if (n != ZSTD_CONTENTSIZE_ERROR && n <= archive_max_file)
            {
                out = std::make_shared<std::vector<std::uint8_t>>(static_cast<std::size_t>(n));
                const std::size_t got = ZSTD_decompress(out->data(), out->size(), pk.data(), pk.size());
                if (ZSTD_isError(got))
                    out.reset();
                else
                    out->resize(got);
            }
        }
        lock.lock();
        m_loading.erase(std::find(m_loading.begin(), m_loading.end(), e.offset));
        if (out)
        {
            m_unpacked += out->size();
            m_blocks.emplace_back(e.offset, out);
            m_block_bytes += out->size();
            while (m_blocks.size() > 1 && m_block_bytes > m_block_cache)
            {
                m_block_bytes -= m_blocks.front().second->size();
                m_blocks.erase(m_blocks.begin());
            }
        }
        lock.unlock();
        m_loaded.notify_all();
        return out;
    }

    std::string m_file, m_group, m_error;
    std::vector<ArchiveEntry> m_entries;
    std::unordered_map<std::string, std::size_t> m_index;
    mutable std::unique_ptr<std::ifstream> m_in;
    mutable std::mutex m_io, m_cache;
    mutable std::condition_variable m_loaded;     // кадр, которого ждали, распакован (или не вышел)
    mutable std::vector<std::uint64_t> m_loading; // кадры, которые сейчас распаковывают
    mutable std::vector<std::pair<std::uint64_t, std::shared_ptr<const std::vector<std::uint8_t>>>> m_blocks;
    mutable std::size_t m_block_bytes = 0;
    std::size_t m_block_cache = 32u << 20;
    mutable std::atomic<std::uint64_t> m_unpacked{ 0 };
};

// Библиотека проекта: папка rawdata/ поверх архивов rawdata<N>.zstd, больший номер первым.
class Library
{
public:
    // dir - папка moviedata_<id>. prefix - часть библиотеки, с которой работают ("extra/<набор>/" - набор мира).
    // false - папки нет. Архив, который не открылся, пропускается (его имя - в skipped()).
    bool open(const std::string& dir, std::string prefix = {})
    {
        m_dir = dir;
        m_prefix = std::move(prefix);
        if (!m_prefix.empty() && m_prefix.back() != '/')
            m_prefix += '/';
        m_archives.clear();
        m_skipped.clear();
        std::error_code ec;
        if (!std::filesystem::is_directory(fs_path(dir), ec))
            return false;
        std::vector<std::pair<std::uint64_t, std::string>> found;
        for (const auto& it : std::filesystem::directory_iterator(fs_path(dir), ec))
        {
            const std::string name = fs_utf8(it.path().filename());
            if (name.size() < 13 || name.compare(0, 7, "rawdata") != 0 || name.compare(name.size() - 5, 5, ".zstd") != 0)
                continue;
            const std::string digits = name.substr(7, name.size() - 12);
            if (digits.empty() || digits.find_first_not_of("0123456789") != std::string::npos)
                continue;
            found.emplace_back(std::strtoull(digits.c_str(), nullptr, 10), name);
        }
        std::sort(found.begin(), found.end(),
            [](const auto& a, const auto& b)
            {
                return a.first > b.first;
            });
        for (const auto& f : found)
        {
            auto a = std::make_unique<Archive>();
            if (a->open(dir + "/" + f.second))
                m_archives.push_back(std::move(a));
            else
                m_skipped.push_back(f.second);
        }
        return true;
    }

    const std::vector<std::unique_ptr<Archive>>& archives() const
    {
        return m_archives;
    }

    // Сколько байт распаковано из архивов с открытия (Archive::unpacked_bytes по всем).
    std::uint64_t unpacked_bytes() const
    {
        std::uint64_t n = 0;
        for (const auto& a : m_archives)
            n += a->unpacked_bytes();
        return n;
    }

    const std::vector<std::string>& skipped() const
    {
        return m_skipped;
    }

    // Файл библиотеки по пути от её корня (или от prefix): сначала россыпь, потом архивы.
    bool read(std::string_view rel, std::vector<std::uint8_t>& out) const
    {
        const std::string full = m_prefix + std::string(rel);
        std::ifstream f(fs_path(m_dir + "/rawdata/" + full), std::ios::binary);
        if (f)
        {
            f.seekg(0, std::ios::end);
            out.resize(static_cast<std::size_t>(f.tellg()));
            f.seekg(0);
            f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
            return static_cast<std::size_t>(f.gcount()) == out.size();
        }
        for (const auto& a : m_archives)
            if (const ArchiveEntry* e = a->find(full))
                return a->read(*e, out);
        out.clear();
        return false;
    }

    bool has(std::string_view rel) const
    {
        const std::string full = m_prefix + std::string(rel);
        std::error_code ec;
        if (std::filesystem::is_regular_file(fs_path(m_dir + "/rawdata/" + full), ec))
            return true;
        for (const auto& a : m_archives)
            if (a->find(full))
                return true;
        return false;
    }

    // mm12: имена файлов одной папки библиотеки (от её корня или от prefix) с данным расширением - из россыпи и из
    // архивов, без повторов, по алфавиту. Имена - ключами (нижний регистр); вложенные папки не просматриваются.
    std::vector<std::string> list(std::string_view folder, std::string_view ext) const
    {
        std::string dir = m_prefix + std::string(folder);
        while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\'))
            dir.pop_back();
        const std::string under = path_key(dir) + "/", tail = path_key(ext);
        std::set<std::string> names;
        const auto take = [&](std::string name)
        {
            if (name.size() > tail.size() && name.compare(name.size() - tail.size(), tail.size(), tail) == 0)
                names.insert(std::move(name));
        };
        std::error_code ec;
        const std::filesystem::path loose = fs_path(m_dir + "/rawdata/" + dir);
        if (std::filesystem::is_directory(loose, ec))
            for (const auto& it : std::filesystem::directory_iterator(loose, ec))
                if (it.is_regular_file(ec))
                    take(path_key(fs_utf8(it.path().filename())));
        for (const auto& a : m_archives)
            for (const ArchiveEntry& e : a->entries())
            {
                if (e.path.size() <= under.size())
                    continue;
                const std::string key = path_key(e.path);
                if (key.compare(0, under.size(), under) == 0 && key.find('/', under.size()) == std::string::npos)
                    take(key.substr(under.size()));
            }
        return std::vector<std::string>(names.begin(), names.end());
    }

private:
    std::string m_dir, m_prefix;
    std::vector<std::unique_ptr<Archive>> m_archives;
    std::vector<std::string> m_skipped;
};
} // namespace xray::library
