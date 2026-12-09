#include "core/Api.h"

#include <iostream>

// Model Context Protocol over stdio: one JSON-RPC message per line, stdout carries only protocol traffic.
namespace sss::mcp {

    namespace {
        json schema(json properties = json::object(), json required = json::array()) {
            return {{"type", "object"}, {"properties", properties}, {"required", required}};
        }

        const json courseArg = {{"type", "string"},
                                {"description", "课号、课程名的一部分或课程 id；留空表示全部课程"}};

        json tools() {
            return json::array({
                    {{"name", "sss_courses"},
                     {"description", "列出知识库里跟踪的课程：本地目录、上次同步时间、文件/作业/录播数量。先调用它找到课程目录。"},
                     {"inputSchema", schema()}},
                    {{"name", "sss_check"},
                     {"description", "联网检查课程是否有新内容（新课件、新单元、新作业、新公告、新录播字幕、新评价），只报告不下载。"},
                     {"inputSchema", schema({{"course", courseArg}})}},
                    {{"name", "sss_sync"},
                     {"description", "同步课程到本地知识库：下载新增/更新的文件并写入更新记录。从不删除本地文件，也不会动 笔记/ 目录。"},
                     {"inputSchema",
                      schema({{"course", courseArg},
                              {"sources",
                               {{"type", "array"},
                                {"items", {{"type", "string"}, {"enum", {"canvas", "videos", "reviews", "share"}}}},
                                {"description", "只同步这些来源；默认按应用设置"}}}})}},
                    {{"name", "sss_changes"},
                     {"description", "读取本地更新记录（不联网）：最近同步新增、更新或在平台上被移除的内容及其绝对路径。"},
                     {"inputSchema", schema({{"course", courseArg}, {"limit", {{"type", "integer"}, {"default", 30}}}})}},
                    {{"name", "sss_progress"},
                     {"description", "课程进度（不联网）：作业截止时间与提交状态、单元列表、录播与字幕数量。"},
                     {"inputSchema", schema({{"course", {{"type", "string"}, {"description", "课号或课程名"}}}},
                                            json::array({"course"}))}},
            });
        }

        json call(api::Context& ctx, const std::string& name, const json& args) {
            std::string course = jstr(args, "course");
            if (name == "sss_courses") return api::courses(ctx);
            if (name == "sss_check") return api::update(ctx, course, false);
            if (name == "sss_changes") return api::changes(ctx, course, (size_t) jint(args, "limit", 30));
            if (name == "sss_progress") return api::progress(ctx, course);
            if (name == "sss_sync") {
                std::vector<std::string> only;
                for (const json& s : jat(args, "sources")) {
                    if (s.is_string()) only.push_back(s.get<std::string>());
                }
                return api::update(ctx, course, true, only);
            }
            return {{"error", "未知工具：" + name}};
        }

        void send(const json& message) {
            std::cout << message.dump(-1, ' ', false, json::error_handler_t::replace) << "\n" << std::flush;
        }
    }

    int serve() {
        api::Context ctx;
        std::string line;
        while (std::getline(std::cin, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            json msg = json::parse(line, nullptr, false);
            if (!msg.is_object()) continue;
            std::string method = jstr(msg, "method");
            if (!msg.contains("id")) continue;  // notifications need no reply
            json reply = {{"jsonrpc", "2.0"}, {"id", msg["id"]}};
            if (method == "initialize") {
                std::string version = jstr(jat(msg, "params"), "protocolVersion", "2025-06-18");
                reply["result"] = {{"protocolVersion", version},
                                   {"capabilities", {{"tools", json::object()}}},
                                   {"serverInfo", {{"name", "sss"}, {"version", SSS_VERSION}}},
                                   {"instructions", "SSS 课程知识库：先 sss_courses 找到课程目录，再用文件工具阅读。"
                                                    "需要最新资料时 sss_check / sss_sync。"}};
            } else if (method == "ping") {
                reply["result"] = json::object();
            } else if (method == "tools/list") {
                reply["result"] = {{"tools", tools()}};
            } else if (method == "tools/call") {
                const json& params = jat(msg, "params");
                ctx.library.load();
                json result = call(ctx, jstr(params, "name"), jat(params, "arguments"));
                reply["result"] = {{"content", json::array({{{"type", "text"}, {"text", result.dump(1)}}})},
                                   {"isError", result.contains("error")}};
            } else {
                reply["error"] = {{"code", -32601}, {"message", "Method not found: " + method}};
            }
            send(reply);
        }
        return 0;
    }
}
