// Parity: the .NET backend must do and answer exactly what SqliteConn does.
//
//   parity_test <path to BManager.Api.dll>
//
// 1. Makes a database with SqliteConn (the schema owner) and a little seed data, and copies it twice: a.db, b.db.
// 2. Starts the backend on b.db (random JWT key and first-admin password, a local port) and logs in through HttpConn.
// 3. Runs ONE scenario twice: through SqliteConn on a.db, and through HttpConn -> backend on b.db. Every answer is
//    written down as JSON; the two lists must be equal (timestamps masked: the two runs are not in the same second).
// 4. Stops the backend and compares the two database files table by table, row by row (audit log included; only
//    the "who" and its hash chain differ, since the backend records the logged-in account).
// Roles are not tested here (one admin account does everything).
#include "SqliteConn.h"
#include "HttpConn.h"
#include "sqlite3.h"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <random>
#include <regex>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;
using json = nlohmann::json;

static json J(const User& u) {
    return {{"id", u.id}, {"full_name", u.full_name}, {"phone", u.phone}, {"special_code", u.special_code}, {"code", u.code},
            {"extra_json", u.extra_json}, {"manager_name", u.manager_name}, {"created_at", u.created_at}, {"apartment_id", u.apartment_id},
            {"kind", u.kind}, {"email", u.email}, {"afm", u.afm}, {"client_building_id", u.client_building_id}, {"resident", u.resident},
            {"address", u.address}, {"area", u.area}, {"postal_code", u.postal_code}, {"building_id", u.building_id}, {"apartment", u.apartment}};
}
static json J(const Building& b) { return {{"id", b.id}, {"address", b.address}, {"area", b.area}, {"postal_code", b.postal_code}, {"afm", b.afm}, {"created_at", b.created_at}}; }
static json J(const Apartment& a) { return {{"id", a.id}, {"building_id", a.building_id}, {"label", a.label}}; }
template <class T> static json J(const std::vector<T>& v) { json a = json::array(); for (auto& x : v) a.push_back(J(x)); return a; }

static std::string Mask(std::string s) {
    static const std::regex ts(R"(\d{4}-\d\d-\d\d[ T]\d\d:\d\d:\d\d(\.\d+)?)");
    return std::regex_replace(s, ts, "<ts>");
}

// ---- the scenario: the same calls on any DataConn ----
struct Log {
    std::vector<std::string> lines;
    void add(const std::string& step, const json& v) { lines.push_back(step + " = " + Mask(v.dump())); }
};

static int FindUser(DataConn& d, const std::string& name) {
    for (auto& u : d.searchUsers(name, 0, 20)) if (u.full_name == name) return u.id;
    return -1;
}

static void Scenario(DataConn& d, Log& L) {
    L.add("buildings.seed", J(d.getBuildings()));
    Building b1; b1.address = "ΟΔΟΣ ΑΛΦΑ 1"; b1.area = "Κέντρο"; b1.postal_code = "11111"; b1.afm = "123456789";
    Building b2; b2.address = "Street Beta 2"; b2.area = "North"; b2.postal_code = "22222";
    int id1 = d.addBuilding(b1), id2 = d.addBuilding(b2);
    L.add("addBuilding", {id1, id2});
    L.add("getBuildingById", J(d.getBuildingById(id1)));
    L.add("getBuildingById.missing", J(d.getBuildingById(999999)));
    b1.address = "ΟΔΟΣ ΑΛΦΑ 1Α"; b1.afm = "987654321";
    L.add("editBuilding", d.editBuilding(id1, b1));
    L.add("editBuilding.missing", d.editBuilding(999999, b1));
    int a1 = d.addApartment(id1, "Α1"), a2 = d.addApartment(id1, "Α2"), a3 = d.addApartment(id2, "B1");
    L.add("addApartment", {a1, a2, a3});
    L.add("editApartment", d.editApartment(a2, "Α2-νέο"));
    L.add("apartments", J(d.getApartmentsForBuilding(id1)));

    User p; p.full_name = "Γιώργος Παπαδόπουλος"; p.phone = "6900000001"; p.apartment_id = a1; p.special_code = "SC-1"; p.code = "K1";
    p.extra_json = R"({"σημείωση":"ναι"})"; p.email = "g@example.com";
    User biz; biz.full_name = "Acme Ltd"; biz.kind = "business"; biz.address = "Ερμού 5"; biz.area = "Αθήνα"; biz.postal_code = "10563"; biz.afm = "111";
    User bc; bc.kind = "building"; bc.address = "ΠΟΛΥΚΑΤΟΙΚΙΑ ΓΑΜΜΑ 3"; bc.afm = "999"; bc.phone = "2100000000"; bc.manager_name = "Διαχειριστής";
    L.add("addUser", {d.addUser(p), d.addUser(biz), d.addUser(bc)});
    L.add("buildings.after", J(d.getBuildings()));
    L.add("search.all", J(d.searchUsers("", 0, 100)));
    L.add("search.page", J(d.searchUsers("", 2, 3)));
    L.add("search.name", J(d.searchUsers("Παπ", 0, 10)));
    L.add("search.ascii-case", J(d.searchUsers("acme", 0, 10)));
    L.add("search.area", J(d.searchUsers("Κέντρο", 0, 10)));
    User c1; c1.full_name = "γιώργος";                       // Greek: SQLite's lower() leaves it, so no match
    User c2; c2.full_name = "ACME"; c2.phone = "";
    User c3; c3.address = "ερμού";
    User c4; c4.apartment = "α1";
    L.add("advanced", {J(d.advancedSearchUsers(c1)), J(d.advancedSearchUsers(c2)), J(d.advancedSearchUsers(c3)), J(d.advancedSearchUsers(c4)),
                       J(d.advancedSearchUsers(User{}, "1"))});

    int pid = FindUser(d, p.full_name), bizId = FindUser(d, biz.full_name), bcId = FindUser(d, "ΠΟΛΥΚΑΤΟΙΚΙΑ ΓΑΜΜΑ 3");
    L.add("ids", {pid, bizId, bcId});
    L.add("getUserById", J(d.getUserById(pid)));
    L.add("getUserById.missing", J(d.getUserById(999999)));
    User pm = d.getUserById(pid); pm.apartment_id = a2; pm.phone = "6911111111";
    L.add("editUser.move", d.editUser(pid, pm));
    L.add("getUserById.moved", J(d.getUserById(pid)));
    User bce = d.getUserById(bcId); bce.address = "ΠΟΛΥΚΑΤΟΙΚΙΑ ΓΑΜΜΑ 3Β"; bce.afm = "998"; bce.area = "Πειραιάς";
    L.add("editUser.building", d.editUser(bcId, bce));
    L.add("buildings.bc", J(d.getBuildings()));
    L.add("getUserById.bc", J(d.getUserById(bcId)));
    User be = d.getUserById(bizId); be.kind = "person"; be.address = "";
    L.add("editUser.kind", d.editUser(bizId, be));
    L.add("getUserById.biz", J(d.getUserById(bizId)));
    L.add("editUser.missing", d.editUser(999999, User{}));

    L.add("removeApartment", d.removeApartment(a2));
    L.add("getUserById.unassigned", J(d.getUserById(pid)));
    L.add("removeUser", d.removeUser(pid));
    L.add("userDeletedAt", d.userDeletedAt(pid));
    L.add("removeUser.again", d.removeUser(pid));
    L.add("removeUser.missing", {d.removeUser(999999), d.takeLastError()});
    L.add("search.after", J(d.searchUsers("", 0, 100)));
    const int resident = FindUser(d, "Ένοικος Σπόρος");
    L.add("resident.id", resident);

    // the seeded managed building cannot go; the seeded resident ends his stay when his record is deleted
    int managed = -1, seedB = -1;
    for (auto& b : d.getBuildings()) { if (b.address == "MANAGED 9") managed = b.id; if (b.address == "SEED STREET 1") seedB = b.id; }
    L.add("removeBuilding.managed", {d.removeBuilding(managed), d.takeLastError()});
    L.add("removeUser.resident", {d.removeUser(resident), d.takeLastError()});
    L.add("getUserById.resident", J(d.getUserById(resident)));
    L.add("removeBuilding", {d.removeBuilding(id1), d.removeBuilding(id2), d.removeBuilding(seedB)});
    L.add("buildings.end", J(d.getBuildings()));
    L.add("search.end", J(d.searchUsers("", 0, 100)));
    L.add("errors.left", d.takeLastError());
}

