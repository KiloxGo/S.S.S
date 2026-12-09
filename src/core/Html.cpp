#include "core/Html.h"

#include <regex>

namespace sss::html {

    namespace {
        void appendUtf8(std::string& out, uint32_t cp) {
            if (cp < 0x80) {
                out += (char) cp;
            } else if (cp < 0x800) {
                out += (char) (0xC0 | (cp >> 6));
                out += (char) (0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                out += (char) (0xE0 | (cp >> 12));
                out += (char) (0x80 | ((cp >> 6) & 0x3F));
                out += (char) (0x80 | (cp & 0x3F));
            } else {
                out += (char) (0xF0 | (cp >> 18));
                out += (char) (0x80 | ((cp >> 12) & 0x3F));
                out += (char) (0x80 | ((cp >> 6) & 0x3F));
                out += (char) (0x80 | (cp & 0x3F));
            }
        }

        struct Tag {
            std::string name;
            bool closing = false;
            bool selfClosing = false;
            std::vector<std::pair<std::string, std::string>> attrs;
            std::string attr(std::string_view key) const {
                for (const auto& [k, v] : attrs) {
                    if (k == key) return v;
                }
                return "";
            }
        };

        Tag parseTag(std::string_view s) {
            Tag tag;
            size_t i = 0;
            if (i < s.size() && s[i] == '/') {
                tag.closing = true;
                i++;
            }
            while (i < s.size() && !isspace((unsigned char) s[i]) && s[i] != '/') tag.name += (char) tolower(s[i++]);
            while (i < s.size()) {
                while (i < s.size() && (isspace((unsigned char) s[i]) || s[i] == '/')) {
                    if (s[i] == '/') tag.selfClosing = true;
                    i++;
                }
                std::string key;
                while (i < s.size() && !isspace((unsigned char) s[i]) && s[i] != '=' && s[i] != '/') {
                    key += (char) tolower(s[i++]);
                }
                if (key.empty()) break;
                std::string value;
                while (i < s.size() && isspace((unsigned char) s[i])) i++;
                if (i < s.size() && s[i] == '=') {
                    i++;
                    while (i < s.size() && isspace((unsigned char) s[i])) i++;
                    if (i < s.size() && (s[i] == '"' || s[i] == '\'')) {
                        char quote = s[i++];
                        size_t end = s.find(quote, i);
                        if (end == std::string_view::npos) end = s.size();
                        value = s.substr(i, end - i);
                        i = end + 1;
                    } else {
                        while (i < s.size() && !isspace((unsigned char) s[i])) value += s[i++];
                    }
                }
                tag.attrs.emplace_back(key, decode(value));
            }
            return tag;
        }

        // Calls onText/onTag for each piece of the document, skipping comments.
        template <class OnText, class OnTag>
        void scan(std::string_view html, OnText onText, OnTag onTag) {
            size_t i = 0;
            while (i < html.size()) {
                size_t lt = html.find('<', i);
                if (lt == std::string_view::npos) {
                    onText(html.substr(i));
                    return;
                }
                if (lt > i) onText(html.substr(i, lt - i));
                if (html.substr(lt, 4) == "<!--") {
                    size_t end = html.find("-->", lt);
                    i = end == std::string_view::npos ? html.size() : end + 3;
                    continue;
                }
                size_t gt = html.find('>', lt);
                if (gt == std::string_view::npos) return;
                onTag(parseTag(html.substr(lt + 1, gt - lt - 1)));
                i = gt + 1;
            }
        }

        class Converter {
        public:
            explicit Converter(const Rewrite& rewrite) : rewrite(rewrite) {}

            void text(std::string_view raw) {
                if (skip > 0) return;
                std::string t = decode(raw);
                if (pre > 0) {
                    *sink += t;
                    return;
                }
                std::string collapsed;
                for (char c : t) {
                    bool space = c == ' ' || c == '\n' || c == '\r' || c == '\t';
                    if (space) {
                        if (!collapsed.empty() && collapsed.back() != ' ') collapsed += ' ';
                        if (collapsed.empty() && !sink->empty() && sink->back() != ' ' && sink->back() != '\n') {
                            collapsed += ' ';
                        }
                    } else {
                        collapsed += c;
                    }
                }
                *sink += collapsed;
            }

            void tag(const Tag& t) {
                const std::string& n = t.name;
                if (n == "script" || n == "style" || n == "head" || n == "title" || n == "noscript") {
                    skip += t.closing ? -1 : 1;
                    skip = std::max(skip, 0);
                    return;
                }
                if (skip > 0) return;
                if (n.size() == 2 && n[0] == 'h' && n[1] >= '1' && n[1] <= '6') {
                    block();
                    if (!t.closing) *sink += std::string(n[1] - '0', '#') + " ";
                } else if (n == "p" || n == "div" || n == "section" || n == "article" || n == "header" ||
                           n == "footer" || n == "figure" || n == "dl") {
                    block();
                } else if (n == "br") {
                    *sink += pre > 0 ? "\n" : "  \n" + indent();
                } else if (n == "hr") {
                    block();
                    *sink += "---";
                    block();
                } else if (n == "strong" || n == "b") {
                    *sink += "**";
                } else if (n == "em" || n == "i") {
                    *sink += "*";
                } else if (n == "code" && pre == 0) {
                    *sink += "`";
                } else if (n == "pre") {
                    block();
                    *sink += t.closing ? "```" : "```\n";
                    pre += t.closing ? -1 : 1;
                    if (t.closing) block();
                } else if (n == "blockquote") {
                    block();
                    if (!t.closing) *sink += "> ";
                } else if (n == "a") {
                    if (!t.closing) {
                        links.push_back(link(t.attr("href")));
                        if (!links.back().empty()) *sink += "[";
                    } else if (!links.empty()) {
                        if (!links.back().empty()) *sink += "](" + links.back() + ")";
                        links.pop_back();
                    }
                } else if (n == "img" && !t.closing) {
                    std::string src = link(t.attr("src"));
                    if (!src.empty()) *sink += "![" + t.attr("alt") + "](" + src + ")";
                } else if (n == "iframe" && !t.closing) {
                    std::string src = link(t.attr("src"));
                    if (!src.empty()) *sink += "[嵌入内容](" + src + ")";
                } else if (n == "ul" || n == "ol") {
                    if (t.closing) {
                        if (!lists.empty()) lists.pop_back();
                        if (lists.empty()) block();
                    } else {
                        if (lists.empty()) block();
                        lists.push_back(n == "ol" ? 1 : 0);
                    }
                } else if (n == "li" && !t.closing) {
                    newline();
                    *sink += indent(1);
                    if (!lists.empty() && lists.back() > 0) {
                        *sink += std::to_string(lists.back()++) + ". ";
                    } else {
                        *sink += "- ";
                    }
                } else if (n == "table") {
                    if (t.closing) {
                        flushTable();
                    } else {
                        block();
                        rows.clear();
                    }
                } else if (n == "tr") {
                    if (!t.closing) rows.emplace_back();
                } else if (n == "td" || n == "th") {
                    if (rows.empty()) rows.emplace_back();
                    if (!t.closing) {
                        rows.back().emplace_back();
                        sink = &rows.back().back();
                    } else {
                        sink = &out;
                    }
                }
            }

            std::string finish() {
                flushTable();
                std::string clean;
                int blank = 0;
                for (const std::string& line : split(out, '\n')) {
                    std::string l = line;
                    while (!l.empty() && l.back() == ' ' && !l.ends_with("  ")) l.pop_back();
                    if (trim(l).empty()) {
                        if (++blank > 1) continue;
                        l.clear();
                    } else {
                        blank = 0;
                    }
                    clean += l + "\n";
                }
                return trim(clean);
            }

        private:
            std::string link(const std::string& url) {
                if (url.empty() || url.starts_with("javascript:") || url.starts_with("data:")) return "";
                if (rewrite) {
                    std::string local = rewrite(url);
                    if (!local.empty()) return local;
                }
                return url.find(' ') == std::string::npos ? url : "<" + url + ">";
            }

            std::string indent(int extra = 0) const {
                return std::string(std::max(0, (int) lists.size() - 1 + extra - 1) * 2, ' ');
            }

            void newline() {
                if (!sink->empty() && sink->back() != '\n') *sink += "\n";
            }

            void block() {
                if (sink != &out) {
                    *sink += " ";
                    return;
                }
                newline();
                if (!out.empty() && !out.ends_with("\n\n")) out += "\n";
            }

            void flushTable() {
                sink = &out;
                if (rows.empty()) return;
                size_t columns = 0;
                for (const auto& row : rows) columns = std::max(columns, row.size());
                if (columns == 0) {
                    rows.clear();
                    return;
                }
                newline();
                for (size_t r = 0; r < rows.size(); r++) {
                    out += "|";
                    for (size_t c = 0; c < columns; c++) {
                        std::string cell = c < rows[r].size() ? trim(rows[r][c]) : "";
                        out += " " + replaceAll(replaceAll(cell, "\n", " "), "|", "\\|") + " |";
                    }
                    out += "\n";
                    if (r == 0) {
                        out += "|";
                        for (size_t c = 0; c < columns; c++) out += " --- |";
                        out += "\n";
                    }
                }
                out += "\n";
                rows.clear();
            }

            const Rewrite& rewrite;
            std::string out;
            std::string* sink = &out;
            std::vector<int> lists;
            std::vector<std::string> links;
            std::vector<std::vector<std::string>> rows;
            int pre = 0;
            int skip = 0;
        };
    }

