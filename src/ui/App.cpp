#include "ui/App.h"
#include "ui/Screens.h"
#include "ui/Window.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_opengl3_loader.h"

#include <chrono>
#include <memory>

namespace {
    bool interacted() {
        ImGuiIO& io = ImGui::GetIO();
        if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0 || io.MouseWheel != 0 || io.InputQueueCharacters.Size > 0) {
            return true;
        }
        for (int b = 0; b < 3; b++) {
            if (io.MouseDown[b] || io.MouseReleased[b]) return true;
        }
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; key++) {
            if (ImGui::IsKeyDown((ImGuiKey) key)) return true;
        }
        return false;
    }
}

int App::run() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    app::Service service;
    auto owned = std::make_unique<Window>();
    Window& window = *owned;
    const sss::json& placement = service.settings.window;
    int w = (int) sss::jint(placement, "width", 1180), h = (int) sss::jint(placement, "height", 760);
    if (!window.create("SSS", w, h, 920, 600, sss::jbool(placement, "maximized"))) return 1;

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigInputTextCursorBlink = true;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    ui::loadFonts();
    shell::init(service, window);
    window.setDark(service.settings.theme == "dark");

    auto lastInput = std::chrono::steady_clock::now();
    bool shown = false;
    auto frame = [&] {
        window.newFrame();
        ImGui::NewFrame();
        if (interacted()) lastInput = std::chrono::steady_clock::now();
        ui::S = window.dpiScale() * service.settings.zoom;
        ui::beginFrame();
        service.poll();
        shell::frame();
        ImGui::Render();
        glViewport(0, 0, window.width, window.height);
        ImVec4 bg = ImGui::ColorConvertU32ToFloat4(ui::C.panel);
        glClearColor(bg.x, bg.y, bg.z, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        window.present();
    };
    window.dragArea = shell::dragArea;
    window.onPaint = frame;
    window.onClose = [&] {
        float scale = window.dpiScale();
        sss::json& p = service.settings.window;
        p["maximized"] = window.maximized();
        if (!window.maximized() && !window.minimized()) {
            p["width"] = (int) (window.width / scale);
            p["height"] = (int) (window.height / scale);
        }
        service.cancel();
        service.saveSettings();
        return true;
    };
    service.wake = [&] { window.wake(); };

    double wait = 0;
    while (window.pump(wait)) {
        if (window.minimized()) {
            wait = 200;
            continue;
        }
        frame();
        if (!shown) {
            shown = true;
            window.show();
        }
        double idle = std::chrono::duration<double>(std::chrono::steady_clock::now() - lastInput).count();
        bool lively = ui::animating() || idle < 0.4 || service.activity().busy;
        wait = lively ? 0 : 1000;
    }
    service.wake = nullptr;
    owned.reset();
    ImGui::DestroyContext();
    return 0;
}
