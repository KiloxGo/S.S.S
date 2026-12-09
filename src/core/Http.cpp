#include "core/Http.h"

#include <curl/curl.h>

#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <mutex>
#include <thread>

namespace sss {

    namespace {
        struct Transfer {
            std::string* body = nullptr;
            std::FILE* sink = nullptr;
            std::map<std::string, std::string>* headers = nullptr;
            const Http::Progress* progress = nullptr;
            std::atomic<bool>* cancel = nullptr;
            long status = 0;
            int64_t written = 0;
            bool failed = false;
        };

        bool redirect(long status) {
            return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
        }

        size_t onHeader(char* data, size_t size, size_t count, void* user) {
            auto* t = (Transfer*) user;
            std::string line(data, size * count);
            if (line.rfind("HTTP/", 0) == 0) {
                t->headers->clear();
                size_t space = line.find(' ');
                t->status = space == std::string::npos ? 0 : std::atol(line.c_str() + space + 1);
            } else if (size_t colon = line.find(':'); colon != std::string::npos) {
                (*t->headers)[lower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
            }
            return size * count;
        }

        size_t onBody(char* data, size_t size, size_t count, void* user) {
            auto* t = (Transfer*) user;
            size_t n = size * count;
            if (redirect(t->status)) return n;
            if (t->sink != nullptr && t->status >= 200 && t->status < 300) {
                if (std::fwrite(data, 1, n, t->sink) != n) {
                    t->failed = true;
                    return 0;
                }
                t->written += (int64_t) n;
            } else if (t->body->size() < 64u << 20) {
                t->body->append(data, n);
            }
            return n;
        }

        int onProgress(void* user, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) {
            auto* t = (Transfer*) user;
            if (t->cancel != nullptr && t->cancel->load()) return 1;
            if (t->progress != nullptr && *t->progress && t->sink != nullptr) (*t->progress)(now, total);
            return 0;
        }

        std::once_flag curlInit;
    }

    std::string originOf(std::string_view url) {
        size_t scheme = url.find("://");
        if (scheme == std::string_view::npos) return "";
        size_t end = url.find_first_of("/?#", scheme + 3);
        return lower(url.substr(0, end));
    }

    std::string describe(std::string_view url) {
        size_t scheme = url.find("://");
        std::string_view rest = scheme == std::string_view::npos ? url : url.substr(scheme + 3);
        return std::string(rest.substr(0, rest.find_first_of("?#")));
    }

    Http::Http(std::string originUrl, std::vector<std::string> scopedHeaders)
        : origin(lower(originUrl)), headers(std::move(scopedHeaders)) {
        std::call_once(curlInit, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
        curl = curl_easy_init();
        curl_easy_setopt(curl, CURLOPT_COOKIEFILE, "");
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "SSS/" SSS_VERSION " (SJTU study archive)");
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
        curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
#ifdef _WIN32
        curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, (long) CURLSSLOPT_NATIVE_CA);
#endif
        if (const char* ca = std::getenv("SSS_CA_BUNDLE")) curl_easy_setopt(curl, CURLOPT_CAINFO, ca);  // TLS-inspecting proxies
    }

    Http::~Http() {
        curl_easy_cleanup((CURL*) curl);
    }

    std::string Http::absolute(std::string_view pathOrUrl) const {
        if (pathOrUrl.find("://") != std::string_view::npos) return std::string(pathOrUrl);
        return origin + (pathOrUrl.starts_with('/') ? "" : "/") + std::string(pathOrUrl);
    }