static json J(const Residency& r) { return {{"id", r.id}, {"user_id", r.user_id}, {"apartment_id", r.apartment_id}, {"from_date", r.from_date}, {"to_date", r.to_date}}; }
static json J(const DataConn::Resident& r) {
    return {{"id", r.id}, {"user_id", r.user_id}, {"apartment_id", r.apartment_id}, {"full_name", r.full_name}, {"phone", r.phone}, {"email", r.email},
            {"start_date", r.start_date}, {"end_date", r.end_date}, {"note", r.note}, {"created_at", r.created_at}, {"building_id", r.building_id},
            {"apartment", r.apartment}, {"building", r.building}, {"legacy_user_id", r.legacy_user_id}, {"exit_owed", r.exit_owed}};
}

// Area 2: apartment history and residents (runs after Scenario: MANAGED 9 and the seed client are still there).
static void ScenarioResidents(DataConn& d, Log& L) {
    int mb = -1;
    for (auto& b : d.getBuildings()) if (b.address == "MANAGED 9") mb = b.id;
    int m1 = d.addApartment(mb, "M1"), m2 = d.addApartment(mb, "M2");
    DataConn::Resident r1; r1.apartment_id = m1; r1.full_name = "  Μαρία Αλεξίου \t"; r1.phone = "690"; r1.start_date = "2025-01-01"; r1.note = "σημ";
    DataConn::Resident r2; r2.apartment_id = m2; r2.full_name = "Νίκος"; r2.start_date = "2025-03-01";
    int s1 = d.addResident(r1), s2 = d.addResident(r2);
    L.add("addResident", {s1, s2});
    DataConn::Resident bad = r1; bad.full_name = "  ";
    L.add("addResident.noname", {d.addResident(bad), d.takeLastError()});
    bad = r1; bad.start_date = "2025-1-1";
    L.add("addResident.baddate", {d.addResident(bad), d.takeLastError()});
    bad = r1; bad.apartment_id = 99999;
    L.add("addResident.noapt", {d.addResident(bad), d.takeLastError()});
    L.add("getResidents", J(d.getResidents(mb, false)));
    DataConn::Resident st1 = d.getResidentById(s1);
    L.add("getResidentById", J(st1));
    L.add("getResidentById.missing", J(d.getResidentById(99999)));
    L.add("getResidentStays", J(d.getResidentStays(st1.user_id)));
    L.add("residentUserFor", {d.residentUserFor(st1.user_id), d.residentUserFor(99999)});
    L.add("editResident", d.editResident(s1, " Μαρία Α. ", "691", "m@x.gr", "νέα"));
    L.add("editResident.bad", {d.editResident(99999, "x", "", "", ""), d.takeLastError(), d.editResident(s1, "   ", "", "", ""), d.takeLastError()});
    L.add("endResident.early", {d.endResident(s1, "2024-12-31"), d.takeLastError()});
    L.add("endResident", d.endResident(s1, "2025-06-30"));
    L.add("endResident.again", {d.endResident(s1, "2025-07-30"), d.takeLastError()});
    L.add("addResident.reuse-active", {d.addResident(r2, s2), d.takeLastError()});
    L.add("addResident.reuse-missing", {d.addResident(r2, 99999), d.takeLastError()});
    DataConn::Resident back = r1; back.apartment_id = m2; back.full_name = "Μαρία Αλεξίου"; back.start_date = "2025-07-01";
    L.add("addResident.reuse", d.addResident(back, s1));
    L.add("getResidents.all", J(d.getResidents(mb, true)));
    L.add("getResidentStays.after", J(d.getResidentStays(st1.user_id)));
    L.add("getUserById.resident", J(d.getUserById(st1.user_id)));

    // apartment history of a client
    User h; h.full_name = "History Client"; d.addUser(h);
    int hid = FindUser(d, "History Client");
    Residency a; a.apartment_id = m1; a.from_date = "2024-01-01"; a.to_date = "2024-06-30";
    Residency b; b.apartment_id = m2; b.from_date = "2024-07-01";
    L.add("setResidencyHistory", d.setResidencyHistory(hid, {a, b}));
    L.add("getUserResidencies", J(d.getUserResidencies(hid)));
    L.add("getResidencies", J(d.getResidencies(m2)));
    L.add("getUserById.history", J(d.getUserById(hid)));
    L.add("getApartmentOnDate", {d.getApartmentOnDate(hid, 2023, 12, 31), d.getApartmentOnDate(hid, 2024, 3, 1), d.getApartmentOnDate(hid, 2024, 7, 1),
                                 d.getApartmentOnDate(hid, 2099, 1, 1), d.getApartmentOnDate(0, 2024, 1, 1), d.getApartmentOnDate(99999, 2024, 1, 1)});
    Residency gap1; gap1.apartment_id = m1; gap1.from_date = ""; gap1.to_date = "2024-02-01";
    Residency gap2; gap2.apartment_id = m2; gap2.from_date = "2024-05-01"; gap2.to_date = "2024-08-01";
    L.add("setResidencyHistory.gap", d.setResidencyHistory(hid, {gap1, gap2}));
    L.add("getUserResidencies.gap", J(d.getUserResidencies(hid)));
    L.add("getApartmentOnDate.gap", {d.getApartmentOnDate(hid, 2024, 3, 1), d.getApartmentOnDate(hid, 2024, 6, 1), d.getApartmentOnDate(hid, 2025, 1, 1)});
    // the seed client's two charges (March and September 2024) move with his new history
    int seed = FindUser(d, "Seed Client");
    Residency c1; c1.apartment_id = m1; c1.from_date = "2024-01-01"; c1.to_date = "2024-05-31";
    Residency c2; c2.apartment_id = m2; c2.from_date = "2024-06-01";
    L.add("setResidencyHistory.charges", d.setResidencyHistory(seed, {c1, c2}));
    L.add("getUserById.seed", J(d.getUserById(seed)));
    L.add("errors.left2", d.takeLastError());
}

