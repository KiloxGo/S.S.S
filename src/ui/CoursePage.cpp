#include "core/Platform.h"
#include "ui/Screens.h"
#include "ui/Window.h"

#include "imgui.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <set>

using namespace ui;
using namespace sss;

namespace screens {

    namespace {
        struct Entry {
            std::string name;
            bool dir = false;
            int64_t size = 0;
            int64_t modified = 0;  // seconds since epoch
        };

        struct Listing {
            fs::path path;
            double readAt = -10;
            std::vector<Entry> entries;
        };

        struct CourseState {
            std::string dir;  // relative, generic
            std::string selected;
            Listing listing;
            int reviewFilter = 0;
        };
        std::map<std::string, CourseState> states;
        std::map<std::string, float> reviewHeights;

        int64_t seconds(fs::file_time_type t) {
            using namespace std::chrono;
            auto sys = time_point_cast<system_clock::duration>(t - fs::file_time_type::clock::now() + system_clock::now());
            return duration_cast<std::chrono::seconds>(sys.time_since_epoch()).count();
        }

        int rank(const std::string& name) {
            static const char* order[] = {"README.md", "CHANGES.md", "课件", "单元", "作业", "公告", "课程大纲.md",
                                          "页面", "录播", "评价", "往届", "笔记"};
            for (int i = 0; i < (int) std::size(order); i++) {
                if (name == order[i]) return i;
            }
            return 100;
        }

        // Reads a run of ASCII digits or Chinese numerals (一…十百) at i as a number.
        bool number(const std::string& s, size_t& i, long long& out) {
            static const char* digits[] = {"零", "一", "二", "三", "四", "五", "六", "七", "八", "九"};
            if (isdigit((unsigned char) s[i])) {
                size_t end = i;
                while (end < s.size() && isdigit((unsigned char) s[end])) end++;
                out = std::atoll(s.substr(i, end - i).c_str());
                i = end;
                return true;
            }
            long long total = 0, current = 0;
            size_t at = i;
            bool any = false;
            while (at + 3 <= s.size()) {
                std::string ch = s.substr(at, 3);
                int d = -1;
                for (int k = 0; k < 10; k++) {
                    if (ch == digits[k]) d = k;
                }
                if (d >= 0) {
                    current = d;
                } else if (ch == "十" || ch == "百") {
                    total += (current == 0 ? 1 : current) * (ch == "十" ? 10 : 100);
                    current = 0;
                } else {
                    break;
                }
                any = true;
                at += 3;
            }
            if (!any) return false;
            out = total + current;
            i = at;
            return true;
        }

        // Natural order: "第2章" before "第10章", "第二章" before "第十章".
        bool natural(const std::string& a, const std::string& b) {
            size_t i = 0, j = 0;
            while (i < a.size() && j < b.size()) {
                size_t si = i, sj = j;
                long long na = 0, nb = 0;
                if (number(a, i, na) && number(b, j, nb)) {
                    if (na != nb) return na < nb;
                    continue;
                }
                i = si;
                j = sj;
                if (a[i] != b[j]) return (unsigned char) a[i] < (unsigned char) b[j];
                i++;
                j++;
            }
            return a.size() - i < b.size() - j;
        }

        void refresh(Listing& l, const fs::path& path, bool root) {
            if (l.path == path && time() - l.readAt < 1.5) return;
            l.path = path;
            l.readAt = time();
            l.entries.clear();
            std::error_code ec;
            for (const fs::directory_entry& e : fs::directory_iterator(path, ec)) {
                std::string name = fromPath(e.path().filename());
                if (name.empty() || name[0] == '.' || name.ends_with(".part")) continue;
                Entry entry{name, e.is_directory(ec), 0, 0};
                if (!entry.dir) entry.size = (int64_t) e.file_size(ec);
                entry.modified = seconds(e.last_write_time(ec));
                l.entries.push_back(entry);
            }
            std::sort(l.entries.begin(), l.entries.end(), [root](const Entry& a, const Entry& b) {
                if (root && rank(a.name) != rank(b.name)) return rank(a.name) < rank(b.name);
                if (a.dir != b.dir) return a.dir;
                return natural(a.name, b.name);
            });
        }

