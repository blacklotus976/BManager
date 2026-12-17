// Demo database only: one managed building lived through 5 months (August - December 2026), to show «Μήνα με μήνα».
// 8 apartments: one empty, one resident with no name (a phone only), one who moves out in September.
// Every month the costs are issued: August, September, December to the apartments; October twice (the month's costs and an
// extra repair charged to the building as one); November mixed (the building pays the heating oil's tank part itself).
// Some pay in full, some half, some not at all. Through the program's own code, so the audit log stays whole.
//   demo_building <file.db>
#include "SqliteConn.h"
#include "Money.h"
#include <cstdio>
#include <string>
#include <vector>
#include <algorithm>

static int g_fail = 0;
static void Need(bool ok, SqliteConn& c, const char* what) { if (!ok) { std::printf("FAILED %s: %s\n", what, c.takeLastError().c_str()); g_fail++; } }

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("demo_building <file.db>\n"); return 2; }
    SqliteConn c(argv[1]);
    const char* kAddr = "ΘΕΜΙΣΤΟΚΛΕΟΥΣ 48";
    for (auto& b : c.getBuildings()) if (b.address == kAddr) { std::printf("%s: the building is there already\n", argv[1]); return 0; }
    Building b; b.address = kAddr; b.area = "ΑΘΗΝΑ"; b.postal_code = "10681";
    const int bid = c.addBuilding(b); Need(bid > 0, c, "building"); if (bid <= 0) return 1;
    const char* labels[8] = { "Ισόγειο", "Α1", "Α2", "Β1", "Β2", "Γ1", "Γ2", "Δ1" };
    const int weight[8] = { 80, 100, 100, 100, 100, 110, 110, 120 };       // their parts (χιλιοστά, roughly)
    std::vector<int> apt;
    for (auto* l : labels) { int id = c.addApartment(bid, l); Need(id > 0, c, l); apt.push_back(id); }
    Need(c.setBuildingManaged(bid, true), c, "managed");
    c.fundAdjust(bid, 300, "2026-07-01", "Αρχικό υπόλοιπο: παραλαβή ταμείου", true);
    const int bc = c.buildingClientId(bid);
    // who lives where (index by apartment); 7 = Δ1 stays empty
    const char* names[8] = { "ΓΕΩΡΓΙΟΥ ΜΑΡΙΑ", "ΔΗΜΗΤΡΙΟΥ ΚΩΣΤΑΣ", "ΑΝΤΩΝΙΟΥ ΕΛΕΝΗ", "ΣΠΥΡΟΥ ΝΙΚΟΣ", "", "ΚΑΡΑΓΙΑΝΝΗΣ ΠΕΤΡΟΣ", "ΛΑΜΠΡΟΥ ΣΟΦΙΑ", nullptr };
    std::vector<int> resUser(8, -1), resId(8, -1);
    auto moveIn = [&](int k, const char* name, const char* phone, const char* from) {
        DataConn::Resident r; r.apartment_id = apt[k]; r.full_name = name; r.phone = phone; r.start_date = from;
        resId[k] = c.addResident(r); Need(resId[k] > 0, c, "resident");
        resUser[k] = c.getResidentById(resId[k]).user_id; };
    for (int k = 0; k < 7; k++) moveIn(k, names[k], k == 4 ? "6977 123 456" : ("69" + std::to_string(40000000 + k * 1313)).c_str(), "2026-07-01");
    // the building's own partners
    std::vector<int> bp;
    const char* bpn[5][2] = { { "ΔΕΗ", "Ρεύμα κοινοχρήστων" }, { "Καθαρίστρια Ρούλα Μ.", "Καθαριότητα" }, { "Ανελκυστήρες Κέκροψ", "Συντήρηση ανελκυστήρα" },
                              { "ΕΥΔΑΠ", "Νερό" }, { "Πετρέλαια Αττικής", "Πετρέλαιο θέρμανσης" } };
    for (auto& x : bpn) { DataConn::BuildingPartner q; q.building_id = bid; q.name = x[0]; q.trade = x[1]; int id = c.saveBuildingPartner(q); Need(id > 0, c, "building partner"); bp.push_back(id); }

    // a month's costs; mode 0 apartments, 1 the building as one, 2 mixed (bldCents to the building, the rest to the apartments)
    auto issue = [&](const char* ym, std::vector<DataConn::BillReason> rr, int mode, long long bldCents, const char* note) -> int {
        long long tot = 0; for (auto& r : rr) tot += ToCents(r.amount);
        std::vector<JointShare> sh;
        if (mode != 1) {
            const long long rest = tot - (mode == 2 ? bldCents : 0);
            int wsum = 0; for (int w : weight) wsum += w;
            long long given = 0;
            for (int k = 0; k < 8; k++) {
                JointShare j; j.apartment_id = apt[k]; j.user_id = resUser[k] > 0 ? resUser[k] : bc;     // nobody there: the building's own card
                long long part = k == 7 ? rest - given : rest * weight[k] / wsum; given += part; j.amount = FromCents(part); sh.push_back(j);
            }
            if (mode == 2) { JointShare j; j.apartment_id = 0; j.user_id = bc; j.amount = FromCents(bldCents); sh.push_back(j); }
        }
        const int id = c.addMonthlyBill(bid, ym, note, rr, sh); Need(id > 0, c, ym);
        if (id > 0) c.rememberExpenseShortcuts(bid, rr);
        return id; };
    // pay[k]: 0 nothing, 1 half, 2 all (k = apartment index; 8 = the building's own part)
    auto collect = [&](int billId, const char* date, std::vector<int> pay) {
        for (auto& s : c.getBillShares(billId)) {
            int k = 8; for (int i = 0; i < 8; i++) if (apt[i] == s.apartment_id) k = i;
            const int how = k < (int)pay.size() ? pay[k] : 2;
            if (how == 0) continue;
            for (int ch : s.charges) { Payment pc = c.getPaymentById(ch); long long bal = ToCents(pc.balance); if (bal <= 0) continue;
                long long a = how == 2 ? bal : bal / 2; if (a <= 0) continue;
                MoneyPayment m; m.user_id = s.user_id; m.pay_date = date; m.amount = FromCents(a); m.method = (k % 2) ? "bank" : "cash";
                Receipt rc; rc.method = m.method;
                Need(c.recordPayment(m, { { -1, ch, FromCents(a) } }, &rc) > 0, c, "payment"); }
        } };
    using R = DataConn::BillReason;
    auto fee = [] { R f; f.reason = "Αμοιβή διαχείρισης"; f.amount = 40; f.is_fee = true; return f; };
    // August: everybody pays; the month is closed
    int b8 = issue("2026-08", { fee(), { "Ρεύμα κοινοχρήστων", 58.30, bp[0] }, { "Καθαριότητα", 80.00, bp[1] }, { "Συντήρηση ανελκυστήρα", 95.00, bp[2] }, { "Νερό", 41.20, bp[3] } }, 0, 0, "Αύγουστος");
    if (b8 > 0) { collect(b8, "2026-08-25", { 2, 2, 2, 2, 2, 2, 2, 2 }); Need(c.resolveMonthlyBill(b8, "2026-09-05"), c, "aug resolved"); }
    // September: Β2 (no name) pays half; Γ1 leaves at the end of the month
    int b9 = issue("2026-09", { fee(), { "Ρεύμα κοινοχρήστων", 61.75, bp[0] }, { "Καθαριότητα", 80.00, bp[1] }, { "Συντήρηση ανελκυστήρα", 95.00, bp[2] }, { "Λάμπες κλιμακοστασίου", 18.60, -1 } }, 0, 0, "Σεπτέμβριος");
    if (b9 > 0) collect(b9, "2026-09-22", { 2, 2, 2, 2, 1, 2, 2, 2 });
    Need(c.endResident(resId[5], "2026-09-30"), c, "moves out");
    moveIn(5, "ΒΑΣΙΛΕΙΟΥ ΑΝΝΑ", "6945 551 020", "2026-10-01");
    // October: the month's costs, and a second issue in the same month: a repair charged to the building as one
    int b10 = issue("2026-10", { fee(), { "Ρεύμα κοινοχρήστων", 66.10, bp[0] }, { "Καθαριότητα", 80.00, bp[1] }, { "Συντήρηση ανελκυστήρα", 95.00, bp[2] }, { "Νερό", 44.80, bp[3] } }, 0, 0, "Οκτώβριος");
    if (b10 > 0) collect(b10, "2026-10-21", { 2, 2, 0, 2, 2, 2, 0, 2 });
    int b10b = issue("2026-10", { { "Επισκευή θυροτηλεφώνου", 240.00, -1 } }, 1, 0, "Έκτακτο: θυροτηλέφωνο");
    if (b10b > 0) collect(b10b, "2026-10-30", { 2, 2, 2, 2, 2, 2, 2, 2, 1 });
    // November: heating oil; mixed: the building pays 150 € of it itself, the rest to the apartments
    int b11 = issue("2026-11", { fee(), { "Ρεύμα κοινοχρήστων", 72.40, bp[0] }, { "Καθαριότητα", 80.00, bp[1] }, { "Συντήρηση ανελκυστήρα", 95.00, bp[2] }, { "Πετρέλαιο θέρμανσης", 620.00, bp[4] } }, 2, 15000, "Νοέμβριος · μικτή");
    if (b11 > 0) collect(b11, "2026-11-24", { 2, 1, 0, 2, 2, 1, 0, 2, 2 });
    // December: still running; a few have paid
    int b12 = issue("2026-12", { fee(), { "Ρεύμα κοινοχρήστων", 79.90, bp[0] }, { "Καθαριότητα", 80.00, bp[1] }, { "Συντήρηση ανελκυστήρα", 95.00, bp[2] }, { "Νερό", 47.30, bp[3] }, { "Πετρέλαιο θέρμανσης", 540.00, bp[4] } }, 0, 0, "Δεκέμβριος");
    if (b12 > 0) collect(b12, "2026-12-15", { 2, 0, 0, 1, 0, 2, 0, 0 });
    std::printf("%s: building %d with %d bills, %d failures\n", argv[1], bid, (int)c.getMonthlyBills(bid, "").size(), g_fail);
    return g_fail ? 1 : 0;
}
