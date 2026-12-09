#include "core/Sync.h"
#include "core/Canvas.h"
#include "core/Community.h"
#include "core/Html.h"
#include "core/Platform.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <memory>
#include <set>

namespace sss {

    SyncOptions SyncOptions::from(const Settings& s) {
        return {true, s.videos, s.reviews, s.share};
    }

    bool SyncOptions::has(std::string_view source) const {
        return source == "canvas" ? canvas : source == "videos" ? videos : source == "reviews" ? reviews : share;
    }

    json readProgress(const fs::path& courseDir) {
        return readJson(courseDir / ".sss" / "progress.json");
    }

    json readReviews(const fs::path& courseDir) {
        return readJson(courseDir / ".sss" / "reviews.json", json::array());
    }

    namespace {
        enum class Kind { File, Doc };

        struct Item {
            std::string key;
            std::string source;
            Kind kind = Kind::Doc;
            std::string path;  // generic, relative to the course folder
            std::string title;
            std::string version;
            std::string text;
            std::string url;
            std::function<Result<std::string>()> resolve;  // late URL, e.g. 传承交大's free acquisition
            Http* http = nullptr;
            bool archive = false;
            bool quiet = false;  // index pages: rewritten silently
            bool keep = false;   // known and immutable upstream (finished transcripts): skip the fetch
        };

        std::string relLink(const std::string& fromDoc, const std::string& target) {
            fs::path rel = toPath(target).lexically_relative(toPath(fromDoc).parent_path());
            return "<" + fromPath(rel) + ">";
        }

        std::string withSuffix(const std::string& path, int n) {
            fs::path p = toPath(path);
            return fromPath(p.parent_path() / toPath(fromPath(p.stem()) + " (" + std::to_string(n) + ")" +
                                                     fromPath(p.extension())));
        }

        // Size and modification time as last written by SSS; a mismatch means the user edited the file.
        std::string stamp(const fs::path& file) {
            std::error_code ec;
            auto size = fs::file_size(file, ec);
            if (ec) return "";
            auto time = fs::last_write_time(file, ec);
            return std::to_string((unsigned long long) size) + ":" + std::to_string((long long) time.time_since_epoch().count());
        }

        // Moves an edited copy aside as "名字 (本地修改).ext" before SSS writes the new version.
        std::string keepLocalEdit(const fs::path& dir, const std::string& path) {
            fs::path from = dir / toPath(path);
            fs::path p = toPath(path);
            std::string base = fromPath(p.parent_path() / toPath(fromPath(p.stem()) + " (本地修改)" + fromPath(p.extension())));
            std::string to = base;
            std::error_code ec;
            for (int n = 2; fs::exists(dir / toPath(to), ec); n++) to = withSuffix(base, n);
            fs::rename(from, dir / toPath(to), ec);
            return ec ? "" : to;
        }

        bool isArchive(const std::string& name) {
            std::string n = lower(name);
            for (const char* ext : {".zip", ".7z", ".rar", ".tar", ".tar.gz", ".tgz"}) {
                if (n.ends_with(ext)) return true;
            }
            return false;
        }

        std::string clock(int64_t ms) {
            int64_t s = std::max<int64_t>(0, ms / 1000);
            char out[48];
            if (s >= 3600) {
                std::snprintf(out, sizeof(out), "%lld:%02lld:%02lld", (long long) (s / 3600),
                              (long long) (s / 60 % 60), (long long) (s % 60));
            } else {
                std::snprintf(out, sizeof(out), "%02lld:%02lld", (long long) (s / 60), (long long) (s % 60));
            }
            return out;
        }

        std::string stars(int64_t rating) {
            std::string out;
            for (int i = 1; i <= 5; i++) out += i <= rating ? "★" : "☆";
            return out;
        }

        class Inventory {
        public:
            Inventory(const Course& course, const fs::path& dir, Credentials& credentials, const json& manifest,
                      std::atomic<bool>* cancel, const std::function<void(const SyncProgress&)>& onProgress)
                : course(course), dir(dir), credentials(credentials), manifest(manifest), cancel(cancel),
                  onProgress(onProgress) {
                for (const auto& [key, entry] : jat(manifest, "items").items()) owners[lower(jstr(entry, "path"))] = key;
            }

            std::vector<Item> items;
            std::vector<std::string> errors;
            std::set<std::string> complete;
            json progress = json::object();
            json reviews = json::array();
            bool credentialsChanged = false;
            std::unique_ptr<Canvas> canvasApi;  // owns the sessions that queued downloads point at
            std::shared_ptr<Share> shareApi;

            bool cancelled() const { return cancel != nullptr && cancel->load(); }

            void stage(const std::string& text) {
                if (onProgress) onProgress({text, 0, 0});
            }