        float pill(float x, float y, std::string_view label, ImU32 tone) {
            return badge(x, y, label, mix(C.surface, tone, C.dark ? 0.25f : 0.12f), C.dark ? mix(tone, C.text, 0.3f) : tone, 11);
        }

        long long now() {
            return isoSeconds(nowIso());
        }

        // ---------- 文件 ----------

        void files(Course& c, app::CourseView& v, float x, float y, float w, float h) {
            CourseState& st = states[c.id];
            fs::path root = service->dir(c);
            fs::path here = root / toPath(st.dir);
            if (!st.dir.empty() && !fs::is_directory(here)) {
                st.dir.clear();
                here = root;
            }
            refresh(st.listing, here, st.dir.empty());

            std::set<std::string> fresh;
            for (const Change& ch : v.changes) {
                if (ch.type != "removed" && now() - isoSeconds(ch.time) < 7 * 86400) fresh.insert(ch.path);
            }
            auto isFresh = [&](const std::string& rel, bool dir) {
                if (fresh.contains(rel)) return true;
                if (!dir) return false;
                for (const std::string& p : fresh) {
                    if (p.starts_with(rel + "/")) return true;
                }
                return false;
            };

            // Toolbar: up, breadcrumb, folder actions.
            float bx = x + px(GUTTER);
            bool canUp = !st.dir.empty();
            ImGui::BeginDisabled(!canUp);
            if (iconButton("up", Icon::UP, bx, y, px(30), "上一级") || (canUp && ImGui::IsKeyPressed(ImGuiKey_Backspace) &&
                                                                       !ImGui::GetIO().WantTextInput)) {
                size_t slash = st.dir.rfind('/');
                st.dir = slash == std::string::npos ? "" : st.dir.substr(0, slash);
                st.selected.clear();
            }
            ImGui::EndDisabled();
            float cx = bx + px(40);
            std::vector<std::string> parts = st.dir.empty() ? std::vector<std::string>{} : split(st.dir, '/');
            for (int i = -1; i < (int) parts.size(); i++) {
                std::string label = i < 0 ? c.code + " " + c.name : parts[(size_t) i];
                label = ellipsize(label, px(220), 13, Bold);
                float tw = measure(label, 13, Bold).x;
                ImGui::PushID(i);
                Hit r = hit("crumb", cx - px(6), y, tw + px(12), px(30));
                ImGui::PopID();
                bool last = i == (int) parts.size() - 1;
                rect(cx - px(6), y, tw + px(12), px(30), fade(C.hover, r.hover * (last ? 0 : 1)), px(7));
                text(cx, y + (px(30) - measure(label, 13, Bold).y) / 2, label, last ? C.text : mix(C.muted, C.text, r.hover),
                     13, Bold);
                if (r.clicked && !last) {
                    std::string d;
                    for (int k = 0; k <= i; k++) d += (d.empty() ? "" : "/") + parts[(size_t) k];
                    st.dir = d;
                    st.selected.clear();
                }
                cx += tw + px(6);
                if (!last) {
                    icon(cx + px(6), y + px(15), Icon::CHEVRON_RIGHT, 13, C.faint);
                    cx += px(18);
                }
            }
            float right = x + w - px(GUTTER);
            if (iconButton("copy-dir", Icon::COPY, right - px(30), y, px(30), "复制此目录路径")) copyPath(here);
            if (iconButton("reveal-dir", Icon::FOLDER_OPEN, right - px(66), y, px(30), "在文件管理器中打开")) openPath(here);

            float listY = y + px(42);
            float colTime = right - px(260), colSize = right - px(90);
            text(bx + px(12), listY, "名称", C.faint, 12);
            text(colTime, listY, "修改时间", C.faint, 12);
            text(colSize, listY, "大小", C.faint, 12);
            hline(bx, right, listY + px(24), C.outlineSoft);

            float rowH = px(40);
            Scroll scroll((c.id + "/files/" + st.dir).c_str(), x, listY + px(26), w, h - (listY + px(26) - y));
            ImVec2 o = scroll.origin();
            const std::vector<Entry>& entries = st.listing.entries;
            if (entries.empty()) {
                std::string msg = c.lastSync.empty() ? "这门课还没有同步。点右上角的“同步”开始建立知识库。" : "这个目录是空的";
                text(bx + px(12), o.y + px(24), msg, C.muted, 13);
            }
            std::string openMenuFor;
            for (size_t i = 0; i < entries.size(); i++) {
                const Entry& e = entries[i];
                float ry = o.y + i * rowH;
                if (!scroll.visible(i * rowH, rowH)) continue;
                std::string rel = st.dir.empty() ? e.name : st.dir + "/" + e.name;
                ImGui::PushID(e.name.c_str());
                Hit r = hit("row", bx, ry, right - bx, rowH);
                ImGui::PopID();
                bool sel = st.selected == e.name;
                float s = anim(ImGui::GetItemID() + 9, sel ? 1.0f : 0.0f, 20.0f);
                rect(bx, ry + px(2), right - bx, rowH - px(4), mix(fade(C.rowHover, r.hover), mix(C.rowHover, C.accentSoft, 0.7f), s), px(8));
                int glyph = fileIcon(toPath(e.name), e.dir);
                icon(bx + px(24), ry + rowH / 2, glyph, 16, e.dir ? C.accentText : C.muted);
                float nameMax = colTime - bx - px(70);
                bool isNew = isFresh(rel, e.dir);
                std::string shown = ellipsize(e.name, nameMax - (isNew ? px(40) : 0), 13.5f);
                text(bx + px(44), ry + (rowH - measure(shown, 13.5f).y) / 2, shown, C.text, 13.5f);
                if (isNew) {
                    float nx = bx + px(52) + measure(shown, 13.5f).x;
                    badge(nx, ry + (rowH - px(19)) / 2, "新", C.accent, C.onAccent, 11);
                }
                std::string when = relativeTime(e.modified - now());
                text(colTime, ry + (rowH - measure(when, 12.5f).y) / 2, when, C.muted, 12.5f);
                if (!e.dir) {
                    std::string size = formatBytes(e.size);
                    text(colSize, ry + (rowH - measure(size, 12.5f).y) / 2, size, C.muted, 12.5f);
                }
                if (r.clicked || r.rightClicked) st.selected = e.name;
                if (r.doubleClicked) {
                    if (e.dir) {
                        st.dir = rel;
                        st.selected.clear();
                    } else {
                        openPath(here / toPath(e.name));
                    }
                }
                if (r.rightClicked) openMenuFor = e.name;
            }
            if (!openMenuFor.empty()) openMenu("entry-menu");
            if (beginMenu("entry-menu")) {
                fs::path target = here / toPath(st.selected);
                bool dir = fs::is_directory(target);
                if (menuItem(dir ? "打开文件夹" : "打开", dir ? Icon::FOLDER_OPEN : Icon::EXTERNAL)) {
                    if (dir) {
                        st.dir = st.dir.empty() ? st.selected : st.dir + "/" + st.selected;
                    } else {
                        openPath(target);
                    }
                }
                if (menuItem("在文件管理器中显示", Icon::FOLDER)) revealPath(target);
                if (menuItem("复制路径", Icon::COPY)) copyPath(target);
                endMenu();
            }
            if (!st.selected.empty() && ImGui::IsKeyPressed(ImGuiKey_Enter) && !ImGui::GetIO().WantTextInput) {
                fs::path target = here / toPath(st.selected);
                if (fs::is_directory(target)) {
                    st.dir = st.dir.empty() ? st.selected : st.dir + "/" + st.selected;
                    st.selected.clear();
                } else {
                    openPath(target);
                }
            }
            scroll.end(entries.size() * rowH + px(24));
        }

