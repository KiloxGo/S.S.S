#include "ui/Ui.h"

#include "imgui_internal.h"
#include "misc/freetype/imgui_freetype.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <unordered_map>

namespace Fonts {
    extern const unsigned char text[];
    extern const std::size_t textSize;
    extern const unsigned char icons[];
    extern const std::size_t iconsSize;
}

namespace ui {

    Palette C;
    float S = 1.0f;
    float opacity = 1.0f;

    namespace {
        ImFont* fonts[2] = {};
        ImFont* iconFont = nullptr;
        std::unordered_map<ImGuiID, float> motion;
        bool moving = false;
        float frameDt = 1.0f / 60.0f;

        struct ScrollState {
            float target = 0, current = 0, content = 0, bar = 0;
        };
        std::unordered_map<ImGuiID, ScrollState> scrolls;

        struct ToastItem {
            std::string text;
            Toast kind;
            double born;
            float y = -1;
        };
        std::vector<ToastItem> toasts;

        ImGuiID tipOwner = 0;
        double tipSince = 0;
        std::string tipText;
        float tipShown = 0;
        bool tipWanted = false;

        ImU32 rgba(int r, int g, int b, int a = 255) {
            return IM_COL32(r, g, b, a);
        }

        ImVec4 vec(ImU32 c) {
            return ImGui::ColorConvertU32ToFloat4(c);
        }

        int channel(ImU32 c, int shift) {
            return (int) ((c >> shift) & 0xFF);
        }

        ImU32 scale(ImU32 c, float f) {
            return rgba(std::min(255, (int) (channel(c, 0) * f)), std::min(255, (int) (channel(c, 8) * f)),
                        std::min(255, (int) (channel(c, 16) * f)), channel(c, 24));
        }

        ImU32 lift(ImU32 c, int add) {
            return rgba(std::min(255, channel(c, 0) + add), std::min(255, channel(c, 8) + add),
                        std::min(255, channel(c, 16) + add), channel(c, 24));
        }

        // Decodes one UTF-8 code point; advances i.
        unsigned decode(std::string_view s, size_t& i) {
            unsigned char c = (unsigned char) s[i];
            int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
            unsigned cp = n == 1 ? c : n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
            for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | ((unsigned char) s[i + k] & 0x3F);
            i += n;
            return cp;
        }

        std::vector<std::string> systemCjk(bool bold) {
#ifdef _WIN32
            std::string fonts = std::string(std::getenv("WINDIR") ? std::getenv("WINDIR") : "C:\\Windows") + "\\Fonts\\";
            if (bold) return {fonts + "msyhbd.ttc", fonts + "simhei.ttf"};
            return {fonts + "msyh.ttc", fonts + "simhei.ttf", fonts + "simsun.ttc"};
#elif defined(__APPLE__)
            (void) bold;
            return {"/System/Library/Fonts/PingFang.ttc", "/System/Library/Fonts/STHeiti Medium.ttc",
                    "/System/Library/Fonts/Hiragino Sans GB.ttc", "/Library/Fonts/Arial Unicode.ttf"};
#else
            std::string w = bold ? "Bold" : "Regular";
            return {"/usr/share/fonts/opentype/noto/NotoSansCJK-" + w + ".ttc",
                    "/usr/share/fonts/noto-cjk/NotoSansCJK-" + w + ".ttc",
                    "/usr/share/fonts/google-noto-cjk/NotoSansCJK-" + w + ".ttc",
                    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                    "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
                    "/usr/share/fonts/wenquanyi/wqy-microhei/wqy-microhei.ttc",
                    "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf"};
#endif
        }

        int collectionIndex(const std::string& path) {
            if (path.find("msyh") != std::string::npos) return 1;          // Microsoft YaHei UI
            if (path.find("NotoSansCJK") != std::string::npos) return 2;   // Simplified Chinese face
            return 0;
        }

