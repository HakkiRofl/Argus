#pragma once
// Тонкая обёртка над TurboJPEG (tj3 API, libjpeg-turbo 3.0.x).
// ВАЖНО: все вызовы TurboJPEG собраны здесь и только здесь — если версия
// библиотекы сменится, чинить надо один файл.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace argus::jpeg {

struct ImageInfo {
    int width = 0;
    int height = 0;
    int subsamp = 0;   ///< TJSAMP_*; 420 — «наш» быстрый путь
};

/// Масштаб при декодировании. libjpeg поддерживает факторы, кратные 1/8;
/// мы используем только {1/1, 1/2, 1/4, 1/8}.
struct Scale {
    int num = 1;
    int denom = 1;
};
constexpr Scale kFull{1, 1};
constexpr Scale kHalf{1, 2};
constexpr Scale kQuarter{1, 4};
constexpr Scale kEighth{1, 8};

/// ceil(v * num / denom), как TJSCALED.
inline int scaledDim(int v, Scale s) {
    return (v * s.num + s.denom - 1) / s.denom;
}

/// Подобрать фактор из {full, half, quarter, eighth}: самый резкий,
/// при котором scaledDim(srcW) <= maxW.
inline Scale pickScale(int srcW, int srcH, int maxW, int maxH) {
    const Scale candidates[] = {kFull, kHalf, kQuarter, kEighth};
    for (const Scale s : candidates) {
        if (scaledDim(srcW, s) <= maxW && scaledDim(srcH, s) <= maxH) return s;
    }
    return kEighth;
}

/// Быстрый разбор заголовка JPEG (без декодирования).
[[nodiscard]] bool readHeader(const uint8_t* data, size_t size, ImageInfo& out);

/// Декод в планарный YUV 4:2:0 (порядок плоскостей Y, U, V — как IYUV/SDL).
/// planes[i]/strides[i] — 3 шт: Y (w*h), U и V (w/2 * h/2); буфер выделяет вызов.
/// Если исходник не 4:2:0 — прозрачный фолбэк через RGB (дороже, но корректно).
[[nodiscard]] bool decodeToYUV420(const uint8_t* data, size_t size, Scale scale,
                                  uint8_t* planes[3], int strides[3]);

/// Кодирование YUV 4:2:0 в JPEG (используется источниками без MJPEG).
[[nodiscard]] bool encodeYUV420(const uint8_t* const planes[3], const int strides[3],
                                int width, int height, int quality,
                                std::vector<uint8_t>& out);

/// Поиск полного JPEG-фрейма (SOI..EOI включительно) в буфере MJPEG-потока.
/// [begin, end) — диапазон кадра; begin == end == npos -> не найден.
[[nodiscard]] bool findJpegFrame(const uint8_t* data, size_t size,
                                 size_t& begin, size_t& end);

} // namespace argus::jpeg