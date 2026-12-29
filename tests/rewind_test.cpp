// Going back in time for some things only (Rewind.inc), and an old backup made the open database.
// rewind_test: the made-up scenario | rewind_test <a database>...: many moments of a copy of each (run them side by side).
#include "SqliteConn.h"
#include "Money.h"
#include <sqlite3.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>

static int fails = 0; static std::string gWhat;
#define CHECK(cond) do { if (!(cond)) { if (fails++ < 30) std::printf("FAIL line %d (%s): %s\n", __LINE__, gWhat.c_str(), #cond); } } while (0)
namespace fs = std::filesystem;
using Rows = std::vector<std::vector<std::string>>;
static Rows Sql(SqliteConn& c, const std::string& q) {
    std::vector<std::string> cols; Rows r; std::string err;
    if (!c.executeRawQuery(q, cols, r, err)) { std::printf("sql: %s\n%s\n", err.c_str(), q.c_str()); fails++; }
    return r;
}
static long long One(SqliteConn& c, const std::string& q) { auto r = Sql(c, q); return r.empty() || r[0].empty() ? 0 : std::atoll(r[0][0].c_str()); }
static long long Last(SqliteConn& c) { return One(c, "SELECT MAX(id) FROM audit_log"); }
// everything except the log: rows sorted by their content (a row with no key of its own may come back under another number)
static std::string State(SqliteConn& c) {
    std::string s;
    for (auto& t : Sql(c, "SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' AND name <> 'audit_log' ORDER BY name")) {
        std::multiset<std::string> rows; for (auto& r : Sql(c, "SELECT * FROM " + t[0])) { std::string x; for (auto& v : r) x += v + "|"; rows.insert(x); }
        s += t[0] + "\n"; for (auto& r : rows) s += r + "\n"; }
    return s;
}
static std::string Schema(SqliteConn& c) { std::string s; for (auto& r : Sql(c, "SELECT type, name, sql FROM sqlite_master ORDER BY type, name")) s += r[0] + r[1] + r[2] + "\n"; return s; }
static std::string Line(const DataConn::RewindGroup& g) { return g.key + " +" + std::to_string(g.added) + " -" + std::to_string(g.removed) + " ~" + std::to_string(g.changed); }
static void Sound(SqliteConn& c) {
    CHECK(Sql(c, "PRAGMA foreign_key_check").empty());
    const auto a = c.verifyAuditLog(); CHECK(a.ok); for (size_t i = 0; i < a.problems.size() && i < 3; i++) std::printf("   %s\n", a.problems[i].c_str());
}

