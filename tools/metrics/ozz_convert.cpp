// net230 (M0/P0, 26.09). сборка: g++ -O2 -std=c++17 -include functional -I<ozz>/include ozz_convert.cpp -o ozz_convert <ozz>/build/src/animation/offline/libozz_animation_offline_r.a <ozz>/build/src/animation/runtime/libozz_animation_r.a <ozz>/build/src/base/libozz_base_r.a
// M0: время конвертации движений X-Ray (.omf) в ozz и размер результата; выборка на ozz.
// Вход - sets.bin от dump.py. Вывод - по набору и итог.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "ozz/animation/offline/animation_builder.h"
#include "ozz/animation/offline/animation_optimizer.h"
#include "ozz/animation/offline/raw_animation.h"
#include "ozz/animation/offline/raw_skeleton.h"
#include "ozz/animation/offline/skeleton_builder.h"
#include "ozz/animation/runtime/animation.h"
#include "ozz/animation/runtime/blending_job.h"
#include "ozz/animation/runtime/local_to_model_job.h"
#include "ozz/animation/runtime/sampling_job.h"
#include "ozz/animation/runtime/skeleton.h"
#include "ozz/base/maths/simd_math.h"
#include "ozz/base/maths/soa_transform.h"

using namespace ozz::animation;
using clk = std::chrono::steady_clock;
static double ms(clk::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

struct In {
  FILE* f;
  template <class T> T get() { T v; if (fread(&v, sizeof v, 1, f) != 1) throw 1; return v; }
  std::string str() { auto n = get<uint16_t>(); std::string s(n, 0); if (n && fread(&s[0], 1, n, f) != n) throw 1; return s; }
  void floats(std::vector<float>& v, size_t n) { v.resize(n); if (n && fread(v.data(), 4, n, f) != n) throw 1; }
};

struct Track { std::vector<float> q, t; };
struct Motion { uint32_t n; std::vector<Track> tr; };

int main(int argc, char** argv) {
  const char* path = argc > 1 ? argv[1] : "sets.bin";
  const bool optimize = !(argc > 2 && !strcmp(argv[2], "noopt"));
  In in{fopen(path, "rb")};
  const uint32_t nsets = in.get<uint32_t>();
  double t_total = 0, t_opt = 0, t_build = 0;
  size_t raw_keys_bytes = 0, ozz_bytes = 0, n_motions = 0, n_fail = 0;
  ozz::unique_ptr<Skeleton> bench_skel; std::vector<ozz::unique_ptr<Animation>> bench_anims;
  for (uint32_t s = 0; s < nsets; ++s) {
    const std::string key = in.str();
    const uint32_t nb = in.get<uint32_t>();
    std::vector<std::string> names(nb); std::vector<int> parent(nb); std::vector<float> bind(nb * 6);
    for (uint32_t b = 0; b < nb; ++b) {
      names[b] = in.str(); parent[b] = in.get<int32_t>();
      for (int k = 0; k < 6; ++k) bind[b * 6 + k] = in.get<float>();
    }
    // Скелет ozz: иерархия по родителям (несколько корней допустимо).
    offline::RawSkeleton raw_sk;
    std::vector<std::vector<int>> kids(nb); std::vector<int> roots;
    for (uint32_t b = 0; b < nb; ++b) (parent[b] < 0 || parent[b] == int(b) ? roots : kids[parent[b]]).push_back(b);
    std::function<void(offline::RawSkeleton::Joint&, int)> fill = [&](offline::RawSkeleton::Joint& j, int b) {
      j.name = names[b];
      j.transform = ozz::math::Transform::identity();
      j.transform.translation = ozz::math::Float3(bind[b * 6], bind[b * 6 + 1], bind[b * 6 + 2]);
      j.children.resize(kids[b].size());
      for (size_t c = 0; c < kids[b].size(); ++c) fill(j.children[c], kids[b][c]);
    };
    raw_sk.roots.resize(roots.size());
    for (size_t r = 0; r < roots.size(); ++r) fill(raw_sk.roots[r], roots[r]);
    auto skel = offline::SkeletonBuilder()(raw_sk);
    std::vector<int> order(skel->num_joints());  // сустав ozz -> индекс кости в .omf
    std::map<std::string, int> by_name; for (uint32_t b = 0; b < nb; ++b) by_name[names[b]] = b;
    for (int j = 0; j < skel->num_joints(); ++j) order[j] = by_name[skel->joint_names()[j]];

    const uint32_t nm = in.get<uint32_t>();
    double set_ms = 0; size_t set_bytes = 0, set_raw = 0;
    for (uint32_t m = 0; m < nm; ++m) {
      Motion mo; mo.n = in.get<uint32_t>(); mo.tr.resize(nb);
      for (uint32_t b = 0; b < nb; ++b) {
        auto rq = in.get<uint32_t>(); in.floats(mo.tr[b].q, rq * 4);
        auto rt = in.get<uint32_t>(); in.floats(mo.tr[b].t, rt * 3);
        set_raw += rq * 8 + (rt > 1 ? rt * 3 : 0);
      }
      const auto t0 = clk::now();
      offline::RawAnimation raw;
      raw.duration = std::max(1u, mo.n - 1) / 30.f;
      raw.tracks.resize(skel->num_joints());
      for (int j = 0; j < skel->num_joints(); ++j) {
        const Track& tr = mo.tr[order[j]]; auto& jt = raw.tracks[j];
        const size_t nq = tr.q.size() / 4, nt = tr.t.size() / 3;
        for (size_t k = 0; k < nq; ++k) {
          ozz::math::Quaternion q(tr.q[k * 4], tr.q[k * 4 + 1], tr.q[k * 4 + 2], tr.q[k * 4 + 3]);
          const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
          if (len > 0) q = ozz::math::Quaternion(q.x / len, q.y / len, q.z / len, q.w / len); else q = ozz::math::Quaternion::identity();
          jt.rotations.push_back({std::min(raw.duration, k / 30.f), q});
        }
        for (size_t k = 0; k < nt; ++k)
          jt.translations.push_back({std::min(raw.duration, k / 30.f), ozz::math::Float3(tr.t[k * 3], tr.t[k * 3 + 1], tr.t[k * 3 + 2])});
        jt.scales.push_back({0.f, ozz::math::Float3::one()});
      }
      const auto t1 = clk::now();
      offline::RawAnimation opt;
      const offline::RawAnimation* src = &raw;
      if (optimize) { offline::AnimationOptimizer()(raw, *skel, &opt); src = &opt; }
      const auto t2 = clk::now();
      auto anim = offline::AnimationBuilder()(*src);
      const auto t3 = clk::now();
      if (!anim) { ++n_fail; continue; }
      set_ms += ms(t3 - t0); t_opt += ms(t2 - t1); t_build += ms(t3 - t2);
      set_bytes += anim->size(); ++n_motions;
      if (key == "actors/stalker_animation" && bench_anims.size() < 3 && mo.n > 60) bench_anims.push_back(std::move(anim));
    }
    if (key == "actors/stalker_animation") bench_skel = std::move(skel);
    t_total += set_ms; raw_keys_bytes += set_raw; ozz_bytes += set_bytes;
    if (set_ms > 1000 || s < 3) printf("  %-60s bones %2u motions %4u  %8.0f ms  raw %6.1f MB -> ozz %6.2f MB\n", key.c_str(), nb, nm, set_ms, set_raw / 1e6, set_bytes / 1e6);
  }
  printf("TOTAL motions %zu fail %zu  convert %.1f s (optimize %.1f s, build %.1f s)  raw keys %.1f MB -> ozz %.1f MB\n",
         n_motions, n_fail, t_total / 1000, t_opt / 1000, t_build / 1000, raw_keys_bytes / 1e6, ozz_bytes / 1e6);

  // Выборка: 3 движения сталкера (47 костей) -> смешивание 3 слоёв -> модельные матрицы. Как CalculateBones.
  if (bench_skel && bench_anims.size() == 3) {
    const int nj = bench_skel->num_joints(), ns = bench_skel->num_soa_joints();
    std::vector<ozz::math::SoaTransform> loc[3], blended(ns);
    std::vector<ozz::math::Float4x4> models(nj);
    SamplingJob::Context ctx[3];
    for (int i = 0; i < 3; ++i) { loc[i].resize(ns); ctx[i].Resize(nj); }
    const int iters = 20000; auto t0 = clk::now();
    for (int it = 0; it < iters; ++it) {
      BlendingJob::Layer layers[3];
      for (int i = 0; i < 3; ++i) {
        SamplingJob sj; sj.animation = bench_anims[i].get(); sj.context = &ctx[i];
        sj.ratio = float(it % 97) / 97.f; sj.output = ozz::make_span(loc[i]); sj.Run();
        layers[i].weight = 1.f / 3; layers[i].transform = ozz::make_span(loc[i]);
      }
      BlendingJob bj; bj.layers = layers; bj.rest_pose = bench_skel->joint_rest_poses(); bj.output = ozz::make_span(blended); bj.Run();
      LocalToModelJob lj; lj.skeleton = bench_skel.get(); lj.input = ozz::make_span(blended); lj.output = ozz::make_span(models); lj.Run();
    }
    printf("SAMPLE stalker %d joints, 3 layers + blend + model: %.2f us per character\n", nj, ms(clk::now() - t0) * 1000 / iters);
  }
  return 0;
}
