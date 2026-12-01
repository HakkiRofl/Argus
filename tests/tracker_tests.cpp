#include <algorithm>
#include <vector>

#include <doctest/doctest.h>

#include "sentinel/config.hpp"
#include "tracking/tracker.hpp"

using namespace argus;

namespace {
Detection det(float x, float y, float w, float h, float conf = 0.9f) {
    Detection d;
    d.box = Rect2f{x, y, w, h};
    d.conf = conf;
    d.cls = 0;
    d.label = "person";
    return d;
}
TrackerConfig testCfg() {
    TrackerConfig c;
    c.iouMatchThreshold = 0.25f;
    c.minHitsToConfirm = 2;
    c.maxMissesToDrop = 3;
    c.boxSmoothTau = 0.05f;
    c.velSmoothTau = 0.1f;
    return c;
}
} // namespace

TEST_CASE("tracker: неподтверждённые треки при одном хите") {
    Tracker t(testCfg());
    t.update(0.0, {det(10, 10, 20, 40)});
    REQUIRE(t.tracks().size() == 1);
    CHECK_FALSE(t.tracks()[0].confirmed);
    // Второй хит по тому же месту — подтверждение.
    t.update(0.1, {det(10.5f, 10, 20, 40)});
    REQUIRE(t.tracks().size() == 1);
    CHECK(t.tracks()[0].confirmed);
}

TEST_CASE("tracker: цель уехала -> трек стареет и умирает") {
    Tracker t(testCfg());
    t.update(0.0, {det(10, 10, 20, 40)});
    t.update(0.1, {det(10, 10, 20, 40)});
    REQUIRE(t.tracks().size() == 1);
    const uint64_t id = t.tracks()[0].id;
    (void)id;

    // Нет детекций 4 тика подряд (maxMissesToDrop = 3: удаляемся при misses > 3).
    t.update(0.2, {});
    t.update(0.3, {});
    t.update(0.4526f, {});  // misses == 3: ещё жив
    REQUIRE(t.tracks().size() == 1);
    t.update(0.6, {});
    CHECK(t.tracks().empty());
}

TEST_CASE("tracker: две цели держат разные id при стабильном движении") {
    Tracker t(testCfg());
    std::vector<Detection> d1{det(10, 10, 20, 40), det(200, 10, 20, 40)};
    std::vector<Detection> d2{det(12, 10, 20, 40), det(202, 10, 20, 40)};
    t.update(0.0, d1);
    t.update(0.1, d2);
    REQUIRE(t.tracks().size() == 2);
    const uint64_t id0 = t.tracks()[0].id;
    const uint64_t id1 = t.tracks()[1].id;
    t.update(0.2, {det(14, 10, 20, 40), det(204, 10, 20, 40)});
    REQUIRE(t.tracks().size() == 2);
    bool found0 = false, found1 = false;
    for (const Track& tr : t.tracks()) {
        if (tr.id == id0) found0 = true;
        if (tr.id == id1) found1 = true;
    }
    CHECK(found0);
    CHECK(found1);
}

TEST_CASE("tracker: скорость оценивается и предсказывается") {
    Tracker t(testCfg());
    t.update(0.0, {det(100, 100, 20, 40)});
    t.update(0.1, {det(102, 100, 20, 40)});
    t.update(0.2, {det(104, 100, 20, 40)});
    t.update(0.3, {det(106, 100, 20, 40)});
    t.update(0.4, {det(108, 100, 20, 40)});
    REQUIRE(t.tracks().size() == 1);
    const Track& tr = t.tracks()[0];
    // EMA с tau=0.25с догоняет ~20 px/с не мгновенно, но направление верное.
    CHECK(tr.vel.x > 5.f);
    CHECK(tr.vel.x < 40.f);
    // Пропуск кадра: предсказанная рамка уезжает вперёд по скорости.
    const Rect2f p = t.predictedBox(tr, 0.5);
    CHECK(p.x > tr.box.x);
}