static void Scenario(const fs::path& dir) {
    gWhat = "scenario";
    std::string safety, before; const std::string file = (dir / "s.db").string(), backup = (dir / "old copy.db").string();
    {
    SqliteConn c(file);
    Building b; b.address = "ΠΑΤΗΣΙΩΝ 1"; const int bid = c.addBuilding(b); CHECK(c.setBuildingManaged(bid, true));
    const int a1 = c.addApartment(bid, "Α1"), a2 = c.addApartment(bid, "Α2");
    for (int i = 0; i < 2; i++) { DataConn::Resident r; r.apartment_id = i ? a2 : a1; r.full_name = i ? "ΔΥΟ" : "ΕΝΑ"; r.start_date = "2025-01-01"; CHECK(c.addResident(r) > 0); }
    std::vector<int> U; for (auto& r : c.getResidents(bid, false)) U.push_back(r.user_id);
    CHECK(c.fundAdjust(bid, 500, "2025-01-01", "Αρχικό", true) > 0);
    Service s; s.label = "ΚΑΘΑΡΙΣΜΑ"; CHECK(c.addService(-1, s)); const int sv = (int)One(c, "SELECT id FROM services WHERE label = 'ΚΑΘΑΡΙΣΜΑ'");
    User u; u.full_name = "ΠΕΛΑΤΗΣ"; CHECK(c.addUser(u)); const int cl = (int)One(c, "SELECT id FROM users WHERE full_name = 'ΠΕΛΑΤΗΣ'"); CHECK(sv > 0 && cl > 0);
    auto month = [&](const char* ym, double total) {
        JointShare x; x.user_id = U[0]; x.apartment_id = a1; x.amount = total / 2; JointShare y = x; y.user_id = U[1]; y.apartment_id = a2;
        const int id = c.addMonthlyBill(bid, ym, "", { { "ΔΕΗ", total } }, { x, y }); if (id <= 0) std::printf("%s\n", c.takeLastError().c_str()); CHECK(id > 0); if (id <= 0) return;
        const int ch = c.getBillShares(id)[0].charges[0]; MoneyPayment m; m.user_id = U[0]; m.pay_date = "2025-03-10"; m.amount = total / 2; m.method = "cash"; m.direction = "in";
        Allocation a; a.charge_id = ch; a.amount = total / 2; CHECK(c.recordPayment(m, { a }, nullptr) > 0); CHECK(c.resolveMonthlyBill(id, "2025-03-12")); };
    month("2025-01", 100);
    const long long T = Last(c); const auto fund0 = Sql(c, "SELECT * FROM fund_moves"); const auto bills0 = Sql(c, "SELECT * FROM monthly_bills");
    CHECK(sqlite3_libversion_number() > 0); { sqlite3* d = nullptr; sqlite3_open(file.c_str(), &d); sqlite3_exec(d, ("VACUUM INTO '" + backup + "'").c_str(), nullptr, nullptr, nullptr); sqlite3_close(d); }
    const std::string atT = State(c);
    // since then: two months of expenses, a new service used by the client's new charge and contract, a note
    month("2025-02", 80); month("2025-03", 60);
    Service n; n.label = "ΝΕΑ"; CHECK(c.addService(-1, n)); const int sv2 = (int)One(c, "SELECT id FROM services WHERE label = 'ΝΕΑ'");
    Payment p; p.user_id = cl; p.service_id = sv2; p.year = 2025; p.month = 3; p.day = 5; p.amount_due = 40; p.amount_paid = 15; p.direction = "in"; p.status = "pending"; CHECK(c.addPayment(p));
    DataConn::Contract k; k.user_id = cl; k.source_type = "package"; k.label = "ΕΤΗΣΙΟ"; k.start_date = "2025-01-10"; k.installments = 12; k.source_id = 1; const int kid = c.addContract(k, { { sv, "ΚΑΘΑΡΙΣΜΑ", 120, 0 } }); if (kid <= 0) std::printf("contract: %s\n", c.takeLastError().c_str());
    CHECK(kid > 0);
    Note note; note.title = "ΣΗΜ"; CHECK(c.addNote(note));
    const std::string now = State(c), schema = Schema(c); const auto client = Sql(c, "SELECT * FROM charges WHERE user_id = " + std::to_string(cl));
    auto g = c.rewindGroups(T); std::set<std::string> kinds; for (auto& x : g) { kinds.insert(x.kind); std::printf("  %s «%s»\n", Line(x).c_str(), x.title.c_str()); }
    CHECK(g.size() == 4 && kinds == (std::set<std::string>{ "building", "user", "catalog", "notes" }));
    const std::string bk = "building:" + std::to_string(bid), uk = "user:" + std::to_string(cl);
    // looking only
    auto r = c.rewindTo(T, { bk }, true, "δοκιμή"); CHECK(r.ok && State(c) == now && Schema(c) == schema);
    // the building's expenses go back; the client, the service and the note stay as they are
    const long long T2 = Last(c);
    r = c.rewindTo(T, { bk }, false, "Επιστροφή"); if (!r.ok) std::printf("%s\n", r.error.c_str()); CHECK(r.ok && r.kept.empty());
    CHECK(Schema(c) == schema && Sql(c, "SELECT * FROM fund_moves") == fund0 && Sql(c, "SELECT * FROM monthly_bills") == bills0);
    CHECK(client.size() == 13 && Sql(c, "SELECT * FROM charges WHERE user_id = " + std::to_string(cl)) == client);
    CHECK(One(c, "SELECT COUNT(*) FROM notes") == 1 && One(c, "SELECT COUNT(*) FROM services WHERE label = 'ΝΕΑ'") == 1); Sound(c);
    CHECK(One(c, "SELECT COUNT(*) FROM audit_log WHERE reason = 'Επιστροφή'") > 0 && c.rewindGroups(T).size() == 3);
    month("2025-02", 90); CHECK(c.takeLastError().empty());                       // and the building goes on from there
    // back to before the going back
    r = c.rewindTo(T2, { bk }, false, "Αναίρεση"); CHECK(r.ok && State(c) == now && Schema(c) == schema); Sound(c);
    // the catalogue goes back but its new service is still used: it stays, and it is said
    r = c.rewindTo(T, { "catalog" }, false, "Επιστροφή"); CHECK(r.ok && r.kept.size() == 1 && r.kept[0].second == "ΝΕΑ" && One(c, "SELECT COUNT(*) FROM services WHERE label = 'ΝΕΑ'") == 1); Sound(c);
    // everything
    std::vector<std::string> all; for (auto& x : c.rewindGroups(T)) all.push_back(x.key);
    r = c.rewindTo(T, all, false, "Επιστροφή"); if (!r.ok) std::printf("%s\n", r.error.c_str()); CHECK(r.ok && State(c) == atT && c.rewindGroups(T).empty()); Sound(c);
    CHECK(One(c, "SELECT COUNT(*) FROM sqlite_master a JOIN sqlite_master b ON b.tbl_name = a.tbl_name AND b.type = 'trigger' AND b.name NOT GLOB 'audit_*' AND b.rowid > a.rowid WHERE a.type = 'trigger' AND a.name GLOB 'audit_charges_*'") == 0);      // the log still writes first
    CHECK(!c.rewindTo(T, { uk }, false, "").ok && State(c) == atT); c.takeLastError();

    gWhat = "backup"; before = State(c);
    CHECK(!c.restoreBackup(file, safety)); CHECK(!c.restoreBackup((dir / "nothing.db").string(), safety)); CHECK(State(c) == before); c.takeLastError();
    CHECK(c.rewindTo(T2, { bk, uk }, false, "Αναίρεση").ok); before = State(c); CHECK(before != atT);
    { std::ofstream a(dir / "backups" / "s_audit_anchor.txt", std::ios::app); a << "2025-01-01 " << Last(c) << " " << Sql(c, "SELECT hash FROM audit_log ORDER BY id DESC LIMIT 1")[0][0] << " " << Sql(c, "SELECT hash FROM audit_log WHERE hash IS NOT NULL ORDER BY id LIMIT 1")[0][0] << "\n"; }
    if (!c.restoreBackup(backup, safety)) { std::printf("%s\n", c.takeLastError().c_str()); CHECK(false); }
    CHECK(State(c) == atT && fs::exists(safety));
    }
    { SqliteConn c(file); const std::string e = c.takeLastError(); if (!e.empty()) std::printf("%s\n", e.c_str()); CHECK(e.empty()); Sound(c);
      CHECK(One(c, "SELECT COUNT(*) FROM audit_log WHERE action_type = 'RESTORED'") == 1);
      bool listed = false; for (auto& x : c.listBackups()) if (fs::equivalent(x.path, safety)) listed = x.ok; CHECK(listed);
      CHECK(c.restoreBackup(safety, safety)); CHECK(State(c) == before); }             // and forward again
    { SqliteConn c(file); CHECK(c.takeLastError().empty() && State(c) == before); Sound(c); }
}

