#include "media/jpeg.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

#include <turbojpeg.h>

#include "media/yuv.hpp"
#include "util/log.hpp"

namespace argus::jpeg {

namespace {

/// RAII-обёртка tjhandle (все ошибки TurboJPEG читаются через tj3GetErrorStr).
class Handle {
public:
    explicit Handle(int initType) : h_(tj3Init(initType)) {}
    ~Handle() {
        if (h_) tj3Destroy(h_);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    [[nodiscard]] tjhandle get() const { return h_; }

private:
    tjhandle h_ = nullptr;
};

void copyPlane(uint8_t* dst, int dstStride, const uint8_t* src, int srcStride,
               int width, int rows) {
    if (width <= 0 || rows <= 0) return;
    for (int row = 0; row < rows; ++row) {
        std::memcpy(dst + static_cast<size_t>(row) * dstStride,
                    src + static_cast<size_t>(row) * srcStride, width);
    }
}

} // namespace

bool readHeader(const uint8_t* data, size_t size, ImageInfo& out) {
    if (!data || size < 4) return false;
    Handle d(TJINIT_DECOMPRESS);
    if (!d.get()) return false;
    if (tj3DecompressHeader(d.get(), data, size) != 0) {
        ARGUS_LOG_WARN("jpeg: readHeader failed: %s", tj3GetErrorStr(d.get()));
        return false;
    }
    out.width = tj3Get(d.get(), TJPARAM_JPEGWIDTH);
    out.height = tj3Get(d.get(), TJPARAM_JPEGHEIGHT);
    out.subsamp = tj3Get(d.get(), TJPARAM_SUBSAMP);
    return out.width > 0 && out.height > 0;
}

bool decodeToYUV420(const uint8_t* data, size_t size, Scale scale,
                     uint8_t* planes[3], int strides[3]) {
    if (!data || size == 0 || !planes || !strides) return false;

    Handle d(TJINIT_DECOMPRESS);
    if (!d.get()) return false;
    if (tj3DecompressHeader(d.get(), data, size) != 0) {
        ARGUS_LOG_WARN("jpeg: header: %s", tj3GetErrorStr(d.get()));
        return false;
    }

    const int srcW = tj3Get(d.get(), TJPARAM_JPEGWIDTH);
    const int srcH = tj3Get(d.get(), TJPARAM_JPEGHEIGHT);
    const int subsamp = tj3Get(d.get(), TJPARAM_SUBSAMP);
    const int precision = tj3Get(d.get(), TJPARAM_PRECISION);
    const int dstW = scaledDim(srcW, scale);
    const int dstH = scaledDim(srcH, scale);
    if (dstW <= 0 || dstH <= 0) return false;

    // Быстрый путь: 8-бит 4:2:0 — сразу в плоскости вызова (напр., SDL-текстуру).
    if (subsamp == TJSAMP_420 && precision == 8) {
        if (tj3SetScalingFactor(d.get(), tjscalingfactor{scale.num, scale.denom}) == 0) {
            uint8_t* dst[3] = {planes[0], planes[1], planes[2]};
            int st[3] = {strides[0], strides[1], strides[2]};
            if (tj3DecompressToYUVPlanes8(d.get(), data, size, dst, st) == 0) {
                return true;
            }
            ARGUS_LOG_WARN("jpeg: decode planes: %s", tj3GetErrorStr(d.get()));
        }
    }

    // Фолбэк (4:2:2, 4:4:4, gray и т.п.): RGB -> 4:2:0.
    std::vector<uint8_t> rgb(static_cast<size_t>(dstW) * dstH * 3);
    if (tj3SetScalingFactor(d.get(), tjscalingfactor{scale.num, scale.denom}) != 0) {
        return false;
    }
    if (tj3Decompress8(d.get(), data, size, rgb.data(), dstW * 3, TJPF_RGB) != 0) {
        ARGUS_LOG_WARN("jpeg: decode rgb: %s", tj3GetErrorStr(d.get()));
        return false;
    }
    yuv::Image420 tmp;
    yuv::rgbTo420(rgb.data(), dstW * 3, dstW, dstH, tmp);

    const int cw = (dstW + 1) / 2;
    const int ch = (dstH + 1) / 2;
    copyPlane(planes[0], strides[0], tmp.y.data(), tmp.w, dstW, dstH);
    copyPlane(planes[1], strides[1], tmp.u.data(), cw, cw, ch);
    copyPlane(planes[2], strides[2], tmp.v.data(), cw, cw, ch);
    return true;
}

bool encodeYUV420(const uint8_t* const planes[3], const int strides[3],
                  int width, int height, int quality, std::vector<uint8_t>& out) {
    if (!planes || !strides || width <= 0 || height <= 0) return false;
    Handle c(TJINIT_COMPRESS);
    if (!c.get()) return false;
    tj3Set(c.get(), TJPARAM_SUBSAMP, TJSAMP_420);
    tj3Set(c.get(), TJPARAM_QUALITY, quality);

    const uint8_t* src[3] = {planes[0], planes[1], planes[2]};
    const int cw = (width + 1) / 2;
    int st[3] = {strides[0] ? strides[0] : width,
                strides[1] ? strides[1] : cw,
                strides[2] ? strides[2] : cw};

    unsigned char* jpegBuf = nullptr;
    size_t jpegSize = 0;
    if (tj3CompressFromYUVPlanes8(c.get(), src, width, st, height, &jpegBuf, &jpegSize) != 0) {
        ARGUS_LOG_WARN("jpeg: encode: %s", tj3GetErrorStr(c.get()));
        if (jpegBuf) tj3Free(jpegBuf);
        return false;
    }
    out.assign(jpegBuf, jpegBuf + jpegSize);
    tj3Free(jpegBuf);
    return true;
}

bool findJpegFrame(const uint8_t* data, size_t size, size_t& begin, size_t& end) {
    if (!data || size < 4) return false;
    size_t soi = size;
    for (size_t i = 0; i + 1 < size; ++i) {
        if (data[i] == 0xFF && data[i + 1] == 0xD8) {
            soi = i;
            break;
        }
    }
    if (soi == size) return false;
    for (size_t i = soi + 2; i + 1 < size; ++i) {
        if (data[i] == 0xFF && data[i + 1] == 0xD9) {
            begin = soi;
            end = i + 2;
            return true;
        }
    }
    return false;
}

} // namespace argus::jpeg