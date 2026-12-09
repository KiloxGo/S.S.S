#include "core/Platform.h"
#include "ui/Screens.h"
#include "ui/Window.h"

#include "imgui.h"

#include <map>

using namespace ui;
using namespace sss;

namespace screens {

    app::Service* service = nullptr;
    Window* window = nullptr;
    Nav nav;

    namespace {
        constexpr float SIDEBAR = 236;
        float dragLeft = 0, dragRight = 0, contentRight = 0;
        Nav shownNav;
        float transition = 1.0f;
    }

    void go(Page page, const std::string& course, int tab) {
        nav = {page, course, tab};
    }

    Course* currentCourse() {
        for (Course& c : service->library.courses) {
            if (c.id == nav.course) return &c;
        }
        return nullptr;
    }

    bool hasCanvas() {
        return !service->credentials.canvasToken.empty();
    }

    void header(float x, float y, std::string_view title, std::string_view subtitle) {
        float ty = y + (px(TOP) - measure(title, 15, Bold).y) / 2;
        text(x + px(GUTTER), ty, title, C.text, 15, Bold);
        if (!subtitle.empty()) {
            float tx = x + px(GUTTER) + measure(title, 15, Bold).x + px(10);
            textFit(tx, ty + px(1.5f), std::max(0.0f, dragRight - tx - px(8)), subtitle, C.muted, 13);
        }
        dragLeft = x;
    }

    float topRight() {
        return contentRight - px(150);
    }

    void claimTop(float left) {
        dragRight = std::min(dragRight, left);
    }

    float section(float x, float y, std::string_view title) {
        text(x, y, title, C.text, 14, Bold);
        return y + px(30);
    }

