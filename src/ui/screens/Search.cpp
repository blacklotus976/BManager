// Αναζήτηση: one search over everything, with advanced filters per kind.
#include "Ui.h"

// this file's own functions, used above where they are defined
static bool SqHit(const std::string& hay, const std::string& needle);
// ---------------------------------------------------------------------------
// SEARCH SCREEN ("Αναζήτηση")
// ---------------------------------------------------------------------------
// Opens like a search engine: one big bar in the middle of an otherwise calm page. As soon as
// something is typed (or a category is chosen) the bar glides to the top and the results appear
// under it -- clients, services, apartments and buildings side by side in four equal columns
// (each with its own pager); payments and packages have their own category chips. One box
// searches EVERYTHING, Greek-aware (case, accents and the final sigma are ignored, so
// "παπαδοπουλος" finds "ΠΑΠΑΔΟΠΟΥΛΟΣ"), and every part of a result that matched is lit in yellow.
// Choosing a category adds a filter form whose fields follow the current data model.
// ---------------------------------------------------------------------------
static int g_sqCat = 0;   // 0 Όλα, 1 Πελάτες, 2 Πολυκατοικίες, 3 Διαμερίσματα, 4 Υπηρεσίες, 5 Πακέτα, 6 Πληρωμές, 7 Αποδείξεις
static const char* kSqCats[] = { "Όλα", "Πελάτες", "Διαχείριση", "Διαμερίσματα", "Υπηρεσίες", "Πακέτα", "Πληρωμές", "Αποδείξεις", "Συνεργάτες", "Προσφορές", "Σημειώσεις",
                                 "Συμβάσεις", "Αποθήκη", "Συνεργάτες πολυκατοικιών", "Ημερολόγιο" };
static const int kSqN = 15;                         // categories, «Όλα» included
static TextBuf sq_all;
static TextBuf sq_u_name, sq_u_phone, sq_u_code, sq_u_addr, sq_u_area, sq_u_postal, sq_u_apt, sq_u_service;
static int sq_u_hasApt = 0;                       // 0 any, 1 has apartment, 2 none
static TextBuf sq_b_addr, sq_b_area, sq_b_postal, sq_b_afm;
static TextBuf sq_a_building, sq_a_label, sq_a_resident;
static int sq_a_vacant = 0;                       // 0 all, 1 occupied, 2 empty
static TextBuf sq_s_label, sq_s_notes, sq_s_pkg;
static double sq_s_min = 0.0, sq_s_max = 0.0;
static TextBuf sq_k_name, sq_k_service;
static TextBuf sq_p_client, sq_p_service, sq_p_notes, sq_p_building;
static std::string sq_p_from, sq_p_to;
static int sq_p_dir = 0, sq_p_status = 0;         // dir: 0 all/1 in/2 out; status: 0 all/1 paid/2 future/3 owed
static double sq_p_min = 0.0, sq_p_max = 0.0;
static int sq_m_kind = 0;                          // Διαχείριση: 0 all, 1 residents, 2 expenses, 3 fundings, 4 fees, 5 monthly expenses
static TextBuf sq_r_name, sq_r_trade;              // Συνεργάτες
static TextBuf sq_o_name, sq_o_client;             // Προσφορές
static TextBuf sq_n_title, sq_n_text;              // Σημειώσεις
static TextBuf sq_c_client, sq_c_label;            // Συμβάσεις
static int sq_c_state = 0; static bool sq_c_owed = false;
static TextBuf sq_st_name, sq_st_partner;          // Αποθήκη
static bool sq_st_low = false;
static TextBuf sq_bp_name, sq_bp_building;         // Συνεργάτες πολυκατοικιών
static bool sq_bp_owed = false;
static TextBuf sq_d_text, sq_a_extra;              // Ημερολόγιο; a flat's «Επιπλέον»
static int sq_d_kind = 0; static std::string sq_d_from, sq_d_to;
static std::vector<std::string> g_sqRecent;       // last searches (this session)
static float g_sqAnim = 0.0f;                     // 0 = bar centred (landing), 1 = bar on top (results)
static int g_sqLastFrame = -10;
static std::string g_sqSig;                       // search signature: a change resets the pagers

static void ResetSearchForm() {
    sq_all.set("");
    for (TextBuf* b : { &sq_u_name, &sq_u_phone, &sq_u_code, &sq_u_addr, &sq_u_area, &sq_u_postal, &sq_u_apt, &sq_u_service,
                        &sq_b_addr, &sq_b_area, &sq_b_postal, &sq_b_afm, &sq_a_building, &sq_a_label, &sq_a_resident,
                        &sq_s_label, &sq_s_notes, &sq_s_pkg, &sq_k_name, &sq_k_service,
                        &sq_p_client, &sq_p_service, &sq_p_notes, &sq_p_building, &sq_r_name, &sq_r_trade, &sq_o_name, &sq_o_client,
                        &sq_n_title, &sq_n_text, &sq_c_client, &sq_c_label, &sq_st_name, &sq_st_partner, &sq_bp_name, &sq_bp_building, &sq_d_text, &sq_a_extra }) b->set("");
    sq_m_kind = 0; sq_c_state = 0; sq_c_owed = false; sq_st_low = false; sq_bp_owed = false;
    sq_u_hasApt = 0; sq_a_vacant = 0; sq_s_min = sq_s_max = 0.0; sq_p_min = sq_p_max = 0.0;
    sq_d_kind = 0; sq_d_from.clear(); sq_d_to.clear();
    sq_p_from.clear(); sq_p_to.clear(); sq_p_dir = 0; sq_p_status = 0;
}

// every word of the search somewhere in the text (accents and capitals ignored): «παπ 112» finds Παπαδάκης, Τ.Κ. 11257
static bool SqHit(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return true;
    const std::string h = FoldGreek(hay), n = FoldGreek(needle);
    for (size_t i = 0; i < n.size(); ) {
        while (i < n.size() && (n[i] == ' ' || n[i] == ',')) i++;
        size_t j = i; while (j < n.size() && n[j] != ' ' && n[j] != ',') j++;
        if (j > i && h.find(n.substr(i, j - i)) == std::string::npos) return false;
        i = j;
    }
    return true;
}
static bool SqHit(const std::string& hay, const TextBuf& needle) { return SqHit(hay, needle.str()); }

// Draws `text` with every part that matches one of `needles` lit in yellow. Matching is
// done on the Greek-folded text; the fold keeps byte lengths, so the positions carry over.
void SqText(const std::string& text, const std::vector<std::string>& needles) {
    if (text.empty()) { CellText(""); return; }
    std::string f = FoldGreek(text);
    std::vector<std::pair<size_t, size_t>> rng;
    for (auto& n0 : needles) {
        if (n0.empty()) continue;
        std::string n = FoldGreek(n0);
        if (n.empty()) continue;
        for (size_t pos = 0; (pos = f.find(n, pos)) != std::string::npos; pos += n.size()) rng.push_back({ pos, pos + n.size() });
    }
    if (rng.empty() || f.size() != text.size()) { CellText(text.c_str()); return; }
    std::sort(rng.begin(), rng.end());
    std::vector<std::pair<size_t, size_t>> merged;
    for (auto& r : rng) { if (!merged.empty() && r.first <= merged.back().second) merged.back().second = std::max(merged.back().second, r.second); else merged.push_back(r); }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float lineH = ImGui::GetTextLineHeight();
    size_t pos = 0; bool onLine = false;
    auto plain = [&](size_t a, size_t b) { if (b <= a) return; if (onLine) ImGui::SameLine(0, 0); CellText(text.substr(a, b - a).c_str()); onLine = true; };
    for (auto& m : merged) {
        plain(pos, m.first);
        if (onLine) ImGui::SameLine(0, 0);
        std::string seg = text.substr(m.first, m.second - m.first);
        ImVec2 p = ImGui::GetCursorScreenPos(), sz = ImGui::CalcTextSize(seg.c_str());
        dl->AddRectFilled(ImVec2(p.x - 1, p.y), ImVec2(p.x + sz.x + 1, p.y + lineH), IM_COL32(255, 214, 40, 235), 3.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.08f, 0.10f, 1.0f));
        CellText(seg.c_str());
        ImGui::PopStyleColor();
        onLine = true; pos = m.second;
    }
    plain(pos, text.size());
}
// truncate to the room left in the cell, then highlight
static void SqCell(const std::string& text, const std::vector<std::string>& needles) {
    SqText(TruncToWidth(text, ImGui::GetContentRegionAvail().x), needles);
}

struct SqBRow { Building b; int apts = 0, residents = 0; };
struct SqARow { Apartment a; Building b; std::string current; int moves = 0; };
// Διαχείριση: a resident (a stay), an expense, a funding or one of our fees of a managed building
struct SqMRow { int kind = 0, bid = -1, key = 0, user = -1; std::string title, line2, building, date, blob, ym; double amount = 0, owed = 0; };

static const char* kSqMKind[] = { "Ένοικος", "Έξοδο", "Χρηματοδότηση", "Αμοιβή μας", "Μηνιαία έξοδα" };
static void OpenSqMRow(const SqMRow& m) {
    if (m.kind == 0) OpenResident(m.user); else if (m.kind == 4) OpenBillWindowById(m.key, m.bid, m.ym); else OpenMgmtAction(m.bid, m.key); }