static json J(const Service& s) {
    return {{"id", s.id}, {"label", s.label}, {"code", s.code}, {"extra_notes", s.extra_notes}, {"created_at", s.created_at},
            {"suggested_price", s.suggested_price}, {"cost_price", s.cost_price}};
}
static json J(const MasterService& m) { return {{"id", m.id}, {"label", m.label}, {"created_at", m.created_at}}; }
static json J(const DataConn::MasterServiceSummary& m) {
    json rosters = json::array(); for (auto& r : m.componentRosters) rosters.push_back(J(r));
    return {{"package", J(m.masterService)}, {"components", J(m.components)}, {"rosters", rosters}};
}

// Area 3: the services catalog and packages (runs after the others: "Seed service" and Seed Client are there).
static void ScenarioServices(DataConn& d, Log& L) {
    L.add("searchServices.seed", J(d.searchServices("", 0, 100)));
    const int seed = FindUser(d, "Seed Client");
    int seedSvc = -1;
    for (auto& s : d.searchServices("Seed", 0, 10)) seedSvc = s.id;
    Service a; a.label = "Καθαριότητα"; a.code = "K-01"; a.extra_notes = "κάθε μήνα"; a.suggested_price = 12.345; a.cost_price = 3.333;
    Service b; b.label = "Lift service"; b.suggested_price = 40;
    Service neg; neg.label = "neg"; neg.suggested_price = -1;
    Service orphan; orphan.label = "Orphan roster";
    int ia = d.addServiceGetId(-1, a);
    bool ib = d.addService(seed, b);
    L.add("addService", {ia, ib, d.addServiceGetId(-1, neg), d.addServiceGetId(99999, orphan), d.takeLastError()});
    int ibId = -1;
    for (auto& s : d.searchServices("Lift", 0, 10)) ibId = s.id;
    L.add("getServiceById", {J(d.getServiceById(ia)), J(d.getServiceById(ibId)), J(d.getServiceById(99999))});
    Service ae = d.getServiceById(ia); ae.label = "Καθαριότητα κοινόχρηστων"; ae.code = "K-02"; ae.suggested_price = 15; ae.cost_price = 0;
    Service be = d.getServiceById(ibId); be.cost_price = 10.005; be.extra_notes = "ασανσέρ";
    Service missing; missing.label = "x";
    L.add("editService", {d.editService(ia, ae), d.editService(ibId, be), d.editService(99999, missing), d.editService(ia, neg)});
    L.add("getServiceById.edited", {J(d.getServiceById(ia)), J(d.getServiceById(ibId))});
    L.add("addServiceUser", {d.addServiceUser(ia, seed), d.addServiceUser(ia, seed), d.addServiceUser(ia, 99999), d.takeLastError(),
                             d.addServiceUser(seedSvc, seed)});
    L.add("getServicesForUser", {J(d.getServicesForUser(seed)), J(d.getServicesForUser(99999))});
    L.add("getUsersForService", {J(d.getUsersForService(ia)), J(d.getUsersForService(99999))});
    L.add("searchServices", {J(d.searchServices("lift", 0, 10)), J(d.searchServices("μήνα", 0, 10)), J(d.searchServices("", 1, 2)), J(d.searchServices("", 0, -1))});
    L.add("advancedSearchServices", {J(d.advancedSearchServices("LIFT", "", "")), J(d.advancedSearchServices("", "ΑΣΑΝΣΈΡ", "")),
                                     J(d.advancedSearchServices("", "", "1")), J(d.advancedSearchServices("", "", ""))});

    // packages
    int p1 = d.addMasterService("Πακέτο Α"), p2 = d.addMasterService("Alpha pack");
    L.add("addMasterService", {p1, p2});
    L.add("addMasterServiceComponent", {d.addMasterServiceComponent(p1, ia), d.addMasterServiceComponent(p1, ibId), d.addMasterServiceComponent(p1, ia),
                                        d.addMasterServiceComponent(p2, seedSvc), d.addMasterServiceComponent(p1, 99999), d.takeLastError()});
    L.add("getMasterServices", J(d.getMasterServices()));
    L.add("getMasterServiceComponents", {J(d.getMasterServiceComponents(p1)), J(d.getMasterServiceComponents(99999))});
    L.add("getMasterServiceSummaries", J(d.getMasterServiceSummaries()));
    L.add("removeMasterServiceComponent", {d.removeMasterServiceComponent(p1, ibId), d.removeMasterServiceComponent(p1, ibId)});
    L.add("components.after-remove", J(d.getMasterServiceComponents(p1)));
    L.add("addMasterServiceComponent.back", d.addMasterServiceComponent(p1, ibId));
    L.add("components.back", J(d.getMasterServiceComponents(p1)));
    L.add("renameMasterService", {d.renameMasterService(p2, "Beta pack"), d.renameMasterService(99999, "x")});
    L.add("removeMasterService", {d.removeMasterService(p2), d.removeMasterService(p2), d.renameMasterService(p2, "retired")});
    L.add("getMasterServices.after", J(d.getMasterServices()));

    L.add("removeService", {d.removeService(ibId), d.removeService(99999), d.takeLastError()});
    L.add("searchServices.after", J(d.searchServices("", 0, 100)));
    L.add("getServiceById.removed", J(d.getServiceById(ibId)));
    L.add("errors.left3", d.takeLastError());
}

