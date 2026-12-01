#pragma once
// Panel — панель управления на Dear ImGui (SDL_Renderer2 бэкенд).
// Живые настройки: режим, детектор, сервер, параметры наведения, камеры.

#include <string>

#include <SDL.h>

namespace argus {

class Application;
class Renderer;

class Panel {
public:
    Panel() = default;
    ~Panel();

    bool init(Renderer& renderer);
    void shutdown();
    void processEvent(const SDL_Event& e);
    /// Отрисовать панель поверх сцены (вызывать после сцены, до present).
    void render(Renderer& renderer, Application& app);

    /// true, если ImGui обрабатывает мышь сам (сцена клик не получает).
    [[nodiscard]] bool wantMouse() const;
    [[nodiscard]] bool wantKeyboard() const;

private:
    bool initialized_ = false;
    char urlBuf_[256] = {};
    char nameBuf_[64] = {};
};

} // namespace argus