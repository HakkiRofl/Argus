#include "capture/synthetic_source.hpp"

#include <chrono>
#include <cmath>

#include "capture/synthetic_scene.hpp"
#include "media/jpeg.hpp"
#include "media/yuv.hpp"
#include "util/log.hpp"
#include "util/time.hpp"

namespace argus {

namespace {
constexpr int kQuality = 85;

yuv::Color paletteColor(int idx) {
    using yuv::Color;
    switch (static_cast<synth::Palette>(idx)) {
        case synth::Palette::Red:    return Color::fromRgb255(200, 70, 70);
        case synth::Palette::Blue:  return Color::fromRgb255(70, 110, 205);
        case synth::Palette::Green:  return Color::fromRgb255(80, 190, 110);
        case synth::Palette::Orange: return Color::fromRgb255(225, 150, 60);
        case synth::Palette::Violet: return Color::fromRgb255(150, 90, 200);
    }
    return Color::fromRgb255(120, 120, 120);
}
} // namespace

SyntheticSource::SyntheticSource(SourceConfig cfg) : cfg_(std::move(cfg)) {
    if (cfg_.width <= 0) cfg_.width = synth::Scene::kWidth;
    if (cfg_.height <= 0) cfg_.height = synth::Scene::kHeight;
    scene_ = std::make_unique<synth::Scene>(cfg_.seed);
}

SyntheticSource::~SyntheticSource() { stop(); }

void SyntheticSource::start(IFrameSink& sink) {
    sink_ = &sink;
    stop_ = false;
    worker_ = std::thread(&SyntheticSource::run, this);
    ARGUS_LOG_INFO("synth[%s]: started (%dx%d)", cfg_.name.c_str(), cfg_.width, cfg_.height);
}

void SyntheticSource::stop() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
    sink_ = nullptr;
}

bool SyntheticSource::isRunning() const { return !stop_; }

std::string SyntheticSource::statusLine() const {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "synthetic %.1f fps", fps_.load());
    return buf;
}

void SyntheticSource::run() {
    const int W = cfg_.width, H = cfg_.height;
    const double frameDt = 1.0 / (cfg_.maxFps > 0 ? cfg_.maxFps : 24);
    double nextFrameAt = nowSec();
    double fpsEma = 0.0;
    double lastFrameTs = nextFrameAt;
    std::vector<synth::Person> people;
    yuv::Image420 img;

    while (!stop_) {
        const double now = nowSec();
        if (now < nextFrameAt) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }
        const double frameTs = now;
        nextFrameAt += frameDt;
        if (frameTs - nextFrameAt > frameDt) nextFrameAt = frameTs + frameDt; // не догоняем

        // --- Рисуем сцену в YUV -------------------------------------------
        img.alloc(W, H);
        // Фон: тёмный градиент (построчная заливка)
        for (int row = 0; row < H; ++row) {
            const float t = static_cast<float>(row) / H;
            const yuv::Color c = yuv::Color::fromRgb255(
                static_cast<int>(14 + 10 * t), static_cast<int>(20 + 14 * t),
                static_cast<int>(30 + 16 * t));
            std::fill(img.y.begin() + row * W, img.y.begin() + row * W + W, c.y);
        }
        // Сетка
        const yuv::Color grid = yuv::Color::fromRgb255(46, 58, 82);
        for (int gx = 0; gx < W; gx += 40) yuv::fillRect(img, gx, 0, 1, H, grid);
        for (int gy = 0; gy < H; gy += 40) yuv::fillRect(img, 0, gy, W, 1, grid);

        scene_->query(frameTs, people);
        for (const synth::Person& p : people) {
            const auto b = p.box;
            const yuv::Color cloth = paletteColor(p.hue);
            const yuv::Color skin = yuv::Color::fromRgb255(214, 178, 146);
            // Ноги
            yuv::fillRect(img, int(b.x + b.w * 0.14f), int(b.y + b.h * 0.55f),
                          int(b.w * 0.3f), int(b.h * 0.45f), cloth);
            yuv::fillRect(img, int(b.x + b.w * 0.56f), int(b.y + b.h * 0.55f),
                          int(b.w * 0.3f), int(b.h * 0.45f), cloth);
            // Торс
            yuv::fillRect(img, int(b.x), int(b.y + b.h * 0.22f),
                          int(b.w), int(b.h * 0.4f), cloth);
            // Голова
            yuv::fillCircle(img, b.center().x, b.y + b.h * 0.12f, b.w * 0.30f, skin);
        }

        // --- Кодируем JPEG -------------------------------------------------
        std::vector<uint8_t> jpeg;
        const uint8_t* planes[3] = {img.y.data(), img.u.data(), img.v.data()};
        int strides[3] = {img.w, (img.w + 1) / 2, (img.w + 1) / 2};
        if (!jpeg::encodeYUV420(planes, strides, W, H, kQuality, jpeg)) {
            ARGUS_LOG_ERROR("synth[%s]: encode failed", cfg_.name.c_str());
            continue;
        }

        Frame f;
        f.camera = cfg_.id;
        f.seq = seq_++;
        f.ts = frameTs;
        f.srcW = W;
        f.srcH = H;
        f.jpeg = std::move(jpeg);
        if (sink_) sink_->onFrame(std::move(f));

        const double inst = 1.0 / std::max(1e-3, frameTs - lastFrameTs);
        fpsEma = fpsEma == 0.0 ? inst : (fpsEma * 0.9 + inst * 0.1);
        lastFrameTs = frameTs;
        fps_.store(static_cast<float>(fpsEma));
    }
    ARGUS_LOG_INFO("synth[%s]: stopped", cfg_.name.c_str());
}

} // namespace argus