    std::string decode(std::string_view text) {
        std::string out;
        out.reserve(text.size());
        for (size_t i = 0; i < text.size(); i++) {
            if (text[i] != '&') {
                out += text[i];
                continue;
            }
            size_t end = text.find(';', i);
            if (end == std::string_view::npos || end - i > 10) {
                out += '&';
                continue;
            }
            std::string_view name = text.substr(i + 1, end - i - 1);
            uint32_t cp = 0;
            if (name.starts_with("#x") || name.starts_with("#X")) {
                cp = (uint32_t) std::strtoul(std::string(name.substr(2)).c_str(), nullptr, 16);
            } else if (name.starts_with("#")) {
                cp = (uint32_t) std::strtoul(std::string(name.substr(1)).c_str(), nullptr, 10);
            } else {
                static const std::pair<const char*, uint32_t> named[] = {
                        {"amp", '&'},       {"lt", '<'},        {"gt", '>'},         {"quot", '"'},
                        {"apos", '\''},     {"nbsp", ' '},      {"ldquo", 0x201C},   {"rdquo", 0x201D},
                        {"lsquo", 0x2018},  {"rsquo", 0x2019},  {"hellip", 0x2026},  {"mdash", 0x2014},
                        {"ndash", 0x2013},  {"middot", 0xB7},   {"times", 0xD7},     {"divide", 0xF7},
                        {"le", 0x2264},     {"ge", 0x2265},     {"ne", 0x2260},      {"plusmn", 0xB1},
                        {"deg", 0xB0},      {"copy", 0xA9},     {"alpha", 0x3B1},    {"beta", 0x3B2},
                        {"omega", 0x3C9},   {"pi", 0x3C0},      {"rarr", 0x2192},    {"larr", 0x2190}};
                for (const auto& [key, value] : named) {
                    if (name == key) cp = value;
                }
            }
            if (cp == 0) {
                out += '&';
                continue;
            }
            appendUtf8(out, cp);
            i = end;
        }
        return out;
    }

