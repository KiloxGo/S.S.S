#pragma once

#include "core/Base.h"

#include <optional>

namespace sss::platform {

    fs::path configDir();        // per-user app state: settings and encrypted credentials
    fs::path documentsDir();
    fs::path executableDir();
    fs::path homeDir();
    bool open(const fs::path& path);    // default app for files, file manager for folders
    bool reveal(const fs::path& path);  // file manager with the item selected
    bool openUrl(const std::string& url);
    bool extract(const fs::path& archive, const fs::path& into);  // system bsdtar / tar

    // Credentials at rest: DPAPI on Windows; elsewhere the file is created 0600 in the user's config dir.
    std::string protect(std::string_view plain);
    std::optional<std::string> unprotect(std::string_view sealed);
    void restrictToUser(const fs::path& file);
}
