#include <cstring>
#include <vector>

#include <doctest/doctest.h>

#include "media/yuv.hpp"

using namespace argus;

TEST_CASE("yuv: размеры плоскостей 4:2:0") {
    yuv::Image420 img;
    img.alloc(10, 8);
    CHECK(img.w == 10);
    CHECK(img.h == 8);
    CHECK(img.y.size() == 80);
    CHECK(img.u.size() == 20);  // хрома: ceil(10/2) x ceil(8/2) = 5x4
    CHECK(img.v.size() == 20);
}

TEST_CASE("yuv: нейтральный серый") {
    const yuv::Color g = yuv::Color::fromRgb255(128, 128, 128);
    CHECK(g.y == doctest::Approx(126).epsilon(2.f));
    CHECK(g.u == doctest::Approx(128).epsilon(1.f));
    CHECK(g.v == doctest::Approx(128).epsilon(1.f));
}

TEST_CASE("yuv: fillRect пишет во все три плоскости и клипует") {
    yuv::Image420 img;
    img.alloc(16, 16);
    yuv::fillRect(img, 8, 8, 64, 64, yuv::Color::fromRgb255(255, 0, 0));
    // Полная заливка правым нижним квадрантом с клипом.
    CHECK(img.y[8 * 16 + 8] != 16);          // Y изменился (16 = фон)
    CHECK(img.u[4 * 8 + 4] != 128);          // U изменился
    CHECK(img.y[7 * 16 + 7] == 16);          // вне ректа — нет
}

TEST_CASE("yuv: NV12 -> 420 корректно расщепляет UV") {
    // Кадр 2x2: Y (4 байта) + чередованный UV (2 байта).
    const int w = 2, h = 2;
    std::vector<uint8_t> nv12{16, 20, 30, 40,   // Y
                               80, 90};          // U, V
    yuv::Image420 dst;
    yuv::nv12To420(nv12.data(), w, w, h, dst);
    CHECK(dst.y.size() == 4);
    CHECK(dst.u.size() == 1);
    CHECK(dst.y[0] == 16);
    CHECK(dst.y[1] == 20);
    CHECK(dst.y[2] == 30);
    CHECK(dst.y[3] == 40);
    CHECK(dst.u[0] == 80);
    CHECK(dst.v[0] == 90);
}

TEST_CASE("yuv: YUY2 -> 420 берёт хрому из чётных строк") {
    // 2x2: макропиксель [Y0 U Y1 V] в каждой строке.
    const int w = 2, h = 2;
    std::vector<uint8_t> yuy2{10, 60, 20, 70,   // строка 0
                              30, 61, 40, 71};  // строка 1
    yuv::Image420 dst;
    yuv::yuy2To420(yuy2.data(), 4, w, h, dst);
    CHECK(dst.y.size() == 4);
    CHECK(dst.y[0] == 10);
    CHECK(dst.y[1] == 20);
    CHECK(dst.y[2] == 30);
    CHECK(dst.y[3] == 40);
    CHECK(dst.u[0] == 60);  // хрома из строки 0
    CHECK(dst.v[0] == 70);
}