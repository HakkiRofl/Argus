#include "render/renderer.hpp"

#include <cmath>
#include <cstring>
#include <filesystem>

#include "sentinel/version.hpp"
#include "util/log.hpp"

namespace argus {

namespace {
bool fileExists(const std::string& p) {
    std::error_code ec;
    return !p.empty() && std::filesystem::exists(p, ec);
}
std::vector<std::string> fontCandidates() {
    std::vector<std::string> paths;
    if (const char* env = SDL_getenv("ARGUS_FONT")) paths.emplace_back(env);
    paths.push_back("C:\\Windows\\Fonts\\consola.ttf");
    paths.push_back("C:\\Windows\\Fonts\\lucon.ttf");
    paths.push_back("C:\\Windows\\Fonts\\arial.ttf");
    paths.push_back("C:\\Windows\\Fonts\\segoeui.ttf");
    return paths;
}
} // namespace

Renderer::~Renderer() { shutdown(); }

bool Renderer::init(const AppConfig& appCfg, const RenderConfig& renderCfg) {
    appCfg_ = appCfg;
    renderCfg_ = renderCfg;

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        ARGUS_LOG_ERROR("SDL_Init: %s", SDL_GetError());
        return false;
    }
    if (TTF_Init() != 0) {
        ARGUS_LOG_ERROR("TTF_Init: %s", TTF_GetError());
        return false;
    }

