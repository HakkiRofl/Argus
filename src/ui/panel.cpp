#include "ui/panel.hpp"

#include <imgui.h>
#include <backends/imgui_impl_sdl2.h>
#include <backends/imgui_impl_sdlrenderer2.h>

#include "app/application.hpp"
#include "render/renderer.hpp"
#include "util/log.hpp"

namespace argus {

Panel::~Panel() { shutdown(); }

bool Panel::init(Renderer& renderer) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;  // не портим каталог пользователя

    // --- Кириллица в панели --------------------------------------------------
    // Дефолтный шрифт ImGui (ProggyClean) — ТОЛЬКО базовая латиница: русские
    // подписи отображаются мусором. Грузим системный TTF (тот же, что нашёл
    // Renderer для HUD) с диапазоном глифов кириллицы.
    // NB: строковые литералы у нас UTF-8 (см. /utf-8 в CompilerWarnings.cmake),
    // а ImGui::Text* ожидает именно UTF-8 — совпадает.
    if (!renderer.fontPath().empty()) {
        ImFont* font = io.Fonts->AddFontFromFileTTF(
            renderer.fontPath().c_str(), 17.0f, nullptr,
            io.Fonts->GetGlyphRangesCyrillic());
        if (!font) {
            ARGUS_LOG_WARN("ImGui: TTF не загрузился, кириллица в панели не отобразится");
        }
    } else {
        ARGUS_LOG_WARN("ImGui: системный шрифт не найден — панель без кириллицы");
    }

    // Тёмная тема в палитре Argus.
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.FrameRounding = 4.f;
    style.WindowRounding = 6.f;
    style.GrabRounding = 4.f;
    style.WindowBorderSize = 1.f;
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.055f, 0.07f, 0.10f, 0.94f);
    style.Colors[ImGuiCol_Header] = ImVec4(0.10f, 0.24f, 0.20f, 0.60f);
    style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.14f, 0.34f, 0.28f, 0.80f);
    style.Colors[ImGuiCol_Button] = ImVec4(0.10f, 0.30f, 0.25f, 0.80f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.16f, 0.45f, 0.37f, 0.90f);
    style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.25f, 0.92f, 0.70f, 0.85f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(0.08f, 0.10f, 0.13f, 0.90f);
    style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.07f, 0.16f, 0.14f, 1.f);

    if (!ImGui_ImplSDL2_InitForSDLRenderer(renderer.window(), renderer.sdl())) {
        ARGUS_LOG_ERROR("ImGui_ImplSDL2_Init failed");
        return false;
    }
    if (!ImGui_ImplSDLRenderer2_Init(renderer.sdl())) {
        ARGUS_LOG_ERROR("ImGui_ImplSDLRenderer2_Init failed");
        return false;
    }
    initialized_ = true;
    return true;
}

void Panel::shutdown() {
    if (!initialized_) return;
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    initialized_ = false;
}

void Panel::processEvent(const SDL_Event& e) {
    if (initialized_) ImGui_ImplSDL2_ProcessEvent(&e);
}

bool Panel::wantMouse() const {
    return initialized_ && ImGui::GetIO().WantCaptureMouse;
}
bool Panel::wantKeyboard() const {
    return initialized_ && ImGui::GetIO().WantCaptureKeyboard;
}

void Panel::render(Renderer& renderer, Application& app) {
    if (!initialized_) return;

    ImGui_ImplSDL2_NewFrame();
    ImGui_ImplSDLRenderer2_NewFrame();
    ImGui::NewFrame();

    app.buildPanel();  // вся логика панели — в Application (см. app/application.cpp)

    ImGui::Render();
    ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer.sdl());
}

} // namespace argus