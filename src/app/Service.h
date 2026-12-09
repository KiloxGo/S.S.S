#pragma once

#include "core/Sync.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

// The app layer between screens and core: owns settings, credentials and the library, runs network work on
// background threads and hands results back on the UI thread (poll()). Screens never block on the network.
namespace app {

    using namespace sss;

    struct CourseView {
        json progress;
        json reviews;
        std::vector<Change> changes;
        std::vector<Change> pending;  // from the last check
    };

    struct Activity {
        bool busy = false;
        bool checking = false;
        std::string course;
        SyncProgress progress;
    };

    class Service {
    public:
        Service();
        ~Service();

        Settings settings;
        Credentials credentials;
        Library library;
        std::function<void()> wake;  // set by the UI: interrupts its idle wait
        std::function<void(const std::string& text, bool failed)> notify;

        void poll();
        void post(std::function<void()> onUiThread);
        void background(std::function<void()> work);

        CourseView& view(const Course& course);
        void forget(const std::string& courseId);
        fs::path dir(const Course& course) const { return library.dir(course); }

        // Sync or check courses one after another; empty = all tracked courses.
        void update(std::vector<std::string> courseIds, bool apply);
        void cancel();
        Activity activity();

        void setDataRoot(const fs::path& root);
        void saveSettings() { settings.save(); }
        void saveCredentials() { credentials.save(); }

    private:
        std::mutex lock;
        std::vector<std::function<void()>> inbox;
        std::vector<std::thread> threads;
        std::map<std::string, CourseView> views;
        Activity current;
        std::atomic<bool> stop{false};
        std::atomic<bool> updating{false};
    };
}
