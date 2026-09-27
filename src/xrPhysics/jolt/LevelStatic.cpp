// net243 (P2.2): статика уровня в мире Jolt с кэшем на диске. См. LevelStatic.h.
#include "Common/Common.hpp"
#include "xrCore/xrCore.h"
#include "xrCDB/xrCDB.h"
#include "LevelStatic.h"

#include <chrono>
#include <set>

namespace ph
{
namespace
{
constexpr u32 file_magic = 0x534a5258; // "XRJS"
constexpr u32 file_format = 1;

struct FileHeader
{
    u32 magic;
    u32 format;
    u32 model_crc; // вершины и треугольники CDB
    u32 vert_count;
    u32 tri_count;
    u32 payload_crc;
    u64 payload_size;
};
static_assert(sizeof(FileHeader) == 32);

float ms_since(std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

} // namespace

LevelStaticKey level_static_key(const Fvector* verts, u32 vert_count, const CDB::TRI* tris, u32 tri_count)
{
    u32 crc = crc32(verts, vert_count * sizeof(Fvector));
    crc = crc32(tris, tri_count * sizeof(CDB::TRI), crc);
    return {crc, vert_count, tri_count};
}

BodyId add_level_static_mesh(IWorld& world, const Fvector* verts, u32 vert_count, const CDB::TRI* tris, u32 tri_count)
{
    std::vector<u32> indices(size_t(tri_count) * 3);
    std::vector<u16> materials(tri_count);
    std::vector<u32> user(tri_count);
    for (u32 t = 0; t < tri_count; ++t)
    {
        indices[t * 3 + 0] = tris[t].verts[0];
        indices[t * 3 + 1] = tris[t].verts[1];
        indices[t * 3 + 2] = tris[t].verts[2];
        materials[t] = u16(tris[t].material);
        user[t] = t;
    }
    return world.add_static_mesh(verts, vert_count, indices.data(), materials.data(), tri_count, user.data());
}

bool pack_level_static(const IWorld& world, BodyId body, const LevelStaticKey& key, std::vector<u8>& file)
{
    std::vector<u8> payload;
    if (!world.save_static(body, payload))
        return false;
    FileHeader h{file_magic, file_format, key.model_crc, key.vert_count, key.tri_count,
        crc32(payload.data(), u32(payload.size())), payload.size()};
    file.resize(sizeof(h) + payload.size());
    std::memcpy(file.data(), &h, sizeof(h));
    std::memcpy(file.data() + sizeof(h), payload.data(), payload.size());
    return true;
}

BodyId unpack_level_static(IWorld& world, const void* file, size_t size, const LevelStaticKey& key)
{
    FileHeader h{};
    if (size < sizeof(h))
        return {};
    std::memcpy(&h, file, sizeof(h));
    const u8* payload = static_cast<const u8*>(file) + sizeof(h);
    if (h.magic != file_magic || h.format != file_format || h.model_crc != key.model_crc ||
        h.vert_count != key.vert_count || h.tri_count != key.tri_count || h.payload_size != size - sizeof(h))
        return {};
    if (crc32(payload, u32(h.payload_size)) != h.payload_crc)
        return {};
    return world.add_static_cached(payload, size_t(h.payload_size));
}

LevelStaticInfo add_level_static(IWorld& world, const Fvector* verts, u32 vert_count, const CDB::TRI* tris,
    u32 tri_count, pcstr cache_file)
{
    LevelStaticInfo info;
    std::set<u16> used;
    for (u32 t = 0; t < tri_count; ++t)
        used.insert(u16(tris[t].material));
    info.materials = u32(used.size());

    LevelStaticKey key{0, vert_count, tri_count};
    if (cache_file)
    {
        const auto t0 = std::chrono::steady_clock::now();
        key = level_static_key(verts, vert_count, tris, tri_count);
        info.key_ms = ms_since(t0);

        const auto t1 = std::chrono::steady_clock::now();
        if (FS.exist(cache_file))
        {
            if (IReader* r = FS.r_open(cache_file))
            {
                info.body = unpack_level_static(world, r->pointer(), size_t(r->length()), key);
                info.cache_bytes = u64(r->length());
                FS.r_close(r);
            }
        }
        if (info.body.valid())
        {
            info.build_ms = ms_since(t1);
            info.from_cache = true;
            info.shape_bytes = world.shape_bytes(info.body);
            return info;
        }
    }

    const auto t0 = std::chrono::steady_clock::now();
    info.body = add_level_static_mesh(world, verts, vert_count, tris, tri_count);
    info.build_ms = ms_since(t0);
    if (!info.body.valid())
        return info;
    info.shape_bytes = world.shape_bytes(info.body);
    if (cache_file)
    {
        std::vector<u8> file;
        if (pack_level_static(world, info.body, key, file))
        {
            if (IWriter* w = FS.w_open(cache_file))
            {
                w->w(file.data(), file.size());
                FS.w_close(w);
                info.cache_written = true;
                info.cache_bytes = file.size();
            }
        }
    }
    return info;
}
} // namespace ph
