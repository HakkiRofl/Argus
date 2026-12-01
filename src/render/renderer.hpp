#pragma once
// Renderer — обёртка SDL2: окно, GPU-рендер, потоковые IYUV-текстуры камер,
// текст (SDL_ttf) и геометрические примитивы для анимаций наведения.
// Живёт ТОЛЬКО в главном потоке (требование SDL).

#include <map>
#include <string>
#include <vector>

#include <SDL.h>
#include <SDL_ttf.h>

#include "media/decode_pool.hpp"
#include "render/color.hpp"
#include "sentinel/config.hpp"
#include "sentinel/types.hpp"

namespace argus {

enum class TextAnchor : int { Left = 0, Center = 1, Right = 2, CenterV = 3 };

class Renderer {
public:
    Renderer() = default;
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool init(const AppConfig& appCfg, const RenderConfig& renderCfg);
    void shutdown();
    [[nodiscard]] bool initialized() const { return renderer_ != nullptr; }

    [[nodiscard]] SDL_Window* window() const { return window_; }
    [[nodiscard]] SDL_Renderer* sdl() const { return renderer_; }
    /// Путь к системному TTF-шрифту (найден в init; пустой, если не найден).
    /// Используется и HUD-ом (SDL_ttf), и панелью ImGui (кириллица).
    [[nodiscard]] const std::string& fontPath() const { return fontPath_; }
    void outputSize(int& w, int& h) const;
    [[nodiscard]] int outputWidth() const;
    [[nodiscard]] int outputHeight() const;

    // --- Камеры ---------------------------------------------------------
    /// Залить свежедекодированный кадр в текстуру камеры.
    void updateCamera(const DecodedFrame& df);
    [[nodiscard]] bool hasCamera(const CameraId& id) const;
    [[nodiscard]] Vec2f cameraSourceSize(const CameraId& id) const;
    /// Нарисовать камеру (srcRect в пикселях исходного кадра; nullptr = весь).
    void drawCamera(const CameraId& id, const Rect2f& dst,
                    const Rect2f* srcRect = nullptr, Rgba tint = colors::kWhite);

    // --- Примитивы ------------------------------------------------------
    void clear(Rgba c);
    void present();
    void drawLine(Vec2f a, Vec2f b, float thick = 1.f, Rgba c = colors::kAccent);
    void drawRect(Rect2f r, float thick = 1.f, Rgba c = colors::kAccent);
    void fillRect(Rect2f r, Rgba c);
    void drawCircle(Vec2f center, float radius, float thick = 1.f,
                    Rgba c = colors::kAccent);
    void drawArc(Vec2f center, float radius, float a0, float a1,
                 float thick = 1.f, Rgba c = colors::kAccent);
    void drawPolyline(const std::vector<Vec2f>& pts, float thick = 1.f,
                      Rgba c = colors::kAccent);

    // --- Текст ----------------------------------------------------------
    void drawText(const std::string& text, Vec2f pos, int px, Rgba c,
                  TextAnchor anchor = TextAnchor::Left);
    [[nodiscard]] Vec2f measureText(const std::string& text, int px);

private:
    struct CamTexture {
        SDL_Texture* tex = nullptr;
        int decW = 0;
        int decH = 0;
        int srcW = 0;
        int srcH = 0;
        uint64_t lastSeq = 0;
    };
    struct Glyph {
        SDL_Texture* tex = nullptr;
        int w = 0;
        int h = 0;
    };

    [[nodiscard]] TTF_Font* font(int px);
    [[nodiscard]] Glyph glyph(const std::string& text, int px, Rgba c);
    void ensureCameraTexture(const CameraId& id, const CamTexture& want);
    void drawSegment(Vec2f a, Vec2f b, float thick, Rgba c);

    AppConfig appCfg_{};
    RenderConfig renderCfg_{};
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    std::string fontPath_;
    std::map<int, TTF_Font*> fonts_;
    std::map<uint64_t, Glyph> glyphCache_;
    std::map<CameraId, CamTexture> camTex_;
};

} // namespace argus