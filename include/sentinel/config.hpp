#pragma once
// Конфигурация Argus (config/default.toml, см. Docs/CONFIG.md).
// Секционная структура — прямой слепок дерева TOML, чтобы не плодить
// промежуточные слои при загрузке.

#include <string>
#include <vector>

#include "sentinel/i_camera_source.hpp"

namespace argus {

enum class ViewMode { Focus, Wall, Grid };
inline const char* viewModeName(ViewMode m) {
    switch (m) {
        case ViewMode::Focus: return "focus";
        case ViewMode::Wall:  return "wall";
        case ViewMode::Grid:  return "grid";
    }
    return "?";
}

enum class DetectorBackendKind { None, Stub, Remote };

struct AppConfig {
    ViewMode startMode = ViewMode::Wall;
    bool fullscreen = false;
    bool vsync = true;
    bool showPanel = true;        ///< Dear ImGui панель (переключается по F1)
    float hudScale = 1.0f;
};

struct RenderConfig {
    int   windowWidth = 1280;
    int   windowHeight = 720;
    int   maxDecodeFps = 24;      ///< декод JPEG на камеру для показа
    int   maxDecodeWidth = 1600; ///< выше — декод с масштабом 1/2
};

struct DetectorConfig {
    DetectorBackendKind backend = DetectorBackendKind::Remote;
    std::string serverUrl = "http://127.0.0.1:8000";
    int  requestTimeoutMs = 2000;
    int  maxSendWidth = 480;     ///< до какой ширины сжимаем JPEG перед отправкой
    int  maxFps = 8;              ///< максимум запросов к серверу на камеру
    float minConf = 0.35f;       ///< фильтр на клиенте (на сервере тоже)
    bool onlyPersonClass = true;
};

struct TrackerConfig {
    float iouMatchThreshold = 0.25f;
    int   minHitsToConfirm  = 2;
    int   maxMissesToDrop   = 24;
    float boxSmoothTau      = 0.10f; ///< сек, постоянная EMA-сглаживания рамки
    float velSmoothTau      = 0.25f;
};

struct TargetingConfig {
    float acquireTime = 0.45f;   ///< сек анимации «захвата» цели
    float lostTime     = 0.60f;  ///< сек анимации потери
    float followTau    = 0.12f;  ///< пружина следования рамки
    float zoomFactor   = 2.0f;   ///< кино-зум на главной цели (клавиша Space)
    float manualHoldSec = 5.0f;  ///< сколько держится ручная цель после клика
    float wallRotateSec = 6.0f;  ///< период ротации подсветки в «стене людей»
    int   wallMaxSlots  = 20;
};

struct DiscoveryConfig {
    bool enabled = true;
    int  port = 50505;           ///< UDP-порт маячков ESP32-CAM
};

struct Config {
    AppConfig     app;
    RenderConfig  render;
    DetectorConfig detector;
    TrackerConfig tracker;
    TargetingConfig targeting;
    DiscoveryConfig discovery;
    std::vector<SourceConfig> sources;

    /// Относительные пути резолвятся от каталога конфига.
    std::string configDir;
};

/// Загрузка из TOML; отсутствующие ключи -> значения по умолчанию выше.
/// Имена источников отсутствующих в TOML генерируются автоматически.
[[nodiscard]] Config loadConfig(const std::string& path);

} // namespace argus