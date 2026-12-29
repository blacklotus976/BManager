// Συνεργάτες: partners, their jobs and documents, a partner's card.
#include "Validate.h"
#include "Ui.h"
#include "Settle.h"
// The partner is only a tag now: the services tied to him, and every charge of them (what the client was charged and paid).
// We owe him nothing here; what he gets will come from the Εκκαθάριση later.
/* (the first try, by the services tied to him; replaced by the charges that name him)
[[maybe_unused]] static void DrawPartnerTaggedJobs(int pid) {
    struct D { std::vector<std::string> svcs; std::vector<DataConn::ClientChargeRow> rows; };
    static std::map<int, Cached<D>> cache;
    const D& d = cache[pid].get(std::to_string((long long)g_app.conn->dataVersion()), [&] {
        D x;
        for (auto& sv : g_app.services) if (g_app.conn->getServicePartner(sv.id) == pid) {
            x.svcs.push_back(sv.label);
            for (auto& r : g_app.conn->entityCharges(sv.id, -1, "", "", true)) x.rows.push_back(r);
        }
        std::sort(x.rows.begin(), x.rows.end(), [](const auto& a, const auto& b) { return a.date > b.date; });
        return x; });
    if (d.svcs.empty()) { ImGui::TextDisabled("Καμία υπηρεσία δεν είναι δεμένη με αυτόν τον συνεργάτη. Ορίζεται στην υπηρεσία («Συνεργάτης»)."); return; }
    std::string list; for (auto& x : d.svcs) list += (list.empty() ? "" : ", ") + x;
    ImGui::TextWrapped("Υπηρεσίες του: %s", list.c_str());
    ImGui::TextDisabled("%d χρεώσεις. Δεν του οφείλουμε τίποτα από εδώ· ό,τι του αναλογεί θα βγαίνει από την εκκαθάριση.", (int)d.rows.size());
    static std::map<int, ListView> lg;
    static const ListColDef cols[5] = { LC("Ημ/νία"), LC("Πελάτης"), LC("Υπηρεσία"), LC("Χρεώθηκε"), LC("Πλήρωσε ο πελάτης") };
    auto text = [](const DataConn::ClientChargeRow& r, int c) -> std::string {
        switch (c) { case 0: return DateGr(r.date); case 1: return r.client; case 2: return r.service; case 3: return Eur(r.due); default: return Eur(r.paid); } };
    auto num = [](const DataConn::ClientChargeRow& r, int c) -> double { return c == 3 ? r.due : c == 4 ? r.paid : std::nan(""); };
    lg[pid].Numbers({ {3, LN_MONEY, true}, {4, LN_MONEY, true} });
    DrawMiniListN("ptagged", lg[pid], cols, 5, d.rows, text, [&](const DataConn::ClientChargeRow& r, int c) { CellText(text(r, c).c_str()); },
                  [](const DataConn::ClientChargeRow& r) { if (r.charge_id > 0) OpenPaymentView(r.charge_id); }, num);
}

*/
// The partner is a tag now: the charges that name him (what he took part in). We owe him nothing from them.
static void DrawPartnerTagged(int pid, bool stats) {
    static std::map<int, std::pair<std::string, std::string>> ranges;
    auto& rg = ranges[pid];
    DrawDateRange(("ptg" + std::to_string(pid) + (stats ? "s" : "m")).c_str(), rg.first, rg.second);
    static std::map<int, Cached<std::vector<DataConn::ClientChargeRow>>> cache;
    const auto& rows = cache[pid].get(rg.first + "|" + rg.second + "|" + std::to_string((long long)g_app.conn->dataVersion()),
                                      [&] { return g_app.conn->partnerTaggedCharges(pid, rg.first, rg.second); });
    if (rows.empty()) { ImGui::TextDisabled("Καμία χρέωση δεν τον αναφέρει σε αυτό το διάστημα. Ο συνεργάτης ορίζεται σε κάθε χρέωση (ξεκινά από τον προτεινόμενο της υπηρεσίας)."); return; }
    if (!stats) {          // Κινήσεις: every charge he took part in
        ImGui::TextDisabled("%d χρεώσεις όπου συμμετείχε. Κλικ σε γραμμή: η χρέωση.", (int)rows.size());
        static std::map<int, ListView> lg;
        static const ListColDef cols[7] = { LC("Ημ/νία"), LC("Πελάτης"), LC("Υπηρεσία"), LC("Από"), LC("Πακέτο / σύμβαση"), LC("Χρεώθηκε"), LC("Πλήρωσε ο πελάτης") };
        auto text = [](const DataConn::ClientChargeRow& r, int c) -> std::string {
            switch (c) { case 0: return DateGr(r.date); case 1: return r.client; case 2: return r.service; case 3: return r.from; case 4: return r.fromName; case 5: return Eur(r.due); default: return Eur(r.paid); } };
        auto num = [](const DataConn::ClientChargeRow& r, int c) -> double { return c == 5 ? r.due : c == 6 ? r.paid : std::nan(""); };
        lg[pid].Numbers({ {5, LN_MONEY, true}, {6, LN_MONEY, true} });
        DrawMiniListN("ptmoves", lg[pid], cols, 7, rows, text, [&](const DataConn::ClientChargeRow& r, int c) {
                if (c == 4 && r.fromName.empty()) ImGui::TextDisabled("—"); else CellText(text(r, c).c_str()); },
            [](const DataConn::ClientChargeRow& r) { if (r.charge_id > 0) OpenPaymentView(r.charge_id); }, num);
        return;
    }
    // Στατιστικά: how often he appears, by service and by month
    struct N { std::string name; int n = 0; long long due = 0; };
    std::map<std::string, N> bySvc, byMonth; std::set<std::string> clients;
    for (auto& r : rows) { auto& a = bySvc[r.service]; a.name = r.service; a.n++; a.due += ToCents(r.due);
                           const std::string m = r.date.size() >= 7 ? r.date.substr(0, 7) : r.date; auto& b = byMonth[m]; b.name = m; b.n++; b.due += ToCents(r.due); clients.insert(r.client); }
    if (ImGui::BeginTable("ptstattiles", 3, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn(); StatTile("Χρεώσεις όπου συμμετείχε", std::to_string(rows.size()), kColLink, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
        ImGui::TableNextColumn(); StatTile("Υπηρεσίες", std::to_string(bySvc.size()), kColLink, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
        ImGui::TableNextColumn(); StatTile("Πελάτες", std::to_string(clients.size()), kColLink, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
        ImGui::EndTable();
    }
    auto list = [&](const char* id, const char* first, std::map<std::string, N>& m, bool newestFirst) {
        std::vector<N> v; for (auto& [k, x] : m) v.push_back(x);
        if (newestFirst) std::reverse(v.begin(), v.end()); else std::sort(v.begin(), v.end(), [](const N& a, const N& b) { return a.n > b.n; });
        static std::map<std::string, ListView> g;
        const ListColDef cols[3] = { LC(first), LC("Φορές"), LC("Χρεώθηκε") };
        auto text = [newestFirst](const N& x, int c) -> std::string {
            if (c == 0) { if (!newestFirst) return x.name; return x.name.size() == 7 ? x.name.substr(5, 2) + "." + x.name.substr(0, 4) : x.name; }
            return c == 1 ? std::to_string(x.n) : Eur(FromCents(x.due)); };
        auto num = [](const N& x, int c) -> double { return c == 1 ? (double)x.n : c == 2 ? FromCents(x.due) : std::nan(""); };
        g[id].Numbers({ {1, LN_INT, true}, {2, LN_MONEY, true} });
        DrawMiniListN(id, g[id], cols, 3, v, text, [&](const N& x, int c) { CellText(text(x, c).c_str()); }, [](const N&) {}, num);
    };
    ImGui::Spacing(); SectionTitle("Ανά υπηρεσία"); list(("ptsvc" + std::to_string(pid)).c_str(), "Υπηρεσία", bySvc, false);
    ImGui::Spacing(); SectionTitle("Ανά μήνα"); list(("ptmon" + std::to_string(pid)).c_str(), "Μήνας", byMonth, true);
}

static void DrawPartnerOpenOwings(int pid) {
    static std::map<int, Cached<std::vector<DataConn::PartnerJob>>> cache;
    const auto& rows = cache[pid].get("", [&] {
        auto v = g_app.conn->partnerJobs(pid, "", "", SortSpec{}, 0, 1000000, 0, true);
        std::sort(v.begin(), v.end(), [](const DataConn::PartnerJob& a, const DataConn::PartnerJob& b) { return a.date < b.date; });
        return v; });
    long long tot = 0; for (auto& j : rows) tot += ToCents(j.balance);
    const std::string head = rows.empty() ? std::string("Του χρωστάμε: τίποτα###ptowe")
        : "Του χρωστάμε (όλες οι ημερομηνίες): " + std::to_string(rows.size()) + (rows.size() == 1 ? " κόστος · " : " κόστη · ") + Eur(FromCents(tot)) + "###ptowe";
    ImGui::PushStyleColor(ImGuiCol_Text, rows.empty() ? kColIn : kColWeOwe);
    ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    const bool open = ImGui::CollapsingHeader(head.c_str());
    ImGui::PopStyleColor();
    if (!open || rows.empty()) return;
    ImGui::TextDisabled((kReceipts ? "«Πληρωμή» σε μία γραμμή: όλο ή μέρος, με το τιμολόγιο ή την απόδειξή του" : "«Πληρωμή» σε μία γραμμή: όλο ή μέρος"));
    enum { PO_DATE, PO_WHAT, PO_FOR, PO_COST, PO_PAID, PO_LEFT, PO_ACT, PO_N };
    static const ListColDef cols[PO_N] = { LC("Ημ/νία"), LC("Τι"), LC("Για (πελάτη / πολυκατοικία)"), LC("Κόστος"), LC("Πληρώσαμε"), LC("Χρωστάμε"), LCA };
    static std::map<int, ListView> grids;
    auto text = [](const DataConn::PartnerJob& j, int c) -> std::string {
        switch (c) { case PO_DATE: return DateGr(j.date); case PO_WHAT: return j.service; case PO_FOR: return j.jointLabel.empty() ? j.client : j.jointLabel;
                     case PO_COST: return Eur(j.amount); case PO_PAID: return Eur(j.paid); case PO_LEFT: return Eur(j.balance); default: return ""; } };
    auto text_num_ptopenowe = [&](const DataConn::PartnerJob& j, int c) -> double {
        switch (c) { case PO_DATE: return std::nan(""); case PO_WHAT: return std::nan(""); case PO_FOR: return std::nan("");
                     case PO_COST: return (double)(j.amount); case PO_PAID: return (double)(j.paid); case PO_LEFT: return (double)(j.balance); default: return std::nan(""); }  return std::nan(""); };
    grids[pid].Numbers({ {PO_COST, LN_MONEY, true}, {PO_PAID, LN_MONEY, false}, {PO_LEFT, LN_MONEY, false} });
    DrawMiniListN("ptopenowe", grids[pid], cols, PO_N, rows, text, [&](const DataConn::PartnerJob& j, int c) {
        if (c == PO_ACT) { if (ImGui::SmallButton("Πληρωμή")) OpenPayOut(j); ImGui::SameLine(); if (ImGui::SmallButton("Προβολή")) OpenPaymentView(j.charge_id); }
        else if (c == PO_LEFT) ImGui::TextColored(kColWeOwe, "%s", text(j, c).c_str());
        else if (c == PO_PAID) { if (ToCents(j.paid) > 0) ImGui::TextColored(kColOut, "%s", text(j, c).c_str()); else ImGui::TextDisabled("—"); }
        else CellText(text(j, c).c_str()); }, [](const DataConn::PartnerJob& j) { OpenPaymentView(j.charge_id); }, text_num_ptopenowe);
    ImGui::Spacing();
}

// part 1 what we owe him, 2 his jobs (one list), 3 the statistics; 0 all of them
static void DrawPartnerAnalysis(int pid, int part = 0) {
    static std::map<int, std::pair<std::string, std::string>> range; auto& rg = range[pid];
    static std::map<int, ListView> grids;
    ImGui::PushID(pid);
    if (kWeOwePartners && (part == 0 || part == 1)) DrawPartnerOpenOwings(pid);      // (what we owe him: out of the screen for now)
    if (part == 1) { ImGui::PopID(); return; }
    DrawDateRange(("pan" + std::to_string(pid)).c_str(), rg.first, rg.second);
    struct Data { std::vector<DataConn::PartnerJob> jobs; std::vector<DataConn::ClientChargeRow> rows; };
    static std::map<int, Cached<Data>> cache;
    const Data& d = cache[pid].get(rg.first + "|" + rg.second, [&] {
        Data x; x.jobs = g_app.conn->partnerJobs(pid, rg.first, rg.second, SortSpec{}, 0, 100000, 0);
        for (auto& j : x.jobs) { DataConn::ClientChargeRow r; r.charge_id = j.charge_id; r.date = j.date; r.service = j.service; r.client = j.client; r.due = j.amount; r.paid = j.paid; r.balance = j.balance; x.rows.push_back(r); }
        return x; });
    long long cost = 0, paid = 0, owe = 0; for (auto& j : d.jobs) { cost += ToCents(j.amount); paid += ToCents(j.paid); owe += ToCents(j.balance); }
    if (part == 0 || part == 3) {
    ImGui::Spacing();
    if (ImGui::BeginTable("pantiles", kWeOwePartners ? 4 : 1, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableNextRow();
        struct Tl { const char* l; std::string v; ImVec4 c; };
        const Tl tl[4] = { { "Μας χρέωσε", Eur(FromCents(cost)), kColOut }, { "Πληρώσαμε", Eur(FromCents(paid)), kColIn }, { "Οφείλουμε", Eur(FromCents(owe)), owe > 0 ? kColWeOwe : kColMuted },
                           { "Δουλειές", std::to_string(d.jobs.size()), kColLink } };
        for (int k = kWeOwePartners ? 0 : 3; k < 4; k++) { ImGui::TableNextColumn(); ImGui::PushID(k); StatTile(tl[k].l, tl[k].v, tl[k].c, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70)); ImGui::PopID(); }
        ImGui::EndTable();
    }
    ImGui::Spacing();
    DrawLineGraphs("plg", d.rows, rg.first, rg.second, true);
    ImGui::Spacing();
    }
    if (part == 3) { ImGui::PopID(); return; }
    // how each cost line came to be owed: put on the books when the client was charged (άμεση), or by an Εκκαθάριση later
    static std::map<int, Cached<std::map<int, std::pair<int, std::string>>>> setc;
    const auto& settled = setc[pid].get(std::to_string((int)(ImGui::GetTime() / 3.0)), [&] { return g_app.conn->settledCostLines(pid); });
    auto how = [&settled](const DataConn::PartnerJob& j) -> std::string {
        auto it = settled.find(j.charge_id);
        return it == settled.end() ? std::string("Άμεση χρέωση") : "Εκκαθάριση #" + std::to_string(it->second.first) + " · " + DateGr(it->second.second); };
    static const ListColDef cols[8] = { LC("Ημ/νία"), LC("Πελάτης"), LC("Υπηρεσία"), LC("Είδος"), LC("Κόστος"), LC("Πληρώσαμε"), LC("Οφείλουμε"), LC("Τρόπος") };
    auto text = [&how](const DataConn::PartnerJob& j, int c) -> std::string {
        if (c == 7) return how(j);
        switch (c) { case 0: return DateGr(j.date); case 1: return j.client; case 2: return j.service; case 3: return j.kind == "joint" ? "κοινόχρηστο" : j.kind == "package" ? "πακέτο" : "υπηρεσία";
                     case 4: return Eur(j.amount); case 5: return Eur(j.paid); default: return Eur(j.balance); } };
    auto cell = [&](const DataConn::PartnerJob& j, int c) {
        const std::string s = text(j, c);
        if (c == 4) ImGui::TextColored(kColOut, "%s", ShowDate(s).c_str()); else if (c == 5) ImGui::TextColored(kColIn, "%s", ShowDate(s).c_str());
        else if (c == 6) { if (j.balance > 0.005) ImGui::TextColored(kColWeOwe, "%s", ShowDate(s).c_str()); else ImGui::TextDisabled("%s", ShowDate(s).c_str()); }
        else if (c == 7) { const bool st = s.rfind("Εκκαθάριση", 0) == 0; ImGui::TextColored(st ? ImVec4(0.75f, 0.65f, 1.0f, 1) : ImVec4(0.55f, 0.80f, 0.95f, 1), "%s", ShowDate(s).c_str());
                           if (ImGui::IsItemHovered()) ImGui::SetTooltip(st ? "Το κόστος γράφτηκε με την εκκαθάριση, αφού πλήρωσε ο πελάτης (λεπτομέρειες: «Ιστορικό εκκαθαρίσεων»)."
                                                                           : "Το κόστος γράφτηκε απευθείας μαζί με τη χρέωση του πελάτη: οφείλεται από τότε."); }
        else CellText(s.c_str()); };
    ImGui::TextDisabled("Κλικ σε γραμμή: ανοίγει η χρέωση του κόστους με τις πληρωμές της.");
    auto text_num_partnerjobs = [&](const DataConn::PartnerJob& j, int c) -> double {
        switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return std::nan(""); case 3: return std::nan("");
                     case 4: return (double)(j.amount); case 5: return (double)(j.paid); default: return std::nan(""); }  return std::nan(""); };
    grids[pid].Numbers({ {4, LN_MONEY, true}, {5, LN_MONEY, false} });
    DrawMiniListN("partnerjobs", grids[pid], cols, 8, d.jobs, text, cell, [](const DataConn::PartnerJob& j) { OpenPaymentView(j.charge_id); }, text_num_partnerjobs);
    ImGui::PopID();
}

// =====================================================================================================
// ΣΥΝΕΡΓΑΤΕΣ -- the people who do jobs for us (plumber, electrician, cleaner...). The list shows each partner with
// what we paid / owe them; under it the most recent jobs; a click opens the partner's profile with every cost line
// paid to them (open it to get back to the charge it belongs to; hover to see its payments).
// =====================================================================================================
static int g_partnerProfileId = 0;          // 0 = none open, -1 = the #-1 (no partner) line
static bool g_partnerEditOpen = false;
static Partner g_partnerEdit;
static TextBuf pe_name, pe_trade, pe_phone, pe_email, pe_afm, pe_notes;
static int g_partnerRemoveId = -1; static std::string g_partnerRemoveName;

static TextBuf pe_iban; static std::vector<ExtraRow> pe_extra;
static void OpenPartnerEdit(const Partner* p) {
    g_partnerEdit = p ? g_app.conn->getPartner(p->id) : Partner{};       // all its details, whatever list it was opened from
    pe_iban.set(g_partnerEdit.iban); pe_extra.clear();
    for (auto& [k, x] : ExtraFromJson(g_partnerEdit.extra_json)) { pe_extra.emplace_back(); pe_extra.back().k.set(k); pe_extra.back().v.set(x); }
    pe_name.set(g_partnerEdit.name); pe_trade.set(g_partnerEdit.trade); pe_phone.set(g_partnerEdit.phone);
    pe_email.set(g_partnerEdit.email); pe_afm.set(g_partnerEdit.afm); pe_notes.set(g_partnerEdit.notes);
    g_partnerEditOpen = true;
}

static void DrawPartnerDialogs() {
    if (g_partnerEditOpen) { ImGui::OpenPopup("Συνεργάτης"); g_partnerEditOpen = false; }
    if (BeginModalFit("Συνεργάτης", nullptr, ImGuiWindowFlags_None)) {
        // the same rules as the list's first row: what is wrong shows in red beside the field, and Save waits until it is right
        std::string formErr;
        auto field = [&](const char* label, const char* id, TextBuf& b, float w = 360.0f, const std::string& err = "") {
            ImGui::AlignTextToFramePadding(); CellText(label); ImGui::SameLine(110);
            ImGui::SetNextItemWidth(w);
            if (!strcmp(id, "##pp") || !strcmp(id, "##pa")) UiInputNumber(id, b.data, sizeof(b.data)); else UiInputText(id, b.data, sizeof(b.data));   // digits: no marks
            if (!err.empty()) { ImGui::SameLine(); ImGui::TextColored(ImVec4(0.9f, 0.3f, 0.3f, 1), "%s", ShowDate(err).c_str()); if (formErr.empty()) formErr = err; }
        };
        std::string nameErr = VTrim(pe_name.str()).empty() ? "Υποχρεωτικό." : CheckLength(pe_name.str(), 120);
        if (nameErr.empty()) {
            static long long ver = -1; static std::vector<Partner> all;                 // every partner, read again only when the data changes
            if (ver != (long long)g_app.conn->dataVersion()) { ver = (long long)g_app.conn->dataVersion(); all = g_app.conn->pagePartners("", false, SortSpec{}, 0, 1000000); }
            for (auto& o : all) if (o.id != g_partnerEdit.id && FoldGreek(o.name) == FoldGreek(VTrim(pe_name.str()))) { nameErr = "Υπάρχει ήδη συνεργάτης «" + o.name + "»."; break; }
        }
        field("Όνομα:", "##pn", pe_name, 360.0f, nameErr); field("Ειδικότητα:", "##pt", pe_trade, 360.0f, CheckLength(pe_trade.str(), 80));
        field("Τηλέφωνο:", "##pp", pe_phone, 360.0f, CheckPhone(pe_phone.str()));
        field("Email:", "##pe", pe_email, 360.0f, CheckEmail(pe_email.str())); field("ΑΦΜ:", "##pa", pe_afm, 160.0f, CheckAfm(pe_afm.str()));
        field("IBAN:", "##pib", pe_iban, 360.0f, CheckIban(pe_iban.str()));
        ImGui::AlignTextToFramePadding(); CellText("Σημειώσεις:"); ImGui::SameLine(110);
        UiInputTextMultiline("##pno", pe_notes.data, sizeof(pe_notes.data), ImVec2(360, 70));
        ImGui::TextDisabled("Επιπλέον στοιχεία");
        for (size_t i = 0; i < pe_extra.size(); ) {
            ImGui::PushID((int)i);
            ImGui::SetNextItemWidth(150); UiInputTextWithHint("##xk", "όνομα", pe_extra[i].k.data, sizeof(pe_extra[i].k.data)); ImGui::SameLine();
            ImGui::SetNextItemWidth(220); UiInputTextWithHint("##xv", "τιμή", pe_extra[i].v.data, sizeof(pe_extra[i].v.data)); ImGui::SameLine();
            const bool gone = ImGui::SmallButton("x");
            ImGui::PopID();
            if (gone) pe_extra.erase(pe_extra.begin() + i); else i++;
        }
        if (ImGui::SmallButton("+ Προσθήκη στοιχείου")) pe_extra.emplace_back();
        static std::string saveErr;                     // why the database refused the last save (it used to show nothing)
        if (!saveErr.empty()) ImGui::TextColored(ImVec4(0.9f, 0.3f, 0.3f, 1), "%s", saveErr.c_str());
        ImGui::BeginDisabled(!formErr.empty());
        const bool save = FormButton("Αποθήκευση", ImVec2(150, 0));
        ImGui::EndDisabled();
        if (!formErr.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Διορθώστε πρώτα: %s", formErr.c_str());
        if (save) {
            Partner p = g_partnerEdit; p.name = pe_name.str(); p.trade = pe_trade.str(); p.phone = pe_phone.str();
            p.email = pe_email.str(); p.afm = pe_afm.str(); p.notes = pe_notes.str(); p.iban = pe_iban.str();
            { ExtraList xl; for (auto& r : pe_extra) xl.push_back({r.k.str(), r.v.str()}); p.extra_json = ExtraToJson(xl); }
            if (g_app.conn->savePartner(p) > 0) { g_app.reloadGen++; saveErr.clear(); ImGui::CloseCurrentPopup(); }
            else { saveErr = g_app.conn->takeLastError(); if (saveErr.empty()) saveErr = "Η αποθήκευση δεν έγινε."; }
        }
        ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) { saveErr.clear(); ImGui::CloseCurrentPopup(); }
        if (g_partnerEdit.id > 0) {
            const int id = g_partnerEdit.id;
            DeleteButtonBottomRight("Διαγραφή συνεργάτη", "Συνεργάτης", g_partnerEdit.name, nullptr, [id]() -> std::string {
                if (!g_app.conn->removePartner(id)) return g_app.conn->takeLastError();
                g_app.reloadGen++; if (g_partnerProfileId == id) g_partnerProfileId = 0; return ""; }, nullptr);
        }
        ImGui::EndPopup();
    }
    if (g_partnerRemoveId > 0) { ImGui::OpenPopup("Διαγραφή συνεργάτη"); }
    if (BeginModalFit("Διαγραφή συνεργάτη", nullptr, ImGuiWindowFlags_None)) {
        ImGui::Text("Διαγραφή του συνεργάτη «%s»;", g_partnerRemoveName.c_str());
        ImGui::TextDisabled("Ο συνεργάτης κρύβεται από τις λίστες· οι δουλειές του μένουν στο ιστορικό και βρίσκεται στο Αρχείο διαγραφών (Ρυθμίσεις).");
        if (ImGui::Button("Διαγραφή", ImVec2(150, 0))) {
            g_app.conn->removePartner(g_partnerRemoveId); g_app.reloadGen++; g_partnerRemoveId = -1; ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(120, 0))) { g_partnerRemoveId = -1; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

static const char* PartnerJobKind(const DataConn::PartnerJob& j) {
    return j.kind == "joint" ? "Κοινόχρηστο" : j.kind == "package" ? "Πακέτο · χρέωση" : j.kind == "contract_package" ? "Πακέτο · σύμβαση" : j.kind == "contract_service" ? "Υπηρεσία · σύμβαση" : "Υπηρεσία · χρέωση";
}
static std::string PartnerJobStatus(const DataConn::PartnerJob& j, ImVec4& col) {
    if (j.balance > 0.005) { col = kColWeOwe; return "Οφειλούμενο " + Eur(j.balance); }
    col = kColOut; return "Πληρώθηκε";
}
// Τιμολόγια: what partners gave us for what we paid them. partnerId 0 = everybody. Files attach to the payment.
void DrawPartnerDocs(int partnerId) {
    static std::map<int, std::pair<std::string, std::string>> ranges; auto& rg = ranges[partnerId];
    DrawDateRange(("pdoc" + std::to_string(partnerId)).c_str(), rg.first, rg.second);
    static std::map<int, Cached<std::vector<DataConn::PartnerDoc>>> cache;
    const auto& rows = cache[partnerId].get(rg.first + "|" + rg.second, [&] { return g_app.conn->getPartnerDocs(partnerId, rg.first, rg.second); });
    using D = DataConn::PartnerDoc;
    long long inv = 0, rec = 0; for (auto& d : rows) (d.type == "invoice" ? inv : rec) += ToCents(d.amount);
    ImGui::Text("Τιμολόγια %s", Eur(FromCents(inv)).c_str()); ImGui::SameLine(); ImGui::Text("· Αποδείξεις %s", Eur(FromCents(rec)).c_str());
    if (rows.empty()) { ImGui::TextDisabled("Κανένα παραστατικό. Καταχωρίζεται όταν πληρώνετε συνεργάτη («Πληρωμή» στα κόστη μας)."); return; }
    static std::map<int, ListView> gs; static const ListColDef cols[8] = { LC("Τύπος"), LC("Αριθμός"), LC("Ημ/νία"), LC("Συνεργάτης"), LC("Για"), LC("Ποσό"), LC("Πληρώθηκε"), LC("Τρόπος") };
    auto text = [](const D& d, int c) -> std::string { switch (c) { case 0: return d.type == "invoice" ? "Τιμολόγιο" : "Απόδειξη"; case 1: return d.number; case 2: return DateGr(d.date); case 3: return d.partner; case 4: return d.what; case 5: return Eur(d.amount); case 6: return DateGr(d.pay_date); default: return ReceiptMethodName(d.method); } };
    static int openPay = -1;
    auto text_num_pdocs = [&](const D& d, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return std::nan(""); case 3: return std::nan(""); case 4: return std::nan(""); case 5: return (double)(d.amount); case 6: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
    gs[partnerId].Numbers({ {5, LN_MONEY, true} });
    DrawMiniListN("pdocs", gs[partnerId], cols, 8, rows, text, [&](const D& d, int c) { CellText(text(d, c).c_str()); }, [](const D& d) { openPay = d.payment_id; }, text_num_pdocs);
    if (openPay > 0) { SectionTitle("Αρχεία παραστατικού"); DrawAttachmentsPanel("payment", openPay); }
}

static const ListColDef kPartnerJobCols[PJ_COUNT] = {
    { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },         { "Συνεργάτης", ImGuiTableColumnFlags_WidthFixed, 190.0f, true },
    { "Υπηρεσία", ImGuiTableColumnFlags_WidthFixed, 240.0f, true },        { "Για", ImGuiTableColumnFlags_WidthFixed, 260.0f, true },
    { "Ποσό", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },            { "Πληρωμένο", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },
    { "Κατάσταση", ImGuiTableColumnFlags_WidthFixed, 150.0f, true },       { "Είδος", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },
    { "", ImGuiTableColumnFlags_WidthFixed, 170.0f, false } };
SortSpec PartnerJobSort(const SortSpec& s) {           // the SQL's own column numbers (0 date .. 7 kind)
    return MapSort(s, {{PJ_DATE, 0}, {PJ_PARTNER, 1}, {PJ_SERVICE, 2}, {PJ_FOR, 3}, {PJ_AMOUNT, 4}, {PJ_PAID, 5}, {PJ_STATUS, 6}, {PJ_KIND, 7}});
}

// what each column of a cost line (partner job) shows: sorting, filters, Excel
std::string PartnerJobText(const DataConn::PartnerJob& j, int c) {
    ImVec4 col;
    switch (c) { case PJ_DATE: return DateGr(j.date); case PJ_PARTNER: return j.partner; case PJ_SERVICE: return j.service; case PJ_FOR: return j.jointOpId > 0 ? "Κοινόχρηστο: " + j.jointLabel : j.client;
                 case PJ_AMOUNT: return Eur(j.amount); case PJ_PAID: return Eur(j.paid); case PJ_STATUS: return PartnerJobStatus(j, col); case PJ_KIND: return PartnerJobKind(j); default: return ""; }
}
// The cost lines paid to partners, with the payments of a line shown while hovering it. showPartner: the recent-actions
// table (all partners) shows who was paid; the profile of one partner hides that column and shows how much was paid.
void DrawPartnerJobsTable(const char* id, const std::vector<DataConn::PartnerJob>& jobs, bool showPartner, float height, ListView& g) {
    if (g.order.empty()) { for (int i = 0; i < PJ_COUNT; i++) g.order.push_back(i); }
    g.Numbers({ {PJ_AMOUNT, LN_MONEY, true}, {PJ_PAID, LN_MONEY, false} });
    if (!g.Begin(std::string("partner_jobs.") + id, id, kPartnerJobCols, PJ_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                                         ImGuiTableFlags_Resizable | ImGuiTableFlags_Hideable, ImVec2(0, height))) return;
    ImGui::TableSetColumnEnabled(g.Pos(showPartner ? PJ_PAID : PJ_PARTNER), false);
    auto P = [&](int c) { return g.Pos(c); };
    for (auto& j : jobs) {
        ImGui::PushID(j.charge_id); g.Row();
        auto tip = [&] {      // hovering a cell of the row: the payments made for this cost line
            if (!ImGui::IsItemHovered()) return;
            auto money = g_app.conn->getMoneyForCharge(j.charge_id);
            ImGui::BeginTooltip();
            CellText(j.service.c_str());
            if (!j.notes.empty()) ImGui::TextDisabled("%s", ShowDate(j.notes).c_str());
            ImGui::Separator();
            if (money.empty()) ImGui::TextDisabled("Καμία πληρωμή ακόμα.");
            for (auto& m : money) ImGui::Text("%s · %s · %s", DateGr(m.pay_date).c_str(), ReceiptMethodName(m.method).c_str(), Eur(m.allocated > 0 ? m.allocated : m.amount).c_str());
            ImGui::EndTooltip();
        };
        std::string who = j.jointOpId > 0 ? "Κοινόχρηστο: " + j.jointLabel : (j.client.empty() ? std::string("—") : j.client);
        ImGui::TableSetColumnIndex(P(PJ_DATE)); CellText(DateGr(j.date).c_str()); tip();
        if (showPartner) { ImGui::TableSetColumnIndex(P(PJ_PARTNER)); CellText(j.partner.c_str()); tip(); }
        ImGui::TableSetColumnIndex(P(PJ_SERVICE)); CellText(j.service.c_str()); tip();
        ImGui::TableSetColumnIndex(P(PJ_FOR)); CellText(who.c_str()); tip();
        ImGui::TableSetColumnIndex(P(PJ_AMOUNT)); CellText(Eur(j.amount).c_str());
        if (!showPartner) { ImGui::TableSetColumnIndex(P(PJ_PAID)); ImGui::TextColored(kColOut, "%s", Eur(j.paid).c_str()); }
        ImGui::TableSetColumnIndex(P(PJ_STATUS)); { ImVec4 c; std::string s = PartnerJobStatus(j, c); ImGui::TextColored(c, "%s", ShowDate(s).c_str()); }
        ImGui::TableSetColumnIndex(P(PJ_KIND));
        ImGui::TextColored(j.kind == "joint" ? ImVec4(0.95f, 0.75f, 0.30f, 1) : j.kind.rfind("contract", 0) == 0 ? ImVec4(0.75f, 0.65f, 1.0f, 1) : ImVec4(0.55f, 0.80f, 0.95f, 1), "%s", PartnerJobKind(j));
        ImGui::TableSetColumnIndex(P(PJ_ACT));
        // the window of that specific charge (joint, normal or package) with its owings and the payment resolution
        if (ImGui::SmallButton("Άνοιγμα")) { if (j.jointOpId > 0) OpenJointView(j.jointOpId); else OpenPaymentView(j.charge_id); }
        if (kWeOwePartners && j.balance > 0.005) { ImGui::SameLine(); if (ImGui::SmallButton("Πληρωμή")) OpenPayOut(j); }      // we owe it: pay (all or part) now
        ImGui::PopID();
    }
    g.End();
}

// One distinct list of a partner's jobs (kind 1 = for the clients' own services and packages, 2 = for joint charges), as a model:
// every sort key and page change fetches that page again. partnerId 0 = every partner.
void DrawPartnerJobsModel(const char* id, int partnerId, int kind, const std::string& from, const std::string& to, ListModel<DataConn::PartnerJob>& m, bool showPartner, float height) {
    m.Init(PJ_COUNT, {{PJ_DATE, false}}, 20);
    m.g.DrawClearFilters();
    const auto& pg = m.LoadT(std::to_string(partnerId) + "|" + std::to_string(kind) + "|" + from + "|" + to,
        [&](const SortSpec& s, int off, int lim) { return g_app.conn->partnerJobs(partnerId, from, to, PartnerJobSort(s), off, lim, kind); },
        [&] { return g_app.conn->countPartnerJobs(partnerId, from, to, kind); },
        PartnerJobText, PJ_COUNT);
    if (pg.count == 0) { ImGui::TextDisabled(kind == 2 ? "Καμία δουλειά σε κοινόχρηστα σε αυτή την περίοδο." : "Καμία δουλειά σε υπηρεσίες πελατών σε αυτή την περίοδο."); return; }
    m.numOf = [](const DataConn::PartnerJob& j, int c) -> double { return c == PJ_AMOUNT ? j.amount : c == PJ_PAID ? j.paid : std::nan(""); };
    m.dbTotals = [=] { const auto v = g_app.conn->sumPartnerJobs(partnerId, from, to, kind, false, false); return v.size() < 3 ? std::vector<double>{} : ListDbSums({ {PJ_AMOUNT, v[0]}, {PJ_PAID, v[1]} }); };
    DrawPartnerJobsTable(id, pg.rows, showPartner, height, m.g);
    DrawPager(m.g.pager, (std::string(id) + "pg").c_str());
}

static std::set<int> g_partnerSettings;

// ---------------------------------------------------------------------------
// Εκκαθάριση δουλειών: the jobs this partner did that were charged «χωρίς κόστος τώρα». Nothing is owed to him for them until an
// Εκκαθάριση: tick the jobs (only those the client paid in full), apply, and what we owe him goes into the books, to be paid
// as any partner cost (with his Τιμολόγιο). Each row says why it exists (on its own, a package, a contract, installments)
// and opens it. Closing an Εκκαθάριση freezes it for good.
// ---------------------------------------------------------------------------
static void DrawPartnerSettle(int pid) {
    struct St { std::set<int> sel; int cutoff = 0; bool settled = false; std::string date; std::string msg;
                int editId = -1; int ePartner = -1; TextBuf ePct, eVat; std::vector<SettleCostForm> eCosts; bool editOpen = false;
                int dedId = -1; bool dedOpen = false; std::vector<SettleCostForm> dCosts;     // the «Κρατήσεις» window of one job
                std::map<int, float> pctBuf, vatBuf; };                                         // a row's % / ΦΠΑ % while typed
    static std::map<int, St> states;
    St& st = states[pid];
    if (st.date.empty()) st.date = CurrentDateString();
    static std::map<int, Cached<std::vector<DataConn::SettleRow>>> cache;
    const auto& allRows = cache[pid].get(st.settled ? "all" : "open", [&] { return g_app.conn->settleRows(pid, st.settled); });
    // only jobs the client has paid in full (the money is here to share), unless asked; and only the chosen dates
    static std::map<int, std::pair<std::string, std::string>> dates; static std::map<int, bool> showOwed;
    auto& dr = dates[pid];
    std::vector<DataConn::SettleRow> rows;
    for (auto& r : allRows) {
        if (!showOwed[pid] && !r.fullyPaid && r.settlement_id < 0) continue;
        if (!dr.first.empty() && r.charge_date < dr.first) continue;
        if (!dr.second.empty() && r.charge_date > dr.second) continue;
        rows.push_back(r);
    }
    for (auto it = st.sel.begin(); it != st.sel.end();) {      // a selection only of rows that can still be settled
        bool keep = false; for (auto& r : rows) if (r.job_id == *it && r.fullyPaid && r.settlement_id < 0) keep = true;
        it = keep ? std::next(it) : st.sel.erase(it);
    }
    auto numsOf = [](const DataConn::SettleRow& r) { return ComputeSettle(r.gross, r.partner_pct, r.vat_rate, r.ded_before_vat, r.ded_before_split, r.ded_after_split); };
    auto dedTotal = [](const DataConn::SettleRow& r) { return r.ded_before_vat + r.ded_before_split + r.ded_after_split; };
    // a row's % or ΦΠΑ % typed in the table: saved when the field is left (the job's other terms stay as they are)
    auto saveSplit = [](int jobId, double pct, double vat) {
        DataConn::SettleTerms t = g_app.conn->getSettleTerms(jobId);
        if (t.job_id < 0) return;
        if (pct >= 0) t.partner_pct = std::clamp(pct, 0.0, 100.0);
        if (vat >= 0) t.vat_rate = std::clamp(vat, 0.0, 100.0);
        g_app.conn->setSettleTerms(t);
    };

    {   // «Πώς δουλεύει»: top right of the tab, the whole story in plain Greek
        const char* lbl = "(i) Πώς δουλεύει";
        const float w = ImGui::CalcTextSize(lbl).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), x));
        if (ImGui::Button(lbl)) ImGui::OpenPopup("Εκκαθάριση: πώς δουλεύει");
        ImGui::SetNextWindowSize(ImVec2(std::min(780.0f, ImGui::GetMainViewport()->WorkSize.x - 60.0f), std::min(680.0f, ImGui::GetMainViewport()->WorkSize.y - 60.0f)), ImGuiCond_Appearing);
        bool infoOpen = true;
        if (BeginModalFit("Εκκαθάριση: πώς δουλεύει", &infoOpen)) {
            auto H = [](const char* t) { ImGui::Spacing(); ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "%s", t); };
            auto P = [](const char* t) { ImGui::TextWrapped("%s", t); };
            H("Τι είναι η εκκαθάριση");
            P("Όταν χρεώνουμε μια υπηρεσία και η χρέωση αναφέρει συνεργάτη, δεν του χρωστάμε τίποτα εκείνη τη στιγμή. "
              "Όλο το ποσό φαίνεται προσωρινά δικό μας. Εκκαθάριση είναι η στιγμή που «κάνουμε λογαριασμό»: μοιράζουμε τα χρήματα της δουλειάς "
              "σε ΦΠΑ, μερίδιο του συνεργάτη και δικό μας κέρδος, και γράφεται τι του χρωστάμε.");
            H("Τα βήματα");
            P("1. Χρέωση υπηρεσίας με συνεργάτη (όχι «Εκκαθαρισμένη υπηρεσία») (το ποσοστό του προτείνεται από την υπηρεσία, αλλάζει).\n"
              "2. Ο πελάτης πληρώνει. Μόνο οι δουλειές που εξόφλησε πλήρως μπορούν να εκκαθαριστούν (όσες χρωστάει μένουν στην άκρη).\n"
              "3. Εδώ: επιλέγετε δουλειές, διορθώνετε ποσοστά / κρατήσεις αν χρειάζεται, και «Εφαρμογή εκκαθάρισης».\n"
              "4. Το πληρωτέο γράφεται ως κόστος μας. Τον πληρώνετε από «Χρεώσεις Πληρωμές → Πληρωμές → Συνεργάτες (κόστη μας)».\n"
              "5. Όταν όλα έχουν τελειώσει (πληρώθηκε, ήρθε το Τιμολόγιο), «Κλείσιμο οριστικά».");
            H("Τα μαθηματικά (παράδειγμα: 100 €, ΦΠΑ 24%, συνεργάτης 60%)");
            P("Μικτό: ό,τι πλήρωσε ο πελάτης, με τον ΦΠΑ μέσα = 100,00 €\n"
              "Καθαρό: 100 / 1,24 = 80,65 €  →  ΦΠΑ μέσα στην τιμή = 19,35 €\n"
              "Μερίδιο συνεργάτη: 80,65 × 60% = 48,39 €\n"
              "ΦΠΑ συνεργάτη (στο Τιμολόγιό του): 48,39 × 24% = 11,61 €\n"
              "Πληρωτέο στον συνεργάτη: 48,39 + 11,61 = 60,00 €\n"
              "Κέρδος μας (προ φόρου εισοδήματος): 80,65 − 48,39 = 32,26 €\n"
              "ΦΠΑ προς το κράτος: 19,35 − 11,61 = 7,74 €  (= 24% του δικού μας 32,26)");
            P("Έλεγχος: 60,00 στον συνεργάτη + 7,74 στο κράτος + 32,26 σε εμάς = 100,00 €. Τίποτα δεν χάνεται.");
            H("Οι κρατήσεις (υλικά, εργάτες, έξοδα)");
            P("Σε κάθε δουλειά μπορείτε να γράψετε κρατήσεις (στη χρέωση ή εδώ, στη στήλη «Κρατήσεις»). Η καθεμία έχει «πού εφαρμόζεται»:");
            P("• Πριν τη μοιρασιά (το συνηθισμένο): αφαιρείται από το καθαρό πριν μοιραστεί. Το κόστος το σηκώνουμε μαζί με τον συνεργάτη.\n"
              "   π.χ. 10 € υλικά: (80,65 − 10) × 60% = 42,39 στον συνεργάτη, 28,26 σε εμάς.\n"
              "• Μετά τη μοιρασιά: αφαιρείται μόνο από το δικό μας μέρος. Το σηκώνουμε μόνοι μας (π.χ. δικός μας εργάτης).\n"
              "   π.χ. 10 €: ο συνεργάτης παίρνει κανονικά 48,39, εμείς 32,26 − 10 = 22,26.\n"
              "• Πριν τον ΦΠΑ: αφαιρείται από το μικτό πριν βγει ο ΦΠΑ. Προσοχή: ο ΦΠΑ οφείλεται στο ποσό που πλήρωσε ο πελάτης, "
              "οπότε ρωτήστε τον λογιστή πριν τη χρησιμοποιήσετε.");
            P("Πού μπαίνει η κράτηση είναι συμφωνία με τον συνεργάτη, όχι φορολογικός κανόνας. Για την εφορία είναι έξοδα ούτως ή άλλως.");
            H("Πώς κινούνται τα χρήματα");
            P("Πριν την εκκαθάριση: ο πελάτης πληρώνει 100 € σε εμάς. Η αρχική οθόνη τα δείχνει στο «Πριν την εκκαθάριση».\n"
              "Με την εκκαθάριση: γράφεται οφειλή προς τον συνεργάτη (60 €), ο ΦΠΑ πάει στο «ΦΠΑ προς το κράτος» "
              "και το υπόλοιπο στο «Καθαρό κέρδος (προ φόρου)».\n"
              "Πληρωμή συνεργάτη: «Χρεώσεις Πληρωμές → Πληρωμές → Συνεργάτες (κόστη μας)».\n"
              "Φόρος εισοδήματος: δεν υπολογίζεται ανά δουλειά. Υπολογίζεται μία φορά τον χρόνο στο συνολικό κέρδος.");
            H("Ημερομηνία αποκοπής");
            P("Σε ποιο διάστημα (π.χ. ποιο έτος) ανήκει κάθε δουλειά για τα βιβλία: η ημερομηνία της χρέωσης ή η ημερομηνία που εξοφλήθηκε.");
            H("Συμβάσεις");
            P("Οι υπηρεσίες μιας σύμβασης γίνονται έτοιμες όλες μαζί, όταν τελειώσει: πληρώθηκε όλη, ή ακυρώθηκε και δεν οφείλεται τίποτα. Το ίδιο αν μοιραστεί σε υπηρεσίες αργότερα, ακόμα και μετά την εξόφληση. Ο κάθε συνεργάτης έχει μία γραμμή για κάθε υπηρεσία που έκανε, με το μέρος της από όσα εισπράχθηκαν. Όσα δεν έχουν συνεργάτη μένουν σε εμάς.");
            H("Προϊόντα αποθήκης");
            P("Αν η δουλειά πήρε προϊόντα, οι «Κρατήσεις» της έχουν ένα τρίγωνο με «!». Τα βρίσκετε έτοιμα στη λίστα «Προϊόντα που χρησιμοποιήθηκαν»: επιλέγετε και γράφετε το ποσό. Δεν αφαιρείται τίποτα μόνο του.");
            H("Εφαρμογή, αναίρεση και «Κλείσιμο οριστικά»");
            P("Με την εφαρμογή τα νούμερα κάθε δουλειάς «παγώνουν»: δεν αλλάζουν πια ποσοστό, κρατήσεις ή ποσό, και η χρέωση δεν διαγράφεται. "
              "«Αναίρεση»: όσο δεν έχει κλείσει και δεν έχετε πληρώσει τον συνεργάτη, η εκκαθάριση φεύγει και οι δουλειές της περιμένουν ξανά.\n"
              "Η εκκαθάριση μένει «Ανοιχτή» όσο εκκρεμεί η πληρωμή του συνεργάτη ή το Τιμολόγιό του.\n"
              "Το «Κλείσιμο οριστικά» σημαίνει «τελείωσε, τα βιβλία γι' αυτές τις δουλειές είναι καθαρά». Μετά δεν αλλάζει τίποτα ούτε στην ίδια την εκκαθάριση "
              "(σημειώσεις, ημερομηνίες). Δεν αναιρείται.");
            ImGui::Spacing(); ImGui::Separator();
            if (ImGui::Button("Κατάλαβα", ImVec2(140, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    ImGui::TextWrapped("Χρεώσεις που αναφέρουν αυτόν τον συνεργάτη και η υπηρεσία τους δεν είναι «Εκκαθαρισμένη»: δεν του χρωστάμε τίποτα γι' αυτές μέχρι την εκκαθάριση. "
                       "Επιλέξτε όσες θέλετε να εκκαθαριστούν τώρα (μόνο όσες έχει εξοφλήσει ο πελάτης) και «Εφαρμογή εκκαθάρισης».");
    DrawDateRange(("psdr" + std::to_string(pid)).c_str(), dr.first, dr.second, true);
    if (ImGui::Checkbox("Και οι εκκαθαρισμένες", &st.settled)) st.sel.clear();
    ImGui::SameLine(); ImGui::Checkbox("Και όσες δεν είναι έτοιμες", &showOwed[pid]);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Όσες χρωστάει ακόμα ο πελάτης, και οι υπηρεσίες συμβάσεων που δεν τελείωσαν.");
    ImGui::SameLine(); ImGui::TextDisabled("·"); ImGui::SameLine();
    int ready = 0; for (auto& r : rows) if (r.fullyPaid && r.settlement_id < 0) ready++;
    ImGui::BeginDisabled(ready == 0);
    if (ImGui::SmallButton(("Επιλογή όλων των έτοιμων (" + std::to_string(ready) + ")").c_str())) for (auto& r : rows) if (r.fullyPaid && r.settlement_id < 0) st.sel.insert(r.job_id);
    ImGui::EndDisabled();
    ImGui::SameLine(); if (ImGui::SmallButton("Καμία")) st.sel.clear();

    enum { SC_SEL, SC_SERVICE, SC_CLIENT, SC_KIND, SC_DATE, SC_PAIDON, SC_GROSS, SC_COSTS, SC_VATPCT, SC_VAT, SC_NET, SC_PCT, SC_PSHARE, SC_PVAT, SC_PAYABLE, SC_PROFIT, SC_STATUS, SC_ACT, SC_N };
    static const ListColDef cols[SC_N] = { { "", ImGuiTableColumnFlags_WidthFixed, 30.0f, false }, LC("Υπηρεσία"), LC("Πελάτης"), LC("Είδος"), LC("Χρέωση"), LC("Εξόφληση"),
        LC("Μικτό"), LC("Κρατήσεις"), { "ΦΠΑ %", ImGuiTableColumnFlags_WidthFixed, 72.0f, true }, LC("ΦΠΑ"), LC("Καθαρό"), { "% συν.", ImGuiTableColumnFlags_WidthFixed, 72.0f, true }, LC("Συνεργ."), LC("ΦΠΑ συν."), LC("Πληρωτέο"), LC("Κέρδος"), LC("Κατάσταση"), LCA };
    static std::map<int, ListView> grids;
    auto status = [](const DataConn::SettleRow& r) -> std::string {
        if (r.settlement_id > 0) return "Εκκαθαρίστηκε #" + std::to_string(r.settlement_id) + " (" + DateGr(r.settled_on) + ")";
        if (!r.fullyPaid && r.contract_id > 0) return "Περιμένει τη σύμβαση" + (ToCents(r.balance) > 0 ? " (μένουν " + Eur(r.balance) + ")" : std::string());
        if (r.status == "future") return "Μελλοντική";
        if (!r.fullyPaid) return "Οφείλει ο πελάτης " + Eur(r.balance);
        return "Έτοιμη";
    };
    auto text = [&](const DataConn::SettleRow& r, int c) -> std::string {
        const SettleNumbers n = numsOf(r);
        switch (c) {
            case SC_SERVICE: return r.service; case SC_CLIENT: return r.client; case SC_KIND: return r.kindLabel;
            case SC_DATE: return DateGr(r.charge_date); case SC_PAIDON: return r.fullyPaid ? DateGr(r.paid_on) : std::string();
            case SC_GROSS: return Eur(r.gross); case SC_VAT: return Eur(FromCents(n.vat)); case SC_NET: return Eur(FromCents(n.net));
            case SC_PCT: return FormatPct(r.partner_pct) + "%"; case SC_VATPCT: return FormatPct(r.vat_rate) + "%";
            case SC_COSTS: return r.costs.empty() ? std::string("—") : std::to_string(r.costs.size()) + " · " + Eur(dedTotal(r));
            case SC_PSHARE: return Eur(FromCents(n.partnerShare)); case SC_PVAT: return Eur(FromCents(n.partnerVat)); case SC_PAYABLE: return Eur(FromCents(n.payable));
            case SC_PROFIT: return Eur(FromCents(n.ourProfit)); case SC_STATUS: return status(r); default: return "";
        } };
    auto num = [&](const DataConn::SettleRow& r, int c) -> double {
        const SettleNumbers n = numsOf(r);
        switch (c) { case SC_GROSS: return r.gross; case SC_VAT: return FromCents(n.vat); case SC_NET: return FromCents(n.net);
                     case SC_COSTS: return dedTotal(r); case SC_PSHARE: return FromCents(n.partnerShare);
                     case SC_PVAT: return FromCents(n.partnerVat); case SC_PAYABLE: return FromCents(n.payable); case SC_PROFIT: return FromCents(n.ourProfit);
                     default: return std::nan(""); } };
    grids[pid].Numbers({ {SC_GROSS, LN_MONEY, 0}, {SC_VAT, LN_MONEY, 0}, {SC_NET, LN_MONEY, 0}, {SC_COSTS, LN_MONEY, 0}, {SC_PSHARE, LN_MONEY, 0},
                         {SC_PVAT, LN_MONEY, 0}, {SC_PAYABLE, LN_MONEY, 0}, {SC_PROFIT, LN_MONEY, 0} });
    if (rows.empty()) ImGui::TextDisabled("Καμία χρέωση με αυτόν τον συνεργάτη%s.", st.settled ? "" : " που περιμένει εκκαθάριση");
    else DrawMiniListN("partnersettle", grids[pid], cols, SC_N, rows, text, [&](const DataConn::SettleRow& r, int c) {
        const bool can = r.fullyPaid && r.settlement_id < 0;
        switch (c) {
            case SC_SEL: {
                if (!can) { ImGui::TextDisabled("—"); break; }
                bool on = st.sel.count(r.job_id) > 0;
                if (ImGui::Checkbox("##sel", &on)) { if (on) st.sel.insert(r.job_id); else st.sel.erase(r.job_id); }
                break; }
            case SC_SERVICE: if (LinkCell(r.service)) OpenPaymentView(r.charge_id); break;
            case SC_CLIENT: if (r.user_id > 0) { if (LinkCell(r.client)) OpenUserProfile(r.user_id); } else ImGui::TextDisabled("—"); break;
            case SC_KIND:
                if (r.kind == "contract" && r.contract_id > 0) { if (LinkCell(r.kindLabel)) OpenContractView(r.contract_id); }
                else if (r.kind == "service") ImGui::TextDisabled("%s", r.kindLabel.c_str());
                else { if (LinkCell(r.kindLabel)) OpenPaymentView(r.charge_id); }
                break;
            case SC_STATUS: {
                const std::string t = status(r);
                ImGui::TextColored(r.settlement_id > 0 ? kColMuted : can ? kColIn : kColOwed, "%s", ShowDate(t).c_str());
                break; }
            case SC_COSTS: {          // the job's deductions: click to see / change them (label, amount, where it applies)
                const std::string t = text(r, c);
                if (r.settlement_id < 0) if (const auto left = DataConn::settleOffersLeft(r.offers, r.costs); !left.empty()) {
                    DrawAttention();
                    if (ImGui::IsItemHovered()) { std::string tip = "Χρησιμοποιήθηκαν προϊόντα χωρίς κράτηση:"; for (auto& o : left) tip += "\n" + o.label; ImGui::SetTooltip("%s", tip.c_str()); }
                    ImGui::SameLine();
                }
                const bool open = r.settlement_id < 0 ? LinkCell(t == "—" ? std::string("+ κράτηση") : t) : (CellText(t.c_str()), false);
                if (!r.costs.empty() && ImGui::IsItemHovered()) {
                    std::string tip; for (auto& k : r.costs) tip += k.reason + ": " + Eur(k.amount) + " (" + kDedStageNames[k.stage == "before_vat" ? 0 : k.stage == "after_split" ? 2 : 1] + ")\n";
                    ImGui::SetTooltip("%s", ShowDate(tip).c_str());
                }
                if (open) { st.dedId = r.job_id; st.dedOpen = true; int dummyP = -1; TextBuf a, b; SettleFormFromTerms(g_app.conn->getSettleTerms(r.job_id), dummyP, a, b, st.dCosts); }
                break; }
            case SC_PCT: case SC_VATPCT: {        // typed straight in the row, until the job is settled
                if (r.settlement_id > 0) { CellText(text(r, c).c_str()); break; }
                auto& buf = c == SC_PCT ? st.pctBuf : st.vatBuf;
                const double now = c == SC_PCT ? r.partner_pct : r.vat_rate;
                const ImGuiID wid = ImGui::GetID(c == SC_PCT ? "##pctcell" : "##vatcell");
                if (ImGui::GetActiveID() != wid) buf[r.job_id] = (float)now;
                ImGui::SetNextItemWidth(64.0f);      // fixed: an input as wide as its column makes the column grow every frame
                ImGui::InputFloat(c == SC_PCT ? "##pctcell" : "##vatcell", &buf[r.job_id], 0, 0, "%.2f");
                if (ImGui::IsItemHovered()) ImGui::SetTooltip(c == SC_PCT ? "Το ποσοστό του συνεργάτη για αυτή τη δουλειά (Enter ή κλικ έξω: αποθήκευση)" : "Ο ΦΠΑ αυτής της δουλειάς (Enter ή κλικ έξω: αποθήκευση)");
                if (ImGui::IsItemDeactivatedAfterEdit() && std::fabs(buf[r.job_id] - now) > 0.0001)
                    saveSplit(r.job_id, c == SC_PCT ? buf[r.job_id] : -1.0, c == SC_VATPCT ? buf[r.job_id] : -1.0);
                break; }
            case SC_PAYABLE: ImGui::TextColored(kColWeOwe, "%s", text(r, c).c_str()); break;
            case SC_PROFIT: ImGui::TextColored(kColIn, "%s", text(r, c).c_str()); break;
            case SC_ACT:
                if (r.settlement_id < 0 && ImGui::SmallButton("Όροι")) {
                    st.editId = r.job_id; st.editOpen = true;
                    SettleFormFromTerms(g_app.conn->getSettleTerms(r.job_id), st.ePartner, st.ePct, st.eVat, st.eCosts);
                }
                break;
            default: CellText(text(r, c).c_str());
        } }, [](const DataConn::SettleRow& r) { OpenPaymentView(r.charge_id); }, num);

    // what the ticked jobs come to, and the Εκκαθάριση
    long long g = 0, v = 0, pay = 0, prof = 0, toState = 0;
    int noDed = 0; for (auto& r : rows) if (st.sel.count(r.job_id)) { if (!DataConn::settleOffersLeft(r.offers, r.costs).empty()) noDed++; auto n = numsOf(r); g += n.gross; v += n.vat; pay += n.payable; prof += n.ourProfit; toState += n.vatToState; }
    ImGui::Spacing();
    SectionTitle("Εκκαθάριση");
    ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία αποκοπής:"); ImGui::SameLine();
    ImGui::RadioButton("η ημ/νία της χρέωσης##co0", &st.cutoff, 0); ImGui::SameLine();
    ImGui::RadioButton("η ημ/νία που εξοφλήθηκε##co1", &st.cutoff, 1);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Σε ποια ημερομηνία ανήκει κάθε δουλειά για τα βιβλία (π.χ. ποιο έτος).");
    ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία εκκαθάρισης:"); ImGui::SameLine(); DatePicker("settledate", st.date, ImVec2(0, 1));
    if (st.sel.empty()) ImGui::TextDisabled("Επιλέξτε δουλειές στον πίνακα.");
    else ImGui::TextWrapped("%d δουλειές · μικτό %s · ΦΠΑ %s (στο κράτος %s, μετά τον ΦΠΑ του συνεργάτη) · πληρωτέο στον συνεργάτη %s · κέρδος μας %s",
                     (int)st.sel.size(), Eur(FromCents(g)).c_str(), Eur(FromCents(v)).c_str(), Eur(FromCents(toState)).c_str(), Eur(FromCents(pay)).c_str(), Eur(FromCents(prof)).c_str());
    ImGui::BeginDisabled(st.sel.empty());
    if (ImGui::Button(("Εφαρμογή εκκαθάρισης (" + std::to_string(st.sel.size()) + ")").c_str())) {
        std::vector<int> ids(st.sel.begin(), st.sel.end());
        const std::string date = st.date, rule = st.cutoff == 1 ? "paid" : "charge";
        std::vector<FieldDiff> diffs = {
            {"Δουλειές", "-", std::to_string(ids.size())}, {"Μικτό", "-", Eur(FromCents(g))},
            {"Πληρωτέο στον συνεργάτη", "-", Eur(FromCents(pay)) + " (μπαίνει στα οφειλόμενα του συνεργάτη)"},
            {"Κέρδος μας", "-", Eur(FromCents(prof))}, {"Ημ/νία αποκοπής", "-", rule == "paid" ? "η ημ/νία εξόφλησης" : "η ημ/νία χρέωσης"} };
        if (noDed) diffs.push_back({ "Προϊόντα χωρίς κράτηση", "-", std::to_string(noDed) + (noDed == 1 ? " δουλειά" : " δουλειές") });
        RequestConfirm("Εκκαθάριση με συνεργάτη", diffs,
            [pid, ids, date, rule]() {
                const int sid = g_app.conn->applySettlement(pid, ids, date, rule, "");
                states[pid].msg = sid > 0 ? "Έγινε η εκκαθάριση #" + std::to_string(sid) + ". Ο συνεργάτης πληρώνεται από: Χρεώσεις Πληρωμές → Πληρωμές → Συνεργάτες (κόστη μας)." : "";
                if (sid > 0) states[pid].sel.clear();
            });
    }
    ImGui::EndDisabled();
    if (!st.msg.empty()) ImGui::TextColored(kColIn, "%s", ShowDate(st.msg).c_str());

    // the Εκκαθαρίσεις done
    static std::map<int, Cached<std::vector<DataConn::Settlement>>> sCache;
    const auto& done = sCache[pid].get("", [&] { return g_app.conn->getSettlements(pid); });
    if (!done.empty()) {
        ImGui::Spacing(); SectionTitle("Εκκαθαρίσεις");
        enum { ST_ID, ST_DATE, ST_CUT, ST_LINES, ST_GROSS, ST_VAT, ST_PAY, ST_PROFIT, ST_STATUS, ST_ACT, ST_N };
        static const ListColDef scols[ST_N] = { LC("#"), LC("Ημ/νία"), LC("Αποκοπή"), LC("Δουλειές"), LC("Μικτό"), LC("ΦΠΑ"), LC("Πληρωτέο"), LC("Κέρδος μας"), LC("Κατάσταση"), LCA };
        static std::map<int, ListView> sgrids;
        auto stext = [](const DataConn::Settlement& x, int c) -> std::string {
            switch (c) { case ST_ID: return std::to_string(x.id); case ST_DATE: return DateGr(x.settle_date); case ST_CUT: return x.cutoff_rule == "paid" ? "εξόφληση" : "χρέωση";
                         case ST_LINES: return std::to_string(x.lines); case ST_GROSS: return Eur(x.gross); case ST_VAT: return Eur(x.vat); case ST_PAY: return Eur(x.payable);
                         case ST_PROFIT: return Eur(x.profit); case ST_STATUS: return x.status == "closed" ? "Κλειστή (" + DateGr(x.closed_at.substr(0, 10)) + ")" : "Ανοιχτή"; default: return ""; } };
        auto snum = [](const DataConn::Settlement& x, int c) -> double {
            switch (c) { case ST_GROSS: return x.gross; case ST_VAT: return x.vat; case ST_PAY: return x.payable; case ST_PROFIT: return x.profit; default: return std::nan(""); } };
        sgrids[pid].Numbers({ {ST_GROSS, LN_MONEY, 0}, {ST_VAT, LN_MONEY, 0}, {ST_PAY, LN_MONEY, 0}, {ST_PROFIT, LN_MONEY, 0} });
        DrawMiniListN("partnersettlements", sgrids[pid], scols, ST_N, done, stext, [&](const DataConn::Settlement& x, int c) {
            if (c == ST_ACT) {
                if (x.status != "closed" && ImGui::SmallButton("Κλείσιμο οριστικά")) {
                    const int id = x.id;
                    RequestConfirm("Οριστικό κλείσιμο εκκαθάρισης", { {"Εκκαθάριση", "-", "#" + std::to_string(id) + " · " + DateGr(x.settle_date)},
                        {"Μετά", "-", "δεν αλλάζει τίποτα σε αυτήν ούτε στις δουλειές της"} }, [id]() { g_app.conn->closeSettlement(id); });
                }
                if (x.status != "closed") {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Αναίρεση")) {
                        const int id = x.id;
                        RequestConfirm("Αναίρεση εκκαθάρισης", { {"Εκκαθάριση", "#" + std::to_string(id) + " · " + DateGr(x.settle_date), "φεύγει"},
                            {"Δουλειές", std::to_string(x.lines) + " εκκαθαρισμένες", "περιμένουν ξανά"}, {"Πληρωτέο στον συνεργάτη", Eur(x.payable), "δεν οφείλεται"} },
                            [id, pid]() { if (g_app.conn->undoSettlement(id)) states[pid].msg = "Αναιρέθηκε η εκκαθάριση #" + std::to_string(id) + "."; });
                    }
                }
            } else if (c == ST_STATUS) ImGui::TextColored(x.status == "closed" ? kColMuted : kColWeOwe, "%s", stext(x, c).c_str());
            else CellText(stext(x, c).c_str()); }, [](const DataConn::Settlement&) {}, snum);
    }

    // a job's deductions (κρατήσεις), until it is settled
    if (st.dedOpen) { ImGui::OpenPopup("Κρατήσεις δουλειάς"); st.dedOpen = false; }
    ImGui::SetNextWindowSize(ImVec2(720, 0), ImGuiCond_Appearing);
    if (BeginModalFit("Κρατήσεις δουλειάς", nullptr, ImGuiWindowFlags_None)) {
        const DataConn::SettleRow* row = nullptr; for (auto& r : rows) if (r.job_id == st.dedId) row = &r;
        if (row) ImGui::TextDisabled("%s · %s · %s", ShowDate(row->service).c_str(), row->client.c_str(), Eur(row->gross).c_str());
        ImGui::TextWrapped("Ό,τι αφαιρείται από αυτή τη δουλειά πριν από το κέρδος: αιτία, ποσό, και πού εφαρμόζεται (πριν τον ΦΠΑ, πριν τη μοιρασιά με τον συνεργάτη, ή μετά, από το δικό μας μέρος).");
        double dv = 0, ds = 0, da = 0;
        const bool ok = DrawDeductionsList(st.dCosts, dv, ds, da, row ? row->offers : std::vector<DataConn::SettleOffer>{});
        if (ok && row) {
            SettleNumbers n = ComputeSettle(row->gross, row->partner_pct, row->vat_rate, dv, ds, da);
            ImGui::TextColored(kColMuted, "Με αυτές: καθαρό %s · συνεργάτης %s + ΦΠΑ %s = %s · εμείς %s", Eur(FromCents(n.net)).c_str(),
                               Eur(FromCents(n.partnerShare)).c_str(), Eur(FromCents(n.partnerVat)).c_str(), Eur(FromCents(n.payable)).c_str(), Eur(FromCents(n.ourProfit)).c_str());
        }
        ImGui::BeginDisabled(!ok);
        if (FormButton("Αποθήκευση##ded", ImVec2(150, 0))) {
            DataConn::SettleTerms t = g_app.conn->getSettleTerms(st.dedId);
            if (t.job_id > 0) {
                t.costs = SettleCostsFromForm(st.dCosts);
                g_app.conn->setSettleTerms(t);
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (ImGui::Button("Ακύρωση##ded", ImVec2(150, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // a job's terms (partner, %, ΦΠΑ, deductions), until it is settled
    if (st.editOpen) { ImGui::OpenPopup("Όροι εκκαθάρισης"); st.editOpen = false; }
    ImGui::SetNextWindowSize(ImVec2(760, 0), ImGuiCond_Appearing);
    if (BeginModalFit("Όροι εκκαθάρισης", nullptr, ImGuiWindowFlags_None)) {
        double gross = 0; std::vector<DataConn::SettleOffer> offers;
        for (auto& r : rows) if (r.job_id == st.editId) { gross = r.gross; offers = r.offers; ImGui::TextDisabled("%s · %s · %s", ShowDate(r.service).c_str(), r.client.c_str(), Eur(gross).c_str()); }
        const bool ok = DrawSettleTermsForm("editterms", st.ePartner, st.ePct, st.eVat, st.eCosts, gross, offers);
        ImGui::BeginDisabled(!ok);
        if (FormButton("Αποθήκευση", ImVec2(150, 0))) {
            if (!g_app.conn->setSettleTerms(SettleTermsFromForm(st.editId, st.ePartner, st.ePct, st.eVat, st.eCosts))) st.msg.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Ακύρωση", ImVec2(150, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

// Every Εκκαθάριση of this partner; one picked opens line by line: each job as it was (what the client was charged and
// paid) and how it was analysed (deductions, net, ΦΠΑ, his share, what we owe him, what stays with us).
static void DrawSettlementHistory(int pid) {
    static std::map<int, Cached<std::vector<DataConn::Settlement>>> sc;
    const auto& done = sc[pid].get(std::to_string((int)(ImGui::GetTime() / 3.0)), [&] { return g_app.conn->getSettlements(pid); });
    if (done.empty()) { ImGui::Spacing(); ImGui::TextDisabled("Καμία εκκαθάριση ακόμα με αυτόν τον συνεργάτη."); return; }
    static std::map<int, int> pick; int& sel = pick[pid];
    bool found = false; for (auto& x : done) if (x.id == sel) found = true;
    if (!found) sel = done.front().id;
    ImGui::TextDisabled("Κλικ σε μια εκκαθάριση: από κάτω η ανάλυσή της, δουλειά προς δουλειά.");
    static const ListColDef scols[] = { LC("#"), LC("Ημ/νία"), LC("Αποκοπή"), LC("Δουλειές"), LC("Μικτό"), LC("ΦΠΑ"), LC("Πληρωτέο"), LC("Κέρδος μας"), LC("Κατάσταση") };
    static std::map<int, ListView> sg;
    auto stext = [](const DataConn::Settlement& x, int c) -> std::string {
        switch (c) { case 0: return std::to_string(x.id); case 1: return DateGr(x.settle_date); case 2: return x.cutoff_rule == "paid" ? "εξόφληση" : "χρέωση";
                     case 3: return std::to_string(x.lines); case 4: return Eur(x.gross); case 5: return Eur(x.vat); case 6: return Eur(x.payable); case 7: return Eur(x.profit);
                     case 8: return x.status == "closed" ? "Κλειστή" : "Ανοιχτή"; } return ""; };
    auto snum = [](const DataConn::Settlement& x, int c) -> double { switch (c) { case 4: return x.gross; case 5: return x.vat; case 6: return x.payable; case 7: return x.profit; } return std::nan(""); };
    sg[pid].Numbers({ {4, LN_MONEY, true}, {5, LN_MONEY, true}, {6, LN_MONEY, true}, {7, LN_MONEY, true} });
    DrawMiniListN("settle_hist", sg[pid], scols, 9, done, stext, [&](const DataConn::Settlement& x, int c) {
            const std::string t = stext(x, c);
            if (x.id == sel) ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.35f, 1), "%s", ShowDate(t).c_str()); else CellText(t.c_str()); },
        [&sel](const DataConn::Settlement& x) { sel = x.id; }, snum);
    const DataConn::Settlement* cur = nullptr; for (auto& x : done) if (x.id == sel) cur = &x;
    if (!cur) return;
    static std::map<int, Cached<std::vector<DataConn::SettlementLine>>> lc;
    const auto& lines = lc[sel].get("", [&] { return g_app.conn->getSettlementLines(sel); });
    ImGui::Spacing();
    char t[160]; std::snprintf(t, sizeof t, "Εκκαθάριση #%d · %s · αποκοπή κατά %s", cur->id, DateGr(cur->settle_date).c_str(), cur->cutoff_rule == "paid" ? "ημ/νία εξόφλησης" : "ημ/νία χρέωσης");
    SectionTitle(t);
    if (!cur->notes.empty()) ImGui::TextDisabled("Σημείωση: %s", ShowDate(cur->notes).c_str());
    ImGui::TextDisabled("Πριν: η χρέωση του πελάτη και τι πλήρωσε. Ανάλυση: κρατήσεις → καθαρό → ΦΠΑ → μερίδιο συνεργάτη → πληρωτέο σε αυτόν και κέρδος μας.");
    static const ListColDef lcols[] = { LC("Ημ/νία χρέωσης"), LC("Πελάτης"), LC("Υπηρεσία"), LC("Χρεώθηκε"), LC("Πλήρωσε ο πελάτης"), LC("Μικτό"), LC("Κρατήσεις"),
                                        LC("Καθαρό"), LC("ΦΠΑ"), LC("Ποσοστό"), LC("Μερίδιο συνεργάτη"), LC("ΦΠΑ συνεργάτη"), LC("Πληρωτέο"), LC("Κέρδος μας") };
    static std::map<int, ListView> lg;
    auto ded = [](const DataConn::SettlementLine& l) { return FromCents(ToCents(l.ded_before_vat) + ToCents(l.ded_before_split) + ToCents(l.ded_after_split)); };
    auto ltext = [&ded](const DataConn::SettlementLine& l, int c) -> std::string {
        char pc[32]; std::snprintf(pc, sizeof pc, "%.1f%% (ΦΠΑ %.0f%%)", l.partner_pct, l.vat_rate);
        switch (c) { case 0: return DateGr(l.charge_date); case 1: return l.client.empty() ? std::string("–") : l.client; case 2: return l.service; case 3: return Eur(l.charged);
                     case 4: return Eur(l.client_paid); case 5: return Eur(l.gross); case 6: return Eur(ded(l)); case 7: return Eur(l.net); case 8: return Eur(l.vat); case 9: return pc;
                     case 10: return Eur(l.partner_share); case 11: return Eur(l.partner_vat); case 12: return Eur(l.payable); case 13: return Eur(l.our_profit); } return ""; };
    auto lnum = [&ded](const DataConn::SettlementLine& l, int c) -> double {
        switch (c) { case 3: return l.charged; case 4: return l.client_paid; case 5: return l.gross; case 6: return ded(l); case 7: return l.net; case 8: return l.vat;
                     case 10: return l.partner_share; case 11: return l.partner_vat; case 12: return l.payable; case 13: return l.our_profit; } return std::nan(""); };
    lg[pid].Numbers({ {3, LN_MONEY, true}, {4, LN_MONEY, true}, {5, LN_MONEY, true}, {6, LN_MONEY, true}, {7, LN_MONEY, true}, {8, LN_MONEY, true},
                      {10, LN_MONEY, true}, {11, LN_MONEY, true}, {12, LN_MONEY, true}, {13, LN_MONEY, true} });
    DrawMiniListN("settle_lines", lg[pid], lcols, 14, lines, ltext, [&](const DataConn::SettlementLine& l, int c) {
            const std::string s = ltext(l, c);
            if (c == 6 && ToCents(ded(l)) > 0) {
                ImGui::TextColored(kColOut, "%s", ShowDate(s).c_str());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Πριν τον ΦΠΑ %s · πριν τη μοιρασιά %s · μετά τη μοιρασιά %s", Eur(l.ded_before_vat).c_str(), Eur(l.ded_before_split).c_str(), Eur(l.ded_after_split).c_str());
            }
            else if (c == 12) ImGui::TextColored(kColWeOwe, "%s", ShowDate(s).c_str());
            else if (c == 13) ImGui::TextColored(l.our_profit >= 0 ? kColIn : kColOut, "%s", ShowDate(s).c_str());
            else CellText(s.c_str()); },
        [](const DataConn::SettlementLine& l) { OpenPaymentView(l.charge_id); }, lnum);
}
static void DrawPartnerProfile() {
    if (g_partnerProfileId == 0) return;
    static int lastId = -1; static std::string from, to; static ListModel<DataConn::PartnerJob> mClients; static std::string deleteMsg;
    if (lastId != g_partnerProfileId) { lastId = g_partnerProfileId; from.clear(); to.clear(); mClients = ListModel<DataConn::PartnerJob>{}; deleteMsg.clear(); }
    struct Prof { Partner p; bool found = false; DataConn::PartnerStat st; std::string lastJob; };
    static Cached<Prof> cache;
    std::string key = std::to_string(g_partnerProfileId) + "|" + from + "|" + to + "|" + "stats";
    const Prof& pf = cache.get(key, [&] {
        Prof r;
        if (g_partnerProfileId > 0) { r.p = g_app.conn->getPartner(g_partnerProfileId); r.found = r.p.id > 0; }
        if (g_partnerProfileId == -1) { r.p.id = -1; r.p.name = "#-1 Κόστος χωρίς όνομα συνεργάτη"; r.p.trade = "Πληρωμές χωρίς καταχωρημένο συνεργάτη"; r.found = true; }
        for (auto& s : g_app.conn->partnerStats(from, to)) if (s.partner_id == g_partnerProfileId) r.st = s;
        r.lastJob = r.st.lastJob;
        return r; });
    if (!pf.found) { g_partnerProfileId = 0; return; }
    bool open = true;
    ImGui::SetNextWindowSize(ImVec2(std::min(1300.0f, ImGui::GetMainViewport()->WorkSize.x - 40.0f), std::min(820.0f, ImGui::GetMainViewport()->WorkSize.y - 40.0f)), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(640, 420), ImVec2(FLT_MAX, FLT_MAX));
    std::string title = "Καρτέλα συνεργάτη: " + pf.p.name + "###partnerprofile";
    if (ImGui::Begin(title.c_str(), &open)) {
        ImGui::SetWindowFontScale(1.3f); ImGui::TextColored(ImVec4(0.92f, 0.95f, 1.0f, 1.0f), "%s", ShowDate(pf.p.name).c_str()); ImGui::SetWindowFontScale(1.0f);
        if (pf.p.id <= 0) ImGui::TextDisabled("%s", pf.p.trade.c_str());
        ImGui::Spacing();
        if (pf.p.id > 0 && ImGui::BeginTabBar("partnertabs")) {      // what is there, and the Εκκαθάριση δουλειών (jobs charged «χωρίς κόστος τώρα»)
            if (ImGui::BeginTabItem("Επισκόπηση")) {          // his details, his documents, delete
                {   std::vector<std::pair<std::string, std::string>> rows = { { "Όνομα", pf.p.name }, { "Ειδικότητα", pf.p.trade }, { "Τηλέφωνο", pf.p.phone }, { "Email", pf.p.email },
                                                                              { "ΑΦΜ", pf.p.afm }, { "IBAN", pf.p.iban } };
                    for (auto& [xk, xv] : ExtraFromJson(pf.p.extra_json)) rows.push_back({ xk, xv });
                    rows.push_back({ "Σημειώσεις", pf.p.notes });
                    DrawDetailsBox("ptdet", "Στοιχεία συνεργάτη", rows, [&] { OpenPartnerEdit(&pf.p); }); }
                if (kReceipts && kWeOwePartners) { ImGui::Spacing(); SectionTitle("Τιμολόγια & αποδείξεις του συνεργάτη"); DrawPartnerDocs(pf.p.id); }   // (what we paid him: out of the screen for now)
                ImGui::EndTabItem();
            }
            if (kWeOwePartners && ImGui::BeginTabItem("Χρέη")) { DrawPartnerAnalysis(pf.p.id, 1); ImGui::EndTabItem(); }
            if (!kWeOwePartners) {      // the partner as a tag: what he took part in, how often
                if (ImGui::BeginTabItem("Κινήσεις")) { DrawPartnerTagged(pf.p.id, false); ImGui::EndTabItem(); }
                if (ImGui::BeginTabItem("Στατιστικά")) { DrawPartnerTagged(pf.p.id, true); ImGui::EndTabItem(); }
            }
            // (what we paid / owe him: out of the screen for now)
            if (kWeOwePartners && ImGui::BeginTabItem("Κινήσεις")) { DrawPartnerAnalysis(pf.p.id, 2); ImGui::EndTabItem(); }
            if (kWeOwePartners && ImGui::BeginTabItem("Στατιστικά")) { DrawPartnerAnalysis(pf.p.id, 3); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Εκκαθάριση δουλειών")) { DrawPartnerSettle(pf.p.id); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Ιστορικό εκκαθαρίσεων")) { DrawSettlementHistory(pf.p.id); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        else if (pf.p.id <= 0 && kWeOwePartners) DrawPartnerAnalysis(g_partnerProfileId);      // («#-1 κόστος χωρίς όνομα»: out of the screen for now)
        if (g_partnerSettings.count(g_partnerProfileId)) {      // edit, invoices and receipts, delete: here, not on the main page
            bool setOpen = true; ImGui::SetNextWindowSize(ImVec2(760, 560), ImGuiCond_FirstUseEver);
            if (ImGui::Begin(("Ρυθμίσεις: " + pf.p.name + "###partnerset").c_str(), &setOpen)) {
                if (pf.p.id > 0 && ImGui::Button("Επεξεργασία στοιχείων")) OpenPartnerEdit(&pf.p);
                if (kReceipts && pf.p.id > 0) {      // what he gave us for what we paid: invoices (Τιμολόγια) and receipts, with their files
                    SectionTitle("Τιμολόγια & αποδείξεις του συνεργάτη");
                    DrawPartnerDocs(pf.p.id);
                }

            }
            ImGui::End(); if (!setOpen) g_partnerSettings.erase(g_partnerProfileId);
        }
    }
    ImGui::End();
    if (!open) g_partnerProfileId = 0;
}

void OpenPartnerProfile(int id) { g_partnerProfileId = id; GoToPage(PAGE_PARTNERS); }
void OpenOffersPage() { GoToPage(PAGE_OFFERS); }
void OpenNoteFromSearch(const Note& n) { HomeJumpToNotes(); GoToPage(PAGE_HOME); OpenEditNote(n); }

void DrawPartnersScreen() {
    enum { PT_NAME, PT_TRADE, PT_PHONE, PT_EMAIL, PT_JOBS, PT_OWED, PT_LAST, PT_IBAN, PT_EXTRA, PT_CREATED, PT_SETTLE, PT_COUNT };
    static const ListColDef cols[PT_COUNT] = {
        { "Όνομα", ImGuiTableColumnFlags_WidthFixed, 230.0f, true },       { "Ειδικότητα", ImGuiTableColumnFlags_WidthFixed, 190.0f, true },
        { "Τηλέφωνο", ImGuiTableColumnFlags_WidthFixed, 140.0f, true },    { "Email", ImGuiTableColumnFlags_WidthFixed, 220.0f, true },
        { "Δουλειές", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },    { "Οφειλόμενα", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },
        { "Τελευταία δουλειά", ImGuiTableColumnFlags_WidthFixed, 150.0f, true },
        { "IBAN", ImGuiTableColumnFlags_WidthFixed, 150.0f, true }, { "Επιπλέον", ImGuiTableColumnFlags_WidthFixed, 150.0f, true },
        { "Ημ/νία Εισαγωγής", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },
        { "Προς εκκαθάριση", ImGuiTableColumnFlags_WidthFixed, 150.0f, false } };
    static ListModel<DataConn::PartnerRow> pm; static char q[128] = "";
    static std::string rfrom, rto; static ListView rg; Pager& rpager = rg.pager;
    pm.Init(PT_COUNT, { { PT_NAME, true } }, 20);
    { static bool once = false; if (!once) { once = true; pm.g.order = { PT_NAME, PT_TRADE, PT_PHONE, PT_EMAIL, PT_IBAN, PT_JOBS, PT_OWED, PT_SETTLE, PT_LAST, PT_EXTRA, PT_CREATED }; } }      // who, how to reach and pay them, their work, then notes (the saved order, if any, replaces it)
    ListView& g = pm.g;
    if (!kWeOwePartners) g.offCols = { PT_OWED };      // (what we owe each partner: out of the list for now)

    if (ImGui::Button("+ Νέος συνεργάτης")) OpenPartnerEdit(nullptr);
    ImGui::SameLine(); 

    // the page comes from the database: every sort click / page change / search asks it again
    auto ptFetch = [&](const SortSpec& s, int off, int lim) { auto v = g_app.conn->pagePartnerRows(q, s, off, lim);
        for (auto& r : v) { const Partner full = g_app.conn->getPartner(r.p.id); r.p.iban = full.iban; r.p.extra_json = full.extra_json; } return v; };      // created_at comes with the page
    auto ptText = [](const DataConn::PartnerRow& r, int c) -> std::string {
        switch (c) { case PT_NAME: return r.p.name; case PT_TRADE: return r.p.trade; case PT_PHONE: return r.p.phone; case PT_EMAIL: return r.p.email;
                     case PT_JOBS: return std::to_string(r.jobs); case PT_OWED: return Eur(r.owed); case PT_LAST: return r.last.empty() ? std::string() : DateGr(r.last); case PT_IBAN: return r.p.iban; case PT_EXTRA: return ExtraText(r.p.extra_json);
                     case PT_CREATED: return ShowDate(r.p.created_at.substr(0, 10)); default: return ""; } };
    ImGui::SameLine(); g.DrawClearFilters();
    const auto& data = pm.LoadF(q, ptFetch, [&] { return g_app.conn->countPartnerRows(q); }, ptText, PT_COUNT);
    auto ptNum = [](const auto& r, int c) -> double { return c == PT_OWED ? r.owed : c == PT_JOBS ? (double)r.jobs : std::nan(""); };
    pm.SetData(q, ptFetch, ptText, PT_COUNT);
    pm.numOf = ptNum;
    pm.dbTotals = [qs = std::string(q)] { const auto v = g_app.conn->sumPartnerRows(qs);      // the database's sums of the same query
        return v.size() < 2 ? std::vector<double>{} : ListDbSums({ {PT_JOBS, v[0]}, {PT_OWED, v[1]} }); };
    const auto& rows = data.rows;
    ImGui::SameLine(); ImGui::TextDisabled("%d συνεργάτες", g.pager.total);
    if (kWeOwePartners)
    ImGui::TextDisabled("Κλικ στο όνομα ενός συνεργάτη: η καρτέλα του με όλες τις δουλειές (εκεί και η επεξεργασία / διαγραφή). Το «Κόστος για εμάς» κάθε χρέωσης μπορεί να συνδεθεί με συνεργάτη.");
    else ImGui::TextDisabled("Κλικ στο όνομα ενός συνεργάτη: η καρτέλα του (στοιχεία, οι χρεώσεις όπου συμμετείχε, πόσο συχνά, εκκαθαρίσεις). Ο συνεργάτης ορίζεται σε κάθε χρέωση.");
    // two tabs side by side: the partners, and the recent actions (what we paid them)
    static int ptab = 0;
    if (ImGui::BeginTabBar("partnerpagetabs")) {
        if (ImGui::BeginTabItem("Συνεργάτες")) { ptab = 0; ImGui::EndTabItem(); }
        if (kWeOwePartners && ImGui::BeginTabItem("Πρόσφατες ενέργειες")) { ptab = 1; ImGui::EndTabItem(); }   // (what we paid partners: out of the screen for now)
        if (!kWeOwePartners) ptab = 0;
        ImGui::EndTabBar();
    }
    if (ptab == 1) {
        ImGui::TextDisabled("Ό,τι έχουμε πληρώσει σε συνεργάτες. Μία γραμμή ανά κόστος · «Άνοιγμα»: η αντίστοιχη χρέωση.");
        if (DrawDateRange("recrange", rfrom, rto)) { rg.pager.Reset(); }
        static ListModel<DataConn::PartnerJob> mrClients;
        DrawPartnerJobsModel("recentc", 0, 1, rfrom, rto, mrClients, true, std::max(100.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.8f));
        DrawPartnerProfile();
        DrawPartnerDialogs();
        return;
    }
    ImGui::BeginChild("partnerlist", ImVec2(0, 0), false);
    if (rows.empty() && g.cf.any()) ImGui::TextDisabled("Κανένας συνεργάτης με αυτά τα φίλτρα.");
    else {
        float h = ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f;
        if (kWeOwePartners) g.Numbers({ {PT_OWED, LN_MONEY, true}, {PT_JOBS, LN_INT, false} }); else g.Numbers({ {PT_JOBS, LN_INT, false} });
        if (g.Begin("partners", "partners", cols, PT_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                                                    ImGuiTableFlags_Resizable, ImVec2(0, std::max(100.0f, h)))) {
            auto P = [&](int c) { return g.Pos(c); };
            // the empty first row: a new partner written straight into the list
            {   using F = ListView::AddField; std::vector<F> f(6);
                f[0].col = PT_NAME; f[0].required = ListView::Always();
                f[0].check = [](const std::string& t) {
                    static long long ver = -1; static std::vector<Partner> all;                 // every partner, read again only when the data changes
                    if (ver != (long long)g_app.conn->dataVersion()) { ver = (long long)g_app.conn->dataVersion(); all = g_app.conn->pagePartners("", false, SortSpec{}, 0, 1000000); }
                    for (auto& p : all) if (FoldGreek(p.name) == FoldGreek(VTrim(t))) return std::string("Υπάρχει ήδη συνεργάτης «") + p.name + "»."; return CheckLength(t, 120); };
                f[1].col = PT_TRADE; f[1].hint = "π.χ. Υδραυλικός"; f[0].how = "Όνομα ή επωνυμία του συνεργάτη (μοναδικό)."; f[1].check = [](const std::string& t) { return CheckLength(t, 80); };
                f[2].col = PT_PHONE; f[2].check = CheckPhone;
                f[3].col = PT_EMAIL; f[3].check = CheckEmail;
                f[4].col = PT_IBAN; f[4].check = CheckIban;
                f[5].col = PT_EXTRA; f[5].extra = true;
                g.AddRow(f, [](const ListView::AddVals& v, std::string& err) {
                    auto get = [&](int c) { auto it = v.find(c); return it == v.end() ? std::string() : it->second; };
                    Partner np; np.name = get(PT_NAME); np.trade = get(PT_TRADE); np.phone = get(PT_PHONE); np.email = get(PT_EMAIL);
                    np.iban = get(PT_IBAN); np.extra_json = get(PT_EXTRA);
                    if (g_app.conn->savePartner(np) <= 0) { err = g_app.conn->takeLastError(); if (err.empty()) err = "Ο συνεργάτης δεν αποθηκεύτηκε."; return false; }
                    return true; });
            }
            if (kWeOwePartners && g.pager.offset == 0 && !g.cf.any()) {      // always there (the «#0 / #-1 κόστος» rows: out of the screen for now): no cost at all, and a cost with no partner named
                ImGui::TableNextRow(); ImGui::TableSetColumnIndex(P(PT_NAME)); ImGui::TextDisabled("#0 Χωρίς κόστος");
                ImGui::TableSetColumnIndex(P(PT_TRADE)); ImGui::TextDisabled("Δεν υπάρχει κόστος, δεν χρειάζεται συνεργάτης");
                ImGui::TableNextRow(); ImGui::TableSetColumnIndex(P(PT_NAME)); if (ImGui::Selectable("#-1 Κόστος χωρίς όνομα", false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) g_partnerProfileId = -1;
                ImGui::TableSetColumnIndex(P(PT_TRADE)); ImGui::TextDisabled("Υπάρχει κόστος, αλλά δεν καταγράφεται συνεργάτης");
            }
            for (const auto& r : rows) {
                const Partner& p = r.p;
                ImGui::PushID(p.id); g.Row();
                ImGui::TableSetColumnIndex(P(PT_NAME)); if (ImGui::Selectable(p.name.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) g_partnerProfileId = p.id;
                ImGui::TableSetColumnIndex(P(PT_TRADE)); CellText(p.trade.c_str());
                ImGui::TableSetColumnIndex(P(PT_PHONE)); CellText(p.phone.c_str());
                ImGui::TableSetColumnIndex(P(PT_EMAIL)); CellText(p.email.c_str());
                ImGui::TableSetColumnIndex(P(PT_JOBS)); ImGui::Text("%d", r.jobs);
                ImGui::TableSetColumnIndex(P(PT_OWED)); if (r.owed > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(r.owed).c_str()); else ImGui::TextDisabled("—");
                ImGui::TableSetColumnIndex(P(PT_LAST)); if (r.last.empty()) ImGui::TextDisabled("—"); else CellText(DateGr(r.last).c_str());
                ImGui::TableSetColumnIndex(P(PT_IBAN)); CellText(p.iban.c_str());
                ImGui::TableSetColumnIndex(P(PT_EXTRA)); CellText(ExtraText(p.extra_json).c_str());
                ImGui::TableSetColumnIndex(P(PT_CREATED)); CellText(ShowDate(p.created_at.substr(0, 10)).c_str());
                if (ImGui::TableSetColumnIndex(P(PT_SETTLE))) {       // jobs «χωρίς κόστος τώρα» waiting for their Εκκαθάριση
                    static Cached<std::map<int, std::pair<int, int>>> soc;
                    const auto& m = soc.get("", [] { return g_app.conn->settleOpenCounts(); });
                    auto it = m.find(p.id);
                    if (it == m.end()) ImGui::TextDisabled("—");
                    else {
                        if (it->second.first > 0) ImGui::TextColored(kColWeOwe, "%d έτοιμες", it->second.first); else ImGui::TextDisabled("0 έτοιμες");
                        if (it->second.second > 0) { ImGui::SameLine(); ImGui::TextDisabled("· %d αναμένουν", it->second.second); }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Έτοιμες: χρεώσεις που τον αναφέρουν (υπηρεσία όχι «Εκκαθαρισμένη») και ο πελάτης εξόφλησε, για εκκαθάριση.\nΑναμένουν: ο πελάτης χρωστάει ακόμα.\nΚλικ στη γραμμή → καρτέλα → «Εκκαθάριση δουλειών».");
                    }
                }
                ImGui::PopID();
            }
            g.End();
        }
        DrawPager(g.pager, "partnerspg");
    }
    ImGui::EndChild();

    DrawPartnerProfile();
    DrawPartnerDialogs();
}