            // A free path for this key: keeps the key's existing path, never takes a file SSS doesn't own,
            // such as notes the user dropped into the course folders.
            std::string claim(const std::string& key, std::string desired) {
                for (int n = 2;; n++) {
                    std::string id = lower(desired);
                    auto owner = owners.find(id);
                    bool ownedByOther = owner != owners.end() && owner->second != key;
                    std::error_code ec;
                    bool foreign = owner == owners.end() && fs::exists(dir / toPath(desired), ec);
                    if (!used.contains(id) && !ownedByOther && !foreign) {
                        used.insert(id);
                        return desired;
                    }
                    desired = withSuffix(desired, n);
                }
            }

            Item& add(Item item) {
                item.path = claim(item.key, item.path);
                items.push_back(std::move(item));
                return items.back();
            }

            const json& known(const std::string& key) const {
                return jat(jat(manifest, "items"), key);
            }

            void canvas(const std::string& token);
            void videos(const std::string& token);
            void reviewsSource();
            void share(const std::string& token);

        private:
            const Course& course;
            const fs::path& dir;
            Credentials& credentials;
            const json& manifest;
            std::atomic<bool>* cancel;
            const std::function<void(const SyncProgress&)>& onProgress;
            std::map<std::string, std::string> owners;
            std::set<std::string> used;
        };

        // Everything Canvas knows about one course: files, units, pages, assignments, announcements, syllabus.
        class CanvasSpaceScan {
        public:
            CanvasSpaceScan(Inventory& inv, Canvas& api, const CanvasSpace& space, std::string prefix)
                : inv(inv), api(api), space(space), prefix(std::move(prefix)) {}

            bool scan() {
                int64_t cid = space.id;
                bool ok = true;
                inv.stage("Canvas · 课件");
                std::map<int64_t, std::string> folders;
                if (Result<json> list = api.list(cid, "folders")) {
                    for (const json& f : *list) {
                        std::string full = jstr(f, "full_name");
                        size_t slash = full.find('/');
                        folders[jint(f, "id")] = slash == std::string::npos ? "" : full.substr(slash + 1);
                    }
                }
                if (Result<json> files = api.list(cid, "files")) {
                    for (const json& f : *files) {
                        std::string folder = folders[jint(f, "folder_id")];
                        std::string base = "课件/" + prefix;
                        for (const std::string& part : split(folder, '/')) {
                            if (!part.empty()) base += safeName(part, 50) + "/";
                        }
                        addFile(f, base);
                    }
                } else if (!files.error().auth()) {
                    inv.errors.push_back("Canvas 课件列表：" + files.error().message);
                    ok = false;
                }
                if (inv.cancelled()) return false;

                inv.stage("Canvas · 作业");
                json assignments = json::array();
                if (Result<json> list = api.list(cid, "assignments", "include[]=submission&order_by=due_at")) {
                    assignments = *list;
                    for (const json& a : assignments) {
                        assignmentDirs[jint(a, "id")] = "作业/" + prefix + safeName(jstr(a, "name"), 60);
                    }
                } else if (!list.error().auth()) {
                    inv.errors.push_back("Canvas 作业：" + list.error().message);
                    ok = false;
                }

                inv.stage("Canvas · 单元");
                if (Result<json> modules = api.list(cid, "modules", "include[]=items&include[]=content_details")) {
                    int index = 1;
                    for (const json& m : *modules) {
                        if (inv.cancelled()) return false;
                        unit(m, index++);
                    }
                } else if (!modules.error().auth()) {
                    inv.errors.push_back("Canvas 单元：" + modules.error().message);
                    ok = false;
                }

                inv.stage("Canvas · 页面");
                if (Result<json> pages = api.list(cid, "pages")) {
                    for (const json& p : *pages) {
                        if (inv.cancelled()) return false;
                        std::string slug = jstr(p, "url");
                        if (!seenPages.contains(slug)) page(slug, "页面/" + prefix);
                    }
                }

                for (const json& a : assignments) {
                    if (inv.cancelled()) return false;
                    assignment(a);
                }

                inv.stage("Canvas · 公告");
                if (Result<json> list = api.announcements(cid)) {
                    for (const json& a : *list) announcement(a);
                } else if (!list.error().auth()) {
                    inv.errors.push_back("Canvas 公告：" + list.error().message);
                    ok = false;
                }

                if (Result<json> info = api.course(cid)) {
                    std::string body = jstr(*info, "syllabus_body");
                    if (!trim(html::plain(body)).empty()) {
                        std::string path = prefix + "课程大纲.md";
                        doc("canvas:syllabus:" + std::to_string(cid), path, "课程大纲",
                            "# 课程大纲\n\n" + markdown(body, path, prefix + "课程大纲附件/"));
                    }
                }
                return ok;
            }

