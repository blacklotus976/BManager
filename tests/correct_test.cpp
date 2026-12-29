// Correcting the active month («Διόρθωση…»), many random months: residents who paid nothing, some or all, lines paid from the
// collections or the fund, a month given to the whole building and analysed later, older months still owed. After every step all
// the places that show the money must agree, and what is owed for the active month must never look like a debt to the fund.
// correct_test [first seed] [how many]
#include "SqliteConn.h"
#include "Money.h"
#include <sqlite3.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <random>
#include <set>

static int fails = 0, gSeed = 0, gStep = 0; static const char* gWhat = "";
#define CHECK(cond) do { if (!(cond)) { if (fails++ < 25) std::printf("FAIL line %d (seed %d, step %d, %s): %s\n", __LINE__, gSeed, gStep, gWhat, #cond); } } while (0)

using Rows = std::vector<std::vector<std::string>>;
using Key = std::pair<int, int>;                    // person, apartment
static Rows Sql(SqliteConn& c, const std::string& q) {
    std::vector<std::string> cols; Rows r; std::string err;
    if (!c.executeRawQuery(q, cols, r, err) || !err.empty()) { std::printf("sql: %s\n%s\n", err.c_str(), q.c_str()); fails++; }
    return r;
}
static long long One(SqliteConn& c, const std::string& q) { auto r = Sql(c, q); return r.empty() || r[0].empty() ? 0 : std::atoll(r[0][0].c_str()); }
static std::string Dump(const Rows& r) { std::string s; for (auto& x : r) { for (auto& y : x) s += y + "|"; s += "\n"; } return s; }
// everything a correction could touch, as text
static std::string State(SqliteConn& c) {
    std::string s; for (const char* t : { "charges", "payments", "allocations", "fund_moves", "monthly_bills", "monthly_bill_reasons", "bill_line_pays", "bill_whole_paid", "joint_shares", "joint_ops" })
        s += std::string(t) + "\n" + Dump(Sql(c, std::string("SELECT * FROM ") + t + " ORDER BY rowid"));
    return s;
}
static const std::string kC = "CAST(ROUND(";       // cents

