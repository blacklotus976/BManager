// Εκκαθάριση με συνεργάτη (v45): the numbers (src/Settle.h), and SqliteConn's rules: only jobs the client paid in full,
// one Εκκαθάριση per job, what we owe the partner put in the books, settled jobs and closed Εκκαθαρίσεις frozen.
#include "SqliteConn.h"
#include "Settle.h"
#include "Score.h"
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

        // the scores' own arithmetic
        CHECK(score::Days(30) == 100 && score::Days(75) == 50 && score::Days(400) == 0 && score::Clear(0, 0) == 100 && score::Clear(25, 100) == 75 && score::Clear(100, 100) == 0);
        CHECK(score::Median({ 5, 1, 3 }) == 3 && score::Against(100, 100) == 50 && score::Against(0, 100) == 0 && score::Against(-5, 100) == 0 && score::Against(300, 100) == 75 && score::Both(50, 50) == 50 && score::Both(100, 0) == 0);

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
        // what a client and a service bring: everything that came in, and after the Εκκαθάριση only our part
        auto only = [&](int by) { auto v = db.scoreRows(by, "", ""); return v.size() == 1 ? v[0] : DataConn::ScoreRow{}; };
        const auto before = only(0); CHECK(ToCents(before.kept) == 23000 && ToCents(before.waiting) == 23000 && ToCents(before.cleared) == 0 && ToCents(before.owed) == 7000 && before.jobs == 3 && before.profit == 50);
        const int sid = db.applySettlement(pid, { full, costly }, "2026-12-07", "paid", "πρώτη");
        CHECK(sid > 0);
        for (int by : { 0, 2 }) { const auto after = only(by); CHECK(ToCents(after.cleared) == 5152 && ToCents(after.waiting) == 3000 && ToCents(after.kept) == 8152 && ToCents(after.owed) == 7000 && after.delay == before.delay && after.often == 50 && after.clear > 76 && after.clear < 77); }
        CHECK(db.scoreRows(2, "", "1999-01-01").empty() && db.scoreRows(0, "", "1999-01-01").empty());           // a period before everything
        CHECK(db.scoreRows(2, "2999-01-01", "").empty());                                                      // one after: no service did anything in it
        CHECK(only(2).name == "Απολύμανση" && db.scoreRows(1, "", "").empty() && db.scoreRows(3, "", "").empty());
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

        // the history shows each job with its numbers and deductions
        {   const auto L = db.getSettlementLines(sid); CHECK(L.size() == 2);
            if (L.size() == 2) { CHECK(L[0].charge_id == full && ToCents(L[0].payable) == 6000 && ToCents(L[0].charged) == 10000 && ToCents(L[0].client_paid) == 10000 && L[0].service == "Απολύμανση");
                CHECK(L[1].charge_id == costly && ToCents(L[1].ded_before_vat) == 1240 && ToCents(L[1].ded_before_split) == 1000 && ToCents(L[1].ded_after_split) == 500 && ToCents(L[1].our_profit) == 1926); } }
        // what we owe the partner is one number everywhere (what the client still owes is not part of it)
        {   double owe = 0; for (auto& r : db.pagePartnerRows("", {}, 0, 100)) owe += r.owed; double st = 0; for (auto& r : db.partnerStats("", "")) st += r.owedNow;
            CHECK(ToCents(owe) == 10512 && ToCents(st) == 10512 && ToCents(db.cashNow().owedOut) == 10512 && ToCents(db.sumPartnerRows("")[1]) == 10512); }
        // undone: nothing owed, the jobs wait with their terms as they were; done again it is a new one
        {   const int again = db.applySettlement(pid, { full }, "2026-12-08", "charge", ""); CHECK(again == -1); db.takeLastError();
            CHECK(!db.undoSettlement(999)); db.takeLastError();
            const int cost1 = std::atoi(One(db, "SELECT cost_charge_id FROM settlement_lines WHERE charge_id = " + std::to_string(full)).c_str());
            CHECK(db.payOutCharge(cost1, 10, "2026-12-08"));
            CHECK(!db.undoSettlement(sid) && db.takeLastError().find("πληρωθεί") != std::string::npos);
            CHECK(One(db, "SELECT COUNT(*) FROM settlement_lines") == "2");
        }
        // closing is final
        CHECK(db.closeSettlement(sid) && db.getSettlements(pid)[0].status == "closed");
        CHECK(!db.closeSettlement(sid)); db.takeLastError();
        CHECK(!db.closeSettlement(999)); db.takeLastError();
        CHECK(!db.undoSettlement(sid)); db.takeLastError();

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
    // ---- v75: contracts once they are over, by service and partner; the store's products offered; the undo
    {
        std::filesystem::path d3 = dir / "many"; std::filesystem::create_directories(d3);
        SqliteConn c((d3 / "d.db").string());
        User x; x.full_name = "ΠΕΛΑΤΗΣ Μ"; CHECK(c.addUser(x)); const int u = c.pageUsers("ΠΕΛΑΤΗΣ Μ", 0, {}, 0, 10)[0].id;
        Service s1; s1.label = "Καθαρισμός"; s1.suggested_price = 50; const int a1 = c.addServiceGetId(-1, s1);
        Service s2; s2.label = "Απεντόμωση"; s2.suggested_price = 80; const int a2 = c.addServiceGetId(-1, s2);
        Partner pa; pa.name = "Α"; const int p1 = c.savePartner(pa); Partner pb; pb.name = "Β"; const int p2 = c.savePartner(pb);
        CHECK(c.setServiceSplit(a1, 60, 24) && c.setServiceSplit(a2, 50, 24));
        DataConn::StoreItem it; it.name = "Υγρό"; it.suggested_cost = 9; const int item = c.saveStoreItem(it); CHECK(item > 0);
        CHECK(c.addStorePurchase(item, 10, 3.0, 30.0, -1, "2026-01-01", "", true, "cash", "", "", "") > 0);
        auto V = [&](const std::string& q) { return One(c, q); };
        auto cents = [&](const std::string& q) { return std::atoll(V("SELECT CAST(ROUND(COALESCE((" + q + "),0)*100) AS INTEGER)").c_str()); };
        // a plain charge that names a partner and took products: nothing is deducted, they are offered (no price)
        Payment p; p.user_id = u; p.service_id = a1; p.year = 2026; p.month = 2; p.day = 1; p.amount_due = 124; p.amount_paid = 124; p.status = "pending"; p.direction = "in"; p.partner_id = p1;
        const int ch = c.addPaymentsWithReceipt({ p }, "", nullptr); CHECK(ch > 0 && c.logStoreUse(ch, { { item, "", "", 2, 0 } }, "2026-02-01"));
        auto row = [&](int partner, int job) { for (auto& r : c.settleRows(partner, true)) if (r.job_id == job) return r; return DataConn::SettleRow{}; };
        auto left = [](const DataConn::SettleRow& r) { return DataConn::settleOffersLeft(r.offers, r.costs).size(); };
        {   auto r = row(p1, ch); CHECK(r.charge_id == ch && r.costs.empty() && r.offers.size() == 1 && r.offers[0].label == "Υγρό x 2" && left(r) == 1 && r.partner_pct == 60 && ToCents(r.gross) == 12400);
            const auto v0 = c.dataVersion(); c.settleRows(p1, false); c.settleOpenCounts(); CHECK(c.dataVersion() == v0);                 // looking writes nothing
            CHECK(c.logStoreUse(ch, { { item, "", "", 1, 0 } }, "2026-02-01") && row(p1, ch).offers[0].label == "Υγρό x 3");
            auto t = c.getSettleTerms(ch); t.costs = { { -1, "Υγρό x 3", 0, "before_split", item } }; CHECK(!c.setSettleTerms(t)); c.takeLastError();      // its amount is the user's to type
            t.costs[0].amount = 7; t.costs.push_back({ -1, "Εργάτης", 5, "after_split" }); CHECK(c.setSettleTerms(t));
            r = row(p1, ch); CHECK(left(r) == 0 && r.offers.size() == 1 && ToCents(r.ded_before_split) == 700 && ToCents(r.ded_after_split) == 500);
            const std::string snap = "SELECT group_concat(reason || amount || stage) FROM settle_costs", before = V(snap), owed0 = V("SELECT COUNT(*) FROM charges");
            const int sid = c.applySettlement(p1, { ch }, "2026-03-01", "charge", ""); CHECK(sid > 0 && ToCents(c.cashNow().owedOut) > 0);
            CHECK(c.undoSettlement(sid) && c.getSettlements(p1).empty() && ToCents(c.cashNow().owedOut) == 0 && V("SELECT COUNT(*) FROM charges") == owed0 && V(snap) == before);
            const int s2id = c.applySettlement(p1, { ch }, "2026-03-01", "charge", ""); CHECK(s2id > sid && c.getSettlementLines(s2id).size() == 1);
            t.costs = {}; CHECK(!c.setSettleTerms(t)); c.takeLastError();
            CHECK(c.verifyAuditLog().ok); }
        // deductions bigger than the job: refused
        {   Payment q = p; q.month = 3; const int big = c.addPaymentsWithReceipt({ q }, "", nullptr); c.settleRows(p1, false); auto t = c.getSettleTerms(big); t.costs = { { -1, "Υλικά", 500, "before_split" } };
            CHECK(c.setSettleTerms(t) && c.applySettlement(p1, { big }, "2026-03-01", "charge", "") < 0); c.takeLastError();
            // another partner did it: the job, its deductions and the charge's name go to them; and an uncleared, unpaid charge can be deleted
            t.partner_id = p2; CHECK(c.setSettleTerms(t) && row(p1, big).charge_id < 0 && row(p2, big).costs.size() == 1 && c.getChargePartner(big) == p2);
            
            Payment n = p; n.month = 4; n.amount_paid = 0; const int un = c.addPaymentsWithReceipt({ n }, "", nullptr); CHECK(row(p1, un).charge_id == un);
            CHECK(c.removePayment(un) && V("SELECT COUNT(*) FROM settle_terms WHERE charge_id = " + std::to_string(un)) == "0"); }

        // the contract: service 1 three times (Α, Β, Α) for 100 €, service 2 twice (Β, nobody) for 200 €, 7 instalments
        DataConn::Contract k; k.user_id = u; k.source_type = "package"; k.source_id = c.createPackage("ΠΑΚΕΤΟ", "", "", { {a1, 3, 1, {}}, {a2, 2, 1, {}} }); k.label = "ΠΟΛΛΟΙ"; k.start_date = "2026-01-01"; k.installments = 7; k.months = 7;
        DataConn::ContractLine l1; l1.service_id = a1; l1.qty = 3; l1.total = 100; l1.partners = { p1, p2, p1 }; DataConn::ContractLine l2; l2.service_id = a2; l2.qty = 2; l2.total = 200; l2.partners = { p2, -1 };
        l1.itemsSet = l2.itemsSet = true; { DataConn::LineItem li; li.item_id = item; li.each = 1; l1.items = { li }; }
        k.lines = { l1, l2 };
        const int cid = c.addContract(k, { {a1, "Καθαρισμός", 100, 0}, {a2, "Απεντόμωση", 200, 0} }); if (cid <= 0) std::printf("contract: %s\n", c.takeLastError().c_str()); CHECK(cid > 0);
        const std::string id = std::to_string(cid);
        auto jobsOf = [&](int partner, int contract) { std::vector<DataConn::SettleRow> v; for (auto& r : c.settleRows(partner, true)) if (r.contract_id == contract) v.push_back(r); return v; };
        auto payAll = [&](int contract, int keep) {      // the client pays every charge of it but the last «keep»
            std::vector<std::string> col; std::vector<std::vector<std::string>> rows; std::string err;
            c.executeRawQuery("SELECT id, balance FROM charges WHERE contract_id = " + std::to_string(contract) + " AND direction = 'in' AND balance > 0.005 ORDER BY charge_date, id", col, rows, err);
            for (size_t i = 0; i + keep < rows.size(); i++) { const double b = std::atof(rows[i][1].c_str()); MoneyPayment m; m.user_id = u; m.pay_date = "2026-01-02"; m.amount = b; m.direction = "in"; m.method = "cash";
                CHECK(c.recordPayments({ { m, { {-1, std::atoi(rows[i][0].c_str()), b} } } })); } };
        auto ready = [&](int partner, int contract) { int n = 0; for (auto& r : jobsOf(partner, contract)) n += r.fullyPaid; return n; };
        const auto open0 = c.settleOpenCounts();      // Β has one more job, ready, from above
        payAll(cid, 1);      // one installment left: its services are there, none of them ready
        CHECK(jobsOf(p1, cid).size() == 1 && jobsOf(p2, cid).size() == 2 && ready(p1, cid) == 0 && ready(p2, cid) == 0 && c.settleOpenCounts() == open0 && c.settleOpenCounts()[p2] == std::make_pair(1, 2));
        { const auto w = jobsOf(p1, cid)[0]; CHECK(ToCents(w.balance) > 0 && c.applySettlement(p1, { w.job_id }, "2026-03-02", "charge", "") < 0); c.takeLastError(); }
        { const auto v0 = c.dataVersion(); c.settleRows(p1, false); c.settleOpenCounts(); CHECK(c.dataVersion() == v0); }
        payAll(cid, 0);
        // all of it paid: Α has the cleaning (2 of 3 times), Β the cleaning (1 of 3) and the pest control (1 of 2)
        auto j1 = jobsOf(p1, cid), j2 = jobsOf(p2, cid); CHECK(j1.size() == 1 && j2.size() == 2 && ready(p1, cid) == 1 && ready(p2, cid) == 2 && c.settleOpenCounts()[p2] == std::make_pair(3, 0));
        if (j1.size() == 1 && j2.size() == 2) {
            if (j2[0].service_id != a1) std::swap(j2[0], j2[1]);
            CHECK(ToCents(j1[0].gross) == 6667 && ToCents(j2[0].gross) == 3333 && ToCents(j2[1].gross) == 10000);
            CHECK(j1[0].service == "Καθαρισμός" && j2[1].service == "Απεντόμωση" && j1[0].partner_pct == 60 && j2[0].partner_pct == 60 && j2[1].partner_pct == 50 && j1[0].kind == "contract" && j1[0].fullyPaid);
            CHECK(left(j1[0]) == 1 && j1[0].offers[0].label == "Υγρό x 2" && left(j2[0]) == 1 && j2[0].offers[0].label == "Υγρό x 1" && j2[1].offers.empty());
            { auto t = c.getSettleTerms(j1[0].job_id); t.partner_id = p2; CHECK(!c.setSettleTerms(t)); c.takeLastError();
              t.partner_id = p1; t.costs = { { -1, "Υγρό x 2", 6, "before_split", item } }; CHECK(c.setSettleTerms(t) && ToCents(row(p1, j1[0].job_id).ded_before_split) == 600); }
            const int q1 = c.applySettlement(p1, { j1[0].job_id }, "2026-03-02", "paid", ""), q2 = c.applySettlement(p2, { j2[0].job_id, j2[1].job_id }, "2026-03-02", "charge", ""); CHECK(q1 > 0 && q2 > 0);
            CHECK(c.applySettlement(p1, { j1[0].job_id }, "2026-03-02", "charge", "") < 0); c.takeLastError();
            { auto L = c.getSettlementLines(q2); CHECK(L.size() == 2); for (auto& l : L) CHECK(l.service == "Απεντόμωση" ? ToCents(l.charged) == 20000 && ToCents(l.client_paid) == 20000 && ToCents(l.gross) == 10000 : ToCents(l.charged) == 10000 && ToCents(l.gross) == 3333); }
            // what is ours: the profit of the three jobs and the pest control nobody did for us
            {   long long kept = 0; const long long prof = cents("SELECT SUM(l.our_profit) FROM settlement_lines l JOIN settle_terms t ON t.id = l.job_id WHERE t.contract_id = " + id);
                for (auto& r : c.scoreRows(1, "", "")) kept += ToCents(r.kept); CHECK(kept == prof + 10000); }
            // every charge of a cleared contract is locked, not only its last
            { const int f1 = std::atoi(V("SELECT MIN(id) FROM charges WHERE contract_id = " + id).c_str()); CHECK(!c.removePayment(f1)); c.takeLastError(); }
            CHECK(c.undoSettlement(q2) && row(p2, j2[0].job_id).settlement_id < 0 && row(p1, j1[0].job_id).settlement_id == q1);
            // going back in time over an Εκκαθάριση: it leaves whole, what it owed too, and the other partner's stays
            const long long at = std::atoll(V("SELECT MAX(id) FROM audit_log").c_str()); const double owed = c.cashNow().owedOut;
            CHECK(c.applySettlement(p2, { j2[0].job_id }, "2026-03-03", "charge", "") > 0);
            std::vector<std::string> keys; for (auto& g : c.rewindGroups(at)) keys.push_back(g.key);
            const auto back = c.rewindTo(at, keys, false, "δοκιμή"); if (!back.ok) std::printf("rewind: %s\n", back.error.c_str());
            CHECK(back.ok && row(p2, j2[0].job_id).settlement_id < 0 && row(p1, j1[0].job_id).settlement_id == q1 && ToCents(c.cashNow().owedOut) == ToCents(owed));
        }
        CHECK(c.verifyAuditLog().ok);
        // a final sum given to services later, cancelled half way: a partner with two services has two jobs, over what was collected
        DataConn::Contract f; f.user_id = u; f.source_type = "service"; f.source_id = c.ensureContractSumService(); f.label = "ΤΕΛΙΚΟ"; f.start_date = "2027-06-01"; f.installments = 4; f.months = 12;
        const int fid = c.addContract(f, { {f.source_id, "ΤΕΛΙΚΟ", 1000, 0} }); CHECK(fid > 0);
        CHECK(c.distributeContract(fid, -1, { {a1, 1, 400, {p1}}, {a2, 1, 600, {p1}} }, "ΟΛΑ ΕΝΑΣ", "", ""));
        payAll(fid, 2); CHECK(jobsOf(p1, fid).size() == 2 && ready(p1, fid) == 0);                      // two installments still to come
        CHECK(c.cancelContract(fid, "δοκιμή")); { const std::string e = c.takeLastError(); if (!e.empty()) std::printf("cancel: %s\n", e.c_str()); }
        {   auto f1 = jobsOf(p1, fid); CHECK(f1.size() == 2 && ready(p1, fid) == 2); long long sum = 0; for (auto& r : f1) { sum += ToCents(r.gross); CHECK(ToCents(r.gross) == (r.service_id == a1 ? 20000 : 30000) && r.partner_pct == (r.service_id == a1 ? 60 : 50)); }
            CHECK(sum == 50000); if (f1.size() == 2) CHECK(c.applySettlement(p1, { f1[0].job_id, f1[1].job_id }, "2026-03-04", "charge", "") > 0); }
        // one price, paid in full and receipted, and only later given to services and partners: ready at once
        DataConn::Contract g = f; g.label = "ΑΡΓΟΤΕΡΑ"; g.start_date = "2026-01-01"; g.installments = 3; const int gid = c.addContract(g, { {g.source_id, "ΑΡΓΟΤΕΡΑ", 1000, 0} }); CHECK(gid > 0);
        payAll(gid, 0); CHECK(jobsOf(p1, gid).empty() && jobsOf(p2, gid).empty());           // nobody named yet
        {   const long long rec = std::atoll(V("SELECT COUNT(*) FROM receipts").c_str()); const double came = c.cashNow().moneyIn;
            if (!c.distributeContract(gid, -1, { {a1, 3, 100, {p1, p2, p1}}, {a2, 1, 700, {p2}} }, "ΜΕΤΑ ΤΗΝ ΕΞΟΦΛΗΣΗ", "", "")) { std::printf("late: %s\n", c.takeLastError().c_str()); CHECK(false); }
            auto g1 = jobsOf(p1, gid), g2 = jobsOf(p2, gid); CHECK(g1.size() == 1 && g2.size() == 2 && ready(p1, gid) == 1 && ready(p2, gid) == 2);
            for (auto& r : g2) CHECK(ToCents(r.gross) == (r.service_id == a1 ? 10000 : 70000) && r.partner_pct == (r.service_id == a1 ? 60 : 50));
            // changed again before the clearance: what was typed on a job that stays, stays; the others follow the new distribution
            if (g1.size() == 1) { auto t = c.getSettleTerms(g1[0].job_id); t.partner_pct = 45; t.costs = { { -1, "Υλικά", 10, "before_split" } }; CHECK(c.setSettleTerms(t)); }
            CHECK(c.distributeContract(gid, -1, { {a1, 1, 400, {p1}}, {a2, 1, 600, {p1}} }, "ΑΛΛΙΩΣ", "", ""));
            g1 = jobsOf(p1, gid); CHECK(g1.size() == 2 && jobsOf(p2, gid).empty() && ready(p1, gid) == 2);
            for (auto& r : g1) CHECK(r.service_id == a1 ? ToCents(r.gross) == 40000 && r.partner_pct == 45 && ToCents(r.ded_before_split) == 1000 : ToCents(r.gross) == 60000 && r.partner_pct == 50 && r.costs.empty());
            const int s = g1.size() == 2 ? c.applySettlement(p1, { g1[0].job_id, g1[1].job_id }, "2026-01-20", "paid", "") : -1; CHECK(s > 0);
            CHECK(!c.distributeContract(gid, -1, { {a1, 1, 1000, {p2}} }, "ΟΧΙ", "", "")); c.takeLastError();      // cleared: undo first
            CHECK(c.undoSettlement(s) && c.distributeContract(gid, -1, { {a1, 1, 1000, {}} }, "ΚΑΝΕΝΑΣ", "", "") && jobsOf(p1, gid).empty());
            CHECK(std::atoll(V("SELECT COUNT(*) FROM receipts").c_str()) == rec && c.cashNow().moneyIn == came); }
        { const std::string fk = V("PRAGMA foreign_key_check"), e = c.takeLastError(); if (fk != "(none)" || !e.empty()) std::printf("keys: %s, error: %s\n", fk.c_str(), e.c_str()); CHECK(fk == "(none)" && e.empty()); }
        { const auto a = c.verifyAuditLog(); for (auto& x : a.problems) std::printf("audit: %s\n", x.c_str()); CHECK(a.ok); }
    }
    std::error_code ec; std::filesystem::remove_all(dir, ec);
    // ---- v62: a final-sum contract is «to be distributed» until it gets its package: built here (times, price and partner
    // each time), the prices making its total exactly; the new package keeps this version
    {
        std::filesystem::path d2 = dir / "dist"; std::filesystem::create_directories(d2);
        SqliteConn c((d2 / "d.db").string());
        User x; x.full_name = "ΠΕΛΑΤΗΣ Σ"; CHECK(c.addUser(x)); const int su = c.pageUsers("ΠΕΛΑΤΗΣ Σ", 0, {}, 0, 10)[0].id;
        Service s1; s1.label = "Καθαρισμός"; s1.suggested_price = 50; const int a1 = c.addServiceGetId(-1, s1);
        Service s2; s2.label = "Απεντόμωση"; s2.suggested_price = 80; const int a2 = c.addServiceGetId(-1, s2);
        Partner pa; pa.name = "Α"; const int p1 = c.savePartner(pa); Partner pb; pb.name = "Β"; const int p2 = c.savePartner(pb);
        const int sumSvc = c.ensureContractSumService();
        DataConn::Contract k; k.user_id = su; k.source_type = "service"; k.source_id = sumSvc; k.label = "ΤΕΛΙΚΟ"; k.start_date = "2030-01-01"; k.installments = 4; k.months = 12;
        const int cid = c.addContract(k, {{sumSvc, "ΣΥΜΒΑΣΗ ΜΕ ΤΕΛΙΚΟ ΠΟΣΟ", 1000, 0}});
        CHECK(cid > 0); CHECK(c.getContract(cid).toDistribute);
        CHECK(c.pageContracts(0, 3, "", {}, 0, 10).size() == 1);
        // 3 x 200 (partners Α, Β, Α) + 1 x 300 = 900: not the total
        std::vector<DataConn::ContractLine> L = { {a1, 3, 200, {p1, p2, p1}}, {a2, 1, 300, {p2}} };
        CHECK(!c.distributeContract(cid, -1, L, "Ετήσιο Α", "PK1", "SP1")); c.takeLastError();
        L[1].unit = 400;                                              // 600 + 400 = 1000
        CHECK(!c.distributeContract(cid, -1, L, "  ", "", "")); c.takeLastError();          // a new package needs a name
        const bool ok = c.distributeContract(cid, -1, L, "Ετήσιο Α", "PK1", "SP1"); if (!ok) std::printf("distribute: %s\n", c.takeLastError().c_str()); CHECK(ok);
        const auto ct = c.getContract(cid);
        CHECK(!ct.toDistribute && ct.source_type == "package" && ct.source_id > 0 && ToCents(ct.total) == 100000);
        CHECK(c.pageContracts(0, 3, "", {}, 0, 10).empty());
        const auto lines = c.getContractLines(cid);
        CHECK(lines.size() == 2 && lines[0].qty == 3 && lines[0].partners.size() == 3 && lines[0].partners[1] == p2 && ToCents(lines[1].unit) == 40000);
        CHECK(c.getPackageLabel(ct.source_id) == "Ετήσιο Α");
        const auto comp = c.getMasterServiceComponents(ct.source_id); CHECK(comp.size() == 2);
        CHECK(c.getPackagePartners(ct.source_id)[a1].size() == 3);
        CHECK(One(c, "SELECT COUNT(*) FROM charges WHERE contract_id = " + std::to_string(cid) + " AND partner_id IS NOT NULL") == "0");   // two partners: no single tag
        // the money never changes
        CHECK(One(c, "SELECT CAST(ROUND(SUM(amount_due)*100) AS INTEGER) FROM charges WHERE contract_id = " + std::to_string(cid) + " AND direction = 'in'") == "100000");
        // charged again as a contract from the new package: its own prices, the package's times and partners
        DataConn::Contract k2 = k; k2.source_type = "package"; k2.source_id = ct.source_id; k2.label = "ΞΑΝΑ";
        const int cid2 = c.addContract(k2, {{a1, "Καθαρισμός", 660, 0}, {a2, "Απεντόμωση", 440, 0}});
        CHECK(cid2 > 0 && !c.getContract(cid2).toDistribute);
        const auto l2 = c.getContractLines(cid2);
        CHECK(l2.size() == 2 && l2[0].qty == 3 && ToCents(l2[0].unit) == 22000 && l2[0].partners[2] == p1);
        // v65: packages are blueprints. A contract with its own lines (prices of this contract, partners each time)
        DataConn::Contract k3 = k2; k3.label = "ΔΙΚΕΣ"; k3.lines = { {a1, 3, 100, {p2, p2, p2}}, {a2, 1, 50, {p1}} };
        const int cid3 = c.addContract(k3, {{a1, "Καθαρισμός", 300, 0}, {a2, "Απεντόμωση", 50, 0}});
        CHECK(cid3 > 0);
        const auto l3 = c.getContractLines(cid3);
        CHECK(l3.size() == 2 && ToCents(l3[0].unit) == 10000 && l3[0].partners[0] == p2 && l3[1].partners[0] == p1);
        // a new package made from lines
        const int np = c.createPackage("Παραλλαγή", "PK2", "", { {a1, 2, 80, {p1, p2}} });
        CHECK(np > 0 && c.getMasterServiceComponents(np).size() == 1 && c.getMasterServiceComponents(np)[0].qty == 2 && c.getPackagePartners(np)[a1][1] == p2);
        CHECK(c.createPackage("  ", "", "", { {a1, 1, 1, {}} }) < 0); c.takeLastError();
        // the contract is called by its package, and distributed again everything follows: name, package, shares, prices, the partner tag
        CHECK(ct.label == "Ετήσιο Α");
        CHECK(c.distributeContract(cid, np, { {a1, 2, 500, {p1, p1}} }, "", "", ""));
        { const auto again = c.pageContracts(0, 1, "Παραλλαγή", {}, 0, 10);
          CHECK(again.size() == 1 && again[0].id == cid && again[0].label == "Παραλλαγή" && again[0].source_id == np && ToCents(again[0].total) == 100000); }
        CHECK(c.getContractLines(cid).size() == 1 && c.getContractSplit(cid).size() == 1 && ToCents(c.getContractSplit(cid)[0].amount) == 100000);
        CHECK(One(c, "SELECT COUNT(*) FROM charges WHERE contract_id = " + std::to_string(cid) + " AND partner_id = " + std::to_string(p1)) == "4");
        CHECK(c.distributeContract(cid, ct.source_id, L, "", "", "") && c.getContract(cid).label == "Ετήσιο Α");
        CHECK(One(c, "SELECT COUNT(*) FROM charges WHERE contract_id = " + std::to_string(cid) + " AND partner_id IS NOT NULL") == "0");     // two partners again: the old one's tag goes
        {   // a line given with its final price: 3 times for 100 together, the cents exact, and the package stays the group of services it was
            const std::string pk = std::to_string(ct.source_id), snap = "SELECT group_concat(service_id || ':' || qty || ':' || unit_price) FROM master_service_components WHERE master_service_id = " + pk,
                              pks = "SELECT COUNT(*) FROM master_services", was = One(c, snap), n0 = One(c, pks);
            DataConn::ContractLine a; a.service_id = a1; a.qty = 3; a.total = 100; a.partners = {p2, p1, p2}; DataConn::ContractLine b; b.service_id = a2; b.qty = 5; b.total = 900;
            CHECK(ToCents(a.unit) == 0 && a.copyCents(0) == 3333 && a.copyCents(2) == 3334);
            CHECK(c.distributeContract(cid, ct.source_id, {a, b}, "", "", ""));
            const auto g = c.getContractLines(cid); CHECK(g.size() == 2 && g[0].qty == 3 && g[0].cents() == 10000 && ToCents(g[0].unit) == 3333 && g[0].partners[1] == p1 && g[1].qty == 5 && g[1].cents() == 90000);
            CHECK(ToCents(c.getContractSplit(cid)[0].amount) == 10000);
            DataConn::Contract k4 = k2; k4.label = "ΤΕΛΙΚΕΣ"; k4.lines = {a, b};
            const int c4 = c.addContract(k4, {{a1, "Καθαρισμός", 100, 0}, {a2, "Απεντόμωση", 900, 0}}); CHECK(c4 > 0 && c.getContractLines(c4)[0].cents() == 10000);
            CHECK(One(c, snap) == was && One(c, pks) == n0);                              // both contracts used the blueprint; it did not change
            CHECK(!c.distributeContract(cid, ct.source_id, { {a1, 1, 1000, {}} }, "", "", "")); c.takeLastError();      // other services are not this package
            k4.lines = {a}; CHECK(c.addContract(k4, {{a1, "Καθαρισμός", 100, 0}}) < 0); c.takeLastError();
            // a contract given for one service: called by its package, not by the service
            DataConn::Contract one = k; one.source_id = a1; one.label = "Καθαρισμός";
            const int c5 = c.addContract(one, {{a1, "Καθαρισμός", 120, 0}}); CHECK(c5 > 0); const auto o = c.getContract(c5);
            CHECK(o.source_type == "package" && o.label == "Πακέτο Καθαρισμός" && c.getPackageLabel(o.source_id) == o.label && c.getContractLines(c5).size() == 1);
            CHECK(c.distributeContract(cid, ct.source_id, L, "", "", ""));
            {   // the package card: one save for everything; what it starts a contract with changes, contracts made before do not
                const int pid = o.source_id; const std::string before = One(c, "SELECT group_concat(service_id || ':' || copy_no || ':' || amount) FROM contract_lines WHERE contract_id = " + std::to_string(c5));
                DataConn::ContractLine u; u.service_id = a2; u.qty = 3; u.total = 100; u.partners = {p1, p2, p1}; DataConn::ContractLine w; w.service_id = a1; w.qty = 2; w.unit = 40;
                CHECK(c.savePackage(pid, " Ετήσιο Β ", "KB", "SB", {u, w}));
                const auto m = c.getMasterServiceComponents(pid); CHECK(m.size() == 2);
                for (auto& x : m) { if (x.id == a2) CHECK(x.qty == 3 && ToCents(x.suggested_price) == 10000); else CHECK(x.qty == 2 && ToCents(x.suggested_price) == 8000); }
                CHECK(c.getPackagePartners(pid)[a2][1] == p2 && c.getPackageLabel(pid) == "Ετήσιο Β" && c.getContract(c5).label == "Ετήσιο Β");
                { const auto r = c.pagePackages("Ετήσιο Β", {}, 0, 5); CHECK(r.size() == 1 && ToCents(r[0].total) == 18000 && r[0].pkg.code == "KB" && r[0].pkg.special_code == "SB"); }
                CHECK(ToCents(c.sumPackages("Ετήσιο Β")[1]) == 18000);
                CHECK(One(c, "SELECT group_concat(service_id || ':' || copy_no || ':' || amount) FROM contract_lines WHERE contract_id = " + std::to_string(c5)) == before);
                CHECK(!c.savePackage(pid, "", "X", "", {u})); c.takeLastError(); CHECK(!c.savePackage(pid, "Άλλο", "X", "", {u, u})); c.takeLastError();
                CHECK(c.getPackageLabel(pid) == "Ετήσιο Β" && c.getMasterServiceComponents(pid).size() == 2);
                w.unit = 41; CHECK(c.savePackage(pid, "Ετήσιο Β", "", "", {w}) && c.getMasterServiceComponents(pid).size() == 1 && c.getPackagePartners(pid).count(a2) == 0);
                CHECK(c.verifyAuditLog().ok);
            }
        }
        // several payments at once: all or none
        { std::vector<int> ids; for (auto& in : c.getContractInstallments(cid)) for (int x : in.charges) ids.push_back(x);
          CHECK(ids.size() == 4);
          MoneyPayment m; m.user_id = su; m.pay_date = "2030-02-01"; m.amount = 50; m.direction = "in"; m.method = "cash"; MoneyPayment bad = m; bad.amount = 9999;
          CHECK(!c.recordPayments({ { m, { {-1, ids[0], 50} } }, { bad, { {-1, ids[1], 9999} } } })); c.takeLastError();
          CHECK(ToCents(c.getContract(cid).collected) == 0);
          CHECK(c.recordPayments({ { m, { {-1, ids[0], 50} } }, { m, { {-1, ids[1], 50} } } }));
          CHECK(ToCents(c.getContract(cid).collected) == 10000); }
        {   // the contracts' scores hold exactly what the contracts brought, by client and by package
            long long in = 0, owed = 0, byClient = 0, byPack = 0, owedC = 0, owedP = 0;
            long long inD = 0, owedD = 0;                      // without the contracts whose price is not distributed yet
            for (auto& x : c.pageContracts(0, 0, "", {}, 0, 1000)) { in += ToCents(x.collected); owed += ToCents(x.owedNow); if (!x.toDistribute) { inD += ToCents(x.collected); owedD += ToCents(x.owedNow); } }
            for (auto& r : c.scoreRows(1, "", "")) { byClient += ToCents(r.kept); owedC += ToCents(r.owed); } for (auto& r : c.scoreRows(3, "", "")) { byPack += ToCents(r.kept); owedP += ToCents(r.owed); }
            CHECK(in > 0 && byClient == in && byPack == inD && owedC == owed && owedP == owedD);
            const std::string at = One(c, "SELECT date('now','localtime')"); DataConn::Contract later; later.source_type = "service"; later.source_id = sumSvc; later.user_id = su; later.label = "ΜΟΝΟ ΤΙΜΗ"; later.start_date = at; later.installments = 1; later.total = 500;
            const int lid = c.addContract(later, {{sumSvc, "ΜΟΝΟ ΤΙΜΗ", 500, 0}}); CHECK(lid > 0 && c.getContract(lid).toDistribute);
            long long p2 = 0, c2 = 0;
            for (auto& r : c.scoreRows(3, "", "")) p2 += ToCents(r.owed); for (auto& r : c.scoreRows(1, "", "")) c2 += ToCents(r.owed);
            CHECK(p2 == owedD && c2 == owed + 50000); }
        CHECK(c.createPackage("Διπλό", "", "", { {a1, 1, 1, {}}, {a1, 1, 1, {}} }) < 0); c.takeLastError();
        CHECK(c.verifyAuditLog().ok);
    }
    std::printf(fails ? "%d FAILED\n" : "settle_test: all passed\n", fails);
    return fails ? 1 : 0;
}
