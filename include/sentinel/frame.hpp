#pragma once
// Канонический формат кадра внутри Argus — JPEG (байты).
// Решение (ADR-003): MJPEG-камеры (USB и ESP32-CAM) отдают JPEG —
// он проходит систему без перекодирования; для отправки на сервер
// распознавания JPEG лишь масштабируется (tjTransform). Распаковка в
// YUV 4:2:0 происходит один раз — прямо в текстуру SDL.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sentinel/types.hpp"

namespace argus {

/// Один кадр камеры. Value-тип: кадры свободно перемещаются между потоками.
struct Frame {
    CameraId camera;              ///< владеющая камера
    uint64_t seq = 0;            ///< порядковый номер кадра у источника
    double   ts  = 0.0;          ///< метка времени, сек (steady-часы приложения)
    uint32_t srcW = 0;          ///< ширина исходного кадра, px
    uint32_t srcH = 0;          ///< высота исходного кадра, px
    std::vector<uint8_t> jpeg;  ///< каноническое представление (JPEG)

    [[nodiscard]] Vec2f size() const { return {static_cast<float>(srcW), static_cast<float>(srcH)}; }
    [[nodiscard]] bool  empty() const { return jpeg.empty() || srcW == 0 || srcH == 0; }
};

/// Куда источник кладёт кадры. Реализация (CameraManager) обязана быть
/// потокобезопасной и не блокировать источник надолго (mailbox, drop-oldest).
class IFrameSink {
public:
    virtual ~IFrameSink() = default;
    virtual void onFrame(Frame&& frame) = 0;
};

} // namespace argus