#include "detect/stub_backend.hpp"

#include <cmath>
#include <cstdint>

#include "capture/synthetic_scene.hpp"

namespace argus {

namespace {
constexpr float kPi = 3.14159265f;

size_t hashString(const std::string& s) {
    size_t h = 1469598103934665603ull;
    for (const char c : s) {
        h ^= static_cast<unsigned char>(c);
        h *= 1099511628211ull;
    }
    return h;
}
} // namespace

StubBackend::StubBackend(std::map<CameraId, int> synthSeeds)
    : synthSeeds_(std::move(synthSeeds)) {}

DetectResult StubBackend::detect(const Frame& frame) {
    DetectResult out;
    out.backendName = "stub";
    out.ok = true;

    const float W = static_cast<float>(frame.srcW);
    const float H = static_cast<float>(frame.srcH);
    if (W <= 0.f || H <= 0.f) return out;

    const auto seedIt = synthSeeds_.find(frame.camera);
    if (seedIt != synthSeeds_.end()) {
        // Идеальная «детекция» синтетической сцены.
        synth::Scene scene(seedIt->second);
        std::vector<synth::Person> people;
        scene.query(frame.ts, people);
        // Сцена рисуется в 640x360; пересчёт, если декод менял размеры.
        const float sx = W / static_cast<float>(synth::Scene::kWidth);
        const float sy = H / static_cast<float>(synth::Scene::kHeight);
        for (const synth::Person& p : people) {
            Detection d;
            d.box = Rect2f{p.box.x * sx, p.box.y * sy, p.box.w * sx, p.box.h * sy};
            d.conf = 0.93f;
            d.cls = 0;
            d.label = "person";
            out.detections.push_back(d);
        }
    } else {
        // Формульные блуждающие цели для реальных камер (демо канала).
        const size_t h = hashString(frame.camera);
        const int count = 2 + static_cast<int>(h % 2);
        for (int i = 0; i < count; ++i) {
            const float phase = kPi * 2.f * static_cast<float>((h >> (i * 8)) & 0xff) / 255.f;
            const float t = static_cast<float>(frame.ts) * (0.35f + 0.12f * i) + phase;
            const float bw = W * (0.12f + 0.03f * std::sin(t * 0.7f + i));
            const float bh = bw * 2.4f;
            const float cx = W * (0.5f + 0.34f * std::sin(t));
            const float cy = H * (0.55f + 0.18f * std::sin(t * 0.63f + i));
            Detection d;
            d.box = Rect2f{cx - bw * 0.5f, cy - bh * 0.5f, bw, bh};
            d.conf = 0.72f + 0.1f * std::sin(t * 3.f);
            d.cls = 0;
            d.label = "person";
            out.detections.push_back(d);
        }
    }
    out.inferenceMs = 6.0 + 4.0 * std::sin(static_cast<double>(frame.seq));
    return out;
}

} // namespace argus