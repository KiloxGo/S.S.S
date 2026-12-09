#pragma once

#include <functional>
#include <memory>
#include <string>

// The frameless main window. WindowWin32.cpp draws its own frame on a native Win32 window (DWM corners and
// shadow, live resize); WindowSdl.cpp serves macOS and Linux through SDL3. Coordinates are framebuffer pixels.
class Window {
public:
    Window();
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    bool create(const std::string& title, int width, int height, int minWidth, int minHeight, bool maximized);
    // Handles pending events; waits up to waitMs for one first. False once the window has closed.
    bool pump(double waitMs);
    void newFrame();
    void present();
    void show();

    void minimize();
    void toggleMaximize();
    bool maximized() const;
    bool minimized() const;
    void close();
    void setDark(bool dark);
    float dpiScale() const;
    void wake();  // any thread: ends a pump() wait early
    void pickFolder(const std::string& start, std::function<void(std::string)> done);

    int width = 0;
    int height = 0;
    std::function<bool(float x, float y)> dragArea;
    std::function<void()> onPaint;  // a full frame, also called from inside the OS's modal resize loop
    std::function<bool()> onClose;  // return false to keep the window open

    struct Native;

private:
    std::unique_ptr<Native> native;
};
