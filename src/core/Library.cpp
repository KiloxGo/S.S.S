#include "core/Library.h"
#include "core/Canvas.h"
#include "core/Platform.h"

#include <algorithm>
#include <fstream>
#include <map>

namespace sss {

    Settings Settings::load() {
        json j = readJson(platform::configDir() / "settings.json");
        Settings s;
        std::string root = jstr(j, "dataRoot");
        s.dataRoot = root.empty() ? platform::documentsDir() / "SSS" : toPath(root);
        s.theme = jstr(j, "theme", s.theme);
        s.accent = jstr(j, "accent", s.accent);
        s.zoom = (float) std::clamp(jnum(j, "zoom", 1.0), 0.75, 2.0);
        s.videos = jbool(j, "videos", s.videos);
        s.reviews = jbool(j, "reviews", s.reviews);
        s.share = jbool(j, "share", s.share);
        if (jat(j, "window").is_object()) s.window = j["window"];
        return s;
    }

    void Settings::save() const {
        json j = {{"dataRoot", fromPath(dataRoot)}, {"theme", theme},   {"accent", accent}, {"zoom", zoom},
                  {"videos", videos},               {"reviews", reviews}, {"share", share}, {"window", window}};
        writeFile(platform::configDir() / "settings.json", j.dump(2));
    }

    Credentials Credentials::load() {
        std::string sealed = readFile(platform::configDir() / "credentials.bin");
        std::optional<std::string> plain = platform::unprotect(sealed);
        json j = plain ? json::parse(*plain, nullptr, false) : json();
        Credentials c;
        if (!j.is_object()) return c;
        c.canvasToken = jstr(j, "canvasToken");
        c.shareToken = jstr(j, "shareToken");
        c.reviewsAccount = jstr(j, "reviewsAccount");
        c.reviewsPassword = jstr(j, "reviewsPassword");
        for (const json& line : jat(j, "reviewsCookies")) {
            if (line.is_string()) c.reviewsCookies.push_back(line.get<std::string>());
        }
        return c;
    }

    void Credentials::save() const {
        json j = {{"canvasToken", canvasToken},
                  {"shareToken", shareToken},
                  {"reviewsAccount", reviewsAccount},
                  {"reviewsPassword", reviewsPassword},
                  {"reviewsCookies", reviewsCookies}};
        fs::path file = platform::configDir() / "credentials.bin";
        writeFile(file, platform::protect(j.dump()));
        platform::restrictToUser(file);
    }

    std::vector<std::string> Course::teachers() const {
        std::vector<std::string> all;
        for (const CanvasSpace& space : canvas) {
            for (const std::string& t : space.teachers) {
                if (std::find(all.begin(), all.end(), t) == all.end()) all.push_back(t);
            }
        }
        return all;
    }

    json Course::toJson() const {
        json spaces = json::array();
        for (const CanvasSpace& s : canvas) spaces.push_back({{"id", s.id}, {"name", s.name}, {"teachers", s.teachers}});
        return {{"id", id},         {"code", code},       {"name", name},         {"term", term},
                {"folder", folder}, {"canvas", spaces},   {"aliases", aliases},   {"lastSync", lastSync}};
    }

    Course Course::fromJson(const json& j) {
        Course c;
        c.id = jstr(j, "id");
        c.code = jstr(j, "code");
        c.name = jstr(j, "name");
        c.term = jstr(j, "term");
        c.folder = jstr(j, "folder");
        c.lastSync = jstr(j, "lastSync");
        for (const json& s : jat(j, "canvas")) {
            CanvasSpace space{jint(s, "id"), jstr(s, "name"), {}};
            for (const json& t : jat(s, "teachers")) {
                if (t.is_string()) space.teachers.push_back(t.get<std::string>());
            }
            c.canvas.push_back(space);
        }
        for (const json& a : jat(j, "aliases")) {
            if (a.is_string()) c.aliases.push_back(a.get<std::string>());
        }
        return c;
    }

    json Change::toJson() const {
        return {{"time", time}, {"source", source}, {"type", type}, {"title", title}, {"path", path}};
    }

    Change Change::fromJson(const json& j) {
        return {jstr(j, "time"), jstr(j, "source"), jstr(j, "type"), jstr(j, "title"), jstr(j, "path")};
    }

    Library::Library(fs::path dataRoot) : root(std::move(dataRoot)) {}