        private:
            std::string addFile(const json& f, const std::string& folder) {
                int64_t id = jint(f, "id");
                if (auto it = files.find(id); it != files.end()) return it->second;
                if (jbool(f, "locked_for_user") || jstr(f, "url").empty()) {
                    files[id] = "";
                    return "";
                }
                Item item;
                item.key = "canvas:file:" + std::to_string(id);
                item.source = "canvas";
                item.kind = Kind::File;
                item.title = jstr(f, "display_name", jstr(f, "filename", "文件"));
                item.path = folder + safeName(item.title, 90);
                item.url = jstr(f, "url");
                item.version = jstr(f, "updated_at") + "|" + std::to_string(jint(f, "size", -1));
                item.http = &api.http;
                std::string path = inv.add(std::move(item)).path;
                files[id] = path;
                fileCount++;
                return path;
            }

            std::string ensureFile(int64_t id, const std::string& folder) {
                if (auto it = files.find(id); it != files.end()) return it->second;
                Result<json> meta = api.file(space.id, id);
                if (!meta) {
                    files[id] = "";
                    return "";
                }
                return addFile(*meta, folder);
            }

            std::string markdown(const std::string& body, const std::string& docPath, const std::string& attachDir) {
                for (int64_t id : html::canvasFiles(body, "oc.sjtu.edu.cn")) ensureFile(id, attachDir);
                return html::toMarkdown(body, [&](const std::string& url) -> std::string {
                    size_t at = url.find("/files/");
                    if (at == std::string::npos) return "";
                    if (url.find("://") != std::string::npos && !contains(url, "oc.sjtu.edu.cn")) return "";
                    int64_t id = std::atoll(url.c_str() + at + 7);
                    auto it = files.find(id);
                    return it == files.end() || it->second.empty() ? "" : relLink(docPath, it->second);
                });
            }

            void doc(const std::string& key, const std::string& path, const std::string& title, std::string text,
                     bool quiet = false) {
                Item item;
                item.key = key;
                item.source = "canvas";
                item.kind = Kind::Doc;
                item.path = path;
                item.title = title;
                item.text = std::move(text) + "\n";
                item.version = hashHex(item.text);
                item.quiet = quiet;
                inv.add(std::move(item));
            }

            std::string page(const std::string& slug, const std::string& folder) {
                if (auto it = seenPages.find(slug); it != seenPages.end()) return it->second;
                seenPages[slug] = "";
                Result<json> p = api.page(space.id, slug);
                if (!p) return "";
                std::string title = jstr(*p, "title", slug);
                std::string path = folder + safeName(title, 70) + ".md";
                std::string body = "# " + title + "\n\n" + markdown(jstr(*p, "body"), path, folder) + "\n";
                doc("canvas:page:" + std::to_string(space.id) + ":" + slug, path, title, body);
                return seenPages[slug] = inv.items.back().path;
            }

            void unit(const json& m, int index) {
                char number[16];
                std::snprintf(number, sizeof(number), "%02d ", index);
                std::string name = jstr(m, "name", "单元");
                std::string folder = "单元/" + prefix + safeName(number + name, 70) + "/";
                std::string readme = folder + "README.md";
                std::string text = "# " + name + "\n\n";
                int count = 0;
                for (const json& it : jat(m, "items")) {
                    std::string type = jstr(it, "type");
                    std::string title = jstr(it, "title");
                    std::string indent(std::max<int64_t>(0, jint(it, "indent")) * 2, ' ');
                    std::string target;
                    if (type == "SubHeader") {
                        text += (text.ends_with("\n\n") ? "### " : "\n### ") + title + "\n\n";
                        continue;
                    } else if (type == "File") {
                        target = ensureFile(jint(it, "content_id"), folder);
                    } else if (type == "Page") {
                        target = page(jstr(it, "page_url"), folder);
                    } else if (type == "Assignment") {
                        auto a = assignmentDirs.find(jint(it, "content_id"));
                        if (a != assignmentDirs.end()) target = a->second + "/题目.md";
                    }
                    count++;
                    if (!target.empty()) {
                        text += indent + "- [" + title + "](" + relLink(readme, target) + ")\n";
                    } else {
                        std::string url = jstr(it, "external_url", jstr(it, "html_url"));
                        text += indent + "- " + (url.empty() ? title + "（未开放或无法访问）" : "[" + title + "](" + url + ")") +
                                "\n";
                    }
                }
                inv.progress["modules"].push_back({{"name", name}, {"items", count}, {"path", folder}});
                doc("canvas:module:" + std::to_string(jint(m, "id")), readme, name, text, true);
            }

