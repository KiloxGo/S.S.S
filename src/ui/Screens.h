#pragma once

#include "app/Service.h"
#include "ui/Ui.h"

class Window;

// Screens share one navigation state and draw into the content rect the shell hands them.
namespace screens {

    enum class Page { Home, Course, Accounts, Settings };

    struct Nav {
        Page page = Page::Home;
        std::string course;
        int tab = 0;
        bool operator==(const Nav&) const = default;
    };

    extern app::Service* service;
    extern Window* window;
    extern Nav nav;

    constexpr float GUTTER = 32;
    constexpr float TOP = 48;

    void go(Page page, const std::string& course = "", int tab = 0);
    void openAddCourses();
    sss::Course* currentCourse();

    void home(float x, float y, float w, float h);
    void course(sss::Course& c, float x, float y, float w, float h);
    void accounts(float x, float y, float w, float h);
    void settings(float x, float y, float w, float h);
    void addCoursesDialog();

    // Shared pieces. The top bar doubles as the window's title bar: pages put their title on the left and
    // their actions right-aligned before topRight(), then claimTop() with the leftmost x so dragging still works.
    void header(float x, float y, std::string_view title, std::string_view subtitle);
    float topRight();
    void claimTop(float left);
    float section(float x, float y, std::string_view title);  // returns the y below the title
    int fileIcon(const sss::fs::path& path, bool directory);
    void openPath(const sss::fs::path& path);
    void revealPath(const sss::fs::path& path);
    void copyPath(const sss::fs::path& path);
    bool hasCanvas();
}

namespace shell {
    void init(app::Service& service, Window& window);
    void frame();
    bool dragArea(float x, float y);
}
