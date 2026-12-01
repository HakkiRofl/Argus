#pragma once
// Application — оркестратор Argus: конфиг, жизненный цикл модулей,
// главный цикл (события -> данные -> логика -> рендер), режимы видов.
//
// Потоки: захват (в источниках), декод (DecodePool), детекция
// (DetectorService) — IO; логика и рендер — только главный поток.

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "capture/camera_manager.hpp"
#include "detect/detector_service.hpp"
#include "discovery/beacon_listener.hpp"
#include "media/decode_pool.hpp"
#include "render/gallery.hpp"
#include "render/overlay.hpp"
#include "render/renderer.hpp"
#include "sentinel/config.hpp"
#include "targeting/targeting.hpp"
#include "tracking/tracker.hpp"
#include "ui/panel.hpp"

#include <SDL.h>

namespace argus {

class Application {
public:
    struct Args {
        std::string configPath = "config/default.toml";
        bool listCameras = false;
        bool demo = false;
        std::string serverUrl;             ///< переопределить url сервера
        std::vector<std::string> addUrls;   ///< http://... добавить как камеры
    };

    Application() = default;
    ~Application();
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    /// Полный запуск (init..loop..shutdown). Возврат: код выхода.
    int run(const Args& args);

    // --- API для панели (Panel::render -> buildPanel) -----------------------
    void buildPanel();
    [[nodiscard]] std::vector<std::pair<SourceConfig, std::string>> cameraStatuses() const;
    [[nodiscard]] std::vector<DiscoveredCamera> discovered() const {
        return discovery_ ? discovery_->snapshot() : std::vector<DiscoveredCamera>{};
    }
    [[nodiscard]] const Config& config() const { return cfg_; }
    [[nodiscard]] ViewMode mode() const { return mode_; }
    [[nodiscard]] double fps() const { return fps_; }
    [[nodiscard]] int peopleCount() const { return peopleCount_; }
    void setMode(ViewMode m);
    void addHttpCamera(const std::string& url, const std::string& name);
    void removeCamera(const CameraId& id);
    void applyDetectorSettings();
    [[nodiscard]] std::string testServerConnection();

private:
    bool init(const Args& args);
    void shutdown();
    void loop();
    void handleEvent(const SDL_Event& e);
    void pump(double now, double dt);
    void updateLogic(double now, double dt);
    void draw(double now, double dt);
    void drawFocus(double now);
    void drawWall(double now, double dt);
    void drawGrid(double now);
    [[nodiscard]] Rect2f contentRect() const;
    void ensureTracker(const CameraId& cam);
    [[nodiscard]] const CameraId& activeCam() const;
    void zoomTargetWindow(Rect2f& out) const;

    Config cfg_{};
    ViewMode mode_ = ViewMode::Wall;
    bool running_ = false;
    bool zoomEnabled_ = true;

    Renderer renderer_;
    Panel panel_;
    CameraManager cams_;
    std::unique_ptr<DecodePool> pool_;
    std::unique_ptr<DetectorService> detector_;
    std::unique_ptr<BeaconListener> discovery_;

    std::vector<CameraId> camIds_;
    std::map<CameraId, std::unique_ptr<Tracker>> trackers_;
    Targeting targeting_{TargetingConfig{}};
    Gallery gallery_{TargetingConfig{}};

    size_t activeCamIdx_ = 0;
    struct ZoomState {
        Rect2f rect{};
        Rect2f vel{};   ///< пружинные скорости x/y/w/h
        bool inited = false;
    } zoom_;
    double fps_ = 0.0;
    int peopleCount_ = 0;
    std::string panelNote_;  // результат «Проверить соединение»
};

} // namespace argus