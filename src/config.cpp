#include "sentinel/config.hpp"

#include <filesystem>

#include <toml++/toml.hpp>

#include "util/log.hpp"

namespace argus {

namespace {
ViewMode viewModeFrom(const std::string& s) {
    if (s == "focus") return ViewMode::Focus;
    if (s == "grid") return ViewMode::Grid;
    return ViewMode::Wall;
}
SourceKind sourceKindFrom(const std::string& s) {
    if (s == "usb" || s == "mf") return SourceKind::UsbMf;
    if (s == "synthetic" || s == "demo") return SourceKind::Synthetic;
    return SourceKind::HttpMjpeg;
}
} // namespace

Config loadConfig(const std::string& path) {
    Config c;

    std::error_code ec;
    const std::filesystem::path p(path);
    if (p.has_parent_path()) {
        c.configDir = p.parent_path().string();
    } else {
        c.configDir = std::filesystem::current_path(ec).string();
    }

    if (!std::filesystem::exists(p, ec)) {
        ARGUS_LOG_WARN("config '%s' не найден — используются значения по умолчанию",
                        path.c_str());
        return c;
    }

    try {
        const toml::table tbl = toml::parse_file(path);

        if (const auto app = tbl["app"].as_table()) {
            c.app.startMode = viewModeFrom((*app)["mode"].value_or("wall"));
            c.app.fullscreen = (*app)["fullscreen"].value_or(false);
            c.app.vsync = (*app)["vsync"].value_or(true);
            c.app.showPanel = (*app)["show_panel"].value_or(true);
            c.app.hudScale = (*app)["hud_scale"].value_or(1.0f);
        }
        if (const auto r = tbl["render"].as_table()) {
            c.render.windowWidth = (int)(*r)["window_width"].value_or(1280);
            c.render.windowHeight = (int)(*r)["window_height"].value_or(720);
            c.render.maxDecodeFps = (int)(*r)["max_decode_fps"].value_or(24);
            c.render.maxDecodeWidth = (int)(*r)["max_decode_width"].value_or(1600);
        }
        if (const auto d = tbl["detector"].as_table()) {
            const std::string backend = (*d)["backend"].value_or("remote");
            if (backend == "stub") c.detector.backend = DetectorBackendKind::Stub;
            else if (backend == "none") c.detector.backend = DetectorBackendKind::None;
            else c.detector.backend = DetectorBackendKind::Remote;
            c.detector.serverUrl = (*d)["server_url"].value_or("http://127.0.0.1:8000");
            c.detector.requestTimeoutMs = (int)(*d)["request_timeout_ms"].value_or(2000);
            c.detector.maxSendWidth = (int)(*d)["max_send_width"].value_or(480);
            c.detector.maxFps = (int)(*d)["max_fps"].value_or(8);
            c.detector.minConf = (float)(*d)["min_conf"].value_or(0.35);
        }
        if (const auto t = tbl["tracker"].as_table()) {
            c.tracker.iouMatchThreshold = (float)(*t)["iou_match"].value_or(0.25);
            c.tracker.minHitsToConfirm = (int)(*t)["min_hits"].value_or(2);
            c.tracker.maxMissesToDrop = (int)(*t)["max_misses"].value_or(24);
            c.tracker.boxSmoothTau = (float)(*t)["box_smooth_tau"].value_or(0.10f);
            c.tracker.velSmoothTau = (float)(*t)["vel_smooth_tau"].value_or(0.25f);
        }
        if (const auto t = tbl["targeting"].as_table()) {
            c.targeting.acquireTime = (float)(*t)["acquire_time"].value_or(0.45f);
            c.targeting.lostTime = (float)(*t)["lost_time"].value_or(0.60f);
            c.targeting.followTau = (float)(*t)["follow_tau"].value_or(0.12f);
            c.targeting.zoomFactor = (float)(*t)["zoom_factor"].value_or(2.0f);
            c.targeting.manualHoldSec = (float)(*t)["manual_hold_sec"].value_or(5.0f);
            c.targeting.wallRotateSec = (float)(*t)["wall_rotate_sec"].value_or(6.0f);
            c.targeting.wallMaxSlots = (int)(*t)["wall_max_slots"].value_or(20);
        }
        if (const auto d = tbl["discovery"].as_table()) {
            c.discovery.enabled = (*d)["enabled"].value_or(true);
            c.discovery.port = (int)(*d)["port"].value_or(50505);
        }

        if (const auto arr = tbl["sources"].as_array()) {
            for (const auto& item : *arr) {
                const auto src = item.as_table();
                if (!src) continue;
                SourceConfig s;
                s.name = (*src)["name"].value_or("CAM");
                const std::string type = (*src)["type"].value_or("http");
                s.kind = sourceKindFrom(type);
                s.url = (*src)["url"].value_or("");
                s.deviceIndex = (int)(*src)["device"].value_or(-1);
                s.width = (int)(*src)["width"].value_or(0);
                s.height = (int)(*src)["height"].value_or(0);
                s.maxFps = (int)(*src)["max_fps"].value_or(24);
                s.enabled = (*src)["enabled"].value_or(true);
                s.seed = (int)(*src)["seed"].value_or(1);
                c.sources.push_back(std::move(s));
            }
        }
    } catch (const toml::parse_error& e) {
        ARGUS_LOG_ERROR("config parse: %s", e.what());
    }

    ARGUS_LOG_INFO("config: %zu source(s) from '%s'", c.sources.size(), path.c_str());
    return c;
}

} // namespace argus