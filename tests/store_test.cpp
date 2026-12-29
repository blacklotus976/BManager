// Store (Αποθήκη): items, purchases (with and without a supplier / his document), service items, use on a charge, stock.
#include "SqliteConn.h"
#include "Money.h"
#include <cstdio>
#include <filesystem>

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); fails++; } } while (0)

int main() {
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / "bmanager_store_test";
    fs::remove_all(dir); fs::create_directories(dir);
    {
        SqliteConn c((dir / "data.db").string());
        Partner pr; pr.name = "ΧΗΜΙΚΑ ΑΕ"; int pid = c.savePartner(pr);
        CHECK(pid > 0);

        DataConn::StoreItem it; it.name = "Φίλτρο νερού"; it.code = "FLT-1"; it.suggested_cost = 4.5; it.partner_ids = { pid };
        int iid = c.saveStoreItem(it);
        CHECK(iid > 0);
        CHECK(c.countStoreItems("") == 1 && c.countStoreItems("χημικα") == 1 && c.countStoreItems("flt") == 1 && c.countStoreItems("xyz") == 0);
        CHECK(c.getStoreItem(iid).partner_ids.size() == 1);

        // no supplier: only the stock moves, no money
        CHECK(c.addStorePurchase(iid, 10, 4.5, 45, -1, "2026-10-01", "", false, "cash", "", "", "") > 0);
        // a supplier, owed for now: a cost line of 40.00 owed to him
        CHECK(c.addStorePurchase(iid, 8, 5, 40, pid, "2026-11-02", "", false, "cash", "", "", "") > 0);
        // a supplier, paid now with his invoice
        CHECK(c.addStorePurchase(iid, 2, 5, 10, pid, "2026-11-05", "", true, "bank", "invoice", "ΤΙΜ-77", "2026-11-05") > 0);
        DataConn::StoreItem got = c.getStoreItem(iid);
        CHECK(got.bought == 20.0 && got.used == 0.0 && got.stock == 20.0);
        auto months = c.storeMonths(iid);
        CHECK(months.size() == 2 && months[0].month == "2026-11" && months[0].bought == 10.0 && ToCents(months[0].spent) == 5000);
        CHECK(c.getPartnerDocs(pid, "", "").size() == 1);

        // a service that uses 2 filters; charged once, 3 were really used
        Service s; s.label = "ΣΥΝΤΗΡΗΣΗ"; s.suggested_price = 60; int svc = c.addServiceGetId(-1, s);
        DataConn::ServiceItem si; si.item_id = iid; si.qty = 2;
        CHECK(c.setServiceItems(svc, { si }));
        CHECK(c.getServiceItems(svc).size() == 1 && c.getServiceItems(svc)[0].qty == 2.0);
        User u; u.full_name = "ΠΕΛΑΤΗΣ"; c.addUser(u); int uid = c.searchUsers("ΠΕΛΑΤΗΣ", 0, 5)[0].id;
        Payment p; p.user_id = uid; p.service_id = svc; p.year = 2026; p.month = 11; p.day = 10; p.amount_due = 60; p.direction = "in"; p.status = "paid";
        int ch = c.addPaymentsWithReceipt({ p }, "", nullptr);
        CHECK(ch > 0);
        si.qty = 3; CHECK(c.logStoreUse(ch, { si }, "2026-11-10"));
        got = c.getStoreItem(iid);
        CHECK(got.used == 3.0 && got.stock == 17.0);
        auto moves = c.getStoreMoves(iid, 10);
        CHECK(moves.size() == 4 && moves[0].kind == "use" && moves[0].service == "ΣΥΝΤΗΡΗΣΗ" && moves[0].client == "ΠΕΛΑΤΗΣ");
        // the service price is untouched by the items
        CHECK(ToCents(c.getPaymentById(ch).amount_due) == 6000);

        // the warning limit: none by default; below it the item is "low" and listed first
        {   DataConn::StoreItem lim = c.getStoreItem(iid);
            CHECK(lim.min_stock == 0.0 && !lim.low() && c.countStoreItems("", true) == 0);
            DataConn::StoreItem other; other.name = "Αλάτι"; other.min_stock = 3; int oid = c.saveStoreItem(other);
            CHECK(oid > 0 && c.getStoreItem(oid).min_stock == 3.0);
            CHECK(c.getStoreItem(oid).low() && c.countStoreItems("", true) == 1);                  // 0 in stock, limit 3
            auto first = c.pageStoreItems("", 0, 10);
            CHECK(!first.empty() && first[0].id == oid);                                            // the low one first
            CHECK(c.addStorePurchase(oid, 3, 1, 3, -1, "2026-11-10", "", false, "cash", "", "", "") > 0);
            CHECK(!c.getStoreItem(oid).low() && c.countStoreItems("", true) == 0);                 // 3 is not below 3
            lim.min_stock = 1000; CHECK(c.saveStoreItem(lim) == iid && c.getStoreItem(iid).low());
            CHECK(c.pageStoreItems("", 0, 10, true).size() == 1 && c.pageStoreItems("", 0, 10, true)[0].id == iid);
            lim.min_stock = -1; CHECK(c.saveStoreItem(lim) < 0); c.takeLastError();               // never negative
            CHECK(c.getStoreItem(iid).min_stock == 1000.0);
            CHECK(c.verifyAuditLog().ok); }

        // deleting: the product goes to the old ones with all its history, and can come back
        {   const int before = c.countStoreItems("");
            CHECK(c.removeStoreItem(iid));
            CHECK(c.countStoreItems("") == before - 1 && c.countStoreItems("", false, true) == 1);
            CHECK(!c.getStoreItem(iid).active && c.pageStoreItems("", 0, 10, false, true)[0].id == iid);
            CHECK(c.getStoreMoves(iid, 100).size() == 4);                       // the history stays
            CHECK(c.getServiceItems(svc).empty());                              // services no longer use it
            CHECK(c.restoreStoreItem(iid) && c.getStoreItem(iid).active && c.countStoreItems("", false, true) == 0);
            CHECK(c.getServiceItems(svc).size() == 1); }

        // its ties: the service using it today, the supplier it came from; an old service and an old supplier too
        {   auto sl = c.storeItemLinks(iid, true);
            CHECK(sl.size() == 1 && sl[0].id == svc && sl[0].current && sl[0].moves == 1 && sl[0].qty == 3.0 && sl[0].qtyPerUse == 2.0);
            auto pl = c.storeItemLinks(iid, false);
            CHECK(pl.size() == 1 && pl[0].id == pid && pl[0].current && pl[0].moves == 2 && ToCents(pl[0].money) == 5000);
            // another service used it once, then stopped using it; another supplier sold it once
            Service s2; s2.label = "ΚΑΘΑΡΙΣΜΟΣ"; s2.suggested_price = 20; int svc2 = c.addServiceGetId(-1, s2);
            CHECK(c.setServiceItems(svc2, {{iid, "", "", 1.0, 0.0}}));
            Payment p2; p2.user_id = uid; p2.service_id = svc2; p2.year = 2026; p2.month = 11; p2.day = 9; p2.amount_due = 20; p2.status = "pending"; p2.direction = "in";
            int ch2 = c.addPaymentsWithReceipt({p2}, "", nullptr); CHECK(ch2 > 0);
            CHECK(c.logStoreUse(ch2, c.getServiceItems(svc2), "2026-11-09"));
            CHECK(c.setServiceItems(svc2, {}));
            Partner pr2; pr2.name = "ΑΛΛΟΣ"; int pid2 = c.savePartner(pr2);
            CHECK(c.addStorePurchase(iid, 1, 6, 6, pid2, "2026-11-10", "", false, "cash", "", "", "") > 0);
            DataConn::StoreItem keep = c.getStoreItem(iid); keep.partner_ids = { pid }; CHECK(c.saveStoreItem(keep) == iid);   // the new supplier is not kept as one of its own
            sl = c.storeItemLinks(iid, true);
            CHECK(sl.size() == 2 && sl[0].id == svc && sl[0].current && sl[1].id == svc2 && !sl[1].current && sl[1].moves == 1);
            pl = c.storeItemLinks(iid, false);
            CHECK(pl.size() == 2 && pl[0].id == pid && pl[0].current && pl[1].id == pid2 && !pl[1].current && ToCents(pl[1].money) == 600);
            int withSvc = 0; for (auto& m : c.getStoreMoves(iid, 100)) if (m.kind == "use" && m.service_id == svc2 && m.user_id == uid) withSvc++;
            CHECK(withSvc == 1); }

        // ---- packages and contracts: the products of each service × its times, or a final quantity
        {   auto stock = [&](int id) { return c.getStoreItem(id).stock; };
            using L = DataConn::ContractLine; using P = DataConn::LineItem;
            DataConn::StoreItem a; a.name = "Λάμπα"; int lamp = c.saveStoreItem(a); a.name = "Βίδα"; int screw = c.saveStoreItem(a); CHECK(lamp > 0 && screw > 0);
            CHECK(c.addStorePurchase(lamp, 10, 0, 0, pid, "2026-11-01", "", true, "cash", "", "", "") > 0 && stock(lamp) == 10);     // no expense, with a partner
            Service sa; sa.label = "ΑΛΛΑΓΗ ΛΑΜΠΑΣ"; int A = c.addServiceGetId(-1, sa); sa.label = "ΕΛΕΓΧΟΣ"; int B = c.addServiceGetId(-1, sa);
            CHECK(c.setServiceItems(A, {{lamp, "", "", 2.0, 0.0}}));
            auto line = [](int s, int q, double u) { L l; l.service_id = s; l.qty = q; l.unit = u; return l; };
            // the package leaves A as the service has it, and adds a final quantity of screws to B, which has none of its own
            L pb = line(B, 4, 5); P x; x.item_id = screw; x.total = 7; pb.items = { x }; pb.itemsSet = true;
            int pkg = c.createPackage("ΠΑΚΕΤΟ ΠΡΟΪΟΝΤΩΝ", "", "", { line(A, 3, 10), pb }); CHECK(pkg > 0);
            auto pi = c.getPackageItems(pkg); CHECK(pi.size() == 1 && pi.count(B) && pi[B].size() == 1 && pi[B][0].total == 7);
            CHECK(stock(lamp) == 10 && stock(screw) == 0);                                              // a package takes nothing
            auto make = [&](std::vector<L> lines, int inst) { DataConn::Contract k; k.user_id = uid; k.source_type = "package"; k.source_id = pkg; k.label = "ΣΥΜΒ"; k.start_date = "2026-01-10"; k.months = 12; k.installments = inst; k.lines = lines;
                DataConn::ContractItem i1; i1.service_id = A; i1.label = "A"; i1.amount = 30; DataConn::ContractItem i2; i2.service_id = B; i2.label = "B"; i2.amount = 20; return c.addContract(k, { i1, i2 }); };
            int k1 = make({}, 12); CHECK(k1 > 0);                                                       // as the package: 3 × 2 lamps, 7 screws. Once, not per instalment
            CHECK(stock(lamp) == 4 && stock(screw) == -7);                                              // below zero is allowed
            CHECK(c.countStoreItems("", true) >= 1 && c.getStoreItem(screw).low());                    // and it is warned about
            auto mv = c.getStoreMoves(lamp, 10); CHECK(mv[0].kind == "use" || mv[1].kind == "use");
            for (auto& m : mv) if (m.kind == "use") CHECK(m.contract_id == k1 && m.service_id == A && m.user_id == uid && m.service == "ΑΛΛΑΓΗ ΛΑΜΠΑΣ");
            L la = line(A, 3, 10); P y; y.item_id = lamp; y.each = 1; la.items = { y }; la.itemsSet = true;
            int k2 = make({ la, line(B, 4, 5) }, 2); CHECK(k2 > 0 && stock(lamp) == 1 && stock(screw) == -7);    // 3 × 1 lamp, B as the service: nothing
            auto got2 = c.getContractLines(k2); CHECK(got2.size() == 2);
            for (auto& l : got2) if (l.service_id == A) CHECK(l.items.size() == 1 && l.items[0].qty(3) == 3 && l.items[0].total < 0);
            // changed on the contract: the stock follows, the same again changes nothing
            for (auto& l : got2) if (l.service_id == A) l.items[0].total = 5;
            CHECK(c.setContractItems(k2, got2) && stock(lamp) == -1); CHECK(c.setContractItems(k2, got2) && stock(lamp) == -1);
            for (auto& l : got2) l.items.clear();
            CHECK(c.setContractItems(k2, got2) && stock(lamp) == 4);
            CHECK(c.cancelContract(k1, "δοκιμή") && stock(lamp) == 4);                                  // what was taken stays taken
            // a final sum takes nothing until it is told what it was for; told again, it is not taken twice
            DataConn::Contract s; s.user_id = uid; s.source_type = "service"; s.source_id = c.ensureContractSumService(); s.label = "ΤΕΛΙΚΟ"; s.start_date = "2026-02-01"; s.months = 12; s.installments = 2;
            DataConn::ContractItem si2; si2.service_id = s.source_id; si2.label = "ποσό"; si2.amount = 50; int k3 = c.addContract(s, { si2 }); CHECK(k3 > 0 && stock(lamp) == 4);
            CHECK(c.distributeContract(k3, -1, { line(A, 1, 50) }, "ΝΕΟ", "", "") && stock(lamp) == 2);
            CHECK(c.distributeContract(k3, -1, { line(A, 2, 25) }, "ΝΕΟ 2", "", "") && stock(lamp) == 0);
            // the package saved again with nothing set for B: back to the service's own
            CHECK(c.savePackage(pkg, "ΠΑΚΕΤΟ ΠΡΟΪΟΝΤΩΝ", "", "", { line(A, 3, 10), line(B, 4, 5) }) && c.getPackageItems(pkg).empty());
            // instalments: the products hang on the first one; deleting a charge gives its products back
            Payment p1 = p; p1.service_id = A; p1.amount_due = 10; p1.amount_paid = 0; p1.balance = 10; p1.status = "pending"; Payment p2 = p1; p2.month = 12;
            int plan = c.addInstallmentPlan({ p1, p2 }, "ΛΑΜΠΕΣ", 2, "month", "end", nullptr); int fc = c.planFirstCharge(plan); CHECK(plan > 0 && fc > 0 && c.getPaymentById(fc).month == 11);
            CHECK(c.logStoreUse(fc, c.getServiceItems(A), "2026-11-10") && stock(lamp) == -2);
            Payment p3 = p1; int one = c.addPaymentsWithReceipt({ p3 }, "", nullptr); CHECK(one > 0 && c.logStoreUse(one, c.getServiceItems(A), "2026-11-10") && stock(lamp) == -4);
            CHECK(c.removePayment(one) && stock(lamp) == -2);
            auto chk = c.verifyAuditLog(); for (auto& pr : chk.problems) std::printf("audit: %s\n", pr.c_str()); CHECK(chk.ok); }
    }
    fs::remove_all(dir);
    if (fails) { std::printf("store_test: %d FAILED\n", fails); return 1; }
    std::printf("store_test: all passed\n");
    return 0;
}
