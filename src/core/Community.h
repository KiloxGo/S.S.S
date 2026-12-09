#pragma once

#include "core/Http.h"

namespace sss {

    // 选课社区 course.sjtu.plus: email/password login keeps a Django session cookie.
    class Reviews {
    public:
        static constexpr const char* HOST = "https://course.sjtu.plus";

        Reviews();
        Result<Ok> login(const std::string& account, const std::string& password);
        bool signedIn();
        Result<json> search(const std::string& query);  // matches course codes and names
        Result<json> course(int64_t id);
        Result<json> reviews(int64_t id);

        Http http;
    };

    // 传承交大 share.dyweb.sjtu.cn: token from the site's localStorage, sent as the Auth header.
    class Share {
    public:
        static constexpr const char* HOST = "https://api-v2.share.dyweb.sjtu.cn";

        explicit Share(const std::string& token);
        Result<json> search(const std::string& code);
        Result<json> course(int64_t id);
        Result<json> materials(int64_t course);
        // Re-checks that the material is free right before the site's "purchase" call, then returns a URL.
        Result<std::string> freeDownload(int64_t material);

        Http http;

    private:
        Result<json> call(const std::string& method, const std::string& path, const json& body = nullptr);
    };

    bool freeMaterial(const json& material);
    std::string normalizedCode(std::string_view code);
    std::string normalizedName(std::string_view name);  // "自动控制原理（B类）" == "自动控制原理B"
}
