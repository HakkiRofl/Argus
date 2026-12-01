#include <algorithm>
#include <vector>

#include <doctest/doctest.h>

#include "media/jpeg.hpp"
#include "media/yuv.hpp"

using namespace argus;

namespace {
/// Синтетический «шумовой» кадр (детерминированный).
yuv::Image420 makeTestImage(int w, int h, int seed) {
    yuv::Image420 img;
    img.alloc(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int v = (x * 7 + y * 13 + seed) % 256;
            img.y[static_cast<size_t>(y) * w + x] = (uint8_t)(v);
        }
    }
    std::fill(img.u.begin(), img.u.end(), (uint8_t)(100 + seed % 50));
    std::fill(img.v.begin(), img.v.end(), (uint8_t)(150 + seed % 40));
    return img;
}
} // namespace

TEST_CASE("jpeg: кодек 4:2:0 round-trip возвращает те же размеры") {
    yuv::Image420 img = makeTestImage(64, 48, 3);
    const uint8_t* planes[3] = {img.y.data(), img.u.data(), img.v.data()};
    int strides[3] = {img.w, (img.w + 1) / 2, (img.w + 1) / 2};

    std::vector<uint8_t> jpeg;
    REQUIRE(jpeg::encodeYUV420(planes, strides, 64, 48, 90, jpeg));
    REQUIRE(jpeg.size() > 100);

    jpeg::ImageInfo info;
    REQUIRE(jpeg::readHeader(jpeg.data(), jpeg.size(), info));
    CHECK(info.width == 64);
    CHECK(info.height == 48);

    yuv::Image420 back;
    back.alloc(64, 48);
    uint8_t* outPlanes[3] = {back.y.data(), back.u.data(), back.v.data()};
    int outStrides[3] = {back.w, (back.w + 1) / 2, (back.w + 1) / 2};
    REQUIRE(jpeg::decodeToYUV420(jpeg.data(), jpeg.size(), jpeg::kFull,
                                  outPlanes, outStrides));

    // JPEG с потерями, но Y близок (±12 — щедрый порог для q=90).
    int maxDiff = 0;
    for (size_t i = 0; i < img.y.size(); ++i) {
        const int d = std::abs((int)img.y[i] - (int)back.y[i]);
        maxDiff = std::max(maxDiff, d);
    }
    CHECK(maxDiff <= 12);
}

TEST_CASE("jpeg: масштабированный декод уменьшает кадр") {
    yuv::Image420 img = makeTestImage(64, 48, 5);
    const uint8_t* planes[3] = {img.y.data(), img.u.data(), img.v.data()};
    int strides[3] = {img.w, (img.w + 1) / 2, (img.w + 1) / 2};
    std::vector<uint8_t> jpeg;
    REQUIRE(jpeg::encodeYUV420(planes, strides, 64, 48, 85, jpeg));

    yuv::Image420 half;
    half.alloc(32, 24);
    uint8_t* hp[3] = {half.y.data(), half.u.data(), half.v.data()};
    int hs[3] = {half.w, (half.w + 1) / 2, (half.w + 1) / 2};
    REQUIRE(jpeg::decodeToYUV420(jpeg.data(), jpeg.size(), jpeg::kHalf, hp, hs));
    CHECK(half.y.size() == 32 * 24);
}

TEST_CASE("jpeg: pickScale выбирает наибольший влезающий фактор") {
    CHECK(jpeg::pickScale(1920, 1080, 480, 270).num == 1);
    CHECK(jpeg::pickScale(1920, 1080, 480, 270).denom == 4);
    CHECK(jpeg::pickScale(1920, 1080, 5000, 5000).num == 1);
    CHECK(jpeg::pickScale(1920, 1080, 5000, 5000).denom == 1);
    CHECK(jpeg::pickScale(3840, 2160, 480, 270).denom == 8);
}

TEST_CASE("jpeg: findJpegFrame находит SOI/EOI") {
    const uint8_t stream[] = {0x11, 0x22, 0xFF, 0xD8, 0xAA, 0xBB, 0xFF, 0xD9, 0x33};
    size_t begin = 0, end = 0;
    REQUIRE(jpeg::findJpegFrame(stream, sizeof(stream), begin, end));
    CHECK(begin == 2);
    CHECK(end == 8);
}

#include <algorithm>