            void assignment(const json& a) {
                int64_t id = jint(a, "id");
                std::string dir = assignmentDirs[id];
                std::string path = dir + "/题目.md";
                std::string name = jstr(a, "name");
                std::string due = jstr(a, "due_at");
                const json& submission = jat(a, "submission");
                std::string state = jstr(submission, "workflow_state");
                bool submitted = !jstr(submission, "submitted_at").empty();
                std::string text = "# " + name + "\n\n";
                text += "- 截止：" + (due.empty() ? std::string("未设置") : localStamp(due)) + "\n";
                if (jnum(a, "points_possible") > 0) text += "- 满分：" + jstr(a, "points_possible") + "\n";
                text += "- 我的状态：" + std::string(submitted ? "已提交" : "未提交") +
                        (jstr(submission, "score").empty() ? "" : " · 得分 " + jstr(submission, "score")) + "\n";
                text += "- Canvas：" + jstr(a, "html_url") + "\n\n";
                std::string body = markdown(jstr(a, "description"), path, dir + "/");
                text += body.empty() ? "（平台没有提供题面正文，请查看附件。）\n" : body + "\n";

                std::vector<std::string> mine;
                for (const json& f : jat(submission, "attachments")) {
                    std::string p = addFile(f, dir + "/我的提交/");
                    if (!p.empty()) mine.push_back(p);
                }
                std::string bodyText = trim(html::toMarkdown(jstr(submission, "body")));
                if (!mine.empty() || !bodyText.empty()) {
                    text += "\n## 我的提交\n\n";
                    for (const std::string& p : mine) text += "- [" + fromPath(toPath(p).filename()) + "](" + relLink(path, p) + ")\n";
                    if (!bodyText.empty()) text += "\n" + bodyText + "\n";
                }
                doc("canvas:assignment:" + std::to_string(id), path, name, text);
                inv.progress["assignments"].push_back({{"name", name},
                                                       {"due", due},
                                                       {"submitted", submitted},
                                                       {"state", state},
                                                       {"score", jstr(submission, "score")},
                                                       {"points", jnum(a, "points_possible")},
                                                       {"path", path}});
            }

            void announcement(const json& a) {
                std::string title = jstr(a, "title", "公告");
                std::string posted = jstr(a, "posted_at", jstr(a, "created_at"));
                std::string path = "公告/" + prefix + localDate(posted) + " " + safeName(title, 60) + ".md";
                std::string text = "# " + title + "\n\n- 发布：" + localStamp(posted) + " · " +
                                   jstr(jat(a, "author"), "display_name", "教师") + "\n\n" +
                                   markdown(jstr(a, "message"), path, "公告/" + prefix + "附件/");
                doc("canvas:announcement:" + std::to_string(jint(a, "id")), path, title, text);
                inv.progress["announcements"] = jint(inv.progress, "announcements") + 1;
            }

            Inventory& inv;
            Canvas& api;
            const CanvasSpace& space;
            std::string prefix;
            std::map<int64_t, std::string> files;
            std::map<int64_t, std::string> assignmentDirs;
            std::map<std::string, std::string> seenPages;

        public:
            int fileCount = 0;
        };

        void Inventory::canvas(const std::string& token) {
            if (token.empty()) {
                errors.push_back("Canvas：还没有填写访问令牌");
                return;
            }
            auto api = std::make_unique<Canvas>(token);
            api->http.cancel = cancel;
            progress["assignments"] = json::array();
            progress["modules"] = json::array();
            bool ok = true;
            int files = 0;
            for (const CanvasSpace& space : course.canvas) {
                std::string prefix;
                if (course.canvas.size() > 1) {
                    std::string who;
                    for (const std::string& t : space.teachers) who += (who.empty() ? "" : "、") + t;
                    prefix = safeName(who.empty() ? space.name : who, 30) + "/";
                }
                CanvasSpaceScan scan(*this, *api, space, prefix);
                ok = scan.scan() && ok;
                files += scan.fileCount;
            }
            progress["files"] = files;
            canvasApi = std::move(api);
            if (ok && !cancelled()) complete.insert("canvas");
        }

