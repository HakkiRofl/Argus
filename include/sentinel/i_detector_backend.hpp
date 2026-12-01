#pragma once
// Детекция людей вынесена в отдельный модуль (требование ТЗ).
// Бэкенд — синхронный вызов «кадр -> детекции»; служебный слой
// DetectorService крутит по потоку на камеру и не грузит сеть
// лишними запросами (in-flight <= 1 на камеру).

#include <string>
#include <vector>

#include "sentinel/detection.hpp"
#include "sentinel/frame.hpp"

namespace argus {

class IDetectorBackend {
public:
    virtual ~IDetectorBackend() = default;

    [[nodiscard]] virtual std::string name() const = 0;

    /// Блокирующий вызов; потокобезопасен. Может занимать сетевое время.
    /// Возвращает детекции в координатах ПЕРЕДАННОГО кадра (frame->srcW/H).
    [[nodiscard]] virtual DetectResult detect(const Frame& frame) = 0;
};

} // namespace argus