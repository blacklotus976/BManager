// Ιστορικό ενεργειών: what was done lately, as it happened, and what each action changed (from the audit log the database
// triggers write: every insert / change / delete of a business record, with the values before and after).
//
// The rows written in the same second by the same person are one action (one save = one transaction). Each action is put
// under the things it was about (a service charge with its cost lines, a contract, a κοινόχρηστο / month's expenses, a fund
// move, ...), in three tabs: Υπηρεσίες, Διαχείριση, Συμβάσεις («Επιστροφή» takes things back in time). A thing keeps its place by the date it started; clicking it
// shows how it is now, a correction form (new amount + new paid per line, owed follows; reviseCharge / fundAdjust), and its
// whole history, every change with its before and after (the audit log is never rewritten).
#include "Ui.h"
#include "../../FlatJson.h"
#include "../../DbWords.h"

namespace {

std::string Field(const std::vector<std::pair<std::string, std::string>>& f, const char* k) { return JsonField(f, k); }

// what the records are called on screen
const char* TableName(const std::string& t) { return DbTableWord(t); }
const char* ActionWord(const std::string& a) { return a == "INSERT" ? "νέα" : a == "UPDATE" ? "αλλαγή" : a == "DELETE" ? "διαγραφή" : "ενέργεια"; }
ImVec4 ActionColor(const std::string& a) { return a == "INSERT" ? kColIn : a == "DELETE" ? kColOut : kColOwed; }

// a field's name in Greek (the database's own name when there is none)
std::string FieldName(const std::string& k) { return DbFieldWord(k); }
// fields worth naming in words (ids of clients, services, partners become their names; money shown as money)
std::string Shown(const std::string& key, const std::string& v) {
    if (v.empty()) return "—";
    if (key == "user_id") { const int id = std::atoi(v.c_str()); return id > 0 ? g_app.userName(id) : v; }
    if (key == "service_id") { const int id = std::atoi(v.c_str()); return id > 0 ? g_app.serviceLabel(id) : v; }
    if (key == "partner_id") { const int id = std::atoi(v.c_str()); return id > 0 ? g_app.conn->getPartner(id).name : v; }
    static const char* money[] = { "amount", "amount_due", "amount_paid", "balance", "total", "price", "cost", "suggested_price", "cost_price", "list_price", "unit_cost" };
    for (auto* m : money) if (key == m) { double d = std::atof(v.c_str()); return Eur(d); }
    return v;
}

// one action: the audit rows of one save
struct Action {
    std::vector<DataConn::AuditRow> rows;           // newest first, as read
    std::string at, actor, summary;
    long long firstId = 0;
};
// the action in words: the main record it made or changed (a charge first, then money, then the rest)
std::string Summary(const Action& a) {
    static const char* order[] = { "charges", "payments", "joint_ops", "monthly_bills", "contracts", "receipts", "fund_moves", "users", "services",
                                   "master_services", "partners", "store_moves", "store_items", "notes", "offers" };
    const DataConn::AuditRow* main = &a.rows.back();
    for (auto* t : order) { bool found = false; for (auto it = a.rows.rbegin(); it != a.rows.rend(); ++it) if (it->table == t) { main = &*it; found = true; break; } if (found) break; }
    const auto f = FlatJson(main->action == "DELETE" ? main->oldData : main->newData);
    std::string s = std::string(TableName(main->table)) + " (" + ActionWord(main->action) + ")";
    const std::string who = Field(f, "user_id"), svc = Field(f, "service_id");
    if (!who.empty() && std::atoi(who.c_str()) > 0) s += " · " + g_app.userName(std::atoi(who.c_str()));
    if (!svc.empty() && std::atoi(svc.c_str()) > 0) s += " · " + g_app.serviceLabel(std::atoi(svc.c_str()));
    for (const char* k : { "label", "name", "full_name", "title", "address" }) { const std::string v = Field(f, k); if (!v.empty()) { s += " · " + v; break; } }
    for (const char* k : { "amount_due", "amount", "total" }) { const std::string v = Field(f, k); if (!v.empty()) { s += " · " + Eur(std::atof(v.c_str())); break; } }
    if (main->table == "charges" && Field(f, "direction") == "out") s += " (κόστος μας)";
    // what else the same save wrote: a cost line, a payment, a receipt...
    std::map<std::string, int> others;
    for (auto& r : a.rows) if (&r != main) others[TableName(r.table)]++;
    if (!others.empty()) { s += "   +"; bool first = true; for (auto& [t, k] : others) { s += (first ? " " : ", ") + std::string(t) + (k > 1 ? " ×" + std::to_string(k) : ""); first = false; } }
    return s;
}

}  // namespace


