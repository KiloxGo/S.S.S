#pragma once

#include "core/Base.h"

namespace sss {

    struct Settings {
        fs::path dataRoot;
        std::string theme = "light";  // light | dark
        std::string accent = "#C8161E";
        float zoom = 1.0f;
        bool videos = true;
        bool reviews = true;
        bool share = false;
        json window = json::object();

        static Settings load();
        void save() const;
    };

    struct Credentials {
        std::string canvasToken;
        std::string shareToken;
        std::string reviewsAccount;
        std::string reviewsPassword;
        std::vector<std::string> reviewsCookies;  // cached session, refreshed by logging in again

        static Credentials load();
        void save() const;
    };

    struct CanvasSpace {
        int64_t id = 0;
        std::string name;
        std::vector<std::string> teachers;
    };

    struct Course {
        std::string id;  // "<term>/<code>", stable across renames
        std::string code;
        std::string name;
        std::string term;
        std::string folder;  // relative to the data root
        std::vector<CanvasSpace> canvas;
        std::vector<std::string> aliases;
        std::string lastSync;

        std::vector<std::string> teachers() const;
        json toJson() const;
        static Course fromJson(const json& j);
    };

    struct Change {
        std::string time;
        std::string source;  // canvas | videos | reviews | share
        std::string type;    // new | updated | removed
        std::string title;
        std::string path;    // relative to the course folder

        json toJson() const;
        static Change fromJson(const json& j);
    };

    class Library {
    public:
        explicit Library(fs::path root);

        fs::path root;
        std::vector<Course> courses;

        void load();
        void save() const;
        fs::path dir(const Course& course) const;
        Course* find(std::string_view query);
        void add(Course course);
        void remove(const std::string& id);
        void writeIndex() const;  // <root>/README.md: one line per course for humans and agents

        // Canvas spaces of one term and course code become a single course.
        static std::vector<Course> fromCanvas(const json& canvasCourses);
    };

    std::vector<Change> readChanges(const fs::path& courseDir, size_t limit = 200);
    std::string sourceLabel(std::string_view source);
}
