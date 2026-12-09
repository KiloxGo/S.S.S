#include "core/Base.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>

namespace sss {

    const json& jat(const json& j, std::string_view key) {
        static const json empty;
        if (!j.is_object()) return empty;
        auto it = j.find(key);
        return it == j.end() ? empty : *it;
    }

    std::string jstr(const json& j, std::string_view key, std::string fallback) {
        const json& v = jat(j, key);
        if (v.is_string()) return v.get<std::string>();
        if (v.is_number_integer()) return std::to_string(v.get<int64_t>());
        if (v.is_number()) return std::to_string(v.get<double>());
        return fallback;
    }

    int64_t jint(const json& j, std::string_view key, int64_t fallback) {
        const json& v = jat(j, key);
        if (v.is_number_integer()) return v.get<int64_t>();
        if (v.is_number()) return (int64_t) v.get<double>();
        if (v.is_string()) {
            try {
                return std::stoll(v.get<std::string>());
            } catch (...) {
            }
        }
        return fallback;
    }

    double jnum(const json& j, std::string_view key, double fallback) {
        const json& v = jat(j, key);
        if (v.is_number()) return v.get<double>();
        if (v.is_string()) {
            try {
                return std::stod(v.get<std::string>());
            } catch (...) {
            }
        }
        return fallback;
    }

    bool jbool(const json& j, std::string_view key, bool fallback) {
        const json& v = jat(j, key);
        if (v.is_boolean()) return v.get<bool>();
        if (v.is_number()) return v.get<double>() != 0;
        return fallback;
    }

    fs::path toPath(std::string_view utf8) {
        return fs::path(std::u8string(utf8.begin(), utf8.end()));
    }

    std::string fromPath(const fs::path& path) {
        std::u8string text = path.generic_u8string();
        return std::string(text.begin(), text.end());
    }

    namespace {
        // Length of the UTF-8 sequence starting with this byte.
        size_t charLength(unsigned char c) {
            return c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        }
    }

    std::string safeName(std::string_view name, size_t maxChars) {
        std::string out;
        size_t chars = 0;
        for (size_t i = 0; i < name.size() && chars < maxChars;) {
            unsigned char c = (unsigned char) name[i];
            size_t n = std::min(charLength(c), name.size() - i);
            if (n == 1) {
                if (c < 0x20 || std::string_view("<>:\"/\\|?*").find((char) c) != std::string_view::npos) {
                    out += c == '/' || c == '\\' ? '-' : '_';
                } else {
                    out += (char) c;
                }
            } else {
                out.append(name.substr(i, n));
            }
            i += n;
            chars++;
        }
        std::string trimmed = trim(out);
        while (!trimmed.empty() && (trimmed.back() == '.' || trimmed.back() == ' ')) trimmed.pop_back();
        if (trimmed.empty()) return "_";
        std::string stem = lower(trimmed.substr(0, trimmed.find('.')));
        for (const char* reserved : {"con", "prn", "aux", "nul", "com1", "com2", "com3", "lpt1", "lpt2", "lpt3"}) {
            if (stem == reserved) return "_" + trimmed;
        }
        return trimmed;
    }

    std::string trim(std::string_view text) {
        size_t a = text.find_first_not_of(" \t\r\n\xC2\xA0");
        if (a == std::string_view::npos) return "";
        size_t b = text.find_last_not_of(" \t\r\n");
        return std::string(text.substr(a, b - a + 1));
    }

    std::string lower(std::string_view text) {
        std::string out(text);
        for (char& c : out) {
            if (c >= 'A' && c <= 'Z') c = (char) (c - 'A' + 'a');
        }
        return out;
    }

    std::vector<std::string> split(std::string_view text, char by) {
        std::vector<std::string> parts;
        size_t start = 0;
        while (start <= text.size()) {
            size_t end = text.find(by, start);
            if (end == std::string_view::npos) end = text.size();
            parts.emplace_back(text.substr(start, end - start));
            start = end + 1;
        }
        return parts;
    }

    bool contains(std::string_view text, std::string_view part) {
        return text.find(part) != std::string_view::npos;
    }