    int fileIcon(const fs::path& path, bool directory) {
        if (directory) return Icon::FOLDER;
        std::string ext = lower(fromPath(path.extension()));
        if (ext == ".pdf" || ext == ".md" || ext == ".txt" || ext == ".doc" || ext == ".docx") return Icon::FILE_TEXT;
        if (ext == ".ppt" || ext == ".pptx" || ext == ".key") return Icon::PRESENTATION;
        if (ext == ".xls" || ext == ".xlsx" || ext == ".csv") return Icon::FILE_SHEET;
        if (ext == ".zip" || ext == ".rar" || ext == ".7z" || ext == ".gz" || ext == ".tar") return Icon::FILE_ARCHIVE;
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".gif" || ext == ".svg" || ext == ".webp")
            return Icon::FILE_IMAGE;
        if (ext == ".mp4" || ext == ".mov" || ext == ".mkv" || ext == ".avi") return Icon::FILE_VIDEO;
        if (ext == ".mp3" || ext == ".wav" || ext == ".m4a") return Icon::FILE_AUDIO;
        if (ext == ".py" || ext == ".m" || ext == ".c" || ext == ".cpp" || ext == ".h" || ext == ".ipynb" ||
            ext == ".java" || ext == ".js" || ext == ".json")
            return Icon::FILE_CODE;
        return Icon::FILE;
    }

    void openPath(const fs::path& path) {
        if (!platform::open(path)) toast("无法打开 " + fromPath(path.filename()), Toast::Failed);
    }

    void revealPath(const fs::path& path) {
        if (!platform::reveal(path)) toast("无法打开文件夹", Toast::Failed);
    }

    void copyPath(const fs::path& path) {
        std::string text = fromPath(fs::path(path).make_preferred());
#ifdef _WIN32
        text = replaceAll(text, "/", "\\");
#endif
        ImGui::SetClipboardText(text.c_str());
        toast("已复制路径", Toast::Done);
    }

    namespace {
        bool navRow(const char* id, int glyph, std::string_view label, std::string_view detail, bool selected, float x,
                    float y, float w, int badgeCount = 0) {
            float h = px(detail.empty() ? 34 : 40);
            Hit r = hit(id, x, y, w, h);
            float sel = anim(ImGui::GetItemID() + 3, selected ? 1.0f : 0.0f, 18.0f);
            rect(x, y, w, h, mix(fade(C.hover, r.hover), C.hoverStrong, sel), px(8));
            if (sel > 0.01f) {
                float bar = px(14) * easeOut(sel);
                rect(x + px(1), y + (h - bar) / 2, px(3), bar, C.accent, px(2));
            }
            ImU32 ink = mix(C.text2, C.text, sel);
            float tx = x + px(12);
            if (glyph) {
                icon(x + px(21), y + h / 2, glyph, 16, mix(C.muted, C.text, std::max(sel, r.hover)));
                tx = x + px(36);
            }
            float right = x + w - px(10);
            if (badgeCount > 0) {
                std::string n = std::to_string(badgeCount);
                float bw = measure(n, 11, Bold).x + px(10);
                right -= bw;
                badge(right, y + (h - px(19)) / 2, n, C.accent, C.onAccent, 11);
                right -= px(6);
            }
            if (detail.empty()) {
                textFit(tx, y + (h - measure(label, 13).y) / 2, right - tx, label, ink, 13, selected ? Bold : Regular);
            } else {
                textFit(tx, y + px(4), right - tx, label, ink, 12, Bold);
                textFit(tx, y + px(21), right - tx, detail, mix(C.muted, C.text2, sel), 12);
            }
            return r.clicked;
        }

        void logo(float x, float y) {
            float s = px(30);
            rect(x, y, s, s, C.accent, px(8));
            ImVec2 t = measure("SSS", 11.5f, Bold);
            text(x + (s - t.x) / 2, y + (s - t.y) / 2 - px(0.5f), "SSS", C.onAccent, 11.5f, Bold);
            text(x + s + px(10), y - px(1), "S.S.S", C.text, 15, Bold);
            text(x + s + px(10), y + px(17), "SJTU 课程知识库", C.muted, 11.5f);
        }

        void activity(float x, float y, float w) {
            app::Activity a = service->activity();
            float shown = anim("activity", a.busy ? 1.0f : 0.0f, 12.0f);
            if (shown < 0.01f) return;
            float h = px(76);
            float yy = y - h * easeOut(shown);
            float saved = opacity;
            opacity *= shown;
            card(x, yy, w, h - px(8), 10);
            static app::Activity last;
            if (a.busy) last = a;
            spinner(x + px(18), yy + px(18), px(6), C.accent);
            textFit(x + px(32), yy + px(10), w - px(66), (last.checking ? "检查 " : "同步 ") + last.course, C.text, 12.5f, Bold);
            textFit(x + px(12), yy + px(32), w - px(24), last.progress.stage, C.muted, 11.5f);
            float f = last.progress.total > 0 ? (float) last.progress.done / (float) last.progress.total : 0;
            progressBar(x + px(12), yy + px(54), w - px(24), px(4), f, last.progress.total == 0);
            if (iconButton("cancel", Icon::CLOSE, x + w - px(30), yy + px(6), px(24), "取消")) service->cancel();
            opacity = saved;
        }

        void sidebar(float h) {
            float w = px(SIDEBAR);
            rect(0, 0, w, h, C.sidebar);
            rect(w - 1, 0, 1, h, C.outline);
            logo(px(18), px(16));
            float x = px(10), rw = w - px(20);
            float y = px(64);
            if (navRow("home", Icon::LAYOUT, "总览", "", nav.page == Page::Home, x, y, rw)) go(Page::Home);
            y += px(40);

            float bottom = h - px(88);
            Scroll list("courses", 0, y, w - 1, bottom - y);
            ImVec2 o = list.origin();
            float cy = 0;
            std::map<std::string, std::vector<Course*>, std::greater<>> terms;
            for (Course& c : service->library.courses) terms[c.term].push_back(&c);
            for (auto& [term, courses] : terms) {
                text(o.x + px(22), o.y + cy + px(8), term, C.faint, 11.5f, Bold);
                cy += px(30);
                for (Course* c : courses) {
                    ImGui::PushID(c->id.c_str());
                    int pending = (int) service->view(*c).pending.size();
                    bool sel = nav.page == Page::Course && nav.course == c->id;
                    if (navRow("course", 0, c->code, c->name, sel, o.x + x, o.y + cy, rw, pending)) go(Page::Course, c->id);
                    ImGui::PopID();
                    cy += px(42);
                }
                cy += px(6);
            }
            if (navRow("add", Icon::PLUS, "添加课程", "", false, o.x + x, o.y + cy + px(4), rw)) openAddCourses();
            cy += px(46);
            list.end(cy);

            activity(x, bottom - px(4), rw);
            y = bottom + px(6);
            if (navRow("accounts", Icon::KEY, "账号", "", nav.page == Page::Accounts, x, y, rw)) go(Page::Accounts);
            if (navRow("settings", Icon::SETTINGS, "设置", "", nav.page == Page::Settings, x, y + px(38), rw)) {
                go(Page::Settings);
            }
        }

        void windowControls(float right) {
            float w = px(46), h = px(40);
            float x = right - 3 * w;
            struct Control {
                const char* id;
                int glyph;
            };
            Control controls[] = {{"min", Icon::MINUS},
                                  {"max", window->maximized() ? Icon::SQUARES : Icon::SQUARE},
                                  {"close", Icon::CLOSE}};
            for (int i = 0; i < 3; i++) {
                Hit r = hit(controls[i].id, x + i * w, 0, w, h);
                bool closing = i == 2;
                ImU32 bg = closing ? hex("#E81123") : C.hoverStrong;
                rect(x + i * w, 0, w, h, fade(bg, r.hover), 0);
                icon(x + i * w + w / 2, h / 2, controls[i].glyph, i == 1 ? 13 : 16,
                     closing ? mix(C.muted, hex("#FFFFFF"), r.hover) : mix(C.muted, C.text, r.hover));
                if (r.clicked) {
                    if (i == 0) window->minimize();
                    if (i == 1) window->toggleMaximize();
                    if (i == 2) window->close();
                }
            }
        }
    }
}

