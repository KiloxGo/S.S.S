#include "core/Canvas.h"
#include "core/Community.h"
#include "core/Platform.h"
#include "ui/Screens.h"
#include "ui/Window.h"

#include "imgui.h"

#include <algorithm>
#include <map>
#include <set>

using namespace ui;
using namespace sss;

namespace screens {

    namespace {
        long long secondsUntil(const std::string& iso) {
            return isoSeconds(iso) - isoSeconds(nowIso());
        }

        bool checkbox(const char* id, bool on, float x, float y, bool enabled = true) {
            float s = px(18);
            Hit r = hit(id, x, y, s, s, enabled);
            float v = anim(ImGui::GetItemID() + 5, on ? 1.0f : 0.0f, 22.0f);
            rect(x, y, s, s, mix(C.surface, enabled ? C.accent : C.faint, v), px(5));
            if (v < 0.99f) stroke(x, y, s, s, mix(C.outline, C.muted, r.hover), px(5));
            if (v > 0.01f) icon(x + s / 2, y + s / 2, Icon::CHECK, 13 * (0.6f + 0.4f * v), fade(C.onAccent, v));
            return r.clicked;
        }

        float pill(float x, float y, std::string_view label, ImU32 tone) {
            return badge(x, y, label, mix(C.surface, tone, C.dark ? 0.25f : 0.12f), C.dark ? mix(tone, C.text, 0.3f) : tone, 11);
        }

        const char* changeLabel(const std::string& type) {
            return type == "new" ? "新增" : type == "updated" ? "更新" : "移除";
        }

        ImU32 changeTone(const std::string& type) {
            return type == "new" ? C.success : type == "updated" ? C.accent : C.faint;
        }

        // Course card on the overview.
        void courseCard(Course& c, float x, float y, float w, float h) {
            ImGui::PushID(c.id.c_str());
            Hit r = hit("card", x, y, w, h);
            ImGui::PopID();
            float lift = r.hover * px(2);
            y -= lift;
            if (!C.dark) shadow(x, y, w, h, px(14), px(10 + 8 * r.hover), hex("#0000000E"));
            rect(x, y, w, h, C.surface, px(14));
            stroke(x, y, w, h, mix(C.outline, C.muted, r.hover * 0.35f), px(14));
            app::CourseView& v = service->view(c);
            float bx = x + px(18);
            badge(bx, y + px(16), c.code, C.accentSoft, C.accentText, 11.5f);
            if (!v.pending.empty()) {
                std::string n = std::to_string(v.pending.size()) + " 项新内容";
                float bw = measure(n, 11, Bold).x + px(12);
                badge(x + w - px(18) - bw, y + px(16), n, C.accent, C.onAccent, 11);
            } else {
                std::string when = c.lastSync.empty() ? "尚未同步" : relativeTime(secondsUntil(c.lastSync)) + "同步";
                text(x + w - px(18) - measure(when, 11.5f).x, y + px(19), when, C.faint, 11.5f);
            }
            textFit(bx, y + px(48), w - px(36), c.name, C.text, 15.5f, Bold);
            std::string who;
            for (const std::string& t : c.teachers()) who += (who.empty() ? "" : "、") + t;
            textFit(bx, y + px(74), w - px(36), who.empty() ? c.term : c.term + " · " + who, C.muted, 12);
            const json& p = v.progress;
            int total = 0, done = 0;
            for (const json& a : jat(p, "assignments")) {
                total++;
                done += jbool(a, "submitted") ? 1 : 0;
            }
            const json& rec = jat(p, "recordings");
            struct Stat {
                int glyph;
                std::string label;
            } stats[] = {{Icon::FILE_TEXT, std::to_string(jint(p, "files")) + " 课件"},
                         {Icon::LIST_CHECKS, std::to_string(done) + "/" + std::to_string(total) + " 作业"},
                         {Icon::CAPTIONS, std::to_string(jint(rec, "transcribed")) + " 录播"}};
            float sx = bx;
            for (const Stat& s : stats) {
                icon(sx + px(7), y + h - px(24), s.glyph, 14, C.faint);
                text(sx + px(19), y + h - px(24) - measure(s.label, 12).y / 2, s.label, C.text2, 12);
                sx += measure(s.label, 12).x + px(36);
            }
            if (r.hovered) cursorHand();
            if (r.clicked) go(Page::Course, c.id);
        }