struct World {
    SqliteConn& c; int bid = -1, bc = -1; std::vector<Key> who; long long start = 0;
    std::vector<int> users;
    // every screen's source, against each other
    void agree() {
        long long openOwed = 0, closedOwed = 0, linePays = 0, pot = 0, collected = 0;
        for (auto& b : c.getMonthlyBills(bid, "")) {
            const std::string op = std::to_string(b.op_id), id = std::to_string(b.id), batch = "(SELECT batch_id FROM joint_ops WHERE id = " + op + ")";
            const long long total = ToCents(b.total);
            // the expenses, the split, the operation and the charges all say the same total
            CHECK(One(c, "SELECT SUM(" + kC + "amount*100) AS INTEGER)) FROM monthly_bill_reasons WHERE bill_id = " + id) == total);
            CHECK(ToCents(c.getJointOpById(b.op_id).total) == total);
            CHECK(ToCents(c.getJointOpById(b.op_id).paid) == ToCents(b.collected));
            if (!b.whole) CHECK(One(c, "SELECT SUM(" + kC + "amount*100) AS INTEGER)) FROM joint_shares WHERE op_id = " + op) == total);
            else CHECK(One(c, "SELECT COUNT(*) FROM joint_shares WHERE op_id = " + op) == 0);
            CHECK(One(c, "SELECT SUM(" + kC + "amount_due*100) AS INTEGER)) FROM charges WHERE direction = 'in' AND batch_id = " + batch) == total);
            CHECK(ToCents(b.owed) == total - ToCents(b.collected));
            // one clean charge per person and apartment, nothing going out
            CHECK(One(c, "SELECT COUNT(*) FROM charges WHERE direction = 'out' AND batch_id = " + batch) == 0);
            CHECK(One(c, "SELECT COUNT(*) FROM (SELECT 1 FROM charges WHERE batch_id = " + batch + " GROUP BY user_id, apartment_id HAVING COUNT(*) > 1)") == 0);
            // each share: the split = what the apartment is shown to owe and to have paid
            std::map<Key, std::pair<long long, long long>> sh;
            for (auto& s : c.getBillShares(b.id)) { sh[{ s.user_id, s.apartment_id }] = { ToCents(s.amount), ToCents(s.paid) }; CHECK(ToCents(s.balance) == ToCents(s.amount) - ToCents(s.paid)); CHECK(s.balance > -0.001); }
            for (auto& w : c.getWholeBillPaid(b.id)) { auto& x = sh[{ w.user_id, w.apartment_id }]; x.first += ToCents(w.paid); x.second += ToCents(w.paid); }
            if (!b.whole) for (auto& s : c.pageShareRows(b.op_id, {}, {}, 0, 100)) {
                const auto x = sh[{ s.user_id, s.apartment_id }];
                CHECK(x.first == ToCents(s.amount) && x.second == ToCents(s.paid)); }
            if (b.status == "open") openOwed += ToCents(b.owed); else closedOwed += ToCents(b.owed);
            collected += ToCents(b.collected); linePays += ToCents(b.paid);
            if (b.status == "open") { pot += ToCents(b.collected) - (ToCents(b.paid) - ToCents(b.from_fund)); CHECK(pot >= 0); CHECK(ToCents(c.billCollectedUnspent(b.id)) == pot); }
            else CHECK(ToCents(b.paid) == total);
            for (auto& r : c.getBillReasons(b.id)) CHECK(ToCents(r.paid_amt) <= ToCents(r.amount));
        }
        // the money: what the fund had and what residents gave is in the fund, went to the expenses, or waits for the month
        CHECK(start + collected == ToCents(c.getFundBalance(bid)) + linePays + pot);
        CHECK(One(c, "SELECT COUNT(*) FROM charges x WHERE " + kC + "amount_paid*100) AS INTEGER) <> (SELECT COALESCE(SUM(" + kC + "amount*100) AS INTEGER)),0) FROM allocations WHERE charge_id = x.id)") == 0);
        CHECK(One(c, "SELECT COUNT(*) FROM payments p WHERE " + kC + "amount*100) AS INTEGER) < (SELECT COALESCE(SUM(" + kC + "amount*100) AS INTEGER)),0) FROM allocations WHERE payment_id = p.id)") == 0);
        // whose debt: the active month's to the month, a closed one's to the fund. Everywhere the same
        long long cost = 0, dep = 0; for (auto& r : c.residentOwingsByMonth()) { if (r.to == "cost") cost += ToCents(r.owed); else if (r.to == "deposit") dep += ToCents(r.owed); else CHECK(!"an unknown debt"); }
        CHECK(cost == openOwed && dep == closedOwed);
        long long aOpen = 0, aClosed = 0; for (auto& a : c.apartmentCharges(users)) (a.status == "open" ? aOpen : aClosed) += ToCents(a.balance);
        CHECK(aOpen == openOwed && aClosed == closedOwed);
        long long pMonth = 0, pAll = 0; for (auto& a : c.pageAptResidents(bid, false, "", {}, 0, 100)) { pMonth += ToCents(a.owedMonth); pAll += ToCents(a.owed); }
        long long wholeOpen = 0, wholeAll = 0;            // owed by the building as one: no apartment shows it
        for (auto& b : c.getMonthlyBills(bid, "")) for (auto& s : c.getBillShares(b.id)) if (s.apartment_id <= 0) { wholeAll += ToCents(s.balance); if (b.status == "open") wholeOpen += ToCents(s.balance); }
        CHECK(pMonth == openOwed - wholeOpen && pAll == openOwed + closedOwed - wholeAll);
        { const auto v = c.sumAptResidents(bid, false, ""); CHECK(v.size() == 2 && ToCents(v[0]) == pAll && ToCents(v[1]) == pMonth); }
        for (auto& m : c.manageScores("", "")) { CHECK(ToCents(m.activeOwed) == openOwed); CHECK(ToCents(m.renewed) == 0); }
    }
};