static void Copy(const fs::path& dir, const fs::path& src) {
    gWhat = src.filename().string(); const fs::path to = dir / src.filename(); fs::copy_file(src, to);
    if (fs::exists(src.string() + "-wal")) fs::copy_file(src.string() + "-wal", to.string() + "-wal");
    SqliteConn c(to.string()); c.takeLastError(); if (!c.verifyAuditLog().ok) std::printf("(%s: its own check already complains)\n", gWhat.c_str());
    // a moment = the end of one second's changes, as the screen offers them
    std::vector<long long> at; for (auto& r : Sql(c, "SELECT MAX(id) FROM audit_log GROUP BY changed_at ORDER BY 1")) at.push_back(std::atoll(r[0].c_str()));
    const std::string start = State(c), schema = Schema(c); std::mt19937 rng(7); int one = 0, whole = 0, refused = 0, kept = 0; size_t most = 0;
    const int turns = src.stem() == "small" ? 60 : 4;
    for (int i = 0; i < turns && at.size() > 1; i++) {
        const long long T = turns > (int)at.size() ? at[i % at.size()] : at[rng() % at.size()]; gWhat = src.filename().string() + " after " + std::to_string(T);
        const auto g = c.rewindGroups(T); if (g.empty()) continue; most = std::max(most, g.size());
        const long long mark = Last(c);
        const auto& pick = g[rng() % g.size()]; auto r = c.rewindTo(T, { pick.key }, false, "δοκιμή");
        if (r.ok) {
            one++; kept += (int)r.kept.size(); std::set<std::string> want, have; for (auto& x : g) if (x.key != pick.key) want.insert(Line(x));
            for (auto& x : c.rewindGroups(T)) have.insert(Line(x));
            if (r.kept.empty() && want != have) { CHECK(want == have); std::printf("  %s\n", pick.key.c_str()); for (auto& x : want) if (!have.count(x)) std::printf("   lost %s\n", x.c_str()); for (auto& x : have) if (!want.count(x)) std::printf("   new %s\n", x.c_str()); }
            CHECK(Sql(c, "PRAGMA foreign_key_check").empty());
            std::vector<std::string> back; for (auto& x : c.rewindGroups(mark)) back.push_back(x.key);
            if (!back.empty()) { auto u = c.rewindTo(mark, back, false, "αναίρεση"); if (!u.ok) std::printf("  undo: %s\n", u.error.c_str()); CHECK(u.ok); }
            CHECK(State(c) == start);
        } else { refused++; std::printf("  refused %s after %lld: %s\n", pick.key.c_str(), T, r.error.c_str()); c.takeLastError(); CHECK(State(c) == start); }
        std::vector<std::string> all; for (auto& x : g) all.push_back(x.key);
        r = c.rewindTo(T, all, true, "δοκιμή"); if (!r.ok) { std::printf("  all after %lld: %s\n", T, r.error.c_str()); c.takeLastError(); } CHECK(r.ok); whole += r.ok;
        CHECK(Schema(c) == schema);
    }
    gWhat = src.filename().string(); Sound(c);
    std::printf("%s: one thing %d times, everything %d, refused %d, kept rows %d, most groups %d\n", gWhat.c_str(), one, whole, refused, kept, (int)most);
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const auto dir = fs::temp_directory_path() / ("bmanager_rewind_test_" + (argc > 1 ? fs::path(argv[1]).stem().string() : std::string("made"))); fs::remove_all(dir); fs::create_directories(dir);
    if (argc < 2) Scenario(dir);
    for (int i = 1; i < argc; i++) Copy(dir, argv[i]);
    std::error_code ec; fs::remove_all(dir, ec);
    if (fails) std::printf("rewind_test: %d FAILED\n", fails); else std::printf("rewind_test: all passed\n");
    return fails ? 1 : 0;
}
