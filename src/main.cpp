#include <memory>
#include <string>
#include <fstream>
#include <cstring>
#include <filesystem>
#include <vector>
#include "SqliteConn.h"
#include "ErrorLog.h"
#include "Seed.h"
#include "ui/App.h"
#include "Config.h"

#ifdef _WIN32
#include <windows.h>

// A bare relative "data.db" only works if the process's current working
// directory happens to be the exe's own folder -- true when launched from
// build_imgui.bat, but NOT guaranteed for a plain double-click (Explorer's
// CWD can be inherited from wherever it was last pointed, and some shortcut/
// launch paths set it elsewhere), which is what produced "unable to open
// database file". Resolve paths from the exe's actual location instead.
static std::string DirNextToExe() {
    char exePath[MAX_PATH];
    DWORD len = GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    if (len == 0 || len == MAX_PATH) return "";
    std::string path(exePath, len);
    size_t slash = path.find_last_of("\\/");
    if (slash == std::string::npos) return "";
    return path.substr(0, slash + 1);
}
#else
#include <unistd.h>
#include <climits>

// Linux: same idea, the exe's real folder via /proc/self/exe.
static std::string DirNextToExe() {
    char exePath[PATH_MAX];
    ssize_t len = readlink("/proc/self/exe", exePath, sizeof(exePath));
    if (len <= 0) return "";
    std::string path(exePath, (size_t)len);
    size_t slash = path.find_last_of('/');
    if (slash == std::string::npos) return "";
    return path.substr(0, slash + 1);
}
#endif

// Config file lives next to the exe (not AppData) so copying the whole app
// folder to a USB stick / another PC / a shared release .zip carries the DB
// location setting with it. Format: one line, "db_path=<path>". The stored
// path is deliberately RELATIVE (default "data.db") rather than absolute --
// an absolute path baked in on one machine (e.g. "C:\Users\james\...") would
// silently break the moment the release is unzipped somewhere else on a
// different PC/username. A relative path is always resolved against the
// exe's OWN current folder at startup, wherever that folder happens to be,
// which is exactly what makes "unzip and run" / "share this release" work.
// An absolute path is still honored as-is if someone deliberately sets one
// by hand (e.g. to point at a shared network location) -- resolution just
// doesn't force one.
static std::string ConfigPath() { return DirNextToExe() + "config.ini"; }
static bool IsAbsolutePath(const std::string& p) {
#ifdef _WIN32
    return p.size() >= 2 && ((p[1] == ':') || (p[0] == '\\' && p[1] == '\\'));
#else
    return !p.empty() && p[0] == '/';
#endif
}

static std::string ReadConfiguredDbPath() {
    std::ifstream f(ConfigPath());
    if (!f.is_open()) return "";
    std::string line;
    while (std::getline(f, line)) {
        const std::string prefix = "db_path=";
        if (line.compare(0, prefix.size(), prefix) == 0) {
            std::string val = line.substr(prefix.size());
            // trim trailing CR (files hand-edited on Windows/Unix either way) and whitespace
            while (!val.empty() && (val.back() == '\r' || val.back() == '\n' || val.back() == ' ')) val.pop_back();
            if (val.empty()) return "";
            return IsAbsolutePath(val) ? val : (DirNextToExe() + val);
        }
    }
    return "";
}

// Stores whatever is passed as-is if it's already absolute (an explicit choice
// to point somewhere fixed); otherwise strips this exe's own folder prefix so
// what lands in config.ini stays relative and portable across machines.
// A config.ini value as stored (relative paths stay relative).
static std::string ReadConfigValue(const std::string& key) {
    std::ifstream f(ConfigPath());
    std::string line; const std::string prefix = key + "=";
    while (std::getline(f, line))
        if (line.compare(0, prefix.size(), prefix) == 0) {
            std::string v = line.substr(prefix.size());
            while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();
            return v;
        }
    return "";
}
static std::string RelativeToExe(const std::string& path) {
    std::string here = DirNextToExe();
    return (!here.empty() && path.compare(0, here.size(), here) == 0) ? path.substr(here.size()) : path;
}
// Sets these keys in config.ini and keeps every other line ("" = the key is removed).
static void SetConfigValues(const std::vector<std::pair<std::string, std::string>>& values) {
    std::vector<std::string> lines;
    { std::ifstream in(ConfigPath()); std::string line;
      while (std::getline(in, line)) {
          while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
          bool replaced = false;
          for (auto& [k, v] : values) if (line.compare(0, k.size() + 1, k + "=") == 0) { replaced = true; break; }
          if (!replaced && !line.empty()) lines.push_back(line);
      } }
    std::vector<std::string> head;
    for (auto& [k, v] : values) if (!v.empty()) head.push_back(k + "=" + v);
    std::ofstream f(ConfigPath(), std::ios::trunc);
    if (!f.is_open()) return;
    for (auto& l : head) f << l << "\n";
    for (auto& l : lines) f << l << "\n";
}
static void WriteConfig(const std::string& dbPath, const std::string& mainDb) {
    SetConfigValues({ {"db_path", dbPath}, {"main_db", mainDb} });      // main_db: the full database to come back to from empty.db
}
std::string ReadConfigSetting(const std::string& key) { return ReadConfigValue(key); }
std::string AppFolder() { return DirNextToExe(); }
void WriteConfigSettings(const std::vector<std::pair<std::string, std::string>>& values) { SetConfigValues(values); }
static bool IsEmptyDb(const std::string& path) {
    return path.size() >= 8 && path.compare(path.size() - 8, 8, "empty.db") == 0;
}
static bool IsFruitsDb(const std::string& path) {
    return path.size() >= 9 && path.compare(path.size() - 9, 9, "fruits.db") == 0;
}
static bool IsSmallDb(const std::string& path) {
    return path.size() >= 8 && path.compare(path.size() - 8, 8, "small.db") == 0;
}
bool DatabaseFileExists(const std::string& name) { std::ifstream f(DirNextToExe() + name, std::ios::binary); return f.good(); }

