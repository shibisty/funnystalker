#include "stdafx.h"
// net234 (M1.1): перевод наборов движений X-Ray в ozz и выборка. См. OzzMotions.h.

#include "OzzMotions.h"
#include "AnimationKeyCalculate.h" // QR2Quat, QT8_2T, QT16_2T - те же формулы, что у Dequantize

#include "ozz/animation/offline/animation_builder.h"
#include "ozz/animation/offline/animation_optimizer.h"
#include "ozz/animation/offline/raw_animation.h"
#include "ozz/animation/offline/raw_skeleton.h"
#include "ozz/animation/offline/skeleton_builder.h"
#include "ozz/animation/runtime/animation.h"
#include "ozz/animation/runtime/sampling_job.h"
#include "ozz/animation/runtime/skeleton.h"
#include "ozz/base/maths/soa_transform.h"

#include "xrCore/frame_census.h"

#include <atomic>
#include <chrono>
#include <mutex>

namespace xray::anim
{
namespace oa = ozz::animation;

int psAnimOzz = 0;
int psAnimOzzBudget = 2;

bool OzzSamplingEnabled()
{
    // Params пуст без Core._initialize (тесты)
    static const bool from_command_line = Core.Params && strstr(Core.Params, "-anim_ozz") != nullptr;
    return psAnimOzz != 0 || from_command_line;
}

struct OzzSampler::Impl
{
    oa::SamplingJob::Context context;
    ozz::vector<ozz::math::SoaTransform> locals;
};

OzzSampler::OzzSampler() : m_impl(std::make_unique<Impl>()) {}
OzzSampler::~OzzSampler() = default;


enum : u8
{
    motion_pending = 0, // ещё не переводилось
    motion_ready = 1,
    motion_failed = 2, // не собралось - у этого движения ключи X-Ray
};

struct OzzMotionSet::Impl
{
    OzzBuildParams params;
    shared_str id;
    ozz::unique_ptr<oa::Skeleton> skeleton;
    xr_vector<shared_str> track_names; // имя кости по дорожке (порядок суставов ozz)
    xr_vector<MotionVec*> track_motions; // ключи X-Ray дорожки; nullptr - в наборе кости нет
    xr_vector<ozz::unique_ptr<oa::Animation>> anims; // по индексу движения
    xr_vector<float> lengths;
    std::unique_ptr<std::atomic<u8>[]> state; // motion_*: читается без замка
    u32 motion_count{};

    std::mutex lock; // перевод и Stats
    Stats stats;
    oa::offline::RawAnimation raw, optimized; // рабочие буферы перевода (под lock)

