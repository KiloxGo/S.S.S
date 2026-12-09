#include "core/Api.h"

namespace sss::api {

    namespace {
        json courseJson(Context& ctx, const Course& c) {
            json p = readProgress(ctx.library.dir(c));
            return {{"id", c.id},
                    {"code", c.code},
                    {"name", c.name},
                    {"term", c.term},
                    {"teachers", c.teachers()},
                    {"folder", fromPath(ctx.library.dir(c))},
                    {"lastSync", c.lastSync},
                    {"files", jint(p, "files")},
                    {"assignments", jat(p, "assignments").size()},
                    {"recordings", jat(p, "recordings")}};
        }

        std::vector<Course*> select(Context& ctx, const std::string& query, json& error) {
            std::vector<Course*> out;
            if (trim(query).empty()) {
                for (Course& c : ctx.library.courses) out.push_back(&c);
            } else if (Course* c = ctx.library.find(query)) {
                out.push_back(c);
            } else {
                error = {{"error", "没有找到课程：" + query}, {"courses", courses(ctx)}};
            }
            return out;
        }
    }

    json courses(Context& ctx) {
        json list = json::array();
        for (const Course& c : ctx.library.courses) list.push_back(courseJson(ctx, c));
        return {{"dataRoot", fromPath(ctx.library.root)}, {"courses", list}};
    }

    json update(Context& ctx, const std::string& query, bool apply, const std::vector<std::string>& only) {
        json error;
        std::vector<Course*> targets = select(ctx, query, error);
        if (!error.is_null()) return error;
        SyncOptions options = SyncOptions::from(ctx.settings);
        if (!only.empty()) {
            options = {false, false, false, false};
            for (const std::string& s : only) {
                if (s == "canvas") options.canvas = true;
                if (s == "videos") options.videos = true;
                if (s == "reviews") options.reviews = true;
                if (s == "share") options.share = true;
            }
        }
        json results = json::array();
        for (Course* course : targets) {
            Sync sync(*course, ctx.library.dir(*course), ctx.credentials, options);
            sync.onProgress = [&](const SyncProgress& p) {
                if (ctx.onProgress) ctx.onProgress(course->code, p);
            };
            SyncReport report = apply ? sync.run() : sync.check();
            if (report.credentialsChanged) ctx.credentials.save();
            if (apply && !report.cancelled) course->lastSync = nowIso();
            json changes = json::array();
            for (const Change& c : report.changes) changes.push_back(c.toJson());
            results.push_back({{"course", course->code + " " + course->name},
                               {"folder", fromPath(ctx.library.dir(*course))},
                               {apply ? "changes" : "pending", changes},
                               {"errors", report.errors},
                               {"notes", report.notes}});
        }
        if (apply) ctx.library.save();
        return {{"results", results}};
    }

    json changes(Context& ctx, const std::string& query, size_t limit) {
        json error;
        std::vector<Course*> targets = select(ctx, query, error);
        if (!error.is_null()) return error;
        json out = json::array();
        for (Course* c : targets) {
            for (const Change& change : readChanges(ctx.library.dir(*c), limit)) {
                json j = change.toJson();
                j["course"] = c->code + " " + c->name;
                j["absolute"] = fromPath(ctx.library.dir(*c) / toPath(change.path));
                out.push_back(j);
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const json& a, const json& b) { return jstr(a, "time") > jstr(b, "time"); });
        if (out.size() > limit) out.erase(out.begin() + (long) limit, out.end());
        return {{"changes", out}};
    }

    json progress(Context& ctx, const std::string& query) {
        Course* c = ctx.library.find(query);
        if (c == nullptr) return {{"error", "没有找到课程：" + query}, {"courses", courses(ctx)}};
        json p = readProgress(ctx.library.dir(*c));
        p["course"] = courseJson(ctx, *c);
        return p;
    }
}
