#include "capture/mjpeg_source.hpp"

#include <chrono>
#include <cmath>

#include <httplib.h>

#include "media/jpeg.hpp"
#include "sentinel/version.hpp"
#include "util/log.hpp"
#include "util/time.hpp"

namespace argus {

namespace {
constexpr size_t kMaxBuffer = 4 * 1024 * 1024;  // защита от «битого» потока
}

MjpegSource::MjpegSource(SourceConfig cfg) : cfg_(std::move(cfg)) {
    // Разбор http://host:port/path?query
    const std::string& url = cfg_.url;
    const std::string prefix = "http://";
    std::string rest = url;
    if (url.rfind(prefix, 0) == 0) rest = url.substr(prefix.size());
    const auto slash = rest.find('/');
    const std::string hostport = (slash == std::string::npos) ? rest : rest.substr(0, slash);
    path_ = (slash == std::string::npos) ? "/" : rest.substr(slash);
    const auto colon = hostport.rfind(':');
    if (colon != std::string::npos) {
        host_ = hostport.substr(0, colon);
        port_ = std::atoi(hostport.substr(colon + 1).c_str());
    } else {
        host_ = hostport;
        port_ = 80;
    }
    if (port_ <= 0) port_ = 80;
}

MjpegSource::~MjpegSource() { stop(); }

void MjpegSource::start(IFrameSink& sink) {
    sink_ = &sink;
    stop_ = false;
    worker_ = std::thread(&MjpegSource::run, this);
    ARGUS_LOG_INFO("mjpeg[%s]: started %s", cfg_.name.c_str(), cfg_.url.c_str());
}

void MjpegSource::stop() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
    sink_ = nullptr;
}

bool MjpegSource::isRunning() const { return !stop_; }

std::string MjpegSource::statusLine() const {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%.1f fps | reconnects: %d",
                  fps_.load(), reconnects_.load());
    return buf;
}

void MjpegSource::run() {
    std::vector<uint8_t> buf;
    buf.reserve(256 * 1024);
    double fpsEma = 0.0;
    double lastFrameTs = 0.0;
    int backoffMs = 500;
    const double minInterval = cfg_.maxFps > 0 ? 1.0 / cfg_.maxFps : 0.0;

    while (!stop_) {
        httplib::Client cli(host_, port_);
        cli.set_connection_timeout(5);
        // Read-таймаут — «жив» ли поток. ESP32-CAM (esp32_cam/) — httpd
        // однопоточный: пока стрим отдан одному клиенту, другой может долго
        // не получать ни байта. Держим сессию подольше, чтобы не хлестать
        // камеру реконнектами (её таблица сокетов крошечная).
        cli.set_read_timeout(5);
        cli.set_write_timeout(5);
        cli.set_follow_location(true);

        auto receiver = [this, &buf, &fpsEma, &lastFrameTs, minInterval](const char* data, size_t len) -> bool {
            if (stop_) return false;      // мягкая отмена длинного GET
            if (data && len > 0) buf.insert(buf.end(), data, data + len);

            // Извлекаем все готовые кадры из буфера.
            while (!stop_) {
                size_t begin = 0, end = 0;
                if (!jpeg::findJpegFrame(buf.data(), buf.size(), begin, end)) break;

                jpeg::ImageInfo info;
                if (jpeg::readHeader(buf.data() + begin, end - begin, info)) {
                    const double now = nowSec();
                    if (lastFrameTs == 0.0 || now - lastFrameTs >= minInterval * 0.98) {
                        Frame f;
                        f.camera = cfg_.id;
                        f.seq = seq_++;
                        f.ts = now;  // локальное время прихода (для трекинга важна монотонность)
                        f.srcW = info.width;
                        f.srcH = info.height;
                        f.jpeg.assign(buf.begin() + static_cast<std::ptrdiff_t>(begin),
                                      buf.begin() + static_cast<std::ptrdiff_t>(end));
                        if (sink_) sink_->onFrame(std::move(f));
                        if (lastFrameTs > 0.0) {
                            const double inst = 1.0 / std::max(1e-3, now - lastFrameTs);
                            fpsEma = fpsEma == 0.0 ? inst : (fpsEma * 0.9 + inst * 0.1);
                        }
                        lastFrameTs = now;
                        fps_.store(static_cast<float>(fpsEma));  // статус в панели/HUD
                    } else {
                        (void)seq_;  // кадр «слишком рано»: источнику верим, лимитируем сами
                    }
                }
                buf.erase(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(end));
            }
            if (buf.size() > kMaxBuffer) buf.clear();
            return true;
        };

        auto result = cli.Get(path_.c_str(),
                              {{"User-Agent", "Argus/" ARGUS_VERSION_STRING},
                               {"Accept", "multipart/x-mixed-replace, image/jpeg"}},
                              receiver);
        if (result && result->status == 200) {
            backoffMs = 500;  // успешный сеанс — сбрасываем откат
        }
        if (stop_) break;

        // Поток оборвался: лог (не спамим) и переподключение.
        reconnects_.fetch_add(1);
        ARGUS_LOG_WARN("mjpeg[%s]: stream ended (%s), reconnect in %d ms",
                       cfg_.name.c_str(),
                       result ? ("HTTP " + std::to_string(result->status)).c_str()
                              : "no answer (timeout/conn refused)",
                       backoffMs);
        buf.clear();
        for (int slept = 0; !stop_ && slept < backoffMs; slept += 100) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        backoffMs = std::min(backoffMs * 2, 8000);
    }
    ARGUS_LOG_INFO("mjpeg[%s]: stopped", cfg_.name.c_str());
}

} // namespace argus