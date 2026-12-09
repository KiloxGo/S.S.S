#include "core/Api.h"

#include <cstdio>
#include <iostream>

#ifdef _WIN32
#include <windows.h>

#include <fcntl.h>
#include <io.h>
#include <shellapi.h>
#endif

namespace sss::mcp {
    int serve();
}

using namespace sss;

namespace {
    std::vector<std::string> arguments(int argc, char** argv) {
        std::vector<std::string> out;
#ifdef _WIN32
        (void) argc;
        (void) argv;
        int count = 0;
        LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count);
        for (int i = 1; i < count; i++) out.push_back(fromPath(fs::path(wide[i])));
        LocalFree(wide);
#else
        for (int i = 1; i < argc; i++) out.emplace_back(argv[i]);
#endif
        return out;
    }

    const char* typeLabel(const std::string& type) {
        return type == "new" ? "新增" : type == "updated" ? "更新" : "移除";
    }

    void printReport(const json& r, const char* list) {
        for (const json& course : jat(r, "results")) {
            std::cout << "\n" << jstr(course, "course") << "  (" << jstr(course, "folder") << ")\n";
            if (jat(course, list).empty()) std::cout << "  没有变化\n";
            for (const json& c : jat(course, list)) {
                std::cout << "  " << typeLabel(jstr(c, "type")) << "  [" << sourceLabel(jstr(c, "source")) << "] "
                          << jstr(c, "path") << "\n";
            }
            for (const json& n : jat(course, "notes")) std::cout << "  * " << n.get<std::string>() << "\n";
            for (const json& e : jat(course, "errors")) std::cout << "  ! " << e.get<std::string>() << "\n";
        }
    }

    int usage() {
        std::cout << "SSS " SSS_VERSION " · SJTU 课程知识库\n\n"
                     "  sss-cli where                    数据目录\n"
                     "  sss-cli courses                  跟踪的课程\n"
                     "  sss-cli check [课程]             检查平台上的新内容（不下载）\n"
                     "  sss-cli sync [课程] [--only canvas,videos,reviews,share]\n"
                     "  sss-cli changes [课程] [-n 30]   本地更新记录\n"
                     "  sss-cli progress <课程>          作业、单元、录播进度\n"
                     "  sss-cli mcp                      以 MCP (stdio) 服务器运行\n"
                     "\n  加 --json 输出原始 JSON。课程可以是课号、课程名的一部分或 id。\n";
        return 1;
    }
}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    std::vector<std::string> args = arguments(argc, argv);
    if (args.empty()) return usage();
    std::string command = args[0];
    if (command == "mcp") return mcp::serve();

    bool raw = false;
    std::string course;
    std::vector<std::string> only;
    size_t limit = 30;
    for (size_t i = 1; i < args.size(); i++) {
        if (args[i] == "--json") {
            raw = true;
        } else if (args[i] == "--only" && i + 1 < args.size()) {
            only = split(args[++i], ',');
        } else if (args[i] == "-n" && i + 1 < args.size()) {
            limit = (size_t) std::max(1, std::atoi(args[++i].c_str()));
        } else {
            course = args[i];
        }
    }

    api::Context ctx;
    ctx.onProgress = [](const std::string& code, const SyncProgress& p) {
        std::fprintf(stderr, "\r\x1b[2K[%s] %s %s", code.c_str(), p.stage.c_str(),
                     p.total > 0 ? (std::to_string(p.done) + "/" + std::to_string(p.total)).c_str() : "");
        std::fflush(stderr);
    };
    json result;
    if (command == "where") {
        std::cout << fromPath(ctx.library.root) << "\n";
        return 0;
    } else if (command == "courses") {
        result = api::courses(ctx);
    } else if (command == "check" || command == "sync") {
        result = api::update(ctx, course, command == "sync", only);
        std::fprintf(stderr, "\r\x1b[2K");
    } else if (command == "changes") {
        result = api::changes(ctx, course, limit);
    } else if (command == "progress") {
        result = api::progress(ctx, course);
    } else {
        return usage();
    }

    if (raw || command == "progress") {
        std::cout << result.dump(2) << "\n";
    } else if (result.contains("error")) {
        std::cout << jstr(result, "error") << "\n";
        return 2;
    } else if (command == "courses") {
        std::cout << "数据目录：" << jstr(result, "dataRoot") << "\n";
        for (const json& c : jat(result, "courses")) {
            std::cout << "  " << jstr(c, "code") << "  " << jstr(c, "name") << "  · " << jstr(c, "term") << "  · "
                      << (jstr(c, "lastSync").empty() ? "未同步" : "同步于 " + localStamp(jstr(c, "lastSync"))) << "\n";
        }
    } else if (command == "changes") {
        for (const json& c : jat(result, "changes")) {
            std::cout << localStamp(jstr(c, "time")) << "  " << typeLabel(jstr(c, "type")) << "  " << jstr(c, "course")
                      << "  " << jstr(c, "path") << "\n";
        }
    } else {
        printReport(result, command == "sync" ? "changes" : "pending");
    }
    return 0;
}
