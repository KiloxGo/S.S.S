#pragma once

#include "core/Library.h"

#include <atomic>
#include <functional>

namespace sss {

    struct SyncOptions {
        bool canvas = true;
        bool videos = true;
        bool reviews = true;
        bool share = false;

        static SyncOptions from(const Settings& settings);
        bool has(std::string_view source) const;
    };

    struct SyncProgress {
        std::string stage;
        int done = 0;
        int total = 0;
    };

    struct SyncReport {
        std::vector<Change> changes;  // applied (run) or pending (check)
        std::vector<std::string> errors;
        std::vector<std::string> notes;  // e.g. a user-edited file kept aside before an update
        bool cancelled = false;
        bool credentialsChanged = false;  // a fresh 选课社区 session was obtained
    };

    // Builds the remote inventory of one course and reconciles it with the course folder.
    // Never deletes: files that vanish upstream are kept and logged as "removed". Only files listed in the manifest
    // are ever written; the user's own files are never overwritten, and edited copies are kept aside. 笔记/ is never touched.
    class Sync {
    public:
        Sync(const Course& course, fs::path dir, Credentials& credentials, SyncOptions options);

        std::atomic<bool>* cancel = nullptr;
        std::function<void(const SyncProgress&)> onProgress;

        SyncReport check();
        SyncReport run();

    private:
        SyncReport execute(bool apply);

        const Course& course;
        fs::path dir;
        Credentials& credentials;
        SyncOptions options;
    };

    json readProgress(const fs::path& courseDir);  // assignments, modules, recordings for UI and agents
    json readReviews(const fs::path& courseDir);
}