// ---------------------------------------------------------------------------------------------------------------------
// What the actions were about: one entry per thing (a service charge with its cost, a contract, a κοινόχρηστο or a
// month's expenses, a fund move, a client...). An entry keeps the date it started on, so a later correction does not move
// it to the top: its history grows underneath it. Three tabs: Υπηρεσίες, Διαχείριση, Συμβάσεις.
namespace {

enum StoryCat { CAT_SERVICES = 0, CAT_MANAGE = 1, CAT_CONTRACTS = 2 };

struct Subject {
    std::string key, kind;              // kind: charge | contract | joint | fund | other
    int id = -1, cat = CAT_SERVICES;
    std::string table;                  // for "other": its table
    std::string first, last, title;
    long long firstId = 0;              // the first audit row (the order of the list)
    std::vector<const Action*> acts;    // oldest first
};

bool IsManageTable(const std::string& t) {
    static const std::set<std::string> m = { "buildings", "apartments", "residencies", "residents", "managed_buildings", "joint_services", "joint_ops",
        "joint_shares", "monthly_bills", "monthly_bill_reasons", "fund_moves", "expense_shares", "deposit_limits", "building_partners", "building_expense_shortcuts" };
    return m.count(t) > 0;
}

// what a charge belongs to: its contract, its κοινόχρηστο, the client's charge it is the cost of, or itself
struct Resolved { std::string kind; int id; };
Resolved ResolveCharge(int chargeId, const std::vector<std::pair<std::string, std::string>>& f, std::map<int, Resolved>& cache) {
    auto it = cache.find(chargeId); if (it != cache.end()) return it->second;
    Resolved r{ "charge", chargeId };
    const Payment c = g_app.conn->getPaymentById(chargeId);
    if (c.id > 0) {
        if (c.contract_id > 0) r = { "contract", c.contract_id };
        else if (c.joint_op_id > 0) r = { "joint", c.joint_op_id };
        else if (const int op = g_app.conn->jointOpOfCharge(chargeId); op > 0) r = { "joint", op };
        else if (c.direction == "out") { const auto e = g_app.conn->chargeEconomics(chargeId); if (e.incomeChargeId > 0) r = { "charge", e.incomeChargeId }; }
    } else {                                                     // deleted since: what its last values say
        const int k = std::atoi(Field(f, "contract_id").c_str()); if (k > 0) r = { "contract", k };
    }
    cache[chargeId] = r;
    return r;
}

std::string SubjectTitle(const Subject& s) {
    if (s.kind == "charge") {
        const Payment c = g_app.conn->getPaymentById(s.id);
        if (c.id <= 0) return "Χρέωση #" + std::to_string(s.id) + " (διαγράφηκε)";
        std::string t = (c.direction == "out" ? "Κόστος" : "Χρέωση") + std::string(" · ") + (c.user_id > 0 ? g_app.userName(c.user_id) : std::string("—"));
        if (c.service_id > 0) t += " · " + g_app.serviceLabel(c.service_id);
        return t + " · " + Eur(c.amount_due);
    }
    if (s.kind == "contract") { const auto k = g_app.conn->getContract(s.id); return "Σύμβαση · " + k.user_name + " · " + k.label + " · " + Eur(k.total); }
    if (s.kind == "fund") { const auto m = g_app.conn->getFundMove(s.id); return "Αποθεματικό · " + (m.description.empty() ? m.kind : m.description) + " · " + (m.direction == "out" ? "−" : "+") + Eur(m.amount); }
    if (s.kind == "joint") { const auto o = g_app.conn->getJointOpById(s.id); if (o.id > 0) return "Κοινόχρηστο · " + o.label + " · " + ShowDate(o.op_date) + " · " + Eur(o.total); }
    // anything else: its own record, as last written
    for (auto it = s.acts.rbegin(); it != s.acts.rend(); ++it)
        for (auto& r : (*it)->rows) if (r.recordId == s.id && (s.kind != "other" || r.table == s.table)) {
            const auto f = FlatJson(r.action == "DELETE" ? r.oldData : r.newData);
            std::string t = TableName(r.table);
            const std::string who = Field(f, "user_id"); if (std::atoi(who.c_str()) > 0) t += " · " + g_app.userName(std::atoi(who.c_str()));
            const std::string svc = Field(f, "service_id"); if (std::atoi(svc.c_str()) > 0) t += " · " + g_app.serviceLabel(std::atoi(svc.c_str()));
            for (const char* k : { "label", "name", "full_name", "title", "address", "ym" }) { const std::string v = Field(f, k); if (!v.empty()) { t += " · " + v; break; } }
            for (const char* k : { "amount_due", "amount", "total" }) { const std::string v = Field(f, k); if (!v.empty()) { t += " · " + Eur(std::atof(v.c_str())); break; } }
            if (r.action == "DELETE") t += " (διαγράφηκε)";
            return t;
        }
    if (!s.acts.empty()) return s.acts.front()->summary;
    return s.key;
}

std::string TodayYmd() { std::time_t t = std::time(nullptr); std::tm lt{}; localtime_s(&lt, &t); char b[16]; std::strftime(b, sizeof b, "%Y-%m-%d", &lt); return b; }

// every record one action touched, field by field (before -> after)
void DrawActionRecords(const Action& a) {
    int k = 0;
    for (auto it = a.rows.rbegin(); it != a.rows.rend(); ++it, ++k) {         // in the order they were written
        const auto& r = *it;
        ImGui::PushID(k);
        ImGui::TextColored(ActionColor(r.action), "%s", ActionWord(r.action));
        ImGui::SameLine(); CellText((std::string(TableName(r.table)) + " #" + std::to_string(r.recordId)).c_str());
        const auto before = FlatJson(r.oldData), after = FlatJson(r.newData);
        {   // the changed fields, on the list module
            std::vector<std::string> fields;
            for (auto& [fk, fv] : (after.empty() ? before : after)) {
                if (fk == "id" || fk == "created_at") continue;
                if (r.action == "UPDATE" && Field(before, fk.c_str()) == Field(after, fk.c_str())) continue;
                fields.push_back(fk);
            }
            static const ListColDef cols[] = { LC("Πεδίο"), LC("Πριν"), LC("Μετά") };
            static std::map<int, ListView> views; ListView& g = views[k];
            auto text = [&](const std::string& fk, int c) -> std::string {
                if (c == 0) return FieldName(fk);
                if (c == 1) return r.action == "INSERT" ? std::string() : Shown(fk, Field(before, fk.c_str()));
                return r.action == "DELETE" ? std::string() : Shown(fk, Field(after, fk.c_str())); };
            auto cell = [&](const std::string& fk, int c) {
                if (c == 0) ImGui::TextDisabled("%s", FieldName(fk).c_str());
                else if (c == 1) { if (r.action == "INSERT") ImGui::TextDisabled("—"); else CellText(text(fk, 1).c_str()); }
                else { if (r.action == "DELETE") ImGui::TextDisabled("—"); else ImGui::TextColored(r.action == "UPDATE" ? kColOwed : ImGui::GetStyleColorVec4(ImGuiCol_Text), "%s", text(fk, 2).c_str()); } };
            DrawMiniList("story_fields", g, cols, 3, fields, text, cell, [](const std::string&) {});
        }
        ImGui::Spacing();
        ImGui::PopID();
    }
}

// ---- the correction of charges: a new amount and a new paid sum per line; what is owed follows (amount = paid + owed)
struct EditLine { int chargeId; std::string what, date; double due, paid; bool out; };
struct EditState { std::string key; std::map<int, std::pair<double, double>> v; char reason[160] = ""; std::string msg; bool msgErr = false; };
EditState g_edit;

// draws the lines with their inputs; returns the lines whose values changed. laterFill: «the same amount for the later months»
std::vector<int> DrawChargeEditor(const std::vector<EditLine>& lines, bool laterFill, bool& blocked) {
    std::vector<int> changed; blocked = false;
    double sumDue[2] = { 0, 0 }, sumNew[2] = { 0, 0 };
    // the lines on the list module; the new amounts are kept in g_edit, the checks and sums go over every line
    for (auto& l : lines) g_edit.v.try_emplace(l.chargeId, l.due, l.paid);
    std::vector<int> idx; for (int i = 0; i < (int)lines.size(); i++) idx.push_back(i);
    static const ListColDef cols[] = { LC("Γραμμή"), LC("Ημ/νία"), LC("Ποσό τώρα"), LC("Πληρώθηκε τώρα"), LC("Νέο ποσό"), LC("Νέο πληρωμένο"), LC("Οφείλεται μετά"), LCA };
    static std::map<int, ListView> views; ListView& gv = views[laterFill ? 1 : 0];
    auto text = [&](const int& i, int c) -> std::string {
        const auto& l = lines[i]; const auto& v = g_edit.v[l.chargeId];
        switch (c) { case 0: return l.what; case 1: return ShowDate(l.date); case 2: return Eur(l.due); case 3: return Eur(l.paid);
                     case 4: return Eur(v.first); case 5: return Eur(v.second); case 6: return Eur(v.first - v.second); }
        return std::string(); };
    auto cell = [&](const int& i, int c) {
        const auto& l = lines[i]; auto& v = g_edit.v[l.chargeId];
        ImGui::PushID(l.chargeId);
        switch (c) {
        case 0: if (l.out) ImGui::TextColored(kColOut, "%s", ShowDate(l.what).c_str()); else CellText(l.what.c_str()); break;
        case 4: ImGui::SetNextItemWidth(110); ImGui::InputDouble("##due", &v.first, 0, 0, "%.2f"); break;
        case 5: ImGui::SetNextItemWidth(110); ImGui::InputDouble("##paid", &v.second, 0, 0, "%.2f"); break;
        case 6: { const double owed = v.first - v.second;
                  if (owed < -0.004) { ImGui::TextColored(kColOut, "%s", Eur(owed).c_str());
                      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Έχουν πληρωθεί %s, περισσότερα από το νέο ποσό.\nΜειώστε και το «Νέο πληρωμένο» (τα χρήματα επιστρέφονται / διορθώνεται η είσπραξη).", Eur(v.second).c_str()); }
                  else CellText(Eur(owed).c_str()); break; }
        case 7: if (laterFill) {
                    if (ImGui::SmallButton("Ίδιο ποσό στους επόμενους")) for (size_t j = (size_t)i + 1; j < lines.size(); j++) if (lines[j].what == l.what && lines[j].out == l.out) g_edit.v.try_emplace(lines[j].chargeId, lines[j].due, lines[j].paid).first->second.first = v.first;
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Το νέο ποσό αυτού του μήνα μπαίνει και σε όλους τους επόμενους μήνες της ίδιας υπηρεσίας (το πληρωμένο τους μένει όπως είναι).");
                } break;
        default: CellText(text(i, c).c_str()); break;
        }
        ImGui::PopID(); };
    DrawMiniList("charge_correction", gv, cols, laterFill ? 8 : 7, idx, text, cell, [](const int&) {});
    for (auto& l : lines) {
        auto& v = g_edit.v[l.chargeId];
        v.first = std::max(0.0, std::round(v.first * 100) / 100); v.second = std::max(0.0, std::round(v.second * 100) / 100);
        if (v.first - v.second < -0.004) blocked = true;
        const bool ch = std::llround(v.first * 100) != std::llround(l.due * 100) || std::llround(v.second * 100) != std::llround(l.paid * 100);
        if (ch) changed.push_back(l.chargeId);
        sumDue[l.out] += l.due; sumNew[l.out] += v.first;
    }
    // the whole: what the client pays, what it costs us, what is left for us
    const double profitNow = sumDue[0] - sumDue[1], profitNew = sumNew[0] - sumNew[1];
    ImGui::TextDisabled("Σύνολο χρεώσεων %s → %s   ·   κόστος %s → %s   ·   μας μένουν %s → ", Eur(sumDue[0]).c_str(), Eur(sumNew[0]).c_str(),
                        Eur(sumDue[1]).c_str(), Eur(sumNew[1]).c_str(), Eur(profitNow).c_str());
    ImGui::SameLine(0, 0); ImGui::TextColored(profitNew + 0.004 < profitNow ? kColOut : kColIn, "%s", Eur(profitNew).c_str());
    return changed;
}

// the save: a reason, then each changed line as one correction (all its money moves with it)
void DrawEditSave(const std::vector<EditLine>& lines, const std::vector<int>& changed, bool blocked) {
    ImGui::SetNextItemWidth(std::min(420.0f, ImGui::GetContentRegionAvail().x * 0.6f));
    UiInputTextWithHint("##why", "Γιατί η διόρθωση (π.χ. λάθος τιμή)", g_edit.reason, sizeof g_edit.reason);
    ImGui::SameLine();
    ImGui::BeginDisabled(changed.empty() || blocked);
    if (ImGui::Button(changed.empty() ? "Αποθήκευση διόρθωσης" : ("Αποθήκευση διόρθωσης (" + std::to_string(changed.size()) + ")").c_str())) {
        int ok = 0; std::string err;
        for (int id : changed) {
            const auto v = g_edit.v[id];
            if (g_app.conn->reviseCharge(id, v.first, v.second, g_edit.reason)) ok++;
            else { err = g_app.conn->takeLastError(); break; }
        }
        g_edit.msgErr = !err.empty();
        g_edit.msg = err.empty() ? "Αποθηκεύτηκε: " + std::to_string(ok) + " γραμμές. Το πριν φαίνεται πάντα στο ιστορικό από κάτω."
                                 : (ok ? "Αποθηκεύτηκαν " + std::to_string(ok) + ", η επόμενη όχι: " : std::string("Δεν αποθηκεύτηκε: ")) + err;
        g_edit.v.clear(); g_edit.reason[0] = 0;
        (void)lines;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(changed.empty());
    if (ImGui::Button("Ακύρωση αλλαγών")) g_edit.v.clear();
    ImGui::EndDisabled();
    if (blocked) ImGui::TextColored(kColOut, "Κάποια γραμμή έχει πληρωθεί περισσότερο από το νέο της ποσό: μειώστε πρώτα το «Νέο πληρωμένο».");
    if (!g_edit.msg.empty()) ImGui::TextColored(g_edit.msgErr ? kColOut : kColIn, "%s", ShowDate(g_edit.msg).c_str());
}

EditLine LineOf(int chargeId, const std::string& what) {
    const Payment c = g_app.conn->getPaymentById(chargeId);
    char d[16]; std::snprintf(d, sizeof d, "%04d-%02d-%02d", c.year, c.month, c.day);
    return { chargeId, what, d, c.amount_due, c.amount_paid, c.direction == "out" };
}

void SectionTitle(const char* t) { ImGui::Spacing(); ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "%s", t); ImGui::Separator(); }

// the right side: the thing as it is now, its correction, and everything that happened to it
void DrawSubject(const Subject& s) {
    if (g_edit.key != s.key) { g_edit = EditState(); g_edit.key = s.key; }
    ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "%s", ShowDate(s.title).c_str());
    ImGui::TextDisabled("Ξεκίνησε %s · τελευταία αλλαγή %s · %d ενέργειες", ShowDate(s.first).c_str(), ShowDate(s.last).c_str(), (int)s.acts.size());

    if (s.kind == "charge") {
        const Payment c = g_app.conn->getPaymentById(s.id);
        if (c.id <= 0) ImGui::TextDisabled("Η χρέωση δεν υπάρχει πια: φαίνεται μόνο το ιστορικό της.");
        else {
            ImGui::SameLine(); if (ImGui::SmallButton("Καρτέλα χρέωσης")) OpenPaymentView(c.id);
            SectionTitle("Τώρα");
            const auto e = g_app.conn->chargeEconomics(c.id);
            ImGui::Text("Ο πελάτης: χρέωση %s · πλήρωσε %s · ", Eur(c.amount_due).c_str(), Eur(c.amount_paid).c_str());
            ImGui::SameLine(0, 0); ImGui::TextColored(c.balance > 0.004 ? kColOwed : kColIn, "οφείλει %s", Eur(c.balance).c_str());
            for (auto& j : e.costs) {
                ImGui::Text("Κόστος σε %s: %s · πληρώσαμε %s · ", j.partner.empty() ? "συνεργάτη" : j.partner.c_str(), Eur(j.amount).c_str(), Eur(j.paid).c_str());
                ImGui::SameLine(0, 0); ImGui::TextColored(j.balance > 0.004 ? kColOut : kColIn, "χρωστάμε %s", Eur(j.balance).c_str());
            }
            ImGui::Text("Μας μένουν: %s", Eur(c.amount_due - e.costDue()).c_str());
            const auto money = g_app.conn->getMoneyForCharge(c.id);
            if (!money.empty()) { ImGui::TextDisabled("Εισπράξεις:"); for (auto& m : money) { ImGui::SameLine(); ImGui::TextDisabled("%s %s ·", ShowDate(m.pay_date).c_str(), Eur(m.allocated).c_str()); } }
            SectionTitle("Διόρθωση");
            ImGui::TextDisabled("Αλλάξτε το ποσό και ό,τι πληρώθηκε: η οφειλή βγαίνει μόνη της (ποσό = πληρωμένο + οφειλή), για τον πελάτη και για το κόστος μας.");
            std::vector<EditLine> lines = { LineOf(c.id, "Χρέωση πελάτη") };
            for (auto& j : e.costs) lines.push_back(LineOf(j.charge_id, "Κόστος · " + (j.partner.empty() ? std::string("συνεργάτης") : j.partner)));
            bool blocked = false; const auto ch = DrawChargeEditor(lines, false, blocked);
            DrawEditSave(lines, ch, blocked);
        }
    } else if (s.kind == "contract") {
        const auto k = g_app.conn->getContract(s.id);
        ImGui::SameLine(); if (ImGui::SmallButton("Η σύμβαση")) OpenContractView(s.id);
        SectionTitle("Τώρα, ανά μήνα");
        const auto inst = g_app.conn->getContractInstallments(s.id);
        double due = 0, paid = 0;
        {   // the contract's months, on the list module
            for (auto& m : inst) { due += m.due; paid += m.paid; }
            static const ListColDef cols[] = { LC("Μήνας"), LC("Ποσό"), LC("Πληρώθηκε"), LC("Οφείλεται"), LC("Κατάσταση") };
            static ListView g;
            auto text = [](const auto& m, int c) -> std::string {
                switch (c) { case 0: return ShowDate(m.date); case 1: return Eur(m.due); case 2: return Eur(m.paid); case 3: return Eur(m.balance); case 4: return m.future ? "προγραμματισμένη" : ""; }
                return std::string(); };
            auto cell = [&](const auto& m, int c) {
                if (c == 3 && m.balance > 0.004 && !m.future) ImGui::TextColored(kColOwed, "%s", Eur(m.balance).c_str());
                else if (c == 4) { if (m.future) ImGui::TextDisabled("προγραμματισμένη"); }
                else CellText(text(m, c).c_str()); };
            DrawMiniList("story_contract_months", g, cols, 5, inst, text, cell, [](const auto&) {});
        }
        ImGui::Text("Σύνολο %s · πληρώθηκαν %s · μένουν %s%s", Eur(due).c_str(), Eur(paid).c_str(), Eur(due - paid).c_str(), k.cancelled ? " · ακυρωμένη" : "");
        SectionTitle("Διόρθωση");
        ImGui::TextDisabled("Νέα τιμή για έναν μήνα, ή «Ίδιο ποσό στους επόμενους» για όλους από εκεί και πέρα. Ό,τι έχει πληρωθεί διορθώνεται στο «Νέο πληρωμένο».");
        std::vector<EditLine> lines;
        for (auto& m : inst) for (int id : m.charges) { const Payment c = g_app.conn->getPaymentById(id); lines.push_back(LineOf(id, c.service_id > 0 ? g_app.serviceLabel(c.service_id) : k.label)); }
        bool blocked = false; const auto ch = DrawChargeEditor(lines, true, blocked);
        DrawEditSave(lines, ch, blocked);
    } else if (s.kind == "joint") {
        ImGui::SameLine(); if (ImGui::SmallButton("Η κοινόχρηστη χρέωση")) OpenJointView(s.id);
        SectionTitle("Τώρα: τα μερίδια των ενοίκων και τα έξοδα");
        ImGui::TextDisabled("Διορθώστε ό,τι δώσαμε σε συνεργάτες (κόκκινες γραμμές) ή ό,τι χρωστά / πλήρωσε κάθε ένοικος. Αν κάτι έχει ήδη εισπραχθεί,\n"
                            "το νέο ποσό δεν μπορεί να πέσει κάτω από αυτό: μειώστε πρώτα το πληρωμένο. Το αποθεματικό ακολουθεί μόνο του.");
        std::vector<EditLine> lines;
        for (int id : g_app.conn->getJointOpCharges(s.id)) {
            const Payment c = g_app.conn->getPaymentById(id);
            lines.push_back(LineOf(id, (c.direction == "out" ? "Έξοδο" : "Ένοικος") + std::string(" · ") + (c.user_id > 0 ? g_app.userName(c.user_id) : std::string("—"))));
        }
        std::stable_sort(lines.begin(), lines.end(), [](const EditLine& a, const EditLine& b) { return a.out > b.out; });
        if (lines.empty()) ImGui::TextDisabled("Καμία χρέωση δεν έμεινε σε αυτή την κοινόχρηστη (ακυρώθηκε;).");
        else { bool blocked = false; const auto ch = DrawChargeEditor(lines, false, blocked); DrawEditSave(lines, ch, blocked); }
    } else if (s.kind == "fund") {
        const auto m = g_app.conn->getFundMove(s.id);
        SectionTitle("Τώρα");
        ImGui::Text("%s · %s%s · %s", ShowDate(m.date).c_str(), m.direction == "out" ? "−" : "+", Eur(m.amount).c_str(), ShowDate(m.description).c_str());
        ImGui::TextDisabled("Υπόλοιπο αποθεματικού τώρα: %s", Eur(g_app.conn->getFundBalance(m.building_id)).c_str());
        SectionTitle("Διόρθωση");
        ImGui::TextDisabled("Οι κινήσεις του αποθεματικού δεν σβήνονται: η διόρθωση γράφεται ως νέα κίνηση με τη διαφορά (το πριν μένει στο ιστορικό).");
        static double correct = 0;
        ImGui::SetNextItemWidth(160); ImGui::InputDouble("Σωστό ποσό", &correct, 0, 0, "%.2f");
        if (correct <= 0) correct = m.amount;
        const double diff = (m.direction == "out" ? -1 : 1) * (correct - m.amount);
        ImGui::SameLine(); ImGui::TextDisabled("διαφορά στο αποθεματικό: %s%s", diff >= 0 ? "+" : "", Eur(diff).c_str());
        ImGui::SetNextItemWidth(std::min(420.0f, ImGui::GetContentRegionAvail().x * 0.6f));
        UiInputTextWithHint("##why", "Γιατί η διόρθωση", g_edit.reason, sizeof g_edit.reason);
        ImGui::SameLine();
        ImGui::BeginDisabled(std::llround(diff * 100) == 0 || !g_edit.reason[0]);
        if (ImGui::Button("Καταχώριση διόρθωσης")) {
            const int r = g_app.conn->fundAdjust(m.building_id, diff, TodayYmd(), "Διόρθωση κίνησης #" + std::to_string(m.id) + ": " + g_edit.reason, false);
            g_edit.msgErr = r < 0; g_edit.msg = r < 0 ? "Δεν αποθηκεύτηκε: " + g_app.conn->takeLastError() : "Καταχωρίστηκε η διόρθωση.";
            g_edit.reason[0] = 0; correct = 0;
        }
        ImGui::EndDisabled();
        if (!g_edit.msg.empty()) ImGui::TextColored(g_edit.msgErr ? kColOut : kColIn, "%s", ShowDate(g_edit.msg).c_str());
    }

    SectionTitle("Ιστορικό (από την αρχή, κάθε αλλαγή με το πριν και το μετά)");
    for (size_t i = 0; i < s.acts.size(); i++) {
        const Action& a = *s.acts[i];
        ImGui::PushID((int)i);
        std::string reason; for (auto& r : a.rows) if (!r.reason.empty()) { reason = r.reason; break; }
        const std::string head = ShowDate(a.at) + " · " + a.summary + (reason.empty() ? "" : "  — " + reason) + "###h";
        if (ImGui::CollapsingHeader(head.c_str(), i + 1 == s.acts.size() ? ImGuiTreeNodeFlags_DefaultOpen : 0)) DrawActionRecords(a);
        ImGui::PopID();
    }
}

// ---- «Επιστροφή»: things as they were before one of the saves (or at the end of a day); only what is ticked goes back
std::string GroupName(const DataConn::RewindGroup& g) {
    return g.kind == "building" ? "Πολυκατοικία · " + g.title : g.kind == "user" ? "Πελάτης · " + g.title : g.kind == "store" ? "Αποθήκη" : g.kind == "partners" ? "Συνεργάτες"
         : g.kind == "catalog" ? "Υπηρεσίες και πακέτα" : "Σημειώσεις";
}
std::string GroupParts(const DataConn::RewindGroup& g) {                     // what goes back, table by table
    std::string s;
    for (auto& p : g.parts) { std::string n;
        if (p.added) n += " " + std::to_string(p.added) + " φεύγουν"; if (p.removed) n += (n.empty() ? " " : ", ") + std::to_string(p.removed) + " επιστρέφουν"; if (p.changed) n += (n.empty() ? " " : ", ") + std::to_string(p.changed) + " αλλάζουν";
        s += (s.empty() ? "" : "\n") + std::string(TableName(p.table)) + ":" + n; }
    return s;
}
void DrawGoBack(const std::vector<Action>& actions, int& pages) {
    static long long after = -1; static std::string when; static std::set<std::string> ticked; static std::string msg; static bool msgErr = false;
    static std::vector<DataConn::RewindGroup> groups; static long long groupsAfter = -2, groupsVer = -1;
    auto choose = [&](long long id, const std::string& w) { after = id; when = w; ticked.clear(); msg.clear(); };
    const float leftW = std::floor(ImGui::GetContentRegionAvail().x * 0.45f);
    ImGui::BeginChild("##backsaves", ImVec2(leftW, 0), ImGuiChildFlags_None);
    static std::string day;
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Όπως ήταν στο τέλος της"); ImGui::SameLine(); ImGui::SetNextItemWidth(130);
    if (DatePicker("backday", day) && day.size() == 10) {
        const auto r = g_app.conn->auditRows(0, 1, "", day);
        if (r.empty()) { after = -1; msg = "Το ιστορικό δεν φτάνει ως τις " + day + "."; msgErr = true; } else choose(r[0].id, "στο τέλος της " + day);
    }
    ImGui::TextUnformatted("ή πριν από την ενέργεια:");
    static ListView lv; static const ListColDef cols[] = { LC("Πότε"), LC("Τι") };
    auto text = [](const Action& a, int c) -> std::string { return c == 0 ? a.at : (a.rows[0].reason.rfind("Επιστροφή", 0) == 0 ? a.rows[0].reason : a.summary); };
    DrawMiniList("back_saves", lv, cols, 2, actions, text, [&](const Action& a, int c) {
        if (a.firstId - 1 == after) ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "%s", ShowDate(text(a, c)).c_str()); else CellText(ShowDate(text(a, c)).c_str()); },
        [&](const Action& a) { choose(a.firstId - 1, "πριν από " + a.at + " · " + a.summary); });
    if (ImGui::Button("Παλαιότερες ενέργειες ►")) pages++;
    ImGui::EndChild(); ImGui::SameLine();
    ImGui::BeginChild("##backgroups", ImVec2(0, 0), ImGuiChildFlags_Border);
    if (after >= 0) {
        if (groupsAfter != after || groupsVer != g_app.conn->dataVersion()) { groups = g_app.conn->rewindGroups(after); groupsAfter = after; groupsVer = g_app.conn->dataVersion(); }
        ImGui::PushTextWrapPos(); ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "%s", ShowDate("Όπως ήταν " + when).c_str()); ImGui::PopTextWrapPos();
        if (groups.empty()) ImGui::TextDisabled("Τίποτα δεν έχει αλλάξει από τότε.");
        else {
            ImGui::TextUnformatted("Τι γυρίζει πίσω (τα άλλα μένουν όπως είναι):");
            static ListView gv; static const ListColDef gc[] = { LCA, LC("Τι"), LC("Φεύγουν"), LC("Επιστρέφουν"), LC("Αλλάζουν"), LC("Τελευταία αλλαγή") };
            auto gt = [](const DataConn::RewindGroup& g, int c) -> std::string { auto n = [](int v) { return v ? std::to_string(v) : std::string(); };
                switch (c) { case 1: return GroupName(g); case 2: return n(g.added); case 3: return n(g.removed); case 4: return n(g.changed); case 5: return g.last; } return ""; };
            DrawMiniList("back_groups", gv, gc, 6, groups, gt, [&](const DataConn::RewindGroup& g, int c) {
                if (c == 0) { bool on = ticked.count(g.key) > 0; ImGui::PushID(g.key.c_str()); if (ImGui::Checkbox("##on", &on)) { if (on) ticked.insert(g.key); else ticked.erase(g.key); } ImGui::PopID(); return; }
                CellText(ShowDate(gt(g, c)).c_str());
                if (c == 1 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", GroupParts(g).c_str()); }, [](const DataConn::RewindGroup&) {});
            std::vector<std::string> keys; for (auto& g : groups) if (ticked.count(g.key)) keys.push_back(g.key);
            ImGui::BeginDisabled(keys.empty());
            if (ImGui::Button("Επιστροφή…")) {
                const std::string reason = "Επιστροφή: όπως ήταν " + when;
                const auto t = g_app.conn->rewindTo(after, keys, true, reason);            // tried first, nothing is written
                if (!t.ok) { msg = "Δεν γίνεται: " + t.error; msgErr = true; g_app.conn->takeLastError(); }
                else {
                    std::vector<FieldDiff> d; for (auto& g : groups) if (ticked.count(g.key)) d.push_back({ GroupName(g), "όπως είναι τώρα", "όπως ήταν " + when });
                    for (auto& [tb, n] : t.kept) d.push_back({ std::string(TableName(tb)) + " · " + n, "", "μένει: τη χρειάζονται όσα δεν γυρίζουν" });
                    const long long id = after;
                    RequestConfirm("Επιστροφή", d, [id, keys, reason]() {
                        const auto r = g_app.conn->rewindTo(id, keys, false, reason); msgErr = !r.ok;
                        msg = r.ok ? "Έγινε. Για να το πάρεις πίσω, διάλεξε αριστερά την ενέργεια «Επιστροφή»." : "Δεν έγινε: " + r.error;
                        if (!r.ok) g_app.conn->takeLastError(); ticked.clear(); g_app.reloadAll(); });
                }
            }
            ImGui::EndDisabled();
        }
    }
    if (!msg.empty()) { ImGui::PushTextWrapPos(); ImGui::TextColored(msgErr ? kColOut : kColIn, "%s", ShowDate(msg).c_str()); ImGui::PopTextWrapPos(); }
    ImGui::EndChild();
}

}  // namespace

void DrawStoryScreen() {
    static std::string from, to;
    static std::vector<DataConn::AuditRow> rows;           // read so far (newest first)
    static std::string loadedKey; static long long loadedVer = -1;
    static int pages = 1;
    const std::string key = from + "|" + to + "|" + std::to_string(pages);
    if (key != loadedKey || loadedVer != g_app.conn->dataVersion()) {
        rows = g_app.conn->auditRows(0, 400 * pages, from, to);
        loadedKey = key; loadedVer = g_app.conn->dataVersion();
    }
    // group: the same second and the same person = one save; then each save under the things it was about
    static std::vector<Action> actions; static std::vector<Subject> subjects; static std::string groupedKey;
    const std::string gk = key + "#" + std::to_string(loadedVer) + "#" + std::to_string(rows.size());
    if (gk != groupedKey) {
        actions.clear(); subjects.clear();
        for (auto& r : rows) {
            if (actions.empty() || actions.back().at != r.at || actions.back().actor != r.actor) { actions.emplace_back(); actions.back().at = r.at; actions.back().actor = r.actor; }
            actions.back().rows.push_back(r);
        }
        for (auto& a : actions) { a.firstId = a.rows.back().id; a.summary = Summary(a); }
        // a month's expenses and its κοινόχρηστο are one thing
        std::map<int, int> billOp;
        for (auto& r : rows) if (r.table == "monthly_bills") { const int op = std::atoi(Field(FlatJson(r.newData.empty() ? r.oldData : r.newData), "op_id").c_str()); if (op > 0) billOp[r.recordId] = op; }
        std::map<int, Resolved> cache; std::map<std::string, size_t> at;
        for (auto it = actions.rbegin(); it != actions.rend(); ++it) {             // oldest first: a thing starts with its first action
            const Action& a = *it;
            std::set<std::string> keys;
            auto add = [&](const std::string& kind, int id, int cat, const std::string& table = "") {
                const std::string k = kind + ":" + (kind == "other" ? table + ":" : "") + std::to_string(id);
                if (!keys.insert(k).second) return;
                auto f = at.find(k);
                if (f == at.end()) { Subject s; s.key = k; s.kind = kind; s.id = id; s.cat = cat; s.table = table; s.first = a.at; s.firstId = a.firstId; at[k] = subjects.size(); subjects.push_back(s); f = at.find(k); }
                Subject& s = subjects[f->second]; s.last = a.at; s.acts.push_back(&a);
            };
            auto addCharge = [&](int cid, const std::vector<std::pair<std::string, std::string>>& f) {
                const Resolved r = ResolveCharge(cid, f, cache);
                add(r.kind, r.id, r.kind == "contract" ? CAT_CONTRACTS : r.kind == "joint" ? CAT_MANAGE : CAT_SERVICES);
            };
            for (auto& r : a.rows) {
                const auto f = FlatJson(r.action == "DELETE" ? r.oldData : r.newData);
                const int fid = [&](const char* k) { return std::atoi(Field(f, k).c_str()); }("charge_id");
                if (r.table == "charges") addCharge(r.recordId, f);
                else if (r.table == "allocations" || r.table == "receipt_lines" || r.table == "partner_costs" || r.table == "partner_docs" || r.table == "offer_uses") { if (fid > 0) addCharge(fid, f); }
                else if (r.table == "contracts" || r.table == "contract_items" || r.table == "contract_cancels") {
                    const int k = r.table == "contracts" ? r.recordId : std::atoi(Field(f, "contract_id").c_str()); if (k > 0) add("contract", k, CAT_CONTRACTS); }
                else if (r.table == "joint_ops") add("joint", r.recordId, CAT_MANAGE);
                else if (r.table == "joint_shares") { const int op = std::atoi(Field(f, "op_id").c_str()); if (op > 0) add("joint", op, CAT_MANAGE); }
                else if (r.table == "monthly_bills" || r.table == "monthly_bill_reasons") {
                    const int bill = r.table == "monthly_bills" ? r.recordId : std::atoi(Field(f, "bill_id").c_str());
                    auto b = billOp.find(bill); if (b != billOp.end()) add("joint", b->second, CAT_MANAGE); else add("other", bill, CAT_MANAGE, "monthly_bills"); }
                else if (r.table == "fund_moves") {
                    // a move the database wrote for a payment / a κοινόχρηστο belongs to that; the rest are the fund's own
                    if (fid > 0) addCharge(fid, f);
                    else if (std::atoi(Field(f, "joint_op_id").c_str()) > 0) add("joint", std::atoi(Field(f, "joint_op_id").c_str()), CAT_MANAGE);
                    else if (std::atoi(Field(f, "allocation_id").c_str()) <= 0) add("fund", r.recordId, CAT_MANAGE); }
                else if (r.table == "expense_shares") { const int mv = std::atoi(Field(f, "move_id").c_str()); if (mv > 0) add("fund", mv, CAT_MANAGE); }
                else if (r.table == "payments" || r.table == "receipts" || r.table == "payment_batches" || r.table == "payment_plans") {}  // with their charges
                else add("other", r.recordId, IsManageTable(r.table) || (r.table == "users" && Field(f, "resident") == "1") ? CAT_MANAGE : CAT_SERVICES, r.table);
            }
            if (keys.empty())                                     // money by itself (a client's credit), a receipt...: under its main record
                add("other", a.rows.back().recordId, CAT_SERVICES, a.rows.back().table);
        }
        for (auto& s : subjects) {
            s.title = SubjectTitle(s);
            // when it really started (its own record), also when that is older than the actions read
            std::string born;
            if (s.kind == "charge") born = g_app.conn->getPaymentById(s.id).created_at;
            else if (s.kind == "contract") born = g_app.conn->getContract(s.id).created_at;
            else if (s.kind == "fund") born = g_app.conn->getFundMove(s.id).created_at;
            else if (s.kind == "joint") born = g_app.conn->getJointOpById(s.id).op_date;
            if (born.size() >= 10 && s.first.size() >= 10 && born.substr(0, 10) < s.first.substr(0, 10)) s.first = born;   // an older day (same day: the action's time)
        }
        std::sort(subjects.begin(), subjects.end(), [](const Subject& a, const Subject& b) { return a.first != b.first ? a.first > b.first : a.firstId > b.firstId; });   // newest first, by when it started
        groupedKey = gk;
    }

    ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "Ιστορικό ενεργειών");
    ImGui::SameLine(); ImGui::TextDisabled("κάθε χρέωση, σύμβαση, κοινόχρηστο: πώς είναι τώρα, τι έγινε από την αρχή, και διόρθωση");
    if (DrawDateRange("storydates", from, to, true)) pages = 1;
    ImGui::SameLine(); ImGui::TextDisabled("%d ενέργειες (%d αλλαγές εγγραφών)", (int)actions.size(), (int)rows.size());