namespace shell {

    using namespace screens;

    void init(app::Service& s, Window& w) {
        service = &s;
        window = &w;
        applyTheme(s.settings.theme == "dark", s.settings.accent);
        s.notify = [](const std::string& text, bool failed) { toast(text, failed ? Toast::Failed : Toast::Done); };
    }

    bool dragArea(float x, float y) {
        return (y < px(TOP) && x > dragLeft && x < dragRight) || (x < px(SIDEBAR) && y < px(56));
    }

    void frame() {
        ImGuiIO& io = ImGui::GetIO();
        float W = io.DisplaySize.x, H = io.DisplaySize.y;
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##root", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoScrollWithMouse);
        rect(0, 0, W, H, C.panel);
        sidebar(H);

        float x = px(236), w = W - x;
        contentRight = W;
        dragRight = W - px(150);
        if (!(nav == shownNav)) {
            bool sameCourse = nav.page == shownNav.page && nav.course == shownNav.course;
            shownNav = nav;
            if (!sameCourse) transition = 0.0f;
        }
        transition += (1.0f - transition) * (1.0f - std::exp(-14.0f * dt()));
        if (transition > 0.998f) transition = 1.0f;
        else keepAnimating();
        float eased = easeOut(transition);
        opacity = transition;
        float slide = std::round(px(10) * (1.0f - eased));
        ImGui::PushClipRect(ImVec2(x, 0), ImVec2(W, H), true);
        Course* course = currentCourse();
        if (nav.page == Page::Course && course == nullptr) nav.page = Page::Home;
        switch (nav.page) {
            case Page::Home: home(x + slide, 0, w, H); break;
            case Page::Course: screens::course(*course, x + slide, 0, w, H); break;
            case Page::Accounts: accounts(x + slide, 0, w, H); break;
            case Page::Settings: settings(x + slide, 0, w, H); break;
        }
        ImGui::PopClipRect();
        opacity = 1.0f;
        windowControls(W);
        ImGui::End();

        addCoursesDialog();
        drawOverlays(W, H);
    }
}