        // ---------- 进度 ----------

        void stat(float x, float y, float w, int glyph, std::string_view value, std::string_view label,
                  std::string_view detail) {
            card(x, y, w, px(96), 12);
            icon(x + px(26), y + px(28), glyph, 16, C.muted);
            text(x + px(42), y + px(19), label, C.muted, 12.5f);
            text(x + px(18), y + px(44), value, C.text, 24, Bold);
            if (!detail.empty()) textFit(x + px(18) + measure(value, 24, Bold).x + px(8), y + px(56), w - px(60), detail, C.faint, 12);
        }

        void progress(Course& c, app::CourseView& v, float x, float y, float w, float h) {
            const json& p = v.progress;
            Scroll scroll((c.id + "/progress").c_str(), x, y, w, h);
            ImVec2 o = scroll.origin();
            float gx = o.x + px(GUTTER), cw = w - px(GUTTER) * 2;
            float cy = o.y + px(4);
            int total = 0, done = 0;
            for (const json& a : jat(p, "assignments")) {
                total++;
                done += jbool(a, "submitted") ? 1 : 0;
            }
            const json& rec = jat(p, "recordings");
            float gap = px(14);
            int cols = cw > px(720) ? 4 : 2;
            float sw = (cw - gap * (cols - 1)) / cols;
            std::string latest = jstr(rec, "latest");
            struct Tile {
                int glyph;
                std::string value, label, detail;
            } tiles[] = {
                    {Icon::FILES, std::to_string(jint(p, "files")), "课件", ""},
                    {Icon::LIST_CHECKS, std::to_string(done) + "/" + std::to_string(total), "已交作业", ""},
                    {Icon::CAPTIONS, std::to_string(jint(rec, "transcribed")), "录播讲稿",
                     jint(rec, "total") > 0 ? "共 " + std::to_string(jint(rec, "total")) + " 讲" : ""},
                    {Icon::MEGAPHONE, std::to_string(jint(p, "announcements")), "公告", ""},
            };
            for (int i = 0; i < 4; i++) {
                stat(gx + (i % cols) * (sw + gap), cy + (i / cols) * (px(96) + gap), sw, tiles[i].glyph, tiles[i].value,
                     tiles[i].label, tiles[i].detail);
            }
            cy += (4 / cols) * (px(96) + gap) + px(14);

            cy = section(gx, cy, "作业");
            std::vector<json> list(jat(p, "assignments").begin(), jat(p, "assignments").end());
            std::stable_sort(list.begin(), list.end(), [](const json& a, const json& b) {
                std::string da = jstr(a, "due"), db = jstr(b, "due");
                if (da.empty() != db.empty()) return db.empty();
                return da > db;
            });
            float rowH = px(52);
            float boxH = std::max<size_t>(1, list.size()) * rowH;
            card(gx, cy, cw, boxH, 12);
            if (list.empty()) text(gx + px(18), cy + px(17), "还没有作业，或者尚未同步", C.muted, 13);
            for (size_t i = 0; i < list.size(); i++) {
                const json& a = list[i];
                float ry = cy + i * rowH;
                ImGui::PushID((int) i);
                Hit r = hit("assignment", gx, ry, cw, rowH);
                ImGui::PopID();
                rect(gx + px(4), ry + px(4), cw - px(8), rowH - px(8), fade(C.rowHover, r.hover), px(8));
                if (i > 0) hline(gx + px(16), gx + cw - px(16), ry, C.outlineSoft);
                std::string due = jstr(a, "due");
                long long left = due.empty() ? 0 : isoSeconds(due) - now();
                bool submitted = jbool(a, "submitted");
                std::string state = submitted ? "已提交" : due.empty() ? "未提交" : left < 0 ? "已截止" : "待完成";
                ImU32 tone = submitted ? C.success : due.empty() ? C.faint : left < 0 ? C.danger : C.warning;
                float pw = pill(gx + px(16), ry + px(16), state, tone);
                textFit(gx + px(26) + pw, ry + px(9), cw - pw - px(200), jstr(a, "name"), C.text, 13.5f);
                std::string when = due.empty() ? "没有截止时间" : localStamp(due) + " · " + relativeTime(left);
                textFit(gx + px(26) + pw, ry + px(29), cw - pw - px(200), when, C.faint, 11.5f);
                std::string score = jstr(a, "score");
                if (!score.empty()) {
                    std::string full = score + (jnum(a, "points") > 0 ? " / " + jstr(a, "points") : "");
                    text(gx + cw - px(18) - measure(full, 13, Bold).x, ry + px(17), full, C.text2, 13, Bold);
                }
                if (r.clicked) openPath(service->dir(c) / toPath(jstr(a, "path")));
            }
            cy += boxH + px(28);

            cy = section(gx, cy, "单元");
            const json& modules = jat(p, "modules");
            boxH = std::max<size_t>(1, modules.size()) * px(44);
            card(gx, cy, cw, boxH, 12);
            if (modules.empty()) text(gx + px(18), cy + px(13), "Canvas 上没有单元，或者尚未同步", C.muted, 13);
            int index = 0;
            for (const json& m : modules) {
                float ry = cy + index * px(44);
                ImGui::PushID(index + 5000);
                Hit r = hit("module", gx, ry, cw, px(44));
                ImGui::PopID();
                rect(gx + px(4), ry + px(4), cw - px(8), px(36), fade(C.rowHover, r.hover), px(8));
                if (index > 0) hline(gx + px(16), gx + cw - px(16), ry, C.outlineSoft);
                char number[8];
                std::snprintf(number, sizeof(number), "%02d", index + 1);
                text(gx + px(18), ry + px(13), number, C.faint, 12.5f, Bold);
                textFit(gx + px(50), ry + px(12), cw - px(170), jstr(m, "name"), C.text, 13.5f);
                std::string n = std::to_string(jint(m, "items")) + " 项";
                text(gx + cw - px(40) - measure(n, 12.5f).x, ry + px(13), n, C.muted, 12.5f);
                icon(gx + cw - px(22), ry + px(22), Icon::CHEVRON_RIGHT, 14, C.faint);
                if (r.clicked) {
                    std::string path = jstr(m, "path");
                    while (path.ends_with("/")) path.pop_back();
                    states[c.id].dir = path;
                    nav.tab = 0;
                }
                index++;
            }
            cy += boxH + px(28);
            scroll.end(cy - o.y);
        }