        void emptyCard(float x, float y, float w, int glyph, std::string_view title, std::string_view body,
                       std::string_view action, auto onAction) {
            float h = px(150);
            card(x, y, w, h, 14);
            rect(x + px(24), y + px(24), px(40), px(40), C.accentSoft, px(10));
            icon(x + px(44), y + px(44), glyph, 20, C.accentText);
            text(x + px(80), y + px(26), title, C.text, 16, Bold);
            textWrapped(x + px(80), y + px(52), w - px(110), body, C.muted, 13);
            if (button("empty-action", action, x + px(80), y + h - px(50), Style::Primary)) onAction();
        }
    }

    void home(float x, float y, float w, float h) {
        std::string sub = std::to_string(service->library.courses.size()) + " 门课程";
        header(x, y, "总览", sub);
        float right = topRight();
        bool busy = service->activity().busy;
        if (!service->library.courses.empty()) {
            float bw = buttonWidth("同步全部", Icon::CLOUD_DOWN);
            if (button("sync-all", "同步全部", right - bw, y + px(8), Style::Primary, Icon::CLOUD_DOWN, 0, !busy)) {
                service->update({}, true);
            }
            float cw = buttonWidth("检查更新", Icon::REFRESH);
            if (button("check-all", "检查更新", right - bw - px(8) - cw, y + px(8), Style::Secondary, Icon::REFRESH, 0,
                       !busy)) {
                service->update({}, false);
            }
            claimTop(right - bw - cw - px(8));
        }

        Scroll scroll("home", x, y + px(TOP), w, h - px(TOP));
        ImVec2 o = scroll.origin();
        float gx = o.x + px(GUTTER), cw = w - px(GUTTER) * 2;
        float cy = px(8);
        if (!hasCanvas()) {
            emptyCard(gx, o.y + cy, std::min(cw, px(720)), Icon::CAP, "连接 Canvas，开始建立课程知识库",
                      "SSS 会把 Canvas 上的课件、单元、作业、公告和录播字幕整理成一个本地文件夹，并持续跟进课程进度。先在“账号”里填入 Canvas 访问令牌。",
                      "去填写令牌", [] { go(Page::Accounts); });
            cy += px(174);
        } else if (service->library.courses.empty()) {
            emptyCard(gx, o.y + cy, std::min(cw, px(720)), Icon::LIBRARY, "选择要跟踪的课程",
                      "从 Canvas 的课程列表里挑出这学期的课。添加后会立即同步，之后每次同步只下载新增或更新的内容。",
                      "添加课程", [] { openAddCourses(); });
            cy += px(174);
        }

        std::vector<Course*> courses;
        for (Course& c : service->library.courses) courses.push_back(&c);
        std::stable_sort(courses.begin(), courses.end(), [](Course* a, Course* b) { return a->term > b->term; });
        if (!courses.empty()) {
            cy = section(gx, o.y + cy, "课程") - o.y;
            float gap = px(16);
            int columns = std::max(1, (int) ((cw + gap) / (px(290) + gap)));
            float cardW = (cw - gap * (columns - 1)) / columns, cardH = px(136);
            for (size_t i = 0; i < courses.size(); i++) {
                int col = (int) i % columns, row = (int) i / columns;
                courseCard(*courses[i], gx + col * (cardW + gap), o.y + cy + row * (cardH + gap), cardW, cardH);
            }
            cy += ((courses.size() + columns - 1) / columns) * (cardH + gap) + px(12);
        }

        struct Due {
            Course* course;
            json a;
        };
        std::vector<Due> due;
        struct Recent {
            Course* course;
            Change c;
        };
        std::vector<Recent> recent;
        for (Course* c : courses) {
            app::CourseView& v = service->view(*c);
            for (const json& a : jat(v.progress, "assignments")) {
                long long left = secondsUntil(jstr(a, "due"));
                if (!jbool(a, "submitted") && left > 0 && left < 86400LL * 30) due.push_back({c, a});
            }
            for (size_t i = 0; i < v.changes.size() && i < 12; i++) recent.push_back({c, v.changes[i]});
        }
        std::sort(due.begin(), due.end(), [](const Due& a, const Due& b) { return jstr(a.a, "due") < jstr(b.a, "due"); });
        std::stable_sort(recent.begin(), recent.end(), [](const Recent& a, const Recent& b) { return a.c.time > b.c.time; });
        if (recent.size() > 14) recent.resize(14);

        bool wide = cw > px(860);
        float colW = wide ? (cw - px(20)) / 2 : cw;
        float startY = cy;
        float leftH = 0, rightH = 0;
        if (!courses.empty()) {
            float ly = section(gx, o.y + cy, "即将截止") - o.y;
            float rowH = px(48);
            float boxH = std::max<float>(1, (float) due.size()) * rowH;
            card(gx, o.y + ly, colW, boxH, 12);
            if (due.empty()) {
                text(gx + px(18), o.y + ly + (rowH - measure("x", 13).y) / 2, "30 天内没有未提交的作业", C.muted, 13);
            }
            for (size_t i = 0; i < due.size(); i++) {
                float ry = o.y + ly + i * rowH;
                ImGui::PushID((int) i);
                Hit r = hit("due", gx, ry, colW, rowH);
                ImGui::PopID();
                rect(gx + px(4), ry + px(4), colW - px(8), rowH - px(8), fade(C.rowHover, r.hover), px(8));
                if (i > 0) hline(gx + px(16), gx + colW - px(16), ry, C.outlineSoft);
                long long left = secondsUntil(jstr(due[i].a, "due"));
                ImU32 tone = left < 86400 ? C.danger : left < 86400 * 3 ? C.warning : C.muted;
                float bw = badge(gx + px(16), ry + px(14), due[i].course->code, C.sunken, C.text2, 11);
                textFit(gx + px(24) + bw, ry + px(14), colW - bw - px(150), jstr(due[i].a, "name"), C.text, 13);
                std::string when = relativeTime(left);
                text(gx + colW - px(18) - measure(when, 12.5f, Bold).x, ry + px(15), when, tone, 12.5f, Bold);
                if (r.clicked) openPath(service->dir(*due[i].course) / toPath(jstr(due[i].a, "path")));
            }
            leftH = ly + boxH - startY;

            float rx = wide ? gx + colW + px(20) : gx;
            float ry0 = wide ? startY : startY + leftH + px(24);
            float rtop = section(rx, o.y + ry0, "最近更新") - o.y;
            float recentH = std::max<float>(1, (float) recent.size()) * rowH;
            card(rx, o.y + rtop, colW, recentH, 12);
            if (recent.empty()) text(rx + px(18), o.y + rtop + px(15), "同步后，新课件、新作业和新录播会出现在这里", C.muted, 13);
            for (size_t i = 0; i < recent.size(); i++) {
                float ry = o.y + rtop + i * rowH;
                ImGui::PushID((int) i + 1000);
                Hit r = hit("recent", rx, ry, colW, rowH);
                ImGui::PopID();
                rect(rx + px(4), ry + px(4), colW - px(8), rowH - px(8), fade(C.rowHover, r.hover), px(8));
                if (i > 0) hline(rx + px(16), rx + colW - px(16), ry, C.outlineSoft);
                const Change& c = recent[i].c;
                float bw = pill(rx + px(16), ry + px(14), changeLabel(c.type), changeTone(c.type));
                std::string when = relativeTime(secondsUntil(c.time));
                float ww = measure(when, 12).x;
                textFit(rx + px(24) + bw, ry + px(8), colW - bw - ww - px(60), c.title, C.text, 13);
                textFit(rx + px(24) + bw, ry + px(27), colW - bw - ww - px(60),
                        recent[i].course->code + " · " + sourceLabel(c.source), C.faint, 11.5f);
                text(rx + colW - px(18) - ww, ry + px(16), when, C.faint, 12);
                if (r.clicked) openPath(service->dir(*recent[i].course) / toPath(c.path));
            }
            rightH = rtop + recentH - (wide ? startY : ry0);
            cy = wide ? startY + std::max(leftH, rightH) : ry0 + rightH;
        }
        scroll.end(cy + px(40));
    }

