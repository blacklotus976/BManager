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
    }
    fs::remove_all(dir);
    if (fails) { std::printf("store_test: %d FAILED\n", fails); return 1; }
    std::printf("store_test: all passed\n");
    return 0;
}