static json J(const Payment& p) {
    return {{"id", p.id}, {"service_id", p.service_id}, {"user_id", p.user_id}, {"date", std::to_string(p.year) + "-" + std::to_string(p.month) + "-" + std::to_string(p.day)},
            {"due", p.amount_due}, {"paid", p.amount_paid}, {"balance", p.balance}, {"status", p.status}, {"notes", p.notes}, {"direction", p.direction},
            {"resolution_date", p.resolution_date}, {"resolved_at", p.resolved_at}, {"apartment_id", p.apartment_id}, {"created_at", p.created_at},
            {"receipt_id", p.receipt_id}, {"batch_id", p.batch_id}, {"joint_op_id", p.joint_op_id}, {"contract_id", p.contract_id},
            {"offer", std::to_string(p.used_offer_id) + "|" + p.used_offer_name + "|" + std::to_string(p.used_list_price) + "|" + std::to_string(p.used_discount)}};
}
static json J(const MoneyPayment& m) {
    return {{"id", m.id}, {"user_id", m.user_id}, {"pay_date", m.pay_date}, {"amount", m.amount}, {"direction", m.direction}, {"method", m.method},
            {"reference", m.reference}, {"notes", m.notes}, {"receipt_id", m.receipt_id}, {"batch_id", m.batch_id}, {"created_at", m.created_at}, {"allocated", m.allocated}};
}
static json J(const Allocation& a) { return {{"payment_id", a.payment_id}, {"charge_id", a.charge_id}, {"amount", a.amount}}; }