    // ---------- 账号 ----------

    namespace {
        enum class State { Idle, Working, Ok, Failed };
        struct Account {
            State state = State::Idle;
            std::string message;
        };
        Account canvasState, reviewsState, shareState;
        std::string canvasToken, shareToken, reviewsAccount, reviewsPassword;
        bool accountsLoaded = false;

        void status(float x, float y, const Account& a, bool configured) {
            std::string label;
            ImU32 tone;
            switch (a.state) {
                case State::Working: label = "验证中"; tone = C.accent; break;
                case State::Ok: label = a.message.empty() ? "已连接" : a.message; tone = C.success; break;
                case State::Failed: label = "失败"; tone = C.danger; break;
                default:
                    label = configured ? "已保存" : "未设置";
                    tone = configured ? C.success : C.faint;
            }
            float w = measure(label, 11, Bold).x + px(12);
            pill(x - w, y, label, tone);
        }

        float accountCard(const char* id, float x, float y, float w, int glyph, std::string_view title,
                          std::string_view help, const Account& state, bool configured, auto body) {
            ImGui::PushID(id);
            float helpH = textWrapped(0, 0, w - px(48), help, 0, 12.5f, false);
            float bodyH = body(0.0f, 0.0f, false);
            float h = px(78) + helpH + bodyH + px(20);
            card(x, y, w, h, 14);
            rect(x + px(20), y + px(20), px(34), px(34), C.sunken, px(9));
            icon(x + px(37), y + px(37), glyph, 17, C.text2);
            text(x + px(66), y + px(27), title, C.text, 15, Bold);
            status(x + w - px(20), y + px(26), state, configured);
            textWrapped(x + px(24), y + px(66), w - px(48), help, C.muted, 12.5f);
            if (state.state == State::Failed) {
                textFit(x + px(24), y + px(66) + helpH, w - px(48), state.message, C.danger, 12.5f);
            }
            body(x + px(24), y + px(78) + helpH, true);
            ImGui::PopID();
            return h;
        }

