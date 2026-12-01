#pragma once
// Контракты подключаемых модулей Argus.
// Расширяемость системы держится на двух интерфейсах:
//   * ICameraSource  — новый источник видео (USB / HTTP-MJPEG / файл / синтетика)
//   * IDetectorBackend — новый детектор (удалённый сервер YOLO / локальный ONNX / стаб)

#include <memory>
#include <string>
#include <vector>

#include "sentinel/frame.hpp"

namespace argus {

enum class SourceKind { UsbMf, HttpMjpeg, Synthetic };

inline const char* sourceKindName(SourceKind k) {
    switch (k) {
        case SourceKind::UsbMf:    return "usb";
        case SourceKind::HttpMjpeg:return "http";
        case SourceKind::Synthetic:return "synthetic";
    }
    return "?";
}

/// Описание источника (строка из [sources] в config.toml).
struct SourceConfig {
    std::string name;      ///< человекочитаемое имя ("CAM-1")
    std::string id;        ///< стабильный id (генерируется при загрузке)
    SourceKind  kind = SourceKind::HttpMjpeg;
    std::string url;       ///< для http: http://ip:81/stream
    int  deviceIndex = -1; ///< для usb: индекс Media Foundation
    int  width  = 0;       ///< 0 = авто (нативное разрешение)
    int  height = 0;
    int  maxFps = 24;      ///< ограничение частоты источника
    bool enabled = true;
    int  seed = 1;         ///< для synthetic: сид сцены
};

/// Источник кадров. Реализация владеет своим потоком захвата.
class ICameraSource {
public:
    virtual ~ICameraSource() = default;

    [[nodiscard]] virtual const SourceConfig& config() const = 0;

    /// Запуск захвата в отдельном потоке. Можно вызывать один раз.
    virtual void start(IFrameSink& sink) = 0;

    /// Остановка (join потока). Деструктор обязан сам останавливаться.
    virtual void stop() = 0;

    [[nodiscard]] virtual bool isRunning() const = 0;

    /// Живое состояние для HUD: fps, ошибки и т.п.
    [[nodiscard]] virtual std::string statusLine() const = 0;
};

} // namespace argus