        // ---------- 评价 ----------

        void reviews(Course& c, app::CourseView& v, float x, float y, float w, float h) {
            CourseState& st = states[c.id];
            float gx = x + px(GUTTER), cw = std::min(w - px(GUTTER) * 2, px(900));
            if (!v.reviews.is_array() || v.reviews.empty()) {
                std::string msg = service->credentials.reviewsCookies.empty()
                                          ? "在“账号”里登录选课社区后同步，就能在这里看到往届评价。"
                                          : "选课社区里还没有这门课的评价，或者尚未同步。";
                text(gx, y + px(10), msg, C.muted, 13);
                return;
            }
            st.reviewFilter = segmented("filter", {"全部老师", "本班老师"}, st.reviewFilter, gx, y);
            Scroll scroll((c.id + "/reviews").c_str(), x, y + px(46), w, h - px(46));
            ImVec2 o = scroll.origin();
            float cy = o.y + px(4);
            gx = o.x + px(GUTTER);
            for (const json& group : v.reviews) {
                bool own = jbool(group, "own");
                if (st.reviewFilter == 1 && !own) continue;
                std::string teacher = jstr(group, "teacher", "教师未标注");
                text(gx, cy + px(4), teacher, C.text, 16, Bold);
                float tx = gx + measure(teacher, 16, Bold).x + px(10);
                if (own) tx += pill(tx, cy + px(5), "本班老师", C.accent) + px(8);
                char avg[64];
                std::snprintf(avg, sizeof(avg), "推荐指数 %.1f · %lld 条评价", jnum(group, "avg"),
                              (long long) jint(group, "count"));
                text(tx, cy + px(7), avg, C.muted, 12.5f);
                cy += px(40);
                for (const json& r : jat(group, "reviews")) {
                    std::string comment = trim(jstr(r, "comment"));
                    std::string key = std::to_string(jint(r, "id")) + "@" + std::to_string((int) cw);
                    auto it = reviewHeights.find(key);
                    float th = it != reviewHeights.end() ? it->second
                                                         : (reviewHeights[key] = textWrapped(0, 0, cw - px(44), comment, 0, 13.5f, false));
                    float ch = th + px(78);
                    if (cy + ch >= o.y + scroll.offset - px(40) && cy <= o.y + scroll.offset + scroll.h + px(40)) {
                        card(gx, cy, cw, ch, 12);
                        std::string stars;
                        for (int i = 1; i <= 5; i++) stars += i <= jint(r, "rating") ? "★" : "☆";
                        text(gx + px(22), cy + px(16), stars, C.warning, 14);
                        float sx = gx + px(30) + measure(stars, 14).x;
                        text(sx, cy + px(17), jstr(r, "semester"), C.muted, 12.5f);
                        sx += measure(jstr(r, "semester"), 12.5f).x + px(10);
                        if (!jstr(r, "score").empty()) pill(sx, cy + px(14), "成绩 " + jstr(r, "score"), C.success);
                        textWrapped(gx + px(22), cy + px(44), cw - px(44), comment, C.text2, 13.5f);
                        icon(gx + px(29), cy + ch - px(20), Icon::THUMBS_UP, 13, C.faint);
                        text(gx + px(42), cy + ch - px(28), std::to_string(jint(r, "approves")), C.faint, 12);
                        std::string date = localDate(jstr(r, "created"));
                        text(gx + cw - px(22) - measure(date, 12).x, cy + ch - px(28), date, C.faint, 12);
                    }
                    cy += ch + px(12);
                }
                cy += px(18);
            }
            scroll.end(cy - o.y + px(20));
        }

