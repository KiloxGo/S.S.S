#pragma once

#include "imgui.h"

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

// The design system: theme tokens, fonts, motion and the handful of controls every screen is built from.
// Geometry is in framebuffer pixels; px() turns layout units into pixels for the current DPI and zoom.
namespace ui {

    struct Palette {
        ImU32 shell, sidebar, panel, surface, raised, sunken, menu;
        ImU32 text, text2, muted, faint;
        ImU32 outline, outlineSoft, divider;
        ImU32 hover, hoverStrong, rowHover;
        ImU32 accent, accentSoft, accentText, onAccent;
        ImU32 primary, onPrimary;
        ImU32 danger, success, warning;
        ImU32 shadow, scrim, thumb, selection;
        bool dark = false;
    };
    extern Palette C;
    void applyTheme(bool dark, const std::string& accentHex);
    ImU32 hex(std::string_view text);

    extern float S;
    inline float px(float v) {
        return std::round(v * S);
    }

    // Frame and motion. anim() eases toward a target with an exponential spring and keeps frames coming
    // while anything is still moving; everything else idles the render loop.
    void beginFrame();
    float dt();
    double time();
    void keepAnimating();
    bool animating();
    float anim(ImGuiID id, float target, float speed = 14.0f);
    float anim(std::string_view key, float target, float speed = 14.0f);
    float animFrom(std::string_view key, float target, float initial, float speed = 14.0f);
    inline float easeOut(float t) {
        return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    }

    extern float opacity;  // page transitions fade everything drawn through ui::
    ImU32 fade(ImU32 color, float alpha = 1.0f);
    ImU32 mix(ImU32 a, ImU32 b, float t);

    enum Weight { Regular, Bold };
    void loadFonts();
    ImFont* font(Weight w = Regular);
    ImVec2 measure(std::string_view text, float size, Weight w = Regular);
    void text(float x, float y, std::string_view s, ImU32 c, float size, Weight w = Regular);
    std::string ellipsize(std::string_view s, float maxW, float size, Weight w = Regular);
    void textFit(float x, float y, float maxW, std::string_view s, ImU32 c, float size, Weight w = Regular);
    float textWrapped(float x, float y, float width, std::string_view s, ImU32 c, float size, bool draw = true);
    void icon(float cx, float cy, int glyph, float size, ImU32 c);

    ImDrawList* dl();
    void rect(float x, float y, float w, float h, ImU32 c, float r = 0, ImDrawFlags corners = 0);
    void stroke(float x, float y, float w, float h, ImU32 c, float r = 0, float t = 1);
    void shadow(float x, float y, float w, float h, float r, float spread, ImU32 c);
    void circle(float cx, float cy, float r, ImU32 c);
    void hline(float x0, float x1, float y, ImU32 c);
    void spinner(float cx, float cy, float r, ImU32 c, float thickness = 0);

    struct Hit {
        bool hovered = false;
        bool held = false;
        bool clicked = false;
        bool doubleClicked = false;
        bool rightClicked = false;
        float hover = 0;  // animated 0..1
        float press = 0;
    };
    Hit hit(const char* id, float x, float y, float w, float h, bool enabled = true);
    void tooltip(std::string_view text);
    void cursorHand();

    enum class Style { Primary, Secondary, Ghost, Accent, Danger };
    float buttonWidth(std::string_view label, int glyph = 0);
    bool button(const char* id, std::string_view label, float x, float y, Style style = Style::Secondary, int glyph = 0,
                float w = 0, bool enabled = true);
    bool iconButton(const char* id, int glyph, float x, float y, float size, std::string_view tip = {},
                    bool active = false);
    bool toggle(const char* id, bool& value, float x, float y);
    float segmentedWidth(const std::vector<std::string>& items);
    int segmented(const char* id, const std::vector<std::string>& items, int current, float x, float y);
    bool textField(const char* id, std::string& value, float x, float y, float w, std::string_view hint,
                   bool secret = false);
    float badge(float x, float y, std::string_view text, ImU32 fill, ImU32 ink, float size = 11.5f);
    void progressBar(float x, float y, float w, float h, float fraction, bool indeterminate = false);
    void card(float x, float y, float w, float h, float r = 12);

    // Scroll regions: an ImGui child with momentum-free smooth wheel scrolling and a slim overlay scrollbar.
    // Draw content relative to origin(); report the content height to end().
    struct Scroll {
        Scroll(const char* id, float x, float y, float w, float h);
        ~Scroll();
        ImVec2 origin() const;
        void end(float contentHeight);
        bool visible(float y, float h) const;  // y relative to origin
        float x, y, w, h;
        float offset = 0;

