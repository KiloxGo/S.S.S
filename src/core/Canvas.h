#pragma once

#include "core/Http.h"

#include <memory>

namespace sss {

    // oc.sjtu.edu.cn REST API plus the lecture-recording service reached through its LTI launch.
    class Canvas {
    public:
        static constexpr const char* HOST = "https://oc.sjtu.edu.cn";

        explicit Canvas(const std::string& token);

        Result<json> self();
        Result<json> courses();
        Result<json> course(int64_t id);
        Result<json> list(int64_t course, const std::string& what, const std::string& query = "");
        Result<json> file(int64_t course, int64_t id);
        Result<json> page(int64_t course, const std::string& url);
        Result<json> announcements(int64_t course);

        struct Recordings {
            std::unique_ptr<Http> http;
            json items = json::array();
        };
        Result<Recordings> recordings(int64_t course);
        static Result<json> transcript(Http& video, const std::string& id);

        Http http;

    private:
        Result<std::string> videoToken(int64_t course);
    };

    // "(2025-2026-1)-AU3301-1-自动控制原理B" -> "AU3301"; falls back to canvas-<id>.
    std::string courseCode(const json& canvasCourse);
}