// Area 4: charges, money, allocations and the receipts that issue themselves (after the others: Seed Client / services).
static void ScenarioMoney(DataConn& d, Log& L) {
    const int seed = FindUser(d, "Seed Client"), hist = FindUser(d, "History Client");
    int svc = -1, svc2 = -1;
    for (auto& s : d.searchServices("", 0, 100)) { if (s.label == "Seed service") svc = s.id; if (s.label == "Καθαριότητα κοινόχρηστων") svc2 = s.id; }
    L.add("money.ids", {seed, hist, svc, svc2});
    auto line = [&](int user, int service, int y, int m, int dd, double due, double paid, const char* status, const char* dir = "in") {
        Payment p; p.user_id = user; p.service_id = service; p.year = y; p.month = m; p.day = dd; p.amount_due = due; p.amount_paid = paid;
        p.status = status; p.direction = dir; return p; };
    Payment pend = line(seed, svc, 2025, 1, 10, 100, 0, "pending");
    Payment full = line(seed, svc2, 2025, 2, 11, 80, 80, "paid"); full.notes = "εξοφλημένη";
    Payment part = line(seed, svc, 2025, 3, 12, 60, 20, "pending");
    Payment fut = line(hist, svc, 2026, 6, 1, 30, 0, "future"); fut.resolution_date = "2026-06-30";
    Payment out = line(-1, svc2, 2025, 4, 2, 40, 0, "pending", "out"); out.notes = "κόστος";
    Payment odd = line(seed, svc, 2025, 5, 5, 10.005, 3.333, "pending"); odd.resolved_at = "2025-05-06 10:00:00"; odd.created_at = "2025-05-05 09:30:00";
    Payment bad = line(seed, svc, 2025, 13, 1, 10, 0, "pending");
    L.add("addPayment", {d.addPayment(pend), d.addPayment(full), d.addPayment(part), d.addPayment(fut), d.addPayment(out), d.addPayment(odd)});
    L.add("addPayment.bad", {d.addPayment(bad), d.takeLastError()});
    Payment b1 = line(hist, svc, 2025, 6, 1, 25, 25, "paid"), b2 = line(hist, svc2, 2025, 6, 1, 35, 10, "pending");
    L.add("addPaymentBatch", {d.addPaymentBatch({b1, b2}, "Πακέτο καθαριότητας"), d.addPaymentBatch({pend}, "one"), d.addPaymentBatch({}, "none"), d.takeLastError()});
    auto all = d.getAllPayments();
    L.add("getAllPayments", J(all));
    auto find = [&](const char* notesOrNull, int user, double due) { for (auto& p : d.getAllPayments()) if (p.user_id == user && std::abs(p.amount_due - due) < 0.001 && (!notesOrNull || p.notes == notesOrNull)) return p.id; return -1; };
    const int idPend = find(nullptr, seed, 100), idFull = find(nullptr, seed, 80), idPart = find(nullptr, seed, 60), idOut = find(nullptr, -1, 40), idFut = find(nullptr, hist, 30);
    L.add("charge.ids", {idPend, idFull, idPart, idOut, idFut});
    L.add("getPaymentById", {J(d.getPaymentById(idFull)), J(d.getPaymentById(999999))});
    L.add("lists", {J(d.getPaymentsForUser(seed)), J(d.getPaymentsForService(svc2)), J(d.getFuturePayments()), J(d.getRecentPayments(4))});
    L.add("getPaymentsForApartment", J(d.getPaymentsForApartment(d.getPaymentById(idPend).apartment_id)));
    L.add("advancedSearchPayments", {J(d.advancedSearchPayments("2025", "", "", "", "", "", "", "", "", "", "", "", "", "")),
                                     J(d.advancedSearchPayments("", "2", "11", "80", "", "", "", "", "", "seed", "", "", "", "")),
                                     J(d.advancedSearchPayments("", "", "", "", "", "pend", "", "", "", "", "SEED", "", "", "")),
                                     J(d.advancedSearchPayments("", "", "", "", "", "", "out", "κόστος", "", "", "", "", "", ""))});

    // paying out a cost line
    L.add("payOutCharge", {d.payOutCharge(idOut, 15, "2025-04-03"), d.payOutCharge(idOut, 30, "2025-04-04"), d.takeLastError(),
                           d.payOutCharge(idOut, 0, "2025-04-04"), d.takeLastError(), d.payOutCharge(idOut, 5, "2025-4-4"), d.takeLastError(),
                           d.payOutCharge(idPend, 5, "2025-04-04"), d.takeLastError(), d.payOutCharge(idOut, 25, "2025-04-05")});
    L.add("getPaymentById.out", J(d.getPaymentById(idOut)));

    // editing: pay the partial in full (its receipt issues), lower nothing, refuse a due under what is paid
    Payment pe = d.getPaymentById(idPart); pe.amount_paid = 60; pe.notes = "τώρα εξοφλημένη";
    L.add("editPayment.payfull", {d.editPayment(idPart, pe), d.takeLastError()});
    L.add("getPaymentById.part", J(d.getPaymentById(idPart)));
    Payment pl = d.getPaymentById(idPend); pl.amount_paid = 30; pl.day = 20;
    L.add("editPayment.paysome", {d.editPayment(idPend, pl), d.takeLastError()});
    pl = d.getPaymentById(idPend); pl.amount_paid = 10;
    L.add("editPayment.lower", {d.editPayment(idPend, pl), d.takeLastError()});
    pl = d.getPaymentById(idPend); pl.amount_due = 5;
    L.add("editPayment.dueunder", {d.editPayment(idPend, pl), d.takeLastError()});
    Payment fe = d.getPaymentById(idFull); fe.amount_due = 90; fe.amount_paid = 80;
    L.add("editPayment.receipted", {d.editPayment(idFull, fe), d.takeLastError()});
    L.add("editPayment.missing", {d.editPayment(999999, Payment{}), d.takeLastError()});

    // money with allocations; what is left is credit
    MoneyPayment mp; mp.user_id = seed; mp.pay_date = "2025-07-01"; mp.amount = 120; mp.method = "bank"; mp.reference = "TRX-1"; mp.notes = "μεταφορά";
    const double pendLeft = d.getPaymentById(idPend).balance;
    std::vector<Allocation> al = {{-1, idPend, pendLeft}};
    const int mid = d.recordPayment(mp, al, nullptr);
    L.add("recordPayment", {mid > 0, d.takeLastError()});
    L.add("credit", {d.getClientCredit(seed), d.getClientCredit(999999)});
    MoneyPayment over = mp; over.amount = 5; over.reference = "";
    L.add("recordPayment.over", {d.recordPayment(over, {{-1, idPend, 50}}, nullptr), d.takeLastError()});
    Receipt how; how.method = "card"; how.bank_ref = "POS-77"; how.paper_ref = "Π-12"; how.series = "B";
    Payment more = line(seed, svc2, 2025, 8, 8, 45, 0, "pending");
    d.addPayment(more);
    const int idMore = find(nullptr, seed, 45);
    MoneyPayment mp2; mp2.user_id = seed; mp2.pay_date = "2025-08-09"; mp2.amount = 45;
    L.add("recordPayment.receipt", {d.recordPayment(mp2, {{-1, idMore, 45}}, &how) > 0, d.takeLastError()});
    L.add("getPaymentById.more", J(d.getPaymentById(idMore)));
    L.add("money", {J(d.getMoneyForUser(seed)), J(d.getRecentMoney(3)), J(d.getMoneyForCharge(idPend)), J(d.getAllocationsForMoney(mid)), J(d.getOpenCharges(seed))});
    L.add("issueReceiptForMoney", {d.issueReceiptForMoney(how, {mid}), d.takeLastError(), d.issueReceiptForMoney(how, {999999}), d.takeLastError()});

    // removing
    L.add("removePayment", {d.removePayment(idFut), d.removePayment(idFull), d.takeLastError(), d.removePayment(999999), d.takeLastError()});
    L.add("getAllPayments.end", J(d.getAllPayments()));
    L.add("errors.left4", d.takeLastError());
}