    bool Convert(u32 m); // под lock
};

OzzMotionSet::OzzMotionSet() : m_impl(std::make_unique<Impl>()) {}
OzzMotionSet::~OzzMotionSet() = default;

u16 OzzMotionSet::TrackCount() const { return u16(m_impl->track_names.size()); }

u16 OzzMotionSet::TrackOf(const shared_str& bone_name) const
{
    const auto& names = m_impl->track_names;
    for (u16 i = 0; i < names.size(); ++i)
        if (names[i] == bone_name)
            return m_impl->track_motions[i] ? i : BI_NONE;
    return BI_NONE;
}

const shared_str& OzzMotionSet::TrackName(u16 track) const { return m_impl->track_names[track]; }

u32 OzzMotionSet::MotionCount() const { return m_impl->motion_count; }

bool OzzMotionSet::HasMotion(u16 motion) const
{
    return motion < m_impl->motion_count && m_impl->state[motion].load(std::memory_order_acquire) == motion_ready;
}

float OzzMotionSet::MotionLength(u16 motion) const
{
    return motion < m_impl->lengths.size() ? m_impl->lengths[motion] : 0.f;
}

OzzMotionSet::Stats OzzMotionSet::stats() const
{
    std::lock_guard guard(m_impl->lock);
    return m_impl->stats;
}

namespace
{
// Ключи одной кости одного движения X-Ray -> дорожка ozz. Время ключа k - k/30 с;
// при count > 1 - ключ-замыкание (копия ключа 0) в count/30 (кольцо X-Ray).
void fill_track(oa::offline::RawAnimation::JointTrack& track, const CMotion& M, u64& source_bytes)
{
    const u32 count = M.get_count();
    const bool ring = count > 1;

    if (M.test_flag(flRKeyAbsent))
    {
        Fquaternion q;
        QR2Quat(M._keysR[0], q);
        const float len = _sqrt(q.magnitude()); // magnitude() у Fquaternion - квадрат длины
        track.rotations.push_back({0.f, len > EPS_S ? ozz::math::Quaternion(q.x / len, q.y / len, q.z / len, q.w / len) :
                                                      ozz::math::Quaternion::identity()});
        source_bytes += sizeof(CKeyQR);
    }
    else
    {
        track.rotations.reserve(count + 1);
        for (u32 k = 0; k <= (ring ? count : 0); ++k)
        {
            Fquaternion q;
            QR2Quat(M._keysR[k % count], q);
            const float len = _sqrt(q.magnitude()); // magnitude() у Fquaternion - квадрат длины
            track.rotations.push_back({float(k) * SAMPLE_SPF,
                len > EPS_S ? ozz::math::Quaternion(q.x / len, q.y / len, q.z / len, q.w / len) :
                              ozz::math::Quaternion::identity()});
        }
        source_bytes += count * sizeof(CKeyQR);
    }

    if (M.test_flag(flTKeyPresent))
    {
        const bool b16 = M.test_flag(flTKey16IsBit);
        track.translations.reserve(count + 1);
        for (u32 k = 0; k <= (ring ? count : 0); ++k)
        {
            Fvector t;
            if (b16)
                QT16_2T(M._keysT16[k % count], M, t);
            else
                QT8_2T(M._keysT8[k % count], M, t);
            track.translations.push_back({float(k) * SAMPLE_SPF, ozz::math::Float3(t.x, t.y, t.z)});
        }
        source_bytes += count * (b16 ? sizeof(CKeyQT16) : sizeof(CKeyQT8));
    }
    else
    {
        track.translations.push_back({0.f, ozz::math::Float3(M._initT.x, M._initT.y, M._initT.z)});
        source_bytes += sizeof(Fvector);
    }
    // масштаба у X-Ray нет: пустая дорожка у ozz - единичный масштаб
}
} // namespace

// Скелет и дорожки - сразу (доли мс); движения - по запросу (Ensure) или все (Build).
std::shared_ptr<OzzMotionSet> OzzMotionSet::Create(
    const shared_motions& motions, const vecBones& bones, const OzzBuildParams& params)
{
    std::shared_ptr<OzzMotionSet> set(new OzzMotionSet());
    Impl& I = *set->m_impl;
    I.params = params;
    I.id = motions.id();

    // Скелет ozz - иерархия костей модели. Суставы ozz идут в своём порядке (в
    // глубину), дорожки анимации - в порядке суставов.
    oa::offline::RawSkeleton raw_skeleton;
    {
        xr_vector<xr_vector<u16>> children(bones.size());
        xr_vector<u16> roots;
        for (const CBoneData* bone : bones)
        {
            const u16 parent = bone->GetParentID();
            if (parent == BI_NONE || parent >= bones.size())
                roots.push_back(bone->GetSelfID());
            else
                children[parent].push_back(bone->GetSelfID());
        }
        const auto fill = [&](auto& self, oa::offline::RawSkeleton::Joint& joint, u16 id) -> void {
            joint.name = bones[id]->name.c_str();
            joint.transform = ozz::math::Transform::identity(); // покой не нужен: только иерархия
            joint.children.resize(children[id].size());
            for (size_t c = 0; c < children[id].size(); ++c)
                self(self, joint.children[c], children[id][c]);
        };
        raw_skeleton.roots.resize(roots.size());
        for (size_t r = 0; r < roots.size(); ++r)
            fill(fill, raw_skeleton.roots[r], roots[r]);
    }
    I.skeleton = oa::offline::SkeletonBuilder()(raw_skeleton);

    I.motion_count = I.skeleton ? motions.motion_count() : 0;
    I.state = std::make_unique<std::atomic<u8>[]>(I.motion_count);
    for (u32 m = 0; m < I.motion_count; ++m)
        I.state[m].store(motion_pending, std::memory_order_relaxed);
    I.anims.resize(I.motion_count);
    I.lengths.resize(I.motion_count);
    if (!I.skeleton)
    {
        Msg("! ozz: can't build skeleton for motions '%s'", I.id.c_str());
        return set;
    }

    const int joints = I.skeleton->num_joints();
    I.track_names.resize(joints);
    I.track_motions.resize(joints);
    for (int j = 0; j < joints; ++j)
    {
        I.track_names[j] = I.skeleton->joint_names()[j];
        I.track_motions[j] = motions.bone_motions(I.track_names[j]);
    }
    I.stats.tracks = u32(joints);
    for (u32 m = 0; m < I.motion_count; ++m)
        for (const MotionVec* mv : I.track_motions)
            if (mv)
            {
                I.lengths[m] = mv->at(m).GetLength();
                break;
            }
    return set;
}

bool OzzMotionSet::Impl::Convert(u32 m)
{
    const auto t0 = std::chrono::steady_clock::now();
    const u32 count = lengths[m] > 0.f ? iFloor(lengths[m] * SAMPLE_FPS + 0.5f) : 0;
    bool ok = count > 0;
    if (ok)
    {
        const int joints = skeleton->num_joints();
        raw.duration = float(count) * SAMPLE_SPF;
        raw.tracks.clear();
        raw.tracks.resize(joints);
        for (int j = 0; j < joints && ok; ++j)
        {
            const MotionVec* mv = track_motions[j];
            if (!mv)
                continue; // кости нет в наборе: единичная дорожка, в выборку не идёт
            const CMotion& M = mv->at(m);
            if (M.get_count() != count)
                ok = false; // у X-Ray такое движение читало бы чужие кадры; здесь - не собираем
            else
                fill_track(raw.tracks[j], M, stats.source_bytes);
        }
    }
    if (ok)
    {
        oa::offline::AnimationOptimizer optimizer;
        optimizer.setting = oa::offline::AnimationOptimizer::Setting(params.tolerance, params.distance);
        const oa::offline::RawAnimation* source = &raw;
        if (params.optimize && optimizer(raw, *skeleton, &optimized))
            source = &optimized;
        anims[m] = oa::offline::AnimationBuilder()(*source);
        ok = anims[m] != nullptr;
    }
    if (ok)
    {
        stats.bytes += anims[m]->size();
        ++stats.motions;
    }
    else
        ++stats.failed;
    stats.convert_ms += std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
    state[m].store(ok ? motion_ready : motion_failed, std::memory_order_release);
    return ok;
}

std::shared_ptr<OzzMotionSet> OzzMotionSet::Build(
    const shared_motions& motions, const vecBones& bones, const OzzBuildParams& params)
{
    std::shared_ptr<OzzMotionSet> set = Create(motions, bones, params);
    Impl& I = *set->m_impl;
    std::lock_guard guard(I.lock);
    for (u32 m = 0; m < I.motion_count; ++m)
        I.Convert(m);
    return set;
}

std::shared_ptr<OzzMotionSet> OzzMotionSet::Get(const shared_motions& motions, const vecBones& bones)
{
    // один набор ozz на набор движений, даже если модели грузятся из разных потоков
    static std::mutex lock;
    std::lock_guard guard(lock);
    std::shared_ptr<void>& slot = motions.backend();
    if (slot)
        return std::static_pointer_cast<OzzMotionSet>(slot);

    std::shared_ptr<OzzMotionSet> set = Create(motions, bones, OzzBuildParams{});
    Msg("* ozz: motions '%s' - %u motions, %u tracks (converted on first play)", motions.id().c_str(),
        set->MotionCount(), set->TrackCount());
    slot = set;
    return set;
}

namespace
{
// net236: бюджет перевода на кадр - общий для всех наборов
std::mutex g_budget_lock;
u32 g_budget_frame = u32(-1);
u64 g_budget_spent_ns = 0;
} // namespace

bool OzzMotionSet::Ensure(u16 motion, u32 frame)
{
    Impl& I = *m_impl;
    if (motion >= I.motion_count)
        return false;
    const u8 state = I.state[motion].load(std::memory_order_acquire);
    if (state != motion_pending)
        return state == motion_ready;

    std::lock_guard guard(I.lock);
    if (I.state[motion].load(std::memory_order_acquire) != motion_pending) // перевёл другой поток
        return HasMotion(motion);
    {
        std::lock_guard budget(g_budget_lock);
        if (g_budget_frame != frame)
        {
            g_budget_frame = frame;
            g_budget_spent_ns = 0;
        }
        // первое движение кадра переводится всегда - иначе длинное не перевелось бы никогда
        if (psAnimOzzBudget > 0 && g_budget_spent_ns >= u64(psAnimOzzBudget) * 1000000ull)
            return false; // в этом кадре - ключи X-Ray
    }
    const u64 t0 = frame_census::now_ns();
    const bool ok = I.Convert(motion);
    const u64 ns = frame_census::now_ns() - t0;
    {
        std::lock_guard budget(g_budget_lock);
        g_budget_spent_ns += ns;
    }
    if (frame_census::enabled())
    {
        frame_census::add_time("anim", "ozz_convert", ns);
        frame_census::add_count("anim", "ozz_motions", 1);
        if (ns >= frame_census::slow_threshold_ns())
        {
            string256 detail;
            xr_sprintf(detail, "%s #%u (%.2f s)", I.id.c_str(), motion, I.lengths[motion]);
            frame_census::report_slow("anim", "ozz_convert", ns, detail);
        }
    }
    return ok;
}

void OzzMotionSet::Sample(OzzSampler& sampler, u16 motion, float time, CKey* out, u16 out_count) const
{
    VERIFY(HasMotion(motion));
    const Impl& I = *m_impl;
    const oa::Animation& anim = *I.anims[motion];
    const int tracks = anim.num_tracks();
    VERIFY(out_count >= tracks);

    OzzSampler::Impl& S = *sampler.m_impl;
    if (S.context.max_tracks() < tracks)
        S.context.Resize(tracks);
    if (S.locals.size() < size_t(anim.num_soa_tracks()))
        S.locals.resize(anim.num_soa_tracks());

    oa::SamplingJob job;
    job.animation = &anim;
    job.context = &S.context;
    job.ratio = anim.duration() > 0.f ? clampr(time / anim.duration(), 0.f, 1.f) : 0.f;
    job.output = ozz::make_span(S.locals);
    const bool ok = job.Run();
    VERIFY(ok);
    (void)ok;

    // SoA (по 4 сустава) -> ключ на кость
    alignas(16) float qx[4], qy[4], qz[4], qw[4], tx[4], ty[4], tz[4];
    for (int soa = 0; soa < anim.num_soa_tracks(); ++soa)
    {
        const ozz::math::SoaTransform& L = S.locals[soa];
        ozz::math::StorePtr(L.rotation.x, qx);
        ozz::math::StorePtr(L.rotation.y, qy);
        ozz::math::StorePtr(L.rotation.z, qz);
        ozz::math::StorePtr(L.rotation.w, qw);
        ozz::math::StorePtr(L.translation.x, tx);
        ozz::math::StorePtr(L.translation.y, ty);
        ozz::math::StorePtr(L.translation.z, tz);
        for (int lane = 0; lane < 4; ++lane)
        {
            const int track = soa * 4 + lane;
            if (track >= tracks)
                break;
            CKey& K = out[track];
            K.Q.set(qw[lane], qx[lane], qy[lane], qz[lane]);
            K.T.set(tx[lane], ty[lane], tz[lane]);
        }
    }
}
} // namespace xray::anim
