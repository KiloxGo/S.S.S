#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace sss {

    namespace fs = std::filesystem;
    using json = nlohmann::json;

    struct Error {
        std::string message;
        long status = 0;
        bool auth() const { return status == 401 || status == 403; }
    };

    template <class T>
    class Result {
    public:
        Result(T value) : data(std::move(value)) {}
        Result(Error error) : data(std::move(error)) {}
        explicit operator bool() const { return data.index() == 0; }
        T& operator*() { return std::get<0>(data); }
        const T& operator*() const { return std::get<0>(data); }
        T* operator->() { return &std::get<0>(data); }
        const T* operator->() const { return &std::get<0>(data); }
        const Error& error() const { return std::get<1>(data); }

    private:
        std::variant<T, Error> data;
    };

    struct Ok {};

#define SSS_CAT2(a, b) a##b
#define SSS_CAT(a, b) SSS_CAT2(a, b)
#define SSS_TRY_IMPL(tmp, decl, expr)                                                                                  \
    auto tmp = (expr);                                                                                                 \
    if (!tmp) return tmp.error();                                                                                      \
    decl = std::move(*tmp)
#define SSS_TRY(decl, expr) SSS_TRY_IMPL(SSS_CAT(sssTry, __LINE__), decl, expr)

    // Tolerant JSON readers: platforms mix nulls, numbers and numeric strings freely.
    std::string jstr(const json& j, std::string_view key, std::string fallback = "");
    int64_t jint(const json& j, std::string_view key, int64_t fallback = 0);
    double jnum(const json& j, std::string_view key, double fallback = 0.0);
    bool jbool(const json& j, std::string_view key, bool fallback = false);
    const json& jat(const json& j, std::string_view key);

    // UTF-8 paths on every platform; generic separators in stored paths.
    fs::path toPath(std::string_view utf8);
    std::string fromPath(const fs::path& path);

    std::string safeName(std::string_view name, size_t maxChars = 80);
    std::string trim(std::string_view text);
    std::string lower(std::string_view text);
    std::vector<std::string> split(std::string_view text, char by);
    bool contains(std::string_view text, std::string_view part);
    std::string replaceAll(std::string text, std::string_view from, std::string_view to);
    std::string urlEncode(std::string_view text);
    std::string hashHex(std::string_view data);
    std::string formatBytes(int64_t bytes);

    std::string nowIso();
    std::string localDate(std::string_view iso);   // "2025-09-01"
    std::string localStamp(std::string_view iso);  // "2025-09-01 14:30"
    int64_t isoSeconds(std::string_view iso);      // seconds since epoch, 0 when unparsable

    bool writeFile(const fs::path& path, std::string_view data);  // atomic: temp + rename
    std::string readFile(const fs::path& path);
    json readJson(const fs::path& path, json fallback = json::object());
}