// Ημερολόγιο: every entry of every month (payments in, charges, contracts) and the reminders of the notes
struct SqDRow { DataConn::CalendarEvent e; int kind = 0; const char* what = ""; std::string blob; };
static const char* kSqDKind[] = { "Όλα", "Εισπράξεις", "Χρεώσεις", "Συμβάσεις", "Υπενθυμίσεις" };
static const std::vector<SqDRow>& SqCalendar() {
    static Cached<std::vector<SqDRow>> c;
    return c.get("", [] {
        std::vector<SqDRow> v;
        for (auto& e : g_app.conn->getCalendarEvents("1900-01-01", "2999-12-31")) {
            SqDRow r; r.e = e;
            if (e.kind == "pay_in") { r.kind = 1; r.what = "Είσπραξη"; } else if (e.kind == "charge") { r.kind = 2; r.what = "Χρέωση"; }
            else { r.kind = 3; r.what = e.kind == "installment" ? "Δόση σύμβασης" : e.kind == "contract_start" ? "Έναρξη σύμβασης" : "Λήξη σύμβασης"; }
            v.push_back(std::move(r));
        }
        for (auto& n : g_app.notes) if (!n.remind_on.empty()) {
            SqDRow r; r.kind = 4; r.what = "Υπενθύμιση"; r.e.kind = "note"; r.e.ref_id = n.id; r.e.date = n.remind_on; r.e.title = n.title.empty() ? n.content.substr(0, n.content.find('\n')) : n.title; r.e.detail = n.content; v.push_back(std::move(r)); }
        for (auto& r : v) r.blob = std::string(r.what) + " " + r.e.title + " " + r.e.detail + " " + DateGr(r.e.date) + " " + r.e.date + (r.kind == 4 ? std::string() : " " + Eur(r.e.amount));
        std::stable_sort(v.begin(), v.end(), [](const SqDRow& a, const SqDRow& b) { return a.e.date > b.e.date; });
        return v; });
}
struct SqResults {
    std::vector<const SqDRow*> calendar;        // Ημερολόγιο
    std::vector<const User*> users;
    std::vector<SqBRow> buildings;
    std::vector<const SqMRow*> mgmt;            // Διαχείριση
    std::vector<SqARow> apartments;
    std::vector<const Service*> services;
    std::vector<const DataConn::MasterServiceSummary*> packages;
    std::vector<Payment> payments;           // the rows to list (only fetched for the open category, capped)
    long long payCount = 0;                  // all matches, for the chip / header
    double payDue = 0.0, payPaid = 0.0;
    std::vector<Receipt> receipts;           // only fetched for the open category (capped)
    long long rcCount = 0; double rcTotal = 0.0;
    std::vector<Partner> partners;           // business partners (Συνεργάτες)
    std::vector<Offer> offers;               // offers (Προσφορές)
    std::vector<Note> notes;                 // notes (Σημειώσεις)
    std::vector<DataConn::Contract> contracts;          // Συμβάσεις
    std::vector<DataConn::StoreItem> store;             // Αποθήκη
    std::vector<DataConn::BuildingPartner> bpartners;   // the managed buildings' own partners
    int Count(int cat) const {
        switch (cat) { case 1: return (int)users.size(); case 2: return (int)mgmt.size(); case 3: return (int)apartments.size();
                       case 4: return (int)services.size(); case 5: return (int)packages.size(); case 6: return (int)payCount;
                       case 7: return kReceipts ? (int)rcCount : 0; case 8: return (int)partners.size(); case 9: return (int)offers.size(); case 10: return (int)notes.size();
                       case 11: return (int)contracts.size(); case 12: return (int)store.size(); case 13: return (int)bpartners.size(); case 14: return (int)calendar.size(); default: return 0; }
    }
    int Total() const { int t = 0; for (int c = 1; c < kSqN; c++) t += Count(c); return t; }
};

struct SqContext {
    std::map<int, const User*> userById;
    std::map<int, const Service*> svcById;
    std::vector<DataConn::MasterServiceSummary> summaries;
    std::map<int, std::string> pkgsOfService;
    std::vector<Building> buildings;
    std::map<int, std::vector<Apartment>> aptsOf;            // building -> apartments
    std::map<int, std::string> pastResidents;                // apartment -> names of everyone who ever lived there
    std::map<int, int> aptMoves;                             // apartment -> movements
    std::map<int, std::string> currentResidents;             // apartment -> who lives there now (residents)
    std::vector<SqMRow> mgmt;                                // every resident, expense, funding and fee of the managed buildings
};

// Fills ONE category of `out`. `form` = also apply that category's filter form.
static void SqCompute(int cat, bool form, const std::string& quick, SqResults& out, const SqContext& cx) {
    switch (cat) {
    case 14:    // the calendar: who, what for, the kind, the day, the amount
        if (quick.empty() && g_sqCat != 14) break;
        for (auto& r : SqCalendar()) {
            if (!SqHit(r.blob, quick)) continue;
            if (form && (!SqHit(r.blob, sq_d_text) || (sq_d_kind && r.kind != sq_d_kind) || (!sq_d_from.empty() && r.e.date < sq_d_from) || (!sq_d_to.empty() && r.e.date > sq_d_to))) continue;
            out.calendar.push_back(&r);
        }
        break;
    case 13:    // the managed buildings' own partners (ΔΕΗ, the cleaner...): name, trade, details, building
        for (auto& b : g_app.conn->getBuildingPartners(-1, false)) {
            const std::string blob = b.name + " " + b.trade + " " + b.phone + " " + b.email + " " + b.afm + " " + b.iban + " " + b.address + " " + b.notes + " " + b.building + " " + ExtraText(b.extra_json);
            if (quick.empty() ? g_sqCat != 13 : !SqHit(blob, quick)) continue;
            if (form && (!SqHit(b.name + " " + b.trade, sq_bp_name) || !SqHit(b.building, sq_bp_building) || (sq_bp_owed && ToCents(b.owed) <= 0))) continue;
            out.bpartners.push_back(b);
        }
        break;
    case 12:    // the store: name, code, notes, suppliers (in SQL)
        if (!quick.empty() || g_sqCat == 12)
            for (auto& it : g_app.conn->pageStoreItems(quick, 0, 2000, form && sq_st_low)) {
                if (form && (!SqHit(it.name + " " + it.code, sq_st_name) || !SqHit(it.partners, sq_st_partner))) continue;
                out.store.push_back(it);
            }
        break;
    case 11:    // contracts: client, label, notes (in SQL); the form: state, still owed
        if (!quick.empty() || g_sqCat == 11)
            for (auto& c : g_app.conn->pageContracts(0, form ? sq_c_state : 0, quick, {}, 0, 2000)) {
                if (form && (!SqHit(c.user_name, sq_c_client) || !SqHit(c.label, sq_c_label) || (sq_c_owed && ToCents(c.owedNow) <= 0))) continue;
                out.contracts.push_back(c);
            }
        break;
    case 10:    // notes: title and text
        for (auto& n : g_app.notes) {
            if (quick.empty() ? g_sqCat != 10 : !SqHit(n.title + " " + n.content + (n.remind_on.empty() ? "" : " υπενθύμιση " + DateGr(n.remind_on)), quick)) continue;
            if (form && (!SqHit(n.title, sq_n_title) || !SqHit(n.content, sq_n_text))) continue;
            out.notes.push_back(n);
        }
        break;
    case 9:     // offers: name, note, who and what they are for
        for (auto& o : g_app.conn->getOffers()) {
            const std::string who = o.user_id > 0 ? g_app.userName(o.user_id) : std::string();
            std::string blob = o.name + " " + o.note + " " + who + " " + o.target_type + " " + o.valid_from + " " + o.valid_to;
            if (!(quick.empty() ? g_sqCat == 9 : SqHit(blob, quick))) continue;
            if (form && (!SqHit(o.name + " " + o.note, sq_o_name) || !SqHit(who, sq_o_client))) continue;
            out.offers.push_back(o);
        }
        break;
    case 8:     // business partners: name / trade / phone / email / notes
        if (!quick.empty() || g_sqCat == 8)
            for (auto& pr : g_app.conn->pagePartners(quick, false, {}, 0, 2000)) {
                if (form && (!SqHit(pr.name, sq_r_name) || !SqHit(pr.trade, sq_r_trade))) continue;
                out.partners.push_back(pr);
            }
        break;
    case 7: {   // receipts: number / handwritten / bank reference / RF / client name
        if (!kReceipts) break;                                              // BM_RECEIPTS off: not searched
        DataConn::ReceiptQuery q; q.text = quick;
        out.rcCount = g_app.conn->countReceipts(q, &out.rcTotal);
        if (form) out.receipts = g_app.conn->searchReceipts(q, 0, 500);
        else if (g_sqCat == 0 && !quick.empty()) out.receipts = g_app.conn->searchReceipts(q, 0, 200);
        break;
    }
    case 1: {
        std::set<int> bought; const bool useBought = form && !sq_u_service.str().empty();
        if (useBought) {
            DataConn::PaymentFilter f; f.serviceText = sq_u_service.str();
            for (auto& g : g_app.conn->paymentTotalsBy(DataConn::PayGroup::User, f)) bought.insert(std::atoi(g.key.c_str()));
        }
        for (auto& u : g_app.users) {
            std::string blob = u.full_name + " " + u.phone + " " + u.special_code + " " + u.address + " " + u.area + " " + u.postal_code + " " + u.apartment +
                               " " + u.email + " " + u.afm + " " + KindLabel(u.kind) + " " + std::to_string(u.id) + " " + u.code + " " + u.manager_name + " " + ExtraText(u.extra_json);
            if (u.resident) continue;                      // residents are found in Διαχείριση, not among the clients
            if (!SqHit(blob, quick)) continue;
            if (form) {
                if (!SqHit(u.full_name, sq_u_name) || !SqHit(u.phone, sq_u_phone) || !SqHit(u.special_code + " " + u.code, sq_u_code) ||
                    !SqHit(u.address, sq_u_addr) || !SqHit(u.area, sq_u_area) || !SqHit(u.postal_code, sq_u_postal) ||
                    !SqHit(u.apartment, sq_u_apt)) continue;
                if (sq_u_hasApt == 1 && u.apartment_id < 0) continue;
                if (sq_u_hasApt == 2 && u.apartment_id >= 0) continue;
                if (useBought && !bought.count(u.id)) continue;
            }
            out.users.push_back(&u);
        }
        break; }
    case 2:     // Διαχείριση: residents, expenses, fundings, our fees; the form narrows to one building
        for (auto& m : cx.mgmt) {
            if (quick.empty() ? g_sqCat != 2 : !SqHit(m.blob, quick)) continue;
            if (form && (!SqHit(m.building, sq_b_addr) || (sq_m_kind > 0 && m.kind != sq_m_kind - 1))) continue;
            out.mgmt.push_back(&m);
        }
        break;
    case 3:
        for (auto& b : cx.buildings) {
            auto it = cx.aptsOf.find(b.id); if (it == cx.aptsOf.end()) continue;
            for (auto& a : it->second) {
                SqARow r; r.a = a; r.b = b;
                for (auto& u : g_app.users) if (u.apartment_id == a.id && !u.resident) r.current += (r.current.empty() ? "" : ", ") + u.full_name;
                if (auto cr = cx.currentResidents.find(a.id); cr != cx.currentResidents.end()) r.current += (r.current.empty() ? "" : ", ") + cr->second;
                auto pr = cx.pastResidents.find(a.id);
                std::string blob = b.address + " " + b.area + " " + b.afm + " " + a.label + " " + r.current + " " + (pr != cx.pastResidents.end() ? pr->second : "") + " " + ExtraText(a.extra_json);
            if (!SqHit(blob, quick)) continue;
                if (form) {
                    if (!SqHit(b.address, sq_a_building) || !SqHit(a.label, sq_a_label) || !SqHit(ExtraText(a.extra_json), sq_a_extra) ||
                        !SqHit(r.current + " " + (pr != cx.pastResidents.end() ? pr->second : ""), sq_a_resident)) continue;
                    if (sq_a_vacant == 1 && r.current.empty()) continue;
                    if (sq_a_vacant == 2 && !r.current.empty()) continue;
                }
                auto mv = cx.aptMoves.find(a.id); r.moves = mv != cx.aptMoves.end() ? mv->second : 0;
                out.apartments.push_back(std::move(r));
            }
        }
        break;
    case 4:
        for (auto& s : g_app.services) {
            auto pit = cx.pkgsOfService.find(s.id);
            std::string pk = pit != cx.pkgsOfService.end() ? pit->second : "";
            if (!SqHit(s.label + " " + s.code + " " + s.extra_notes + " " + pk + " " + std::to_string(s.id), quick)) continue;
            if (form) {
                if (!SqHit(s.label, sq_s_label) || !SqHit(s.extra_notes, sq_s_notes) || !SqHit(pk, sq_s_pkg)) continue;
                if (sq_s_min > 0.0 && s.suggested_price < sq_s_min) continue;
                if (sq_s_max > 0.0 && s.suggested_price > sq_s_max) continue;
            }
            out.services.push_back(&s);
        }
        break;
    case 5:
        for (auto& ms : cx.summaries) {
            std::string comps;
            for (auto& c : ms.components) comps += c.label + " " + c.code + ", ";
            if (!SqHit(ms.masterService.label + " " + ms.masterService.code + " " + ms.masterService.special_code + " " + comps, quick)) continue;
            if (form && (!SqHit(ms.masterService.label, sq_k_name) || !SqHit(comps, sq_k_service))) continue;
            out.packages.push_back(&ms);
        }
        break;
    case 6: {
        // In SQL, with the same accent/case-insensitive matching (fold()) as the rest of the search screen.
        DataConn::PaymentFilter f; f.text = quick;
        if (form) {
            f.clientText = sq_p_client.str(); f.serviceText = sq_p_service.str();
            f.notesText = sq_p_notes.str();   f.buildingText = sq_p_building.str();
            f.fromDate = sq_p_from; f.toDate = sq_p_to;
            if (sq_p_dir == 1) f.direction = "in";
            if (sq_p_dir == 2) f.direction = "out";
            if (sq_p_status == 1) f.owed = 1;          // settled
            if (sq_p_status == 2) f.status = 2;        // future
            if (sq_p_status == 3) f.owed = 2;          // still owed
            f.minDue = sq_p_min; f.maxDue = sq_p_max;
        }
        auto t = g_app.conn->paymentTotals(f);
        out.payCount = t.count; out.payDue = t.dueAll; out.payPaid = t.paidAll;
        if (form) out.payments = g_app.conn->findPayments(f, DataConn::PayOrder::DateAsc, 0, 5000);   // oldest first, as before
        else if (g_sqCat == 0 && !quick.empty()) out.payments = g_app.conn->findPayments(f, DataConn::PayOrder::DateDesc, 0, 200);
        break; }
    default: break;
    }
}