    void Library::load() {
        courses.clear();
        json data = readJson(root / ".sss" / "library.json");
        for (const json& c : jat(data, "courses")) {
            courses.push_back(Course::fromJson(c));
        }
    }

    void Library::save() const {
        json list = json::array();
        for (const Course& c : courses) list.push_back(c.toJson());
        writeFile(root / ".sss" / "library.json", json{{"version", 1}, {"courses", list}}.dump(2));
        writeIndex();
    }

    fs::path Library::dir(const Course& course) const {
        return root / toPath(course.folder);
    }

    Course* Library::find(std::string_view query) {
        std::string q = lower(trim(query));
        if (q.empty()) return nullptr;
        for (Course& c : courses) {
            if (lower(c.id) == q || lower(c.code) == q) return &c;
        }
        for (Course& c : courses) {
            if (contains(lower(c.name), q) || contains(lower(c.code + "-" + c.name), q)) return &c;
        }
        return nullptr;
    }

    void Library::add(Course course) {
        for (Course& c : courses) {
            if (c.id == course.id) {
                course.lastSync = c.lastSync;
                c = std::move(course);
                return;
            }
        }
        courses.push_back(std::move(course));
    }

    void Library::remove(const std::string& id) {
        std::erase_if(courses, [&](const Course& c) { return c.id == id; });
    }

    void Library::writeIndex() const {
        std::string text = "# SSS 课程知识库\n\n由 SSS 自动生成。每门课一个目录，课程目录里的 README.md 是入口，"
                           "CHANGES.md 记录每次同步带来的新内容，`笔记/` 留给你和 AI 自由书写。\n\n";
        std::map<std::string, std::vector<const Course*>, std::greater<>> byTerm;
        for (const Course& c : courses) byTerm[c.term].push_back(&c);
        for (const auto& [term, list] : byTerm) {
            text += "## " + term + "\n\n";
            for (const Course* c : list) {
                text += "- [" + c->code + " " + c->name + "](<" + c->folder + "/README.md>)" +
                        (c->lastSync.empty() ? " · 尚未同步" : " · 同步于 " + localStamp(c->lastSync)) + "\n";
            }
            text += "\n";
        }
        writeFile(root / "README.md", text);
    }

    std::vector<Course> Library::fromCanvas(const json& list) {
        std::vector<Course> out;
        for (const json& c : list) {
            if (jstr(c, "name").empty() || jbool(c, "access_restricted_by_date")) continue;
            bool student = jat(c, "enrollments").empty();
            for (const json& e : jat(c, "enrollments")) {
                std::string type = jstr(e, "type");
                student = student || type == "student" || type == "observer";
            }
            if (!student) continue;
            const json& term = jat(c, "term");
            std::string termName = jstr(term, "name", "未分学期");
            std::string code = courseCode(c);
            std::string id = termName + "/" + code;
            auto it = std::find_if(out.begin(), out.end(), [&](const Course& x) { return x.id == id; });
            if (it == out.end()) {
                Course course;
                course.id = id;
                course.code = code;
                course.name = jstr(c, "name");
                course.term = termName;
                course.folder = safeName(termName, 40) + "/" + safeName(code + "-" + course.name, 60);
                out.push_back(course);
                it = out.end() - 1;
            }
            CanvasSpace space{jint(c, "id"), jstr(c, "name"), {}};
            for (const json& t : jat(c, "teachers")) {
                std::string name = jstr(t, "display_name", jstr(t, "name"));
                if (!name.empty()) space.teachers.push_back(name);
            }
            it->canvas.push_back(space);
        }
        return out;
    }

    std::vector<Change> readChanges(const fs::path& courseDir, size_t limit) {
        std::vector<Change> changes;
        std::ifstream in(courseDir / ".sss" / "changes.jsonl");
        std::string line;
        while (std::getline(in, line)) {
            json j = json::parse(line, nullptr, false);
            if (j.is_object()) changes.push_back(Change::fromJson(j));
        }
        std::reverse(changes.begin(), changes.end());
        if (changes.size() > limit) changes.resize(limit);
        return changes;
    }

    std::string sourceLabel(std::string_view source) {
        if (source == "canvas") return "Canvas";
        if (source == "videos") return "录播";
        if (source == "reviews") return "选课社区";
        if (source == "share") return "传承交大";
        return std::string(source);
    }
}
