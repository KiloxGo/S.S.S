#pragma once

#include "core/Base.h"

#include <functional>
#include <optional>

namespace sss::html {

    // Rewrites a link target; return "" to keep the original URL.
    using Rewrite = std::function<std::string(const std::string& url)>;

    std::string toMarkdown(std::string_view html, const Rewrite& rewrite = {});
    std::string decode(std::string_view text);
    std::string plain(std::string_view html);  // one-line text, for titles and previews

    // Canvas file IDs referenced by /files/<id> links on the Canvas host.
    std::vector<int64_t> canvasFiles(std::string_view html, std::string_view host);

    struct Form {
        std::string action;
        std::vector<std::pair<std::string, std::string>> fields;
    };
    std::optional<Form> firstForm(std::string_view html);
}