void WriteConfiguredDbPath(const std::string& path) {
    WriteConfig(RelativeToExe(path), ReadConfigValue("main_db"));
}

bool SwitchDatabaseAndRelaunch(const std::string& currentDbPath, const std::string& which) {
    std::string mainDb = ReadConfigValue("main_db");
    if (!IsEmptyDb(currentDbPath) && !IsFruitsDb(currentDbPath) && !IsSmallDb(currentDbPath)) mainDb = RelativeToExe(currentDbPath);      // the full database to come back to
    std::string target = which == "empty" ? "empty.db" : which == "fruits" ? "fruits.db" : which == "small" ? "small.db" : (mainDb.empty() ? "data.db" : mainDb);
    if (which == "fruits" && !DatabaseFileExists("fruits.db")) return false;
    if (which == "small" && !DatabaseFileExists("small.db")) return false;
    WriteConfig(target, mainDb);
    return RelaunchApp();
}

bool RelaunchApp() {
#ifdef _WIN32
    char exe[MAX_PATH]; DWORD n = GetModuleFileNameA(nullptr, exe, MAX_PATH);
    if (n == 0 || n == MAX_PATH) return false;
    STARTUPINFOA si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
    // the new instance waits until this one has closed (its database handles and the server it started go with it)
    std::string cmd = std::string("\"") + exe + "\" --wait-pid=" + std::to_string(GetCurrentProcessId()), dir = DirNextToExe();
    if (!CreateProcessA(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.empty() ? nullptr : dir.c_str(), &si, &pi)) return false;
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    return true;
#else
    return false;
#endif
}

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR cmdLine, int) {
    if (const char* w = cmdLine ? std::strstr(cmdLine, "--wait-pid=") : nullptr)      // started by RelaunchApp
        if (HANDLE old = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)std::strtoul(w + 11, nullptr, 10))) { WaitForSingleObject(old, 15000); CloseHandle(old); }
#else
int main() {
#endif
    std::string dbPath = ReadConfiguredDbPath();
    if (dbPath.empty()) {
        // No config yet (first run, or a fresh unzip of a shared release with no
        // config.ini carried over) -- default to "data.db" next to wherever this
        // exe currently lives, and write that out as a relative entry so
        // config.ini exists from here on, stays portable, and can be hand-edited
        // or changed via Settings.
        WriteConfiguredDbPath("data.db");
        dbPath = DirNextToExe() + "data.db";
    }
    // Demo data only for a database file that did not exist yet; an existing
    // (even empty) file is the user's own and must stay as it is.
    // empty.db (the second database: same schema, nothing in it) is shipped next to the data and created here when missing.
    { std::string e = DirNextToExe() + "empty.db"; std::ifstream pr(e, std::ios::binary);
      if (!pr.good()) { try { SqliteConn blank(e); } catch (...) {} } }
    bool dbExisted = false;
    { std::ifstream probe(dbPath, std::ios::binary); dbExisted = probe.good(); }
    try {
        auto conn = std::make_unique<SqliteConn>(dbPath);
        if (!dbExisted && !IsEmptyDb(dbPath) && !IsFruitsDb(dbPath) && !IsSmallDb(dbPath)) seedDemoDataIfEmpty(conn.get(), DirNextToExe() + "demo_media");
        conn->autoBackup();   // one copy per day in <db folder>/backups, newest 14 kept
        // the app always opens the file itself; Settings -> "Σύνδεση δεδομένων" can put the .NET server in front of it
        // (config.ini data_mode=server: RunApp starts it and asks for a login)
        return RunApp(conn.get(), dbPath);
    } catch (const std::exception& e) {
        errlog::Write("crash", e.what());     // logs/errors.csv: what stopped the app, for the next start
        return 1;
    }
}
