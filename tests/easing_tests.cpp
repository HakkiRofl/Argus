#include <algorithm>

#include <doctest/doctest.h>

#include "util/easing.hpp"

using namespace argus;

TEST_CASE("easing: границы и монотонность") {
    CHECK(anim::smoothstep(-1.f) == 0.f);
    CHECK(anim::smoothstep(2.f) == 1.f);
    CHECK(anim::easeOutCubic(0.f) == 0.f);
    CHECK(anim::easeOutCubic(1.f) == 1.f);
    CHECK(anim::easeInCubic(0.f) == 0.f);
    CHECK(anim::easeInOutCubic(1.f) == 1.f);
    CHECK(anim::easeOutBack(0.f) == doctest::Approx(0.f).epsilon(0.01f));
    CHECK(anim::easeOutBack(1.f) == doctest::Approx(1.f));
}

TEST_CASE("easing: пружина сходится к цели без перелётов") {
    float x = 0.f, v = 0.f;
    const float tau = 0.05f;
    float dt = 1.f / 60.f;
    float maxOvershoot = 0.f;
    for (int i = 0; i < 120; ++i) {
        x = anim::springStep(x, v, 10.f, tau, dt);
        maxOvershoot = std::max(maxOvershoot, x);
    }
    CHECK(x == doctest::Approx(10.f).epsilon(0.01f));
    // Критическое демпфирование: перелёт < 1%.
    CHECK(maxOvershoot < 10.1f);
}

TEST_CASE("геометрия: IoU") {
    const Rect2f a{0, 0, 10, 10};
    CHECK(iou(a, a) == doctest::Approx(1.f));
    CHECK(iou(a, Rect2f{5, 5, 10, 10}) == doctest::Approx(25.f / 175.f));
    CHECK(iou(a, Rect2f{100, 100, 5, 5}) == 0.f);
    CHECK(iou(a, Rect2f{10, 10, 5, 5}) == 0.f);  // касание углами
}

TEST_CASE("геометрия: fitRectInto сохраняет аспект") {
    const Rect2f fit = fitRectInto({640, 360}, {0, 0, 800, 600});
    CHECK(fit.w <= 800.f);
    CHECK(fit.h <= 600.f);
    CHECK((fit.w / fit.h) == doctest::Approx(640.f / 360.f).epsilon(0.01f));
    // Центрирование по вертикали.
    CHECK(fit.y == doctest::Approx((600.f - fit.h) * 0.5f));
}

TEST_CASE("геометрия: inflate") {
    const Rect2f r{10, 10, 20, 20};
    const Rect2f big = r.inflate(2.f);
    CHECK(big.x == doctest::Approx(0.f));
    CHECK(big.w == doctest::Approx(40.f));
}