        void Inventory::videos(const std::string& token) {
            if (token.empty()) return;
            Canvas api(token);
            api.http.cancel = cancel;
            int total = 0, ready = 0;
            std::string latest;
            bool ok = true;
            for (const CanvasSpace& space : course.canvas) {
                stage("录播 · 读取列表");
                Result<Canvas::Recordings> rec = api.recordings(space.id);
                if (!rec) {
                    errors.push_back("录播：" + rec.error().message);
                    ok = false;
                    continue;
                }
                int index = 0;
                for (const json& r : rec->items) {
                    if (cancelled()) return;
                    index++;
                    total++;
                    std::string id = jstr(r, "id", jstr(r, "courseId", jstr(r, "courId")));
                    std::string when = jstr(r, "courBeginTime");
                    std::string title = jstr(r, "courName", jstr(r, "subjName", "录播"));
                    char number[32];
                    std::snprintf(number, sizeof(number), "第%02d讲", index);
                    std::string date = when.substr(0, 10);
                    latest = std::max(latest, date);
                    std::string key = "video:" + id;
                    Item item;
                    item.key = key;
                    item.source = "videos";
                    item.kind = Kind::Doc;
                    item.title = std::string(number) + " " + date;
                    item.path = "录播/" + std::string(number) + " " + safeName(date + " " + title, 60) + ".md";
                    const json& old = known(key);
                    if (old.is_object()) {
                        item.path = jstr(old, "path", item.path);
                        item.keep = true;
                        ready++;
                        add(std::move(item));
                        continue;
                    }
                    stage("录播 · 字幕 " + std::to_string(index) + "/" + std::to_string(rec->items.size()));
                    Result<json> lines = Canvas::transcript(*rec->http, id);
                    if (!lines) {
                        errors.push_back("录播字幕 " + date + "：" + lines.error().message);
                        continue;
                    }
                    if (lines->empty()) continue;  // not transcribed yet; picked up by a later sync
                    std::string text = "# " + title + " · " + number + "\n\n- 上课时间：" + when +
                                       "\n- 来源：Canvas 课堂录播的自动字幕（可能有识别错误）\n\n";
                    int64_t chunkStart = -60000;
                    for (const json& line : *lines) {
                        int64_t at = jint(line, "bg");
                        std::string said = trim(jstr(line, "res"));
                        if (said.empty()) continue;
                        if (at - chunkStart >= 60000) {
                            text += (text.ends_with("\n\n") ? "**[" : "\n\n**[") + clock(at) + "]** ";
                            chunkStart = at;
                        }
                        text += said;
                    }
                    item.text = trim(text) + "\n";
                    item.version = hashHex(item.text);
                    ready++;
                    add(std::move(item));
                }
            }
            progress["recordings"] = {{"total", total}, {"transcribed", ready}, {"latest", latest}};
            if (ok && !cancelled()) complete.insert("videos");
        }

        void Inventory::reviewsSource() {
            Reviews api;
            api.http.cancel = cancel;
            api.http.setCookies(credentials.reviewsCookies);
            auto login = [&]() -> bool {
                if (credentials.reviewsAccount.empty() || credentials.reviewsPassword.empty()) return false;
                if (!api.login(credentials.reviewsAccount, credentials.reviewsPassword)) return false;
                credentials.reviewsCookies = api.http.cookies();
                credentialsChanged = true;
                return true;
            };
            if (credentials.reviewsCookies.empty() && !login()) {
                errors.push_back("选课社区：请先在“账号”里登录");
                return;
            }
            stage("选课社区 · 查找课程");
            // Codes get reused for different courses, so prefer entries whose name also matches:
            // code and name > name alone (renamed codes) > code alone.
            std::vector<std::string> queries = course.aliases;
            queries.insert(queries.begin(), {course.code, course.name});
            std::set<std::string> codes = {normalizedCode(course.code)};
            for (const std::string& a : course.aliases) codes.insert(normalizedCode(a));
            std::string name = normalizedName(course.name);
            std::map<int64_t, json> tiers[3];
            for (const std::string& q : queries) {
                Result<json> found = api.search(q);
                if (!found && found.error().auth() && login()) found = api.search(q);
                if (!found) {
                    errors.push_back("选课社区：" + found.error().message);
                    return;
                }
                for (const json& c : *found) {
                    bool sameCode = codes.contains(normalizedCode(jstr(c, "code")));
                    bool sameName = normalizedName(jstr(c, "name")) == name;
                    int tier = sameCode && sameName ? 0 : sameName ? 1 : sameCode ? 2 : -1;
                    if (tier >= 0) tiers[tier][jint(c, "id")] = c;
                }
            }
            std::map<int64_t, json>& matches = !tiers[0].empty() ? tiers[0] : !tiers[1].empty() ? tiers[1] : tiers[2];
            bool codeOnly = tiers[0].empty() && tiers[1].empty() && !tiers[2].empty();
            std::vector<std::string> ours = course.teachers();
            std::string md = "# " + course.code + " " + course.name + " · 选课社区评价\n\n"
                             "来源：course.sjtu.plus。评价是同学的主观经验，不代表本学期的官方要求。\n";
            int count = 0;
            for (const auto& [id, c] : matches) {
                if (cancelled()) return;
                stage("选课社区 · 读取评价");
                Result<json> detail = api.course(id);
                Result<json> list = api.reviews(id);
                if (!detail || !list) {
                    errors.push_back("选课社区：" + (!detail ? detail.error() : list.error()).message);
                    return;
                }
                std::string teacher = jstr(jat(*detail, "main_teacher"), "name", jstr(jat(c, "main_teacher"), "name"));
                bool own = std::find(ours.begin(), ours.end(), teacher) != ours.end();
                const json& rating = jat(*detail, "rating");
                double avg = jnum(rating, "avg", jnum(rating, "average"));
                json entry = {{"id", id},
                              {"teacher", teacher},
                              {"own", own},
                              {"avg", avg},
                              {"count", jint(rating, "count")},
                              {"reviews", json::array()}};
                md += "\n## " + teacher + (own ? "（本班老师）" : "") + " · 推荐指数 " +
                      (jint(rating, "count") > 0 ? std::to_string(avg).substr(0, 3) : std::string("-")) +
                      " · " + std::to_string(list->size()) + " 条评价\n";
                for (const json& r : *list) {
                    count++;
                    const json& vote = jat(r, "vote");
                    int64_t likes = jint(vote, "like_count", jint(jat(r, "reactions"), "approves"));
                    std::string semester = jat(r, "semester").is_object() ? jstr(jat(r, "semester"), "name")
                                                                         : jstr(r, "semester");
                    std::string comment = jstr(r, "content", jstr(r, "comment"));
                    entry["reviews"].push_back({{"id", jint(r, "id")},
                                                {"semester", semester},
                                                {"rating", jint(r, "rating")},
                                                {"score", jstr(r, "score")},
                                                {"comment", comment},
                                                {"created", jstr(r, "created_at")},
                                                {"approves", likes}});
                    md += "\n### " + stars(jint(r, "rating")) + " " + semester +
                          (jstr(r, "score").empty() ? "" : " · 成绩 " + jstr(r, "score")) + " · 👍 " +
                          std::to_string(likes) + "\n\n" + trim(comment) + "\n";
                }
                reviews.push_back(entry);
            }
            std::stable_sort(reviews.begin(), reviews.end(),
                             [](const json& a, const json& b) { return jbool(a, "own") && !jbool(b, "own"); });
            if (matches.empty()) md += "\n选课社区里没有找到课号或课名一致的课程。\n";
            if (codeOnly) md += "\n注意：选课社区里只找到课号相同、课名不同的课程，评价可能不属于这门课。\n";
            Item item;
            item.key = "reviews";
            item.source = "reviews";
            item.path = "评价/选课社区.md";
            item.title = "选课社区评价（" + std::to_string(count) + " 条）";
            item.text = md;
            item.version = hashHex(md);
            add(std::move(item));
            progress["reviews"] = count;
            if (!cancelled()) complete.insert("reviews");
        }

