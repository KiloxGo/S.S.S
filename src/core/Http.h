#pragma once

#include "core/Base.h"

#include <atomic>
#include <functional>
#include <map>

namespace sss {

    // One libcurl session (cookie jar included) bound to an origin. Headers given here are sent only
    // to that origin: redirects are followed by hand so tokens never leak to file CDNs or LTI hosts.
    class Http {
    public:
        struct Response {
            long status = 0;
            std::string url;
            std::string body;
            std::map<std::string, std::string> headers;  // lower-case names
        };
        using Progress = std::function<void(int64_t done, int64_t total)>;

        explicit Http(std::string origin, std::vector<std::string> headers = {});
        ~Http();
        Http(const Http&) = delete;
        Http& operator=(const Http&) = delete;

        std::string absolute(std::string_view pathOrUrl) const;
        Result<Response> send(std::string method, std::string url, std::string body = "",
                              std::string contentType = "", std::vector<std::string> extra = {});
        Result<json> get(std::string url);
        Result<json> post(std::string url, const json& body);
        // All items of a Canvas-style list that pages with Link: rel="next".
        Result<json> pages(std::string url);
        Result<int64_t> download(std::string url, const fs::path& to, const Progress& progress = {});

        std::vector<std::string> cookies();
        void setCookies(const std::vector<std::string>& lines);

        std::atomic<bool>* cancel = nullptr;
        double delay = 0.05;  // seconds between requests; be polite to campus servers

    private:
        Result<Response> once(const std::string& method, const std::string& url, const std::string& body,
                              const std::string& contentType, bool scoped, std::FILE* sink, const Progress& progress,
                              const std::vector<std::string>& extra = {});

        void* curl = nullptr;
        std::string origin;
        std::vector<std::string> headers;
    };

    std::string originOf(std::string_view url);
    std::string describe(std::string_view url);  // host + path, never the query (signed URLs)
}
