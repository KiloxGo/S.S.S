#include "core/Canvas.h"
#include "core/Community.h"
#include "core/Html.h"
#include "core/Library.h"

#include <cstdio>

using namespace sss;

namespace {
    int failures = 0;

    void expect(bool ok, const std::string& what, const std::string& got = "") {
        if (!ok) {
            failures++;
            std::printf("FAIL %s\n%s\n", what.c_str(), got.c_str());
        }
    }
}

int main() {
    std::string md = html::toMarkdown(
            "<h2>第一章 &amp; 绪论</h2><p>见 <a href=\"https://oc.sjtu.edu.cn/courses/1/files/42/download\">课件</a>"
            "<script>x()</script></p><ul><li>一</li><li>二<ul><li>深</li></ul></li></ul>"
            "<table><tr><th>周</th><th>内容</th></tr><tr><td>1</td><td>引言</td></tr></table>",
            [](const std::string& url) { return contains(url, "/files/42") ? std::string("<课件/a b.pdf>") : ""; });
    expect(contains(md, "## 第一章 & 绪论"), "heading", md);
    expect(contains(md, "[课件](<课件/a b.pdf>)"), "rewritten link", md);
    expect(!contains(md, "x()"), "script dropped", md);
    expect(contains(md, "- 一\n- 二\n  - 深"), "nested list", md);
    expect(contains(md, "| 周 | 内容 |\n| --- | --- |\n| 1 | 引言 |"), "table", md);

    auto ids = html::canvasFiles("<a href='/courses/9/files/7?wrap=1'>a</a><img src=\"https://x.com/files/8\">",
                                 "oc.sjtu.edu.cn");
    expect(ids.size() == 1 && ids[0] == 7, "canvas file ids");

    auto form = html::firstForm("<form action=\"/go\" method=post><input name=a value='1'><input name=b></form>");
    expect(form && form->action == "/go" && form->fields.size() == 2, "form");

    expect(safeName("a/b:c?.") == "a-b_c_", "safe name", safeName("a/b:c?."));
    expect(safeName("con.txt") == "_con.txt", "reserved name");
    expect(safeName("自动控制原理", 4) == "自动控制", "utf8 cut", safeName("自动控制原理", 4));

    expect(courseCode(json{{"course_code", "(2025-2026-1)-AU3301-1-自动控制原理B"}, {"id", 3}}) == "AU3301", "code");
    expect(freeMaterial(json{{"points", "0"}}) && !freeMaterial(json{{"points", "0.5"}}) &&
                   !freeMaterial(json{{"points", true}}) && !freeMaterial(json::object()),
           "free material");

    expect(isoSeconds("2025-09-01T00:00:00Z") == 1756684800, "iso utc");
    expect(isoSeconds("2025-09-01T08:00:00+08:00") == 1756684800, "iso offset");

    json canvas = json::array({
            {{"id", 1}, {"name", "自动控制原理B"}, {"course_code", "(2025-2026-1)-AU3301-1-自动控制原理B"},
             {"term", {{"name", "2025-2026-1"}}}, {"teachers", {{{"display_name", "王老师"}}}}},
            {{"id", 2}, {"name", "自动控制原理B"}, {"course_code", "(2025-2026-1)-AU3301-2-自动控制原理B"},
             {"term", {{"name", "2025-2026-1"}}}, {"enrollments", {{{"type", "teacher"}}}}},
            {{"id", 3}, {"name", "自动控制原理B"}, {"course_code", "(2025-2026-1)-AU3301-3-自动控制原理B"},
             {"term", {{"name", "2025-2026-1"}}}},
    });
    std::vector<Course> grouped = Library::fromCanvas(canvas);
    expect(grouped.size() == 1 && grouped[0].canvas.size() == 2 && grouped[0].teachers().size() == 1, "group");
    expect(grouped[0].folder == "2025-2026-1/AU3301-自动控制原理B", "folder", grouped[0].folder);

    std::printf(failures == 0 ? "all tests passed\n" : "%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