        // ---------- 更新记录 ----------

        void history(Course& c, app::CourseView& v, float x, float y, float w, float h) {
            Scroll scroll((c.id + "/history").c_str(), x, y, w, h);
            ImVec2 o = scroll.origin();
            float gx = o.x + px(GUTTER), cw = w - px(GUTTER) * 2;
            float cy = o.y + px(4);
            if (!v.pending.empty()) {
                cy = section(gx, cy, "平台上的新内容（尚未同步）");
                for (size_t i = 0; i < v.pending.size() && i < 60; i++) {
                    const Change& ch = v.pending[i];
                    float pw = pill(gx, cy + px(9), ch.type == "new" ? "新增" : ch.type == "updated" ? "更新" : "移除", C.accent);
                    textFit(gx + pw + px(10), cy + px(9), cw - pw - px(140), ch.title, C.text, 13);
                    text(gx + cw - measure(sourceLabel(ch.source), 12).x, cy + px(10), sourceLabel(ch.source), C.faint, 12);
                    cy += px(36);
                }
                cy += px(24);
            }
            if (v.changes.empty()) text(gx, cy + px(8), "还没有更新记录。每次同步带来的新内容都会记在这里。", C.muted, 13);
            std::string day;
            int index = 0;
            for (const Change& ch : v.changes) {
                std::string d = localDate(ch.time);
                if (d != day) {
                    day = d;
                    cy += index > 0 ? px(14) : 0;
                    text(gx, cy + px(6), d, C.faint, 12, Bold);
                    cy += px(30);
                }
                ImGui::PushID(index++);
                Hit r = hit("change", gx - px(8), cy, cw + px(16), px(44));
                ImGui::PopID();
                rect(gx - px(8), cy + px(2), cw + px(16), px(40), fade(C.rowHover, r.hover), px(8));
                ImU32 tone = ch.type == "new" ? C.success : ch.type == "updated" ? C.accent : C.faint;
                float pw = pill(gx, cy + px(12), ch.type == "new" ? "新增" : ch.type == "updated" ? "更新" : "移除", tone);
                textFit(gx + pw + px(10), cy + px(5), cw - pw - px(160), ch.title, C.text, 13);
                textFit(gx + pw + px(10), cy + px(24), cw - pw - px(160), ch.path, C.faint, 11.5f);
                std::string src = sourceLabel(ch.source);
                text(gx + cw - measure(src, 12).x, cy + px(13), src, C.muted, 12);
                fs::path target = service->dir(c) / toPath(ch.path);
                if (r.clicked && ch.type != "removed") openPath(target);
                if (r.rightClicked) revealPath(target);
                cy += px(44);
            }
            scroll.end(cy - o.y + px(24));
        }
    }