    private:
        ImGuiID key;
        bool ended = false;
    };
    void scrollTo(const char* id, float offset);

    enum class Toast { Info, Done, Failed };
    void toast(std::string text, Toast kind = Toast::Info);
    void drawOverlays(float right, float bottom);  // toasts and tooltips, on top of everything

    bool beginMenu(const char* id);
    bool menuItem(std::string_view label, int glyph = 0, bool danger = false);
    void endMenu();
    void openMenu(const char* id);

    std::string relativeTime(long long seconds);  // "3 分钟前", "2 天后"
}

namespace Icon {
    constexpr int FILE = 0xe0c0;
    constexpr int FILE_TEXT = 0xe0cc;
    constexpr int FILE_ARCHIVE = 0xe30d;
    constexpr int FILE_IMAGE = 0xe31c;
    constexpr int FILE_VIDEO = 0xe32b;
    constexpr int FILE_AUDIO = 0xe31a;
    constexpr int FILE_SHEET = 0xe326;
    constexpr int FILE_CODE = 0xe0c3;
    constexpr int PRESENTATION = 0xe4ae;
    constexpr int FOLDER = 0xe0d7;
    constexpr int FOLDER_OPEN = 0xe247;
    constexpr int BOOK = 0xe05f;
    constexpr int CAP = 0xe234;
    constexpr int CALENDAR = 0xe304;
    constexpr int BELL = 0xe059;
    constexpr int MEGAPHONE = 0xe235;
    constexpr int REFRESH = 0xe145;
    constexpr int DOWNLOAD = 0xe0b2;
    constexpr int CLOUD_DOWN = 0xe089;
    constexpr int COPY = 0xe09e;
    constexpr int EXTERNAL = 0xe0b9;
    constexpr int SEARCH = 0xe151;
    constexpr int SETTINGS = 0xe154;
    constexpr int USER = 0xe19f;
    constexpr int KEY = 0xe4a3;
    constexpr int STAR = 0xe176;
    constexpr int MESSAGE = 0xe117;
    constexpr int VIDEO = 0xe1a5;
    constexpr int CAPTIONS = 0xe3a4;
    constexpr int CHECK = 0xe06c;
    constexpr int CHECK_CIRCLE = 0xe226;
    constexpr int CLOSE = 0xe1b2;
    constexpr int MINUS = 0xe11c;
    constexpr int SQUARE = 0xe167;
    constexpr int SQUARES = 0xe4a2;
    constexpr int CHEVRON_RIGHT = 0xe06f;
    constexpr int CHEVRON_DOWN = 0xe06d;
    constexpr int ARROW_LEFT = 0xe048;
    constexpr int ARROW_UP_RIGHT = 0xe04d;
    constexpr int PLUS = 0xe13d;
    constexpr int TRASH = 0xe18e;
    constexpr int HISTORY = 0xe1f5;
    constexpr int SPARKLES = 0xe412;
    constexpr int LINK = 0xe102;
    constexpr int SUN = 0xe178;
    constexpr int MOON = 0xe11e;
    constexpr int INBOX = 0xe0f7;
    constexpr int LAYOUT = 0xe0ff;
    constexpr int EYE = 0xe0ba;
    constexpr int EYE_OFF = 0xe0bb;
    constexpr int LOCK = 0xe10b;
    constexpr int INFO = 0xe0f9;
    constexpr int ALERT = 0xe193;
    constexpr int HARD_DRIVE = 0xe0ed;
    constexpr int LIBRARY = 0xe100;
    constexpr int NOTEBOOK = 0xe596;
    constexpr int CLIPBOARD = 0xe086;
    constexpr int BOT = 0xe1bb;
    constexpr int PLUG = 0xe37f;
    constexpr int FOLDER_TREE = 0xe33c;
    constexpr int THUMBS_UP = 0xe18a;
    constexpr int SCROLL = 0xe45f;
    constexpr int CLOCK = 0xe087;
    constexpr int LAYERS = 0xe529;
    constexpr int LIST_CHECKS = 0xe1d0;
    constexpr int BADGE_CHECK = 0xe241;
    constexpr int ACTIVITY = 0xe038;
    constexpr int PAUSE = 0xe12e;
    constexpr int MORE = 0xe0b6;
    constexpr int UP = 0xe0a4;
    constexpr int FILES = 0xe0cf;
    constexpr int CALENDAR_DAYS = 0xe2b9;
    constexpr int FOLDER_MINUS = 0xe0d8;
}
