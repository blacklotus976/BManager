#include "ServerLink.h"
#include "HttpConn.h"
#include "Config.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace serverlink {

Settings Load() {
    Settings s;
    std::string h = ReadConfigSetting("server_host"), p = ReadConfigSetting("server_port");
    if (!h.empty()) s.host = h;
    if (std::atoi(p.c_str()) > 0) s.port = std::atoi(p.c_str());
    s.dll = ReadConfigSetting("server_dll");
    if (s.dll.empty()) s.dll = "..\\..\\backend\\BManager.Api\\bin\\Release\\net9.0\\BManager.Api.dll";   // the developer build, from build\Release
    return s;
}

static bool IsLocalHost(const std::string& h) { return h == "127.0.0.1" || h == "localhost" || h == "::1"; }

#ifdef _WIN32
static std::mutex g_mu;
static HANDLE g_job = nullptr, g_proc = nullptr;      // the server this app started

static bool Start(const Settings& s, const std::string& dbPath, std::string& why) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path d = fs::u8path(s.dll);
    if (d.is_relative()) d = fs::u8path(AppFolder()) / d;
    d = d.lexically_normal();
    if (!fs::exists(d, ec)) { why = "Δεν βρέθηκε ο server: " + d.u8string() + " (dotnet build -c Release στο backend)."; return false; }
    fs::path db = fs::absolute(fs::u8path(dbPath), ec);
    fs::path logDir = db.parent_path() / "logs"; fs::create_directories(logDir, ec);
    // the child gets these (only it reads them): its database, where it listens, and a random token key per start
    std::wstring env;
    {   wchar_t* block = GetEnvironmentStringsW();
        for (const wchar_t* e = block; e && *e; e += wcslen(e) + 1) env.append(e).push_back(L'\0');
        if (block) FreeEnvironmentStringsW(block); }
    for (const std::wstring& kv : { L"BMANAGER_Backend__DbPath=" + db.wstring(),
                                    L"ASPNETCORE_URLS=http://127.0.0.1:" + std::to_wstring(s.port),
                                    std::wstring(L"ASPNETCORE_ENVIRONMENT=Development") })
        env.append(kv).push_back(L'\0');
    env.push_back(L'\0');
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE log = CreateFileW((logDir / "server.log").wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, nullptr);
    STARTUPINFOW si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = log;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"dotnet \"" + d.wstring() + L"\"";
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT,
                             env.data(), d.parent_path().wstring().c_str(), &si, &pi);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!ok) { why = "Ο server δεν ξεκίνησε (λείπει το .NET 9; σφάλμα " + std::to_string(GetLastError()) + ")."; return false; }
    // a job that kills the server when this app ends, however it ends
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{}; li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job) { SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li)); AssignProcessToJobObject(job, pi.hProcess); }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    std::lock_guard<std::mutex> lk(g_mu);
    g_job = job; g_proc = pi.hProcess;
    return true;
}

void Stop() {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_job) { TerminateJobObject(g_job, 0); CloseHandle(g_job); g_job = nullptr; }
    else if (g_proc) TerminateProcess(g_proc, 0);
    if (g_proc) { WaitForSingleObject(g_proc, 5000); CloseHandle(g_proc); g_proc = nullptr; }
}

bool Running() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_proc && WaitForSingleObject(g_proc, 0) == WAIT_TIMEOUT;
}
#else
static bool Start(const Settings&, const std::string&, std::string& why) { why = "Η αυτόματη εκκίνηση του server υπάρχει μόνο στα Windows."; return false; }
void Stop() {}
bool Running() { return false; }
#endif

std::unique_ptr<HttpConn> Connect(const Settings& s, const std::string& dbPath, std::string& why) {
    auto server = std::make_unique<HttpConn>(s.host, s.port);
    bool up = server->healthy();
    if (!up && IsLocalHost(s.host) && Start(s, dbPath, why))
        for (int i = 0; i < 80 && !up; i++) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            up = server->healthy();
            if (!up && !Running()) { why = "Ο server σταμάτησε κατά την εκκίνηση (δείτε logs/server.log)."; break; }
        }
    if (!up) {
        if (why.empty()) why = "Ο server στο " + s.host + ":" + std::to_string(s.port) + " δεν απαντά.";
        Stop();
        return nullptr;
    }
    return server;
}

}  // namespace serverlink
