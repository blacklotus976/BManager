// Receipts + RF: runs SqliteConn against a throw-away database file.
#include "SqliteConn.h"
#include "Rf.h"
#include "Money.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); fails++; } } while (0)

static int lastPaymentId(SqliteConn& db) {
    std::vector<std::string> c; std::vector<std::vector<std::string>> rows; std::string err;
    db.executeRawQuery("SELECT MAX(id) FROM charges", c, rows, err);
    return std::atoi(rows[0][0].c_str());
}

static int addPay(SqliteConn& db, int user, int svc, double due, double paid, const char* status = "paid", const char* dir = "in") {
    Payment p; p.user_id = user; p.service_id = svc; p.year = 2026; p.month = 10; p.day = 1;
    p.amount_due = due; p.amount_paid = paid; p.status = status; p.direction = dir;
    db.addPayment(p);
    std::vector<std::string> c; std::vector<std::vector<std::string>> rows; std::string err;
    db.executeRawQuery("SELECT MAX(id) FROM charges", c, rows, err);
    return std::atoi(rows[0][0].c_str());
}

int main() {
    // RF codes (ISO 11649 example RF18 5390 0754 7034)
    CHECK(IsValidRfCode("RF18539007547034"));
    CHECK(IsValidRfCode("rf18 5390 0754 7034"));
    CHECK(!IsValidRfCode("RF19539007547034"));
    CHECK(MakeRfCode("539007547034") == "RF18539007547034");
    CHECK(IsValidRfCode(MakeRfCode("A0000001")));
    CHECK(MakeRfCode("") == "" && MakeRfCode("ABCDEFGHIJKLMNOPQRSTUV") == "");

    // own folder: the database, its WAL files and the audit checkpoints all go away together
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "bmanager_receipts_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::string path = (dir / "data.db").string();
    {
        SqliteConn db(path);
        // Since v40 a receipt belongs to CHARGES: a client charge gets exactly one receipt, issued by itself the moment it
        // is paid in full (never for a part payment); a package is one charge per service, so one receipt per service.
        User u; u.full_name = "ΤΕΣΤ ΠΕΛΑΤΗΣ"; db.addUser(u);
        Service s; s.label = "ΠΑΚΕΤΟ BASIC"; s.suggested_price = 15; int svc = db.addServiceGetId(1, s);

        // a charge paid in full when it is made: its receipt at once; one paid in part: none
        int full = addPay(db, 1, svc, 15, 15);
        int part = addPay(db, 1, svc, 15, 10.10);
        int rFull = db.getReceiptIdForPayment(full);
        CHECK(rFull > 0);
        Receipt got = db.getReceiptById(rFull);
        CHECK(got.number == 1 && got.series == "A" && got.status == "issued");
        CHECK(ToCents(got.total) == 1500);
        CHECK(IsValidRfCode(got.rf_code));
        CHECK(db.getReceiptPaymentIds(rFull).size() == 1);
        CHECK(db.getReceiptIdForPayment(part) < 0);

        // v44: the receipted charge keeps what its receipt says (amount, client) and is not deleted while the receipt is
        // issued; the corrections v40 allows (notes, date, apartment, the money) still work
        { Payment e = db.getPaymentById(full); e.amount_due = 20; e.amount_paid = 15;
          CHECK(!db.editPayment(full, e) && db.takeLastError().find("απόδειξη") != std::string::npos);
          CHECK(ToCents(db.getPaymentById(full).amount_due) == 1500);
          e = db.getPaymentById(full); e.notes = "διόρθωση σημείωσης"; e.day = 2;
          CHECK(db.editPayment(full, e) && db.getPaymentById(full).notes == "διόρθωση σημείωσης");
          CHECK(!db.removePayment(full) && db.takeLastError().find("απόδειξη") != std::string::npos);
          CHECK(db.getPaymentById(full).id == full && db.getReceiptIdForPayment(full) == rFull); }

        // a package paid in full (one batch, three services): one receipt per service
        std::vector<Payment> pkg(3);
        for (auto& p : pkg) { p.user_id = 1; p.service_id = svc; p.year = 2026; p.month = 10; p.day = 1;
                              p.amount_due = 15; p.amount_paid = 15; p.status = "paid"; p.direction = "in"; }
        int batch = db.addPaymentBatch(pkg, "ΠΑΚΕΤΟ BASIC");
        CHECK(batch > 0);
        int p3 = lastPaymentId(db), p2 = p3 - 1, p1 = p3 - 2;
        CHECK(db.getPaymentById(p1).batch_id == batch && db.getPaymentById(p3).batch_id == batch);
        { int a = db.getReceiptIdForPayment(p1), b = db.getReceiptIdForPayment(p2), c3 = db.getReceiptIdForPayment(p3);
          CHECK(a > 0 && b > 0 && c3 > 0 && a != b && b != c3 && a != c3);
          CHECK(ToCents(db.getReceiptById(b).total) == 1500); }

        // issueReceipt: only for a charge paid in full that has no receipt; never future / outgoing / nothing
        Receipt r; r.user_id = 1; r.method = "ebanking";
        int fut = addPay(db, 1, svc, 15, 0, "future"), out = addPay(db, 1, svc, 50, 50, "paid", "out");
        CHECK(db.getReceiptIdForPayment(out) < 0);                  // our own payments get no receipt from us
        CHECK(db.issueReceipt(r, {part}) == -1); db.takeLastError();
        CHECK(db.issueReceipt(r, {full}) == -1); db.takeLastError();
        CHECK(db.issueReceipt(r, {fut}) == -1); db.takeLastError();
        CHECK(db.issueReceipt(r, {out}) == -1); db.takeLastError();
        CHECK(db.issueReceipt(r, {}) == -1); db.takeLastError();

        // the money that completes the part-paid charge brings its receipt, saying how it was paid (what the screen gave)
        {   MoneyPayment m; m.user_id = 1; m.pay_date = "2026-10-02"; m.amount = 4.90;
            Receipt how; how.user_id = 1; how.method = "ebanking"; how.bank_ref = "TRX-77";
            CHECK(db.recordPayment(m, {{-1, part, 4.90}}, &how) > 0);
            int rp = db.getReceiptIdForPayment(part);
            CHECK(rp > 0);
            Receipt g = db.getReceiptById(rp);
            CHECK(ToCents(g.total) == 1500 && g.method == "ebanking" && g.bank_ref == "TRX-77"); }
        // without a screen's word, the money that completed it says how it was paid
        {   int b = addPay(db, 1, svc, 20, 0);
            MoneyPayment m; m.user_id = 1; m.pay_date = "2026-10-03"; m.amount = 20; m.method = "card";
            CHECK(db.recordPayment(m, {{-1, b, 20}}, nullptr) > 0);
            CHECK(db.getReceiptById(db.getReceiptIdForPayment(b)).method == "card"); }

        // receipts and the history are locked against raw SQL
        std::vector<std::string> c; std::vector<std::vector<std::string>> rows; std::string err;
        CHECK(!db.executeRawQuery("DELETE FROM audit_log", c, rows, err));
        CHECK(!db.executeRawQuery("DROP TRIGGER audit_payments_upd", c, rows, err));
        CHECK(!db.executeRawQuery("DELETE FROM receipts", c, rows, err));
        CHECK(!db.executeRawQuery("UPDATE receipts SET total = 1", c, rows, err));
        CHECK(!db.executeRawQuery("UPDATE receipts SET status = 'void'", c, rows, err));   // no reason

        // a future charge resolved in full with its receipt details
        {   Receipt good; good.user_id = 1; good.method = "bank"; good.bank_ref = "TRX-78";
            Payment f = db.getPaymentById(fut); f.amount_paid = 15; f.status = "paid";
            CHECK(db.editPaymentWithReceipt(fut, f, good));
            int rf = db.getReceiptIdForPayment(fut);
            CHECK(rf > 0 && db.getPaymentById(fut).status == "paid" && db.getReceiptById(rf).bank_ref == "TRX-78"); }

        // void -> the charge can be receipted again, with the next number; a void receipt is final
        CHECK(!db.voidReceipt(rFull, "  ")); db.takeLastError();
        CHECK(db.voidReceipt(rFull, "Λάθος στοιχεία"));
        CHECK(db.getReceiptById(rFull).status == "void");
        CHECK(!db.voidReceipt(rFull, "ξανά")); db.takeLastError();
        {   const int next = db.nextReceiptNumber("A");
            int again = db.issueReceipt(r, {full});
            CHECK(again > 0 && db.getReceiptById(again).number == next && ToCents(db.getReceiptById(again).total) == 1500);
            CHECK(db.getReceiptIdForPayment(full) == again); }
        CHECK(!db.executeRawQuery("UPDATE receipts SET notes='x' WHERE id = " + std::to_string(rFull), c, rows, err));

        // ---- one transfer for two bills, one in full and one in part: only the full one gets a receipt ----
        {
            User u2; u2.full_name = "ΔΕΥΤΕΡΟΣ"; db.addUser(u2);
            int c2 = 2;
            Service s2; s2.label = "ΚΑΘΑΡΙΟΤΗΤΑ"; s2.suggested_price = 50; int svc2 = db.addServiceGetId(c2, s2);
            int b1 = addPay(db, c2, svc2, 50, 0), b2 = addPay(db, c2, svc2, 30, 0);     // two unpaid bills
            CHECK(db.getOpenCharges(c2).size() == 2);
            MoneyPayment m; m.user_id = c2; m.pay_date = "2026-10-05"; m.amount = 70;
            Receipt rr; rr.user_id = c2; rr.method = "bank"; rr.bank_ref = "TRX-9";
            int mid = db.recordPayment(m, {{-1, b1, 50}, {-1, b2, 20}}, &rr);
            CHECK(mid > 0);
            CHECK(ToCents(db.getPaymentById(b1).balance) == 0 && ToCents(db.getPaymentById(b2).balance) == 1000);
            CHECK(db.getOpenCharges(c2).size() == 1);
            CHECK(db.getReceiptIdForPayment(b1) > 0 && db.getReceiptIdForPayment(b2) < 0);
            // the rest of b2 later: b2 gets its own receipt
            MoneyPayment m2; m2.user_id = c2; m2.pay_date = "2026-10-20"; m2.amount = 10;
            CHECK(db.recordPayment(m2, {{-1, b2, 10}}, nullptr) > 0);
            CHECK(ToCents(db.getPaymentById(b2).balance) == 0);
            CHECK(db.getMoneyForCharge(b2).size() == 2);
            CHECK(db.getReceiptIdForPayment(b2) > 0 && db.getReceiptIdForPayment(b2) != db.getReceiptIdForPayment(b1));
            CHECK(ToCents(db.getReceiptById(db.getReceiptIdForPayment(b2)).total) == 3000);
            // over-allocation is refused, nothing saved
            MoneyPayment m3; m3.user_id = c2; m3.pay_date = "2026-10-21"; m3.amount = 5;
            CHECK(db.recordPayment(m3, {{-1, b1, 5}}, nullptr) == -1); db.takeLastError();   // b1 already settled
            CHECK(db.getMoneyForUser(c2).size() == 2);

            // ---- receipt search: AND / OR / NOT ----
            DataConn::ReceiptQuery q;
            DataConn::ReceiptCond byClient; byClient.field = DataConn::ReceiptCond::Client; byClient.id = c2;
            DataConn::ReceiptCond bySvc; bySvc.field = DataConn::ReceiptCond::Service; bySvc.id = svc2;
            DataConn::ReceiptCond byBank; byBank.field = DataConn::ReceiptCond::Method; byBank.text = "bank";
            q.conds = {byClient, bySvc};
            CHECK(db.countReceipts(q) == 2);                                                 // b1's and b2's
            q.conds = {byClient}; q.conds[0].negate = true;                                  // NOT client 2
            long long others = db.countReceipts(q);
            DataConn::ReceiptQuery all;
            CHECK(others == db.countReceipts(all) - 2);
            q.matchAll = false; q.conds = {bySvc, byBank};                                   // svc2 OR bank
            CHECK(db.countReceipts(q) >= 2);
            q.matchAll = true; q.conds = {bySvc}; q.conds[0].id = svc;                       // first service's receipts
            CHECK(db.countReceipts(q) >= 1);
            auto lines = db.getReceiptLines(db.getReceiptIdForPayment(b1));
            CHECK(lines.size() == 1);
        }
        CHECK(db.verifyAuditLog().ok);
    }
    std::filesystem::remove_all(dir);
    std::printf(fails ? "%d FAILED\n" : "all receipt tests passed\n", fails);
    return fails ? 1 : 0;
}