    std::string toMarkdown(std::string_view html, const Rewrite& rewrite) {
        Converter converter(rewrite);
        scan(html, [&](std::string_view t) { converter.text(t); }, [&](const Tag& t) { converter.tag(t); });
        return converter.finish();
    }

    std::string plain(std::string_view html) {
        std::string out;
        int skip = 0;
        scan(
                html, [&](std::string_view t) {
                    if (skip == 0) out += decode(t);
                },
                [&](const Tag& t) {
                    if (t.name == "script" || t.name == "style") skip = std::max(0, skip + (t.closing ? -1 : 1));
                    if (t.name == "br" || t.name == "p" || t.name == "div" || t.name == "li") out += ' ';
                });
        std::string collapsed;
        for (char c : out) {
            bool space = c == ' ' || c == '\n' || c == '\r' || c == '\t';
            if (!space || (!collapsed.empty() && collapsed.back() != ' ')) collapsed += space ? ' ' : c;
        }
        return trim(collapsed);
    }

    std::vector<int64_t> canvasFiles(std::string_view html, std::string_view host) {
        std::vector<int64_t> ids;
        static const std::regex pattern(R"re((?:href|src)\s*=\s*["']([^"']*/files/(\d+)[^"']*)["'])re",
                                        std::regex::icase);
        std::string text(html);
        for (std::sregex_iterator it(text.begin(), text.end(), pattern), end; it != end; ++it) {
            std::string url = (*it)[1];
            if (url.find("://") != std::string::npos && !contains(lower(url), lower(host))) continue;
            int64_t id = std::stoll((*it)[2]);
            if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
        }
        return ids;
    }

    std::optional<Form> firstForm(std::string_view html) {
        std::optional<Form> form;
        bool inside = false;
        scan(
                html, [](std::string_view) {},
                [&](const Tag& t) {
                    if (t.name == "form" && !t.closing && !form) {
                        form = Form{t.attr("action"), {}};
                        inside = true;
                    } else if (t.name == "form" && t.closing) {
                        inside = false;
                    } else if (inside && t.name == "input" && !t.attr("name").empty()) {
                        form->fields.emplace_back(t.attr("name"), t.attr("value"));
                    }
                });
        return form;
    }
}
