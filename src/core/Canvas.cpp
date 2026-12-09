#include "core/Canvas.h"
#include "core/Html.h"

#include <regex>

namespace sss {

    namespace {
        constexpr const char* VIDEO = "https://v.sjtu.edu.cn/jy-application-resourcemanage";
        constexpr const char* VIDEO_UI = "https://v.sjtu.edu.cn/jy-application-resourcemanage-ui/";

        Result<json> videoData(Result<json> response) {
            if (!response) return response;
            const json& v = *response;
            if (!v.is_object() || jint(v, "status", 200) != 200) return Error{"录播平台返回失败状态"};
            const json& data = !jat(v, "data").is_null() ? jat(v, "data") : jat(v, "result");
            if (data.is_null()) return Error{"录播平台没有返回数据"};
            return data;
        }

        std::string formBody(const html::Form& form) {
            std::string body;
            for (const auto& [k, v] : form.fields) body += (body.empty() ? "" : "&") + urlEncode(k) + "=" + urlEncode(v);
            return body;
        }
    }

    std::string courseCode(const json& c) {
        static const std::regex pattern(R"((?:^|-)([A-Z]{2,}\d[A-Z0-9]*)(?:-|$))");
        std::string code = jstr(c, "course_code");
        std::smatch m;
        if (std::regex_search(code, m, pattern)) return m[1];
        return "canvas-" + std::to_string(jint(c, "id"));
    }

    Canvas::Canvas(const std::string& token) : http(HOST, {"Authorization: Bearer " + token}) {}

    Result<json> Canvas::self() {
        return http.get("/api/v1/users/self");
    }

    Result<json> Canvas::courses() {
        return http.pages("/api/v1/courses?include[]=term&include[]=teachers&per_page=100");
    }

    Result<json> Canvas::course(int64_t id) {
        return http.get("/api/v1/courses/" + std::to_string(id) + "?include[]=syllabus_body&include[]=term");
    }

    Result<json> Canvas::list(int64_t course, const std::string& what, const std::string& query) {
        return http.pages("/api/v1/courses/" + std::to_string(course) + "/" + what + "?per_page=100" +
                          (query.empty() ? "" : "&" + query));
    }

    Result<json> Canvas::file(int64_t course, int64_t id) {
        Result<json> scoped = http.get("/api/v1/courses/" + std::to_string(course) + "/files/" + std::to_string(id));
        return scoped ? scoped : http.get("/api/v1/files/" + std::to_string(id));
    }

    Result<json> Canvas::page(int64_t course, const std::string& url) {
        return http.get("/api/v1/courses/" + std::to_string(course) + "/pages/" + urlEncode(url));
    }

    Result<json> Canvas::announcements(int64_t course) {
        return http.pages("/api/v1/announcements?per_page=100&start_date=2000-01-01&context_codes[]=course_" +
                          std::to_string(course));
    }

    Result<std::string> Canvas::videoToken(int64_t course) {
        std::string launch = std::string(HOST) + "/courses/" + std::to_string(course) + "/external_tools/8329";
        SSS_TRY(json session, http.get("/login/session_token?return_to=" + urlEncode(launch)));
        std::string sessionUrl = jstr(session, "session_url");
        if (originOf(sessionUrl) != HOST) return Error{"Canvas 返回了意外的会话地址"};
        // The session URL turns the API token into a web cookie; Canvas and the provider then trade LTI forms.
        SSS_TRY(Http::Response page, http.send("GET", sessionUrl));
        for (int step = 0; step < 6; step++) {
            if (page.status >= 400) return Error{"录播 LTI 启动失败（HTTP " + std::to_string(page.status) + "）", page.status};
            size_t at = page.url.find("jwt_token=");
            if (at != std::string::npos) {
                std::string token = page.url.substr(at + 10);
                return token.substr(0, token.find_first_of("&#"));
            }
            std::optional<html::Form> form = html::firstForm(page.body);
            if (!form) return Error{"录播 LTI 启动失败：没有拿到令牌（网页登录可能不可用）"};
            std::string action = form->action.find("://") == std::string::npos
                                         ? originOf(page.url) + form->action
                                         : form->action;
            std::string target = originOf(action);
            if (target != HOST && target != "https://v.sjtu.edu.cn") return Error{"LTI 表单指向了意外的站点"};
            SSS_TRY(Http::Response next, http.send("POST", action, formBody(*form), "application/x-www-form-urlencoded"));
            page = std::move(next);
        }
        return Error{"录播 LTI 跳转次数过多"};
    }

    Result<Canvas::Recordings> Canvas::recordings(int64_t course) {
        SSS_TRY(std::string token, videoToken(course));
        Recordings out;
        out.http = std::make_unique<Http>("https://v.sjtu.edu.cn",
                                          std::vector<std::string>{"jwt-token: " + token, std::string("Referer: ") + VIDEO_UI});
        out.http->cancel = http.cancel;
        SSS_TRY(json context, videoData(out.http->get(std::string(VIDEO) + "/lms/launch-context")));
        std::string teaching = jstr(jat(context, "canvasRecord"), "teachingClassId");
        if (teaching.empty()) return Error{"录播上下文缺少教学班"};
        for (int page = 1; page < 100; page++) {
            std::string url = std::string(VIDEO) + "/v1/subject_vod_list_new?page.pageIndex=" + std::to_string(page) +
                              "&page.pageSize=100&teclIds=" + urlEncode(teaching) +
                              "&page.orders%5B0%5D.asc=true&page.orders%5B0%5D.field=courBeginTime"
                              "&schoolOpenStatusFlag=false";
            SSS_TRY(json data, videoData(out.http->get(url)));
            const json& batch = jat(data, "records");
            if (!batch.is_array()) return Error{"录播列表格式异常"};
            for (const json& r : batch) out.items.push_back(r);
            if (batch.size() < 100 || (int64_t) out.items.size() >= jint(data, "total", INT64_MAX)) break;
        }
        return out;
    }

    Result<json> Canvas::transcript(Http& video, const std::string& id) {
        SSS_TRY(json response,
                video.get(std::string(VIDEO) + "/v1/course/ai/translate/" + urlEncode(id) + "?useOriginal=true"));
        if (jint(response, "status", 200) == 200 && jat(response, "data").is_null() &&
            jat(response, "result").is_null()) {
            return json::array();
        }
        SSS_TRY(json data, videoData(response));
        const json& before = jat(data, "beforeAssemblyList");
        const json& after = jat(data, "afterAssemblyList");
        return before.is_array() && !before.empty() ? before : after.is_array() ? after : json::array();
    }
}