        template <class Fn>
        void verify(Account& state, Fn work) {
            state = {State::Working, ""};
            service->background([&state, work] {
                Result<std::string> result = work();
                service->post([&state, result] {
                    state = result ? Account{State::Ok, *result} : Account{State::Failed, result.error().message};
                });
            });
        }
    }

    void accounts(float x, float y, float w, float h) {
        header(x, y, "账号", "凭据只保存在这台电脑上，并且加密存放");
        Credentials& cred = service->credentials;
        if (!accountsLoaded) {
            accountsLoaded = true;
            canvasToken = cred.canvasToken;
            shareToken = cred.shareToken;
            reviewsAccount = cred.reviewsAccount;
            reviewsPassword = cred.reviewsPassword;
        }
        Scroll scroll("accounts", x, y + px(TOP), w, h - px(TOP));
        ImVec2 o = scroll.origin();
        float cx = o.x + px(GUTTER), cw = std::min(w - px(GUTTER) * 2, px(760));
        float cy = o.y + px(8);
        float fieldW = cw - px(48);

        cy += accountCard("canvas", cx, cy, cw, Icon::CAP, "Canvas · oc.sjtu.edu.cn",
                          "课件、单元、作业、公告和录播字幕都来自 Canvas。在 Canvas 的“账户 → 设置 → 新建访问许可证”生成令牌后粘贴到这里；令牌长期有效，不需要反复登录。",
                          canvasState, !cred.canvasToken.empty(), [&](float bx, float by, bool draw) {
                              if (!draw) return px(84);
                              textField("token", canvasToken, bx, by, fieldW, "Canvas 访问令牌", true);
                              if (button("save", "保存并验证", bx, by + px(46), Style::Primary, 0, 0,
                                         canvasState.state != State::Working)) {
                                  cred.canvasToken = trim(canvasToken);
                                  service->saveCredentials();
                                  std::string token = cred.canvasToken;
                                  verify(canvasState, [token]() -> Result<std::string> {
                                      Canvas api(token);
                                      SSS_TRY(json me, api.self());
                                      return "已连接 · " + jstr(me, "name");
                                  });
                              }
                              if (button("open", "生成令牌", bx + buttonWidth("保存并验证") + px(8), by + px(46),
                                         Style::Ghost, Icon::EXTERNAL)) {
                                  platform::openUrl("https://oc.sjtu.edu.cn/profile/settings");
                              }
                              return px(84);
                          }) +
              px(16);

        cy += accountCard("reviews", cx, cy, cw, Icon::MESSAGE, "选课社区 · course.sjtu.plus",
                          "账号是 jAccount 用户名，密码是选课社区自己的密码（不是 jAccount 密码）；还没设置过的话，先在网站登录页点“忘记或未设密码”用 SJTU 邮箱设置。SSS 会保存登录状态，过期时自动重新登录。",
                          reviewsState, !cred.reviewsCookies.empty(), [&](float bx, float by, bool draw) {
                              if (!draw) return px(130);
                              float half = (fieldW - px(10)) / 2;
                              textField("account", reviewsAccount, bx, by, half, "jAccount 用户名");
                              textField("password", reviewsPassword, bx + half + px(10), by, half, "选课社区密码", true);
                              if (button("login", "登录", bx, by + px(46), Style::Primary, 0, 0,
                                         reviewsState.state != State::Working)) {
                                  cred.reviewsAccount = trim(reviewsAccount);
                                  cred.reviewsPassword = reviewsPassword;
                                  service->saveCredentials();
                                  std::string a = cred.reviewsAccount, p = cred.reviewsPassword;
                                  verify(reviewsState, [a, p]() -> Result<std::string> {
                                      Reviews api;
                                      SSS_TRY(Ok done, api.login(a, p));
                                      (void) done;
                                      std::vector<std::string> cookies = api.http.cookies();
                                      service->post([cookies] {
                                          service->credentials.reviewsCookies = cookies;
                                          service->saveCredentials();
                                      });
                                      return std::string("已登录");
                                  });
                              }
                              if (button("site", "打开选课社区", bx + buttonWidth("登录") + px(8), by + px(46),
                                         Style::Ghost, Icon::EXTERNAL)) {
                                  platform::openUrl("https://course.sjtu.plus");
                              }
                              text(bx, by + px(96), "密码同样加密保存，只用于登录状态过期时自动重新登录。", C.faint, 12);
                              return px(130);
                          }) +
              px(16);

        cy += accountCard("share", cx, cy, cw, Icon::BOOK, "传承交大 · share.dyweb.sjtu.cn",
                          "只下载 0 积分的往届资料。登录网站后按 F12 打开控制台，输入 localStorage.token 回车，把引号里的内容粘贴到这里。需要在“设置”里打开传承交大同步。",
                          shareState, !cred.shareToken.empty(), [&](float bx, float by, bool draw) {
                              if (!draw) return px(84);
                              textField("token", shareToken, bx, by, fieldW, "传承交大 token", true);
                              if (button("save", "保存并验证", bx, by + px(46), Style::Primary, 0, 0,
                                         shareState.state != State::Working)) {
                                  std::string t = trim(shareToken);
                                  if (t.size() > 1 && t.front() == '"' && t.back() == '"') t = t.substr(1, t.size() - 2);
                                  cred.shareToken = shareToken = t;
                                  service->saveCredentials();
                                  verify(shareState, [t]() -> Result<std::string> {
                                      Share api(t);
                                      SSS_TRY(json found, api.search("MATH"));
                                      (void) found;
                                      return std::string("已连接");
                                  });
                              }
                              if (button("site", "打开传承交大", bx + buttonWidth("保存并验证") + px(8), by + px(46),
                                         Style::Ghost, Icon::EXTERNAL)) {
                                  platform::openUrl("https://share.dyweb.sjtu.cn");
                              }
                              return px(84);
                          }) +
              px(16);
        scroll.end(cy - o.y + px(24));
    }

