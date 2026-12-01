#include "media/yuv.hpp"

#include <algorithm>
#include <cstring>

namespace argus::yuv {

void Image420::alloc(int width, int height) {
    w = std::max(0, width);
    h = std::max(0, height);
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;
    y.assign(static_cast<size_t>(w) * h, 16);
    u.assign(static_cast<size_t>(cw) * ch, 128);
    v.assign(static_cast<size_t>(cw) * ch, 128);
}

void Image420::planes(uint8_t* p[3], int st[3]) const {
    p[0] = const_cast<uint8_t*>(y.data());
    p[1] = const_cast<uint8_t*>(u.data());
    p[2] = const_cast<uint8_t*>(v.data());
    const int cw = (w + 1) / 2;
    st[0] = w;
    st[1] = cw;
    st[2] = cw;
}

void Image420::planes(const uint8_t* p[3], int st[3]) const {
    p[0] = y.data();
    p[1] = u.data();
    p[2] = v.data();
    const int cw = (w + 1) / 2;
    st[0] = w;
    st[1] = cw;
    st[2] = cw;
}

Color Color::fromRgb255(int r, int g, int b) {
    // BT.601 limited range
    float y = 0.257f * r + 0.504f * g + 0.098f * b + 16.f;
    float u = -0.148f * r - 0.291f * g + 0.439f * b + 128.f;
    float v = 0.439f * r - 0.368f * g - 0.071f * b + 128.f;
    auto cl = [](float f) -> uint8_t {
        const int i = static_cast<int>(f + 0.5f);
        return static_cast<uint8_t>(i < 16 ? 16 : (i > 235 ? 235 : i));
    };
    auto clc = [](float f) -> uint8_t {
        const int i = static_cast<int>(f + 0.5f);
        return static_cast<uint8_t>(i < 0 ? 0 : (i > 255 ? 255 : i));
    };
    return Color{cl(y), clc(u), clc(v)};
}

void fillRect(Image420& img, int x, int y, int w, int h, Color c) {
    if (img.empty() || w <= 0 || h <= 0) return;
    const int x0 = std::max(0, x);
    const int y0 = std::max(0, y);
    const int x1 = std::min(img.w, x + w);
    const int y1 = std::min(img.h, y + h);
    if (x0 >= x1 || y0 >= y1) return;

    const int cw = (img.w + 1) / 2;
    for (int row = y0; row < y1; ++row)
        std::memset(&img.y[static_cast<size_t>(row) * img.w + x0], c.y,
                    static_cast<size_t>(x1 - x0));

    const int uy0 = y0 / 2, uy1 = (y1 + 1) / 2;
    const int ux0 = x0 / 2, ux1 = (x1 + 1) / 2;
    for (int row = uy0; row < uy1; ++row) {
        std::memset(&img.u[static_cast<size_t>(row) * cw + ux0], c.u,
                    static_cast<size_t>(ux1 - ux0));
        std::memset(&img.v[static_cast<size_t>(row) * cw + ux0], c.v,
                    static_cast<size_t>(ux1 - ux0));
    }
}

void fillCircle(Image420& img, float cx, float cy, float r, Color c) {
    if (img.empty() || r <= 0.f) return;
    const int x0 = std::max(0, static_cast<int>(cx - r));
    const int x1 = std::min(img.w, static_cast<int>(cx + r) + 1);
    const int y0 = std::max(0, static_cast<int>(cy - r));
    const int y1 = std::min(img.h, static_cast<int>(cy + r) + 1);
    const float r2 = r * r;
    for (int py = y0; py < y1; ++py) {
        for (int px = x0; px < x1; ++px) {
            const float dx = px + 0.5f - cx;
            const float dy = py + 0.5f - cy;
            if (dx * dx + dy * dy > r2) continue;
            img.y[static_cast<size_t>(py) * img.w + px] = c.y;
            const int cux = px / 2, cuy = py / 2;
            const int cw = (img.w + 1) / 2;
            img.u[static_cast<size_t>(cuy) * cw + cux] = c.u;
            img.v[static_cast<size_t>(cuy) * cw + cux] = c.v;
        }
    }
}

void nv12To420(const uint8_t* src, int srcStride, int w, int h, Image420& dst) {
    if (!src || w <= 0 || h <= 0) return;
    dst.alloc(w, h);
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;

    for (int row = 0; row < h; ++row)
        std::memcpy(&dst.y[static_cast<size_t>(row) * w],
                    src + static_cast<size_t>(row) * srcStride, w);

    const uint8_t* uv = src + static_cast<size_t>(srcStride) * h;
    for (int row = 0; row < ch; ++row) {
        const uint8_t* srcRow = uv + static_cast<size_t>(row) * srcStride;
        uint8_t* uRow = &dst.u[static_cast<size_t>(row) * cw];
        uint8_t* vRow = &dst.v[static_cast<size_t>(row) * cw];
        for (int col = 0; col < cw; ++col) {
            uRow[col] = srcRow[col * 2];
            vRow[col] = srcRow[col * 2 + 1];
        }
    }
}

void yuy2To420(const uint8_t* src, int srcStride, int w, int h, Image420& dst) {
    if (!src || w <= 0 || h <= 0) return;
    dst.alloc(w, h);
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;

    for (int row = 0; row < h; ++row) {
        const uint8_t* srcRow = src + static_cast<size_t>(row) * srcStride;
        uint8_t* yRow = &dst.y[static_cast<size_t>(row) * w];
        for (int px = 0; px < w; ++px) {
            yRow[px] = srcRow[px * 2];
        }
        // Хрома: из чётных строк, каждый макропиксель даёт одну UV-пару.
        if (row % 2 == 0 && row / 2 < ch) {
            const int pairs = (w + 1) / 2;
            uint8_t* uRow = &dst.u[static_cast<size_t>(row / 2) * cw];
            uint8_t* vRow = &dst.v[static_cast<size_t>(row / 2) * cw];
            for (int c = 0; c < pairs && c < cw; ++c) {
                uRow[c] = srcRow[c * 4 + 1];
                vRow[c] = srcRow[c * 4 + 3];
            }
        }
    }
}

void rgbTo420(const uint8_t* src, int srcStride, int w, int h, Image420& dst) {
    if (!src || w <= 0 || h <= 0) return;
    dst.alloc(w, h);
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;

    for (int row = 0; row < h; ++row) {
        const uint8_t* rgb = src + static_cast<size_t>(row) * srcStride;
        uint8_t* yRow = &dst.y[static_cast<size_t>(row) * w];
        for (int px = 0; px < w; ++px) {
            const Color c = Color::fromRgb255(rgb[px * 3], rgb[px * 3 + 1], rgb[px * 3 + 2]);
            yRow[px] = c.y;
            if (row % 2 == 0 && px % 2 == 0) {
                const int cuy = row / 2, cux = px / 2;
                dst.u[static_cast<size_t>(cuy) * cw + cux] = c.u;
                dst.v[static_cast<size_t>(cuy) * cw + cux] = c.v;
            }
        }
        (void)ch;
    }
}

} // namespace argus::yuv