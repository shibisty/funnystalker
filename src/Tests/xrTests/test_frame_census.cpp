// net224: перепись кадра (-frame_diag) - статистика по кадрам окна и имена
// типов (xrCore/frame_census_math.h).
#include "tests.h"

#include "Core/xrCore/frame_census_math.h"

using namespace frame_census_math;

TEST_CASE("frame census: percentiles by nearest rank")
{
    std::vector<float> v;
    for (int i = 1; i <= 100; ++i)
        v.push_back(float(i));
    const Summary s = summarize(v, 0);
    CHECK(s.avg == doctest::Approx(50.5f));
    CHECK(s.med == 50.f);
    CHECK(s.p95 == 95.f);
    CHECK(s.max == 100.f);
}

TEST_CASE("frame census: a bucket that appeared late counts zeros before it")
{
    // 10 кадров окна, ведро появилось на 6-м: 5 нулей и 5 значений по 2 мс.
    const Summary s = summarize({ 2.f, 2.f, 2.f, 2.f, 2.f }, 5);
    CHECK(s.avg == doctest::Approx(1.f));
    CHECK(s.med == 0.f);
    CHECK(s.p95 == 2.f);
    CHECK(s.max == 2.f);
}

TEST_CASE("frame census: empty and single")
{
    const Summary e = summarize({}, 0);
    CHECK(e.avg == 0.f);
    CHECK(e.max == 0.f);
    const Summary one = summarize({ 7.f }, 0);
    CHECK(one.med == 7.f);
    CHECK(one.p95 == 7.f);
}

TEST_CASE("frame census: short type names")
{
    CHECK(short_name("class CAI_Stalker") == "CAI_Stalker");
    CHECK(short_name("struct SFoo") == "SFoo");
    CHECK(short_name("class xray::render::R4::CKinematicsAnimated") == "CKinematicsAnimated");
    CHECK(short_name("class Holder<std::pair<a::b,c::d>>") == "Holder<std::pair<a::b,c::d>>");
    CHECK(short_name("calc") == "calc");
}