        ImFont* buildFont(bool bold) {
            ImGuiIO& io = ImGui::GetIO();
            ImFontConfig base;
            base.FontDataOwnedByAtlas = false;
            base.FontLoaderFlags = ImGuiFreeTypeLoaderFlags_LightHinting | (bold ? ImGuiFreeTypeLoaderFlags_Bold : 0);
            ImFont* font = io.Fonts->AddFontFromMemoryTTF((void*) Fonts::text, (int) Fonts::textSize, 16.0f, &base);
            for (bool wantBold : {bold, false}) {
                for (const std::string& path : systemCjk(wantBold)) {
                    std::error_code ec;
                    if (!std::filesystem::exists(std::filesystem::path(std::u8string(path.begin(), path.end())), ec)) continue;
                    ImFontConfig cjk;
                    cjk.MergeMode = true;
                    cjk.FontNo = (ImU32) collectionIndex(path);
                    cjk.FontLoaderFlags = ImGuiFreeTypeLoaderFlags_LightHinting |
                                          (bold && !wantBold ? ImGuiFreeTypeLoaderFlags_Bold : 0);
                    if (io.Fonts->AddFontFromFileTTF(path.c_str(), 16.0f, &cjk) != nullptr) return font;
                }
            }
            return font;
        }
    }

