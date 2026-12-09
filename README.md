# S.S.S

**SJTU Study Stack** —— 把一门课的全部资料堆成一个会自己长大的本地知识库。

SSS 从 Canvas、课堂录播、选课社区和传承交大收集课程资料，整理成普通文件夹：课件按教师的目录结构存放，单元按周次排好，作业带着题面和你的提交，录播变成带时间戳的讲稿。之后每次同步只拿新增和更新的内容，并记下这一周课程推进了什么。人用桌面应用浏览，AI 通过 MCP 和 Skill 读取、检查和更新同一个文件夹。

## 功能

- **文件管理器式浏览**：按课程、目录浏览，新内容带“新”标记；一键打开文件、在资源管理器中显示、复制路径。
- **完整的 Canvas 内容**：文件、单元（含只挂在单元里的课件）、页面、作业（题面、附件、我的提交、分数）、公告、课程大纲。
- **录播讲稿**：Canvas 课堂录播的自动字幕，按分钟分段并标注时间戳。
- **课程评价**：选课社区评价单独成页，本班老师优先；账号密码登录，登录状态过期自动续上。
- **往届资料**：传承交大 0 积分资料自动下载并解压（可选）。
- **跟进课程进度**：检查更新只联网比对、不下载；同步后写入更新记录，总览页汇总即将截止的作业和最近更新。
- **凭据持久化**：Canvas 令牌、选课社区账号、传承交大 token 加密保存在本机（Windows 使用 DPAPI）。
- **自定义知识库位置**，浅色/深色主题、强调色和界面缩放。
- **给 AI 用**：`sss-cli mcp` 是 MCP 服务器；`skill/sss-course` 是配套 Skill。

## 下载与构建

[Actions](../../actions/workflows/build.yml) 里有 Windows 和 macOS 的构建产物。从源码构建需要 CMake 3.25+ 和 C++20 编译器，依赖（libcurl、nlohmann/json、SDL3）由 CMake 自动下载：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Windows 上用 Visual Studio 2022 生成器即可（`-G "Visual Studio 17 2022" -A x64`）。产物是 `sss`（桌面应用）、`sss-cli`（命令行与 MCP）和 `skill/` 目录，三者放在一起分发。Linux 需要系统的 X11/Wayland 与 OpenGL 开发包供 SDL3 使用，有 libcurl 开发包时会直接使用系统版本。

## 使用

1. 在“账号”里填 Canvas 访问令牌（Canvas → 账户 → 设置 → 新建访问许可证）。选课社区和传承交大可选。
2. 在侧边栏“添加课程”，勾选本学期的课，添加后自动同步。
3. 之后随时“检查更新”或“同步”。总览页显示即将截止的作业和所有课程的最近更新。

## 知识库结构

```
<知识库>/
  README.md                       所有课程的索引
  2025-2026-1/
    AU3301-自动控制原理B/
      README.md                   课程概览：教师、目录说明、待完成作业、最近更新
      CHANGES.md                  更新记录
      课程大纲.md
      课件/第一章 绪论/…            Canvas 文件，保持原目录
      单元/02 第一周/README.md      单元条目清单，链接到对应文件
      作业/作业1/题目.md            截止时间、分值、提交状态、题面；附件与 我的提交/
      公告/2025-10-20 期中考试通知.md
      页面/…
      录播/第01讲 2025-09-08 ….md   **[分:秒]** 分段的讲稿
      评价/选课社区.md
      往届/…
      笔记/                        你和 AI 的空间，SSS 不会改动
      .sss/                        manifest、进度、更新记录、评价数据
```

同步规则：同一条平台内容永远对应同一个文件；内容变化时更新文件并记为“更新”，平台删除时记为“移除”但保留本地文件；不会覆盖不属于 SSS 的文件，也不会碰 `笔记/`。

## 给 AI 使用

把 `sss-cli` 注册为 MCP 服务器（应用的“设置 → AI 助手”里可以一键复制带完整路径的配置）：

```json
{
  "mcpServers": {
    "sss": { "command": "/path/to/sss-cli", "args": ["mcp"] }
  }
}
```

工具：`sss_courses`（课程与目录）、`sss_check`（检查新内容）、`sss_sync`（同步）、`sss_changes`（更新记录）、`sss_progress`（作业与进度）。没有 MCP 时，同样的功能可以直接用命令行：`sss-cli courses | check | sync | changes | progress`。

`skill/sss-course/SKILL.md` 说明了目录约定和工作方式，可以在设置里一键安装到 `~/.claude/skills/`。

## 代码结构

参照 [b-music](https://github.com/KiloxGo/b-music) 的技术栈：C++20、Dear ImGui + FreeType + OpenGL，Windows 上是 Win32 自绘无边框窗口，macOS/Linux 用 SDL3。

```
src/core/   平台客户端与知识库同步，不依赖界面
  Http        libcurl 会话；手动跟随重定向，令牌不会发给其他域名
  Canvas      Canvas API 与录播 LTI
  Community   选课社区、传承交大
  Html        HTML → Markdown
  Sync        清单比对：检查 / 同步 / 更新记录
  Library     设置、凭据、课程列表
  Api         CLI 与 MCP 共用的操作
src/app/    Service：后台线程执行网络任务，结果回到 UI 线程
src/ui/     设计系统（Ui）、窗口壳（Win32 / SDL3）、各页面
src/cli/    sss-cli 与 MCP 服务器
skill/      给 AI 的 Skill
tests/      core 的单元测试
```

---

*Made for SJTU students. Not affiliated with Shanghai Jiao Tong University.*
