#include "ui/Window.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <mutex>

struct Window::Native {
    SDL_Window* window = nullptr;
    SDL_GLContext gl = nullptr;
    bool closing = false;
    bool closed = false;
    std::mutex picked;
    std::vector<std::pair<std::function<void(std::string)>, std::string>> answers;
    std::function<void(std::string)> waiting;
};

namespace {
    float density(SDL_Window* w) {
        float d = w != nullptr ? SDL_GetWindowPixelDensity(w) : 1.0f;
        return d > 0.0f ? d : 1.0f;
    }

    SDL_HitTestResult hitTest(SDL_Window* sdl, const SDL_Point* area, void* data) {
        auto* self = (Window*) data;
        float d = density(sdl);
        int x = (int) (area->x * d), y = (int) (area->y * d);
        bool maximized = (SDL_GetWindowFlags(sdl) & SDL_WINDOW_MAXIMIZED) != 0;
        if (!maximized) {
            const int edge = (int) (6 * d);
            bool l = x < edge, r = x >= self->width - edge, t = y < edge, b = y >= self->height - edge;
            if (t && l) return SDL_HITTEST_RESIZE_TOPLEFT;
            if (t && r) return SDL_HITTEST_RESIZE_TOPRIGHT;
            if (b && l) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
            if (b && r) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
            if (l) return SDL_HITTEST_RESIZE_LEFT;
            if (r) return SDL_HITTEST_RESIZE_RIGHT;
            if (t) return SDL_HITTEST_RESIZE_TOP;
            if (b) return SDL_HITTEST_RESIZE_BOTTOM;
        }
        return self->dragArea && self->dragArea((float) x, (float) y) ? SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
    }

    // ImGui works in framebuffer pixels, SDL reports points on high-density displays.
    void toPixels(SDL_Event& e, float d) {
        switch (e.type) {
            case SDL_EVENT_MOUSE_MOTION:
                e.motion.x *= d;
                e.motion.y *= d;
                e.motion.xrel *= d;
                e.motion.yrel *= d;
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                e.button.x *= d;
                e.button.y *= d;
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                e.wheel.mouse_x *= d;
                e.wheel.mouse_y *= d;
                break;
            default: break;
        }
    }
}

Window::Window() : native(std::make_unique<Native>()) {}

Window::~Window() {
    if (native->window != nullptr) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        SDL_GL_DestroyContext(native->gl);
        SDL_DestroyWindow(native->window);
    }
    SDL_Quit();
}

bool Window::create(const std::string& title, int w, int h, int minW, int minH, bool maximized) {
    auto fail = [] {
        std::fprintf(stderr, "SSS: cannot open the window: %s\n", SDL_GetError());
        return false;
    };
    if (!SDL_Init(SDL_INIT_VIDEO)) return fail();
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    scale = scale > 0 ? scale : 1.0f;
    SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                            SDL_WINDOW_RESIZABLE | SDL_WINDOW_BORDERLESS;
    native->window = SDL_CreateWindow(title.c_str(), (int) (w * scale), (int) (h * scale), flags);
    if (native->window == nullptr) return fail();
    float d = density(native->window);
    if (d > 1.0f) SDL_SetWindowSize(native->window, (int) (w * scale / d), (int) (h * scale / d));
    SDL_SetWindowMinimumSize(native->window, (int) (minW * scale / d), (int) (minH * scale / d));
    native->gl = SDL_GL_CreateContext(native->window);
    if (native->gl == nullptr) return fail();
    SDL_GL_MakeCurrent(native->window, native->gl);
    SDL_GL_SetSwapInterval(1);
    SDL_SetWindowHitTest(native->window, hitTest, this);
    SDL_GetWindowSizeInPixels(native->window, &width, &height);
    ImGui_ImplSDL3_InitForOpenGL(native->window, native->gl);
    ImGui_ImplOpenGL3_Init(nullptr);
    if (maximized) SDL_MaximizeWindow(native->window);
    return true;
}

void Window::show() {
    SDL_ShowWindow(native->window);
    SDL_RaiseWindow(native->window);
}

bool Window::pump(double waitMs) {
    SDL_Event e;
    bool have = waitMs > 0 ? SDL_WaitEventTimeout(&e, (int) waitMs) : SDL_PollEvent(&e);
    while (have) {
        switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED: native->closing = true; break;
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                SDL_GetWindowSizeInPixels(native->window, &width, &height);
                break;
            default: break;
        }
        toPixels(e, density(native->window));
        ImGui_ImplSDL3_ProcessEvent(&e);
        have = SDL_PollEvent(&e);
    }
    std::vector<std::pair<std::function<void(std::string)>, std::string>> answers;
    {
        std::lock_guard lock(native->picked);
        answers.swap(native->answers);
    }
    for (auto& [done, path] : answers) done(path);
    if (native->closing) {
        native->closing = false;
        if (!onClose || onClose()) native->closed = true;
    }
    return !native->closed;
}

void Window::newFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float) width, (float) height);
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
}

void Window::present() {
    SDL_GL_SwapWindow(native->window);
}

void Window::minimize() {
    SDL_MinimizeWindow(native->window);
}

void Window::toggleMaximize() {
    maximized() ? SDL_RestoreWindow(native->window) : SDL_MaximizeWindow(native->window);
}

bool Window::maximized() const {
    return (SDL_GetWindowFlags(native->window) & SDL_WINDOW_MAXIMIZED) != 0;
}

bool Window::minimized() const {
    return (SDL_GetWindowFlags(native->window) & SDL_WINDOW_MINIMIZED) != 0;
}

void Window::close() {
    native->closing = true;
    wake();
}

void Window::setDark(bool) {}

float Window::dpiScale() const {
    float s = SDL_GetWindowDisplayScale(native->window);
    return s > 0 ? s : 1.0f;
}

void Window::wake() {
    SDL_Event e{};
    e.type = SDL_EVENT_USER;
    SDL_PushEvent(&e);
}

void Window::pickFolder(const std::string& start, std::function<void(std::string)> done) {
    native->waiting = std::move(done);
    SDL_ShowOpenFolderDialog(
            [](void* data, const char* const* list, int) {
                auto* self = (Window*) data;
                std::string path = list != nullptr && list[0] != nullptr ? list[0] : "";
                std::lock_guard lock(self->native->picked);
                self->native->answers.emplace_back(std::move(self->native->waiting), path);
                self->wake();
            },
            this, native->window, start.c_str(), false);
}
