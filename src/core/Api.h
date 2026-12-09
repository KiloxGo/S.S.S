#pragma once

#include "core/Sync.h"

namespace sss::api {

    // Headless operations shared by sss-cli and the MCP server. Results are plain JSON.
    struct Context {
        Settings settings = Settings::load();
        Credentials credentials = Credentials::load();
        Library library{settings.dataRoot};
        std::function<void(const std::string& course, const SyncProgress&)> onProgress;
        Context() { library.load(); }
    };

    json courses(Context& ctx);
    // query empty = every course. apply=false only checks what a sync would change.
    json update(Context& ctx, const std::string& query, bool apply, const std::vector<std::string>& only = {});
    json changes(Context& ctx, const std::string& query, size_t limit);
    json progress(Context& ctx, const std::string& query);
}
