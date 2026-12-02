#include "capture/camera_manager.hpp"

#include <algorithm>

#include "capture/mjpeg_source.hpp"
#include "capture/synthetic_source.hpp"
#include "util/log.hpp"

#ifdef _WIN32
#include "capture/mf_camera_source.hpp"
#endif

namespace argus {

namespace {

std::unique_ptr<ICameraSource> makeSource(const SourceConfig& cfg) {
    switch (cfg.kind) {
        case SourceKind::HttpMjpeg:
            return std::make_unique<MjpegSource>(cfg);
        case SourceKind::Synthetic:
            return std::make_unique<SyntheticSource>(cfg);
        case SourceKind::UsbMf:
#ifdef _WIN32
            return std::make_unique<MfCameraSource>(cfg);
#else
            ARGUS_LOG_ERROR("source '%s': USB (Media Foundation) — только Windows",
                            cfg.name.c_str());
            return nullptr;
#endif
    }
    return nullptr;
}

std::string defaultId(const SourceConfig& cfg, size_t index) {
    switch (cfg.kind) {
        case SourceKind::HttpMjpeg: return "http:" + cfg.url;
        case SourceKind::UsbMf:    return "usb:" + std::to_string(cfg.deviceIndex);
        case SourceKind::Synthetic: return "synthetic:" + std::to_string(index);
    }
    return "src:" + std::to_string(index);
}

} // namespace

CameraManager::~CameraManager() { stop(); }

void CameraManager::start(const std::vector<SourceConfig>& sources) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const SourceConfig& cfg : sources) {
        if (!cfg.enabled) continue;
        SourceConfig effective = cfg;
        if (effective.id.empty()) effective.id = defaultId(effective, lanes_.size());

        auto lane = std::make_unique<Lane>();
        lane->cfg = effective;
        auto source = makeSource(effective);
        if (!source) continue;
        lane->source = std::move(source);
        const CameraId id = effective.id;
        lanes_[id] = std::move(lane);

        // Источник стартует и кладёт кадры в onFrame() этого менеджера.
        lanes_[id]->source->start(*this);
        ARGUS_LOG_INFO("camera '%s' (%s) registered as [%s]", effective.name.c_str(),
                       sourceKindName(effective.kind), id.c_str());
    }
}

void CameraManager::stop() {
    std::vector<std::unique_ptr<Lane>> lanes;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [id, lane] : lanes_) lanes.push_back(std::move(lane));
        lanes_.clear();
    }
    // Останавливаем источники ВНЕ лока: их потоки зовут onFrame -> lock.
    for (auto& lane : lanes) {
        if (lane->source) lane->source->stop();
        lane->display.close();
        if (lane->detect) lane->detect->close();
    }
}
    bool CameraManager::addSource(SourceConfig cfg) {
    ICameraSource* raw = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (cfg.id.empty()) cfg.id = defaultId(cfg, lanes_.size());
        if (lanes_.count(cfg.id) != 0) return false;

        auto lane = std::make_unique<Lane>();
        lane->cfg = cfg;
        auto source = makeSource(cfg);
        if (!source) return false;

        raw = source.get();                 // запомнили адрес
        lane->source = std::move(source);   // передали владение дорожке
        lanes_[cfg.id] = std::move(lane);
    }
    // Стартуем вне лока: поток источника сразу начнёт звать onFrame -> lock.
    raw->start(*this);
    ARGUS_LOG_INFO("camera '%s' added on the fly as [%s]",
                   cfg.name.c_str(), cfg.id.c_str());
    return true;
}

std::shared_ptr<Mailbox<Frame>> CameraManager::detectMailbox(const CameraId& id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = lanes_.find(id);
    return it == lanes_.end() ? nullptr : it->second->detect;
}

void CameraManager::removeSource(const CameraId& id) {
    std::unique_ptr<Lane> lane;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = lanes_.find(id);
        if (it == lanes_.end()) return;
        lane = std::move(it->second);
        lanes_.erase(it);
    }
    if (lane && lane->source) lane->source->stop();
    if (lane) {
        // Будим воркер детектора (если он в waitNewest). Mailbox живёт,
        // пока воркер держит свой shared_ptr — поэтому lane может быть
        // разрушен сразу после.
        lane->display.close();
        if (lane->detect) lane->detect->close();
    }
}

std::vector<CameraId> CameraManager::ids() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<CameraId> out;
    out.reserve(lanes_.size());
    for (const auto& [id, lane] : lanes_) out.push_back(id);
    return out;
}

std::vector<SourceConfig> CameraManager::sourceConfigs() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<SourceConfig> out;
    out.reserve(lanes_.size());
    for (const auto& [id, lane] : lanes_) out.push_back(lane->cfg);
    return out;
}

CameraManager::Lane* CameraManager::lane(const CameraId& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = lanes_.find(id);
    return it == lanes_.end() ? nullptr : it->second.get();
}

std::vector<std::pair<SourceConfig, std::string>> CameraManager::statusLines() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::pair<SourceConfig, std::string>> out;
    out.reserve(lanes_.size());
    for (const auto& [id, lane] : lanes_) {
        out.emplace_back(lane->cfg, lane->source ? lane->source->statusLine() : "off");
    }
    return out;
}

void CameraManager::onFrame(Frame&& frame) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = lanes_.find(frame.camera);
    if (it == lanes_.end()) return;
    Lane& lane = *it->second;
    // Дисплейная копия нужна только если есть непрочитанное потребителем:
    // просто кладём копию — DisplayMailbox перезапишет её новым кадром.
    lane.display.push(frame);  // копия
    lane.detect->push(std::move(frame));
}

} // namespace argus