// The text the user typed for this category (quick box + its filter fields) -> what to light up.
static std::vector<std::string> SqNeedles(int cat, const std::string& quick) {
    std::vector<std::string> v;
    { std::string w; for (char ch : quick + " ") { if (ch == ' ' || ch == '\t') { if (!w.empty()) v.push_back(w); w.clear(); } else w += ch; } }   // each word lights where it matches
    auto add = [&](const TextBuf& b) { if (!b.str().empty()) v.push_back(b.str()); };
    if (cat == 1) { add(sq_u_name); add(sq_u_phone); add(sq_u_code); add(sq_u_addr); add(sq_u_area); add(sq_u_postal); add(sq_u_apt); }
    if (cat == 2) { add(sq_b_addr); add(sq_b_area); add(sq_b_postal); add(sq_b_afm); }
    if (cat == 3) { add(sq_a_building); add(sq_a_label); add(sq_a_resident); add(sq_a_extra); }
    if (cat == 4) { add(sq_s_label); add(sq_s_notes); add(sq_s_pkg); }
    if (cat == 5) { add(sq_k_name); add(sq_k_service); }
    if (cat == 6) { add(sq_p_client); add(sq_p_service); add(sq_p_notes); add(sq_p_building); }
    if (cat == 8) { add(sq_r_name); add(sq_r_trade); }
    if (cat == 9) { add(sq_o_name); add(sq_o_client); }
    if (cat == 10) { add(sq_n_title); add(sq_n_text); }
    if (cat == 11) { add(sq_c_client); add(sq_c_label); }
    if (cat == 12) { add(sq_st_name); add(sq_st_partner); }
    if (cat == 13) { add(sq_bp_name); add(sq_bp_building); }
    if (cat == 14) add(sq_d_text);
    return v;
}

// Section title with a coloured accent bar and the result count.
static void SqSection(const char* title, int count, ImVec4 accent) {
    ImGui::Spacing();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 2), ImVec2(p.x + 4, p.y + ImGui::GetTextLineHeight() + 2),
                                              ImGui::ColorConvertFloat4ToU32(accent), 2.0f);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12);
    ImGui::TextColored(ImVec4(0.92f, 0.95f, 1.0f, 1.0f), "%s", title);
    ImGui::SameLine();
    ImGui::TextDisabled("%d αποτελέσματα", count);
    ImGui::Spacing();
}
// A pill-shaped toggle button; returns true on click.
static bool SqChip(const char* label, bool active) {
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 16.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14, 6));
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.55f, 0.75f, 1.0f));
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.18f, 0.24f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.30f, 0.40f, 1.0f));
    }
    bool c = ImGui::Button((std::string(label) + "###chip").c_str());      // a fixed id: the count in the label changes as results come in
    ImGui::PopStyleColor(active ? 1 : 2);
    ImGui::PopStyleVar(2);
    return c;
}
static float SqChipWidth(const char* label) { return ImGui::CalcTextSize(label).x + 28.0f; }

// First cell of a result row: a link-coloured, highlighted text that is also the click target.
static bool SqLinkCell(const std::string& text, const std::vector<std::string>& needles) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::Selectable("##lc", false, 0, ImVec2(0, 0));
    ImVec2 endPos = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(p);
    ImGui::PushStyleColor(ImGuiCol_Text, kColLink);
    SqText(TruncToWidth(text, ImGui::GetContentRegionAvail().x), needles);
    ImGui::PopStyleColor();
    ImGui::SetCursorScreenPos(endPos);
    return clicked;
}

// One result "card" row in a column: two lines over a clickable area. Returns true on click.
static bool SqRow(const std::string& l1, const std::string& l2, const std::vector<std::string>& hl, float width, bool l1Link) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::Selectable("##row", false, 0, ImVec2(0, 46));
    ImVec2 endPos = ImGui::GetCursorScreenPos();
    const float lh = ImGui::GetTextLineHeight();
    ImGui::SetCursorScreenPos(ImVec2(p.x + 8, p.y + 3));
    if (l1Link) ImGui::PushStyleColor(ImGuiCol_Text, kColLink);
    SqText(TruncToWidth(l1, width - 20), hl);
    if (l1Link) ImGui::PopStyleColor();
    ImGui::SetCursorScreenPos(ImVec2(p.x + 8, p.y + 5 + lh));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.62f, 0.67f, 0.76f, 1.0f));
    SqText(TruncToWidth(l2, width - 20), hl);
    ImGui::PopStyleColor();
    ImGui::SetCursorScreenPos(endPos);
    return clicked;
}

