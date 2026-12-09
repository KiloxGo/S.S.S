#include "core/Community.h"

namespace sss {

    namespace {
        // Django REST pages ({count,next,results}) and the newer {total,items} shape both appear.
        Result<json> paged(Http& http, const std::string& base) {
            json all = json::array();
            std::string glue = base.find('?') == std::string::npos ? "?" : "&";
            for (int page = 1; page <= 200; page++) {
                SSS_TRY(json data, http.get(base + glue + "page=" + std::to_string(page) + "&page_size=50"));
                if (data.is_array()) return data;
                const json* items = nullptr;
                for (const char* key : {"results", "items", "data"}) {
                    if (jat(data, key).is_array()) items = &jat(data, key);
                }
                if (items == nullptr) return Error{"选课社区返回了未知的分页格式"};
                for (const json& item : *items) all.push_back(item);
                int64_t total = jint(data, "count", jint(data, "total", -1));
                bool more = data.contains("next") ? !jat(data, "next").is_null() : true;
                if (items->empty() || !more || (total >= 0 && (int64_t) all.size() >= total)) break;
            }
            return all;
        }
    }

    std::string normalizedCode(std::string_view code) {
        std::string out;
        for (char c : code) {
            if (!isspace((unsigned char) c)) out += (char) toupper((unsigned char) c);
        }
        return out;
    }

    std::string normalizedName(std::string_view name) {
        std::string text(name);
        for (const char* drop : {"（", "）", "(", ")", "类", "　", " "}) text = replaceAll(text, drop, "");
        return lower(text);
    }

    bool freeMaterial(const json& m) {
        const json& points = jat(m, "points");
        if (points.is_number()) return points.get<double>() == 0.0;
        if (points.is_string()) {
            try {
                size_t used = 0;
                double value = std::stod(points.get<std::string>(), &used);
                return used == points.get<std::string>().size() && value == 0.0;
            } catch (...) {
            }
        }
        return false;
    }

    Reviews::Reviews() : http(HOST) {}

    // The site's current backend: fetch a CSRF token (also sets its cookie), then post email and password.
    Result<Ok> Reviews::login(const std::string& account, const std::string& password) {
        std::string name = lower(trim(account));
        name = name.substr(0, name.find('@'));
        SSS_TRY(Http::Response csrf, http.send("GET", "/api/auth/csrf"));
        std::string token = csrf.headers["x-csrf-token"];
        if (token.empty()) return Error{"选课社区没有返回 CSRF 令牌（HTTP " + std::to_string(csrf.status) + "）", csrf.status};
        SSS_TRY(Http::Response r, http.send("POST", "/api/auth/login",
                                            json{{"email", name + "@sjtu.edu.cn"}, {"password", password}}.dump(),
                                            "application/json", {"X-CSRF-Token: " + token}));
        if (r.status >= 200 && r.status < 300) return Ok{};
        json body = json::parse(r.body, nullptr, false);
        std::string detail = body.is_discarded() ? "" : jstr(body, "error", jstr(body, "detail"));
        return Error{detail.empty() ? "登录失败（HTTP " + std::to_string(r.status) + "）" : "登录失败：" + detail, r.status};
    }

    bool Reviews::signedIn() {
        Result<Http::Response> me = http.send("GET", "/api/auth/me");
        return me && me->status == 200;
    }

    Result<json> Reviews::search(const std::string& query) {
        return paged(http, "/api/course?q=" + urlEncode(query));
    }

    Result<json> Reviews::course(int64_t id) {
        return http.get("/api/course/" + std::to_string(id));
    }

    Result<json> Reviews::reviews(int64_t id) {
        return paged(http, "/api/course/" + std::to_string(id) + "/review");
    }

    Share::Share(const std::string& token) : http(HOST, {"Auth: " + token}) {}

    Result<json> Share::call(const std::string& method, const std::string& path, const json& body) {
        Result<json> data = method == "GET" ? http.get(path) : http.post(path, body);
        if (!data) return data;
        if (!data->is_object() || !jbool(*data, "success")) return Error{"传承交大接口失败（请检查 token 是否有效）"};
        return jat(*data, "data");
    }

    Result<json> Share::search(const std::string& code) {
        return call("POST", "/api/v1/course/search", json{{"keyword", code}});
    }

    Result<json> Share::course(int64_t id) {
        return call("GET", "/api/v1/course/get/" + std::to_string(id));
    }

    Result<json> Share::materials(int64_t courseId) {
        SSS_TRY(json data, call("GET", "/api/v1/material?course_id=" + std::to_string(courseId)));
        json out = json::array();
        for (const json& m : jat(data, "unarchived")) out.push_back(m);
        for (const json& group : jat(data, "classes")) {
            for (json m : jat(group, "materials")) {
                if (!m.contains("class") || m["class"].is_null()) {
                    json inherited = group;
                    inherited.erase("materials");
                    m["class"] = inherited;
                }
                out.push_back(std::move(m));
            }
        }
        return out;
    }

    Result<std::string> Share::freeDownload(int64_t material) {
        std::string id = std::to_string(material);
        SSS_TRY(json detail, call("GET", "/api/v1/material/get/" + id));
        bool blocked = jbool(detail, "block") || jbool(detail, "blocked") || jbool(detail, "is_blocked");
        if (!freeMaterial(detail) || blocked) return Error{"资料不是 0 积分，已跳过"};
        if (!jbool(detail, "has_purchased") && !jbool(detail, "is_mine")) {
            // The site models free acquisition as a zero-point purchase; never retried automatically.
            SSS_TRY(json ignored, call("GET", "/api/v1/material/purchase/" + id));
            (void) ignored;
        }
        SSS_TRY(json url, call("GET", "/api/v1/material/download/" + id));
        if (!url.is_string() || !url.get<std::string>().starts_with("https://")) return Error{"下载地址无效"};
        return url.get<std::string>();
    }
}