    Result<Http::Response> Http::once(const std::string& method, const std::string& url, const std::string& body,
                                      const std::string& contentType, bool scoped, std::FILE* sink,
                                      const Progress& progress, const std::vector<std::string>& extra) {
        CURL* c = (CURL*) curl;
        Response response;
        Transfer t;
        t.body = &response.body;
        t.sink = sink;
        t.headers = &response.headers;
        t.progress = &progress;
        t.cancel = cancel;

        curl_slist* list = nullptr;
        if (scoped) {
            for (const std::string& h : headers) list = curl_slist_append(list, h.c_str());
            for (const std::string& h : extra) list = curl_slist_append(list, h.c_str());
        }
        if (!contentType.empty()) list = curl_slist_append(list, ("Content-Type: " + contentType).c_str());
        list = curl_slist_append(list, "Accept: application/json, text/html;q=0.9, */*;q=0.8");

        curl_easy_setopt(c, CURLOPT_URL, url.c_str());
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, list);
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
        curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, onHeader);
        curl_easy_setopt(c, CURLOPT_HEADERDATA, &t);
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onBody);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &t);
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, onProgress);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, &t);
        curl_easy_setopt(c, CURLOPT_TIMEOUT, sink != nullptr ? 0L : 120L);
        if (method == "GET") {
            curl_easy_setopt(c, CURLOPT_HTTPGET, 1L);
        } else {
            curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, method == "POST" ? nullptr : method.c_str());
            curl_easy_setopt(c, CURLOPT_POST, 1L);
            curl_easy_setopt(c, CURLOPT_POSTFIELDS, body.c_str());
            curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long) body.size());
        }
        CURLcode code = curl_easy_perform(c);
        curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, nullptr);
        curl_slist_free_all(list);
        if (code == CURLE_ABORTED_BY_CALLBACK) return Error{"已取消"};
        if (t.failed) return Error{"写入文件失败（磁盘已满或没有权限？）"};
        if (code != CURLE_OK) return Error{std::string("网络错误：") + curl_easy_strerror(code) + " · " + describe(url)};
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &response.status);
        response.url = url;
        return response;
    }

    Result<Http::Response> Http::send(std::string method, std::string url, std::string body,
                                      std::string contentType, std::vector<std::string> extra) {
        url = absolute(url);
        bool scoped = originOf(url) == origin;
        for (int hop = 0; hop < 12; hop++) {
            Result<Response> r = Error{};
            for (int attempt = 0; attempt < 3; attempt++) {
                if (delay > 0) std::this_thread::sleep_for(std::chrono::duration<double>(delay));
                r = once(method, url, body, contentType, scoped, nullptr, {}, extra);
                bool retry = method == "GET" && (!r ? r.error().message != "已取消"
                                                    : r->status == 429 || r->status >= 500);
                if (!retry) break;
                std::this_thread::sleep_for(std::chrono::seconds(1 << attempt));
            }
            if (!r) return r;
            if (!redirect(r->status)) return r;
            std::string next = r->headers["location"];
            if (next.empty()) return Error{"重定向缺少目标地址", r->status};
            if (next.find("://") == std::string::npos) {
                next = next.starts_with('/') ? originOf(url) + next : url.substr(0, url.rfind('/') + 1) + next;
            }
            if (!next.starts_with("https://")) return Error{"拒绝跳转到非 HTTPS 地址"};
            if (originOf(next) != originOf(url)) scoped = false;
            if (r->status == 303 || ((r->status == 301 || r->status == 302) && method == "POST")) {
                method = "GET";
                body.clear();
                contentType.clear();
            }
            url = next;
        }
        return Error{"重定向次数过多"};
    }

    namespace {
        Error statusError(const Http::Response& r) {
            if (r.status == 401 || r.status == 403) {
                return Error{"凭据无效、过期或没有权限（HTTP " + std::to_string(r.status) + "）", r.status};
            }
            return Error{"HTTP " + std::to_string(r.status) + " · " + describe(r.url), r.status};
        }

        Result<json> parse(const Http::Response& r) {
            if (r.status < 200 || r.status >= 300) return statusError(r);
            json j = json::parse(r.body, nullptr, false);
            if (j.is_discarded()) return Error{"服务器没有返回 JSON（可能跳到了登录页）· " + describe(r.url), r.status};
            return j;
        }
    }

    Result<json> Http::get(std::string url) {
        SSS_TRY(Response r, send("GET", std::move(url)));
        return parse(r);
    }

    Result<json> Http::post(std::string url, const json& body) {
        SSS_TRY(Response r, send("POST", std::move(url), body.dump(), "application/json"));
        return parse(r);
    }

    Result<json> Http::pages(std::string url) {
        json all = json::array();
        url = absolute(url);
        for (int page = 0; page < 500 && !url.empty(); page++) {
            SSS_TRY(Response r, send("GET", url));
            SSS_TRY(json items, parse(r));
            if (!items.is_array()) return Error{"分页接口返回的不是列表 · " + describe(url)};
            for (json& item : items) all.push_back(std::move(item));
            std::string next;
            for (const std::string& part : split(r.headers["link"], ',')) {
                if (contains(part, "rel=\"next\"")) {
                    size_t a = part.find('<'), b = part.find('>');
                    if (a != std::string::npos && b > a) next = part.substr(a + 1, b - a - 1);
                }
            }
            if (!next.empty() && originOf(next) != originOf(url)) return Error{"分页链接指向了其他站点"};
            url = next;
        }
        return all;
    }

    Result<int64_t> Http::download(std::string url, const fs::path& to, const Progress& progress) {
        url = absolute(url);
        std::error_code ec;
        fs::create_directories(to.parent_path(), ec);
        fs::path part = to;
        part += ".part";
        bool scoped = originOf(url) == origin;
        std::string method = "GET";
        for (int hop = 0; hop < 12; hop++) {
#ifdef _WIN32
            std::FILE* file = _wfopen(part.c_str(), L"wb");
#else
            std::FILE* file = std::fopen(part.c_str(), "wb");
#endif
            if (file == nullptr) return Error{"无法写入 " + fromPath(to)};
            Result<Response> r = once(method, url, "", "", scoped, file, progress);
            std::fclose(file);
            if (!r || !redirect(r->status)) {
                if (r && r->status >= 200 && r->status < 300) {
                    std::string type = r->headers["content-type"];
                    std::string ext = lower(fromPath(to.extension()));
                    if (contains(type, "text/html") && ext != ".html" && ext != ".htm") {
                        fs::remove(part, ec);
                        return Error{"下载得到的是网页而不是文件（可能需要重新登录）"};
                    }
                    int64_t size = (int64_t) fs::file_size(part, ec);
                    fs::rename(part, to, ec);
                    if (ec) {
                        fs::remove(to, ec);
                        fs::rename(part, to, ec);
                    }
                    if (ec) return Error{"无法替换 " + fromPath(to) + "（文件正被打开？）"};
                    return size;
                }
                fs::remove(part, ec);
                if (!r) return r.error();
                return statusError(*r);
            }
            std::string next = r->headers["location"];
            if (next.find("://") == std::string::npos) next = originOf(url) + next;
            if (!next.starts_with("https://")) return Error{"拒绝跳转到非 HTTPS 地址"};
            if (originOf(next) != originOf(url)) scoped = false;
            url = next;
        }
        return Error{"重定向次数过多"};
    }

    std::vector<std::string> Http::cookies() {
        std::vector<std::string> lines;
        curl_slist* list = nullptr;
        if (curl_easy_getinfo((CURL*) curl, CURLINFO_COOKIELIST, &list) == CURLE_OK) {
            for (curl_slist* at = list; at != nullptr; at = at->next) lines.emplace_back(at->data);
            curl_slist_free_all(list);
        }
        return lines;
    }

    void Http::setCookies(const std::vector<std::string>& lines) {
        for (const std::string& line : lines) curl_easy_setopt((CURL*) curl, CURLOPT_COOKIELIST, line.c_str());
    }
}
