// net230 (M0/P0, 26.09). сборка: g++ -O2 -std=c++17 <JPH_* как у libJolt> -I<jolt> jolt_level_mesh.cpp <jolt>/Build/<cfg>/libJolt.a -pthread; запуск: jolt_level_mesh level.cform [1=FavorBuildSpeed]
// P0: статика уровня X-Ray (level.cform) -> Jolt MeshShape. Время сборки, память, размер кэша,
// время загрузки из кэша, лучи сверху вниз.
#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/StreamWrapper.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/PhysicsMaterialSimple.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/SubShapeID.h>
#include <Jolt/RegisterTypes.h>

#include <chrono>
#include <cstdio>
#include <map>
#include <random>
#include <sstream>
#include <vector>

using namespace JPH;
using clk = std::chrono::steady_clock;
static double ms(clk::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

int main(int argc, char** argv) {
  RegisterDefaultAllocator();
  Factory::sInstance = new Factory();
  RegisterTypes();
  FILE* f = fopen(argv[1], "rb");
  uint32_t hdr[3]; float box[6];
  fread(hdr, 4, 3, f); fread(box, 4, 6, f);
  const uint32_t vc = hdr[1], fc = hdr[2];
  std::vector<float> v(vc * 3); std::vector<uint32_t> t(fc * 4);
  fread(v.data(), 4, v.size(), f); fread(t.data(), 4, t.size(), f); fclose(f);
  const int quality = argc > 2 ? atoi(argv[2]) : 0;

  auto t0 = clk::now();
  MeshShapeSettings s;
  s.mTriangleVertices.resize(vc);
  for (uint32_t i = 0; i < vc; ++i) s.mTriangleVertices[i] = Float3(v[i * 3], v[i * 3 + 1], v[i * 3 + 2]);
  std::map<uint32_t, uint32_t> mat_index;  // ID материала X-Ray -> индекс в меше
  s.mIndexedTriangles.resize(fc);
  for (uint32_t i = 0; i < fc; ++i) {
    const uint32_t id = t[i * 4 + 3] & 0x3fff;
    auto it = mat_index.emplace(id, uint32_t(mat_index.size())).first;
    s.mIndexedTriangles[i] = (argc > 3 ? IndexedTriangle(t[i * 4], t[i * 4 + 2], t[i * 4 + 1], it->second, i) : IndexedTriangle(t[i * 4], t[i * 4 + 1], t[i * 4 + 2], it->second, i));  // user data = номер TRI
  }
  s.mMaterials.resize(mat_index.size());
  for (auto& [id, idx] : mat_index) s.mMaterials[idx] = new PhysicsMaterialSimple(std::to_string(id), Color::sGrey);
  s.mPerTriangleUserData = true;
  s.mBuildQuality = quality ? MeshShapeSettings::EBuildQuality::FavorBuildSpeed : MeshShapeSettings::EBuildQuality::FavorRuntimePerformance;
  auto t1 = clk::now();
  s.Sanitize();
  auto t2 = clk::now();
  ShapeSettings::ShapeResult r = s.Create();
  auto t3 = clk::now();
  if (r.HasError()) { printf("error: %s\n", r.GetError().c_str()); return 1; }
  ShapeRefC shape = r.Get();
  printf("tris %u (after sanitize %zu) verts %u mats %zu | prepare %.0f ms sanitize %.0f ms build %.0f ms (%s) | mem %.1f MB\n",
         fc, s.mIndexedTriangles.size(), vc, mat_index.size(), ms(t1 - t0), ms(t2 - t1), ms(t3 - t2),
         quality ? "FavorBuildSpeed" : "FavorRuntimePerformance", shape->GetStats().mSizeBytes / 1e6);

  // Кэш: SaveWithChildren / sRestoreWithChildren.
  std::stringstream ss;
  {
    StreamOutWrapper out(ss);
    Shape::ShapeToIDMap sm; Shape::MaterialToIDMap mm;
    shape->SaveWithChildren(out, sm, mm);
  }
  const size_t cache = ss.str().size();
  auto t4 = clk::now();
  ShapeRefC loaded;
  {
    StreamInWrapper in(ss);
    Shape::IDToShapeMap sm; Shape::IDToMaterialMap mm;
    auto lr = Shape::sRestoreWithChildren(in, sm, mm);
    loaded = lr.Get();
  }
  auto t5 = clk::now();
  printf("cache %.1f MB, restore %.0f ms\n", cache / 1e6, ms(t5 - t4));

  // Лучи сверху вниз по площади уровня.
  std::mt19937 rng(1);
  std::uniform_real_distribution<float> ux(box[0], box[3]), uz(box[2], box[5]);
  const int N = 200000; int hits = 0;
  auto t6 = clk::now();
  for (int i = 0; i < N; ++i) {
    RayCast ray{Vec3(ux(rng), box[4] + 1.f, uz(rng)), Vec3(0, box[1] - box[4] - 2.f, 0)};
    RayCastResult hit;
    if (loaded->CastRay(ray, SubShapeIDCreator(), hit)) ++hits;
  }
  auto t7 = clk::now();
  printf("rays %d, hits %d, %.2f us per ray\n", N, hits, ms(t7 - t6) * 1000 / N);
  return 0;
}
