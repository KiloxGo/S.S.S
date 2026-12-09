#include "app/Service.h"

namespace app {

    Service::Service() : settings(Settings::load()), credentials(Credentials::load()), library(settings.dataRoot) {
        library.load();
    }

    Service::~Service() {
        stop = true;
        for (std::thread& t : threads) {
            if (t.joinable()) t.join();
        }
    }

    void Service::post(std::function<void()> onUiThread) {
        {
            std::lock_guard guard(lock);
            inbox.push_back(std::move(onUiThread));
        }
        if (wake) wake();
    }

    void Service::poll() {
        std::vector<std::function<void()>> due;
        {
            std::lock_guard guard(lock);
            due.swap(inbox);
        }
        for (auto& fn : due) fn();
    }

    void Service::background(std::function<void()> work) {
        std::erase_if(threads, [](std::thread& t) {
            return !t.joinable();
        });
        threads.emplace_back(std::move(work));
    }

    CourseView& Service::view(const Course& course) {
        auto it = views.find(course.id);
        if (it != views.end()) return it->second;
        CourseView& v = views[course.id];
        fs::path d = dir(course);
        v.progress = readProgress(d);
        v.reviews = readReviews(d);
        v.changes = readChanges(d, 300);
        return v;
    }

    void Service::forget(const std::string& courseId) {
        views.erase(courseId);
    }

    Activity Service::activity() {
        std::lock_guard guard(lock);
        return current;
    }

    void Service::cancel() {
        stop = true;
    }

    void Service::update(std::vector<std::string> ids, bool apply) {
        if (updating.exchange(true)) return;
        if (ids.empty()) {
            for (const Course& c : library.courses) ids.push_back(c.id);
        }
        std::vector<Course> courses;
        for (const std::string& id : ids) {
            for (const Course& c : library.courses) {
                if (c.id == id) courses.push_back(c);
            }
        }
        stop = false;
        {
            std::lock_guard guard(lock);
            current = {true, !apply, "", {"准备中", 0, 0}};
        }
        Credentials creds = credentials;
        SyncOptions options = SyncOptions::from(settings);
        fs::path root = library.root;
        background([this, courses, creds, options, root, apply]() mutable {
            Library paths(root);
            for (const Course& course : courses) {
                if (stop) break;
                {
                    std::lock_guard guard(lock);
                    current.course = course.code + " " + course.name;
                    current.progress = {apply ? "同步中" : "检查中", 0, 0};
                }
                if (wake) wake();
                Sync sync(course, paths.dir(course), creds, options);
                sync.cancel = &stop;
                sync.onProgress = [this](const SyncProgress& p) {
                    {
                        std::lock_guard guard(lock);
                        current.progress = p;
                    }
                    if (wake) wake();
                };
                SyncReport report = apply ? sync.run() : sync.check();
                std::string id = course.id;
                post([this, id, report, creds, apply] {
                    if (report.credentialsChanged) {
                        credentials.reviewsCookies = creds.reviewsCookies;
                        credentials.save();
                    }
                    for (Course& c : library.courses) {
                        if (c.id != id) continue;
                        if (apply && !report.cancelled) {
                            c.lastSync = nowIso();
                            library.save();
                        }
                        views.erase(id);
                        CourseView& v = view(c);
                        v.pending = apply ? std::vector<Change>{} : report.changes;
                        if (!notify) break;
                        std::string name = c.code + " " + c.name;
                        for (const std::string& note : report.notes) notify(name + "：" + note, false);
                        if (report.cancelled) {
                            notify(name + "：已取消", false);
                        } else if (!report.errors.empty()) {
                            notify(name + "：" + report.errors.front() +
                                           (report.errors.size() > 1 ? "（另有 " + std::to_string(report.errors.size() - 1) + " 个问题）" : ""),
                                   true);
                        } else if (report.changes.empty()) {
                            notify(name + (apply ? "：已是最新" : "：没有新内容"), false);
                        } else {
                            notify(name + (apply ? "：同步了 " : "：有 ") + std::to_string(report.changes.size()) +
                                           (apply ? " 项变化" : " 项新内容可同步"),
                                   false);
                        }
                    }
                });
            }
            {
                std::lock_guard guard(lock);
                current = {};
            }
            updating = false;
            if (wake) wake();
        });
    }

    void Service::setDataRoot(const fs::path& root) {
        settings.dataRoot = root;
        settings.save();
        library = Library(root);
        library.load();
        views.clear();
    }
}