    void course(Course& c, float x, float y, float w, float h) {
        app::CourseView& v = service->view(c);
        std::string who;
        for (const std::string& t : c.teachers()) who += (who.empty() ? "" : "、") + t;
        header(x, y, c.code + " " + c.name, c.term + (who.empty() ? "" : " · " + who));

        bool busy = service->activity().busy;
        float right = topRight();
        float sw = buttonWidth("同步", Icon::CLOUD_DOWN);
        if (button("sync", "同步", right - sw, y + px(8), Style::Primary, Icon::CLOUD_DOWN, 0, !busy)) {
            service->update({c.id}, true);
        }
        float cw = buttonWidth("检查更新", Icon::REFRESH);
        if (button("check", "检查更新", right - sw - cw - px(8), y + px(8), Style::Secondary, Icon::REFRESH, 0, !busy)) {
            service->update({c.id}, false);
        }
        float mx = right - sw - cw - px(52);
        if (iconButton("more", Icon::MORE, mx, y + px(9), px(30), "更多")) openMenu("course-menu");
        claimTop(mx);
        if (beginMenu("course-menu")) {
            fs::path dir = service->dir(c);
            if (menuItem("在文件管理器中打开", Icon::FOLDER_OPEN)) {
                std::error_code ec;
                fs::create_directories(dir, ec);
                openPath(dir);
            }
            if (menuItem("复制课程目录路径", Icon::COPY)) copyPath(dir);
            if (menuItem("打开 Canvas 课程页", Icon::EXTERNAL) && !c.canvas.empty()) {
                platform::openUrl("https://oc.sjtu.edu.cn/courses/" + std::to_string(c.canvas.front().id));
            }
            if (menuItem("停止跟踪（保留文件）", Icon::FOLDER_MINUS, true)) {
                service->library.remove(c.id);
                service->library.save();
                toast("已停止跟踪，本地文件仍然保留", Toast::Done);
                go(Page::Home);
                endMenu();
                return;
            }
            endMenu();
        }

        float by = y + px(TOP) + px(6);
        int tab = segmented("tabs", {"文件", "进度", "评价", "更新记录"}, nav.tab, x + px(GUTTER), by);
        nav.tab = tab;
        if (!v.pending.empty()) {
            std::string label = "平台上有 " + std::to_string(v.pending.size()) + " 项新内容";
            float bw = buttonWidth("立即同步");
            float lw = measure(label, 12.5f).x;
            float rx = x + w - px(GUTTER) - bw;
            text(rx - lw - px(12), by + px(8), label, C.accentText, 12.5f);
            if (button("sync-now", "立即同步", rx, by, Style::Accent, 0, 0, !busy)) service->update({c.id}, true);
        }

        float bodyY = by + px(48);
        float bodyH = y + h - bodyY;
        float t = animFrom("tab-" + std::to_string(tab), 1.0f, 0.0f, 16.0f);
        for (int other = 0; other < 4; other++) {
            if (other != tab) anim("tab-" + std::to_string(other), 0.0f, 100.0f);
        }
        float saved = opacity;
        opacity *= t;
        float slide = std::round(px(6) * (1.0f - easeOut(t)));
        ImGui::PushID(tab);
        switch (tab) {
            case 0: files(c, v, x, bodyY + slide, w, bodyH); break;
            case 1: progress(c, v, x, bodyY + slide, w, bodyH); break;
            case 2: reviews(c, v, x, bodyY + slide, w, bodyH); break;
            default: history(c, v, x, bodyY + slide, w, bodyH); break;
        }
        ImGui::PopID();
        opacity = saved;
    }
}