void DrawSearchScreen() {
    ImGuiIO& io = ImGui::GetIO();
    const float availW = ImGui::GetContentRegionAvail().x, availH = ImGui::GetContentRegionAvail().y;
    const float sp = ImGui::GetStyle().ItemSpacing.x;

    // ---- data used by every category (cached: was rebuilt every frame with a query per apartment) ----
    static Cached<SqContext> cxCache;
    const SqContext& cx = cxCache.get("", [] {
    SqContext cx;
    for (auto& u : g_app.users) cx.userById[u.id] = &u;
    for (auto& s : g_app.services) cx.svcById[s.id] = &s;
    for (auto& ms : g_app.conn->getMasterServices()) {      // packages and their services (no client rosters: unused here)
        DataConn::MasterServiceSummary sm; sm.masterService = ms; sm.components = g_app.conn->getMasterServiceComponents(ms.id);
        cx.summaries.push_back(std::move(sm));
    }
    for (auto& ms : cx.summaries)
        for (auto& c : ms.components) cx.pkgsOfService[c.id] += (cx.pkgsOfService[c.id].empty() ? "" : ", ") + ms.masterService.label;
    cx.buildings = g_app.conn->getBuildings();
    for (auto& b : cx.buildings) {
        cx.aptsOf[b.id] = g_app.conn->getApartmentsForBuilding(b.id);
        for (auto& a : cx.aptsOf[b.id]) {
            std::set<int> seen;
            for (auto& r : g_app.conn->getResidencies(a.id)) if (seen.insert(r.user_id).second) cx.pastResidents[a.id] += (cx.pastResidents[a.id].empty() ? "" : ", ") + g_app.userName(r.user_id);
        }
    }
    {   // the managed buildings: residents (every stay), expenses, fundings, our fees
        std::map<int, std::string> addr; for (auto& b : cx.buildings) addr[b.id] = b.address;
        for (int bid : g_app.conn->getManagedBuildings()) {
            const std::string ba = addr[bid];
            for (auto& x : g_app.conn->getResidents(bid, true)) {
                SqMRow m; m.kind = 0; m.bid = bid; m.user = x.user_id; m.building = ba; m.date = x.start_date;
                m.title = x.full_name;
                m.line2 = ba + " — " + x.apartment + "  ·  " + (x.active() ? "από " + DateGr(x.start_date) : "έφυγε " + DateGr(x.end_date)) +
                          (x.phone.empty() ? "" : "  ·  " + x.phone);
                m.blob = x.full_name + " " + x.phone + " " + x.email + " " + x.apartment + " " + ba + " " + x.note;
                if (auto it = cx.userById.find(x.user_id); it != cx.userById.end()) m.blob += " " + it->second->afm + " " + it->second->code + " " + ExtraText(it->second->extra_json);    // his «Επιπλέον» too
                for (auto& a : cx.aptsOf[bid]) if (a.id == x.apartment_id && !a.extra_json.empty()) m.blob += " " + ExtraText(a.extra_json);            // and his apartment's
                cx.mgmt.push_back(m);
                if (x.active()) cx.currentResidents[x.apartment_id] += (cx.currentResidents[x.apartment_id].empty() ? "" : ", ") + x.full_name;
                else cx.pastResidents[x.apartment_id] += (cx.pastResidents[x.apartment_id].empty() ? "" : ", ") + x.full_name;
            }
            std::set<int> opsWithMove;
            for (auto& mv : g_app.conn->pageFundMoves(bid, 0, 1000000, true)) {
                if (mv.joint_op_id > 0) { opsWithMove.insert(mv.joint_op_id); }
                SqMRow m; m.kind = 1; m.bid = bid; m.building = ba; m.date = mv.date; m.amount = mv.amount;
                m.key = mv.joint_op_id > 0 ? -mv.joint_op_id : mv.id;
                m.title = mv.description; m.line2 = ba + "  ·  " + DateGr(mv.date) + "  ·  κόστος " + Eur(mv.amount);
                m.blob = mv.description + " " + mv.note + " " + ba + " " + mv.date + " " + Eur(mv.amount);
                cx.mgmt.push_back(m);
            }
            for (auto& b : g_app.conn->getMonthlyBills(bid, "")) {
                SqMRow m; m.kind = 4; m.bid = bid; m.building = ba; m.date = b.created_at.substr(0, 10); m.key = b.id; m.ym = b.ym;
                m.amount = b.total; m.owed = b.owed;
                std::string why; for (auto& r : g_app.conn->getBillReasons(b.id)) why += (why.empty() ? "" : ", ") + r.reason + (r.partner.empty() ? "" : " (" + r.partner + ")");
                m.title = "Έξοδα " + ShowDate(b.ym) + (b.whole ? " · όλη η πολυκατοικία" : "");
                m.line2 = ba + "  ·  " + Eur(b.total) + (b.status == "resolved" ? "  ·  πληρώθηκε" : "  ·  ενεργό") + (why.empty() ? "" : "  ·  " + why);
                m.blob = m.title + " " + b.ym + " " + ShowDate(b.ym) + " " + why + " " + b.note + " " + ba + " " + Eur(b.total);
                cx.mgmt.push_back(m);
            }
            for (auto& o : g_app.conn->getJointOps(bid, 0, 1000000)) {
                bool fee = o.kind == "fee", funding = o.kind == "contribution";
                if (!fee && !funding) continue;                  // expenses come with their fund move above
                SqMRow m; m.kind = fee ? 3 : 2; m.bid = bid; m.building = ba; m.date = o.op_date; m.key = -o.id;
                m.amount = o.total; m.owed = std::max(0.0, MoneySub(o.total, std::min(o.paid, o.total)));
                m.title = o.label; m.line2 = ba + "  ·  " + DateGr(o.op_date) + "  ·  " + Eur(o.total) + (m.owed > 0.005 ? "  ·  οφείλονται " + Eur(m.owed) : "  ·  εξοφλημένη");
                m.blob = o.label + " " + o.note + " " + ba + " " + o.op_date + " " + Eur(o.total);
                cx.mgmt.push_back(m);
            }
        }
    }
    {
        DataConn::PaymentFilter f; f.status = 1;
        for (auto& g : g_app.conn->paymentTotalsBy(DataConn::PayGroup::Apartment, f))
            if (int apt = std::atoi(g.key.c_str()); apt > 0) cx.aptMoves[apt] = (int)g.t.count;
    }
    return cx;
    });
    const int nApts = [&] { int n = 0; for (auto& kv : cx.aptsOf) n += (int)kv.second.size(); return n; }();

    // ---- landing <-> results animation -------------------------------------------
    const bool landing = (g_sqCat == 0 && sq_all.str().empty());
    g_sqAnim += ((landing ? 0.0f : 1.0f) - g_sqAnim) * std::min(1.0f, io.DeltaTime * 9.0f);
    if (std::fabs((landing ? 0.0f : 1.0f) - g_sqAnim) < 0.003f) g_sqAnim = landing ? 0.0f : 1.0f;
    const float k = g_sqAnim;                              // 0 landing .. 1 results
    const bool firstFrame = (ImGui::GetFrameCount() - g_sqLastFrame) > 2;
    g_sqLastFrame = ImGui::GetFrameCount();

    // ---- title (fades out while the bar moves up) --------------------------------
    ImGui::Dummy(ImVec2(0, 6.0f + (1.0f - k) * std::max(0.0f, availH * 0.20f - 40.0f)));
    if (k < 0.97f) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f - k);
        const char* title = "Αναζήτηση";
        ImGui::SetWindowFontScale(2.0f);
        float tw = ImGui::CalcTextSize(title).x;
        ImGui::SetCursorPosX((availW - tw) * 0.5f);
        ImGui::TextColored(ImVec4(0.90f, 0.94f, 1.0f, 1.0f), "%s", title);
        ImGui::SetWindowFontScale(1.0f);
        const char* sub = kReceipts ? "Πελάτες, διαχείριση, διαμερίσματα, υπηρεσίες, πακέτα, πληρωμές, αποδείξεις, συμβάσεις, αποθήκη και συνεργάτες — σε ένα σημείο"
                                    : "Πελάτες, διαχείριση, διαμερίσματα, υπηρεσίες, πακέτα, πληρωμές, συμβάσεις, αποθήκη και συνεργάτες — σε ένα σημείο";
        ImGui::SetCursorPosX((availW - ImGui::CalcTextSize(sub).x) * 0.5f);
        ImGui::TextDisabled("%s", sub);
        ImGui::PopStyleVar();
        ImGui::Dummy(ImVec2(0, (1.0f - k) * 14.0f));
    }

    // ---- the big bar -------------------------------------------------------------
    const float barW = std::min(availW - 80.0f, 520.0f + (1.0f - k) * 260.0f);
    const float scale = 1.0f + 0.30f * (1.0f - k);
    ImGui::SetCursorPosX((availW - barW) * 0.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 18.0f + 10.0f * (1.0f - k));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(22.0f, 9.0f + 6.0f * (1.0f - k)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.30f, 0.62f, 0.85f, 0.55f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.13f, 0.15f, 0.20f, 1.0f));
    ImGui::SetWindowFontScale(scale);
    if (firstFrame) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(barW);
    UiInputTextWithHint("##sqall", "Αναζητήστε πελάτη, πολυκατοικία, διαμέρισμα, υπηρεσία, πληρωμή...", sq_all.data, sizeof(sq_all.data));
    const bool commit = ImGui::IsItemDeactivatedAfterEdit();
    if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { ResetSearchForm(); g_sqCat = 0; }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    ImGui::SameLine(0, 6);
    if (!sq_all.str().empty() || g_sqCat != 0) {
        if (ImGui::Button("×", ImVec2(24 * scale, 0))) ResetSearchForm(), g_sqCat = 0;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Καθαρισμός αναζήτησης");
    }
    const std::string quick = sq_all.str();
    if (commit && !quick.empty()) {
        g_sqRecent.erase(std::remove(g_sqRecent.begin(), g_sqRecent.end(), quick), g_sqRecent.end());
        g_sqRecent.insert(g_sqRecent.begin(), quick);
        if (g_sqRecent.size() > 6) g_sqRecent.resize(6);
    }

    // ---- results for every category (counts on the chips) -------------------------
    // recomputed only when the text, a form field, the category or the data changes (was: every frame)
    auto computeResults = [&] {
        static Cached<SqResults> resCache;
        std::string key = quick + '\x1f' + std::to_string(g_sqCat);
        for (TextBuf* b : { &sq_u_name, &sq_u_phone, &sq_u_code, &sq_u_addr, &sq_u_area, &sq_u_postal, &sq_u_apt, &sq_u_service,
                            &sq_b_addr, &sq_b_area, &sq_b_postal, &sq_b_afm, &sq_a_building, &sq_a_label, &sq_a_resident,
                            &sq_s_label, &sq_s_notes, &sq_s_pkg, &sq_k_name, &sq_k_service,
                            &sq_p_client, &sq_p_service, &sq_p_notes, &sq_p_building, &sq_r_name, &sq_r_trade, &sq_o_name, &sq_o_client,
                            &sq_n_title, &sq_n_text, &sq_c_client, &sq_c_label, &sq_st_name, &sq_st_partner, &sq_bp_name, &sq_bp_building, &sq_d_text, &sq_a_extra }) key += '\x1f' + b->str();
        char nums[220];
        std::snprintf(nums, sizeof(nums), "|%d|%d|%d|%d|%.2f|%.2f|%.2f|%.2f|%d|%d|%d|%d|%d|", sq_u_hasApt, sq_a_vacant, sq_p_dir, sq_p_status, sq_s_min, sq_s_max, sq_p_min, sq_p_max,
                      sq_m_kind, sq_c_state, (int)sq_c_owed, (int)sq_st_low, (int)sq_bp_owed);
        key += nums + sq_p_from + "|" + sq_p_to + "|" + std::to_string(sq_d_kind) + sq_d_from + "|" + sq_d_to;
        // Debounce: while the text/form is still changing (typing), keep showing the previous results; search
        // once input has been still for 250 ms. On a large database one search can take a second.
        // Only typing is debounced; a category switch or a quick-search click is answered at once (the old
        // results would belong to another category).
        static std::string pendingKey; static double changedAt = 0.0; static int lastCat = -1;
        if (key != pendingKey) { pendingKey = key; changedAt = ImGui::GetTime(); }
        bool sameCat = lastCat == g_sqCat; lastCat = g_sqCat;
        if (sameCat && resCache.ver >= 0 && key != resCache.key && ImGui::GetTime() - changedAt < 0.25) return resCache.val;
        return resCache.get(key, [&] {
            SqResults r;
            for (int c = 1; c < kSqN; c++) SqCompute(c, c == g_sqCat, quick, r, cx);
            return r;
        });
    };
    SqResults res = computeResults();

    // ---- category chips (centred) ------------------------------------------------
    {
        std::vector<std::string> labels;
        float total = 0.0f;
        for (int i = 0; i < IM_ARRAYSIZE(kSqCats); i++) {
            std::string l = kSqCats[i];
            if (i > 0 && (!quick.empty() || g_sqCat == i)) l += "  " + std::to_string(res.Count(i));
            labels.push_back(l);
            if (!kReceipts && i == 7) continue;                             // BM_RECEIPTS off
            total += SqChipWidth(l.c_str()) + (i ? sp : 0.0f);
        }
        ImGui::Dummy(ImVec2(0, 4));
        if (!kReceipts && g_sqCat == 7) g_sqCat = 0;
        // as many chips per line as fit, each line centred (a narrow window gets two lines, not chips cut off)
        (void)total;
        std::vector<std::vector<int>> lines(1); float lineW = 0.0f;
        for (int i = 0; i < IM_ARRAYSIZE(kSqCats); i++) {
            if (!kReceipts && i == 7) continue;                             // BM_RECEIPTS off
            if (i > 0 && !quick.empty() && g_sqCat != i && res.Count(i) == 0) continue;     // nothing found there: the chip steps aside
            const float w = SqChipWidth(labels[i].c_str());
            if (!lines.back().empty() && lineW + sp + w > availW - 8.0f) { lines.emplace_back(); lineW = 0.0f; }
            lineW += (lines.back().empty() ? 0.0f : sp) + w; lines.back().push_back(i);
        }
        for (auto& ln : lines) {
            float w = 0.0f; for (size_t k = 0; k < ln.size(); k++) w += SqChipWidth(labels[ln[k]].c_str()) + (k ? sp : 0.0f);
            ImGui::SetCursorPosX(std::max(0.0f, (availW - w) * 0.5f));
            for (size_t k = 0; k < ln.size(); k++) {
                const int i = ln[k];
                if (k) ImGui::SameLine();
                ImGui::PushID(1000 + i);           // apart from the quick-search chips (0..5) and the recent ones (100..): the chips share one fixed id
                if (SqChip(labels[i].c_str(), g_sqCat == i)) g_sqCat = i;
                ImGui::PopID();
            }
        }
    }

    // ---------------------------------------------------------------- landing extras
    if (landing && k < 0.15f) {
        ImGui::Dummy(ImVec2(0, 22));
        auto centeredText = [&](const char* t, ImVec4 col) {
            ImGui::SetCursorPosX((availW - ImGui::CalcTextSize(t).x) * 0.5f); ImGui::TextColored(col, "%s", t);
        };
        centeredText("Γρήγορες αναζητήσεις", ImVec4(0.62f, 0.68f, 0.78f, 1.0f));
        struct Quick { const char* label; int cat; };
        const Quick qs[] = { {"Ανεξόφλητες πληρωμές", 6}, {"Μελλοντικές πληρωμές", 6}, {"Πληρωμές εκ μέρους πελάτη", 6},
                             {"Πελάτες χωρίς διαμέρισμα", 1}, {"Κενά διαμερίσματα", 3}, {"Υπηρεσίες άνω των 50 €", 4} };
        for (int row = 0; row < 2; row++) {
            float w = 0; for (int j = 0; j < 3; j++) w += SqChipWidth(qs[row * 3 + j].label) + (j ? sp : 0);
            ImGui::SetCursorPosX(std::max(0.0f, (availW - w) * 0.5f));
            for (int j = 0; j < 3; j++) {
                const Quick& q = qs[row * 3 + j];
                if (j) ImGui::SameLine();
                ImGui::PushID(row * 3 + j);
                if (SqChip(q.label, false)) {
                    ResetSearchForm(); g_sqCat = q.cat;
                    int idx = row * 3 + j;
                    if (idx == 0) sq_p_status = 3;
                    if (idx == 1) sq_p_status = 2;
                    if (idx == 2) sq_p_dir = 2;
                    if (idx == 3) sq_u_hasApt = 2;
                    if (idx == 4) sq_a_vacant = 2;
                    if (idx == 5) sq_s_min = 50.0;
                }
                ImGui::PopID();
            }
        }
        if (!g_sqRecent.empty()) {
            ImGui::Dummy(ImVec2(0, 16));
            centeredText("Πρόσφατες αναζητήσεις", ImVec4(0.62f, 0.68f, 0.78f, 1.0f));
            float w = 0; for (size_t i = 0; i < g_sqRecent.size(); i++) w += SqChipWidth(g_sqRecent[i].c_str()) + (i ? sp : 0);
            ImGui::SetCursorPosX(std::max(0.0f, (availW - w) * 0.5f));
            for (size_t i = 0; i < g_sqRecent.size(); i++) {
                if (i) ImGui::SameLine();
                ImGui::PushID((int)i + 100);
                if (SqChip(g_sqRecent[i].c_str(), false)) sq_all.set(g_sqRecent[i]);
                ImGui::PopID();
            }
        }
        ImGui::Dummy(ImVec2(0, 22));
        char stats[200];
        std::snprintf(stats, sizeof(stats), "%d πελάτες  ·  %d πολυκατοικίες  ·  %d διαμερίσματα  ·  %d υπηρεσίες  ·  %d πακέτα  ·  %d πληρωμές",
                      (int)g_app.users.size(), (int)cx.buildings.size(), nApts, (int)g_app.services.size(), (int)cx.summaries.size(), (int)[] {
                          static Cached<long long> n; return n.get("", [] { return g_app.conn->countPaymentsWhere({}); }); }());
        centeredText(stats, ImVec4(0.45f, 0.50f, 0.58f, 1.0f));
        return;
    }
    if (landing) return;                       // still gliding up: nothing else yet

    ImGui::Separator();

    // ---------------------------------------------------------------- filter form
    if (g_sqCat != 0) {
        ImGui::BeginChild("sqform", ImVec2(0, 0), ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY);
        ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1.0f), "Φίλτρα — %s", kSqCats[g_sqCat]);
        ImGui::SameLine();
        if (ImGui::SmallButton("Καθαρισμός φίλτρων")) { std::string keep = sq_all.str(); ResetSearchForm(); sq_all.set(keep); }
        auto field = [](const char* hint, TextBuf& b, float w) {
            ImGui::SetNextItemWidth(w);
            UiInputTextWithHint((std::string("##sq") + hint).c_str(), hint, b.data, sizeof(b.data));
        };
        auto money = [](const char* hint, double& v, float w) {
            ImGui::SetNextItemWidth(w);
            InputMoney((std::string("##sqm") + hint).c_str(), &v);
            ImGui::SameLine(); ImGui::TextDisabled("%s", hint);
        };
        switch (g_sqCat) {
        case 1:
            field("Ονοματεπώνυμο", sq_u_name, 190); ImGui::SameLine(); field("Τηλέφωνο", sq_u_phone, 130); ImGui::SameLine();
            field("Ειδικός κωδικός", sq_u_code, 130); ImGui::SameLine(); field("Υπηρεσία που έχει αγοράσει", sq_u_service, 210);
            field("Διεύθυνση", sq_u_addr, 190); ImGui::SameLine(); field("Περιοχή", sq_u_area, 130); ImGui::SameLine();
            field("Τ.Κ.", sq_u_postal, 80); ImGui::SameLine(); field("Διαμέρισμα", sq_u_apt, 110); ImGui::SameLine();
            ImGui::SetNextItemWidth(150);
            { const char* names[] = { "Κατοικία: όλοι", "Με διαμέρισμα", "Χωρίς διαμέρισμα" }; ImGui::Combo("##sqhasapt", &sq_u_hasApt, names, 3); }
            break;
        case 2:
            field("Πολυκατοικία", sq_b_addr, 240); ImGui::SameLine();
            ImGui::SetNextItemWidth(190);
            { const char* k[] = { "Είδος: όλα", "Ένοικοι", "Έξοδα", "Χρηματοδοτήσεις", "Αμοιβές μας", "Μηνιαία έξοδα" }; ImGui::Combo("##sqmkind", &sq_m_kind, k, 6); }
            ImGui::SameLine(); ImGui::TextDisabled("ένοικοι, έξοδα, μηνιαία έξοδα, χρηματοδοτήσεις και αμοιβές των πολυκατοικιών σε διαχείριση");
            break;
        case 8:
            field("Όνομα", sq_r_name, 220); ImGui::SameLine(); field("Ειδικότητα", sq_r_trade, 200);
            break;
        case 9:
            field("Όνομα / σημείωση", sq_o_name, 220); ImGui::SameLine(); field("Πελάτης", sq_o_client, 200);
            break;
        case 10:
            field("Τίτλος", sq_n_title, 220); ImGui::SameLine(); field("Κείμενο", sq_n_text, 260);
            break;
        case 11:
            field("Πελάτης", sq_c_client, 200); ImGui::SameLine(); field("Σύμβαση", sq_c_label, 200); ImGui::SameLine();
            ImGui::SetNextItemWidth(150);
            { const char* k[] = { "Κατάσταση: όλες", "Ανοιχτές", "Ολοκληρωμένες" }; ImGui::Combo("##sqcstate", &sq_c_state, k, 3); }
            ImGui::SameLine(); ImGui::Checkbox("Μόνο με οφειλή##sqcowed", &sq_c_owed);
            break;
        case 12:
            field("Προϊόν / κωδικός", sq_st_name, 200); ImGui::SameLine(); field("Προμηθευτής", sq_st_partner, 200); ImGui::SameLine();
            ImGui::Checkbox("Μόνο χαμηλό απόθεμα##sqstlow", &sq_st_low);
            break;
        case 14:
            DrawDateRange("sqdrange", sq_d_from, sq_d_to, true); ImGui::SameLine();
            ImGui::SetNextItemWidth(150); ImGui::Combo("##sqdkind", &sq_d_kind, kSqDKind, 5); ImGui::SameLine();
            field("Ποιος / τι", sq_d_text, 240);
            break;
        case 13:
            field("Όνομα / ειδικότητα", sq_bp_name, 220); ImGui::SameLine(); field("Πολυκατοικία", sq_bp_building, 220); ImGui::SameLine();
            if (kWeOwePartners) ImGui::Checkbox("Μόνο όσοι τους χρωστάμε##sqbpowed", &sq_bp_owed);
            break;
        case 3:
            field("Πολυκατοικία", sq_a_building, 200); ImGui::SameLine(); field("Διαμέρισμα", sq_a_label, 120); ImGui::SameLine();
            field("Κάτοικος (τωρινός ή παλιός)", sq_a_resident, 230); ImGui::SameLine(); field("Επιπλέον", sq_a_extra, 160); ImGui::SameLine();
            ImGui::SetNextItemWidth(150);
            { const char* names[] = { "Όλα", "Κατοικημένα", "Κενά" }; ImGui::Combo("##sqvacant", &sq_a_vacant, names, 3); }
            break;
        case 4:
            field("Ετικέτα", sq_s_label, 220); ImGui::SameLine(); field("Σημειώσεις", sq_s_notes, 220); ImGui::SameLine();
            field("Σε πακέτο", sq_s_pkg, 180);
            money("τιμή από", sq_s_min, 80); ImGui::SameLine(); money("έως", sq_s_max, 80);
            break;
        case 5:
            field("Όνομα πακέτου", sq_k_name, 220); ImGui::SameLine(); field("Περιέχει υπηρεσία", sq_k_service, 220);
            break;
        case 6: {
            DrawDateRange("sqrange", sq_p_from, sq_p_to, true);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(130);
            { const char* d[] = { "Τύπος: όλοι", "Εισπράξεις", "Πληρωμές" }; ImGui::Combo("##sqdir", &sq_p_dir, d, 3); }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(150);
            { const char* st[] = { "Κατάσταση: όλες", "Εξοφλημένες", "Μελλοντικές", "Με υπόλοιπο" }; ImGui::Combo("##sqstatus", &sq_p_status, st, 4); }
            field("Πελάτης", sq_p_client, 190); ImGui::SameLine(); field("Υπηρεσία", sq_p_service, 200); ImGui::SameLine();
            field("Πολυκατοικία", sq_p_building, 170); ImGui::SameLine(); field("Σημειώσεις", sq_p_notes, 170);
            money("ποσό από", sq_p_min, 80); ImGui::SameLine(); money("έως", sq_p_max, 80);
            break; }
        }
        ImGui::EndChild();
        // the form may have changed: recompute the selected category with the new values
        const SqResults& again = computeResults();
        switch (g_sqCat) {
            case 1: res.users = again.users; break;           case 2: res.mgmt = again.mgmt; break;
            case 3: res.apartments = again.apartments; break; case 4: res.services = again.services; break;
            case 5: res.packages = again.packages; break;
            case 6: res.payments = again.payments; res.payCount = again.payCount; res.payDue = again.payDue; res.payPaid = again.payPaid; break;
            case 8: res.partners = again.partners; break;     case 9: res.offers = again.offers; break;
            case 10: res.notes = again.notes; break;          case 11: res.contracts = again.contracts; break;
            case 12: res.store = again.store; break;          case 13: res.bpartners = again.bpartners; break;
            case 14: res.calendar = again.calendar; break;
        }
    }

    // any change of what is searched puts every pager back on page 1
    {
        std::string sig = quick + "|" + std::to_string(g_sqCat) + "|" + std::to_string(res.Total());
        for (int c = 1; c < kSqN; c++) for (auto& n : SqNeedles(c, "")) sig += "|" + n;
        sig += "|" + std::to_string(sq_u_hasApt) + std::to_string(sq_a_vacant) + std::to_string(sq_p_dir) + std::to_string(sq_p_status) + sq_p_from + sq_p_to +
               std::to_string(sq_m_kind) + std::to_string(sq_c_state) + std::to_string(sq_c_owed) + std::to_string(sq_st_low) + std::to_string(sq_bp_owed) +
               std::to_string(sq_d_kind) + sq_d_from + sq_d_to;
        if (sig != g_sqSig) { g_sqSig = sig; }
    }

    const bool all = (g_sqCat == 0);
    const int total = all ? res.Total() : res.Count(g_sqCat);
    if (total == 0) {
        ImGui::Dummy(ImVec2(0, 40));
        std::string msg = quick.empty() ? std::string("Κανένα αποτέλεσμα με αυτά τα φίλτρα.") : "Δεν βρέθηκαν αποτελέσματα για «" + quick + "».";
        ImGui::SetCursorPosX(std::max(0.0f, (availW - ImGui::CalcTextSize(msg.c_str()).x) * 0.5f));
        ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.95f, 1.0f), "%s", ShowDate(msg).c_str());
        const char* tip = "Δοκιμάστε λιγότερες λέξεις, χωρίς τόνους, ή αφαιρέστε φίλτρα.";
        ImGui::SetCursorPosX(std::max(0.0f, (availW - ImGui::CalcTextSize(tip).x) * 0.5f));
        ImGui::TextDisabled("%s", tip);
        return;
    }

    // ================================================================ ONE CATEGORY: wide, paged table
    std::vector<std::string> hl;

    // every category is a list on the shared module (its own column search, sort, sums, fitting, Excel); a row click opens it
    static ListView sqg[15];
    auto sqListN = [&](const char* id, ListView& g, const ListColDef* cols, int n, const auto& rows, auto text, auto special, auto click, auto num,
                       std::function<std::vector<double>()> db = {}) {
        using R = std::decay_t<decltype(rows[0])>;
        DrawMiniListN(id, g, cols, n, rows, text,
            [&](const R& r, int c) { if (!special(r, c)) { const std::string t = text(r, c); if (t.empty()) ImGui::TextDisabled("—"); else SqCell(t, hl); } },
            click, num, db);
    };
    auto sqList = [&](const char* id, ListView& g, const ListColDef* cols, int n, const auto& rows, auto text, auto special, auto click) {
        sqListN(id, g, cols, n, rows, text, special, click, ListNoNums{});
    };
    const double NaN = std::nan("");
    auto none = [](const auto&, int) { return false; };
    auto drawCat = [&](int cat) {
    hl = SqNeedles(cat, quick);
    if (cat == 1) {
        SqSection("Πελάτες", (int)res.users.size(), ImVec4(0.35f, 0.65f, 1.0f, 1));
        static const ListColDef cols[] = { LC("Πελάτης"), LC("Τηλέφωνο"), LC("ΚΩΔ"), LC("ΕΙΔ.ΚΩΔ"), LC("Διεύθυνση"), LC("Διαμ."), LC("Περιοχή"), LC("Τ.Κ."), LC("Τύπος"),
                                           LC("Email"), LC("ΑΦΜ"), LC("Διαχειριστής"), LC("Επιπλέον") };
        sqList("search_users", sqg[1], cols, 13, res.users,
            [](const User* const& u, int c) -> std::string { switch (c) { case 0: return u->full_name; case 1: return u->phone; case 2: return u->code; case 3: return u->special_code;
                case 4: return u->address; case 5: return u->apartment; case 6: return u->area; case 7: return u->postal_code; case 8: return KindLabel(u->kind);
                case 9: return u->email; case 10: return u->afm; case 11: return u->manager_name; default: return ExtraText(u->extra_json); } },
            [](const User* const& u, int c) { if (c != 8) return false; ImGui::TextColored(KindColor(u->kind), "%s", KindLabel(u->kind)); return true; },
            [](const User* const& u) { OpenUserProfile(u->id); });
    } else if (cat == 2) {
        SqSection("Διαχείριση", (int)res.mgmt.size(), ImVec4(0.30f, 0.80f, 0.70f, 1));
        static const ListColDef cols[] = { LC("Είδος"), LC("Όνομα / αιτία"), LC("Πολυκατοικία"), LC("Ημ/νία"), LC("Ποσό"), LC("Οφείλονται"), LC("Λεπτομέρειες") };
        sqg[2].Numbers({ {4, LN_MONEY, true}, {5, LN_MONEY, false} });
        sqListN("search_mgmt", sqg[2], cols, 7, res.mgmt,
            [](const SqMRow* const& m, int c) -> std::string { switch (c) { case 0: return kSqMKind[m->kind]; case 1: return m->title;
                case 2: return m->kind == 0 ? m->line2.substr(0, m->line2.find("  ·  ")) : m->building; case 3: return m->date.empty() ? std::string() : DateGr(m->date);
                case 4: return m->kind == 0 ? std::string() : Eur(m->amount); case 5: return m->owed > 0.005 ? Eur(m->owed) : std::string(); default: return m->line2; } },
            [](const SqMRow* const& m, int c) {
                if (c == 0) { ImGui::TextColored(m->kind == 0 ? ImVec4(0.85f, 0.85f, 0.85f, 1) : m->kind == 1 || m->kind == 4 ? kColOut : m->kind == 2 ? kColIn : ImVec4(0.55f, 0.65f, 1.0f, 1), "%s", kSqMKind[m->kind]); return true; }
                if (c == 5 && m->owed > 0.005) { ImGui::TextColored(kColOwed, "%s", Eur(m->owed).c_str()); return true; }
                return false; },
            [](const SqMRow* const& m) { OpenSqMRow(*m); },
            [NaN](const SqMRow* const& m, int c) -> double { return c == 4 && m->kind != 0 ? m->amount : c == 5 && m->owed > 0.005 ? m->owed : NaN; });
    } else if (cat == 3) {
        SqSection("Διαμερίσματα", (int)res.apartments.size(), ImVec4(0.55f, 0.85f, 0.45f, 1));
        static const ListColDef cols[] = { LC("Πολυκατοικία"), LC("Διαμέρισμα"), LC("ΑΦΜ"), LC("Κάτοικος σήμερα"), LC("Κινήσεις"), LC("Επιπλέον") };
        sqg[3].Numbers({ {4, LN_INT, false} });
        sqListN("search_apts", sqg[3], cols, 6, res.apartments,
            [](const SqARow& r, int c) -> std::string { switch (c) { case 0: return r.b.address; case 1: return r.a.label; case 2: return r.b.afm;
                case 3: return r.current.empty() ? std::string("κενό") : r.current; case 5: return ExtraText(r.a.extra_json); default: return std::to_string(r.moves); } },
            none, [](const SqARow& r) { GoToApartment(r.a.id); },
            [NaN](const SqARow& r, int c) -> double { return c == 4 ? (double)r.moves : NaN; });
    } else if (cat == 4) {
        SqSection("Υπηρεσίες", (int)res.services.size(), ImVec4(0.95f, 0.75f, 0.30f, 1));
        static Cached<std::unordered_map<int, int>> clientsPerService;          // distinct clients per service: one GROUP BY (client, service), cached
        const auto& cps = clientsPerService.get("", [] {
            std::unordered_map<int, int> m;
            for (auto& g : g_app.conn->paymentTotalsBy(DataConn::PayGroup::UserService, {}))
                m[std::atoi(g.key.substr(g.key.find('|') + 1).c_str())]++;
            return m; });
        static const ListColDef cols[] = { LC("Υπηρεσία"), LC("Τιμή"), LC("Πακέτα"), LC("Πελάτες"), LC("Σημειώσεις"), LC("ΚΩΔ") };
        sqg[4].Numbers({ {1, LN_MONEY, true}, {3, LN_INT, false} });
        sqListN("search_services", sqg[4], cols, 6, res.services,
            [&](const Service* const& sv, int c) -> std::string { switch (c) { case 0: return sv->label; case 1: return Eur(sv->suggested_price);
                case 2: { auto it = cx.pkgsOfService.find(sv->id); return it == cx.pkgsOfService.end() ? std::string() : it->second; }
                case 3: { auto it = cps.find(sv->id); return std::to_string(it == cps.end() ? 0 : it->second); } case 5: return sv->code; default: return sv->extra_notes; } },
            none, [](const Service* const& sv) { OpenServiceDetail(sv->id); },
            [&](const Service* const& sv, int c) -> double { if (c == 1) return sv->suggested_price; if (c == 3) { auto it = cps.find(sv->id); return it == cps.end() ? 0.0 : (double)it->second; } return NaN; });
    } else if (cat == 5) {
        SqSection("Πακέτα", (int)res.packages.size(), ImVec4(0.75f, 0.55f, 0.95f, 1));
        static const ListColDef cols[] = { LC("Πακέτο"), LC("Υπηρεσίες"), LC("Σύνολο"), LC("Περιέχει"), LC("ΚΩΔ"), LC("ΕΙΔ.ΚΩΔ") };
        sqg[5].Numbers({ {1, LN_INT, false}, {2, LN_MONEY, true} });
        sqListN("search_packages", sqg[5], cols, 6, res.packages,
            [](const DataConn::MasterServiceSummary* const& ms, int c) -> std::string {
                double tot = 0; std::string comps; for (auto& k : ms->components) { tot += k.suggested_price; comps += (comps.empty() ? "" : ", ") + k.label; }
                switch (c) { case 0: return ms->masterService.label; case 1: return std::to_string(ms->components.size()); case 2: return Eur(tot);
                             case 4: return ms->masterService.code; case 5: return ms->masterService.special_code; default: return comps; } },
            none, [](const DataConn::MasterServiceSummary* const&) {},
            [NaN](const DataConn::MasterServiceSummary* const& ms, int c) -> double {
                if (c == 1) return (double)ms->components.size(); if (c != 2) return NaN; long long t = 0; for (auto& k : ms->components) t += ToCents(k.suggested_price); return FromCents(t); });
    } else if (cat == 6) {
        SqSection("Πληρωμές", (int)res.payCount, ImVec4(0.95f, 0.45f, 0.55f, 1));
        ImGui::TextDisabled("Σύνολο οφειλής: %s   ·   Σύνολο πληρωμένου: %s   (όλων των αποτελεσμάτων)", Eur(res.payDue).c_str(), Eur(res.payPaid).c_str());
        static const ListColDef cols[] = { LC("Ημ/νία"), LC("Πελάτης"), LC("Υπηρεσία"), LC("Πολυκατοικία"), LC("Τύπος"), LC("Κατάσταση"), LC("Οφειλή"), LC("Πληρωμένο") };
        sqg[6].Numbers({ {6, LN_MONEY, true}, {7, LN_MONEY, false} });
        sqListN("search_payments", sqg[6], cols, 8, res.payments,
            [&](const Payment& py, int c) -> std::string { switch (c) {
                case 0: { char d[16]; std::snprintf(d, sizeof d, "%04d-%02d-%02d", py.year, py.month, py.day); return DateGr(d); }
                case 1: return g_app.userName(py.user_id); case 2: return ChargeLabel(py);
                case 3: { auto u = cx.userById.find(py.user_id); return u == cx.userById.end() ? std::string() : u->second->address; }
                case 4: return DirectionBadge(py.direction); case 5: return py.status; case 6: return Eur(py.amount_due); default: return Eur(py.amount_paid); } },
            [](const Payment& py, int c) {
                if (c == 4) { ImGui::TextColored(DirectionColor(py.direction), "%s", DirectionBadge(py.direction)); return true; }
                if (c == 5) { StatusCell(py); return true; }
                return false; },
            [](const Payment& py) { OpenPaymentView(py.id); },
            [NaN](const Payment& py, int c) -> double { return c == 6 ? py.amount_due : c == 7 ? py.amount_paid : NaN; },
            [d = res.payDue, pd = res.payPaid] { return ListDbSums({ {6, d}, {7, pd} }); });       // every result, not only the rows listed
    } else if (cat == 7) {
        SqSection("Αποδείξεις", (int)res.rcCount, ImVec4(0.55f, 0.85f, 0.75f, 1));
        ImGui::TextDisabled("Σύνολο σε ισχύ: %s   ·   αναζήτηση σε αριθμό, χειρόγραφη, αναφορά τράπεζας, RF και όνομα πελάτη", Eur(res.rcTotal).c_str());
        static const ListColDef cols[] = { LC("Αριθμός"), LC("Ημ/νία"), LC("Πελάτης"), LC("Αναφορές"), LC("Σύνολο"), LC("Κατάσταση") };
        sqg[7].Numbers({ {4, LN_MONEY, true} });
        sqListN("search_receipts", sqg[7], cols, 6, res.receipts,
            [](const Receipt& r, int c) -> std::string { switch (c) {
                case 0: { char no[32]; std::snprintf(no, sizeof(no), "%s-%06d", SeriesLabel(r.series).c_str(), r.number); return no; }
                case 1: return DateGr(r.issue_date); case 2: return r.user_id > 0 ? g_app.userName(r.user_id) : std::string();
                case 3: { std::string refs = r.paper_ref.empty() ? "" : "χειρ. " + r.paper_ref; if (!r.bank_ref.empty()) refs += (refs.empty() ? "" : " · ") + r.bank_ref; return refs; }
                case 4: return Eur(r.total); default: return r.status == "void" ? std::string("ΑΚΥΡΩΜΕΝΗ") : std::string("σε ισχύ"); } },
            [](const Receipt& r, int c) { if (c != 5) return false;
                if (r.status == "void") ImGui::TextColored(kColOut, "ΑΚΥΡΩΜΕΝΗ"); else ImGui::TextColored(ImVec4(0.45f, 0.80f, 0.50f, 1), "σε ισχύ"); return true; },
            [](const Receipt& r) { OpenReceiptView(r.id); },
            [NaN](const Receipt& r, int c) -> double { return c == 4 && r.status != "void" ? r.total : NaN; },
            [t = res.rcTotal] { return ListDbSums({ {4, t} }); });
    } else if (cat == 8) {
        SqSection("Συνεργάτες", (int)res.partners.size(), ImVec4(0.80f, 0.60f, 0.95f, 1));
        static const ListColDef cols[] = { LC("Συνεργάτης"), LC("Ειδικότητα"), LC("Τηλέφωνο"), LC("Email"), LC("ΑΦΜ"), LC("IBAN"), LC("Σημειώσεις"), LC("Επιπλέον") };
        sqList("search_partners", sqg[8], cols, 8, res.partners,
            [](const Partner& pr, int c) -> std::string { switch (c) { case 0: return pr.name; case 1: return pr.trade; case 2: return pr.phone; case 3: return pr.email;
                case 4: return pr.afm; case 5: return pr.iban; case 6: return pr.notes; default: return ExtraText(pr.extra_json); } },
            none, [](const Partner& pr) { OpenPartnerProfile(pr.id); });
    } else if (cat == 9) {
        SqSection("Προσφορές", (int)res.offers.size(), ImVec4(0.95f, 0.65f, 0.35f, 1));
        static const ListColDef cols[] = { LC("Προσφορά"), LC("Έκπτωση"), LC("Για"), LC("Διάρκεια"), LC("Κατάσταση") };
        sqList("search_offers", sqg[9], cols, 5, res.offers,
            [](const Offer& o, int c) -> std::string { switch (c) { case 0: return o.name; case 1: return OfferValueText(o);
                case 2: return o.user_id > 0 ? g_app.userName(o.user_id) : std::string("Όλοι οι πελάτες");
                case 3: return DateGr(o.valid_from) + " - " + DateGr(o.valid_to); default: { ImVec4 oc; return OfferStateText(o, oc); } } },
            [](const Offer& o, int c) { if (c != 4) return false; ImVec4 oc; std::string st = OfferStateText(o, oc); ImGui::TextColored(oc, "%s", st.c_str()); return true; },
            [](const Offer&) { OpenOffersPage(); });
    } else if (cat == 10) {
        SqSection("Σημειώσεις", (int)res.notes.size(), ImVec4(0.90f, 0.85f, 0.45f, 1));
        static const ListColDef cols[] = { LC("Τίτλος"), LC("Κείμενο"), LC("Ημ/νία"), LC("Υπενθύμιση") };
        sqList("search_notes", sqg[10], cols, 4, res.notes,
            [](const Note& n, int c) -> std::string { switch (c) { case 0: return n.title.empty() ? std::string("(χωρίς τίτλο)") : n.title;
                case 1: return n.content.substr(0, 200); case 3: return n.remind_on.empty() ? std::string() : DateGr(n.remind_on); default: return DateGr(n.created_at.substr(0, 10)); } },
            none, [](const Note& n) { OpenNoteFromSearch(n); });
    } else if (cat == 11) {
        SqSection("Συμβάσεις", (int)res.contracts.size(), ImVec4(0.45f, 0.75f, 0.95f, 1));
        using K = DataConn::Contract;
        static const ListColDef cols[] = { LC("Πελάτης"), LC("Σύμβαση"), LC("Από"), LC("Έως"), LC("Σύνολο"), LC("Εισπράχθηκαν"), LC("Χρωστάει"), LC("Κατάσταση") };
        sqg[11].Numbers({ {4, LN_MONEY, true}, {5, LN_MONEY, false}, {6, LN_MONEY, false} });
        sqListN("search_contracts", sqg[11], cols, 8, res.contracts,
            [](const K& k, int c) -> std::string { switch (c) { case 0: return k.user_name; case 1: return k.label; case 2: return DateGr(k.start_date); case 3: return DateGr(k.end_date);
                case 4: return Eur(k.total); case 5: return Eur(k.collected); case 6: return ToCents(k.owedNow) > 0 ? Eur(k.owedNow) : std::string();
                default: return k.cancelled ? "ακυρωμένη" : k.open ? "ανοιχτή" : "ολοκληρώθηκε"; } },
            [](const K& k, int c) { if (c == 6 && ToCents(k.owedNow) > 0) { ImGui::TextColored(kColOwed, "%s", Eur(k.owedNow).c_str()); return true; } return false; },
            [](const K& k) { OpenContractView(k.id); },
            [NaN](const K& k, int c) -> double { return c == 4 ? k.total : c == 5 ? k.collected : c == 6 ? k.owedNow : NaN; });
    } else if (cat == 12) {
        SqSection("Αποθήκη", (int)res.store.size(), ImVec4(0.75f, 0.70f, 0.55f, 1));
        using I = DataConn::StoreItem;
        static const ListColDef cols[] = { LC("Προϊόν"), LC("Κωδικός"), LC("Προμηθευτής"), LC("Απόθεμα"), LC("Αγοράστηκαν"), LC("Χρησιμοποιήθηκαν"), LC("Δαπάνη"), LC("Σε υπηρεσίες") };
        sqg[12].Numbers({ {3, LN_QTY, false}, {4, LN_QTY, false}, {5, LN_QTY, false}, {6, LN_MONEY, true} });
        sqListN("search_store", sqg[12], cols, 8, res.store,
            [](const I& it, int c) -> std::string { switch (c) { case 0: return it.name; case 1: return it.code; case 2: return it.partners; case 3: return QtyStr(it.stock);
                case 4: return QtyStr(it.bought); case 5: return QtyStr(it.used); case 6: return Eur(it.spent); default: return it.services; } },
            [](const I& it, int c) { if (c == 3 && it.low()) { ImGui::TextColored(kColOwed, "%s", QtyStr(it.stock).c_str()); return true; } return false; },
            [](const I& it) { OpenStoreCard(it.id); },
            [NaN](const I& it, int c) -> double { return c == 3 ? it.stock : c == 4 ? it.bought : c == 5 ? it.used : c == 6 ? it.spent : NaN; });
    } else if (cat == 13) {
        SqSection("Συνεργάτες πολυκατοικιών", (int)res.bpartners.size(), ImVec4(0.65f, 0.80f, 0.55f, 1));
        using P = DataConn::BuildingPartner;
        static const ListColDef cols[] = { LC("Συνεργάτης"), LC("Ειδικότητα"), LC("Πολυκατοικία"), LC("Τηλέφωνο"), LC("Του χρωστάμε"), LC("Πληρώσαμε"), LC("Τελευταία πληρωμή") };
        sqg[13].Numbers({ {4, LN_MONEY, false}, {5, LN_MONEY, true} });
        sqListN("search_bpartners", sqg[13], cols, 7, res.bpartners,
            [](const P& b, int c) -> std::string { switch (c) { case 0: return b.name; case 1: return b.trade; case 2: return b.building; case 3: return b.phone;
                case 4: return ToCents(b.owed) > 0 ? Eur(b.owed) : std::string(); case 5: return ToCents(b.paid) > 0 ? Eur(b.paid) : std::string(); default: return b.last_paid.empty() ? std::string() : DateGr(b.last_paid); } },
            [](const P& b, int c) { if (c == 4 && ToCents(b.owed) > 0) { ImGui::TextColored(kColWeOwe, "%s", Eur(b.owed).c_str()); return true; } return false; },
            [](const P& b) { OpenBuildingPartnerCard(b.id); },
            [NaN](const P& b, int c) -> double { return c == 4 ? b.owed : c == 5 ? b.paid : NaN; });
    } else if (cat == 14) {
        SqSection("Ημερολόγιο", (int)res.calendar.size(), ImVec4(0.96f, 0.80f, 0.35f, 1));
        static const ListColDef cols[] = { LC("Ημ/νία"), LC("Είδος"), LC("Ποιος / τίτλος"), LC("Για"), LC("Ποσό") };
        sqg[14].Numbers({ {4, LN_MONEY, false} });
        sqListN("search_calendar", sqg[14], cols, 5, res.calendar,
            [](const SqDRow* const& r, int c) -> std::string { switch (c) { case 0: return DateGr(r->e.date); case 1: return r->what; case 2: return r->e.title; case 3: return r->e.detail.substr(0, r->e.detail.find('\n'));
                default: return r->kind == 4 ? std::string() : Eur(r->e.amount); } },
            none, [](const SqDRow* const& r) { if (r->kind == 4) { for (auto& n : g_app.notes) if (n.id == r->e.ref_id) { OpenNoteFromSearch(n); break; } } else OpenCalendarEvent(r->e); },
            [NaN](const SqDRow* const& r, int c) -> double { return c == 4 && r->kind != 4 ? r->e.amount : NaN; });
    }
    };
    ImGui::BeginChild("searchresults", ImVec2(0, 0), false);
    if (all) {      // every category that found something, one under the other, with its columns; the empty ones are not there at all
        static const int order[] = { 1, 4, 5, 12, 8, 11, 2, 3, 6, 7, 9, 10, 14, 13 };
        for (int cat : order) {
            if (cat == 7 && !kReceipts) continue;
            if (res.Count(cat) == 0) continue;
            ImGui::PushID(cat);
            drawCat(cat);
            if ((cat == 6 || cat == 7) && res.Count(cat) > (cat == 6 ? (int)res.payments.size() : (int)res.receipts.size())) {
                if (ImGui::SmallButton("Όλα τα αποτελέσματα ►")) g_sqCat = cat;
            } else if (ImGui::SmallButton((std::string("Μόνο ") + kSqCats[cat] + " ►").c_str())) g_sqCat = cat;
            ImGui::PopID();
            ImGui::Dummy(ImVec2(0, 10));
        }
    } else drawCat(g_sqCat);
    ImGui::EndChild();
}