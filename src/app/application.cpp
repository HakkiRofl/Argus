#include "app/application.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <thread>

#include <SDL.h>
#include <imgui.h>

#include "capture/mf_camera_source.hpp"
#include "capture/mjpeg_source.hpp"
#include "detect/composite_backend.hpp"
#include "media/jpeg.hpp"
#include "sentinel/version.hpp"
#include "util/easing.hpp"
#include "util/log.hpp"
#include "util/time.hpp"

namespace argus {

Application::~Application() { shutdown(); }

int Application::run(const Args& args) {
    if (args.listCameras) {
        printf("=== USB-камеры (Media Foundation) ===\n");
        int idx = 0;
        for (const UsbCameraInfo& c : listUsbCameras()) {
            printf("  [%d] %s\n        %s\n", c.index, c.name.c_str(),
                   c.symbolicLink.c_str());
            ++idx;
        }
        if (idx == 0) printf("  (камеры не найдены)\n");
        return 0;
    }
    if (!init(args)) {
        shutdown();
        return 1;
    }
    loop();
    shutdown();
    return 0;
}

bool Application::init(const Args& args) {
    cfg_ = loadConfig(args.configPath);
    if (args.demo) {
        cfg_.sources.clear();
        cfg_.detector.backend = DetectorBackendKind::Stub;
    }
    if (!args.serverUrl.empty()) cfg_.detector.serverUrl = args.serverUrl;

    mode_ = cfg_.app.startMode;

    // --- Источники ---------------------------------------------------------
    std::vector<SourceConfig> sources = cfg_.sources;
    for (const std::string& url : args.addUrls) {
        SourceConfig s;
        s.name = "CAM-" + std::to_string(sources.size() + 1);
        s.kind = SourceKind::HttpMjpeg;
        s.url = url;
        s.enabled = true;
        sources.push_back(std::move(s));
    }
    if (sources.empty()) {
        // Автообнаружение USB (только если пользователь ничего не задал).
        for (const UsbCameraInfo& usb : listUsbCameras()) {
            SourceConfig s;
            s.name = usb.name.empty() ? ("USB-" + std::to_string(usb.index)) : usb.name;
            s.kind = SourceKind::UsbMf;
            s.deviceIndex = usb.index;
            s.enabled = true;
            sources.push_back(std::move(s));
        }
    }
    if (sources.empty()) {
        // Совсем нет камер: включаем демо-сцену.
        SourceConfig s;
        s.name = "DEMO";
        s.kind = SourceKind::Synthetic;
        s.seed = 7;
        s.enabled = true;
        sources.push_back(std::move(s));
        if (cfg_.detector.backend == DetectorBackendKind::Remote) {
            cfg_.detector.backend = DetectorBackendKind::Stub;
        }
        ARGUS_LOG_INFO("источников нет — включаю ДЕМО-сцену (см. --help)");
    }

    if (!renderer_.init(cfg_.app, cfg_.render)) return false;
    if (!panel_.init(renderer_)) return false;

    cams_.start(sources);
    camIds_ = cams_.ids();
    if (camIds_.empty()) {
        ARGUS_LOG_ERROR("ни одного источника не удалось создать");
        return false;
    }

    // --- Пул декодирования --------------------------------------------------
    const unsigned hc = std::max(1u, std::thread::hardware_concurrency());
    const int poolThreads = (int)std::clamp<unsigned>(hc / 4, 1, 4);
    pool_ = std::make_unique<DecodePool>(poolThreads, cfg_.render.maxDecodeWidth,
                                         std::max(600, cfg_.render.maxDecodeWidth * 2));
    pool_->start();

    // --- Детектор -----------------------------------------------------------
    targeting_.setConfig(cfg_.targeting);
    gallery_.setConfig(cfg_.targeting);
    applyDetectorSettings();

    // --- Discovery ----------------------------------------------------------
    discovery_ = std::make_unique<BeaconListener>(cfg_.discovery);
    discovery_->start();

    for (const CameraId& id : camIds_) ensureTracker(id);

    zoom_.inited = false;
    running_ = true;
    ARGUS_LOG_INFO("Argus v%s: запуск, %zu камер(ы)", kVersion, camIds_.size());
    return true;
}

void Application::shutdown() {
    if (!running_ && !pool_ && detector_.load() == nullptr) return;
    running_ = false;

    if (probeThread_.joinable()) probeThread_.join();  // фоновая проверка сервера
    if (applyThread_.joinable()) applyThread_.join();  // не даём swap'у пересечься
    detector_.store(nullptr);  // 1: стоп воркеров детекции (до камер!)
    cams_.stop();            // 2: стоп источников
    if (pool_) pool_->stop();  // 3: стоп декод-пула
    if (discovery_) discovery_->stop();
    trackers_.clear();
    camIds_.clear();
    panel_.shutdown();
    renderer_.shutdown();
    ARGUS_LOG_INFO("Argus: остановлен");
}

void Application::loop() {
    double last = nowSec();
    fps_ = 0.0;
    while (running_) {
        const double now = nowSec();
        double dt = now - last;
        last = now;
        if (dt > 0.1) dt = 0.1;  // зажим после сну/лагов

        SDL_Event e{};
        while (SDL_PollEvent(&e)) {
            panel_.processEvent(e);
            handleEvent(e);
        }

        pump(now, dt);
        updateLogic(now, dt);
        draw(now, dt);
        renderer_.present();

        fps_ = fps_ == 0.0 ? (1.0 / std::max(1e-4, dt))
                           : (fps_ * 0.9 + (1.0 / std::max(1e-4, dt)) * 0.1);
    }
}

void Application::handleEvent(const SDL_Event& e) {
    if (e.type == SDL_QUIT) {
        running_ = false;
        return;
    }
    if (e.type == SDL_KEYDOWN) {
        const SDL_Keycode key = e.key.keysym.sym;
        if (key == SDLK_ESCAPE) { running_ = false; return; }
        if (key == SDLK_1) setMode(ViewMode::Focus);
        if (key == SDLK_2) setMode(ViewMode::Wall);
        if (key == SDLK_3) setMode(ViewMode::Grid);
        if (key == SDLK_F1) cfg_.app.showPanel = !cfg_.app.showPanel;
        if (key == SDLK_SPACE && mode_ == ViewMode::Focus) {
            zoomEnabled_ = !zoomEnabled_;
        }
        if (key == SDLK_TAB) {
            if (!camIds_.empty()) activeCamIdx_ = (activeCamIdx_ + 1) % camIds_.size();
        }
        if (key == SDLK_F11) {
            const Uint32 flags = SDL_GetWindowFlags(renderer_.window());
            const bool fs = (flags & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
            SDL_SetWindowFullscreen(renderer_.window(),
                                    fs ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
        }
    }
}

void Application::pump(double /*now*/, double /*dt*/) {
    // 1) кадры из источников -> пул декодирования;
    // 2) свежие YUV -> текстуры SDL;
    // 3) результаты детекции -> трекеры.
    for (const CameraId& id : camIds_) {
        if (auto* lane = cams_.lane(id)) {
            while (auto frame = lane->display.consumeNewest()) {
                pool_->submit(*frame);
            }
        }
        if (auto decoded = pool_->consume(id)) {
            renderer_.updateCamera(*decoded);
        }
        if (auto det = detector_.load()) {
            if (auto* box = det->results(id)) {
                while (auto set = box->consumeNewest()) {
                    auto it = trackers_.find(id);
                    if (it != trackers_.end() && set->result.ok) {
                        it->second->update(set->frameTs, set->result.detections);
                    }
                }
            }
        }
    }
}

void Application::updateLogic(double now, double dt) {
    // Список камер мог измениться из панели.
    camIds_ = cams_.ids();
    for (const CameraId& id : camIds_) ensureTracker(id);

    targeting_.setConfig(cfg_.targeting);
    gallery_.setConfig(cfg_.targeting);

    int totalPeople = 0;
    for (const CameraId& id : camIds_) {
        Tracker* tracker = trackers_[id].get();
        const Vec2f srcSize = renderer_.cameraSourceSize(id);
        targeting_.update(id, now, dt,
                          tracker ? tracker->tracks() : std::vector<Track>{},
                          srcSize);
        if (tracker) {
            for (const Track& t : tracker->tracks()) {
                if (t.confirmed) ++totalPeople;
            }
        }
    }
    peopleCount_ = totalPeople;  // для HUD

    // Стена людей.
    if (mode_ == ViewMode::Wall) {
        std::vector<PersonEntry> people;
        people.reserve(static_cast<size_t>(std::max(0, totalPeople)));
        for (const CameraId& id : camIds_) {
            const std::string camName =
                cams_.lane(id) ? cams_.lane(id)->cfg.name : id;
            for (const TargetAnim& a : targeting_.anims(id)) {
                if (a.phase == TargetPhase::Lost || a.alpha <= 0.05f) continue;
                PersonEntry p;
                p.cam = id;
                p.camName = camName;
                p.trackId = a.trackId;
                p.box = a.box;
                p.conf = a.conf;
                p.ageSec = now - a.bornTs;
                people.push_back(std::move(p));
            }
        }
        gallery_.update(now, dt, people, contentRect());
    }

    // Пружина кино-зума (focus-режим).
    if (mode_ == ViewMode::Focus) {
        Rect2f target;
        zoomTargetWindow(target);
        if (!zoom_.inited) {
            zoom_.rect = target;
            zoom_.vel = {};
            zoom_.inited = true;
        } else {
            const float tau = 0.25f;
            zoom_.rect.x = anim::springStep(zoom_.rect.x, zoom_.vel.x, target.x, tau, dt);
            zoom_.rect.y = anim::springStep(zoom_.rect.y, zoom_.vel.y, target.y, tau, dt);
            zoom_.rect.w = anim::springStep(zoom_.rect.w, zoom_.vel.w, target.w, tau, dt);
            zoom_.rect.h = anim::springStep(zoom_.rect.h, zoom_.vel.h, target.h, tau, dt);
        }
    }
}

void Application::ensureTracker(const CameraId& cam) {
    if (trackers_.count(cam) == 0) {
        trackers_[cam] = std::make_unique<Tracker>(cfg_.tracker);
    }
}

const CameraId& Application::activeCam() const {
    static const CameraId kEmpty{};
    if (camIds_.empty()) return kEmpty;
    return camIds_[std::min(activeCamIdx_, camIds_.size() - 1)];
}

Rect2f Application::contentRect() const {
    const int w = renderer_.outputWidth();
    const int h = renderer_.outputHeight();
    const float pad = 12.f;
    const float hudH = 32.f * std::max(0.6f, cfg_.app.hudScale);
    return Rect2f{pad, hudH + pad, (float)w - pad * 2.f, (float)h - hudH - pad * 2.f};
}

void Application::zoomTargetWindow(Rect2f& out) const {
    const CameraId& cam = activeCam();
    const Vec2f srcSize = renderer_.cameraSourceSize(cam);
    if (srcSize.x <= 0 || srcSize.y <= 0) {
        out = Rect2f{0, 0, 640, 360};
        return;
    }
    if (!zoomEnabled_) {
        out = Rect2f{0, 0, srcSize.x, srcSize.y};
        return;
    }
    const TargetAnim* prim = nullptr;
    for (const TargetAnim& a : targeting_.anims(cam)) {
        if (a.primary && a.phase != TargetPhase::Lost) {
            prim = &a;
            break;
        }
    }
    if (!prim) {
        out = Rect2f{0, 0, srcSize.x, srcSize.y};
        return;
    }
    const float zf = std::max(1.5f, cfg_.targeting.zoomFactor);
    const float zw = srcSize.x / zf;
    const float zh = srcSize.y / zf;
    const Vec2f c = prim->springBox.center();
    Rect2f r{c.x - zw * 0.5f, c.y - zh * 0.5f, zw, zh};
    r.x = clampf(r.x, 0.f, std::max(0.f, srcSize.x - r.w));
    r.y = clampf(r.y, 0.f, std::max(0.f, srcSize.y - r.h));
    out = r;
}

void Application::draw(double now, double dt) {
    (void)dt;
    renderer_.clear(colors::kBg);
    switch (mode_) {
        case ViewMode::Focus: drawFocus(now); break;
        case ViewMode::Wall:  drawWall(now, dt); break;
        case ViewMode::Grid:  drawGrid(now); break;
    }
    // HUD.
    overlay::HudInfo hud;
    hud.mode = std::string(viewModeName(mode_)) + (zoomEnabled_ && mode_ == ViewMode::Focus ? " [ZOOM]" : "");
    hud.cameraName = activeCam();
    hud.fps = fps_;
    hud.camCount = (int)camIds_.size();
    hud.peopleCount = peopleCount_;
    auto det = detector_.load();
    hud.backend = det ? det->backendName() : "none";
    if (det) {
        hud.serverLatencyMs = det->lastLatencyMs();
        const double age = det->lastOkAgeSec();
        hud.serverOnline = age >= 0 && age < 5.0;
        if (!det->lastError().empty() && !hud.serverOnline) {
            hud.note = det->lastError();
        }
    }
    overlay::drawHud(renderer_, hud, cfg_.app.hudScale);
    // Панель поверх.
    if (cfg_.app.showPanel) panel_.render(renderer_, *this);
}

void Application::drawFocus(double now) {
    const CameraId& cam = activeCam();
    const std::string camName = cams_.lane(cam) ? cams_.lane(cam)->cfg.name : cam;
    const Vec2f srcSize = renderer_.cameraSourceSize(cam);
    const Rect2f content = contentRect();
    const Rect2f fit = fitRectInto(srcSize, content);

    if (renderer_.hasCamera(cam)) {
        const Rect2f zoom = (zoom_.inited && zoom_.rect.w > 1.f)
                                ? zoom_.rect
                                : Rect2f{0, 0, srcSize.x, srcSize.y};
        renderer_.drawCamera(cam, fit, &zoom);

        // Маппинг координат кадра -> экран (с учётом зум-окна).
        const float sx = zoom.w > 0.f ? fit.w / zoom.w : 1.f;
        const float sy = zoom.h > 0.f ? fit.h / zoom.h : 1.f;
        auto mapPt = [&](Vec2f p) {
            return Vec2f{fit.x + (p.x - zoom.x) * sx, fit.y + (p.y - zoom.y) * sy};
        };
        auto mapRect = [&](Rect2f r) {
            return Rect2f{fit.x + (r.x - zoom.x) * sx, fit.y + (r.y - zoom.y) * sy,
                          r.w * sx, r.h * sy};
        };

        // Оверлеи всех целей камеры.
        for (const TargetAnim& a : targeting_.anims(cam)) {
            overlay::TargetVisual v;
            v.trackId = a.trackId;
            v.rect = mapRect(a.springBox);
            v.alpha = a.alpha;
            v.phase = a.phase;
            v.phaseT = a.phaseT;
            v.primary = a.primary;
            v.conf = a.conf;
            v.trail.reserve(a.trail.size());
            for (const Vec2f& pt : a.trail) v.trail.push_back(mapPt(pt));
            overlay::drawTargetOverlay(renderer_, v, now, cfg_.targeting,
                                       cfg_.app.hudScale);
        }
    } else {
        overlay::drawNoSignal(renderer_, fit, camName, cfg_.app.hudScale);
    }

    // Рамка-«окно» вокруг видимой области.
    renderer_.drawRect(fit.inflate(1.03f), 1.f, colors::kFrame);
}

void Application::drawWall(double now, double /*dt*/) {
    const float scale = std::max(0.6f, cfg_.app.hudScale);

    if (gallery_.tiles().empty()) {
        const Rect2f content = contentRect();
        renderer_.drawText("ЛЮДЕЙ НЕ ОБНАРУЖЕНО", {content.center().x, content.center().y},
                           (int)(15 * scale), colors::kTextDim, TextAnchor::Center);
        renderer_.drawText("убедитесь, что детектор включён и камеры видят людей",
                           {content.center().x, content.center().y + 22 * scale},
                           (int)(11 * scale), colors::kTextDim, TextAnchor::Center);
        return;
    }

    for (const Gallery::Tile& t : gallery_.tiles()) {
        const Rect2f tile = t.cur;
        if (tile.w < 2 || tile.h < 2) continue;

        // Фон тайла.
        renderer_.fillRect(tile, colors::kBg);

        const Vec2f srcSize = renderer_.cameraSourceSize(t.person.cam);
        if (renderer_.hasCamera(t.person.cam) && srcSize.x > 0 && srcSize.y > 0) {
            // Живой кроп: рамка человека + поля 45%.
            Rect2f crop = t.person.box.inflate(1.9f);
            crop.w = std::min(crop.w, srcSize.x);
            crop.h = std::min(crop.h, srcSize.y);
            crop.x = clampf(crop.x, 0.f, srcSize.x - crop.w);
            crop.y = clampf(crop.y, 0.f, srcSize.y - crop.h);
            const Rect2f dst = fitRectInto({crop.w, crop.h}, tile);
            renderer_.drawCamera(t.person.cam, dst, &crop);

            // Рамка человека внутри кропа (мини-скобки).
            const float s = crop.w > 0 ? dst.w / crop.w : 1.f;
            const Rect2f personOnTile{
                dst.x + (t.person.box.x - crop.x) * s,
                dst.y + (t.person.box.y - crop.y) * s,
                t.person.box.w * s, t.person.box.h * s};
            overlay::drawMiniBrackets(renderer_, personOnTile, 1.5f,
                                       colors::kAccent.withAlpha(
                                           (uint8_t)(t.alpha * 255)));
        } else {
            overlay::drawNoSignal(renderer_, tile, t.person.camName, scale);
        }

        // Появление/исчезание: затемняющая плашка (эмулирует alpha).
        if (t.alpha < 0.995f) {
            renderer_.fillRect(tile, colors::kBg.withAlpha(
                (uint8_t)((1.f - t.alpha) * 235)));
        }

        // Рамка тайла.
        renderer_.drawRect(tile, t.highlighted ? 2.f : 1.f,
                           t.highlighted ? colors::kHot : colors::kBorder);

        // Пульс подсвеченного тайла.
        if (t.highlighted) {
            const float pulse = 2.f + 1.5f * (0.5f + 0.5f * std::sin((float)now * 4.f));
            renderer_.drawRect(tile.inflate(1.f + pulse * 0.004f), pulse,
                                colors::kHot.withAlpha(70));
        }

        // Подпись.
        char label[96];
        std::snprintf(label, sizeof(label), "TRK-%03llu | %s | %.0f%%",
                      (unsigned long long)(t.person.trackId % 1000),
                      t.person.camName.c_str(), t.person.conf * 100.f);
        renderer_.drawText(label, {tile.x + 8, tile.bottom() - 20 * scale},
                           (int)(11 * scale), colors::kText.withAlpha(
                               (uint8_t)(t.alpha * 255)));
    }
}

void Application::drawGrid(double now) {
    const float scale = std::max(0.6f, cfg_.app.hudScale);
    const Rect2f content = contentRect();
    const int n = (int)camIds_.size();
    if (n == 0) return;
    const int cols = std::max(1, (int)std::ceil(std::sqrt((double)n)));
    const int rows = std::max(1, (int)std::ceil((double)n / cols));
    const float gap = 8.f;
    const float cw = (content.w - gap * (float)(cols + 1)) / (float)cols;
    const float ch = (content.h - gap * (float)(rows + 1)) / (float)rows;

    for (int i = 0; i < n; ++i) {
        const int col = i % cols;
        const int row = i / cols;
        const Rect2f cell{content.x + gap + (float)col * (cw + gap),
                          content.y + gap + (float)row * (ch + gap), cw, ch};
        const CameraId& cam = camIds_[(size_t)i];
        const std::string camName = cams_.lane(cam) ? cams_.lane(cam)->cfg.name : cam;
        const Vec2f srcSize = renderer_.cameraSourceSize(cam);
        const Rect2f fit = fitRectInto(srcSize, cell);

        if (renderer_.hasCamera(cam)) {
            renderer_.drawCamera(cam, fit);
            // Мини-оверлеи: рамки целей (маппинг cell-fit).
            const float sx = srcSize.x > 0 ? fit.w / srcSize.x : 1.f;
            const float sy = srcSize.y > 0 ? fit.h / srcSize.y : 1.f;
            for (const TargetAnim& a : targeting_.anims(cam)) {
                overlay::TargetVisual v;
                v.trackId = a.trackId;
                v.rect = Rect2f{fit.x + a.springBox.x * sx, fit.y + a.springBox.y * sy,
                                a.springBox.w * sx, a.springBox.h * sy};
                v.alpha = a.alpha;
                v.phase = a.phase;
                v.phaseT = a.phaseT;
                v.primary = a.primary && (size_t)i == activeCamIdx_;
                v.conf = a.conf;
                overlay::drawTargetOverlay(renderer_, v, now, cfg_.targeting, scale);
            }
        } else {
            overlay::drawNoSignal(renderer_, fit, camName, scale);
        }

        renderer_.drawRect(fit.inflate(1.04f), 1.f,
                           (size_t)i == activeCamIdx_ ? colors::kAccent : colors::kFrame);
        renderer_.drawText(camName, {fit.x + 6, fit.y + 4}, (int)(11 * scale),
                           colors::kText.withAlpha(200));
    }
}

std::vector<std::pair<SourceConfig, std::string>> Application::cameraStatuses() const {
    return cams_.statusLines();
}

void Application::setMode(ViewMode m) {
    if (mode_ == m) return;
    mode_ = m;
    zoom_.inited = false;
    ARGUS_LOG_INFO("режим: %s", viewModeName(mode_));
}

void Application::addHttpCamera(const std::string& url, const std::string& name) {
    SourceConfig s;
    s.name = name.empty() ? ("CAM-" + std::to_string(cams_.ids().size() + 1)) : name;
    s.kind = SourceKind::HttpMjpeg;
    s.url = url;
    // Совпадает с CameraManager::defaultId для HttpMjpeg.
    // Раньше брали ids.back() из std::map — это НЕ только что добавленная
    // камера (порядок ключей алфавитный), и детектор не получал воркер.
    s.id = "http:" + url;
    s.enabled = true;
    if (!cams_.addSource(s)) return;
    const std::vector<CameraId> ids = cams_.ids();
    camIds_ = ids;
    ensureTracker(s.id);
    // Сериализуемся с applyDetectorSettings: если swap сейчас в полёте,
    // новый детектор подхватит камеру через sync-цикл в applyThread_.
    {
        std::lock_guard<std::mutex> lock(detectorSwapMutex_);
        if (auto det = detector_.load()) det->addCamera(s.id);
    }
}

void Application::removeCamera(const CameraId& id) {
    cams_.removeSource(id);
    trackers_.erase(id);
    targeting_.removeCamera(id);
    camIds_ = cams_.ids();
    if (activeCamIdx_ >= camIds_.size() && !camIds_.empty()) {
        activeCamIdx_ = camIds_.size() - 1;
    }
}

void Application::applyDetectorSettings() {
    // Если фоновая смена уже идёт — не накапливаем «Применить», пропускаем клик.
    if (applyRunning_.exchange(true)) {
        ARGUS_LOG_INFO("детектор: применение уже выполняется, клик пропущен");
        return;
    }
    if (applyThread_.joinable()) applyThread_.join();

    // Снимок конфига делаем в UI-потоке: пользователь может менять поля
    // слайдеров сразу после клика.
    const DetectorConfig dcfg = cfg_.detector;
    std::map<CameraId, int> seeds;
    for (const SourceConfig& s : cams_.sourceConfigs()) {
        if (s.kind == SourceKind::Synthetic) seeds[s.id] = s.seed;
    }

    applyThread_ = std::thread(
        [this, dcfg, seeds = std::move(seeds)]() mutable {
            // 1) Снимаем текущий детектор и глушим его ЗДЕСЬ, в фоне.
            //    Именно этот join раньше блокировал UI (воркер в
            //    RemoteBackend::detect с таймаутами до ~3 с).
            std::shared_ptr<DetectorService> oldDet;
            {
                std::lock_guard<std::mutex> lock(detectorSwapMutex_);
                oldDet = detector_.exchange(std::shared_ptr<DetectorService>{});
            }
            if (oldDet) {
                oldDet->stop();   // явный stop здесь — join в фоновом потоке
                oldDet.reset();
            }

            if (dcfg.backend == DetectorBackendKind::None) {
                ARGUS_LOG_INFO("детектор: выключен");
                applyRunning_ = false;
                return;
            }

            // 2) Собираем новый бэкенд и стартуем — тоже в фоне.
            std::unique_ptr<IDetectorBackend> backend;
            if (dcfg.backend == DetectorBackendKind::Stub) {
                backend = std::make_unique<StubBackend>(std::move(seeds));
            } else {
                backend = std::make_unique<CompositeBackend>(std::move(seeds), dcfg);
            }
            auto newDet = std::make_shared<DetectorService>(dcfg);
            newDet->start(std::move(backend), cams_);

            // 3) Публикуем новый детектор — атомарно.
            {
                std::lock_guard<std::mutex> lock(detectorSwapMutex_);
                detector_.store(newDet);
            }
            // 4) Sync: подхватываем камеры, добавленные в cams_ пока мы
            //    свапали (их мог не увидеть newDet->start(); addCamera
            //    идемпотентен — для уже известных сразу return).
            for (const auto& id : cams_.ids()) newDet->addCamera(id);

            applyRunning_ = false;
        });
}

void Application::startServerProbe() {
    if (probeRunning_) return;                 // повторный клик игнорируем
    if (probeThread_.joinable()) probeThread_.join();  // прибрать прошлый поток
    probeResult_.clear();
    probeRunning_ = true;
    // Копируем настройки в потоке UI (дальше панель может их менять).
    const DetectorConfig cfg = cfg_.detector;
    probeThread_ = std::thread([this, cfg] {
        RemoteBackend probe(cfg);
        std::string note;
        const bool ok = probe.health(note);
        probeResult_ = ok ? ("OK: " + note) : ("ОШИБКА: " + note);
        probeRunning_ = false;  // после записи результата
    });
}

void Application::buildPanel() {
    if (!cfg_.app.showPanel) return;

    ImGui::SetNextWindowPos(ImVec2(12, 46), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(370, 0), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Argus — панель управления")) {
        ImGui::End();
        return;
    }

    ImGui::TextColored(ImVec4(0.25f, 0.91f, 0.70f, 1.f), "ARGUS v%s", kVersion);
    ImGui::SameLine();
    ImGui::TextDisabled(" %.0f fps | людей: %d", fps_, peopleCount_);
    ImGui::Separator();

    // --- Вид (клавиши 1/2/3) ---------------------------------------------------
    if (ImGui::RadioButton("Фокус (наведение)", mode_ == ViewMode::Focus)) {
        setMode(ViewMode::Focus);
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Стена людей", mode_ == ViewMode::Wall)) {
        setMode(ViewMode::Wall);
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Мозаика", mode_ == ViewMode::Grid)) {
        setMode(ViewMode::Grid);
    }
    if (mode_ == ViewMode::Focus) {
        ImGui::Checkbox("Кино-зум на цели (Space)", &zoomEnabled_);
    }
    ImGui::Separator();

    // --- Детектор ---------------------------------------------------------------
    ImGui::Text("Распознавание (отдельный модуль):");
    const char* backends[] = {"Сервер YOLO (сеть)", "Стаб (демо)", "Выключен"};
    int cur = cfg_.detector.backend == DetectorBackendKind::Remote ? 0
             : (cfg_.detector.backend == DetectorBackendKind::Stub ? 1 : 2);
    if (ImGui::Combo("Бэкенд", &cur, backends, 3)) {
        cfg_.detector.backend = cur == 0 ? DetectorBackendKind::Remote
                                : (cur == 1 ? DetectorBackendKind::Stub
                                            : DetectorBackendKind::None);
        applyDetectorSettings();
    }
    if (cfg_.detector.backend == DetectorBackendKind::Remote) {
        char url[280];
        std::snprintf(url, sizeof(url), "%s", cfg_.detector.serverUrl.c_str());
        if (ImGui::InputText("URL сервера", url, sizeof(url))) {
            cfg_.detector.serverUrl = url;
        }
        if (ImGui::Button("Проверить")) startServerProbe();
        ImGui::SameLine();
        if (ImGui::Button("Применить")) applyDetectorSettings();
        if (applyRunning()) {
            ImGui::SameLine();
            ImGui::TextDisabled("применяю…");
        }
        if (probeRunning()) {
            ImGui::TextDisabled("Проверяю сервер... (UI не блокируется)");
        } else if (!probeResult_.empty()) {
            ImGui::TextWrapped("%s", probeResult_.c_str());
        }
        ImGui::SliderFloat("Порог уверенности", &cfg_.detector.minConf, 0.05f, 0.9f);
        ImGui::SliderInt("Ширина отправки", &cfg_.detector.maxSendWidth, 240, 960);
        ImGui::SliderInt("Запросов/сек на камеру", &cfg_.detector.maxFps, 2, 20);
    }
    ImGui::Separator();

    // --- Камеры -------------------------------------------------------------------
    ImGui::Text("Камеры:");
    for (const auto& [src, status] : cameraStatuses()) {
        ImGui::PushID(src.id.c_str());
        ImGui::Bullet();
        ImGui::Text("%s [%s]", src.name.c_str(), sourceKindName(src.kind));
        ImGui::SameLine();
        ImGui::TextDisabled("%s", status.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("x")) removeCamera(src.id);
        ImGui::PopID();
    }
    static char newUrl[256] = "";
    static char newName[64] = "";
    ImGui::InputTextWithHint("##url", "http://ip:81/stream", newUrl, sizeof(newUrl));
    ImGui::SameLine();
    ImGui::InputTextWithHint("имя", "CAM-N", newName, sizeof(newName));
    if (ImGui::Button("Добавить камеру (HTTP/MJPEG)") && newUrl[0]) {
        addHttpCamera(newUrl, newName);
        newUrl[0] = 0;
    }

    // --- Discovery --------------------------------------------------------------------
    const std::vector<DiscoveredCamera> found = discovered();
    if (!found.empty()) {
        ImGui::Separator();
        ImGui::Text("Найдено в сети (UDP-маячки):");
        for (const DiscoveredCamera& d : found) {
            ImGui::PushID(d.key.c_str());
            ImGui::Bullet();
            ImGui::Text("%s %s:%d", d.name.c_str(), d.ip.c_str(), d.port);
            ImGui::SameLine();
            if (ImGui::SmallButton("+ добавить")) {
                char url[128];
                std::snprintf(url, sizeof(url), "http://%s:%d/stream", d.ip.c_str(), d.port);
                addHttpCamera(url, d.name);
            }
            ImGui::PopID();
        }
    }
    ImGui::Separator();

    // --- Наведение ------------------------------------------------------------------------
    ImGui::Text("Параметры наведения:");
    if (ImGui::SliderFloat("Захват, с", &cfg_.targeting.acquireTime, 0.15f, 1.5f)) {
        targeting_.setConfig(cfg_.targeting);
    }
    if (ImGui::SliderFloat("Зум на цели, x", &cfg_.targeting.zoomFactor, 1.5f, 4.f)) {
        targeting_.setConfig(cfg_.targeting);
    }
    if (ImGui::SliderFloat("Ротация стены, с", &cfg_.targeting.wallRotateSec, 2.f, 20.f)) {
        targeting_.setConfig(cfg_.targeting);
        gallery_.setConfig(cfg_.targeting);
    }
    ImGui::SliderFloat("HUD масштаб", &cfg_.app.hudScale, 0.6f, 2.f);
    ImGui::Separator();
    ImGui::TextDisabled("F1 — панель | F11 — полный экран | Tab — камера | Esc — выход");
    ImGui::End();
}

} // namespace argus
