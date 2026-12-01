#include <vector>

#include <doctest/doctest.h>

#include "render/gallery.hpp"
#include "sentinel/config.hpp"

using namespace argus;

namespace {
PersonEntry person(const std::string& cam, uint64_t id, double age) {
    PersonEntry p;
    p.cam = cam;
    p.camName = cam;
    p.trackId = id;
    p.box = Rect2f{10, 10, 40, 80};
    p.conf = 0.9f;
    p.ageSec = age;
    return p;
}
TargetingConfig cfg() {
    TargetingConfig c;
    c.wallMaxSlots = 20;
    c.wallRotateSec = 3.f;
    return c;
}
} // namespace

TEST_CASE("gallery: пустой список — пустые тайлы") {
    Gallery g(cfg());
    g.update(0.0, 0.016, {}, Rect2f{0, 0, 800, 600});
    CHECK(g.tiles().empty());
}

TEST_CASE("gallery: человек появляется и исчезает с анимацией") {
    Gallery g(cfg());
    std::vector<PersonEntry> people{person("cam", 1, 5.0)};
    g.update(0.0, 0.016, people, Rect2f{0, 0, 800, 600});
    REQUIRE(g.tiles().size() == 1);
    CHECK_FALSE(g.tiles()[0].dying);

    // Плавное появление: сразу после спавна alpha < 1.
    CHECK(g.tiles()[0].alpha < 1.f);
    // Несколько тиков alpha доходит до 1.
    for (int i = 0; i < 60; ++i) g.update(0.016 * i, 0.016, people, Rect2f{0, 0, 800, 600});
    CHECK(g.tiles()[0].alpha == doctest::Approx(1.f));

    // Пропал -> dying -> удаляется.
    for (int i = 0; i < 40; ++i) g.update(1.0 + i * 0.016, 0.016, {}, Rect2f{0, 0, 800, 600});
    CHECK(g.tiles().empty());
}

TEST_CASE("gallery: тайл приходит в свою ячейку") {
    Gallery g(cfg());
    std::vector<PersonEntry> people{person("cam", 1, 5.0)};
    const Rect2f content{10, 50, 1000, 600};
    g.update(0.0, 0.016, people, content);
    for (int i = 0; i < 120; ++i) {
        g.update(0.016 * (i + 1), 0.016, people, content);
    }
    REQUIRE(g.tiles().size() == 1);
    const Rect2f& cur = g.tiles()[0].cur;
    const Rect2f& tgt = g.tiles()[0].slotTarget;
    CHECK(cur.x == doctest::Approx(tgt.x).epsilon(1.f));
    CHECK(cur.y == doctest::Approx(tgt.y).epsilon(1.f));
    CHECK(cur.w == doctest::Approx(tgt.w).epsilon(1.f));
}

TEST_CASE("gallery: карусель подсветки вращается по слотам") {
    Gallery g(cfg());
    std::vector<PersonEntry> people{person("a", 1, 5.0), person("b", 2, 4.0),
                                    person("c", 3, 3.0)};
    const Rect2f content{0, 0, 1200, 800};
    g.update(0.0, 0.016, people, content);
    for (int i = 0; i < 60; ++i) g.update(0.016 * (i + 1), 0.016, people, content);
    int highlighted = 0;
    for (const Gallery::Tile& t : g.tiles()) highlighted += t.highlighted ? 1 : 0;
    CHECK(highlighted == 1);  // ровно один подсвечен
}