// ---- Διαχείριση: the managed buildings list and a building's monthly expenses ----
static json J(const DataConn::ManagedRow& m) {
    return {{"b", m.building_id}, {"u", m.user_id}, {"address", m.address}, {"afm", m.afm}, {"phone", m.phone}, {"email", m.email}, {"code", m.special_code},
            {"apts", m.apartments}, {"fund", m.fund}, {"owed", m.owed}, {"init", m.initialFund}, {"fee", m.fee}};
}
static json J(const DataConn::MonthlyBill& b) {
    return {{"id", b.id}, {"b", b.building_id}, {"op", b.op_id}, {"ym", b.ym}, {"status", b.status}, {"resolved", b.resolved_date}, {"note", b.note},
            {"created", b.created_at}, {"total", b.total}, {"covered", b.covered}, {"collected", b.collected}, {"owed", b.owed}, {"whole", b.whole}};
}
static json J(const DataConn::BillReason& r) { return {{"reason", r.reason}, {"amount", r.amount}, {"partner_id", r.partner_id}, {"partner", r.partner}, {"fee", r.is_fee}}; }
static json J(const DataConn::BillShare& s) {
    return {{"u", s.user_id}, {"apt", s.apartment_id}, {"name", s.name}, {"apartment", s.apartment}, {"charges", s.charges}, {"amount", s.amount}, {"paid", s.paid}, {"balance", s.balance}};
}

static void ScenarioMonthly(DataConn& d, Log& L) {
    int bid = -1; for (auto& b : d.getBuildings()) if (b.address == "MANAGED 9") bid = b.id;
    const int a1 = d.addApartment(bid, "Μ1"), a2 = d.addApartment(bid, "Μ2"), a3 = d.addApartment(bid, "Μ3");
    DataConn::Resident r; r.start_date = "2026-01-01";
    r.apartment_id = a1; r.full_name = "Ένοικος Ένα"; d.addResident(r);
    r.apartment_id = a2; r.full_name = "Ένοικος Δύο"; d.addResident(r);
    int u1 = -1, u2 = -1; for (auto& x : d.getResidents(bid, false)) { if (x.apartment_id == a1) u1 = x.user_id; if (x.apartment_id == a2) u2 = x.user_id; }
    const int bc = d.buildingClientId(bid);
    L.add("monthly.ids", {bid, a1, a2, a3, u1, u2, bc > 0, d.buildingClientId(999999)});
    L.add("managed", {J(d.pageManagedBuildings("", {}, 0, 50)), d.countManagedBuildings(""), J(d.pageManagedBuildings("managed", {{7, false}, {1, true}}, 0, 10)),
                      d.countManagedBuildings("nothing like it"), d.lastBillFee(bid)});
    using R = DataConn::BillReason;
    auto share = [](int apt, int user, double amount) { JointShare s; s.apartment_id = apt; s.user_id = user; s.amount = amount; return s; };
    auto fee = [](double a) { R x; x.reason = "Αμοιβή διαχείρισης (δική μας)"; x.amount = a; x.is_fee = true; return x; };
    std::vector<R> lines = { {"ΔΕΗ", 60}, {"Καθαριότητα", 40}, fee(20) };
    std::vector<JointShare> sh = { share(a1, u1, 50), share(a2, u2, 40), share(a3, bc, 30) };
    L.add("addMonthlyBill.refused", {d.addMonthlyBill(bid, "2026-13", "", lines, sh), d.takeLastError(),
                                     d.addMonthlyBill(bid, "2026-01", "", { {"ΔΕΗ", 60}, fee(10), fee(10) }, sh), d.takeLastError(),
                                     d.addMonthlyBill(bid, "2026-01", "", { {"ΔΕΗ", 120}, fee(-1) }, sh), d.takeLastError(),
                                     d.addMonthlyBill(bid, "2026-01", "", { {"  ", 120} }, sh), d.takeLastError(),
                                     d.addMonthlyBill(bid, "2026-01", "", { {"ΔΕΗ", 100} }, sh), d.takeLastError(),
                                     d.addMonthlyBill(999999, "2026-01", "", lines, sh), d.takeLastError()});
    const int m1 = d.addMonthlyBill(bid, "2026-01", "πρώτος μήνας", lines, sh);
    L.add("addMonthlyBill", {m1 > 0, d.takeLastError(), d.addMonthlyBill(bid, "2026-02", "", lines, sh), d.takeLastError()});
    L.add("bill", {J(d.getMonthlyBills(bid, "", false)), J(d.getMonthlyBills(bid, "2026-01", true)), J(d.getBillReasons(m1)), J(d.getBillShares(m1)), d.lastBillFee(bid)});

    // the first resident pays his share in full; the month can no longer be cancelled
    auto pay = [&](int user, double amount, int charge) { MoneyPayment m; m.user_id = user; m.pay_date = "2026-02-05"; m.amount = amount; return d.recordPayment(m, {{-1, charge, amount}}, nullptr) > 0; };
    auto chargeOf = [&](int user, int apt) { for (auto& s : d.getBillShares(m1)) if (s.user_id == user && s.apartment_id == apt && !s.charges.empty()) return s.charges.back(); return -1; };
    L.add("pay.u1", {pay(u1, 50, chargeOf(u1, a1)), d.takeLastError()});
    L.add("cancel.collected", {d.cancelMonthlyBill(m1), d.takeLastError(), d.cancelMonthlyBill(999999), d.takeLastError()});

    // correction 1: ΔΕΗ 60 -> 30, the first resident's share 50 -> 20: he paid 50, 30 go back to him
    double back = -1;
    L.add("edit.1", {d.editMonthlyBill(m1, "διόρθωση", { {"ΔΕΗ", 30}, {"Καθαριότητα", 40}, fee(20) }, { share(a1, u1, 20), share(a2, u2, 40), share(a3, bc, 30) }, &back), back, d.takeLastError()});
    L.add("bill.1", {J(d.getMonthlyBills(bid, "", false)), J(d.getBillShares(m1)), J(d.getBillReasons(m1))});
    // correction 2: the first resident takes over Μ3 (30); his share of Μ1 goes 20 -> 10 and the 10 pays Μ3: nothing back
    L.add("edit.2", {d.editMonthlyBill(m1, "δεύτερη", { {"ΔΕΗ", 20}, {"Καθαριότητα", 40}, fee(20) }, { share(a1, u1, 10), share(a2, u2, 40), share(a3, u1, 30) }, &back), back, d.takeLastError()});
    L.add("bill.2", {J(d.getMonthlyBills(bid, "", false)), J(d.getBillShares(m1))});
    L.add("edit.refused", {d.editMonthlyBill(m1, "", { {"ΔΕΗ", 20} }, { share(a1, u1, 10) }, &back), d.takeLastError(),
                           d.editMonthlyBill(m1, "", { {"ΔΕΗ", 20}, fee(5), fee(5) }, {}, &back), d.takeLastError(),
                           d.editMonthlyBill(999999, "", lines, sh, &back), d.takeLastError()});

    // paying it: not while residents owe and the fund is empty; then everyone pays and it closes
    L.add("resolve.short", {d.resolveMonthlyBill(m1, "2026-02-28"), d.takeLastError()});
    L.add("pay.rest", {pay(u1, 20, chargeOf(u1, a3)), pay(u2, 40, chargeOf(u2, a2)), d.takeLastError()});
    L.add("resolve", {d.resolveMonthlyBill(m1, "2026-02-28"), d.resolveMonthlyBill(m1, "2026-02-28"), d.takeLastError(),
                      d.editMonthlyBill(m1, "", lines, sh, &back), d.takeLastError(), d.cancelMonthlyBill(m1), d.takeLastError()});

    // the next month, the whole building as one (no split), logged by mistake and cancelled
    const int m2 = d.addMonthlyBill(bid, "2026-02", "όλη", { {"Ασανσέρ", 75}, fee(25) }, {});
    L.add("whole", {m2 > 0, d.takeLastError(), J(d.getBillShares(m2)), d.lastBillFee(bid), J(d.pageManagedBuildings("", {}, 0, 50))});
    L.add("whole.cancel", {d.cancelMonthlyBill(m2), d.takeLastError(), J(d.getMonthlyBills(bid, "", false)), d.lastBillFee(bid)});
    L.add("errors.monthly", d.takeLastError());
}