    ImU32 hex(std::string_view t) {
        if (!t.empty() && t[0] == '#') t.remove_prefix(1);
        unsigned v = (unsigned) std::strtoul(std::string(t).c_str(), nullptr, 16);
        if (t.size() == 6) return rgba((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
        if (t.size() == 8) return rgba((v >> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
        return rgba(0, 0, 0);
    }

    // Neutral palettes after b-music's light and dark themes; the accent is the user's.
    void applyTheme(bool dark, const std::string& accentHex) {
        Palette& p = C;
        p.dark = dark;
        p.accent = hex(accentHex);
        if (!dark) {
            p.shell = hex("#FFFFFF");
            p.sidebar = hex("#FAFAFA");
            p.panel = hex("#FFFFFF");
            p.surface = hex("#FFFFFF");
            p.raised = hex("#F5F5F5");
            p.sunken = hex("#F0F0F0");
            p.menu = hex("#FFFFFF");
            p.text = hex("#0A0A0A");
            p.text2 = hex("#262626");
            p.muted = hex("#737373");
            p.faint = hex("#A3A3A3");
            p.outline = hex("#E5E5E5");
            p.outlineSoft = hex("#EBEBEB");
            p.divider = hex("#00000014");
            p.hover = hex("#0000000A");
            p.hoverStrong = hex("#00000012");
            p.rowHover = hex("#F5F5F5");
            p.primary = hex("#171717");
            p.onPrimary = hex("#FAFAFA");
            p.danger = hex("#E7000B");
            p.success = hex("#2F9E5C");
            p.warning = hex("#C27803");
            p.shadow = hex("#0000001C");
            p.scrim = hex("#00000059");
            p.thumb = hex("#D4D4D4");
            p.accentSoft = mix(p.surface, p.accent, 0.12f);
            p.accentText = scale(p.accent, 0.8f);
        } else {
            p.shell = hex("#0A0A0A");
            p.sidebar = hex("#141414");
            p.panel = hex("#0A0A0A");
            p.surface = hex("#171717");
            p.raised = hex("#262626");
            p.sunken = hex("#1F1F1F");
            p.menu = hex("#171717");
            p.text = hex("#FAFAFA");
            p.text2 = hex("#E5E5E5");
            p.muted = hex("#A1A1A1");
            p.faint = hex("#737373");
            p.outline = hex("#282828");
            p.outlineSoft = hex("#222222");
            p.divider = hex("#FFFFFF1A");
            p.hover = hex("#FFFFFF0D");
            p.hoverStrong = hex("#FFFFFF16");
            p.rowHover = hex("#1F1F1F");
            p.primary = hex("#FAFAFA");
            p.onPrimary = hex("#0A0A0A");
            p.danger = hex("#FF6467");
            p.success = hex("#5CC98A");
            p.warning = hex("#E8A33D");
            p.shadow = hex("#0000005A");
            p.scrim = hex("#00000080");
            p.thumb = hex("#404040");
            p.accentSoft = mix(p.surface, p.accent, 0.22f);
            p.accentText = lift(p.accent, 40);
        }
        p.onAccent = hex("#FFFFFF");
        p.selection = (p.accent & 0x00FFFFFF) | (dark ? 0x66000000 : 0x40000000);

        ImGuiStyle& s = ImGui::GetStyle();
        s.WindowBorderSize = 0;
        s.FrameBorderSize = 0;
        s.PopupBorderSize = 1;
        s.PopupRounding = 10;
        s.WindowPadding = ImVec2(0, 0);
        s.ItemSpacing = ImVec2(0, 0);
        s.ScrollbarSize = 0;
        ImVec4* c = s.Colors;
        c[ImGuiCol_Text] = vec(p.text);
        c[ImGuiCol_TextDisabled] = vec(p.faint);
        c[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_PopupBg] = vec(p.menu);
        c[ImGuiCol_Border] = vec(p.outline);
        c[ImGuiCol_FrameBg] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_FrameBgHovered] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_FrameBgActive] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_TextSelectedBg] = vec(p.selection);
        c[ImGuiCol_NavCursor] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_InputTextCursor] = vec(p.text);
        c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0);
    }

    void beginFrame() {
        frameDt = std::clamp(ImGui::GetIO().DeltaTime, 1.0f / 500.0f, 1.0f / 20.0f);
        moving = false;
        opacity = 1.0f;
        tipWanted = false;
    }

    float dt() {
        return frameDt;
    }

    double time() {
        return ImGui::GetTime();
    }

    void keepAnimating() {
        moving = true;
    }

    bool animating() {
        return moving || !toasts.empty() || tipShown > 0.001f;
    }

    float anim(ImGuiID id, float target, float speed) {
        auto [it, fresh] = motion.try_emplace(id, target);
        float& v = it->second;
        if (fresh) return v;
        v += (target - v) * (1.0f - std::exp(-speed * frameDt));
        if (std::fabs(target - v) < 0.002f) {
            v = target;
        } else {
            moving = true;
        }
        return v;
    }

    float anim(std::string_view key, float target, float speed) {
        return anim(ImHashStr(key.data(), key.size()), target, speed);
    }

    float animFrom(std::string_view key, float target, float initial, float speed) {
        ImGuiID id = ImHashStr(key.data(), key.size());
        motion.try_emplace(id, initial);
        return anim(id, target, speed);
    }

    ImU32 fade(ImU32 c, float a) {
        int alpha = (int) (channel(c, 24) * std::clamp(a * opacity, 0.0f, 1.0f) + 0.5f);
        return (c & 0x00FFFFFF) | ((ImU32) alpha << 24);
    }

    ImU32 mix(ImU32 a, ImU32 b, float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        auto m = [&](int shift) { return (int) (channel(a, shift) + (channel(b, shift) - channel(a, shift)) * t + 0.5f); };
        return rgba(m(0), m(8), m(16), m(24));
    }

    void loadFonts() {
        fonts[Regular] = buildFont(false);
        fonts[Bold] = buildFont(true);
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        iconFont = ImGui::GetIO().Fonts->AddFontFromMemoryTTF((void*) Fonts::icons, (int) Fonts::iconsSize, 16.0f, &cfg);
    }

    ImFont* font(Weight w) {
        return fonts[w];
    }

    ImVec2 measure(std::string_view s, float size, Weight w) {
        return fonts[w]->CalcTextSizeA(px(size), FLT_MAX, 0, s.data(), s.data() + s.size());
    }

    void text(float x, float y, std::string_view s, ImU32 c, float size, Weight w) {
        dl()->AddText(fonts[w], px(size), ImVec2(std::round(x), std::round(y)), fade(c), s.data(), s.data() + s.size());
    }

    std::string ellipsize(std::string_view s, float maxW, float size, Weight w) {
        if (measure(s, size, w).x <= maxW) return std::string(s);
        float dots = measure("…", size, w).x;
        std::string out;
        float width = 0;
        ImFontBaked* baked = fonts[w]->GetFontBaked(px(size));
        for (size_t i = 0; i < s.size();) {
            size_t start = i;
            unsigned cp = decode(s, i);
            float advance = baked->GetCharAdvance((ImWchar) cp);
            if (width + advance + dots > maxW) break;
            width += advance;
            out.append(s.substr(start, i - start));
        }
        return out + "…";
    }

    void textFit(float x, float y, float maxW, std::string_view s, ImU32 c, float size, Weight w) {
        text(x, y, ellipsize(s, maxW, size, w), c, size, w);
    }

    // Wraps on any character, which suits Chinese; returns the height used.
    float textWrapped(float x, float y, float width, std::string_view s, ImU32 c, float size, bool draw) {
        ImFontBaked* baked = fonts[Regular]->GetFontBaked(px(size));
        float line = px(size) * 1.6f;
        float cy = y;
        size_t lineStart = 0, i = 0, lastBreak = std::string_view::npos;
        float w = 0;
        auto flush = [&](size_t end) {
            if (draw) text(x, cy + (line - px(size)) / 2, s.substr(lineStart, end - lineStart), c, size);
            cy += line;
        };
        while (i < s.size()) {
            size_t at = i;
            unsigned cp = decode(s, i);
            if (cp == '\n') {
                flush(at);
                lineStart = i;
                w = 0;
                lastBreak = std::string_view::npos;
                continue;
            }
            float adv = baked->GetCharAdvance((ImWchar) cp);
            if (cp == ' ') lastBreak = i;
            if (w + adv > width && at > lineStart) {
                size_t cut = lastBreak != std::string_view::npos && lastBreak > lineStart ? lastBreak : at;
                flush(cut);
                lineStart = cut;
                i = cut;
                w = 0;
                lastBreak = std::string_view::npos;
                continue;
            }
            w += adv;
        }
        if (lineStart < s.size()) flush(s.size());
        return cy - y;
    }

    void icon(float cx, float cy, int glyph, float size, ImU32 c) {
        float pxSize = px(size);
        ImFontBaked* baked = iconFont->GetFontBaked(pxSize);
        const ImFontGlyph* g = baked->FindGlyphNoFallback((ImWchar) glyph);
        if (g == nullptr) return;
        char utf8[5] = {};
        ImTextCharToUtf8(utf8, (unsigned) glyph);
        ImVec2 at(std::round(cx - (g->X0 + g->X1) / 2), std::round(cy - (g->Y0 + g->Y1) / 2));
        dl()->AddText(iconFont, pxSize, at, fade(c), utf8);
    }

    ImDrawList* dl() {
        return ImGui::GetWindowDrawList();
    }

    void rect(float x, float y, float w, float h, ImU32 c, float r, ImDrawFlags corners) {
        if (w <= 0 || h <= 0) return;
        dl()->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), fade(c), r, corners);
    }

    void stroke(float x, float y, float w, float h, ImU32 c, float r, float t) {
        dl()->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + h - 0.5f), fade(c), r, 0, t);
    }

    namespace {
        // Soft shadow from stacked rounded rects; the opaque shape drawn on top hides the dense centre.
        void softShadow(ImDrawList* d, float x, float y, float w, float h, float r, float spread, ImU32 c) {
            const int layers = 6;
            float alpha = channel(c, 24) / 255.0f;
            for (int i = layers; i >= 1; i--) {
                float t = (float) i / layers;
                float e = spread * t;
                float a = alpha * (1.0f - t) * (1.0f - t) * 0.9f + alpha * 0.06f;
                ImU32 layer = (c & 0x00FFFFFF) | ((ImU32) std::clamp((int) (a * 255.0f / 2.2f), 0, 255) << 24);
                d->AddRectFilled(ImVec2(x - e, y - e + spread * 0.35f), ImVec2(x + w + e, y + h + e + spread * 0.35f),
                                 layer, r + e);
            }
        }
    }

    void shadow(float x, float y, float w, float h, float r, float spread, ImU32 c) {
        softShadow(dl(), x, y, w, h, r, spread, fade(c));
    }

    void circle(float cx, float cy, float r, ImU32 c) {
        dl()->AddCircleFilled(ImVec2(cx, cy), r, fade(c), 0);
    }

    void hline(float x0, float x1, float y, ImU32 c) {
        dl()->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + std::max(1.0f, std::floor(S))), fade(c));
    }

    void spinner(float cx, float cy, float r, ImU32 c, float thickness) {
        float t = (float) time();
        float start = t * 5.2f;
        float span = 1.2f + 0.9f * std::sin(t * 2.2f);
        ImDrawList* d = dl();
        d->PathArcTo(ImVec2(cx, cy), r, start, start + span, 24);
        d->PathStroke(fade(c), 0, thickness > 0 ? thickness : std::max(1.5f, r * 0.22f));
        keepAnimating();
    }

    Hit hit(const char* id, float x, float y, float w, float h, bool enabled) {
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::InvisibleButton(id, ImVec2(std::max(w, 1.0f), std::max(h, 1.0f)),
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        Hit r;
        ImGuiID item = ImGui::GetItemID();
        if (enabled) {
            r.hovered = ImGui::IsItemHovered();
            r.held = ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
            r.clicked = ImGui::IsItemDeactivated() && r.hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left);
            r.doubleClicked = r.hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
            r.rightClicked = r.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        }
        r.hover = anim(item, r.hovered ? 1.0f : 0.0f, 20.0f);
        r.press = anim(item + 1, r.held ? 1.0f : 0.0f, 28.0f);
        if (r.hovered) {
            tipOwner = tipOwner == item ? item : (tipSince = time(), item);
            tipWanted = true;
        }
        return r;
    }

    void tooltip(std::string_view text) {
        if (ImGui::IsItemHovered() && tipOwner == ImGui::GetItemID() && time() - tipSince > 0.5) {
            tipText = text;
        }
        if (ImGui::IsItemHovered()) keepAnimating();
    }

    void cursorHand() {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    float buttonWidth(std::string_view label, int glyph) {
        float w = measure(label, 13, Bold).x + px(glyph ? 34 : 24);
        return label.empty() ? px(32) : w;
    }

    bool button(const char* id, std::string_view label, float x, float y, Style style, int glyph, float w,
                bool enabled) {
        if (w <= 0) w = buttonWidth(label, glyph);
        float h = px(32);
        Hit r = hit(id, x, y, w, h, enabled);
        ImU32 fill, ink, line = 0;
        switch (style) {
            case Style::Primary:
                fill = mix(C.primary, C.dark ? hex("#D4D4D4") : hex("#404040"), r.hover * 0.6f);
                ink = C.onPrimary;
                break;
            case Style::Accent:
                fill = mix(C.accent, C.dark ? lift(C.accent, 30) : scale(C.accent, 0.85f), r.hover);
                ink = C.onAccent;
                break;
            case Style::Danger:
                fill = mix(C.surface, C.danger, 0.08f + r.hover * 0.08f);
                ink = C.danger;
                line = mix(C.outline, C.danger, 0.4f);
                break;
            case Style::Ghost:
                fill = mix(C.hover & 0x00FFFFFF, C.hoverStrong, r.hover);
                ink = C.text2;
                break;
            default:
                fill = mix(C.surface, C.raised, r.hover);
                ink = C.text;
                line = C.outline;
        }
        float a = enabled ? 1.0f : 0.45f;
        float inset = r.press * px(1);
        rect(x + inset, y + inset, w - 2 * inset, h - 2 * inset, fade(fill, a), px(8));
        if (line != 0) stroke(x + inset, y + inset, w - 2 * inset, h - 2 * inset, fade(line, a), px(8));
        float tw = measure(label, 13, Bold).x;
        float cx = x + (w - tw - (glyph ? px(22) : 0)) / 2;
        if (glyph) {
            icon(cx + px(8), y + h / 2, glyph, 15, fade(ink, a));
            cx += px(22);
        }
        text(cx, y + (h - measure(label, 13, Bold).y) / 2, label, fade(ink, a), 13, Bold);
        if (r.hovered && enabled) cursorHand();
        return r.clicked;
    }

    bool iconButton(const char* id, int glyph, float x, float y, float size, std::string_view tip, bool active) {
        Hit r = hit(id, x, y, size, size);
        float bg = std::max(r.hover * 0.9f, active ? 1.0f : 0.0f);
        rect(x, y, size, size, mix(C.hover & 0x00FFFFFF, C.hoverStrong, bg), px(8));
        icon(x + size / 2, y + size / 2 + r.press * px(1), glyph, 16, mix(C.muted, C.text, std::max(r.hover, active ? 1.0f : 0.0f)));
        if (!tip.empty()) tooltip(tip);
        return r.clicked;
    }

    bool toggle(const char* id, bool& value, float x, float y) {
        float w = px(36), h = px(20);
        Hit r = hit(id, x, y, w, h);
        if (r.clicked) value = !value;
        float on = anim(ImGui::GetItemID() + 7, value ? 1.0f : 0.0f, 18.0f);
        rect(x, y, w, h, mix(mix(C.raised, C.outline, 0.6f + r.hover * 0.4f), C.accent, on), h / 2);
        float knob = h - px(4);
        float kx = x + px(2) + (w - knob - px(4)) * easeOut(on);
        shadow(kx, y + px(2), knob, knob, knob / 2, px(3), C.shadow);
        circle(kx + knob / 2, y + h / 2, knob / 2, hex("#FFFFFF"));
        if (r.hovered) cursorHand();
        return r.clicked;
    }

    float segmentedWidth(const std::vector<std::string>& items) {
        float w = px(4);
        for (const std::string& s : items) w += measure(s, 13, Bold).x + px(26);
        return w;
    }

    int segmented(const char* id, const std::vector<std::string>& items, int current, float x, float y) {
        float h = px(32);
        float total = segmentedWidth(items);
        rect(x, y, total, h, C.sunken, px(9));
        ImGui::PushID(id);
        float cx = x + px(2);
        float selX = 0, selW = 0;
        int picked = current;
        std::vector<std::pair<float, float>> spans;
        for (size_t i = 0; i < items.size(); i++) {
            float w = measure(items[i], 13, Bold).x + px(26);
            spans.emplace_back(cx, w);
            if ((int) i == current) {
                selX = cx;
                selW = w;
            }
            cx += w;
        }
        float ax = anim(ImGui::GetID("x"), selX - x, 20.0f);
        float aw = anim(ImGui::GetID("w"), selW, 20.0f);
        shadow(x + ax, y + px(2), aw, h - px(4), px(7), px(4), C.shadow);
        rect(x + ax, y + px(2), aw, h - px(4), C.dark ? C.raised : C.surface, px(7));
        for (size_t i = 0; i < items.size(); i++) {
            auto [sx, sw] = spans[i];
            ImGui::PushID((int) i);
            Hit r = hit("seg", sx, y, sw, h);
            ImGui::PopID();
            if (r.clicked) picked = (int) i;
            bool sel = (int) i == current;
            text(sx + px(13), y + (h - measure(items[i], 13, Bold).y) / 2, items[i],
                 sel ? C.text : mix(C.muted, C.text, r.hover), 13, Bold);
        }
        ImGui::PopID();
        return picked;
    }

    namespace {
        int resizeString(ImGuiInputTextCallbackData* data) {
            if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
                auto* s = (std::string*) data->UserData;
                s->resize((size_t) data->BufTextLen);
                data->Buf = s->data();
            }
            return 0;
        }
    }

    bool textField(const char* id, std::string& value, float x, float y, float w, std::string_view hint, bool secret) {
        float h = px(34);
        ImGui::PushID(id);
        ImGuiID focusKey = ImGui::GetID("focus");
        bool focused = ImGui::GetActiveID() == ImGui::GetID("##input");
        float f = anim(focusKey, focused ? 1.0f : 0.0f, 18.0f);
        if (f > 0.01f) rect(x - px(3) * f, y - px(3) * f, w + px(6) * f, h + px(6) * f, fade(C.accentSoft, f), px(11));
        rect(x, y, w, h, C.surface, px(8));
        stroke(x, y, w, h, mix(C.outline, C.accent, f), px(8));
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushFont(fonts[Regular], px(13.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(11), (h - ImGui::GetFontSize()) / 2));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(fade(C.text)));
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImGui::ColorConvertU32ToFloat4(fade(C.faint)));
        ImGui::SetNextItemWidth(w);
        std::string hintText(hint);
        ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackResize | (secret ? ImGuiInputTextFlags_Password : 0);
        bool changed = ImGui::InputTextWithHint("##input", hintText.c_str(), value.data(), value.capacity() + 1, flags,
                                                resizeString, &value);
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar();
        ImGui::PopFont();
        ImGui::PopID();
        return changed;
    }

    float badge(float x, float y, std::string_view s, ImU32 fill, ImU32 ink, float size) {
        ImVec2 t = measure(s, size, Bold);
        float w = t.x + px(12), h = px(size + 8);
        rect(x, y, w, h, fill, h / 2);
        text(x + px(6), y + (h - t.y) / 2, s, ink, size, Bold);
        return w;
    }

    void progressBar(float x, float y, float w, float h, float fraction, bool indeterminate) {
        rect(x, y, w, h, C.sunken, h / 2);
        if (indeterminate) {
            float t = (float) std::fmod(time() * 0.9, 1.0);
            float a = std::clamp(t * 1.4f - 0.3f, 0.0f, 1.0f), b = std::clamp(t * 1.4f + 0.05f, 0.0f, 1.0f);
            rect(x + w * a, y, w * (b - a), h, C.accent, h / 2);
            keepAnimating();
        } else {
            rect(x, y, w * std::clamp(fraction, 0.0f, 1.0f), h, C.accent, h / 2);
        }
    }

    void card(float x, float y, float w, float h, float r) {
        if (!C.dark) shadow(x, y, w, h, px(r), px(10), hex("#0000000C"));
        rect(x, y, w, h, C.surface, px(r));
        stroke(x, y, w, h, C.outline, px(r));
    }

    Scroll::Scroll(const char* id, float x0, float y0, float w0, float h0) : x(x0), y(y0), w(w0), h(h0) {
        key = ImGui::GetID(id);
        ScrollState& s = scrolls[key];
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::SetNextWindowContentSize(ImVec2(w, std::max(s.content, h)));
        ImGui::BeginChild(id, ImVec2(w, h), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground);
        float max = std::max(0.0f, s.content - h);
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::GetIO().MouseWheel != 0.0f) {
            s.target -= ImGui::GetIO().MouseWheel * px(110);
            s.bar = 1.0f;
        }
        s.target = std::clamp(s.target, 0.0f, max);
        s.current += (s.target - s.current) * (1.0f - std::exp(-20.0f * frameDt));
        if (std::fabs(s.target - s.current) < 0.3f) {
            s.current = s.target;
        } else {
            keepAnimating();
        }
        s.current = std::clamp(s.current, 0.0f, max);
        ImGui::SetScrollY(std::round(s.current));
        offset = std::round(s.current);
    }

    ImVec2 Scroll::origin() const {
        return ImVec2(x, y - offset);
    }

    bool Scroll::visible(float top, float height) const {
        return top + height >= offset && top <= offset + h;
    }

    void Scroll::end(float contentHeight) {
        ScrollState& s = scrolls[key];
        s.content = contentHeight;
        bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
        if (contentHeight > h + 1) {
            float want = hovered ? 0.55f : 0.0f;
            s.bar = std::max(want, s.bar - frameDt * 1.6f);
            if (s.bar > 0.0f) {
                if (s.bar > want) keepAnimating();
                float track = h - px(8);
                float thumb = std::max(px(28), track * h / contentHeight);
                float ty = y + px(4) + (track - thumb) * (s.current / std::max(1.0f, contentHeight - h));
                ImDrawList* d = ImGui::GetWindowDrawList();
                d->AddRectFilled(ImVec2(x + w - px(7), ty), ImVec2(x + w - px(3), ty + thumb),
                                 fade(C.thumb, std::min(1.0f, s.bar * 1.6f)), px(2));
            }
        }
        ImGui::EndChild();
        ended = true;
    }

    Scroll::~Scroll() {
        if (!ended) end(h);
    }

    void scrollTo(const char* id, float offset) {
        ScrollState& s = scrolls[ImGui::GetID(id)];
        s.target = offset;
    }

    void toast(std::string text, Toast kind) {
        toasts.push_back({std::move(text), kind, time()});
        if (toasts.size() > 4) toasts.erase(toasts.begin());
    }

    void drawOverlays(float right, float bottom) {
        ImDrawList* d = ImGui::GetForegroundDrawList();
        float saved = opacity;
        opacity = 1.0f;
        float y = bottom;
        double now = time();
        std::erase_if(toasts, [&](const ToastItem& t) { return now - t.born > (t.kind == Toast::Failed ? 7.0 : 4.0); });
        for (int i = (int) toasts.size() - 1; i >= 0; i--) {
            ToastItem& t = toasts[(size_t) i];
            float life = (float) (now - t.born);
            float total = t.kind == Toast::Failed ? 7.0f : 4.0f;
            float in = easeOut(std::min(1.0f, life * 4.0f));
            float out = std::clamp((total - life) * 3.0f, 0.0f, 1.0f);
            float maxW = px(360);
            float th = textWrapped(0, 0, maxW - px(52), t.text, 0, 13, false);
            float h = th + px(22);
            ImVec2 size(std::min(maxW, std::max(px(200), measure(t.text, 13).x + px(56))), h);
            float targetY = y - h - px(16);
            t.y = t.y < 0 ? targetY + px(20) : t.y + (targetY - t.y) * (1.0f - std::exp(-16.0f * frameDt));
            float x = right - size.x - px(16) + (1.0f - in) * px(24);
            float a = in * out;
            softShadow(d, x, t.y, size.x, h, px(12), px(14), fade(C.shadow, a));
            d->AddRectFilled(ImVec2(x, t.y), ImVec2(x + size.x, t.y + h), fade(C.dark ? C.raised : C.primary, a), px(12));
            ImU32 dot = t.kind == Toast::Done ? C.success : t.kind == Toast::Failed ? C.danger : C.accent;
            float iconY = t.y + px(11) + px(13) * 0.8f;
            char utf8[5] = {};
            int glyph = t.kind == Toast::Done ? Icon::CHECK_CIRCLE : t.kind == Toast::Failed ? Icon::ALERT : Icon::INFO;
            ImTextCharToUtf8(utf8, (unsigned) glyph);
            ImFontBaked* baked = iconFont->GetFontBaked(px(16));
            if (const ImFontGlyph* g = baked->FindGlyphNoFallback((ImWchar) glyph)) {
                d->AddText(iconFont, px(16), ImVec2(x + px(22) - (g->X0 + g->X1) / 2, iconY - (g->Y0 + g->Y1) / 2),
                           fade(dot, a), utf8);
            }
            ImU32 ink = C.dark ? C.text : C.onPrimary;
            float line = px(13) * 1.6f;
            float ty = t.y + px(11);
            size_t start = 0;
            ImFontBaked* tb = fonts[Regular]->GetFontBaked(px(13));
            float w = 0;
            for (size_t k = 0; k < t.text.size();) {
                size_t at = k;
                unsigned cp = decode(t.text, k);
                float adv = tb->GetCharAdvance((ImWchar) cp);
                if (w + adv > size.x - px(52) && at > start) {
                    d->AddText(fonts[Regular], px(13), ImVec2(x + px(38), ty + (line - px(13)) / 2), fade(ink, a),
                               t.text.data() + start, t.text.data() + at);
                    ty += line;
                    start = at;
                    w = 0;
                }
                w += adv;
            }
            d->AddText(fonts[Regular], px(13), ImVec2(x + px(38), ty + (line - px(13)) / 2), fade(ink, a),
                       t.text.data() + start, t.text.data() + t.text.size());
            y = t.y + px(4);
        }

        if (!tipWanted) tipText.clear();
        tipShown += ((tipText.empty() ? 0.0f : 1.0f) - tipShown) * (1.0f - std::exp(-22.0f * frameDt));
        if (tipShown < 0.01f) tipShown = 0;
        static std::string shown;
        if (!tipText.empty()) shown = tipText;
        if (tipShown > 0 && !shown.empty()) {
            ImVec2 m = ImGui::GetIO().MousePos;
            ImVec2 t = measure(shown, 12);
            float w = t.x + px(16), h = t.y + px(10);
            float x = std::min(m.x + px(12), ImGui::GetIO().DisplaySize.x - w - px(6));
            float ty = m.y + px(20);
            d->AddRectFilled(ImVec2(x, ty), ImVec2(x + w, ty + h), fade(C.dark ? C.raised : C.primary, tipShown), px(6));
            d->AddText(fonts[Regular], px(12), ImVec2(x + px(8), ty + px(5)), fade(C.dark ? C.text : C.onPrimary, tipShown),
                       shown.c_str());
        }
        opacity = saved;
    }

    void openMenu(const char* id) {
        ImGui::OpenPopup(id);
        motion[ImGui::GetID(id)] = 0.0f;
    }

    bool beginMenu(const char* id) {
        ImGuiID key = ImGui::GetID(id);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(5), px(5)));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(10));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(0.01f, easeOut(anim(key, 1.0f, 22.0f))));
        bool open = ImGui::BeginPopup(id, ImGuiWindowFlags_NoMove);
        if (!open) ImGui::PopStyleVar(3);
        return open;
    }

    bool menuItem(std::string_view label, int glyph, bool danger) {
        ImVec2 at = ImGui::GetCursorScreenPos();
        float w = std::max(px(190), measure(label, 13).x + px(52)), h = px(32);
        ImGui::PushID(label.data(), label.data() + label.size());
        Hit r = hit("item", at.x, at.y, w, h);
        ImGui::PopID();
        rect(at.x, at.y, w, h, fade(C.hoverStrong, r.hover), px(7));
        ImU32 ink = danger ? C.danger : C.text;
        if (glyph) icon(at.x + px(18), at.y + h / 2, glyph, 15, danger ? C.danger : C.muted);
        text(at.x + px(36), at.y + (h - measure(label, 13).y) / 2, label, ink, 13);
        if (r.clicked) ImGui::CloseCurrentPopup();
        return r.clicked;
    }

    void endMenu() {
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        ImDrawList* d = w->DrawList;
        // Popup outline drawn by hand to match the rounded cards elsewhere.
        d->AddRect(w->Pos, ImVec2(w->Pos.x + w->Size.x, w->Pos.y + w->Size.y), fade(C.outline), px(10));
        ImGui::EndPopup();
        ImGui::PopStyleVar(3);
    }

    std::string relativeTime(long long seconds) {
        bool future = seconds > 0;
        long long s = std::llabs(seconds);
        std::string amount;
        if (s < 60) return future ? "马上" : "刚刚";
        if (s < 3600) {
            amount = std::to_string(s / 60) + " 分钟";
        } else if (s < 86400) {
            amount = std::to_string(s / 3600) + " 小时";
        } else if (s < 86400 * 60) {
            amount = std::to_string(s / 86400) + " 天";
        } else {
            amount = std::to_string(s / (86400 * 30)) + " 个月";
        }
        return amount + (future ? "后" : "前");
    }
}