    // ---------- 设置 ----------

    namespace {
        float row(float x, float y, float w, std::string_view title, std::string_view detail) {
            text(x, y, title, C.text, 13.5f, Bold);
            if (!detail.empty()) textFit(x, y + px(22), w, detail, C.muted, 12.5f);
            return px(detail.empty() ? 40 : 58);
        }

        bool installSkill(fs::path& installedTo) {
            fs::path source = platform::executableDir() / "skill" / "sss-course";
            if (!fs::exists(source / "SKILL.md")) return false;
            installedTo = platform::homeDir() / ".claude" / "skills" / "sss-course";
            std::error_code ec;
            fs::create_directories(installedTo, ec);
            fs::copy(source, installedTo, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
            return !ec;
        }
    }

    void settings(float x, float y, float w, float h) {
        header(x, y, "设置", "");
        Settings& s = service->settings;
        Scroll scroll("settings", x, y + px(TOP), w, h - px(TOP));
        ImVec2 o = scroll.origin();
        float cx = o.x + px(GUTTER), cw = std::min(w - px(GUTTER) * 2, px(760));
        float cy = o.y + px(8);
        float pad = px(22);

        // Knowledge base location
        cy = section(cx, cy, "知识库位置");
        float boxH = px(132);
        card(cx, cy, cw, boxH, 14);
        std::string root = fromPath(fs::path(s.dataRoot).make_preferred());
        rect(cx + pad, cy + pad, cw - pad * 2, px(36), C.sunken, px(8));
        icon(cx + pad + px(18), cy + pad + px(18), Icon::HARD_DRIVE, 15, C.muted);
        textFit(cx + pad + px(36), cy + pad + px(9), cw - pad * 2 - px(48), root, C.text, 13);
        float by = cy + pad + px(50);
        if (button("change-root", "更改位置…", cx + pad, by, Style::Secondary, Icon::FOLDER_OPEN)) {
            window->pickFolder(root, [](std::string picked) {
                if (picked.empty()) return;
                service->setDataRoot(toPath(picked));
                toast("知识库位置已更改；已有文件不会被移动", Toast::Done);
            });
        }
        float bx = cx + pad + buttonWidth("更改位置…", Icon::FOLDER_OPEN) + px(8);
        if (button("open-root", "打开", bx, by, Style::Ghost, Icon::EXTERNAL)) {
            std::error_code ec;
            fs::create_directories(s.dataRoot, ec);
            openPath(s.dataRoot);
        }
        bx += buttonWidth("打开", Icon::EXTERNAL) + px(4);
        if (button("copy-root", "复制路径", bx, by, Style::Ghost, Icon::COPY)) copyPath(s.dataRoot);
        cy += boxH + px(28);

        // Sources
        cy = section(cx, cy, "同步内容");
        struct Toggle {
            const char* id;
            const char* title;
            const char* detail;
            bool* value;
        } toggles[] = {
                {"videos", "录播字幕", "把 Canvas 课堂录播的自动字幕整理成带时间戳的讲稿，方便检索老师讲过的内容", &s.videos},
                {"reviews", "选课社区评价", "往届同学对这门课、这位老师的评价，本班老师优先", &s.reviews},
                {"share", "传承交大往届资料", "只下载 0 积分的资料，压缩包会自动解压", &s.share},
        };
        float listH = px(20) + px(62) * 3;
        card(cx, cy, cw, listH, 14);
        float ry = cy + px(10);
        for (Toggle& t : toggles) {
            row(cx + pad, ry + px(10), cw - pad * 2 - px(60), t.title, t.detail);
            if (toggle(t.id, *t.value, cx + cw - pad - px(36), ry + px(19))) service->saveSettings();
            ry += px(62);
        }
        cy += listH + px(28);

        // Appearance
        cy = section(cx, cy, "外观");
        float appH = px(200);
        card(cx, cy, cw, appH, 14);
        ry = cy + px(18);
        row(cx + pad, ry + px(7), cw / 2, "主题", "");
        int theme = segmented("theme", {"浅色", "深色"}, s.theme == "dark" ? 1 : 0,
                              cx + cw - pad - segmentedWidth({"浅色", "深色"}), ry);
        if ((theme == 1) != (s.theme == "dark")) {
            s.theme = theme == 1 ? "dark" : "light";
            applyTheme(theme == 1, s.accent);
            window->setDark(theme == 1);
            service->saveSettings();
        }
        ry += px(58);
        row(cx + pad, ry + px(7), cw / 2, "强调色", "");
        const char* accents[] = {"#C8161E", "#2563EB", "#7C3AED", "#0F9F6E", "#EA580C", "#525252"};
        float sx = cx + cw - pad - 6 * px(30) + px(6);
        for (const char* a : accents) {
            ImGui::PushID(a);
            Hit r = hit("accent", sx, ry + px(4), px(24), px(24));
            ImGui::PopID();
            bool sel = lower(s.accent) == lower(a);
            float ring = anim(std::string("ring") + a, sel ? 1.0f : r.hover * 0.5f, 18.0f);
            if (ring > 0.01f) circle(sx + px(12), ry + px(16), px(12) + px(3) * ring, fade(hex(a), 0.35f * ring));
            circle(sx + px(12), ry + px(16), px(10), hex(a));
            if (sel) icon(sx + px(12), ry + px(16), Icon::CHECK, 12, hex("#FFFFFF"));
            if (r.clicked && !sel) {
                s.accent = a;
                applyTheme(s.theme == "dark", s.accent);
                service->saveSettings();
            }
            sx += px(30);
        }
        ry += px(58);
        row(cx + pad, ry + px(7), cw / 2, "界面缩放", "");
        std::vector<std::string> zooms = {"90%", "100%", "110%", "125%"};
        const float values[] = {0.9f, 1.0f, 1.1f, 1.25f};
        int current = 1;
        for (int i = 0; i < 4; i++) {
            if (std::fabs(s.zoom - values[i]) < 0.01f) current = i;
        }
        int picked = segmented("zoom", zooms, current, cx + cw - pad - segmentedWidth(zooms), ry);
        if (picked != current) {
            s.zoom = values[picked];
            service->saveSettings();
        }
        cy += appH + px(28);

        // Agents
        cy = section(cx, cy, "AI 助手（MCP 与 Skill）");
        std::string cli = fromPath((platform::executableDir() /
#ifdef _WIN32
                                    "sss-cli.exe"
#else
                                    "sss-cli"
#endif
                                    ).make_preferred());
        std::string config = "{\n  \"mcpServers\": {\n    \"sss\": {\n      \"command\": \"" +
                             replaceAll(cli, "\\", "\\\\") + "\",\n      \"args\": [\"mcp\"]\n    }\n  }\n}";
        std::string intro = "知识库就是普通文件夹，任何 AI 都能直接读。把 sss-cli 配置成 MCP 服务器后，AI 还能自己检查和同步课程更新；Skill 告诉它目录约定和工作方式。";
        float introH = textWrapped(0, 0, cw - pad * 2, intro, 0, 12.5f, false);
        float codeH = (float) std::count(config.begin(), config.end(), '\n') * px(19) + px(40);
        float agentH = pad + introH + px(14) + codeH + px(66);
        card(cx, cy, cw, agentH, 14);
        textWrapped(cx + pad, cy + pad, cw - pad * 2, intro, C.muted, 12.5f);
        float codeY = cy + pad + introH + px(14);
        rect(cx + pad, codeY, cw - pad * 2, codeH, C.sunken, px(8));
        float ly = codeY + px(14);
        for (const std::string& line : split(config, '\n')) {
            textFit(cx + pad + px(14), ly, cw - pad * 2 - px(28), line, C.text2, 12.5f);
            ly += px(19);
        }
        if (iconButton("copy-config", Icon::COPY, cx + cw - pad - px(36), codeY + px(6), px(30), "复制 MCP 配置")) {
            ImGui::SetClipboardText(config.c_str());
            toast("已复制 MCP 配置", Toast::Done);
        }
        by = codeY + codeH + px(16);
        if (button("install-skill", "安装 Skill 到 Claude Code", cx + pad, by, Style::Secondary, Icon::SPARKLES)) {
            fs::path to;
            if (installSkill(to)) {
                toast("已安装到 " + fromPath(to), Toast::Done);
            } else {
                toast("没有找到随程序附带的 skill 目录", Toast::Failed);
            }
        }
        bx = cx + pad + buttonWidth("安装 Skill 到 Claude Code", Icon::SPARKLES) + px(8);
        if (button("open-skill", "打开 Skill 目录", bx, by, Style::Ghost, Icon::FOLDER_OPEN)) {
            openPath(platform::executableDir() / "skill" / "sss-course");
        }
        cy += agentH + px(28);

        cy = section(cx, cy, "关于");
        float aboutH = px(64);
        card(cx, cy, cw, aboutH, 14);
        text(cx + pad, cy + px(14), "SSS " SSS_VERSION " · SJTU Study Stack", C.text, 13.5f, Bold);
        text(cx + pad, cy + px(35), "与上海交通大学官方无关。资料版权归原作者所有，请仅用于个人学习。", C.muted, 12);
        if (button("config-dir", "应用数据", cx + cw - pad - buttonWidth("应用数据", Icon::FOLDER), cy + px(16),
                   Style::Ghost, Icon::FOLDER)) {
            openPath(platform::configDir());
        }
        cy += aboutH + px(24);
        scroll.end(cy - o.y);
    }