        void Inventory::share(const std::string& token) {
            if (token.empty()) {
                errors.push_back("传承交大：还没有填写 token");
                return;
            }
            auto api = std::make_shared<Share>(token);
            api->http.cancel = cancel;
            stage("传承交大 · 查找课程");
            std::map<int64_t, json> found;
            std::vector<std::string> codes = course.aliases;
            codes.insert(codes.begin(), course.code);
            for (const std::string& code : codes) {
                Result<json> list = api->search(code);
                if (!list) {
                    errors.push_back("传承交大：" + list.error().message);
                    return;
                }
                for (const json& c : *list) {
                    if (normalizedCode(jstr(c, "code")) == normalizedCode(code)) found[jint(c, "id")] = c;
                }
            }
            // Follow the site's old/new course links, which also bridge renamed course codes.
            std::vector<int64_t> queue;
            for (const auto& [id, c] : found) queue.push_back(id);
            for (size_t i = 0; i < queue.size() && found.size() < 30; i++) {
                Result<json> detail = api->course(queue[i]);
                if (!detail) continue;
                json related = jat(*detail, "deprecated_courses").is_array() ? (*detail)["deprecated_courses"] : json::array();
                if (jat(*detail, "latest_course").is_object()) related.push_back((*detail)["latest_course"]);
                for (const json& r : related) {
                    int64_t rid = jint(r, "id");
                    if (rid != 0 && !found.contains(rid)) {
                        found[rid] = r;
                        queue.push_back(rid);
                    }
                }
            }
            int freeCount = 0, paid = 0;
            std::set<int64_t> seen;
            for (const auto& [cid, c] : found) {
                Result<json> materials = api->materials(cid);
                if (!materials) {
                    errors.push_back("传承交大：" + materials.error().message);
                    return;
                }
                for (const json& m : *materials) {
                    int64_t mid = jint(m, "id");
                    if (!seen.insert(mid).second) continue;
                    bool blocked = jbool(m, "block") || jbool(m, "blocked") || jbool(m, "is_blocked");
                    if (blocked || !freeMaterial(m)) {
                        paid++;
                        continue;
                    }
                    freeCount++;
                    std::string title = jstr(m, "name", jstr(m, "file_name", "资料"));
                    std::string file = jstr(m, "file_name", title);
                    Item item;
                    item.key = "share:" + std::to_string(mid);
                    item.source = "share";
                    item.kind = Kind::File;
                    item.title = title;
                    item.path = "往届/" + safeName(title, 60) + "/" + safeName(file, 90);
                    item.version = jstr(m, "updated_at") + "|" + jstr(m, "size");
                    item.http = &api->http;
                    item.archive = isArchive(file);
                    item.resolve = [api, mid] { return api->freeDownload(mid); };
                    add(std::move(item));
                }
            }
            shareApi = api;
            progress["share"] = {{"free", freeCount}, {"skipped", paid}};
            if (!cancelled()) complete.insert("share");
        }
    }

