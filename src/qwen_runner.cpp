// ============================================================================
// qwen_runner.cpp - Embedded Native Binary Launcher for Qwen Desktop Widget
// Sets up Lua runtime environment, native shared libraries, and executes main.
// ============================================================================

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <unistd.h>
#include <limits.h>
#include <libgen.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#include <limits.h>
#include <libgen.h>
#include <sys/stat.h>
#endif

static std::string get_exe_dir() {
#if defined(_WIN32)
    char buf[MAX_PATH];
    DWORD len = GetModuleFileNameA(NULL, buf, MAX_PATH);
    if (len > 0) {
        std::string p(buf, len);
        size_t pos = p.find_last_of("\\/");
        if (pos != std::string::npos) return p.substr(0, pos);
    }
    return ".";
#elif defined(__APPLE__)
    char buf[PATH_MAX];
    uint32_t size = sizeof(buf);
    if (_NSGetExecutablePath(buf, &size) == 0) {
        char* dir = dirname(buf);
        return std::string(dir);
    }
    return ".";
#else
    char buf[PATH_MAX];
    ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len > 0) {
        buf[len] = '\0';
        char* dir = dirname(buf);
        return std::string(dir);
    }
    return ".";
#endif
}

static bool file_exists(const std::string& p) {
#if defined(_WIN32)
    DWORD attr = GetFileAttributesA(p.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
#else
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
#endif
}

#if !defined(_WIN32)
static bool file_is_executable(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(p.c_str(), X_OK) == 0;
}
#endif

int main(int argc, char** argv) {
    std::string exe_dir = get_exe_dir();
    std::string root_dir = exe_dir + "/..";

#if !defined(_WIN32)
    if (!file_exists(root_dir + "/lib/main.lua")) {
        if (file_exists("/opt/kitsu/lib/main.lua")) {
            root_dir = "/opt/kitsu";
        } else if (file_exists("/opt/qwen-widget/lib/main.lua")) {
            root_dir = "/opt/qwen-widget";
        }
    }

    std::string lua_path =
        "/usr/share/lua/5.3/?.lua;/usr/share/lua/5.3/?/init.lua;" +
        root_dir + "/lib/?.lua;" + root_dir + "/?.lua;;";
    std::string lua_cpath =
        root_dir + "/lib/?.so;" +
        "/usr/lib/x86_64-linux-gnu/lua/5.3/?.so;" +
        "/usr/lib/x86_64-linux-gnu/lua/5.3/?/corelgilua51.so;" +
        "/usr/lib/aarch64-linux-gnu/lua/5.3/?.so;" +
        "/usr/lib/aarch64-linux-gnu/lua/5.3/?/corelgilua51.so;" +
        "/usr/lib64/lua/5.3/?.so;" +
        "/usr/lib/lua/5.3/?.so;;";

    setenv("KITSU_DIR", root_dir.c_str(), 1);
    setenv("KITSU_ROOT", root_dir.c_str(), 1);
    setenv("QWEN_WIDGET_DIR", root_dir.c_str(), 1);
    setenv("QWEN_WIDGET_ROOT", root_dir.c_str(), 1);
    setenv("LUA_PATH", lua_path.c_str(), 1);
    setenv("LUA_CPATH", lua_cpath.c_str(), 1);
#if defined(__linux__)
    const char* wl_dpy = getenv("WAYLAND_DISPLAY");
    if (wl_dpy && wl_dpy[0] && file_exists(root_dir + "/lib/kitsu_layer_shell.so")) {
        setenv("GDK_BACKEND", "wayland", 0);
    } else {
        setenv("GDK_BACKEND", "x11", 0);
    }
#endif

    const char* old_ld = getenv("LD_LIBRARY_PATH");
    std::string new_ld = root_dir + "/lib/native:" + root_dir + "/lib";
    if (old_ld && old_ld[0]) {
        new_ld += ":" + std::string(old_ld);
    }
    setenv("LD_LIBRARY_PATH", new_ld.c_str(), 1);

    if (chdir(root_dir.c_str()) != 0) {
        // non-fatal
    }

    std::string script = root_dir + "/lib/main.lua";
    std::vector<std::string> candidates = {
        root_dir + "/bin/lua5.3",
        root_dir + "/build/lua/lua-5.3.6/src/lua",
        "/opt/kitsu/bin/lua5.3",
        "/opt/qwen-widget/bin/lua5.3",
        "/usr/bin/lua5.3",
        "/usr/local/bin/lua5.3"
    };
    const char* home = getenv("HOME");
    if (home && home[0]) {
        candidates.insert(candidates.begin() + 4, std::string(home) + "/.local/bin/lua5.3");
    }

    for (const auto& cand : candidates) {
        if (file_is_executable(cand)) {
            std::vector<char*> args;
            args.push_back(const_cast<char*>(cand.c_str()));
            args.push_back(const_cast<char*>(script.c_str()));
            for (int i = 1; i < argc; ++i) {
                args.push_back(argv[i]);
            }
            args.push_back(nullptr);
            execv(cand.c_str(), args.data());
        }
    }

    const char* fallbacks[] = { "lua5.3", "lua" };
    for (const char* bin_name : fallbacks) {
        std::vector<char*> args;
        args.push_back(const_cast<char*>(bin_name));
        args.push_back(const_cast<char*>(script.c_str()));
        for (int i = 1; i < argc; ++i) {
            args.push_back(argv[i]);
        }
        args.push_back(nullptr);
        execvp(bin_name, args.data());
    }

    fprintf(stderr, "[kitsu-bin] Error: Lua 5.3 runtime not found.\n");
    return 1;
#else
    std::string script = root_dir + "\\lib\\main.lua";
    std::string lua_exe = root_dir + "\\bin\\lua53.exe";
    std::string lua_path = root_dir + "\\lib\\?.lua;" + root_dir + "\\?.lua;;";
    std::string lua_cpath = root_dir + "\\lib\\?.dll;" + root_dir + "\\bin\\?.dll;;";
    _putenv_s("KITSU_DIR", root_dir.c_str());
    _putenv_s("KITSU_ROOT", root_dir.c_str());
    _putenv_s("LUA_PATH", lua_path.c_str());
    _putenv_s("LUA_CPATH", lua_cpath.c_str());

    std::vector<const char*> args;
    args.push_back(lua_exe.c_str());
    args.push_back(script.c_str());
    for (int i = 1; i < argc; ++i) {
        args.push_back(argv[i]);
    }
    args.push_back(nullptr);
    return static_cast<int>(_spawnv(_P_WAIT, lua_exe.c_str(), const_cast<char* const*>(args.data())));
#endif
}