    // ---------- 添加课程 ----------

    namespace {
        struct AddDialog {
            bool open = false;
            bool loading = false;
            std::string error;
            std::vector<Course> found;
            std::set<std::string> chosen;
        } add;
    }

    void openAddCourses() {
        if (!hasCanvas()) {
            toast("先在“账号”里填写 Canvas 令牌", Toast::Info);
            go(Page::Accounts);
            return;
        }
        add = {};
        add.open = true;
        add.loading = true;
        std::string token = service->credentials.canvasToken;
        service->background([token] {
            Canvas api(token);
            Result<json> list = api.courses();
            service->post([list] {
                add.loading = false;
                if (!list) {
                    add.error = list.error().message;
                    return;
                }
                add.found = Library::fromCanvas(*list);
                std::stable_sort(add.found.begin(), add.found.end(),
                                 [](const Course& a, const Course& b) { return a.term > b.term; });
                std::string latest = add.found.empty() ? "" : add.found.front().term;
                for (const Course& c : add.found) {
                    bool tracked = std::any_of(service->library.courses.begin(), service->library.courses.end(),
                                               [&](const Course& t) { return t.id == c.id; });
                    if (c.term == latest && !tracked) add.chosen.insert(c.id);
                }
            });
        });
    }

    void addCoursesDialog() {
        if (add.open && !ImGui::IsPopupOpen("##add-courses")) ImGui::OpenPopup("##add-courses");
        float shown = anim("add-dialog", add.open ? 1.0f : 0.0f, 16.0f);
        if (shown < 0.01f && !add.open) return;
        ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        if (!ImGui::BeginPopupModal("##add-courses", nullptr,
                                    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                            ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings)) {
            return;
        }
        float saved = opacity;
        opacity = shown;
        float W = io.DisplaySize.x, H = io.DisplaySize.y;
        rect(0, 0, W, H, C.scrim);
        float w = std::min(px(640), W - px(80)), h = std::min(px(580), H - px(80));
        float x = (W - w) / 2, y = (H - h) / 2 + (1.0f - easeOut(shown)) * px(16);
        shadow(x, y, w, h, px(16), px(28), C.shadow);
        rect(x, y, w, h, C.menu, px(16));
        stroke(x, y, w, h, C.outline, px(16));
        text(x + px(28), y + px(24), "添加课程", C.text, 18, Bold);
        text(x + px(28), y + px(52), "从 Canvas 选择要建立知识库的课程，同一门课的多个教学班会合并", C.muted, 12.5f);
        bool close = iconButton("close", Icon::CLOSE, x + w - px(48), y + px(18), px(30)) ||
                     ImGui::IsKeyPressed(ImGuiKey_Escape);

        float listY = y + px(86), listH = h - px(86) - px(76);
        hline(x, x + w, listY, C.outline);
        if (add.loading) {
            spinner(x + w / 2, listY + listH / 2 - px(10), px(10), C.accent);
            std::string t = "正在读取 Canvas 课程…";
            text(x + (w - measure(t, 13).x) / 2, listY + listH / 2 + px(12), t, C.muted, 13);
        } else if (!add.error.empty()) {
            textWrapped(x + px(28), listY + px(24), w - px(56), "读取失败：" + add.error, C.danger, 13);
        } else {
            Scroll list("add-list", x, listY + 1, w, listH - 1);
            ImVec2 o = list.origin();
            float cy = px(8);
            std::string term;
            for (Course& c : add.found) {
                if (c.term != term) {
                    term = c.term;
                    text(o.x + px(28), o.y + cy + px(10), term, C.faint, 11.5f, Bold);
                    cy += px(34);
                }
                bool tracked = std::any_of(service->library.courses.begin(), service->library.courses.end(),
                                           [&](const Course& t) { return t.id == c.id; });
                bool on = tracked || add.chosen.contains(c.id);
                ImGui::PushID(c.id.c_str());
                Hit r = hit("row", o.x + px(12), o.y + cy, w - px(24), px(52), !tracked);
                rect(o.x + px(12), o.y + cy, w - px(24), px(52), fade(C.rowHover, r.hover), px(10));
                if (checkbox("check", on, o.x + px(28), o.y + cy + px(17), !tracked) || r.clicked) {
                    if (!tracked) on ? (void) add.chosen.erase(c.id) : (void) add.chosen.insert(c.id);
                }
                ImGui::PopID();
                float tx = o.x + px(60);
                float bw = badge(tx, o.y + cy + px(8), c.code, C.sunken, C.text2, 11);
                textFit(tx + bw + px(8), o.y + cy + px(8), w - px(200) - bw, c.name, C.text, 13.5f, Bold);
                std::string who;
                for (const std::string& t : c.teachers()) who += (who.empty() ? "" : "、") + t;
                std::string detail = (who.empty() ? std::string("教师未标注") : who) +
                                     (c.canvas.size() > 1 ? " · " + std::to_string(c.canvas.size()) + " 个教学班" : "");
                textFit(tx, o.y + cy + px(30), w - px(190), detail, C.muted, 12);
                if (tracked) {
                    float tw = measure("已添加", 11, Bold).x + px(12);
                    pill(o.x + w - px(36) - tw, o.y + cy + px(16), "已添加", C.success);
                }
                cy += px(56);
            }
            if (add.found.empty()) text(o.x + px(28), o.y + cy + px(12), "Canvas 上没有找到学生身份的课程", C.muted, 13);
            list.end(cy + px(8));
        }
        hline(x, x + w, y + h - px(76), C.outline);
        std::string label = add.chosen.empty() ? std::string("添加") : "添加 " + std::to_string(add.chosen.size()) + " 门课程";
        float aw = buttonWidth(label);
        if (button("confirm", label, x + w - px(28) - aw, y + h - px(54), Style::Primary, 0, 0, !add.chosen.empty())) {
            std::vector<std::string> ids;
            for (const Course& c : add.found) {
                if (add.chosen.contains(c.id)) {
                    service->library.add(c);
                    ids.push_back(c.id);
                }
            }
            service->library.save();
            toast("已添加 " + std::to_string(ids.size()) + " 门课程，开始同步", Toast::Done);
            service->update(ids, true);
            close = true;
        }
        if (button("cancel", "取消", x + w - px(36) - aw - buttonWidth("取消"), y + h - px(54), Style::Ghost)) close = true;
        if (close) add.open = false;
        if (!add.open && shown < 0.02f) ImGui::CloseCurrentPopup();
        opacity = saved;
        ImGui::EndPopup();
    }
}
