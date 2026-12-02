#include "detect/remote_backend.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>

#include <httplib.h>
#include <nlohmann/json.hpp>

#include "media/jpeg.hpp"
#include "media/yuv.hpp"
#include "sentinel/version.hpp"
#include "util/log.hpp"
#include "util/time.hpp"

namespace argus {

namespace {
void splitUrl(const std::string& url, std::string& host, int& port, std::string& path) {
    std::string rest = url;
    const std::string prefix = "http://";
    if (rest.rfind(prefix, 0) == 0) rest = rest.substr(prefix.size());
    const auto slash = rest.find('/');
    const std::string hostport = (slash == std::string::npos) ? rest : rest.substr(0, slash);
    path = (slash == std::string::npos) ? "/" : rest.substr(slash);
    const auto colon = hostport.rfind(':');
    if (colon != std::string::npos) {
        host = hostport.substr(0, colon);
        port = std::max(1, std::atoi(hostport.substr(colon + 1).c_str()));
    } else {
        host = hostport;
        port = 80;
    }
}
} // namespace

RemoteBackend::RemoteBackend(DetectorConfig cfg) : cfg_(std::move(cfg)) {
    if (cfg_.serverUrl.rfind("http://", 0) != 0) {
        cfg_.serverUrl = "http://" + cfg_.serverUrl;
    }
    if (cfg_.requestTimeoutMs <= 0) cfg_.requestTimeoutMs = 2000;
    if (cfg_.maxSendWidth <= 0) cfg_.maxSendWidth = 480;
}

std::string RemoteBackend::host() const {
    std::string h, p, path;
    int port = 80;
    splitUrl(cfg_.serverUrl, h, port, path);
    (void)p;
    return h;
}
int RemoteBackend::port() const {
    std::string h, path;
    int port = 80;
    splitUrl(cfg_.serverUrl, h, port, path);
    return port;
}
std::string RemoteBackend::path() const {
    std::string h, path;
    int port = 80;
    splitUrl(cfg_.serverUrl, h, port, path);
    (void)port;
    return path;
}

bool RemoteBackend::health(std::string& note) const {
    httplib::Client cli(host(), port());
    cli.set_connection_timeout(3);
    cli.set_read_timeout(3);
    auto res = cli.Get("/v1/health");
    if (!res) {
        note = "нет соединения: " + httplib::to_string(res.error()) +
               " (проверьте IP/порт и firewall на ПК с сервером)";
        return false;
    }
    if (res->status != 200) {
        note = "HTTP " + std::to_string(res->status);
        return false;
    }
    try {
        const auto j = nlohmann::json::parse(res->body);
        if (j.value("ok", false)) {
            note = j.value("model", "?") + " @ " + j.value("device", "?");
            return true;
        }
        // Сервер жив, но модель не загрузилась (см. логи server.py).
        note = "сервер отвечает, но модель не загружена (ok=false)";
        return false;
    } catch (const std::exception&) {
    }
    note = "bad health payload";
    return false;
}

DetectResult RemoteBackend::detect(const Frame& frame) {
    DetectResult out;
    out.backendName = name();

    // --- Уменьшаем кадр до maxSendWidth (только копия для отправки!) -----
    const uint8_t* send = frame.jpeg.data();
    size_t sendSize = frame.jpeg.size();
    std::vector<uint8_t> shrunk;
    jpeg::ImageInfo info;
    if (jpeg::readHeader(send, sendSize, info) && info.width > cfg_.maxSendWidth) {
        const jpeg::Scale scale = jpeg::pickScale(
            info.width, info.height, cfg_.maxSendWidth,
            std::max(1, cfg_.maxSendWidth * info.height / info.width));
        const int w = jpeg::scaledDim(info.width, scale);
        const int h = jpeg::scaledDim(info.height, scale);
        yuv::Image420 tmp;
        tmp.alloc(w, h);
        uint8_t* planes[3] = {tmp.y.data(), tmp.u.data(), tmp.v.data()};
        int strides[3] = {tmp.w, (tmp.w + 1) / 2, (tmp.w + 1) / 2};
        if (jpeg::decodeToYUV420(send, sendSize, scale, planes, strides) &&
            jpeg::encodeYUV420(planes, strides, w, h, 70, shrunk)) {
            send = shrunk.data();
            sendSize = shrunk.size();
        }
    }

    // --- POST /v1/detect --------------------------------------------------
    httplib::Client cli(host(), port());
    cli.set_connection_timeout(2);
    // Точность до мс: 2000 мс, а не «2000/1000 + 1 = 3 с».
    cli.set_read_timeout(cfg_.requestTimeoutMs / 1000,
                    (cfg_.requestTimeoutMs % 1000) * 1000);
    cli.set_write_timeout(cfg_.requestTimeoutMs / 1000,
                    (cfg_.requestTimeoutMs % 1000) * 1000);

    httplib::Headers headers{
        {"Content-Type", "image/jpeg"},
        {"X-Argus-Camera", frame.camera},
        {"X-Argus-Frame-Seq", std::to_string(frame.seq)},
        {"User-Agent", "Argus/" ARGUS_VERSION_STRING},
    };

    auto res = cli.Post("/v1/detect", headers,
                        reinterpret_cast<const char*>(send), sendSize, "image/jpeg");

    if (!res) {
        out.ok = false;
        out.error = httplib::to_string(res.error());
        return out;
    }
    if (res->status != 200) {
        out.ok = false;
        out.error = "HTTP " + std::to_string(res->status);
        return out;
    }

    try {
        const auto j = nlohmann::json::parse(res->body);
        out.ok = j.value("ok", false);
        if (!out.ok) {
            out.error = j.value("error", "unknown");
            return out;
        }
        // Координаты детекций — в пикселях ОТПРАВЛЕННОГО JPEG (width/height).
        const int sentW = j.value("width", 0);
        const int sentH = j.value("height", 0);
        const double sx = sentW > 0 ? static_cast<double>(frame.srcW) / sentW : 1.0;
        const double sy = sentH > 0 ? static_cast<double>(frame.srcH) / sentH : 1.0;
        out.inferenceMs = j.value("inference_ms", 0.0);

        if (j.contains("detections") && j["detections"].is_array()) {
            for (const auto& d : j["detections"]) {
                Detection det;
                det.box.x = static_cast<float>(d.value("x", 0.0) * sx);
                det.box.y = static_cast<float>(d.value("y", 0.0) * sy);
                det.box.w = static_cast<float>(d.value("w", 0.0) * sx);
                det.box.h = static_cast<float>(d.value("h", 0.0) * sy);
                det.conf = static_cast<float>(d.value("conf", 0.0));
                det.cls = d.value("cls", 0);
                det.label = d.value("label", "person");
                if (det.conf < cfg_.minConf) continue;
                out.detections.push_back(det);
            }
        }
        return out;
    } catch (const std::exception& e) {
        out.ok = false;
        out.error = std::string("json: ") + e.what();
        return out;
    }
}

} // namespace argus