// ---- compare two database files ----
static std::vector<std::string> Dump(const fs::path& file) {
    std::vector<std::string> out;
    sqlite3* db = nullptr;
    sqlite3_open_v2(file.string().c_str(), &db, SQLITE_OPEN_READONLY, nullptr);
    std::vector<std::string> tables;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT IN ('app_accounts') ORDER BY name", -1, &st, nullptr);
    while (sqlite3_step(st) == SQLITE_ROW) tables.push_back((const char*)sqlite3_column_text(st, 0));
    sqlite3_finalize(st);
    for (auto& t : tables) {
        std::string sql = t == "sqlite_sequence" ? "SELECT * FROM sqlite_sequence WHERE name <> 'app_accounts' ORDER BY name"
                                                 : "SELECT * FROM \"" + t + "\" ORDER BY rowid";
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { out.push_back(t + ": cannot read"); continue; }
        while (sqlite3_step(st) == SQLITE_ROW) {
            std::string row = t + ":";
            for (int i = 0; i < sqlite3_column_count(st); i++) {
                std::string col = sqlite3_column_name(st, i);
                if (t == "audit_log" && (col == "actor" || col == "prev_hash" || col == "hash")) continue;
                const unsigned char* v = sqlite3_column_text(st, i);
                row += " " + col + "=" + (v ? Mask((const char*)v) : "NULL");
            }
            out.push_back(row);
        }
        sqlite3_finalize(st);
    }
    sqlite3_close(db);
    return out;
}

static int Compare(const char* what, const std::vector<std::string>& a, const std::vector<std::string>& b) {
    int diffs = 0;
    for (size_t i = 0; i < std::max(a.size(), b.size()); i++) {
        const std::string& x = i < a.size() ? a[i] : "<none>";
        const std::string& y = i < b.size() ? b[i] : "<none>";
        if (x != y && diffs++ < 15) std::printf("DIFF %s #%zu\n  sqlite: %s\n  api:    %s\n", what, i, x.c_str(), y.c_str());
    }
    std::printf("%s: %zu vs %zu lines, %d different\n", what, a.size(), b.size(), diffs);
    return diffs;
}

