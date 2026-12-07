// Διαχείριση: building partners, expense shortcuts, the monthly expenses (new month, month windows).
#include "Ui.h"
// ---- Μηνιαία έξοδα: log the month's expenses, collect from the residents, then pay the cost (with the deposit if needed).
// =====================================================================================================
// ΣΥΝΕΡΓΑΤΕΣ ΠΟΛΥΚΑΤΟΙΚΙΑΣ: whoever a managed building pays (ΔΕΗ, the cleaner, the lift company...). A list of its own per building
// (one of our partners can be copied in to start it). A line of a monthly cost can name one: owed while that month's cost is open,
// paid when the cost is paid. ΣΥΝΤΟΜΕΥΣΕΙΣ ΕΞΟΔΩΝ: the lines logged once come back next month with the last price, all editable.
// =====================================================================================================
static std::string IbanPretty(const std::string& iban) { std::string o; int k = 0; for (char c : iban) { if (c == ' ') continue; if (k && k % 4 == 0) o += ' '; o += c; k++; } return o; }
// a star you click on and off (drawn, so it looks the same on every machine)
static bool StarToggle(const char* id, bool* v, const char* tipOn, const char* tipOff) {
    const float sz = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(sz, sz));
    if (clicked) *v = !*v;
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(p.x + sz * 0.5f, p.y + sz * 0.5f); const float R = sz * 0.40f, r = R * 0.45f;
    ImVec2 pts[10]; for (int i = 0; i < 10; i++) { const float a = -IM_PI / 2 + i * IM_PI / 5; const float rr = (i & 1) ? r : R; pts[i] = ImVec2(c.x + std::cos(a) * rr, c.y + std::sin(a) * rr); }
    const ImU32 col = *v ? IM_COL32(255, 205, 70, 255) : (hov ? IM_COL32(200, 200, 210, 255) : IM_COL32(110, 115, 130, 255));
    if (*v) dl->AddConcavePolyFilled(pts, 10, col); else dl->AddPolyline(pts, 10, col, ImDrawFlags_Closed, 1.4f);
    if (hov) ImGui::SetTooltip("%s", *v ? tipOn : tipOff);
    return clicked;
}
static int g_bpReq = 0;                       // which place asked for the partner dialog: 1 the partners tab, 2 the monthly cost popup, 3 a ledger
static DataConn::BuildingPartner g_bpEdit;
static TextBuf bp_name, bp_trade, bp_phone, bp_notes;
static std::vector<ExtraRow> bp_extra;        // everything else, name -> value (address, email, ΑΦΜ, IBAN are rows like any other)
static const char* const kBpFixed[4] = { "Διεύθυνση", "Email", "ΑΦΜ", "IBAN" };   // rows with these names go to their own columns
static void BpSetExtra(const std::string& k, const std::string& v) {
    if (v.empty()) return;
    for (auto& r : bp_extra) if (r.k.str() == k) { r.v.set(v); return; }
    bp_extra.emplace_back(); bp_extra.back().k.set(k); bp_extra.back().v.set(v);
}
static std::string g_bpErr;
static int g_bpCreated = -1;                  // the partner the dialog just saved (the cost popup puts a new one on its line)
static int g_bpCard = -1;                     // the partner whose card is open
void OpenBuildingPartnerCard(int id) { g_bpCard = id; }
static void OpenBuildingPartnerEdit(int buildingId, int partnerId, int from) {
    g_bpEdit = partnerId > 0 ? g_app.conn->getBuildingPartner(partnerId) : DataConn::BuildingPartner{};
    if (partnerId <= 0) g_bpEdit.building_id = buildingId;
    bp_name.set(g_bpEdit.name); bp_trade.set(g_bpEdit.trade); bp_phone.set(g_bpEdit.phone); bp_notes.set(g_bpEdit.notes);
    bp_extra.clear();
    BpSetExtra("Διεύθυνση", g_bpEdit.address); BpSetExtra("Email", g_bpEdit.email); BpSetExtra("ΑΦΜ", g_bpEdit.afm); BpSetExtra("IBAN", g_bpEdit.iban);
    for (auto& [k, x] : ExtraFromJson(g_bpEdit.extra_json)) BpSetExtra(k, x);
    g_bpErr.clear(); g_bpReq = from; g_bpCreated = -1;
}
static void DrawBuildingPartnerDialog(int from) {
    if (g_bpReq == from) { ImGui::OpenPopup("Συνεργάτης πολυκατοικίας"); g_bpReq = 0; }
    if (!ImGui::BeginPopupModal("Συνεργάτης πολυκατοικίας", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const bool isNew = g_bpEdit.id < 0;
    ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "%s", g_app.conn->getBuildingById(g_bpEdit.building_id).address.c_str());
    ImGui::SameLine(); ImGui::TextDisabled(isNew ? "· νέος συνεργάτης της πολυκατοικίας" : "· επεξεργασία");
    if (isNew) {   // start from one of our partners: the details are copied, the two stay separate from then on
        static PickerState ps;
        if (ImGui::Button("Αντιγραφή από τους συνεργάτες μας  ▼")) { ps = PickerState{}; ImGui::OpenPopup("bpcopy"); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ένας από τους δικούς μας συνεργάτες γίνεται και συνεργάτης της πολυκατοικίας (αντίγραφο των στοιχείων του).");
        PickerPopup("bpcopy", ps, "Αναζήτηση συνεργάτη…", [&](const std::string& q, int off, bool& done) {
            static Cached<std::pair<std::vector<Partner>, int>> cache;
            const auto& res = cache.get(q + "#" + std::to_string(off), [&] { return std::make_pair(g_app.conn->pagePartners(q, true, {}, off, kPickPage), g_app.conn->countPartners(q, true)); });
            for (auto& pr : res.first) {
                ImGui::PushID(pr.id);
                if (ImGui::Selectable((pr.name + (pr.trade.empty() ? "" : "  ·  " + pr.trade)).c_str())) {
                    const Partner f = g_app.conn->getPartner(pr.id);
                    bp_name.set(f.name); bp_trade.set(f.trade); bp_phone.set(f.phone); bp_notes.set(f.notes);
                    BpSetExtra("Email", f.email); BpSetExtra("ΑΦΜ", f.afm); BpSetExtra("IBAN", f.iban);
                    for (auto& [k, x] : ExtraFromJson(f.extra_json)) BpSetExtra(k, x);
                    g_bpEdit.source_partner_id = f.id; done = true;
                }
                ImGui::PopID();
            }
            if (res.first.empty()) ImGui::TextDisabled("Κανένας συνεργάτης.");
            return res.second; });
        if (g_bpEdit.source_partner_id > 0) { ImGui::SameLine(); ImGui::TextDisabled("αντίγραφο του #%d", g_bpEdit.source_partner_id); }
    }
    auto field = [&](const char* label, const char* id, TextBuf& b, const char* hint, float w = 380.0f) {
        ImGui::AlignTextToFramePadding(); CellText(label); ImGui::SameLine(120);
        ImGui::SetNextItemWidth(w); ImGui::InputTextWithHint(id, hint, b.data, sizeof(b.data));
    };
    field("Όνομα:", "##bpn", bp_name, "π.χ. ΔΕΗ, Καθαρίστρια Μαρία, Ανελκυστήρες Α.Ε.");
    field("Ειδικότητα:", "##bpt", bp_trade, "π.χ. ρεύμα, καθαριότητα, ανελκυστήρας");
    field("Τηλέφωνο:", "##bpp", bp_phone, "", 200.0f);
    ImGui::AlignTextToFramePadding(); CellText("Σημειώσεις:"); ImGui::SameLine(120);
    ImGui::InputTextMultiline("##bpno", bp_notes.data, sizeof(bp_notes.data), ImVec2(380, 54));
    // anything else, as the office wants it: name -> value, nothing checked (like a client's «Επιπλέον στοιχεία»)
    SectionTitle("Επιπλέον στοιχεία (όνομα → τιμή)");
    for (size_t i = 0; i < bp_extra.size(); ) {
        ImGui::PushID((int)i);
        ImGui::SetNextItemWidth(160); ImGui::InputTextWithHint("##xk", "όνομα (π.χ. IBAN)", bp_extra[i].k.data, sizeof(bp_extra[i].k.data)); ImGui::SameLine();
        ImGui::SetNextItemWidth(250); ImGui::InputTextWithHint("##xv", "τιμή", bp_extra[i].v.data, sizeof(bp_extra[i].v.data)); ImGui::SameLine();
        const bool gone = ImGui::SmallButton("x");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Αφαίρεση του στοιχείου");
        ImGui::PopID();
        if (gone) bp_extra.erase(bp_extra.begin() + i); else i++;
    }
    if (ImGui::SmallButton("+ Προσθήκη στοιχείου")) bp_extra.emplace_back();
    ImGui::SameLine(); ImGui::TextDisabled("π.χ. Διεύθυνση, Email, ΑΦΜ, IBAN, αριθμός παροχής…");
    if (!g_bpErr.empty()) ImGui::TextColored(kColOut, "%s", g_bpErr.c_str());
    const bool ok = bp_name.str().find_first_not_of(" \t") != std::string::npos;
    ImGui::BeginDisabled(!ok);
    if (ImGui::Button("Αποθήκευση", ImVec2(150, 0))) {
        DataConn::BuildingPartner p = g_bpEdit;
        p.name = bp_name.str(); p.trade = bp_trade.str(); p.phone = bp_phone.str(); p.notes = bp_notes.str();
        p.address.clear(); p.email.clear(); p.afm.clear(); p.iban.clear();
        ExtraList xl;
        for (auto& r : bp_extra) {
            const std::string k = r.k.str(), v = r.v.str();
            if (k.empty() || v.empty()) continue;                 // empty rows are not saved
            if (k == kBpFixed[0]) p.address = v; else if (k == kBpFixed[1]) p.email = v; else if (k == kBpFixed[2]) p.afm = v; else if (k == kBpFixed[3]) p.iban = v;
            else xl.push_back({k, v});
        }
        p.extra_json = ExtraToJson(xl);
        const int id = g_app.conn->saveBuildingPartner(p);
        if (id > 0) { g_bpCreated = id; ImGui::CloseCurrentPopup(); } else g_bpErr = g_app.conn->takeLastError();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(); if (ImGui::Button("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
// a combo of the building's partners for one cost line; "+ Νέος" opens the dialog (the new partner lands on this line)
static bool BuildingPartnerCombo(const char* id, int bid, int& partnerId, float width, int* wantNewFor = nullptr, int line = -1) {
    static Cached<std::vector<DataConn::BuildingPartner>> pc;
    const auto& parts = pc.get(std::to_string(bid), [&] { return g_app.conn->getBuildingPartners(bid); });
    std::string cur = "— χωρίς συνεργάτη";
    for (auto& p : parts) if (p.id == partnerId) cur = p.name;
    bool ch = false;
    ImGui::SetNextItemWidth(width);
    const ImVec2 cp = ImGui::GetCursorScreenPos(); UI_NOTE(id, cp, ImVec2(cp.x + width, cp.y + ImGui::GetFrameHeight()));
    if (ImGui::BeginCombo(id, cur.c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::Selectable("— χωρίς συνεργάτη", partnerId <= 0)) { partnerId = -1; ch = true; }
        for (auto& p : parts) { ImGui::PushID(p.id); if (ImGui::Selectable((p.name + (p.trade.empty() ? "" : "  ·  " + p.trade)).c_str(), p.id == partnerId)) { partnerId = p.id; ch = true; } ImGui::PopID(); }
        if (wantNewFor) { ImGui::Separator(); if (ImGui::Selectable("+ Νέος συνεργάτης πολυκατοικίας…")) *wantNewFor = line; }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered() && partnerId <= 0) ImGui::SetTooltip("Σε ποιον χρωστάει η πολυκατοικία αυτό το έξοδο (προαιρετικό)");
    return ch;
}
// the lines that name building partners: what is owed (costs still open) and what was paid (with the day)
static void DrawBuildingPartnerLines(const char* id, const std::vector<DataConn::BuildingPartnerLine>& lines, bool showBuilding);
static void DrawBuildingPartnerLines(const char* id, const std::vector<DataConn::BuildingPartnerLine>& lines, bool showBuilding) {
    using L = DataConn::BuildingPartnerLine;
    static std::map<std::string, ListView> gs;
    enum { BL_YM, BL_BLD, BL_PARTNER, BL_WHY, BL_AMT, BL_STATE, BL_PAID, BL_N };
    static const ListColDef cols[BL_N] = { LC("Μήνας"), LC("Πολυκατοικία"), LC("Συνεργάτης"), LC("Αιτία"), LC("Ποσό"), LC("Κατάσταση"), LC("Πληρώθηκε") };
    auto text = [showBuilding](const L& l, int c) -> std::string {
        switch (c) { case BL_YM: return ShowDate(l.ym); case BL_BLD: return showBuilding ? l.building : std::string(); case BL_PARTNER: return l.partner; case BL_WHY: return l.reason;
                     case BL_AMT: return Eur(l.amount); case BL_STATE: return l.status == "resolved" ? "Πληρώθηκε" : "Οφείλεται"; case BL_PAID: return l.status == "resolved" ? DateGr(l.paid_date) : std::string(); default: return ""; } };
    gs[id].Numbers({ {BL_AMT, LN_MONEY, true} });
    DrawMiniListN(id, gs[id], cols, BL_N, lines, text, [&](const L& l, int c) {
        if (c == BL_PARTNER) { if (LinkCell(l.partner)) g_bpCard = l.partner_id; }
        else if (c == BL_STATE) ImGui::TextColored(l.status == "resolved" ? kColIn : kColWeOwe, "%s", text(l, c).c_str());
        else if (c == BL_AMT) ImGui::TextColored(l.status == "resolved" ? kColOut : kColWeOwe, "%s", Eur(l.amount).c_str());
        else CellText(text(l, c).c_str()); }, [](const L& l) { OpenBillWindowById(l.bill_id, l.building_id, l.ym); },
        [](const L& l, int c) -> double { return c == BL_AMT ? l.amount : std::nan(""); });
}
// the partner's card: his details, what he is owed and was paid, every line that names him
void DrawBuildingPartnerCard() {
    if (g_bpCard <= 0) return;
    static Cached<DataConn::BuildingPartner> pc; static Cached<std::vector<DataConn::BuildingPartnerLine>> lc;
    const auto& p = pc.get(std::to_string(g_bpCard), [] { return g_app.conn->getBuildingPartner(g_bpCard); });
    if (p.id < 0) { g_bpCard = -1; return; }
    const auto& lines = lc.get(std::to_string(g_bpCard), [] { return g_app.conn->getBuildingPartnerLines(-1, g_bpCard, 0); });
    bool open = true;
    ImGui::SetNextWindowSize(ImVec2(820, 560), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(("Καρτέλα συνεργάτη πολυκατοικίας: " + p.name + "###bpcard").c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::SetWindowFontScale(1.25f); ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "%s", p.name.c_str()); ImGui::SetWindowFontScale(1.0f);
        if (!p.trade.empty()) { ImGui::SameLine(); ImGui::TextDisabled("· %s", p.trade.c_str()); }
        if (!p.active) { ImGui::SameLine(); ImGui::TextColored(kColOwed, "(διαγραμμένος)"); }
        ImGui::TextDisabled("Πολυκατοικία: %s", p.building.c_str());
        auto kv = [](const char* k, const std::string& v) { if (v.empty()) return; ImGui::TextDisabled("%s", k); ImGui::SameLine(110); ImGui::TextUnformatted(v.c_str()); };
        kv("Διεύθυνση", p.address); kv("Τηλέφωνο", p.phone); kv("Email", p.email); kv("ΑΦΜ", p.afm); kv("IBAN", IbanPretty(p.iban)); kv("Σημειώσεις", p.notes);
        for (auto& [k, x] : ExtraFromJson(p.extra_json)) kv(k.c_str(), x);
        if (p.active) { if (ImGui::Button("Επεξεργασία στοιχείων")) OpenBuildingPartnerEdit(p.building_id, p.id, 4); ImGui::SameLine(); }
        if (ImGui::Button("Κλείσιμο")) open = false;
        DrawBuildingPartnerDialog(4);
        if (ImGui::BeginTable("bpctiles", 3, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); StatTile("Του χρωστάμε", Eur(p.owed), p.owed > 0.005 ? kColWeOwe : kColMuted, "από κόστη που δεν πληρώθηκαν", ImVec2(ImGui::GetContentRegionAvail().x, 90));
            ImGui::TableNextColumn(); StatTile("Πληρώθηκε", Eur(p.paid), p.paid > 0.005 ? kColOut : kColMuted, p.last_paid.empty() ? "ακόμα τίποτα" : ("τελευταία " + DateGr(p.last_paid)).c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 90));
            ImGui::TableNextColumn(); StatTile("Γραμμές εξόδων", std::to_string(p.lines), ImVec4(0.55f, 0.75f, 1.0f, 1), nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 90));
            ImGui::EndTable();
        }
        SectionTitle("Τα έξοδα της πολυκατοικίας που τον αφορούν");
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("Οφείλεται όσο το κόστος του μήνα είναι ανοιχτό· πληρώνεται μαζί με την «Πληρωμή κόστους». Κλικ σε γραμμή: το κόστος του μήνα.");
        ImGui::PopStyleColor();
        if (lines.empty()) ImGui::TextDisabled("Κανένα έξοδο ακόμα.");
        else DrawBuildingPartnerLines("bpcardlines", lines, false);
    }
    ImGui::End();
    if (!open) g_bpCard = -1;
}

// ---- the building window's tab: its partners
void DrawBuildingPartnersTab(int bid) {
    static Cached<std::vector<DataConn::BuildingPartner>> pc;
    const auto& parts = pc.get(std::to_string(bid), [&] { return g_app.conn->getBuildingPartners(bid); });
    double owed = 0, paid = 0; for (auto& p : parts) { owed = FromCents(ToCents(owed) + ToCents(p.owed)); paid = FromCents(ToCents(paid) + ToCents(p.paid)); }
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.42f, 0.30f, 1));
    if (ImGui::Button("+ Νέος συνεργάτης πολυκατοικίας")) OpenBuildingPartnerEdit(bid, -1, 1);
    ImGui::PopStyleColor();
    ImGui::SameLine(); ImGui::TextDisabled("Όποιος πληρώνεται από την πολυκατοικία: ΔΕΗ, νερό, καθαριότητα, ανελκυστήρας... Οι ένοικοι χρωστάνε σε εμάς, εμείς σε αυτούς.");
    static std::string err; static int removeId = -1; static std::string removeName; static bool askRemove = false;
    DrawBuildingPartnerDialog(1);
    if (ImGui::BeginTable("bptiles", 3, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn(); StatTile("Συνεργάτες", std::to_string(parts.size()), ImVec4(0.55f, 0.75f, 1.0f, 1), nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 90));
        ImGui::TableNextColumn(); StatTile("Τους χρωστάμε", Eur(owed), owed > 0.005 ? kColWeOwe : kColMuted, "από κόστη μηνών που δεν πληρώθηκαν", ImVec2(ImGui::GetContentRegionAvail().x, 90));
        ImGui::TableNextColumn(); StatTile("Τους πληρώσαμε", Eur(paid), paid > 0.005 ? kColOut : kColMuted, "μαζί με το κόστος κάθε μήνα", ImVec2(ImGui::GetContentRegionAvail().x, 90));
        ImGui::EndTable();
    }
    if (!err.empty()) ImGui::TextColored(kColOut, "%s", err.c_str());
    if (parts.empty()) { ImGui::Spacing(); ImGui::TextDisabled("Κανένας συνεργάτης ακόμα. «+ Νέος συνεργάτης πολυκατοικίας» (ή αντιγραφή ενός δικού μας)."); }
    else {
        using P = DataConn::BuildingPartner;
        static std::map<int, ListView> gs;
        enum { BP_NAME, BP_TRADE, BP_PHONE, BP_EMAIL, BP_AFM, BP_IBAN, BP_ADDR, BP_OWED, BP_PAID, BP_LAST, BP_CREATED, BP_ACT, BP_N };
        static const ListColDef cols[BP_N] = { LC("Όνομα"), LC("Ειδικότητα"), LC("Τηλέφωνο"), LC("Email"), LC("ΑΦΜ"), LC("IBAN"), LC("Διεύθυνση"), LC("Του χρωστάμε"), LC("Πληρώσαμε"), LC("Τελευταία πληρωμή"), LC("Ημ/νία Εισαγωγής"), LCA };
        auto text = [](const P& p, int c) -> std::string {
            switch (c) { case BP_NAME: return p.name; case BP_TRADE: return p.trade; case BP_PHONE: return p.phone; case BP_EMAIL: return p.email; case BP_AFM: return p.afm; case BP_IBAN: return IbanPretty(p.iban);
                         case BP_ADDR: return p.address; case BP_OWED: return Eur(p.owed); case BP_PAID: return Eur(p.paid); case BP_LAST: return p.last_paid.empty() ? std::string() : DateGr(p.last_paid);
                         case BP_CREATED: return ShowDate(p.created_at.substr(0, 10)); default: return ""; } };
        const float rowH = ImGui::GetTextLineHeight() + ImGui::GetStyle().CellPadding.y * 2 + 2;
        const float boxH = std::clamp(ImGui::GetFrameHeightWithSpacing() * 2.6f + rowH * 2.2f + rowH * (float)std::min<size_t>(parts.size(), 10) + ImGui::GetStyle().ScrollbarSize,
                                      150.0f, std::max(150.0f, ImGui::GetContentRegionAvail().y * 0.55f));
        ImGui::BeginChild("##bplistbox", ImVec2(0, boxH), ImGuiChildFlags_None);
        auto text_num_bplist = [&](const P& p, int c) -> double {
            switch (c) { case BP_NAME: return std::nan(""); case BP_TRADE: return std::nan(""); case BP_PHONE: return std::nan(""); case BP_EMAIL: return std::nan(""); case BP_AFM: return std::nan(""); case BP_IBAN: return std::nan("");
                         case BP_ADDR: return std::nan(""); case BP_OWED: return (double)(p.owed); case BP_PAID: return (double)(p.paid); case BP_LAST: return std::nan("");
                         case BP_CREATED: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
        gs[bid].Numbers({ {BP_OWED, LN_MONEY, true}, {BP_PAID, LN_MONEY, false} });
        DrawMiniListN("bplist", gs[bid], cols, BP_N, parts, text, [&](const P& p, int c) {
            if (c == BP_NAME) { if (LinkCell(p.name)) g_bpCard = p.id; }
            else if (c == BP_OWED) { if (ToCents(p.owed) > 0) ImGui::TextColored(kColWeOwe, "%s", Eur(p.owed).c_str()); else ImGui::TextDisabled("—"); }
            else if (c == BP_PAID) { if (ToCents(p.paid) > 0) ImGui::TextColored(kColOut, "%s", Eur(p.paid).c_str()); else ImGui::TextDisabled("—"); }
            else if (c == BP_ACT) {
                if (ImGui::SmallButton("Επεξεργασία")) OpenBuildingPartnerEdit(bid, p.id, 1);
                ImGui::SameLine(); if (ImGui::SmallButton("Διαγραφή")) { removeId = p.id; removeName = p.name; err.clear(); askRemove = true; }
            }
            else CellText(text(p, c).c_str()); }, [](const P& p) { g_bpCard = p.id; }, text_num_bplist);
        ImGui::EndChild();
    }
    if (askRemove) { ImGui::OpenPopup("Διαγραφή συνεργάτη πολυκατοικίας"); askRemove = false; }     // opened here: the same id scope as the popup
    if (ImGui::BeginPopupModal("Διαγραφή συνεργάτη πολυκατοικίας", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Διαγραφή του «%s» από τους συνεργάτες της πολυκατοικίας;", removeName.c_str());
        ImGui::TextDisabled("Κρύβεται από τις λίστες· τα έξοδα που τον αναφέρουν μένουν όπως ήταν.");
        if (ImGui::Button("Διαγραφή", ImVec2(150, 0))) { if (!g_app.conn->removeBuildingPartner(removeId)) err = g_app.conn->takeLastError(); removeId = -1; ImGui::CloseCurrentPopup(); }
        ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(120, 0))) { removeId = -1; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    static Cached<std::vector<DataConn::BuildingPartnerLine>> lc;
    const auto& lines = lc.get(std::to_string(bid), [&] { return g_app.conn->getBuildingPartnerLines(bid, -1, 0); });
    SectionTitle("Τι χρωστάει η πολυκατοικία και τι πλήρωσε");
    if (lines.empty()) ImGui::TextDisabled("Κανένα έξοδο με συνεργάτη ακόμα. Στην «+ Καταχώριση εξόδων μήνα» κάθε γραμμή μπορεί να έχει συνεργάτη.");
    else DrawBuildingPartnerLines(("bplines" + std::to_string(bid)).c_str(), lines, false);
}

// ---- the building window's tab: the shortcuts for logging next month's costs
void DrawExpenseShortcutsTab(int bid) {
    static Cached<std::vector<DataConn::ExpenseShortcut>> sc;
    const auto& list = sc.get(std::to_string(bid), [&] { return g_app.conn->getExpenseShortcuts(bid); });
    static DataConn::ExpenseShortcut ed; static TextBuf edLabel, edAmt; static std::string err; static bool ask = false;
    auto open = [&](const DataConn::ExpenseShortcut* x) { ed = x ? *x : DataConn::ExpenseShortcut{}; ed.building_id = bid; edLabel.set(ed.label); edAmt.set(x ? FormatMoney(ed.amount) : ""); err.clear(); ask = true; };
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.42f, 0.30f, 1));
    if (ImGui::Button("+ Νέα συντόμευση")) open(nullptr);
    ImGui::PopStyleColor();
    ImGui::SameLine(); ImGui::TextDisabled("Ό,τι καταχωρίζεται στα έξοδα του μήνα μένει εδώ με την τελευταία τιμή του και ξαναμπαίνει με ένα κλικ τον επόμενο μήνα (όλα αλλάζουν).");
    auto popup = [&]() {
    if (ask) { ImGui::OpenPopup("Συντόμευση εξόδου"); ask = false; }
    if (ImGui::BeginPopupModal("Συντόμευση εξόδου", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::SetNextItemWidth(320); ImGui::InputTextWithHint("Αιτία", "π.χ. ΔΕΗ κοινοχρήστων", edLabel.data, sizeof(edLabel.data));
        ImGui::SetNextItemWidth(140); ImGui::InputTextWithHint("Προτεινόμενη τιμή (€)", "0,00", edAmt.data, sizeof(edAmt.data));
        ImGui::AlignTextToFramePadding(); CellText("Συνεργάτης:"); ImGui::SameLine(); BuildingPartnerCombo("##scp", bid, ed.partner_id, 260);
        double v = 0; const bool okAmt = edAmt.str().empty() || (ParseMoney(edAmt.str(), v) && ToCents(v) >= 0);
        if (!okAmt) ImGui::TextColored(kColOut, "Μη έγκυρο ποσό.");
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", err.c_str());
        ImGui::BeginDisabled(edLabel.str().find_first_not_of(" \t") == std::string::npos || !okAmt);
        if (ImGui::Button("Αποθήκευση", ImVec2(150, 0))) { ed.label = edLabel.str(); ed.amount = v; if (g_app.conn->saveExpenseShortcut(ed) > 0) ImGui::CloseCurrentPopup(); else err = g_app.conn->takeLastError(); }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (ImGui::Button("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    } };
    if (list.empty()) { ImGui::Spacing(); ImGui::TextDisabled("Καμία συντόμευση ακόμα: δημιουργούνται μόνες τους με την πρώτη «+ Καταχώριση εξόδων μήνα»."); popup(); return; }
    using X = DataConn::ExpenseShortcut;
    static std::map<int, ListView> gs;
    enum { ES_LABEL, ES_AMT, ES_PARTNER, ES_USES, ES_LAST, ES_ACT, ES_N };
    static const ListColDef cols[ES_N] = { LC("Αιτία"), LC("Προτεινόμενη τιμή"), LC("Συνεργάτης"), LC("Χρήσεις"), LC("Τελευταία χρήση"), LCA };
    auto text = [](const X& x, int c) -> std::string { switch (c) { case ES_LABEL: return x.label; case ES_AMT: return Eur(x.amount); case ES_PARTNER: return x.partner; case ES_USES: return std::to_string(x.uses); case ES_LAST: return x.last_used.empty() ? std::string() : DateGr(x.last_used); default: return ""; } };
    static int delId = -1;
    auto text_num_eslist = [&](const X& x, int c) -> double { switch (c) { case ES_LABEL: return std::nan(""); case ES_AMT: return (double)(x.amount); case ES_PARTNER: return std::nan(""); case ES_USES: return (double)(x.uses); case ES_LAST: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
    gs[bid].Numbers({ {ES_AMT, LN_MONEY, true}, {ES_USES, LN_INT, false} });
    DrawMiniListN("eslist", gs[bid], cols, ES_N, list, text, [&](const X& x, int c) {
        if (c == ES_PARTNER) { if (x.partner_id > 0) { if (LinkCell(x.partner)) g_bpCard = x.partner_id; } else ImGui::TextDisabled("—"); }
        else if (c == ES_ACT) { if (ImGui::SmallButton("Επεξεργασία")) open(&x); ImGui::SameLine(); if (ImGui::SmallButton("Διαγραφή")) delId = x.id; }
        else CellText(text(x, c).c_str()); }, [](const X&) {}, text_num_eslist);
    if (delId > 0) { g_app.conn->removeExpenseShortcut(delId); delId = -1; }
    popup();                                                  // once per frame, at the tab's own level (also for an edit asked from inside the list)
}

// the building partners of every building, for the money sections (Χρεώσεις / Πληρωμές / Αποδείξεις). state: 0 all, 1 owed, 2 paid
void DrawBuildingPartnersLedger(const char* id, int defaultState) {
    struct St { int building = -1, partner = -1, state = -1; };
    static std::map<std::string, St> sts; St& s = sts[id];
    if (s.state < 0) s.state = defaultState;
    ImGui::PushID(id);
    ImGui::TextDisabled("Οι συνεργάτες των πολυκατοικιών που διαχειριζόμαστε: τι τους χρωστάει κάθε πολυκατοικία (κόστη μηνών ανοιχτά) και τι τους πληρώθηκε (με την «Πληρωμή κόστους»).");
    ImGui::AlignTextToFramePadding(); CellText("Πολυκατοικία:"); ImGui::SameLine();
    if (PickBuilding("bplb", s.building, 280, "Όλες")) s.partner = -1;
    ImGui::SameLine(); ImGui::SetNextItemWidth(170); ImGui::Combo("##st", &s.state, "Όλα\0Τους χρωστάμε\0Πληρώθηκαν\0");
    static Cached<std::vector<DataConn::BuildingPartner>> pc;
    const auto& parts = pc.get(std::string(id) + "|" + std::to_string(s.building), [&] { return g_app.conn->getBuildingPartners(s.building > 0 ? s.building : -1, true); });
    ImGui::SameLine();
    {   std::string cur = "Όλοι οι συνεργάτες"; for (auto& p : parts) if (p.id == s.partner) cur = p.name + " · " + p.building;
        ImGui::SetNextItemWidth(280);
        if (ImGui::BeginCombo("##bpp", cur.c_str(), ImGuiComboFlags_HeightLarge)) {
            if (ImGui::Selectable("Όλοι οι συνεργάτες", s.partner < 0)) s.partner = -1;
            for (auto& p : parts) { ImGui::PushID(p.id); if (ImGui::Selectable((p.name + "  ·  " + p.building).c_str(), p.id == s.partner)) s.partner = p.id; ImGui::PopID(); }
            ImGui::EndCombo();
        }
    }
    double owed = 0, paid = 0; for (auto& p : parts) if (s.partner < 0 || p.id == s.partner) { owed = FromCents(ToCents(owed) + ToCents(p.owed)); paid = FromCents(ToCents(paid) + ToCents(p.paid)); }
    ImGui::TextColored(kColWeOwe, "Χρωστάνε οι πολυκατοικίες: %s", Eur(owed).c_str()); ImGui::SameLine(); ImGui::TextColored(kColOut, "· πληρώθηκαν: %s", Eur(paid).c_str());
    ImGui::SameLine(); ImGui::TextDisabled("· %d συνεργάτες", (int)parts.size());
    static Cached<std::vector<DataConn::BuildingPartnerLine>> lc;
    const auto& lines = lc.get(std::string(id) + "|" + std::to_string(s.building) + "|" + std::to_string(s.partner) + "|" + std::to_string(s.state),
                               [&] { return g_app.conn->getBuildingPartnerLines(s.building > 0 ? s.building : -1, s.partner, s.state); });
    if (parts.empty()) ImGui::TextDisabled("Καμία πολυκατοικία δεν έχει δικούς της συνεργάτες ακόμα (Διαχείριση › πολυκατοικία › Συνεργάτες πολυκατοικίας).");
    else if (lines.empty()) ImGui::TextDisabled("Καμία γραμμή εξόδων με αυτά τα φίλτρα.");
    else DrawBuildingPartnerLines("lines", lines, true);
    ImGui::PopID();
}

void DrawNewBillPopup(int bid) {
    static std::string ym;
    if (ImGui::IsWindowAppearing()) ym = CurrentDateString().substr(0, 7);
    struct R { TextBuf why, amt; int partner = -1; bool keep = true; };
    struct S { int user, apt; std::string name, apt_label; TextBuf amt; };
    static std::vector<R> reasons; static std::vector<S> shares; static TextBuf note; static std::string err;
    static int newPartnerFor = -1;                    // the line whose "+ Νέος συνεργάτης" was chosen
    static int split = 0;                             // 0 analysis to the residents, 1 the whole building as one (chosen each month)
    if (ImGui::IsWindowAppearing()) {
        reasons.clear(); reasons.emplace_back(); shares.clear(); note.set(""); err.clear(); newPartnerFor = -1; split = 0;
        for (auto& r : g_app.conn->getResidents(bid, false)) { S x; x.user = r.user_id; x.apt = r.apartment_id; x.name = r.full_name; x.apt_label = r.apartment; shares.push_back(x); }
        std::sort(shares.begin(), shares.end(), [](const S& a, const S& b) { return a.apt_label < b.apt_label; });
    }
    {   auto shift = [&](int k) { int y = std::atoi(ym.substr(0, 4).c_str()), m = std::atoi(ym.substr(5, 2).c_str()) + k; if (m < 1) { m = 12; y--; } if (m > 12) { m = 1; y++; } char t[16]; std::snprintf(t, sizeof(t), "%04d-%02d", y, m); ym = t; };
        ImGui::AlignTextToFramePadding(); CellText("Μήνας:"); ImGui::SameLine();
        if (ImGui::ArrowButton("##bym0", ImGuiDir_Left)) shift(-1);
        ImGui::SameLine(); ImGui::Text("%s", ShowDate(ym).c_str()); ImGui::SameLine();
        if (ImGui::ArrowButton("##bym1", ImGuiDir_Right)) shift(1);
        ImGui::SameLine(); ImGui::TextDisabled("· οι ένοικοι χρωστάνε αμέσως το μερίδιό τους."); }
    // a line from a shortcut (or a suggestion): into the empty last line, or a new one
    auto addLine = [&](const std::string& why, double amount, int partner) {
        if (reasons.empty() || !reasons.back().why.str().empty() || !reasons.back().amt.str().empty()) reasons.emplace_back();
        R& r = reasons.back(); r.why.set(why); r.amt.set(ToCents(amount) > 0 ? FormatMoney(amount) : std::string()); r.partner = partner; r.keep = true;
    };
    auto hasLine = [&](const std::string& why) { const std::string f = FoldGreek(why); for (auto& r : reasons) if (FoldGreek(r.why.str()) == f) return true; return false; };
    {   // the shortcuts of this building: what was logged before, with the last price (one click puts it in, everything stays editable)
        static Cached<std::vector<DataConn::ExpenseShortcut>> sc;
        const auto& list = sc.get(std::to_string(bid), [&] { return g_app.conn->getExpenseShortcuts(bid); });
        if (!list.empty()) {
            SectionTitle("Συντομεύσεις: τα έξοδα που καταχωρίσατε παλιότερα · κλικ = προσθήκη (η τιμή αλλάζει)");
            if (ImGui::SmallButton("+ Όλες")) for (auto& x : list) if (!hasLine(x.label)) addLine(x.label, x.amount, x.partner_id);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Όλες οι συντομεύσεις μαζί, με τις τελευταίες τιμές τους");
            ImGui::SameLine();
            const float wrapW = 690.0f, sp = ImGui::GetStyle().ItemSpacing.x; float x = ImGui::CalcTextSize("+ Όλες").x + 2 * ImGui::GetStyle().FramePadding.x + sp;
            for (auto& s : list) {
                const std::string lbl = s.label + "  " + (ToCents(s.amount) > 0 ? Eur(s.amount) : std::string("—")) + (s.partner_id > 0 ? "  · " + s.partner : std::string());
                const float w = ImGui::CalcTextSize(lbl.c_str()).x + 2 * ImGui::GetStyle().FramePadding.x;
                if (x > 0 && x + w > wrapW) x = 0; else if (x > 0) ImGui::SameLine();
                const bool used = hasLine(s.label);
                ImGui::PushID(s.id);
                ImGui::PushStyleColor(ImGuiCol_Button, used ? ImVec4(0.20f, 0.24f, 0.30f, 1) : ImVec4(0.22f, 0.36f, 0.50f, 1));
                ImGui::BeginDisabled(used);
                if (ImGui::SmallButton(lbl.c_str())) addLine(s.label, s.amount, s.partner_id);
                ImGui::EndDisabled();
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(used ? "Είναι ήδη στα έξοδα του μήνα" : "Χρησιμοποιήθηκε %d φορές%s", s.uses, s.last_used.empty() ? "" : (", τελευταία " + DateGr(s.last_used)).c_str());
                ImGui::PopID();
                x += w + sp;
            }
        }
    }
    {   // the automation: what WE charged the building (its debts and what we offered in the last 30 days), found by itself as the
        // popup opens. Always shown as one line with the count; expanded, each one can be added (nothing joins the cost unless added).
        static std::vector<DataConn::BillSuggestion> sug; static std::set<int> added;
        if (ImGui::IsWindowAppearing()) { sug = g_app.conn->billSuggestions(bid); added.clear(); }
        ImGui::Spacing();
        const std::string head = "Αυτοματισμός: βρέθηκαν " + std::to_string(sug.size()) + (sug.size() == 1 ? " χρέωση μας" : " χρεώσεις μας") +
                                 " προς την πολυκατοικία (οφειλές και τελευταίες 30 ημέρες)###billauto";
        ImGui::PushStyleColor(ImGuiCol_Text, sug.empty() ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled) : ImVec4(0.95f, 0.80f, 0.45f, 1));
        if (ImGui::IsWindowAppearing()) ImGui::SetNextItemOpen(false);                 // closed each time: the count says enough
        const bool openAuto = ImGui::CollapsingHeader(head.c_str());
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ό,τι χρεώσαμε εμείς στην πολυκατοικία βρίσκεται μόνο του. Ανοίξτε για να τα δείτε και να προσθέσετε όποιο θέλετε στα έξοδα του μήνα.");
        if (openAuto && sug.empty()) ImGui::TextDisabled("Καμία χρέωση μας προς την πολυκατοικία (ούτε οφειλή ούτε κάτι τις τελευταίες 30 ημέρες).");
        if (openAuto && !sug.empty()) {
            if (ImGui::SmallButton("+ Προσθήκη όλων")) for (auto& b : sug) if (!added.count(b.charge_id)) {
                addLine(b.label, ToCents(b.owed) > 0 ? b.owed : b.due, -1); reasons.back().keep = false; added.insert(b.charge_id); }
            ImGui::BeginChild("##billsug", ImVec2(690, std::min(130.0f, 26.0f * (float)sug.size() + 8.0f)));
            for (auto& b : sug) {
                ImGui::PushID(b.charge_id);
                const double amount = ToCents(b.owed) > 0 ? b.owed : b.due;
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%s%s · %s", b.contract ? "Σύμβαση: " : "", b.label.c_str(), DateGr(b.date).c_str()); ImGui::SameLine(360);
                if (ToCents(b.owed) > 0) ImGui::TextColored(kColOwed, "χρωστάει %s", Eur(b.owed).c_str()); else ImGui::TextDisabled("εξοφλημένο %s", Eur(b.due).c_str());
                ImGui::SameLine(540);
                if (added.count(b.charge_id)) ImGui::TextDisabled("προστέθηκε");
                else if (ImGui::SmallButton("Προσθήκη")) { addLine(b.label, amount, -1); reasons.back().keep = false; added.insert(b.charge_id); }
                ImGui::PopID();
            }
            ImGui::EndChild();
        }
    }
    long long total = 0, sum = 0; bool ok = true;
    SectionTitle("Ανάλυση εξόδων (αιτία, ποσό, σε ποιον τα χρωστάει η πολυκατοικία)");
    ImGui::TextDisabled("Το αστέρι: η γραμμή μένει ως συντόμευση για τον επόμενο μήνα (με αυτή την τιμή και τον συνεργάτη).");
    for (size_t i = 0; i < reasons.size(); ) {
        ImGui::PushID((int)i);
        ImGui::SetNextItemWidth(250); ImGui::InputTextWithHint("##w", "αιτία (π.χ. ΔΕΗ κοινοχρήστων)", reasons[i].why.data, sizeof(reasons[i].why.data)); ImGui::SameLine();
        ImGui::SetNextItemWidth(100); ImGui::InputTextWithHint("##a", "ποσό", reasons[i].amt.data, sizeof(reasons[i].amt.data)); ImGui::SameLine();
        int want = -1;
        BuildingPartnerCombo("##p", bid, reasons[i].partner, 210, &want, (int)i); ImGui::SameLine();
        if (want >= 0) { newPartnerFor = want; OpenBuildingPartnerEdit(bid, -1, 2); }
        StarToggle("##keep", &reasons[i].keep, "Θα μείνει ως συντόμευση για τον επόμενο μήνα (κλικ: όχι)", "Μόνο αυτή τη φορά (κλικ: να μείνει ως συντόμευση)");
        ImGui::SameLine();
        double v = 0; if (!ParseMoney(reasons[i].amt.str(), v) || ToCents(v) <= 0 || reasons[i].why.str().empty()) ok = false; else total += ToCents(v);
        bool gone = ImGui::SmallButton("x") && reasons.size() > 1;
        ImGui::PopID();
        if (gone) reasons.erase(reasons.begin() + i); else i++;
    }
    DrawBuildingPartnerDialog(2);
    if (newPartnerFor >= 0 && g_bpCreated > 0) { if (newPartnerFor < (int)reasons.size()) reasons[newPartnerFor].partner = g_bpCreated; newPartnerFor = -1; g_bpCreated = -1; }
    else if (newPartnerFor >= 0 && g_bpReq != 2 && !ImGui::IsPopupOpen("Συνεργάτης πολυκατοικίας")) newPartnerFor = -1;      // the dialog was closed without saving
    if (ImGui::SmallButton("+ Προσθήκη εξόδου")) reasons.emplace_back();
    ImGui::SetWindowFontScale(1.15f); ImGui::TextColored(kColOut, "Σύνολο εξόδων: %s", Eur(FromCents(total)).c_str()); ImGui::SetWindowFontScale(1.0f);
    {   long long toPartners = 0; for (auto& r : reasons) { double v = 0; if (r.partner > 0 && ParseMoney(r.amt.str(), v)) toPartners += ToCents(v); }
        if (toPartners > 0) { ImGui::SameLine(); ImGui::TextColored(kColWeOwe, "  · σε συνεργάτες της πολυκατοικίας %s", Eur(FromCents(toPartners)).c_str()); } }
    SectionTitle("Ποιος χρωστάει τα έξοδα του μήνα");
    ImGui::RadioButton("Ανάλυση στους ενοίκους", &split, 0);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Κάθε ένοικος χρωστάει το μερίδιό του");
    ImGui::SameLine(); ImGui::RadioButton("Όλη η πολυκατοικία (ένα σύνολο)", &split, 1);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Χωρίς ανάλυση: τα έξοδα χρεώνονται στην πολυκατοικία ως ένα σύνολο,\nσαν ένα διαμέρισμα που χρωστάει. Ο επόμενος μήνας διαλέγει ξανά.");
    const bool whole = split == 1;
    if (whole) {
        ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "Όλη η πολυκατοικία χρωστάει %s", Eur(FromCents(total)).c_str());
        ImGui::SameLine(); ImGui::TextDisabled("· μία γραμμή, χωρίς μερίδια ενοίκων");
    }
    else if (shares.empty()) ImGui::TextColored(kColOwed, "Η πολυκατοικία δεν έχει ενοίκους (Διαμερίσματα & ένοικοι). Διαλέξτε «Όλη η πολυκατοικία».");
    else if (ImGui::SmallButton("Ίσα σε όλους")) {
        const long long each = total / (long long)shares.size(), rest = total - each * (long long)shares.size();
        for (size_t i = 0; i < shares.size(); i++) shares[i].amt.set(FormatMoney(FromCents(each + ((long long)i < rest ? 1 : 0))));
    }
    if (!whole) {
    ImGui::BeginChild("##billshares", ImVec2(690, std::min(300.0f, ImGui::GetFrameHeightWithSpacing() * (float)shares.size() + 8.0f)));
    for (size_t i = 0; i < shares.size(); i++) {
        ImGui::PushID((int)i);
        ImGui::AlignTextToFramePadding(); ImGui::Text("%s · %s", shares[i].apt_label.c_str(), shares[i].name.c_str()); ImGui::SameLine(420);
        ImGui::SetNextItemWidth(110); ImGui::InputTextWithHint("##s", "ποσό", shares[i].amt.data, sizeof(shares[i].amt.data));
        double v = 0; if (!shares[i].amt.str().empty()) { if (!ParseMoney(shares[i].amt.str(), v) || ToCents(v) < 0) ok = false; else sum += ToCents(v); }
        ImGui::PopID();
    }
    ImGui::EndChild();
    }
    const bool match = total > 0 && (whole || sum == total);
    if (!whole) ImGui::TextColored(match ? kColIn : kColOwed, "Μερίδια %s από %s%s", Eur(FromCents(sum)).c_str(), Eur(FromCents(total)).c_str(), match ? "" : " · πρέπει να είναι ίσα");
    ImGui::InputText("Σημείωση", note.data, sizeof(note.data));
    if (!err.empty()) ImGui::TextColored(kColOut, "%s", err.c_str());
    ImGui::BeginDisabled(!ok || !match);
    if (ImGui::Button(whole ? "Καταχώριση και χρέωση πολυκατοικίας" : "Καταχώριση και χρέωση ενοίκων", ImVec2(280, 0))) {
        std::vector<DataConn::BillReason> rs, keep;
        for (auto& r : reasons) { DataConn::BillReason x; x.reason = r.why.str(); ParseMoney(r.amt.str(), x.amount); x.partner_id = r.partner; rs.push_back(x); if (r.keep) keep.push_back(x); }
        std::vector<JointShare> sh;          // empty = the whole building as one
        if (!whole) for (auto& x : shares) { double v = 0; if (!x.amt.str().empty()) ParseMoney(x.amt.str(), v); if (ToCents(v) <= 0) continue; JointShare j; j.apartment_id = x.apt; j.user_id = x.user; j.amount = v; sh.push_back(j); }
        if (g_app.conn->addMonthlyBill(bid, ym, note.str(), rs, sh) > 0) {
            if (!keep.empty() && !g_app.conn->rememberExpenseShortcuts(bid, keep)) g_app.conn->takeLastError();     // the cost is logged; a shortcut failing is not worth a refusal
            ImGui::CloseCurrentPopup();
        } else err = g_app.conn->takeLastError();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(); if (ImGui::Button("Ακύρωση", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
}

// One logged cost in its own window: the whole of it, with the reasons, every resident's part and paying the cost.
struct BillWin { int id, building; std::string ym; };
static std::vector<BillWin> g_billWins;
void OpenBillWindow(const DataConn::MonthlyBill& b) {
    for (auto& w : g_billWins) if (w.id == b.id) return;
    g_billWins.push_back({b.id, b.building_id, b.ym});
}
void OpenBillWindowById(int billId, int buildingId, const std::string& ym) {
    for (auto& w : g_billWins) if (w.id == billId) return;
    g_billWins.push_back({billId, buildingId, ym});
}
void DrawBillShares(const char* id, const std::vector<DataConn::BillShare>& shares) {
    static std::map<std::string, ListView> gs; static const ListColDef cols[6] = { LC("Διαμ."), LC("Ένοικος"), LC("Μερίδιο"), LC("Πλήρωσε"), LC("Οφείλει"), LCA };
    auto text = [](const DataConn::BillShare& x, int c) -> std::string { switch (c) { case 0: return x.apartment; case 1: return x.name; case 2: return Eur(x.amount); case 3: return Eur(x.paid); case 4: return Eur(x.balance); default: return ""; } };
    gs[id].Numbers({ {2, LN_MONEY, true}, {3, LN_MONEY, false}, {4, LN_MONEY, false} });
    DrawMiniListN(id, gs[id], cols, 6, shares, text, [&](const DataConn::BillShare& x, int c) {
        if (c == 1) { if (LinkCell(x.name)) { if (x.apartment_id > 0) OpenResident(x.user_id); else OpenUserProfile(x.user_id); } }
        else if (c == 0 && x.apartment_id <= 0) ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "%s", x.apartment.c_str());
        else if (c == 3) { if (ToCents(x.paid) > 0) ImGui::TextColored(kColIn, "%s", Eur(x.paid).c_str()); else ImGui::TextDisabled("—"); }
        else if (c == 4) { if (ToCents(x.balance) > 0) ImGui::TextColored(kColOwed, "%s", Eur(x.balance).c_str()); else ImGui::TextDisabled("—"); }
        else if (c == 5) { if (ToCents(x.balance) > 0 && ImGui::SmallButton("Είσπραξη")) { DataConn::ContractInstallment in; in.charges = x.charges; CollectInstallments(x.user_id, {in}); } }
        else CellText(text(x, c).c_str()); }, [](const DataConn::BillShare&) {},
        [](const DataConn::BillShare& x, int c) -> double { return c == 2 ? x.amount : c == 3 ? x.paid : c == 4 ? x.balance : std::nan(""); });
}
void DrawBillReasons(const char* id, const std::vector<DataConn::BillReason>& reasons, bool paid, const std::string& paidDate) {
    static std::map<std::string, ListView> gs; static const ListColDef cols[4] = { LC("Αιτία"), LC("Συνεργάτης"), LC("Ποσό"), LC("Κατάσταση") };
    auto text = [paid, paidDate](const DataConn::BillReason& r, int c) -> std::string {
        switch (c) { case 0: return r.reason; case 1: return r.partner; case 2: return Eur(r.amount);
                     case 3: return r.partner_id > 0 ? (paid ? "Πληρώθηκε " + DateGr(paidDate) : std::string("Του χρωστάμε")) : std::string(); default: return ""; } };
    gs[id].Numbers({ {2, LN_MONEY, true} });
    DrawMiniListN(id, gs[id], cols, 4, reasons, text, [&](const DataConn::BillReason& r, int c) {
        if (c == 1) { if (r.partner_id > 0) { if (LinkCell(r.partner)) g_bpCard = r.partner_id; } else ImGui::TextDisabled("—"); }
        else if (c == 3) { if (r.partner_id > 0) ImGui::TextColored(paid ? kColIn : kColWeOwe, "%s", text(r, c).c_str()); }
        else CellText(text(r, c).c_str()); }, [](const DataConn::BillReason&) {},
        [](const DataConn::BillReason& r, int c) -> double { return c == 2 ? r.amount : std::nan(""); });
}
void DrawBillWindows() {
    std::vector<BillWin> wins = g_billWins;
    for (auto& w : wins) {
        struct V { DataConn::MonthlyBill b; double deposit = 0; std::vector<DataConn::BillReason> reasons; std::vector<DataConn::BillShare> shares; };
        static std::map<int, Cached<V>> cache;
        const V& v = cache[w.id].get("", [&] { V x; for (auto& b : g_app.conn->getMonthlyBills(w.building, w.ym)) if (b.id == w.id) x.b = b;
            x.deposit = g_app.conn->getFundBalance(w.building); x.reasons = g_app.conn->getBillReasons(w.id); x.shares = g_app.conn->getBillShares(w.id); return x; });
        const auto& b = v.b;
        bool open = true;
        ImGui::SetNextWindowSize(ImVec2(680, 560), ImGuiCond_FirstUseEver);
        std::string title = "Έξοδα " + w.ym + "###billwin_" + std::to_string(w.id);
        if (b.id <= 0) { const int gone = w.id; g_billWins.erase(std::remove_if(g_billWins.begin(), g_billWins.end(), [gone](const BillWin& x) { return x.id == gone; }), g_billWins.end()); continue; }      // it was cancelled
        if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
            const bool res = b.status == "resolved";
            ImGui::Text("Σύνολο %s", Eur(b.total).c_str()); ImGui::SameLine(); ImGui::TextColored(kColIn, "· εισπράχθηκαν %s", Eur(b.collected).c_str());
            if (ToCents(b.owed) > 0) { ImGui::SameLine(); ImGui::TextColored(kColOwed, res ? "· οφειλές προς το αποθεματικό %s" : "· οφειλές %s", Eur(b.owed).c_str()); }
            if (res) { ImGui::TextColored(kColIn, "Πληρώθηκε %s", DateGr(b.resolved_date).c_str()); if (ToCents(b.covered) > 0) { ImGui::SameLine(); ImGui::TextDisabled("(από το αποθεματικό %s)", Eur(b.covered).c_str()); } }
            else {
                ImGui::TextColored(kColWeOwe, "Ενεργό κόστος"); ImGui::SameLine();
                {   double toP = 0; for (auto& r : v.reasons) if (r.partner_id > 0) toP = FromCents(ToCents(toP) + ToCents(r.amount));
                    if (ToCents(toP) > 0) { ImGui::TextColored(kColWeOwe, "· σε συνεργάτες %s", Eur(toP).c_str()); ImGui::SameLine(); } }
                if (ToCents(b.collected) == 0) {
                    if (ImGui::SmallButton("Ακύρωση καταχώρισης")) { const int bid2 = w.id; const std::string lbl = "Έξοδα " + w.ym + " · " + Eur(b.total);
                        RequestConfirm("Ακύρωση καταχώρισης", { {"Κόστος", lbl, "(ακύρωση)"} }, [bid2]() { g_app.conn->cancelMonthlyBill(bid2); }); }
                    ImGui::SameLine();
                }
                static std::string err;
                if (ImGui::SmallButton("Πληρωμή κόστους")) { err.clear(); ImGui::OpenPopup("Πληρωμή κόστους"); }
                if (ImGui::BeginPopupModal("Πληρωμή κόστους", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::Text("Κόστος %s · εισπράχθηκαν %s", Eur(b.total).c_str(), Eur(b.collected).c_str());
                    const bool shortfall = ToCents(b.owed) > 0, enough = ToCents(b.owed) <= ToCents(v.deposit);
                    if (shortfall) {
                        ImGui::TextColored(kColOwed, "Λείπουν %s · αποθεματικό %s", Eur(b.owed).c_str(), Eur(v.deposit).c_str());
                        ImGui::TextWrapped("Τα %s θα καλυφθούν από το αποθεματικό. Οι οφειλές των ενοίκων μένουν και, όταν πληρωθούν, επιστρέφουν στο αποθεματικό.", Eur(b.owed).c_str());
                        if (!enough) ImGui::TextColored(kColOut, "Το αποθεματικό δεν φτάνει. Ενημερώστε το ή εισπράξτε πρώτα.");
                    } else ImGui::TextColored(kColIn, "Εισπράχθηκε όλο το ποσό.");
                    if (!err.empty()) ImGui::TextColored(kColOut, "%s", err.c_str());
                    ImGui::BeginDisabled(!enough);
                    if (ImGui::Button(shortfall ? "Πληρωμή με χρήση αποθεματικού" : "Πληρωμή", ImVec2(280, 0))) {
                        if (g_app.conn->resolveMonthlyBill(w.id, CurrentDateString())) ImGui::CloseCurrentPopup(); else err = g_app.conn->takeLastError();
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(100, 0))) ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
            }
            if (!b.note.empty()) ImGui::TextDisabled("%s", b.note.c_str());
            if (ImGui::SmallButton("Κλείσιμο")) open = false;
            SectionTitle("Ανάλυση εξόδων");
            DrawBillReasons(("why" + std::to_string(w.id)).c_str(), v.reasons, res, b.resolved_date);
            SectionTitle(b.whole ? "Όλη η πολυκατοικία (χωρίς ανάλυση στους ενοίκους)" : "Ανά ένοικο");
            DrawBillShares(("who" + std::to_string(w.id)).c_str(), v.shares);
        }
        ImGui::End();
        if (!open) { const int id = w.id; g_billWins.erase(std::remove_if(g_billWins.begin(), g_billWins.end(), [id](const BillWin& x) { return x.id == id; }), g_billWins.end()); }
    }
}