    Sync::Sync(const Course& c, fs::path d, Credentials& cred, SyncOptions o)
        : course(c), dir(std::move(d)), credentials(cred), options(o) {}

    SyncReport Sync::check() {
        return execute(false);
    }

    SyncReport Sync::run() {
        return execute(true);
    }

    namespace {
        void writeOverview(const Course& course, const fs::path& dir, const json& progress,
                           const std::vector<Change>& recent) {
            std::string text = "# " + course.code + " " + course.name + "\n\n";
            text += "- 学期：" + course.term + "\n";
            std::vector<std::string> teachers = course.teachers();
            if (!teachers.empty()) {
                std::string list;
                for (const std::string& t : teachers) list += (list.empty() ? "" : "、") + t;
                text += "- 教师：" + list + "\n";
            }
            for (const CanvasSpace& s : course.canvas) {
                text += "- Canvas：https://oc.sjtu.edu.cn/courses/" + std::to_string(s.id) + "\n";
            }
            text += "\n## 目录\n\n| 目录 | 内容 |\n| --- | --- |\n"
                    "| 课件/ | Canvas“文件”里的课件，保持教师的文件夹结构 |\n"
                    "| 单元/ | Canvas“单元”逐单元整理：每个单元的 README 按顺序列出条目，只在单元里出现的课件也放在这里 |\n"
                    "| 作业/ | 每个作业一个目录：题目.md、附件、我的提交/ |\n"
                    "| 公告/ | 课程公告，按日期命名 |\n"
                    "| 页面/ | 不属于任何单元的 Canvas 页面 |\n"
                    "| 录播/ | 课堂录播的自动字幕，每段带 [分:秒] 时间戳 |\n"
                    "| 评价/ | 选课社区的往届评价 |\n"
                    "| 往届/ | 传承交大的免费往届资料 |\n"
                    "| 笔记/ | 你和 AI 的笔记，SSS 永远不会修改 |\n";
            std::vector<json> upcoming;
            int64_t now = isoSeconds(nowIso());
            for (const json& a : jat(progress, "assignments")) {
                int64_t due = isoSeconds(jstr(a, "due"));
                if (due > now && !jbool(a, "submitted")) upcoming.push_back(a);
            }
            if (!upcoming.empty()) {
                text += "\n## 待完成作业\n\n";
                for (const json& a : upcoming) {
                    text += "- " + localStamp(jstr(a, "due")) + " · [" + jstr(a, "name") + "](<" + jstr(a, "path") + ">)\n";
                }
            }
            if (!recent.empty()) {
                text += "\n## 最近更新\n\n完整记录见 [CHANGES.md](CHANGES.md)。\n\n";
                for (size_t i = 0; i < recent.size() && i < 15; i++) {
                    const Change& c = recent[i];
                    text += "- " + localStamp(c.time) + " " + (c.type == "new" ? "新增" : c.type == "updated" ? "更新" : "移除") +
                            " [" + c.title + "](<" + c.path + ">)\n";
                }
            }
            writeFile(dir / "README.md", text);

            std::string log = "# 更新记录\n\n每次同步带来的变化，最新的在最上面。“移除”表示平台上已经删除，本地文件仍然保留。\n";
            std::string day;
            for (const Change& c : readChanges(dir, 500)) {
                std::string d = localDate(c.time);
                if (d != day) {
                    day = d;
                    log += "\n## " + d + "\n\n";
                }
                log += "- " + std::string(c.type == "new" ? "新增" : c.type == "updated" ? "更新" : "移除") + " · " +
                       sourceLabel(c.source) + " · [" + c.title + "](<" + c.path + ">)\n";
            }
            writeFile(dir / "CHANGES.md", log);
        }
    }