#ifdef _WIN32
static std::string RandomText(int n) {
    static const char* abc = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
    std::random_device rd; std::string s;
    for (int i = 0; i < n; i++) s += abc[rd() % 57];
    return s;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: parity_test <path to BManager.Api.dll>\n"); return 2; }
    const fs::path dll = fs::absolute(argv[1]);
    const fs::path dir = fs::temp_directory_path() / ("bmanager_parity_" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(dir); fs::create_directories(dir);

    {   // the schema and the seed, made by the C++ app itself
        SqliteConn c((dir / "base.db").string());
        Building s; s.address = "SEED STREET 1"; int sb = c.addBuilding(s);
        int s1 = c.addApartment(sb, "S1"), s2 = c.addApartment(sb, "S2");
        Building m; m.address = "MANAGED 9"; int mb = c.addBuilding(m); c.setBuildingManaged(mb, true);
        DataConn::Resident r; r.apartment_id = s1; r.full_name = "Ένοικος Σπόρος"; r.start_date = "2026-01-01";
        if (c.addResident(r) <= 0) { std::printf("seed: addResident failed: %s\n", c.takeLastError().c_str()); return 1; }
        User u; u.full_name = "Seed Client"; u.apartment_id = s2; c.addUser(u);
        // two charges of the seed client, so a new residency history has charges to re-place
        Service sv; sv.label = "Seed service"; const int sid = c.addServiceGetId(-1, sv);
        int uid = -1;
        for (auto& x : c.searchUsers("Seed Client", 0, 5)) uid = x.id;
        for (int mo : {3, 9}) {
            Payment p; p.service_id = sid; p.user_id = uid; p.year = 2024; p.month = mo; p.day = 15; p.amount_due = 50; p.status = "pending";
            if (!c.addPayment(p)) { std::printf("seed: addPayment failed: %s\n", c.takeLastError().c_str()); return 1; }
        }
    }
    for (const char* n : {"a.db", "b.db"}) fs::copy_file(dir / "base.db", dir / n);
    { SqliteConn touch((dir / "b.db").string()); }          // whatever opening does to a file, b gets it too (a is opened below)

    const int port = 50000 + (int)(GetCurrentProcessId() % 10000);
    const std::string pass = RandomText(24);
    SetEnvironmentVariableA("BMANAGER_Backend__DbPath", (dir / "b.db").string().c_str());
    SetEnvironmentVariableA("BMANAGER_Jwt__Secret", RandomText(48).c_str());
    SetEnvironmentVariableA("BMANAGER_Bootstrap__AdminPassword", pass.c_str());
    SetEnvironmentVariableA("ASPNETCORE_URLS", ("http://127.0.0.1:" + std::to_string(port)).c_str());
    SetEnvironmentVariableA("ASPNETCORE_ENVIRONMENT", "Production");
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE logFile = CreateFileW((dir / "api.log").wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, nullptr);
    STARTUPINFOW si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = logFile;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"dotnet \"" + dll.wstring() + L"\"";
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, dll.parent_path().wstring().c_str(), &si, &pi)) {
        std::printf("could not start the backend (%lu)\n", GetLastError()); return 1;
    }
    auto stop = [&] { TerminateProcess(pi.hProcess, 0); WaitForSingleObject(pi.hProcess, 5000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); CloseHandle(logFile); };

    HttpConn api("127.0.0.1", port);
    bool in = false;
    for (int i = 0; i < 120 && !in; i++) { in = api.login("admin", pass); if (!in) std::this_thread::sleep_for(std::chrono::milliseconds(250)); }
    if (!in) { std::printf("could not log in to the backend: %s (log: %s)\n", api.takeLastError().c_str(), (dir / "api.log").string().c_str()); stop(); return 1; }
    int fails = 0;
    {   // a few auth checks (no roles yet): a wrong password and a missing token are refused
        HttpConn wrong("127.0.0.1", port);
        if (wrong.login("admin", pass + "x")) { std::printf("FAIL: a wrong password logged in\n"); fails++; }
        if (!wrong.getBuildings().empty() || wrong.takeLastError().empty()) { std::printf("FAIL: a call without a token was answered\n"); fails++; }
        if (wrong.setupNeeded() || wrong.setupFirstAdmin("intruder", "0123456789x")) { std::printf("FAIL: first-admin setup allowed with an admin present\n"); fails++; }
        wrong.takeLastError();
        // the demo role switch: an admin acting as a worker loses the admin-only calls, and can switch back
        HttpConn demo("127.0.0.1", port);
        demo.login("admin", pass);
        if (!demo.actAs("worker") || demo.role() != "worker") { std::printf("FAIL: act as worker: %s\n", demo.takeLastError().c_str()); fails++; }
        if (demo.createAccount("w1", "worker-pass-1", "worker") || !demo.accounts().empty()) { std::printf("FAIL: a worker made an account / listed accounts\n"); fails++; }
        demo.takeLastError();
        if (demo.getBuildings().empty()) { std::printf("FAIL: acting worker cannot read buildings: %s\n", demo.takeLastError().c_str()); fails++; }
        if (!demo.actAs("admin") || !demo.createAccount("w1", "worker-pass-1", "worker")) { std::printf("FAIL: back to admin / make a worker: %s\n", demo.takeLastError().c_str()); fails++; }
        HttpConn worker("127.0.0.1", port);
        if (!worker.login("w1", "worker-pass-1") || worker.role() != "worker" || worker.actAs("admin")) { std::printf("FAIL: worker login / a worker switched to admin\n"); fails++; }
        worker.takeLastError();
        int wid = -1; for (auto& a : demo.accounts()) if (a.username == "w1") wid = a.id;
        if (!demo.setAccountActive(wid, false) || !worker.getBuildings().empty()) { std::printf("FAIL: a disabled worker is still answered\n"); fails++; }
        std::printf("auth checks done (login, no token, setup, act-as, worker, disable)\n");
    }

    Log viaSqlite, viaApi;
    { SqliteConn local((dir / "a.db").string()); Scenario(local, viaSqlite); ScenarioResidents(local, viaSqlite); ScenarioServices(local, viaSqlite); ScenarioMoney(local, viaSqlite); ScenarioMonthly(local, viaSqlite); }
    Scenario(api, viaApi);
    ScenarioResidents(api, viaApi);
    ScenarioServices(api, viaApi);
    ScenarioMoney(api, viaApi);
    ScenarioMonthly(api, viaApi);
    stop();

    if (std::getenv("PARITY_SHOW")) for (auto& l : viaSqlite.lines) std::printf("%s\n", l.c_str());   // PARITY_SHOW=1: print every answer
    fails += Compare("answers", viaSqlite.lines, viaApi.lines);
    fails += Compare("database", Dump(dir / "a.db"), Dump(dir / "b.db"));
    if (fails == 0) { std::printf("parity OK (%zu answers)\n", viaSqlite.lines.size()); std::error_code ec; fs::remove_all(dir, ec); }
    else std::printf("PARITY FAILED (files kept in %s)\n", dir.string().c_str());
    return fails == 0 ? 0 : 1;
}
#else
int main() { std::printf("parity_test: Windows only for now\n"); return 0; }
#endif