    const Uint32 flags =
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
        (appCfg_.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    window_ = SDL_CreateWindow(
        "Argus — паноптикум v" ARGUS_VERSION_STRING,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        renderCfg_.windowWidth, renderCfg_.windowHeight, flags);
    if (!window_) {
        ARGUS_LOG_ERROR("SDL_CreateWindow: %s", SDL_GetError());
        return false;
    }

    const Uint32 rflags = SDL_RENDERER_ACCELERATED |
                          (appCfg_.vsync ? SDL_RENDERER_PRESENTVSYNC : 0);
    renderer_ = SDL_CreateRenderer(window_, -1, rflags);
    if (!renderer_) {
        renderer_ = SDL_CreateRenderer(window_, -1, 0);  // фолбэк для слабых GPU
    }
    if (!renderer_) {
        ARGUS_LOG_ERROR("SDL_CreateRenderer: %s", SDL_GetError());
        return false;
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    for (const std::string& p : fontCandidates()) {
        if (fileExists(p)) {
            fontPath_ = p;
            break;
        }
    }
    if (fontPath_.empty()) {
        ARGUS_LOG_WARN("fonts: системный шрифт не найден, HUD-текст отключён");
    } else {
        ARGUS_LOG_INFO("font: %s", fontPath_.c_str());
    }

    int w = 0, h = 0;
    SDL_GetRendererOutputSize(renderer_, &w, &h);
    ARGUS_LOG_INFO("renderer: driver %s, output %dx%d, vsync=%s",
                   SDL_GetCurrentVideoDriver(), w, h, appCfg_.vsync ? "on" : "off");
    return true;
}

void Renderer::shutdown() {
    for (auto& [id, ct] : camTex_) {
        if (ct.tex) SDL_DestroyTexture(ct.tex);
    }
    camTex_.clear();
    for (auto& [k, g] : glyphCache_) {
        if (g.tex) SDL_DestroyTexture(g.tex);
    }
    glyphCache_.clear();
    for (auto& [px, f] : fonts_) {
        if (f) TTF_CloseFont(f);
    }
    fonts_.clear();
    if (renderer_) {
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }
    if (window_) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    TTF_Quit();
    SDL_Quit();
    ARGUS_LOG_INFO("renderer: shutdown");
}

void Renderer::outputSize(int& w, int& h) const {
    SDL_GetRendererOutputSize(renderer_, &w, &h);
}
int Renderer::outputWidth() const {
    int w = 0, h = 0;
    outputSize(w, h);
    return w;
}
int Renderer::outputHeight() const {
    int w = 0, h = 0;
    outputSize(w, h);
    return h;
}

// --- Камеры ------------------------------------------------------------------

void Renderer::ensureCameraTexture(const CameraId& id, const CamTexture& want) {
    CamTexture& ct = camTex_[id];
    if (ct.tex && ct.decW == want.decW && ct.decH == want.decH) return;
    if (ct.tex) {
        SDL_DestroyTexture(ct.tex);
        ct.tex = nullptr;
    }
    ct.tex = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_IYUV,
                               SDL_TEXTUREACCESS_STREAMING, want.decW, want.decH);
    if (!ct.tex) {
        ARGUS_LOG_ERROR("IYUV texture %dx%d: %s", want.decW, want.decH, SDL_GetError());
        return;
    }
    SDL_SetTextureBlendMode(ct.tex, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(ct.tex, SDL_ScaleModeLinear);
    ct.decW = want.decW;
    ct.decH = want.decH;
    ct.srcW = want.srcW;
    ct.srcH = want.srcH;
    ct.lastSeq = 0;
    ARGUS_LOG_INFO("camera [%s]: texture %dx%d", id.c_str(), want.decW, want.decH);
}

void Renderer::updateCamera(const DecodedFrame& df) {
    if (!renderer_ || df.img.empty()) return;
    ensureCameraTexture(df.camera, CamTexture{nullptr, df.decW, df.decH, df.srcW, df.srcH, 0});
    CamTexture& ct = camTex_[df.camera];
    if (!ct.tex) return;
    const uint8_t* y = df.img.y.data();
    const uint8_t* u = df.img.u.data();
    const uint8_t* v = df.img.v.data();
    const int yp = df.img.w;
    const int up = (df.img.w + 1) / 2;
    if (SDL_UpdateYUVTexture(ct.tex, nullptr, y, yp, u, up, v, up) != 0) {
        ARGUS_LOG_WARN("SDL_UpdateTextureYUV: %s", SDL_GetError());
        return;
    }
    ct.srcW = df.srcW;
    ct.srcH = df.srcH;
    ct.lastSeq = df.seq;
}

bool Renderer::hasCamera(const CameraId& id) const {
    auto it = camTex_.find(id);
    return it != camTex_.end() && it->second.tex != nullptr;
}

Vec2f Renderer::cameraSourceSize(const CameraId& id) const {
    auto it = camTex_.find(id);
    if (it == camTex_.end()) return {};
    return {static_cast<float>(it->second.srcW), static_cast<float>(it->second.srcH)};
}

void Renderer::drawCamera(const CameraId& id, const Rect2f& dst,
                          const Rect2f* srcRect, Rgba tint) {
    auto it = camTex_.find(id);
    if (it == camTex_.end() || !it->second.tex) return;
    // SRC-прямоугольник у SDL_RenderCopyF — целочисленный (в текстуре),
    // DST — дробный (на экране).
    SDL_Rect src{};
    SDL_Rect* srcPtr = nullptr;
    if (srcRect && srcRect->w > 0 && srcRect->h > 0) {
        src = {(int)srcRect->x, (int)srcRect->y,
               (int)srcRect->w, (int)srcRect->h};
        srcPtr = &src;
    }
    const SDL_FRect dstF = {dst.x, dst.y, dst.w, dst.h};
    SDL_SetTextureColorMod(it->second.tex, tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(it->second.tex, tint.a);
    SDL_RenderCopyF(renderer_, it->second.tex, srcPtr, &dstF);
}

// --- Примитивы ---------------------------------------------------------------

void Renderer::clear(Rgba c) {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    SDL_RenderClear(renderer_);
}

void Renderer::present() { SDL_RenderPresent(renderer_); }

void Renderer::drawSegment(Vec2f a, Vec2f b, float thick, Rgba c) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float len = std::hypot(dx, dy);
    if (thick <= 0.5f) thick = 1.f;
    if (len < 0.01f) {
        const SDL_FRect r = {a.x - thick * 0.5f, a.y - thick * 0.5f, thick, thick};
        SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
        SDL_RenderFillRectF(renderer_, &r);
        return;
    }
    const float nx = -dy / len * thick * 0.5f;
    const float ny = dx / len * thick * 0.5f;
    SDL_Vertex verts[4];
    const SDL_Color col = c.toSdl();
    verts[0].position = {a.x + nx, a.y + ny};
    verts[1].position = {b.x + nx, b.y + ny};
    verts[2].position = {b.x - nx, b.y - ny};
    verts[3].position = {a.x - nx, a.y - ny};
    for (SDL_Vertex& v : verts) {
        v.color = col;
        v.tex_coord = {0, 0};
    }
    const int indices[6] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(renderer_, nullptr, verts, 4, indices, 6);
}

void Renderer::drawLine(Vec2f a, Vec2f b, float thick, Rgba c) {
    drawSegment(a, b, thick, c);
}

void Renderer::fillRect(Rect2f r, Rgba c) {
    const SDL_FRect f = {r.x, r.y, r.w, r.h};
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    SDL_RenderFillRectF(renderer_, &f);
}

void Renderer::drawRect(Rect2f r, float thick, Rgba c) {
    // Обводка как 4 заполненных прямоугольника (любая толщина).
    const float t = std::max(0.5f, thick);
    fillRect(Rect2f{r.x, r.y, r.w, t}, c);
    fillRect(Rect2f{r.x, r.bottom() - t, r.w, t}, c);
    fillRect(Rect2f{r.x, r.y, t, r.h}, c);
    fillRect(Rect2f{r.right() - t, r.y, t, r.h}, c);
}

void Renderer::drawArc(Vec2f center, float radius, float a0, float a1,
                      float thick, Rgba c) {
    if (radius <= 0.f) return;
    const float span = a1 - a0;
    if (std::abs(span) < 1e-4f) return;
    constexpr int kMinSeg = 2;
    const int n = std::max(kMinSeg, (int)(std::abs(span) / 0.12f) + 1);
    Vec2f prev{center.x + std::cos(a0) * radius, center.y + std::sin(a0) * radius};
    for (int i = 1; i <= n; ++i) {
        const float a = a0 + span * (float)i / (float)n;
        const Vec2f p{center.x + std::cos(a) * radius, center.y + std::sin(a) * radius};
        drawSegment(prev, p, thick, c);
        prev = p;
    }
}

void Renderer::drawCircle(Vec2f center, float radius, float thick, Rgba c) {
    drawArc(center, radius, 0.f, 2.f * 3.14159265f, thick, c);
}

void Renderer::drawPolyline(const std::vector<Vec2f>& pts, float thick, Rgba c) {
    for (size_t i = 1; i < pts.size(); ++i) drawSegment(pts[i - 1], pts[i], thick, c);
}

// --- Текст -------------------------------------------------------------------

TTF_Font* Renderer::font(int px) {
    if (fontPath_.empty()) return nullptr;
    auto it = fonts_.find(px);
    if (it != fonts_.end()) return it->second;
    TTF_Font* f = TTF_OpenFont(fontPath_.c_str(), px);
    fonts_[px] = f;
    if (!f) ARGUS_LOG_WARN("TTF_OpenFont(%s, %d): %s", fontPath_.c_str(), px, TTF_GetError());
    return f;
}

Renderer::Glyph Renderer::glyph(const std::string& text, int px, Rgba c) {
    // Ключ: fnv-хэш текста ^ px ^ цвет.
    uint64_t h = 1469598103934665603ull;
    for (const char ch : text) {
        h ^= static_cast<unsigned char>(ch);
        h *= 1099511628211ull;
    }
    h ^= static_cast<uint64_t>(px) * 0x9e3779b97f4a7c15ull;
    h ^= (static_cast<uint64_t>(c.r) << 48) ^ (static_cast<uint64_t>(c.g) << 40) ^
         (static_cast<uint64_t>(c.b) << 32) ^ c.a;
    h ^= h >> 31;

    auto it = glyphCache_.find(h);
    if (it != glyphCache_.end()) return it->second;

    if (glyphCache_.size() > 2048) {  // простой сброс кэша
        for (auto& [k, g] : glyphCache_) {
            if (g.tex) SDL_DestroyTexture(g.tex);
        }
        glyphCache_.clear();
    }

    Glyph g;
    if (TTF_Font* f = font(px)) {
        SDL_Surface* s = TTF_RenderUTF8_Blended(f, text.c_str(), c.toSdl());
        if (s) {
            g.tex = SDL_CreateTextureFromSurface(renderer_, s);
            g.w = s->w;
            g.h = s->h;
            SDL_FreeSurface(s);
        }
    }
    if (!g.tex) {  // фолбэк без текста: маленький плейсхолдер
        g.w = std::max(4, (int)text.size() * (px ? px / 2 : 6));
        g.h = px ? px : 10;
    } else {
        SDL_SetTextureBlendMode(g.tex, SDL_BLENDMODE_BLEND);
    }
    glyphCache_[h] = g;
    return g;
}

Vec2f Renderer::measureText(const std::string& text, int px) {
    const Glyph g = glyph(text, px, colors::kWhite);
    return {static_cast<float>(g.w), static_cast<float>(g.h)};
}

void Renderer::drawText(const std::string& text, Vec2f pos, int px,
                        Rgba c, TextAnchor anchor) {
    if (text.empty()) return;
    const Glyph g = glyph(text, px, c);
    if (!g.tex) {
        // Нет шрифта: рисуем «плашку» как индикатор текста.
        fillRect(Rect2f{pos.x, pos.y, static_cast<float>(g.w), 3.f}, c.withAlpha(120));
        return;
    }
    float dx = pos.x;
    float dy = pos.y;
    const Vec2f sz = measureText(text, px);
    if (anchor == TextAnchor::Center || anchor == TextAnchor::CenterV) {
        dx -= sz.x * 0.5f;
    } else if (anchor == TextAnchor::Right) {
        dx -= sz.x;
    }
    if (anchor == TextAnchor::CenterV) {
        dy -= sz.y * 0.5f;
    }
    const SDL_FRect dst{dx, dy, static_cast<float>(g.w), static_cast<float>(g.h)};
    SDL_RenderCopyF(renderer_, g.tex, nullptr, &dst);
}

} // namespace argus