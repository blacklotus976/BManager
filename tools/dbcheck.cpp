// Opens a copy of a database the way the app does and prints what is wrong: the error left by opening (a migration),
// and the change history's own check.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "SqliteConn.h"
#include "ExportAll.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
int main(int argc, char** argv) {
    if (argc < 2) { std::printf("dbcheck <file.db>\n"); return 2; }
    namespace fs = std::filesystem;
    // a folder of its own each time, with the database's own checkpoints: a copy's checkpoints must never meet the next copy
    const fs::path src = argv[1], dir = fs::temp_directory_path() / ("bmanager_dbcheck_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path tmp = dir / src.filename(), anchor = fs::path("backups") / (src.stem().string() + "_audit_anchor.txt");
    fs::create_directories(dir / "backups"); fs::copy_file(src, tmp);
    if (fs::exists(src.string() + "-wal")) fs::copy_file(src.string() + "-wal", tmp.string() + "-wal");
    if (fs::exists(src.parent_path() / anchor)) fs::copy_file(src.parent_path() / anchor, dir / anchor);
    int bad = 0;
    {
    SqliteConn c(tmp.string());
    const std::string open = c.takeLastError();
    std::printf("open: %s\n", open.empty() ? "ok" : open.c_str());
    auto a = c.verifyAuditLog();
    std::printf("audit: %s, %lld entries, %d problems\n", a.ok ? "ok" : "PROBLEMS", a.entries, (int)a.problems.size());
    for (size_t i = 0; i < a.problems.size() && i < 40; i++) std::printf("  %s\n", a.problems[i].c_str());
    bad = !a.ok || !open.empty();
    if (argc > 3 && std::string(argv[2]) == "excel") { std::string err; const auto s = ExportAllSheets(c, err); if (!err.empty() || !xlsx::Write(argv[3], s, err)) { std::printf("excel: %s\n", err.c_str()); bad = 1; } else std::printf("excel: %d sheets\n", (int)s.size()); }      // Ρυθμίσεις → «Εξαγωγή όλων σε Excel»
    if (argc > 2 && std::string(argv[2]) == "contracts") for (auto& k : c.pageContracts(0, 0, "", {}, 0, 50))              // each contract and its package
        std::printf("  #%d %s | %s %d | package: %s | lines %d | %s\n", k.id, k.label.c_str(), k.source_type.c_str(), k.source_id, k.source_type == "package" ? c.getPackageLabel(k.source_id).c_str() : "-", (int)c.getContractLines(k.id).size(), k.toDistribute ? "to distribute" : "");
    if (argc > 2 && std::string(argv[2]) == "scores") for (int by = 0; by < 4; by++) {      // Αξιολόγηση, and how long it takes
        const auto t0 = std::chrono::steady_clock::now(); const auto v = c.scoreRows(by, "", "");
        std::printf("scores %d: %d rows, %lld ms\n", by, (int)v.size(), (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
        for (size_t i = 0; i < v.size() && i < 8; i++) std::printf("  profit %.0f clear %.0f delay %.0f often %.0f both %.0f kept %.2f owed %.2f oldest %d jobs %d clients %d\n", v[i].profit, v[i].clear, v[i].delay, v[i].often, v[i].both, v[i].kept, v[i].owed, v[i].oldestDays, v[i].jobs, v[i].clients);
    }
    }
    std::error_code ec; fs::remove_all(dir, ec);
    return bad;
}