    int counts[3] = { 0, 0, 0 }; for (auto& x : subjects) counts[x.cat]++;
    static std::string selected[3];
    static const char* names[3] = { "Υπηρεσίες", "Διαχείριση", "Συμβάσεις" };
    static const char* hints[3] = {
        "Χρεώσεις πελατών με το κόστος τους, εισπράξεις, πληρωμές συνεργατών, πελάτες, υπηρεσίες, πακέτα, προσφορές, αποθήκη.",
        "Κοινόχρηστα και μηνιαία έξοδα (μερίδια ενοίκων, ό,τι δόθηκε σε συνεργάτες), το αποθεματικό, ένοικοι, διαμερίσματα.",
        "Συμβάσεις: οι μήνες τους, τι πληρώθηκε και τι μένει, και διόρθωση τιμής ενός ή όλων των επόμενων μηνών." };
    if (ImGui::BeginTabBar("##storytabs")) {
        for (int cat = 0; cat < 3; cat++) {
            const std::string t = std::string(names[cat]) + " (" + std::to_string(counts[cat]) + ")###st" + std::to_string(cat);
            if (!ImGui::BeginTabItem(t.c_str())) continue;
            ImGui::TextDisabled("%s", hints[cat]);
            const float avail = ImGui::GetContentRegionAvail().x, leftW = std::floor(avail * 0.42f);
            ImGui::BeginChild(("##storylist" + std::to_string(cat)).c_str(), ImVec2(leftW, 0), ImGuiChildFlags_None);
            {
                static ListView lvs[3]; ListView& lv = lvs[cat];
                static const ListColDef cols[4] = { LC("Ξεκίνησε"), LC("Τι"), LC("Αλλαγές"), LC("Τελευταία αλλαγή") };
                struct Row { const Subject* s; };
                std::vector<Row> list;
                for (auto& x : subjects) if (x.cat == cat) list.push_back({ &x });
                auto text = [](const Row& r, int c) -> std::string {
                    switch (c) { case 0: return ShowDate(r.s->first); case 1: return r.s->title; case 2: return std::to_string(r.s->acts.size()); default: return ShowDate(r.s->last); } };
                std::string& sel = selected[cat];
                DrawMiniList(cat == 0 ? "story_services" : cat == 1 ? "story_manage" : "story_contracts", lv, cols, 4, list, text,
                    [&](const Row& r, int c) {
                        if (c == 1) { if (r.s->key == sel) ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "%s", ShowDate(r.s->title).c_str()); else CellText(r.s->title.c_str());
                                      UI_NOTE(r.s->title.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax()); }
                        else if (c == 2 && r.s->acts.size() > 1) ImGui::TextColored(kColOwed, "%d", (int)r.s->acts.size());
                        else CellText(text(r, c).c_str()); },
                    [&](const Row& r) { sel = r.s->key; });
                if (ImGui::Button("Παλαιότερες ενέργειες ►")) pages++;
            }
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild(("##storydetail" + std::to_string(cat)).c_str(), ImVec2(0, 0), ImGuiChildFlags_Border);
            const Subject* s = nullptr; for (auto& x : subjects) if (x.key == selected[cat] && x.cat == cat) s = &x;
            if (!s) ImGui::TextDisabled("Κλικ σε κάτι αριστερά: πώς είναι τώρα, όλο του το ιστορικό, και η διόρθωσή του.");
            else DrawSubject(*s);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Επιστροφή")) { DrawGoBack(actions, pages); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
}
