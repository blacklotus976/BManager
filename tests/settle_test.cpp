// Εκκαθάριση με συνεργάτη (v45): the numbers (src/Settle.h), and SqliteConn's rules: only jobs the client paid in full,
// one Εκκαθάριση per job, what we owe the partner put in the books, settled jobs and closed Εκκαθαρίσεις frozen.
#include "SqliteConn.h"
#include "Settle.h"
#include "Money.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); fails++; } } while (0)

static std::string One(SqliteConn& db, const std::string& sql) {
    std::vector<std::string> c; std::vector<std::vector<std::string>> rows; std::string err;
    db.executeRawQuery(sql, c, rows, err);
    return rows.empty() || rows[0].empty() ? "(none)" : rows[0][0];
}
static int AddCharge(SqliteConn& db, int user, int svc, int m, double due, double paid) {
    Payment p; p.user_id = user; p.service_id = svc; p.year = 2026; p.month = m; p.day = 10;
    p.amount_due = due; p.amount_paid = paid; p.status = "pending"; p.direction = "in";
    return db.addPaymentsWithReceipt({ p }, "", nullptr);
}

int main() {
    // ---- the numbers: the 100 € example (ΦΠΑ 24%, partner 60%)
    {   SettleNumbers n = ComputeSettle(100, 60, 24, 0, 0, 0);
        CHECK(n.gross == 10000 && n.net == 8065 && n.vat == 1935);
        CHECK(n.partnerShare == 4839 && n.partnerVat == 1161 && n.payable == 6000);
        CHECK(n.ourProfit == 3226 && n.vatToState == 774);
        // deductions at the three places: 12.40 before the ΦΠΑ step, 10 before the split, 5 after it (off our part)
        SettleNumbers c = ComputeSettle(100, 60, 24, 12.40, 10, 5);
        CHECK(c.taxed == 8760 && c.net == 7065 && c.vat == 1695 && c.base == 6065);
        CHECK(c.partnerShare == 3639 && c.partnerVat == 873 && c.payable == 4512 && c.ourProfit == 1926 && c.vatToState == 822);
        // a partner without ΦΠΑ
        SettleNumbers z = ComputeSettle(100, 60, 24, 0, 0, 0, false);
        CHECK(z.partnerVat == 0 && z.payable == 4839 && z.vatToState == 1935);
    }

    std::filesystem::path dir = std::filesystem::temp_directory_path() / "bmanager_settle_test";
    std::filesystem::remove_all(dir); std::filesystem::create_directories(dir);
    {
        SqliteConn db((dir / "data.db").string());
        CHECK(db.takeLastError().empty());
        User u; u.full_name = "ΠΕΛΑΤΗΣ"; db.addUser(u);
        const int user = 1;
        Service s; s.label = "Απολύμανση"; s.suggested_price = 100; const int svc = db.addServiceGetId(user, s);
        Partner pa; pa.name = "Συνεργάτης Α"; const int pid = db.savePartner(pa);
        Partner pb; pb.name = "Συνεργάτης Β"; const int pid2 = db.savePartner(pb);
        CHECK(svc > 0 && pid > 0 && pid2 > 0);

        // a service's suggested split
        double pct = 0, vat = 0;
        CHECK(!db.getServiceSplit(svc, pct, vat) && pct < 0);
        CHECK(db.setServiceSplit(svc, 60, 24) && db.getServiceSplit(svc, pct, vat) && pct == 60 && vat == 24);

        // three jobs: paid in full, paid in part, paid in full with costs
        const int full = AddCharge(db, user, svc, 1, 100, 100), part = AddCharge(db, user, svc, 2, 100, 30), costly = AddCharge(db, user, svc, 3, 100, 100);
        CHECK(full > 0 && part > 0 && costly > 0);
        DataConn::SettleTerms t; t.charge_id = full; t.partner_id = pid; t.partner_pct = 60; t.vat_rate = 24;
        CHECK(db.setSettleTerms(t));
        t.charge_id = part; CHECK(db.setSettleTerms(t));
        t.charge_id = costly; t.costs = { { -1, "Προϊόντα", 12.40, "before_vat" }, { -1, "Υπάλληλος", 10, "before_split" }, { -1, "Μεταφορικά", 5, "after_split" } };
        CHECK(db.setSettleTerms(t));
        CHECK(db.getSettleTerms(costly).costs.size() == 3 && db.getSettleTerms(full).costs.empty() && db.getSettleTerms(999).charge_id == -1);
        t.charge_id = full; t.partner_pct = 120; CHECK(!db.setSettleTerms(t)); db.takeLastError();
        t.partner_pct = 60; t.partner_id = -1; CHECK(!db.setSettleTerms(t)); db.takeLastError();

        // the partner's tab: three jobs, one not fully paid; nothing owed to him yet
        auto rows = db.settleRows(pid, false);
        CHECK(rows.size() == 3);
        int fullyPaid = 0; for (auto& r : rows) fullyPaid += r.fullyPaid;
        CHECK(fullyPaid == 2);
        for (auto& r : rows) if (r.charge_id == costly) CHECK(r.ded_before_vat == 12.40 && r.ded_before_split == 10 && r.ded_after_split == 5 && r.kind == "service");
        { DataConn::SettleTerms bad = t; bad.costs = { { -1, "x", 1, "ours" } }; CHECK(!db.setSettleTerms(bad)); db.takeLastError(); }
        CHECK(db.settleRows(pid2, true).empty());
        CHECK(One(db, "SELECT COUNT(*) FROM charges WHERE direction = 'out'") == "0");

        // refused: the unpaid job, another partner's, nothing
        CHECK(db.applySettlement(pid, { full, part }, "2026-12-07", "charge", "") == -1); db.takeLastError();
        CHECK(db.applySettlement(pid2, { full }, "2026-12-07", "charge", "") == -1); db.takeLastError();
        CHECK(db.applySettlement(pid, {}, "2026-12-07", "charge", "") == -1); db.takeLastError();
        CHECK(One(db, "SELECT COUNT(*) FROM settlements") == "0");

        // the Εκκαθάριση of the two paid jobs
        const int sid = db.applySettlement(pid, { full, costly }, "2026-12-07", "paid", "πρώτη");
        CHECK(sid > 0);
        CHECK(One(db, "SELECT gross || '/' || net || '/' || vat || '/' || partner_share || '/' || partner_vat || '/' || payable || '/' || our_profit FROM settlement_lines WHERE charge_id = " + std::to_string(full))
              == "100.0/80.65/19.35/48.39/11.61/60.0/32.26");
        CHECK(One(db, "SELECT payable || '/' || our_profit FROM settlement_lines WHERE charge_id = " + std::to_string(costly)) == "45.12/19.26");
        // what we owe him: one paid-out line per job, to him, owed
        CHECK(One(db, "SELECT COUNT(*) || '/' || SUM(CAST(ROUND(amount_due*100) AS INTEGER)) FROM charges WHERE direction = 'out' AND status = 'pending'") == "2/10512");
        CHECK(One(db, "SELECT COUNT(*) FROM partner_costs WHERE partner_id = " + std::to_string(pid)) == "2");
        CHECK(One(db, "SELECT c.amount_due FROM settlement_lines l JOIN charges c ON c.id = l.cost_charge_id WHERE l.charge_id = " + std::to_string(full)) == "60.0");
        auto ss = db.getSettlements(pid);
        CHECK(ss.size() == 1 && ss[0].lines == 2 && ToCents(ss[0].payable) == 10512 && ss[0].status == "applied" && ss[0].cutoff_rule == "paid");
        CHECK(db.settleRows(pid, false).size() == 1 && db.settleRows(pid, true).size() == 3);
        // the main screen's figures: payable 105.12 to him, profit 32.26 + 19.26, ΦΠΑ to the state = ΦΠΑ − his ΦΠΑ; one job still waits
        auto tt = db.settleTotals("2026-12-01", "2026-12-31");
        CHECK(tt.settled == 2 && ToCents(tt.payable) == 10512 && ToCents(tt.profit) == 5152 && tt.waiting == 1);
        CHECK(ToCents(tt.vatToState) == ToCents(tt.vat) - ToCents(tt.partnerVat) && ToCents(tt.partnerShare) + ToCents(tt.partnerVat) == 10512);
        CHECK(db.settleTotals("2027-01-01", "").settled == 0);
        // every euro charged is accounted for: ΦΠΑ to the state + the partner + deductions + ours
        CHECK(ToCents(tt.gross) == ToCents(tt.vatToState) + ToCents(tt.payable) + ToCents(tt.deductions) + ToCents(tt.profit));
        auto oc = db.settleOpenCounts();
        CHECK(oc.count(pid) == 1 && oc[pid].first == 0 && oc[pid].second == 1);     // the part-paid job waits for its client

        // once settled: not again, terms / costs / what was billed frozen, not deleted
        CHECK(db.applySettlement(pid, { full }, "2026-12-08", "charge", "") == -1); db.takeLastError();
        t.charge_id = full; t.partner_id = pid; t.partner_pct = 50; t.costs.clear();
        CHECK(!db.setSettleTerms(t) && db.takeLastError().find("εκκαθαριστεί") != std::string::npos);
        { Payment e = db.getPaymentById(full); e.amount_due = 120; e.amount_paid = 100;
          CHECK(!db.editPayment(full, e)); db.takeLastError(); }
        CHECK(!db.removePayment(full)); db.takeLastError();
        CHECK(ToCents(db.getPaymentById(full).amount_due) == 10000);

        // closing is final
        CHECK(db.closeSettlement(sid) && db.getSettlements(pid)[0].status == "closed");
        CHECK(!db.closeSettlement(sid)); db.takeLastError();
        CHECK(!db.closeSettlement(999)); db.takeLastError();

        // the part-paid job, once paid in full, can be settled on its own
        { Payment e = db.getPaymentById(part); e.amount_paid = 100; CHECK(db.editPayment(part, e)); }
        CHECK(db.applySettlement(pid, { part }, "2026-12-09", "charge", "") > 0);
        CHECK(One(db, "SELECT cutoff_date FROM settlement_lines WHERE charge_id = " + std::to_string(part)) == "2026-02-10");
        // what the Εκκαθάριση owes the partner counts as the cost of the job it settled: its service, its date (not the
        // settlement's), so the service shows its final profit
        {
            const std::string pay = One(db, "SELECT printf('%.2f', payable) FROM settlement_lines WHERE charge_id = " + std::to_string(full));
            const std::string jan = One(db, "SELECT substr(charge_date,1,7) FROM charges WHERE id = " + std::to_string(full));
            double cost = -1, charged = -1;
            for (auto& r : db.profitAnalysis(jan + "-01", jan + "-31")) if (r.kind == "service" && r.label == "Απολύμανση") { cost = r.cost; charged = r.charged; }
            char b[32]; std::snprintf(b, sizeof b, "%.2f", cost);
            CHECK(charged == 100 && pay == b);
            double decCost = 0; for (auto& r : db.profitAnalysis("2026-12-01", "2026-12-31")) decCost += r.cost;
            CHECK(decCost == 0);                                              // nothing left dated on the settlement day
            double all = 0, paySum = std::atof(One(db, "SELECT TOTAL(payable) FROM settlement_lines").c_str());
            for (auto& r : db.profitAnalysis("", "")) all += r.cost;
            CHECK(std::fabs(all - paySum) < 0.005);                           // every settled euro is counted, once
        }
        CHECK(db.verifyAuditLog().ok);
    }
    std::error_code ec; std::filesystem::remove_all(dir, ec);
    std::printf(fails ? "%d FAILED\n" : "settle_test: all passed\n", fails);
    return fails ? 1 : 0;
}