static void Run(const std::filesystem::path& dir, int seed) {
    gSeed = seed; gStep = 0; gWhat = "setup";
    std::mt19937 rng(seed); auto rnd = [&](int a, int b) { return a + (int)(rng() % (unsigned)(b - a + 1)); };
    SqliteConn c((dir / ("c" + std::to_string(seed) + ".db")).string());
    World w{ c };
    Building b; b.address = "ΤΥΧΑΙΑ " + std::to_string(seed); w.bid = c.addBuilding(b); CHECK(c.setBuildingManaged(w.bid, true));
    w.bc = c.buildingClientId(w.bid);
    std::vector<int> apt; for (const char* l : { "Α1", "Α2", "Α3", "Α4" }) apt.push_back(c.addApartment(w.bid, l));
    for (int i = 0; i < 2; i++) { DataConn::Resident r; r.apartment_id = apt[i]; r.full_name = i ? "ΔΥΟ" : "ΕΝΑ"; r.start_date = "2025-01-01"; CHECK(c.addResident(r) > 0); }
    int U1 = -1, U2 = -1; for (auto& r : c.getResidents(w.bid, false)) (r.apartment_id == apt[0] ? U1 : U2) = r.user_id;
    w.who = { { U1, apt[0] }, { U2, apt[1] }, { w.bc, apt[2] }, { U1, apt[3] } };      // Α3 empty (the building's card), Α4 paid by the first resident too
    w.users = { U1, U2, w.bc };
    w.start = rnd(0, 6) * 15000; if (w.start) CHECK(c.fundAdjust(w.bid, FromCents(w.start), "2025-01-01", "Αρχικό", true) > 0);

    int month = 0, bill = -1; const int steps = 90; int redone = 0, kept = 0;
    auto split = [&](long long total, bool equal) {       // the shares, some of them empty
        std::vector<JointShare> s; long long left = total;
        for (size_t i = 0; i < w.who.size(); i++) { long long x = i + 1 == w.who.size() ? left : equal ? total / 4 : rng() % 4 == 0 ? 0 : (long long)(rng() % (unsigned long long)(left + 1)); left -= x;
            if (x > 0) { JointShare j; j.user_id = w.who[i].first; j.apartment_id = w.who[i].second; j.amount = FromCents(x); s.push_back(j); } }
        return s; };
    auto sumOf = [](const std::vector<DataConn::BillReason>& r) { long long t = 0; for (auto& x : r) t += ToCents(x.amount); return t; };
    auto cur = [&] { for (auto& x : c.getMonthlyBills(w.bid, "")) if (x.id == bill) return x; return DataConn::MonthlyBill(); };
    auto paidBy = [&](bool perApt) { std::map<Key, long long> m;          // what each one has given for the month
        const auto wp = c.getWholeBillPaid(bill); long long g = 0;
        for (auto& x : wp) { m[{ x.user_id, perApt ? x.apartment_id : 0 }] += ToCents(x.paid); g += ToCents(x.paid); }
        for (auto& s : c.getBillShares(bill)) m[{ s.user_id, perApt ? s.apartment_id : 0 }] += ToCents(s.paid);
        if (!wp.empty() && !cur().whole) m[{ w.bc, 0 }] -= g;
        for (auto it = m.begin(); it != m.end();) it = it->second == 0 ? m.erase(it) : std::next(it);
        return m; };
    for (gStep = 1; gStep <= steps; gStep++) {
        const std::string day = "2025-" + std::string(month < 10 ? "0" : "") + std::to_string(std::max(month, 1)) + "-15";
        if (bill < 0) {
            gWhat = "new month"; if (month >= 12) break; month++;
            char ym[16]; std::snprintf(ym, sizeof ym, "2025-%02d", month);
            std::vector<DataConn::BillReason> rs; DataConn::BillReason fee; fee.reason = "Αμοιβή διαχείρισης"; fee.amount = FromCents(rnd(0, 3) * 500); fee.is_fee = true; rs.push_back(fee);
            for (int i = 0, n = rnd(1, 3); i < n; i++) rs.push_back({ i == 0 ? "ΔΕΗ" : i == 1 ? "ΕΥΔΑΠ" : "Καθαριότητα", FromCents(rnd(1, 20000)) });
            bill = c.addMonthlyBill(w.bid, ym, "", rs, rng() % 4 == 0 ? std::vector<JointShare>{} : split(sumOf(rs), rng() % 2)); CHECK(bill > 0);
            if (bill < 0) { std::printf("%s\n", c.takeLastError().c_str()); return; }
        } else switch (rnd(0, 9)) {
        case 0: case 1: case 2: {                          // someone pays, all or part, this month or an older one
            gWhat = "payment"; std::vector<std::pair<int, std::pair<int, double>>> open;
            for (auto& m : c.getMonthlyBills(w.bid, "")) for (auto& s : c.getBillShares(m.id)) if (ToCents(s.balance) > 0) for (int id : s.charges) { Payment p = c.getPaymentById(id); if (ToCents(p.balance) > 0) open.push_back({ s.user_id, { id, p.balance } }); }
            if (open.empty()) break;
            auto [u, x] = open[rng() % open.size()]; const long long all = ToCents(x.second), amt = rng() % 2 ? all : 1 + (long long)(rng() % (unsigned long long)all);
            MoneyPayment m; m.user_id = u; m.pay_date = day; m.method = "cash"; m.direction = "in"; m.amount = FromCents(amt); Allocation a; a.charge_id = x.first; a.amount = m.amount;
            CHECK(c.recordPayment(m, { a }, nullptr) > 0); break; }
        case 3: case 4: {                                  // an expense is paid, all or part
            gWhat = "expense paid"; std::vector<std::pair<int, double>> pick;
            for (auto& r : c.getBillReasons(bill)) if (!r.paid && rng() % 2) pick.push_back({ r.id, FromCents(1 + (long long)(rng() % (unsigned long long)std::max(1LL, ToCents(r.amount) - ToCents(r.paid_amt)))) });
            if (!c.payBillAmounts(bill, pick, day)) c.takeLastError();       // the fund did not have enough
            if (cur().status != "open") bill = -1;                          // that was the last one
            break; }
        case 5: {                                          // the whole building's month is analysed
            gWhat = "analysis"; auto m = cur(); if (!m.whole) break;
            std::vector<DataConn::WholeSplit> parts; long long left = ToCents(m.collected);
            for (auto& j : split(ToCents(m.total), false)) { DataConn::WholeSplit p; p.apartment_id = j.apartment_id; p.user_id = j.user_id; p.share = j.amount; const long long g = std::min(left, ToCents(j.amount)); p.paid = FromCents(g); left -= g; parts.push_back(p); }
            if (!c.splitWholeBill(bill, parts)) { std::printf("split: %s\n", c.takeLastError().c_str()); CHECK(false); } break; }
        case 6: {                                          // the rest of the expenses are paid: the month closes
            gWhat = "closing"; if (c.resolveMonthlyBill(bill, day)) bill = -1; else c.takeLastError(); break; }
        default: {                                         // the correction
            gWhat = "correction"; const auto before = cur(); auto rs = c.getBillReasons(bill); const auto old = rs;
            std::map<int, long long> linePaid; for (auto& r : old) if (ToCents(r.paid_amt) > 0) linePaid[r.id] = ToCents(r.paid_amt);
            const int kind = rnd(0, 5);                    // 0 same lines, 1 higher, 2 lower, 3 a new line, 4 one line out, 5 another name
            const size_t at = rng() % rs.size(); auto& L = rs[at];
            if (kind == 1) L.amount = FromCents(ToCents(L.amount) + rnd(1, 8000));
            if (kind == 2) L.amount = FromCents(std::max(L.is_fee ? 0LL : 1LL, ToCents(L.amount) - rnd(1, 8000)));
            if (kind == 3) rs.push_back({ "Ασανσέρ", FromCents(rnd(1, 9000)) });
            if (kind == 4 && rs.size() > 2 && !L.is_fee) rs.erase(rs.begin() + at);
            if (kind == 5 && !L.is_fee) L.reason += "*";
            const long long total = sumOf(rs); if (total <= 0) break;
            std::vector<JointShare> sh = rng() % 5 == 0 ? std::vector<JointShare>{} : split(total, rng() % 2);
            if (rng() % 2 && !before.whole) {              // often as people do: the same shares, one of them takes the difference
                std::map<Key, long long> s; for (auto& x : c.pageShareRows(before.op_id, {}, {}, 0, 100)) s[{ x.user_id, x.apartment_id }] = ToCents(x.amount);
                long long diff = total - ToCents(before.total); for (auto& [k, v] : s) { const long long x = std::max(-v, diff); if (diff > 0 || v > 0) { v += x; diff -= x; } }
                if (diff == 0) { sh.clear(); for (auto& [k, v] : s) if (v > 0) { JointShare j; j.user_id = k.first; j.apartment_id = k.second; j.amount = FromCents(v); sh.push_back(j); } } }
            // must it start over? someone gave more than all his new shares, or a paid line is gone or below what was paid
            std::map<Key, long long> target, tUser; if (sh.empty()) target[{ w.bc, 0 }] = total; for (auto& j : sh) target[{ j.user_id, j.apartment_id }] = ToCents(j.amount);
            for (auto& [k, t] : target) tUser[{ k.first, 0 }] += t;
            bool must = false; for (auto& [k, p] : paidBy(false)) if (p > (tUser.count(k) ? tUser[k] : 0)) must = true;
            if (before.analysed) for (auto& [k, p] : paidBy(true)) if (p > (target.count(k) ? target[k] : 0)) must = true;
            for (auto& [id, p] : linePaid) { bool ok = false; for (auto& r : rs) if (r.id == id && ToCents(r.amount) >= p) ok = true; if (!ok) must = true; }
            const auto givenBefore = paidBy(false); const long long fund = ToCents(c.getFundBalance(w.bid));
            const std::string pays = Dump(Sql(c, "SELECT id, user_id, amount, pay_date, direction FROM payments ORDER BY id")), all = State(c);
            const std::string others = "WHERE batch_id NOT IN (SELECT batch_id FROM joint_ops WHERE id = " + std::to_string(before.op_id) + ")";
            const std::string rest = Dump(Sql(c, "SELECT * FROM charges " + others)) + Dump(Sql(c, "SELECT * FROM allocations WHERE charge_id IN (SELECT id FROM charges " + others + ")"));
            double back = 0; const bool ok = c.editMonthlyBill(bill, "n", rs, sh, &back);
            CHECK(ok == !must); CHECK((back < 0) == must);
            if (!ok) {
                if (!must) { std::printf("edit: %s\n", c.takeLastError().c_str()); break; }
                c.takeLastError(); CHECK(State(c) == all);                 // only asked: nothing changed
                if (rng() % 4 == 0) break;                                 // «Πίσω»
                gWhat = "from the start"; redone++;
                if (!c.redoMonthlyBill(bill, "n", rs, sh)) { std::printf("redo: %s\n", c.takeLastError().c_str()); CHECK(false); break; }
                const auto m = cur();
                CHECK(m.status == "open" && ToCents(m.collected) == 0 && ToCents(m.paid) == 0 && ToCents(m.from_fund) == 0 && ToCents(m.owed) == total && !m.analysed);
                CHECK(ToCents(c.getFundBalance(w.bid)) == fund + ToCents(before.from_fund));
                CHECK(paidBy(true).empty() && c.getWholeBillPaid(bill).empty());
                CHECK(One(c, "SELECT COUNT(*) FROM payments p WHERE NOT EXISTS (SELECT 1 FROM allocations a WHERE a.payment_id = p.id)") == 0);     // no money left hanging
            } else {
                kept++; CHECK(paidBy(false) == givenBefore);               // what each one gave is still his, payment by payment
                CHECK(Dump(Sql(c, "SELECT id, user_id, amount, pay_date, direction FROM payments ORDER BY id")) == pays);
                long long p0 = 0, p1 = 0; for (auto& [id, p] : linePaid) p0 += p; for (auto& r : c.getBillReasons(bill)) p1 += ToCents(r.paid_amt); CHECK(p0 == p1);
                if (cur().status == "open") CHECK(ToCents(c.getFundBalance(w.bid)) == fund);
            }
            // the split is exactly the new one
            const auto m = cur(); CHECK(ToCents(m.total) == total && m.whole == sh.empty());
            std::map<Key, long long> got; for (auto& s : c.getBillShares(bill)) if (!m.analysed || s.apartment_id > 0) got[{ s.user_id, std::max(s.apartment_id, 0) }] += ToCents(s.amount);
            if (m.analysed) for (auto& x : c.getWholeBillPaid(bill)) if (ToCents(x.paid) > 0) got[{ x.user_id, x.apartment_id }] += ToCents(x.paid);
            CHECK(got == target);
            // the older months are as they were
            CHECK(Dump(Sql(c, "SELECT * FROM charges " + others)) + Dump(Sql(c, "SELECT * FROM allocations WHERE charge_id IN (SELECT id FROM charges " + others + ")")) == rest);
            if (m.status != "open") bill = -1;
        } }
        w.agree();
    }
    gWhat = "end"; CHECK(One(c, "SELECT COUNT(*) FROM pragma_foreign_key_check") == 0);
    auto chk = c.verifyAuditLog(); for (auto& pr : chk.problems) std::printf("audit: %s\n", pr.c_str()); CHECK(chk.ok);
    std::printf("seed %d: %d months, %d corrections kept the money, %d started over\n", seed, month, kept, redone);
}