    std::string replaceAll(std::string text, std::string_view from, std::string_view to) {
        if (from.empty()) return text;
        for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
            text.replace(at, from.size(), to);
        }
        return text;
    }

    std::string urlEncode(std::string_view text) {
        static const char* hex = "0123456789ABCDEF";
        std::string out;
        for (unsigned char c : text) {
            if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
                out += (char) c;
            } else {
                out += '%';
                out += hex[c >> 4];
                out += hex[c & 15];
            }
        }
        return out;
    }

    std::string hashHex(std::string_view data) {
        uint64_t h = 1469598103934665603ULL;
        for (unsigned char c : data) {
            h = (h ^ c) * 1099511628211ULL;
        }
        char out[17];
        std::snprintf(out, sizeof(out), "%016llx", (unsigned long long) h);
        return out;
    }

    std::string formatBytes(int64_t bytes) {
        char out[32];
        if (bytes < 1024) {
            std::snprintf(out, sizeof(out), "%lld B", (long long) bytes);
        } else if (bytes < 1024 * 1024) {
            std::snprintf(out, sizeof(out), "%.1f KB", bytes / 1024.0);
        } else if (bytes < 1024LL * 1024 * 1024) {
            std::snprintf(out, sizeof(out), "%.1f MB", bytes / 1048576.0);
        } else {
            std::snprintf(out, sizeof(out), "%.2f GB", bytes / 1073741824.0);
        }
        return out;
    }

    namespace {
        std::tm localTm(time_t t) {
            std::tm tm{};
#ifdef _WIN32
            localtime_s(&tm, &t);
#else
            localtime_r(&t, &tm);
#endif
            return tm;
        }
    }

    std::string nowIso() {
        time_t t = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        gmtime_s(&tm, &t);
#else
        gmtime_r(&t, &tm);
#endif
        char out[32];
        std::strftime(out, sizeof(out), "%Y-%m-%dT%H:%M:%SZ", &tm);
        return out;
    }

    int64_t isoSeconds(std::string_view iso) {
        int y, mo, d, h = 0, mi = 0, s = 0;
        std::string text(iso);
        if (std::sscanf(text.c_str(), "%d-%d-%d%*c%d:%d:%d", &y, &mo, &d, &h, &mi, &s) < 3) return 0;
        std::tm tm{};
        tm.tm_year = y - 1900;
        tm.tm_mon = mo - 1;
        tm.tm_mday = d;
        tm.tm_hour = h;
        tm.tm_min = mi;
        tm.tm_sec = s;
#ifdef _WIN32
        int64_t t = _mkgmtime(&tm);
#else
        int64_t t = timegm(&tm);
#endif
        size_t tpos = text.find('T');
        size_t zone = tpos == std::string::npos ? std::string::npos : text.find_first_of("+-", tpos);
        if (zone != std::string::npos) {
            int zh = 0, zm = 0;
            std::sscanf(text.c_str() + zone + 1, "%d:%d", &zh, &zm);
            t -= (text[zone] == '-' ? -1 : 1) * (zh * 3600 + zm * 60);
        } else if (tpos != std::string::npos && text.find('Z') == std::string::npos) {
            t -= 8 * 3600;  // Zone-less SJTU timestamps are Beijing time.
        }
        return t;
    }

    std::string localDate(std::string_view iso) {
        int64_t t = isoSeconds(iso);
        if (t == 0) return std::string(iso.substr(0, 10));
        std::tm tm = localTm((time_t) t);
        char out[16];
        std::strftime(out, sizeof(out), "%Y-%m-%d", &tm);
        return out;
    }

    std::string localStamp(std::string_view iso) {
        int64_t t = isoSeconds(iso);
        if (t == 0) return std::string(iso);
        std::tm tm = localTm((time_t) t);
        char out[32];
        std::strftime(out, sizeof(out), "%Y-%m-%d %H:%M", &tm);
        return out;
    }

    bool writeFile(const fs::path& path, std::string_view data) {
        std::error_code ec;
        fs::create_directories(path.parent_path(), ec);
        fs::path temp = path;
        temp += ".part";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            if (!out) return false;
            out.write(data.data(), (std::streamsize) data.size());
            if (!out) return false;
        }
        fs::rename(temp, path, ec);
        if (ec) {
            fs::remove(path, ec);
            fs::rename(temp, path, ec);
        }
        return !ec;
    }

    std::string readFile(const fs::path& path) {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }

    json readJson(const fs::path& path, json fallback) {
        std::string text = readFile(path);
        if (text.empty()) return fallback;
        json parsed = json::parse(text, nullptr, false);
        return parsed.is_discarded() ? fallback : parsed;
    }
}