    SyncReport Sync::execute(bool apply) {
        SyncReport report;
        fs::path meta = dir / ".sss";
        json manifest = readJson(meta / "manifest.json", json{{"items", json::object()}});
        if (!manifest["items"].is_object()) manifest["items"] = json::object();
        Inventory inv(course, dir, credentials, manifest, cancel, onProgress);

        if (options.canvas) inv.canvas(credentials.canvasToken);
        if (options.videos && !inv.cancelled()) inv.videos(credentials.canvasToken);
        if (options.reviews && !inv.cancelled()) inv.reviewsSource();
        if (options.share && !inv.cancelled()) inv.share(credentials.shareToken);
        report.errors = inv.errors;
        report.credentialsChanged = inv.credentialsChanged;
        if (inv.cancelled()) {
            report.cancelled = true;
            return report;
        }

        std::string now = nowIso();
        std::set<std::string> present;
        int total = 0, done = 0;
        for (const Item& item : inv.items) total += item.keep ? 0 : 1;
        int saved = 0;
        auto saveManifest = [&] { writeFile(meta / "manifest.json", manifest.dump(1)); };

        for (Item& item : inv.items) {
            present.insert(item.key);
            if (item.keep) continue;
            json& entry = manifest["items"][item.key];
            bool knownBefore = entry.is_object();
            fs::path target = dir / toPath(item.path);
            std::string oldPath = jstr(entry, "path");
            bool same = knownBefore && jstr(entry, "version") == item.version && jstr(entry, "status") != "gone";
            if (!apply) {
                if (!item.quiet && (!knownBefore || !same)) {
                    report.changes.push_back({now, item.source, knownBefore ? "updated" : "new", item.title, item.path});
                }
                if (!knownBefore) manifest["items"].erase(item.key);
                continue;
            }
            std::error_code ec;
            if (knownBefore && !oldPath.empty() && oldPath != item.path && fs::exists(dir / toPath(oldPath)) &&
                !fs::exists(target)) {
                fs::create_directories(target.parent_path(), ec);
                fs::rename(dir / toPath(oldPath), target, ec);
            }
            if (same && fs::exists(target)) continue;
            std::string written = jstr(entry, "stamp");
            if (knownBefore && fs::exists(target) && !written.empty() && stamp(target) != written) {
                std::string kept = keepLocalEdit(dir, item.path);
                if (!kept.empty()) report.notes.push_back("你改过的 " + item.path + " 已另存为 " + kept);
            }
            done++;
            if (onProgress) onProgress({(item.kind == Kind::File ? "下载 " : "写入 ") + item.title, done, total});
            if (cancel != nullptr && cancel->load()) {
                report.cancelled = true;
                break;
            }
            if (item.kind == Kind::Doc) {
                if (!writeFile(target, item.text)) {
                    report.errors.push_back("无法写入 " + item.path);
                    continue;
                }
            } else {
                std::string url = item.url;
                if (item.resolve) {
                    Result<std::string> resolved = item.resolve();
                    if (!resolved) {
                        report.errors.push_back(item.title + "：" + resolved.error().message);
                        continue;
                    }
                    url = *resolved;
                }
                Result<int64_t> got = item.http->download(url, target);
                if (!got) {
                    if (got.error().message == "已取消") {
                        report.cancelled = true;
                        break;
                    }
                    report.errors.push_back(item.title + "：" + got.error().message);
                    continue;
                }
                if (item.archive) {
                    fs::path into = target.parent_path() / toPath(fromPath(target.stem()) + " 解压");
                    if (!platform::extract(target, into)) report.errors.push_back(item.title + "：解压失败，已保留原压缩包");
                }
            }
            if (!item.quiet) {
                Change change{now, item.source, knownBefore ? "updated" : "new", item.title, item.path};
                if (!(knownBefore && same)) report.changes.push_back(change);
            }
            entry = {{"path", item.path}, {"title", item.title}, {"source", item.source}, {"version", item.version},
                     {"time", now},       {"status", "present"},   {"stamp", stamp(target)}};
            if (++saved % 20 == 0) saveManifest();
        }

        for (auto& [key, entry] : manifest["items"].items()) {
            std::string source = jstr(entry, "source");
            if (present.contains(key) || !inv.complete.contains(source) || jstr(entry, "status") == "gone") continue;
            if (jstr(entry, "path").ends_with("README.md")) continue;
            report.changes.push_back({now, source, "removed", jstr(entry, "title"), jstr(entry, "path")});
            if (apply) entry["status"] = "gone";
        }
        if (!apply || report.cancelled) {
            if (apply) saveManifest();
            return report;
        }

        saveManifest();
        json previous = readProgress(dir);
        json progress = inv.progress;
        for (const char* key : {"assignments", "modules", "files", "announcements", "recordings", "reviews", "share"}) {
            if (!progress.contains(key) && previous.contains(key)) progress[key] = previous[key];
        }
        progress["syncedAt"] = now;
        writeFile(meta / "progress.json", progress.dump(1));
        if (inv.complete.contains("reviews")) writeFile(meta / "reviews.json", inv.reviews.dump(1));
        if (!report.changes.empty()) {
            std::ofstream log(meta / "changes.jsonl", std::ios::app | std::ios::binary);
            for (const Change& c : report.changes) log << c.toJson().dump() << "\n";
        }
        std::error_code ec;
        fs::create_directories(dir / toPath("笔记"), ec);
        writeOverview(course, dir, progress, readChanges(dir, 15));
        return report;
    }
}
