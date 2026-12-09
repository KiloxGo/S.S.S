#include "core/Platform.h"

#include <cstdlib>

#ifdef _WIN32
#include <windows.h>

#include <dpapi.h>
#include <shellapi.h>
#include <shlobj.h>
#else
#include <climits>
#include <spawn.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <sys/stat.h>
#include <sys/wait.h>
extern char** environ;
#endif

namespace sss::platform {

    namespace {
        std::string env(const char* name) {
            const char* v = std::getenv(name);
            return v != nullptr ? v : "";
        }

#ifdef _WIN32
        fs::path known(REFKNOWNFOLDERID id) {
            PWSTR raw = nullptr;
            fs::path out;
            if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw))) out = raw;
            CoTaskMemFree(raw);
            return out;
        }

        bool run(std::wstring command) {
            STARTUPINFOW si{sizeof(si)};
            PROCESS_INFORMATION pi{};
            if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                &si, &pi)) {
                return false;
            }
            WaitForSingleObject(pi.hProcess, 10 * 60 * 1000);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return code == 0;
        }
#else
        bool run(const std::vector<std::string>& args, bool wait = true) {
            std::vector<char*> argv;
            for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
            argv.push_back(nullptr);
            pid_t pid = 0;
            if (posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ) != 0) return false;
            if (!wait) return true;
            int status = 0;
            waitpid(pid, &status, 0);
            return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        }
#endif
    }

    fs::path configDir() {
#ifdef _WIN32
        return known(FOLDERID_RoamingAppData) / "SSS";
#elif defined(__APPLE__)
        return toPath(env("HOME")) / "Library/Application Support/SSS";
#else
        std::string xdg = env("XDG_CONFIG_HOME");
        return (xdg.empty() ? toPath(env("HOME")) / ".config" : toPath(xdg)) / "sss";
#endif
    }

    fs::path documentsDir() {
#ifdef _WIN32
        return known(FOLDERID_Documents);
#else
        fs::path docs = toPath(env("HOME")) / "Documents";
        return fs::is_directory(docs) ? docs : toPath(env("HOME"));
#endif
    }

    fs::path executableDir() {
#ifdef _WIN32
        wchar_t buffer[MAX_PATH * 4];
        DWORD n = GetModuleFileNameW(nullptr, buffer, (DWORD) std::size(buffer));
        return fs::path(std::wstring(buffer, n)).parent_path();
#elif defined(__APPLE__)
        char buffer[PATH_MAX];
        uint32_t size = sizeof(buffer);
        if (_NSGetExecutablePath(buffer, &size) != 0) return fs::current_path();
        return fs::weakly_canonical(buffer).parent_path();
#else
        std::error_code ec;
        fs::path self = fs::read_symlink("/proc/self/exe", ec);
        return ec ? fs::current_path() : self.parent_path();
#endif
    }

    fs::path homeDir() {
#ifdef _WIN32
        return known(FOLDERID_Profile);
#else
        return toPath(env("HOME"));
#endif
    }

    bool open(const fs::path& path) {
#ifdef _WIN32
        return (INT_PTR) ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32;
#elif defined(__APPLE__)
        return run({"open", fromPath(path)}, false);
#else
        return run({"xdg-open", fromPath(path)}, false);
#endif
    }

    bool reveal(const fs::path& path) {
#ifdef _WIN32
        PIDLIST_ABSOLUTE item = ILCreateFromPathW(fs::path(path).make_preferred().c_str());
        if (item == nullptr) return open(path.parent_path());
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        bool done = SUCCEEDED(SHOpenFolderAndSelectItems(item, 0, nullptr, 0));
        ILFree(item);
        return done;
#elif defined(__APPLE__)
        return run({"open", "-R", fromPath(path)}, false);
#else
        return open(fs::is_directory(path) ? path : path.parent_path());
#endif
    }

    bool openUrl(const std::string& url) {
#ifdef _WIN32
        std::wstring wide(fs::path(toPath(url)).wstring());
        return (INT_PTR) ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32;
#elif defined(__APPLE__)
        return run({"open", url}, false);
#else
        return run({"xdg-open", url}, false);
#endif
    }

    bool extract(const fs::path& archive, const fs::path& into) {
        std::error_code ec;
        fs::create_directories(into, ec);
#ifdef _WIN32
        // bsdtar ships with Windows 10+ and reads zip, 7z, rar and tar.
        fs::path tar = known(FOLDERID_System) / "tar.exe";
        return run(L"\"" + tar.wstring() + L"\" -xf \"" + archive.wstring() + L"\" -C \"" + into.wstring() + L"\"");
#else
        return run({"tar", "-xf", fromPath(archive), "-C", fromPath(into)});
#endif
    }

    std::string protect(std::string_view plain) {
#ifdef _WIN32
        DATA_BLOB in{(DWORD) plain.size(), (BYTE*) plain.data()};
        DATA_BLOB out{};
        if (!CryptProtectData(&in, L"SSS", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return "";
        std::string sealed((const char*) out.pbData, out.cbData);
        LocalFree(out.pbData);
        return sealed;
#else
        return std::string(plain);
#endif
    }

    std::optional<std::string> unprotect(std::string_view sealed) {
#ifdef _WIN32
        DATA_BLOB in{(DWORD) sealed.size(), (BYTE*) sealed.data()};
        DATA_BLOB out{};
        if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
            return std::nullopt;
        }
        std::string plain((const char*) out.pbData, out.cbData);
        LocalFree(out.pbData);
        return plain;
#else
        return std::string(sealed);
#endif
    }

    void restrictToUser(const fs::path& file) {
#ifndef _WIN32
        chmod(file.c_str(), S_IRUSR | S_IWUSR);
#else
        (void) file;
#endif
    }
}