// a month corrected with the older versions: money «moved» as an out and an in, a refund given back, one waiting; the total never followed
static void Old(const std::filesystem::path& dir) {
    gSeed = -1; gStep = 0; gWhat = "old data";
    const std::string file = (dir / "old.db").string(); std::string raw; int bill = -1, bid = -1, U = -1, a1 = -1, a2 = -1;
    { SqliteConn c(file); Building b; b.address = "ΠΑΛΙΑ 1"; bid = c.addBuilding(b); c.setBuildingManaged(bid, true); a1 = c.addApartment(bid, "Α1"); a2 = c.addApartment(bid, "Α2");
      DataConn::Resident r; r.apartment_id = a1; r.full_name = "ΕΝΑ"; r.start_date = "2025-01-01"; c.addResident(r); U = c.getResidents(bid, false)[0].user_id;
      JointShare s; s.user_id = U; s.apartment_id = a1; s.amount = 100; JointShare t = s; t.apartment_id = a2; t.amount = 40;
      bill = c.addMonthlyBill(bid, "2025-01", "", { { "ΔΕΗ", 140 } }, { s, t }); CHECK(bill > 0);
      int ch = -1; for (auto& x : c.getBillShares(bill)) if (x.apartment_id == a1) ch = x.charges[0];
      MoneyPayment m; m.user_id = U; m.pay_date = "2025-01-10"; m.amount = 100; m.method = "cash"; m.direction = "in"; Allocation a; a.charge_id = ch; a.amount = 100; CHECK(c.recordPayment(m, { a }, nullptr) > 0);
      // as the older correction left it: Α1 50, Α2 40: 40 moved to Α2, 10 given back
      const std::string batch = "(SELECT batch_id FROM joint_ops)", svc = "(SELECT service_id FROM charges LIMIT 1)", u = std::to_string(U);
      raw = "INSERT INTO charges (user_id, apartment_id, service_id, charge_date, amount_due, status, direction, batch_id) SELECT " + u + ", " + std::to_string(a1) + ", " + svc + ", '2025-01-31', 40, 'pending', 'out', " + batch + ";"
          "INSERT INTO payments (user_id, pay_date, amount, direction, method, notes, batch_id) VALUES (" + u + ", '2025-01-11', 40, 'out', 'unspecified', 'Μεταφορά από διόρθωση εξόδων 2025-01', " + batch + ");"
          "INSERT INTO allocations (payment_id, charge_id, amount) SELECT (SELECT MAX(id) FROM payments), (SELECT MAX(id) FROM charges), 40;"
          "INSERT INTO payments (user_id, pay_date, amount, direction, method, notes, batch_id) VALUES (" + u + ", '2025-01-11', 40, 'in', 'unspecified', 'Μεταφορά από διόρθωση εξόδων 2025-01', " + batch + ");"
          "INSERT INTO allocations (payment_id, charge_id, amount) SELECT (SELECT MAX(id) FROM payments), (SELECT id FROM charges WHERE apartment_id = " + std::to_string(a2) + "), 40;"
          "INSERT INTO charges (user_id, apartment_id, service_id, charge_date, amount_due, status, direction, batch_id) SELECT " + u + ", " + std::to_string(a1) + ", " + svc + ", '2025-01-31', 10, 'pending', 'out', " + batch + ";"
          "INSERT INTO payments (user_id, pay_date, amount, direction, method, batch_id) VALUES (" + u + ", '2025-01-12', 10, 'out', 'cash', " + batch + ");"
          "INSERT INTO allocations (payment_id, charge_id, amount) SELECT (SELECT MAX(id) FROM payments), (SELECT MAX(id) FROM charges), 10;"
          "UPDATE monthly_bills SET total = 90; DELETE FROM monthly_bill_reasons; INSERT INTO monthly_bill_reasons (bill_id, reason, amount, is_fee) SELECT id, 'ΔΕΗ', 90, 0 FROM monthly_bills; DELETE FROM joint_shares;"
          "INSERT INTO joint_shares (op_id, apartment_id, user_id, amount, included) SELECT 1, " + std::to_string(a1) + ", " + u + ", 50, 1; INSERT INTO joint_shares (op_id, apartment_id, user_id, amount, included) SELECT 1, " + std::to_string(a2) + ", " + u + ", 40, 1;"
          "PRAGMA user_version = 70;"; }
    { sqlite3* d = nullptr; sqlite3_open(file.c_str(), &d); char* err = nullptr;
      std::string off; sqlite3_stmt* st = nullptr; sqlite3_prepare_v2(d, "SELECT name FROM sqlite_master WHERE type = 'trigger' AND sql LIKE '%app_actor%'", -1, &st, nullptr);      // the log is not what is tested here
      while (sqlite3_step(st) == SQLITE_ROW) off += "DROP TRIGGER " + std::string((const char*)sqlite3_column_text(st, 0)) + ";"; sqlite3_finalize(st); raw = off + raw;
      if (sqlite3_exec(d, raw.c_str(), nullptr, nullptr, &err) != SQLITE_OK) { std::printf("raw: %s\n", err); fails++; } sqlite3_close(d); }
    SqliteConn c(file);
    CHECK(ToCents(c.getJointOpById(1).total) == 9000 && ToCents(c.getJointOpById(1).paid) == 9000);            // the upgrade put the total right
    for (auto& s : c.pageShareRows(1, {}, {}, 0, 10)) CHECK(ToCents(s.paid) == ToCents(s.amount));
    JointShare s; s.user_id = U; s.apartment_id = a1; s.amount = 70; JointShare t = s; t.apartment_id = a2; t.amount = 40; double back = 0;
    if (!c.editMonthlyBill(bill, "", { { "ΔΕΗ", 110 } }, { s, t }, &back)) { std::printf("old: %s\n", c.takeLastError().c_str()); CHECK(false); }
    const auto m = c.getMonthlyBills(bid, "2025-01").at(0); CHECK(ToCents(m.collected) == 9000 && ToCents(m.owed) == 2000);
    CHECK(One(c, "SELECT COUNT(*) FROM charges") == 2 && One(c, "SELECT COUNT(*) FROM payments") == 1 && One(c, "SELECT " + kC + "SUM(amount)*100) AS INTEGER) FROM payments") == 9000);     // one payment of 90: 100 less the 10 he got
    World w{ c }; w.bid = bid; w.users = { U }; w.agree();
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const int first = argc > 1 ? std::atoi(argv[1]) : 1, n = argc > 2 ? std::atoi(argv[2]) : 12;
    const auto dir = std::filesystem::temp_directory_path() / ("bmanager_correct_test_" + std::to_string(first));
    std::filesystem::remove_all(dir); std::filesystem::create_directories(dir);
    Old(dir);
    for (int s = first; s < first + n; s++) Run(dir, s);
    if (fails) std::printf("correct_test: %d FAILED\n", fails); else std::printf("correct_test: all passed\n");
    return fails ? 1 : 0;
}
