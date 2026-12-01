#include "capture/synthetic_scene.hpp"

#include <cmath>

namespace argus::synth {

namespace {
constexpr float kPi = 3.14159265f;

float rand01(int seed) {
    // Быстрый детерминированный «шум» из сида.
    const float x = std::sin(static_cast<float>(seed) * 12.9898f) * 43758.5453f;
    return x - std::floor(x);
}
} // namespace

Scene::Scene(int seed) : seed_(seed > 0 ? seed : 1) {}

void Scene::query(double ts, std::vector<Person>& out) const {
    out.clear();
    // Число людей в сцене меняется медленно (появления/исчезновения — для
    // демонстрации жизненного цикла треков).
    int count = 2 + (seed_ % 3);          // 2..4 постоянных
    const float gate = std::sin(static_cast<float>(ts) * 0.13f + static_cast<float>(seed_));
    if (gate > -0.6f) count += 1;         // пятый периодически приходит/уходит

    for (int i = 0; i < kMaxPersons && i < count; ++i) {
        const float fi = static_cast<float>(i);
        const float speed = 0.32f + 0.11f * fi + 0.05f * rand01(seed_ * 31 + i * 7);
        const float phase = kPi * 2.f * rand01(seed_ * 13 + i * 97);
        const float t = static_cast<float>(ts) * speed + phase;

        const float cx = static_cast<float>(kWidth) *
                         (0.5f + 0.36f * std::sin(t + fi * 0.7f));
        const float cy = static_cast<float>(kHeight) *
                         (0.55f + 0.16f * std::sin(t * 0.63f + fi * 1.3f));
        const float bob = 1.f + 0.03f * std::sin(t * 6.f + fi);
        const float bodyH = (96.f + 22.f * rand01(seed_ * 17 + i * 3)) * bob;
        const float bodyW = bodyH * 0.34f;

        Rect2f box{cx - bodyW * 0.5f, cy - bodyH * 0.5f, bodyW, bodyH};
        // Кадр 640x360: держим людей в границах.
        box.x = clampf(box.x, 4.f, static_cast<float>(kWidth) - bodyW - 4.f);
        box.y = clampf(box.y, 4.f, static_cast<float>(kHeight) - bodyH - 4.f);
        out.push_back(Person{box, i % kPaletteSize});
    }
}

} // namespace argus::synth