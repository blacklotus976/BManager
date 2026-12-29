// Διαχείριση: building partners, expense shortcuts, the monthly expenses (new month, month windows).
#include "Validate.h"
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
    if (!BeginModalFit("Συνεργάτης πολυκατοικίας", nullptr, ImGuiWindowFlags_None)) return;
    const bool isNew = g_bpEdit.id < 0;
    ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "%s", g_app.conn->getBuildingById(g_bpEdit.building_id).address.c_str());
    ImGui::SameLine(); ImGui::TextDisabled(isNew ? "· νέος συνεργάτης της πολυκατοικίας" : "· επεξεργασία");
    if (isNew) {   // start from one of our partners: the details are copied, the two stay separate from then on
        static PickerState ps;
        if (ImGui::Button("Αντιγραφή από τους συνεργάτες μας  ▼")) { ps = PickerState{}; ImGui::OpenPopup("bpcopy"); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ένας από τους δικούς μας συνεργάτες γίνεται και συνεργάτης της πολυκατοικίας (αντίγραφο των στοιχείων του).");
        PickerPopup("bpcopy", ps, "Αναζήτηση συνεργάτη…", [&](const std::string& q, int off, bool& done) {
            static Cached<std::pair<std::vector<Partner>, int>> cache;
            const auto& res = cache.get(q + "#" + std::to_string(off), [&] { return std::make_pair(g_app.conn->pagePartners(q, true, {}, off, PickRows()), g_app.conn->countPartners(q, true)); });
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
        ImGui::SetNextItemWidth(w); UiInputTextWithHint(id, hint, b.data, sizeof(b.data));
    };
    field("Όνομα:", "##bpn", bp_name, "π.χ. ΔΕΗ, Καθαρίστρια Μαρία, Ανελκυστήρες Α.Ε.");
    field("Ειδικότητα:", "##bpt", bp_trade, "π.χ. ρεύμα, καθαριότητα, ανελκυστήρας");
    field("Τηλέφωνο:", "##bpp", bp_phone, "", 200.0f);
    ImGui::AlignTextToFramePadding(); CellText("Σημειώσεις:"); ImGui::SameLine(120);
    UiInputTextMultiline("##bpno", bp_notes.data, sizeof(bp_notes.data), ImVec2(380, 54));
    // anything else, as the office wants it: name -> value, nothing checked (like a client's «Επιπλέον στοιχεία»)
    SectionTitle("Επιπλέον στοιχεία (όνομα → τιμή)");
    for (size_t i = 0; i < bp_extra.size(); ) {
        ImGui::PushID((int)i);
        ImGui::SetNextItemWidth(160); UiInputTextWithHint("##xk", "όνομα (π.χ. IBAN)", bp_extra[i].k.data, sizeof(bp_extra[i].k.data)); ImGui::SameLine();
        ImGui::SetNextItemWidth(250); UiInputTextWithHint("##xv", "τιμή", bp_extra[i].v.data, sizeof(bp_extra[i].v.data)); ImGui::SameLine();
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
    if (FormButton("Αποθήκευση", ImVec2(150, 0))) {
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
    ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
    if (!isNew) {
        const int id = g_bpEdit.id;
        DeleteButtonBottomRight("Διαγραφή συνεργάτη", "Συνεργάτης πολυκατοικίας", g_bpEdit.name, nullptr, [id]() -> std::string {
            if (!g_app.conn->removeBuildingPartner(id)) return g_app.conn->takeLastError();
            return ""; }, nullptr);
    }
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
    enum { BL_YM, BL_BLD, BL_PARTNER, BL_WHY, BL_AMT, BL_SOFAR, BL_LEFT, BL_STATE, BL_PAID, BL_N };
    static const ListColDef cols[BL_N] = { LC("Μήνας"), LC("Πολυκατοικία"), LC("Συνεργάτης"), LC("Αιτία"), LC("Σύνολο"), LC("Πληρώσαμε ως τώρα"), LC("Του χρωστάμε"), LC("Κατάσταση"), LC("Τελευταία πληρωμή") };
    static bool linked = false;              // the partner's name was clicked: the row itself does not open too
    auto text = [showBuilding](const L& l, int c) -> std::string {
        switch (c) { case BL_YM: return ShowDate(l.ym); case BL_BLD: return showBuilding ? l.building : std::string(); case BL_PARTNER: return l.partner; case BL_WHY: return l.reason;
                     case BL_AMT: return Eur(l.amount); case BL_SOFAR: return Eur(l.paid); case BL_LEFT: return Eur(MoneySub(l.amount, l.paid));
                     case BL_STATE: return l.status == "resolved" ? "Πληρώθηκε" : ToCents(l.paid) > 0 ? "Πληρώθηκε μέρος" : "Οφείλεται"; case BL_PAID: return l.paid_date.empty() ? std::string() : DateGr(l.paid_date); default: return ""; } };
    gs[id].Numbers({ {BL_AMT, LN_MONEY, true}, {BL_SOFAR, LN_MONEY, false}, {BL_LEFT, LN_MONEY, false} });
    DrawMiniListN(id, gs[id], cols, BL_N, lines, text, [&](const L& l, int c) {
        if (c == BL_PARTNER) { if (LinkCell(l.partner)) { g_bpCard = l.partner_id; linked = true; } }
        else if (c == BL_STATE) ImGui::TextColored(l.status == "resolved" ? kColIn : ToCents(l.paid) > 0 ? kColOwed : kColWeOwe, "%s", text(l, c).c_str());
        else if (c == BL_SOFAR) MoneyCell(ToCents(l.paid), kColIn);
        else if (c == BL_LEFT) MoneyCell(ToCents(l.amount) - ToCents(l.paid), kColWeOwe);
        else CellText(text(l, c).c_str()); }, [](const L& l) { if (linked) return; OpenBillWindowById(l.bill_id, l.building_id, l.ym); },
        [](const L& l, int c) -> double { return c == BL_AMT ? l.amount : c == BL_SOFAR ? l.paid : c == BL_LEFT ? MoneySub(l.amount, l.paid) : std::nan(""); });
    linked = false;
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
        ImGui::SetWindowFontScale(1.25f); ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "%s", ShowDate(p.name).c_str()); ImGui::SetWindowFontScale(1.0f);
        if (!p.trade.empty()) { ImGui::SameLine(); ImGui::TextDisabled("· %s", p.trade.c_str()); }
        if (!p.active) { ImGui::SameLine(); ImGui::TextColored(kColOwed, "(διαγραμμένος)"); }
        ImGui::TextDisabled("Πολυκατοικία: %s", p.building.c_str());
        auto kv = [](const char* k, const std::string& v) { if (v.empty()) return; ImGui::TextDisabled("%s", k); ImGui::SameLine(110); ImGui::TextUnformatted(v.c_str()); };
        kv("Διεύθυνση", p.address); kv("Τηλέφωνο", p.phone); kv("Email", p.email); kv("ΑΦΜ", p.afm); kv("IBAN", IbanPretty(p.iban)); kv("Σημειώσεις", p.notes);
        for (auto& [k, x] : ExtraFromJson(p.extra_json)) kv(k.c_str(), x);
        if (p.active) { if (ImGui::Button("Επεξεργασία στοιχείων")) OpenBuildingPartnerEdit(p.building_id, p.id, 4); ImGui::SameLine(); }
        DrawBuildingPartnerDialog(4);
        // the same card as our own partners': Επισκόπηση, Χρέη, Κινήσεις, Στατιστικά (with the period) — only this building's expenses
        static int tab = 0;
        if (ImGui::BeginTabBar("bpcardtabs")) {
            if (ImGui::BeginTabItem("Επισκόπηση")) { tab = 0; ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Χρέη")) { tab = 1; ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Κινήσεις")) { tab = 2; ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Στατιστικά")) { tab = 3; ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        ImGui::BeginChild("bpcardbody");
        static std::map<int, std::pair<std::string, std::string>> ranges; auto& rg = ranges[g_bpCard];
        auto inRange = [&](const DataConn::BuildingPartnerLine& l) {
            const std::string d = l.status == "resolved" && !l.paid_date.empty() ? l.paid_date.substr(0, 10) : (l.ym.size() == 7 ? l.ym + "-01" : l.ym);
            return (rg.first.empty() || d >= rg.first) && (rg.second.empty() || d <= rg.second); };
        if (tab == 0) {
            if (ImGui::BeginTable("bpctiles", 3, ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); StatTile("Του χρωστάμε", Eur(p.owed), p.owed > 0.005 ? kColWeOwe : kColMuted, "ό,τι μένει από τα έξοδα", ImVec2(ImGui::GetContentRegionAvail().x, 90));
                ImGui::TableNextColumn(); StatTile("Πληρώσαμε ως τώρα", Eur(p.paid), p.paid > 0.005 ? kColOut : kColMuted, p.last_paid.empty() ? "ακόμα τίποτα" : ("τελευταία " + DateGr(p.last_paid)).c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 90));
                ImGui::TableNextColumn(); StatTile("Σύνολο εξόδων", Eur(FromCents(ToCents(p.owed) + ToCents(p.paid))), ImVec4(0.55f, 0.75f, 1.0f, 1), p.lines == 1 ? "1 έξοδο" : (std::to_string(p.lines) + " έξοδα").c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 90));
                ImGui::EndTable();
            }
            ImGui::TextDisabled("Οφείλεται όσο το κόστος του μήνα είναι ανοιχτό· πληρώνεται μαζί με την «Πληρωμή κόστους».");
        } else if (tab == 1) {
            std::vector<DataConn::BuildingPartnerLine> owed; for (auto& l : lines) if (l.status != "resolved") owed.push_back(l);
            if (owed.empty()) ImGui::TextColored(kColIn, "Δεν του χρωστάμε τίποτα.");
            else {
                ImGui::TextDisabled("Πληρωμή απευθείας σε αυτόν: ανεβάζει την μπάρα «Πληρωμή εξόδων» του μήνα, όπως και η «Πληρωμή εξόδων…» της πολυκατοικίας.");
                for (auto& l : owed) { ImGui::PushID(l.reason_id);
                    ImGui::AlignTextToFramePadding(); ImGui::Text("%s · %s", ShowDate(l.ym).c_str(), ShowDate(l.reason).c_str()); ImGui::SameLine(320);
                    ImGui::TextColored(kColWeOwe, "%s", Eur(MoneySub(l.amount, l.paid)).c_str());
                    if (ToCents(l.paid) > 0) { ImGui::SameLine(); ImGui::TextDisabled("από %s", Eur(l.amount).c_str()); } ImGui::SameLine(520);
                    if (ImGui::SmallButton("Πληρωμή")) OpenPayBillLines(l.bill_id, l.reason_id);
                    ImGui::PopID(); }
                ImGui::Spacing();
                DrawBuildingPartnerLines("bpcardowed", owed, false);
            }
        } else {
            DrawDateRange(("bpc" + std::to_string(g_bpCard)).c_str(), rg.first, rg.second);
            std::vector<DataConn::BuildingPartnerLine> in; for (auto& l : lines) if (inRange(l)) in.push_back(l);
            if (tab == 3) {
                long long all = 0, paid = 0; for (auto& l : in) { all += ToCents(l.amount); paid += ToCents(l.paid); }
                if (ImGui::BeginTable("bpcstat", 4, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn(); StatTile("Μας χρέωσε", Eur(FromCents(all)), kColOut, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
                    ImGui::TableNextColumn(); StatTile("Πληρώσαμε", Eur(FromCents(paid)), kColIn, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
                    ImGui::TableNextColumn(); StatTile("Οφείλουμε", Eur(FromCents(all - paid)), all > paid ? kColWeOwe : kColMuted, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
                    ImGui::TableNextColumn(); StatTile("Γραμμές", std::to_string(in.size()), kColLink, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
                    ImGui::EndTable();
                }
                std::vector<DataConn::ClientChargeRow> rows;
                for (auto& l : in) { DataConn::ClientChargeRow r; r.date = l.ym.size() == 7 ? l.ym + "-01" : l.ym; r.service = l.reason; r.client = l.building;
                                     r.due = l.amount; r.paid = l.paid; r.balance = MoneySub(r.due, r.paid); rows.push_back(r); }
                ImGui::Spacing(); DrawLineGraphs("bpclg", rows, rg.first, rg.second, true);
            } else if (in.empty()) ImGui::TextDisabled("Κανένα έξοδο στο διάστημα.");
            else { ImGui::TextDisabled("Κλικ σε γραμμή: ανοίγει ο μήνας του εξόδου."); DrawBuildingPartnerLines("bpcardlines", in, false); }
        }
        ImGui::EndChild();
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
        ImGui::TableNextColumn(); StatTile("Τους χρωστάμε", Eur(owed), owed > 0.005 ? kColWeOwe : kColMuted, "ό,τι μένει από τα έξοδα", ImVec2(ImGui::GetContentRegionAvail().x, 90));
        ImGui::TableNextColumn(); StatTile("Τους πληρώσαμε ως τώρα", Eur(paid), paid > 0.005 ? kColOut : kColMuted, ("από σύνολο " + Eur(FromCents(ToCents(owed) + ToCents(paid)))).c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 90));
        ImGui::EndTable();
    }
    if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
    if (parts.empty()) { ImGui::Spacing(); ImGui::TextDisabled("Κανένας συνεργάτης ακόμα. Γράψτε στην πρώτη γραμμή (κλικ) ή «+ Νέος συνεργάτης πολυκατοικίας»."); }
    {
        using P = DataConn::BuildingPartner;
        static std::map<int, ListView> gs;
        enum { BP_NAME, BP_TRADE, BP_PHONE, BP_EMAIL, BP_AFM, BP_IBAN, BP_ADDR, BP_TOTAL, BP_PAID, BP_OWED, BP_LAST, BP_CREATED, BP_ACT, BP_N };
        static const ListColDef cols[BP_N] = { LC("Όνομα"), LC("Ειδικότητα"), LC("Τηλέφωνο"), LC("Email"), LC("ΑΦΜ"), LC("IBAN"), LC("Διεύθυνση"), LC("Σύνολο εξόδων"), LC("Πληρώσαμε ως τώρα"), LC("Του χρωστάμε"), LC("Τελευταία πληρωμή"), LC("Ημ/νία Εισαγωγής"), LCA };
        auto text = [](const P& p, int c) -> std::string {
            switch (c) {  case BP_NAME: return p.name; case BP_TRADE: return p.trade; case BP_PHONE: return p.phone; case BP_EMAIL: return p.email; case BP_AFM: return p.afm; case BP_IBAN: return IbanPretty(p.iban);
                         case BP_ADDR: return p.address; case BP_TOTAL: return Eur(FromCents(ToCents(p.owed) + ToCents(p.paid))); case BP_OWED: return Eur(p.owed); case BP_PAID: return Eur(p.paid); case BP_LAST: return p.last_paid.empty() ? std::string() : DateGr(p.last_paid);
                         case BP_CREATED: return ShowDate(p.created_at.substr(0, 10)); default: return ""; } };
        const float rowH = ImGui::GetTextLineHeight() + ImGui::GetStyle().CellPadding.y * 2 + 2;
        const float boxH = std::clamp(ImGui::GetFrameHeightWithSpacing() * 2.6f + rowH * 2.2f + rowH * (float)std::min<size_t>(parts.size(), 10) + ImGui::GetStyle().ScrollbarSize,
                                      150.0f, std::max(150.0f, ImGui::GetContentRegionAvail().y * 0.55f));
        ImGui::BeginChild("##bplistbox", ImVec2(0, boxH), ImGuiChildFlags_None);
        auto text_num_bplist = [&](const P& p, int c) -> double {
            switch (c) { case BP_NAME: return std::nan(""); case BP_TRADE: return std::nan(""); case BP_PHONE: return std::nan(""); case BP_EMAIL: return std::nan(""); case BP_AFM: return std::nan(""); case BP_IBAN: return std::nan("");
                         case BP_ADDR: return std::nan(""); case BP_TOTAL: return FromCents(ToCents(p.owed) + ToCents(p.paid)); case BP_OWED: return (double)(p.owed); case BP_PAID: return (double)(p.paid); case BP_LAST: return std::nan("");
                         case BP_CREATED: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
        gs[bid].Numbers({ {BP_TOTAL, LN_MONEY, true}, {BP_PAID, LN_MONEY, false}, {BP_OWED, LN_MONEY, false} });
        // the empty first row: a new partner of this building written straight into the list
        {   using F = ListView::AddField; std::vector<F> f(7);
            f[0].col = BP_NAME; f[0].required = ListView::Always(); f[0].how = "Σε ποιον πληρώνει η πολυκατοικία, π.χ. ΔΕΗ, Καθαρίστρια Μαρία (μοναδικό σε αυτή την πολυκατοικία).";
            f[0].check = [bid](const std::string& t) {
                static long long ver = -1; static int forB = -1; static std::vector<DataConn::BuildingPartner> all;
                if (ver != (long long)g_app.conn->dataVersion() || forB != bid) { ver = (long long)g_app.conn->dataVersion(); forB = bid; all = g_app.conn->getBuildingPartners(bid, true); }
                for (auto& o : all) if (FoldGreek(o.name) == FoldGreek(VTrim(t))) return "Υπάρχει ήδη «" + o.name + "» σε αυτή την πολυκατοικία.";
                return CheckLength(t, 120); };
            f[1].col = BP_TRADE; f[1].how = "Τι κάνει, π.χ. Ρεύμα, Καθαριότητα, Ανελκυστήρας."; f[1].check = [](const std::string& t) { return CheckLength(t, 80); };
            f[2].col = BP_PHONE; f[2].check = CheckPhone;
            f[3].col = BP_EMAIL; f[3].check = CheckEmail;
            f[4].col = BP_AFM; f[4].check = CheckAfm;
            f[5].col = BP_IBAN; f[5].check = CheckIban;
            f[6].col = BP_ADDR; f[6].how = "Διεύθυνση (προαιρετικά)."; f[6].check = [](const std::string& t) { return CheckLength(t, 160); };
            gs[bid].offerAddFields = f; }
        gs[bid].offerAdd = [bid](const ListView::AddVals& v, std::string& e) {
            auto get = [&](int c) { auto it = v.find(c); return it == v.end() ? std::string() : it->second; };
            DataConn::BuildingPartner np; np.building_id = bid; np.name = get(BP_NAME); np.trade = get(BP_TRADE); np.phone = get(BP_PHONE); np.email = get(BP_EMAIL);
            np.afm = get(BP_AFM); np.address = get(BP_ADDR); for (char ch : get(BP_IBAN)) if (ch != ' ') np.iban += ch;
            if (np.name.empty()) { e = "Ο νέος συνεργάτης χρειάζεται όνομα."; return false; }
            if (g_app.conn->saveBuildingPartner(np) <= 0) { e = g_app.conn->takeLastError(); if (e.empty()) e = "Ο συνεργάτης δεν αποθηκεύτηκε."; return false; }
            return true; };
        DrawMiniListN("bplist", gs[bid], cols, BP_N - 1, parts, text, [&](const P& p, int c) {
            if (c == BP_NAME) { if (LinkCell(p.name)) g_bpCard = p.id; }
            else if (c == BP_OWED) { if (ToCents(p.owed) > 0) ImGui::TextColored(kColWeOwe, "%s", Eur(p.owed).c_str()); else ImGui::TextDisabled("—"); }
            else if (c == BP_PAID) { if (ToCents(p.paid) > 0) ImGui::TextColored(kColOut, "%s", Eur(p.paid).c_str()); else ImGui::TextDisabled("—"); }
            else CellText(text(p, c).c_str()); }, [](const P& p) { g_bpCard = p.id; }, text_num_bplist);
        ImGui::EndChild();
    }
    if (askRemove) { ImGui::OpenPopup("Διαγραφή συνεργάτη πολυκατοικίας"); askRemove = false; }     // opened here: the same id scope as the popup
    if (BeginModalFit("Διαγραφή συνεργάτη πολυκατοικίας", nullptr, ImGuiWindowFlags_None)) {
        ImGui::Text("Διαγραφή του «%s» από τους συνεργάτες της πολυκατοικίας;", removeName.c_str());
        ImGui::TextDisabled("Κρύβεται από τις λίστες· τα έξοδα που τον αναφέρουν μένουν όπως ήταν.");
        if (ImGui::Button("Διαγραφή", ImVec2(150, 0))) { if (!g_app.conn->removeBuildingPartner(removeId)) err = g_app.conn->takeLastError(); removeId = -1; ImGui::CloseCurrentPopup(); }
        ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(120, 0))) { removeId = -1; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    static Cached<std::vector<DataConn::BuildingPartnerLine>> lc;
    const auto& lines = lc.get(std::to_string(bid), [&] { return g_app.conn->getBuildingPartnerLines(bid, -1, 0); });
    SectionTitle("Κινήσεις");
    if (lines.empty()) ImGui::TextDisabled("Κανένα έξοδο με συνεργάτη ακόμα. Στην «+ Καταχώριση εξόδων μήνα» κάθε γραμμή μπορεί να έχει συνεργάτη.");
    else DrawBuildingPartnerLines(("bplines" + std::to_string(bid)).c_str(), lines, false);
}

// ---- the building window's tab: the shortcuts for logging next month's costs
// The common cost shortcuts («Συνήθεις συντομεύσεις», a tab of Διαχείριση before any building is opened): for every managed
// building a name and a suggested price, no partner (ΔΕΗ, Αμοιβή, Κηπουρός…). Each row: how often it was used, in how many
// buildings, how much in all; a click opens its card, with every month's expense line it stood for.
void OpenManagedBuildingTab(int bid, int tab);
static int g_commonCard = -1;
static void DrawCommonShortcutCard() {
    if (g_commonCard <= 0) return;
    static Cached<std::vector<DataConn::CommonShortcut>> cc;
    const auto& all = cc.get("", [] { return g_app.conn->getCommonShortcuts(); });
    const DataConn::CommonShortcut* c = nullptr; for (auto& x : all) if (x.id == g_commonCard) c = &x;
    if (!c) { g_commonCard = -1; return; }
    static int shownId = -1; static TextBuf eLabel, eAmt; static std::string err;
    if (shownId != c->id) { shownId = c->id; eLabel.set(c->label); eAmt.set(FormatMoney(c->amount)); err.clear(); }
    bool open = true;
    ImGui::SetNextWindowSize(ImVec2(980, 600), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(("Κοινή συντόμευση: " + c->label + "###commoncard").c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
        SectionTitle("Στοιχεία");
        ImGui::SetNextItemWidth(320); UiInputTextWithHint("Όνομα##ccl", "π.χ. ΔΕΗ", eLabel.data, sizeof(eLabel.data));
        ImGui::SameLine(); ImGui::SetNextItemWidth(140); UiInputNumberWithHint("Προτεινόμενη τιμή (€)##cca", "0,00", eAmt.data, sizeof(eAmt.data));
        double v = 0; const bool okAmt = eAmt.str().empty() || (ParseMoney(eAmt.str(), v) && ToCents(v) >= 0);
        ImGui::SameLine(); ImGui::BeginDisabled(!okAmt || VTrim(eLabel.str()).empty());
        if (FormButton("Αποθήκευση##ccs", ImVec2(130, 0))) { DataConn::CommonShortcut x = *c; x.label = VTrim(eLabel.str()); x.amount = v;
            if (g_app.conn->saveCommonShortcut(x) <= 0) err = g_app.conn->takeLastError(); else { err.clear(); shownId = -1; } }
        ImGui::EndDisabled();
        if (!okAmt) ImGui::TextColored(kColOut, "Μη έγκυρο ποσό.");
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
        ImGui::Spacing();
        ImGui::Text("Χρήσεις: %d  ·  σε %d πολυκατοικίες  ·  σύνολο %s  ·  την έχουν στις συντομεύσεις τους: %d", c->uses, c->usedIn, Eur(c->total).c_str(), c->buildings);
        SectionTitle("Ιστορικό: κάθε έξοδο μήνα που έγινε με αυτή");
        static Cached<std::vector<DataConn::CommonUse>> uc;
        const auto& uses = uc.get(std::to_string(c->id), [&] { return g_app.conn->getCommonShortcutUses(c->id); });
        using U = DataConn::CommonUse;
        enum { CU_YM, CU_BLD, CU_REASON, CU_AMT, CU_PARTNER, CU_N };
        static const ListColDef cols[CU_N] = { LC("Μήνας"), LC("Πολυκατοικία"), LC("Αιτία στο έξοδο"), LC("Κόστος"), LC("Συνεργάτης") };
        static ListView g; g.Numbers({ {CU_AMT, LN_MONEY, true} });
        auto text = [](const U& u, int col) -> std::string { switch (col) { case CU_YM: return ShowDate(u.ym); case CU_BLD: return u.building; case CU_REASON: return u.reason;
            case CU_AMT: return Eur(u.amount); default: return u.partner_id > 0 ? u.partner + (u.partnerActive ? "" : " (παλιός)") : std::string(); } };
        auto num = [](const U& u, int col) -> double { return col == CU_AMT ? u.amount : std::nan(""); };
        static bool linked = false;      // a link in a cell was clicked: the row itself does not open too
        if (uses.empty()) ImGui::TextDisabled("Δεν έχει χρησιμοποιηθεί ακόμα σε έξοδα μήνα.");
        else DrawMiniListN("commonuses", g, cols, CU_N, uses, text, [&](const U& u, int col) {
            if (col == CU_BLD) { if (LinkCell(u.building)) { OpenManagedBuilding(u.building_id); g_commonCard = -1; linked = true; } if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ανοίγει την πολυκατοικία"); }
            else if (col == CU_PARTNER) {
                if (u.partner_id <= 0) ImGui::TextDisabled("—");
                else { if (LinkCell(text(u, col))) { OpenManagedBuildingTab(u.building_id, 8); g_commonCard = -1; linked = true; }
                       if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ανοίγει την πολυκατοικία στους «Συνεργάτες πολυκατοικίας» (%s)", u.partnerActive ? "τωρινοί" : "προηγούμενοι"); } }
            else CellText(text(u, col).c_str()); }, [](const U& u) { if (linked) { linked = false; return; } OpenBillWindowById(u.bill_id, u.building_id, u.ym); }, num);
        linked = false;
    }
    ImGui::End();
    if (!open) g_commonCard = -1;
}
void DrawCommonShortcutsPage() {
    using C = DataConn::CommonShortcut;
    static Cached<std::vector<C>> cc;
    const auto& list = cc.get("", [] { return g_app.conn->getCommonShortcuts(); });
    ImGui::TextDisabled("Κοινές για όλες τις πολυκατοικίες, χωρίς συνεργάτη: κάθε πολυκατοικία τις παίρνει στις δικές της και δίνει δικό της συνεργάτη. Κλικ σε γραμμή: η καρτέλα της.");
    enum { CS_LABEL, CS_AMT, CS_USES, CS_BLDS, CS_TOTAL, CS_ACT, CS_N };
    static const ListColDef cols[CS_N] = { LC("Κοινό έξοδο"), LC("Προτεινόμενη τιμή"), LC("Χρήσεις"), LC("Πολυκατοικίες"), LC("Σύνολο κόστους"), LCA };
    static ListView g; static int delId = -1;
    auto text = [](const C& x, int c) -> std::string { switch (c) { case CS_LABEL: return x.label; case CS_AMT: return Eur(x.amount); case CS_USES: return std::to_string(x.uses);
        case CS_BLDS: return std::to_string(x.usedIn); case CS_TOTAL: return Eur(x.total); default: return ""; } };
    auto num = [](const C& x, int c) -> double { return c == CS_AMT ? x.amount : c == CS_USES ? (double)x.uses : c == CS_BLDS ? (double)x.usedIn : c == CS_TOTAL ? x.total : std::nan(""); };
    g.Numbers({ {CS_AMT, LN_MONEY, false}, {CS_USES, LN_INT, false}, {CS_BLDS, LN_INT, false}, {CS_TOTAL, LN_MONEY, false} });
    {   using F = ListView::AddField; std::vector<F> f(2);
        f[0].col = CS_LABEL; f[0].required = ListView::Always(); f[0].how = "Το όνομα του εξόδου, π.χ. ΔΕΗ, Αμοιβή διαχείρισης, Κηπουρός (μοναδικό).";
        f[0].check = [&list](const std::string& t) { for (auto& o : list) if (FoldGreek(o.label) == FoldGreek(VTrim(t))) return "Υπάρχει ήδη η κοινή συντόμευση «" + o.label + "»."; return CheckLength(t, 120); };
        f[1].col = CS_AMT; f[1].check = CheckMoneyNonNeg; f[1].how = "Η τιμή που προτείνεται (κάθε πολυκατοικία την αλλάζει στη δική της).";
        g.offerAddFields = f;
        g.offerAdd = [](const ListView::AddVals& v, std::string& e) {
            auto get = [&](int c) { auto it = v.find(c); return it == v.end() ? std::string() : it->second; };
            C x; x.label = VTrim(get(CS_LABEL)); double a = 0; if (!get(CS_AMT).empty() && !ParseMoney(get(CS_AMT), a)) { e = "Μη έγκυρο ποσό."; return false; } x.amount = a;
            if (g_app.conn->saveCommonShortcut(x) <= 0) { e = g_app.conn->takeLastError(); return false; }
            return true; };
    }
    DrawMiniListN("commonsc", g, cols, CS_N, list, text, [&](const C& x, int c) {
        if (c == CS_ACT) { if (ImGui::SmallButton("Αφαίρεση")) delId = x.id; if (ImGui::IsItemHovered()) ImGui::SetTooltip("Δεν προτείνεται πια· οι πολυκατοικίες κρατούν τις δικές τους συντομεύσεις"); }
        else if (c == CS_TOTAL) { if (x.uses) ImGui::TextColored(kColOut, "%s", Eur(x.total).c_str()); else ImGui::TextDisabled("—"); }
        else CellText(text(x, c).c_str()); }, [](const C& x) { g_commonCard = x.id; }, num);
    if (delId > 0) { g_app.conn->removeCommonShortcut(delId); if (g_commonCard == delId) g_commonCard = -1; delId = -1; }
    {   // the candidates: every building shortcut name that is not common yet, by how many buildings have it
        ImGui::Spacing();
        SectionTitle("Πιθανές κοινές: οι συντομεύσεις των πολυκατοικιών που δεν είναι ακόμα κοινές");
        ImGui::TextDisabled("Ίδιο όνομα = ίδιο έξοδο (χωρίς τόνους και κεφαλαία). «Προσθήκη στις κοινές»: γίνεται κοινή και όσες πολυκατοικίες την έχουν την ακολουθούν.");
        using K = DataConn::CommonCandidate;
        static Cached<std::vector<K>> kc;
        const auto& cands = kc.get("", [] { return g_app.conn->getCommonCandidates(); });
        enum { CK_LABEL, CK_AMT, CK_BLDS, CK_USES, CK_TOTAL, CK_ACT, CK_N };
        static const ListColDef kcols[CK_N] = { LC("Όνομα"), LC("Τελευταία τιμή"), LC("Πολυκατοικίες"), LC("Χρήσεις"), LC("Σύνολο κόστους"), LCA };
        static ListView kg; static std::string addLabel; static double addAmt = 0; static std::string kerr;
        auto ktext = [](const K& x, int c) -> std::string { switch (c) { case CK_LABEL: return x.label; case CK_AMT: return Eur(x.amount); case CK_BLDS: return std::to_string(x.buildings);
            case CK_USES: return std::to_string(x.uses); case CK_TOTAL: return Eur(x.total); default: return ""; } };
        auto knum = [](const K& x, int c) -> double { return c == CK_AMT ? x.amount : c == CK_BLDS ? (double)x.buildings : c == CK_USES ? (double)x.uses : c == CK_TOTAL ? x.total : std::nan(""); };
        kg.Numbers({ {CK_AMT, LN_MONEY, false}, {CK_BLDS, LN_INT, false}, {CK_USES, LN_INT, false}, {CK_TOTAL, LN_MONEY, false} });
        if (cands.empty()) ImGui::TextDisabled("Καμία: όλες οι συντομεύσεις των πολυκατοικιών είναι ήδη κοινές.");
        else DrawMiniListN("commoncand", kg, kcols, CK_N, cands, ktext, [&](const K& x, int c) {
            if (c == CK_ACT) { if (ImGui::SmallButton("Προσθήκη στις κοινές")) { addLabel = x.label; addAmt = x.amount; } }
            else if (c == CK_TOTAL) { if (x.uses) ImGui::TextColored(kColOut, "%s", Eur(x.total).c_str()); else ImGui::TextDisabled("—"); }
            else CellText(ktext(x, c).c_str()); }, [](const K&) {}, knum);
        if (!addLabel.empty()) { C x; x.label = addLabel; x.amount = addAmt; kerr = g_app.conn->saveCommonShortcut(x) > 0 ? "" : g_app.conn->takeLastError(); addLabel.clear(); }
        if (!kerr.empty()) ImGui::TextColored(kColOut, "%s", kerr.c_str());
    }
    DrawCommonShortcutCard();
}
// A building shortcut's card, like a service's: what it cost in all, what was paid, every month it was charged. True = «Επεξεργασία».
static int g_shortcutCard = -1;
static bool DrawShortcutCard(int bid, const DataConn::ExpenseShortcut& x) {
    struct Use { int bill = -1, partner_id = -1; std::string ym, issued, partner, paid_date; double amount = 0, paid = 0; };
    static Cached<std::vector<Use>> uc;
    const auto& uses = uc.get(std::to_string(bid) + "|" + std::to_string(x.id), [&] {
        std::vector<Use> v; const std::string key = FoldGreek(VTrim(x.label));
        for (auto& b : g_app.conn->getMonthlyBills(bid, "")) for (auto& r : g_app.conn->getBillReasons(b.id)) if (FoldGreek(VTrim(r.reason)) == key)
            v.push_back({ b.id, r.partner_id, b.ym, b.created_at.substr(0, 10), r.partner, r.paid_date, r.amount, std::min(r.paid_amt, r.amount) });
        return v; });
    long long tot = 0, paid = 0, mn = 0, mx = 0; std::string lastPaid;
    for (auto& u : uses) { const long long a = ToCents(u.amount); tot += a; paid += ToCents(u.paid); mn = mn == 0 ? a : std::min(mn, a); mx = std::max(mx, a); lastPaid = std::max(lastPaid, u.paid_date); }
    bool open = true, edit = false;
    static int shown = -1; if (shown != x.id) { ImGui::SetNextWindowFocus(); shown = x.id; }
    ImGui::SetNextWindowSize(ImVec2(960, 600), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(("Έξοδο: " + x.label + "###shortcutcard").c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::SetWindowFontScale(1.25f); ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "%s", ShowDate(x.label).c_str()); ImGui::SetWindowFontScale(1.0f);
        ImGui::SameLine(); ImGui::TextDisabled("· προτεινόμενη τιμή %s", Eur(x.amount).c_str());
        ImGui::SameLine(0, 18); if (ImGui::SmallButton("Επεξεργασία")) edit = true;
        ImGui::Spacing();
        if (ImGui::BeginTable("sctiles", 4, ImGuiTableFlags_SizingStretchSame)) {
            auto sz = [] { return ImVec2(ImGui::GetContentRegionAvail().x, 90); };
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); StatTile("Χρεώθηκε συνολικά", Eur(FromCents(tot)), kColLink, uses.size() == 1 ? "1 φορά" : (std::to_string(uses.size()) + " φορές").c_str(), sz());
            ImGui::TableNextColumn(); StatTile("Πληρώσαμε ως τώρα", Eur(FromCents(paid)), paid > 0 ? kColIn : kColMuted, lastPaid.empty() ? "ακόμα τίποτα" : ("τελευταία " + DateGr(lastPaid)).c_str(), sz());
            ImGui::TableNextColumn(); StatTile("Μένει να πληρωθεί", Eur(FromCents(tot - paid)), tot > paid ? kColWeOwe : kColMuted, nullptr, sz());
            ImGui::TableNextColumn(); StatTile("Μέσο κόστος", uses.empty() ? std::string("—") : Eur(FromCents(tot / (long long)uses.size())), kColMuted, uses.empty() ? nullptr : ("από " + Eur(FromCents(mn)) + " έως " + Eur(FromCents(mx))).c_str(), sz());
            ImGui::EndTable();
        }
        if (ImGui::BeginTabBar("sctabs")) {
            if (ImGui::BeginTabItem("Πότε χρεώθηκε")) {
                if (uses.empty()) ImGui::TextDisabled("Δεν έχει χρεωθεί ακόμα σε έξοδα μήνα.");
                else {
                    ImGui::TextDisabled("Κλικ σε γραμμή: τα έξοδα εκείνου του μήνα.");
                    enum { U_YM, U_DAY, U_AMT, U_PAID, U_LEFT, U_WHEN, U_WHO, U_N };
                    static const ListColDef cols[U_N] = { LC("Μήνας"), LC("Καταχωρήθηκε"), LC("Χρέωση"), LC("Πληρώσαμε"), LC("Μένει"), LC("Τελευταία πληρωμή"), LC("Συνεργάτης") };
                    static ListView g; g.Numbers({ {U_AMT, LN_MONEY, true}, {U_PAID, LN_MONEY, false}, {U_LEFT, LN_MONEY, false} });
                    auto text = [](const Use& u, int c) -> std::string { switch (c) { case U_YM: return ShowDate(u.ym); case U_DAY: return DateGr(u.issued); case U_AMT: return Eur(u.amount); case U_PAID: return Eur(u.paid);
                        case U_LEFT: return Eur(MoneySub(u.amount, u.paid)); case U_WHEN: return u.paid_date.empty() ? std::string() : DateGr(u.paid_date); default: return u.partner; } };
                    static bool linked = false;
                    DrawMiniListN("scuses", g, cols, U_N, uses, text, [&](const Use& u, int c) {
                        if (c == U_PAID) MoneyCell(ToCents(u.paid), kColIn);
                        else if (c == U_LEFT) MoneyCell(ToCents(u.amount) - ToCents(u.paid), kColWeOwe);
                        else if (c == U_WHO) { if (u.partner_id > 0) { if (LinkCell(u.partner)) { g_bpCard = u.partner_id; linked = true; } } else ImGui::TextDisabled("—"); }
                        else CellText(text(u, c).c_str()); }, [&](const Use& u) { if (!linked) OpenBillWindowById(u.bill, bid, u.ym); },
                        [](const Use& u, int c) -> double { return c == U_AMT ? u.amount : c == U_PAID ? u.paid : c == U_LEFT ? MoneySub(u.amount, u.paid) : std::nan(""); });
                    linked = false;
                }
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Επισκόπηση")) {
                DrawDetailsBox("scinfo", "Στοιχεία", { { "Έξοδο", x.label }, { "Προτεινόμενη τιμή", Eur(x.amount) }, { "Συνεργάτης", x.partner_id > 0 ? x.partner : std::string("κανένας") },
                    { "Κοινή συντόμευση", x.common_id > 0 ? x.common : std::string("όχι, δική της") }, { "Πρώτη φορά", uses.empty() ? std::string() : ShowDate(uses.back().ym) }, { "Τελευταία φορά", uses.empty() ? std::string() : ShowDate(uses.front().ym) } }, {});
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Στατιστικά")) {
                static std::string from, to; DrawDateRange("scdr", from, to);
                std::vector<DataConn::ClientChargeRow> rows;
                for (auto& u : uses) { DataConn::ClientChargeRow r; r.date = u.ym + "-01"; r.service = x.label; r.due = u.amount; r.paid = u.paid; r.balance = MoneySub(r.due, r.paid);
                                       if ((from.empty() || r.date >= from.substr(0, 7)) && (to.empty() || r.date <= to)) rows.push_back(r); }
                ImGui::Spacing(); DrawLineGraphs("sclg", rows, from, to, true);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
    if (!open) { g_shortcutCard = -1; shown = -1; }
    return edit;
}
void DrawExpenseShortcutsTab(int bid) {
    SectionTitle("Οι συντομεύσεις αυτής της πολυκατοικίας");
    static Cached<std::vector<DataConn::CommonShortcut>> ccs;
    const auto& commons = ccs.get("", [] { return g_app.conn->getCommonShortcuts(); });
    static Cached<std::vector<DataConn::ExpenseShortcut>> sc;
    const auto& list = sc.get(std::to_string(bid), [&] { return g_app.conn->getExpenseShortcuts(bid); });
    {   // the common ones this building has not taken yet: one click takes it (its name, its price; the partner is this building's choice)
        bool any = false;
        for (auto& c : commons) {
            bool has = false; for (auto& x : list) if (x.common_id == c.id || FoldGreek(x.label) == FoldGreek(c.label)) has = true;
            if (has) continue;
            if (!any) { ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Κοινές που δεν έχει:"); any = true; }
            ImGui::SameLine(); ImGui::PushID(c.id);
            if (ImGui::SmallButton(("+ " + c.label).c_str())) { DataConn::ExpenseShortcut x; x.building_id = bid; x.label = c.label; x.amount = c.amount; x.common_id = c.id;
                g_app.conn->saveExpenseShortcut(x); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Παίρνει την κοινή «%s» (%s) σε αυτή την πολυκατοικία", ShowDate(c.label).c_str(), Eur(c.amount).c_str());
            ImGui::PopID();
        }
    }
    static DataConn::ExpenseShortcut ed; static TextBuf edLabel, edAmt; static std::string err; static bool ask = false;
    auto open = [&](const DataConn::ExpenseShortcut* x) { ed = x ? *x : DataConn::ExpenseShortcut{}; ed.building_id = bid; edLabel.set(ed.label); edAmt.set(x ? FormatMoney(ed.amount) : ""); err.clear(); ask = true; };
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.42f, 0.30f, 1));
    if (ImGui::Button("+ Νέα συντόμευση")) open(nullptr);
    ImGui::PopStyleColor();
    ImGui::SameLine(); ImGui::TextDisabled("Κλικ σε γραμμή: η καρτέλα της. Ό,τι καταχωρίζεται στα έξοδα του μήνα μένει εδώ με την τελευταία τιμή του και ξαναμπαίνει με ένα κλικ τον επόμενο μήνα (όλα αλλάζουν).");
    auto popup = [&]() {
    if (ask) { ImGui::OpenPopup("Συντόμευση εξόδου"); ask = false; }
    if (BeginModalFit("Συντόμευση εξόδου", nullptr, ImGuiWindowFlags_None)) {
        ImGui::SetNextItemWidth(320); UiInputTextWithHint("Αιτία", "π.χ. ΔΕΗ κοινοχρήστων", edLabel.data, sizeof(edLabel.data));
        ImGui::SetNextItemWidth(140); UiInputNumberWithHint("Προτεινόμενη τιμή (€)", "0,00", edAmt.data, sizeof(edAmt.data));
        ImGui::AlignTextToFramePadding(); CellText("Συνεργάτης:"); ImGui::SameLine(); BuildingPartnerCombo("##scp", bid, ed.partner_id, 260);
        double v = 0; const bool okAmt = edAmt.str().empty() || (ParseMoney(edAmt.str(), v) && ToCents(v) >= 0);
        if (!okAmt) ImGui::TextColored(kColOut, "Μη έγκυρο ποσό.");
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
        ImGui::BeginDisabled(edLabel.str().find_first_not_of(" \t") == std::string::npos || !okAmt);
        if (FormButton("Αποθήκευση", ImVec2(150, 0))) { ed.label = edLabel.str(); ed.amount = v; if (g_app.conn->saveExpenseShortcut(ed) > 0) ImGui::CloseCurrentPopup(); else err = g_app.conn->takeLastError(); }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        if (ed.id > 0) {
            const int id = ed.id;
            DeleteButtonBottomRight("Διαγραφή συντόμευσης", "Συντόμευση", ed.label, nullptr, [id]() -> std::string {
                if (!g_app.conn->removeExpenseShortcut(id)) return g_app.conn->takeLastError();
                return ""; }, nullptr);
        }
        ImGui::EndPopup();
    } };
    if (list.empty()) { ImGui::Spacing(); ImGui::TextDisabled("Καμία συντόμευση ακόμα: γράψτε μία στην πρώτη γραμμή, ή δημιουργούνται μόνες τους με την πρώτη «+ Καταχώριση εξόδων μήνα»."); }
    using X = DataConn::ExpenseShortcut;
    static std::map<int, ListView> gs;
    enum { ES_LABEL, ES_AMT, ES_PARTNER, ES_USES, ES_LAST, ES_COMMON, ES_N };
    static const ListColDef cols[ES_N] = { LC("Αιτία"), LC("Προτεινόμενη τιμή"), LC("Συνεργάτης"), LC("Χρήσεις"), LC("Τελευταία χρήση"), LC("Κοινή") };
    static bool linked = false;
    auto text = [](const X& x, int c) -> std::string { switch (c) { case ES_LABEL: return x.label; case ES_AMT: return Eur(x.amount); case ES_PARTNER: return x.partner; case ES_USES: return std::to_string(x.uses); case ES_COMMON: return x.common; case ES_LAST: return x.last_used.empty() ? std::string() : DateGr(x.last_used); default: return ""; } };
    static int delId = -1;
    auto text_num_eslist = [&](const X& x, int c) -> double { switch (c) { case ES_LABEL: return std::nan(""); case ES_AMT: return (double)(x.amount); case ES_PARTNER: return std::nan(""); case ES_USES: return (double)(x.uses); case ES_LAST: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
    gs[bid].Numbers({ {ES_AMT, LN_MONEY, true}, {ES_USES, LN_INT, false} });
    {   // the empty first row: a new shortcut (reason, price, and which of the building's partners is paid)
        static Cached<std::vector<DataConn::BuildingPartner>> bpc;
        const auto& bps = bpc.get(std::to_string(bid), [&] { return g_app.conn->getBuildingPartners(bid, true); });
        static const std::string kNone = "— κανένας —";
        using F = ListView::AddField; std::vector<F> f(4);
        static const std::string kOwn = "— δική της —";
        f[3].col = ES_COMMON; f[3].choices.push_back(kOwn);
        for (auto& c : commons) { bool has = false; for (auto& x : list) if (x.common_id == c.id || FoldGreek(x.label) == FoldGreek(c.label)) has = true; if (!has) f[3].choices.push_back(c.label); }
        f[3].def = kOwn;
        f[3].how = "Κληρονομεί μία κοινή συντόμευση (το όνομα και η τιμή της, αν δεν γράψετε άλλα) ή είναι δική της.";
        f[0].col = ES_LABEL; f[0].required = [](const ListView::AddVals& v) { auto it = v.find(ES_COMMON); return it == v.end() || it->second.empty() || it->second == kOwn; }; f[0].how = "Η αιτία του εξόδου, π.χ. ΔΕΗ κοινοχρήστων (μοναδική σε αυτή την πολυκατοικία).";
        f[0].check = [&list](const std::string& t) { for (auto& o : list) if (FoldGreek(o.label) == FoldGreek(VTrim(t))) return "Υπάρχει ήδη η συντόμευση «" + o.label + "»."; return CheckLength(t, 120); };
        f[1].col = ES_AMT; f[1].check = CheckMoneyNonNeg; f[1].how = "Η τιμή που προτείνεται κάθε μήνα (αλλάζει τότε), π.χ. 120 ή 45,50.";
        f[2].col = ES_PARTNER; f[2].choices.push_back(kNone); for (auto& p : bps) f[2].choices.push_back(p.name); f[2].def = kNone;
        f[2].how = "Ποιος συνεργάτης της πολυκατοικίας πληρώνεται (από τους «Συνεργάτες πολυκατοικίας»).";
        gs[bid].offerAddFields = f;
        gs[bid].offerAdd = [bid, bps, commons](const ListView::AddVals& v, std::string& e) {
            auto get = [&](int c) { auto it = v.find(c); return it == v.end() ? std::string() : it->second; };
            DataConn::ExpenseShortcut x; x.building_id = bid; x.label = get(ES_LABEL);
            const DataConn::CommonShortcut* com = nullptr; for (auto& c : commons) if (c.label == get(ES_COMMON)) com = &c;
            if (com) { x.common_id = com->id; if (VTrim(x.label).empty()) x.label = com->label; }
            double a = com && get(ES_AMT).empty() ? com->amount : 0; if (!get(ES_AMT).empty() && !ParseMoney(get(ES_AMT), a)) { e = "Μη έγκυρο ποσό."; return false; } x.amount = a;
            for (auto& p : bps) if (p.name == get(ES_PARTNER)) x.partner_id = p.id;
            if (g_app.conn->saveExpenseShortcut(x) <= 0) { e = g_app.conn->takeLastError(); if (e.empty()) e = "Η συντόμευση δεν αποθηκεύτηκε."; return false; }
            return true; };
    }
    DrawMiniListN("eslist", gs[bid], cols, ES_N, list, text, [&](const X& x, int c) {
        if (c == ES_PARTNER) { if (x.partner_id > 0) { if (LinkCell(x.partner)) { g_bpCard = x.partner_id; linked = true; } } else ImGui::TextDisabled("—"); }
        else if (c == ES_COMMON) { if (x.common_id > 0) ImGui::TextColored(ImVec4(0.55f, 0.80f, 1.0f, 1), "%s", x.common.c_str()); else ImGui::TextDisabled("δική της"); }
        else CellText(text(x, c).c_str()); }, [](const X& x) { if (!linked) g_shortcutCard = x.id; }, text_num_eslist);
    linked = false;
    for (auto& x : list) if (x.id == g_shortcutCard && DrawShortcutCard(bid, x)) open(&x);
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

// editBillId > 0: the same window corrects the active month (its lines and shares; money already paid is moved or returned)
struct BackRow { std::string apt, name; double paid, now; };
void DrawNewBillPopup(int bid, int editBillId) {
    static std::string ym;
    struct R { TextBuf why, amt; int partner = -1; bool keep = true; int id = -1; };
    struct S { int user, apt; std::string name, apt_label; TextBuf amt; bool empty = false; };
    static std::vector<R> reasons; static std::vector<S> shares; static TextBuf note, fee; static std::string err;
    static bool startOver = false; static std::vector<BackRow> backRows; static DataConn::MonthlyBill backBill;      // the correction needs money back: asked first
    static std::vector<DataConn::BillReason> backRs, backKeep; static std::vector<JointShare> backSh; static int feeId = -1;
    static int newPartnerFor = -1;                    // the line whose "+ Νέος συνεργάτης" was chosen
    static int split = 0;                             // 0 analysis to the apartments, 1 the whole building as one, 2 mixed: the building as one more apartment (chosen each month)
    static TextBuf bldAmt;                            // mixed: the building's own part
    const bool editing = editBillId > 0;
    if (ImGui::IsWindowAppearing()) {
        ym = CurrentDateString().substr(0, 7);
        reasons.clear(); shares.clear(); note.set(""); fee.set(""); err.clear(); startOver = false; feeId = -1; newPartnerFor = -1; split = 0; bldAmt.set("");
        // every apartment can be charged: its resident, or (no resident logged) the building's own client for that apartment
        const int bc = g_app.conn->buildingClientId(bid);
        auto residents = g_app.conn->getResidents(bid, false);
        for (auto& a : g_app.conn->getApartmentsForBuilding(bid)) {
            bool any = false;
            for (auto& r : residents) if (r.apartment_id == a.id) { S x; x.user = r.user_id; x.apt = a.id; x.name = r.full_name; x.apt_label = a.label; shares.push_back(x); any = true; }
            if (!any && bc > 0) { S x; x.user = bc; x.apt = a.id; x.name = "(χωρίς ένοικο)"; x.apt_label = a.label; x.empty = true; shares.push_back(x); }
        }
        const double last = g_app.conn->lastBillFee(bid);
        if (last >= 0) fee.set(FormatMoney(last));
        if (editing) {
            for (auto& b : g_app.conn->getMonthlyBills(bid, "")) if (b.id == editBillId) { ym = b.ym; note.set(b.note); split = b.whole ? 1 : 0; }
            for (auto& r : g_app.conn->getBillReasons(editBillId)) {
                if (r.is_fee) { fee.set(FormatMoney(r.amount)); feeId = r.id; continue; }
                R x; x.why.set(r.reason); x.amt.set(FormatMoney(r.amount)); x.partner = r.partner_id; x.keep = false; x.id = r.id; reasons.push_back(std::move(x));
            }
            DataConn::MonthlyBill eb; for (auto& b : g_app.conn->getMonthlyBills(bid, ym)) if (b.id == editBillId) eb = b;
            for (auto& sh : BillSharesView(eb)) {
                if (sh.apartment_id <= 0) { if (split != 1) { split = 2; bldAmt.set(FormatMoney(sh.amount)); } continue; }   // the building's own part: whole, or one part of a mixed month
                bool found = false;
                for (auto& x : shares) if (x.apt == sh.apartment_id && x.user == sh.user_id) { x.amt.set(FormatMoney(sh.amount)); found = true; }
                if (!found) { S x; x.user = sh.user_id; x.apt = sh.apartment_id; x.name = sh.name; x.apt_label = sh.apartment; x.amt.set(FormatMoney(sh.amount)); shares.push_back(x); }   // someone who left: their part stays editable
            }
        }
        if (reasons.empty()) reasons.emplace_back();
        std::sort(shares.begin(), shares.end(), [](const S& a, const S& b) { return a.apt_label < b.apt_label; });
    }
    if (startOver) {           // the correction needs money back: what will happen, before anything changes
        ImGui::TextColored(kColOwed, "Η διόρθωση χρειάζεται επιστροφή χρημάτων.");
        CellText(("Τα έξοδα " + ShowDate(ym) + " θα ξεκινήσουν από την αρχή με τα νέα ποσά:").c_str());
        if (ToCents(backBill.collected) > 0) ImGui::BulletText("Εισπράξεις: τα %s σβήνονται και εισπράττονται ξανά.", Eur(backBill.collected).c_str());
        if (ToCents(backBill.paid) > 0) ImGui::BulletText("Πληρωμές εξόδων: τα %s γίνονται ξανά απλήρωτα.", Eur(backBill.paid).c_str());
        if (ToCents(backBill.from_fund) > 0) ImGui::BulletText("Αποθεματικό: παίρνει πίσω %s.", Eur(backBill.from_fund).c_str());
        if (!backRows.empty()) {
            static const ListColDef cols[] = { LC("Διαμ."), LC("Ένοικος"), LC("Είχε πληρώσει"), LC("Θα χρωστάει") };
            static ListView g;
            auto text = [](const BackRow& r, int c) -> std::string { switch (c) { case 0: return r.apt; case 1: return r.name; case 2: return Eur(r.paid); case 3: return Eur(r.now); } return std::string(); };
            DrawMiniList("bill_money_back", g, cols, 4, backRows, text, [&](const BackRow& r, int c) { CellText(text(r, c).c_str()); }, [](const BackRow&) {});
        }
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
        if (ImGui::Button("Διόρθωση από την αρχή", ImVec2(230, 0))) {
            if (g_app.conn->redoMonthlyBill(editBillId, note.str(), backRs, backSh)) {
                if (!backKeep.empty() && !g_app.conn->rememberExpenseShortcuts(bid, backKeep)) g_app.conn->takeLastError();
                ImGui::CloseCurrentPopup();
            } else err = g_app.conn->takeLastError();
        }
        ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(120, 0))) { startOver = false; err.clear(); }
        return;
    }
    {   auto shift = [&](int k) { int y = std::atoi(ym.substr(0, 4).c_str()), m = std::atoi(ym.substr(5, 2).c_str()) + k; if (m < 1) { m = 12; y--; } if (m > 12) { m = 1; y++; } char t[16]; std::snprintf(t, sizeof(t), "%04d-%02d", y, m); ym = t; };
        ImGui::AlignTextToFramePadding(); CellText("Μήνας:"); ImGui::SameLine();
        ImGui::BeginDisabled(editing);
        if (ImGui::ArrowButton("##bym0", ImGuiDir_Left)) shift(-1);
        ImGui::SameLine(); ImGui::Text("%s", ShowDate(ym).c_str()); ImGui::SameLine();
        if (ImGui::ArrowButton("##bym1", ImGuiDir_Right)) shift(1);
        ImGui::EndDisabled();
        ImGui::SameLine(); ImGui::TextDisabled(editing ? "· διόρθωση" : "· οι ένοικοι χρωστάνε αμέσως το μερίδιό τους."); }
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
        // then the common shortcuts this building has not taken (no partner): after its own, wrapped the same way
        static Cached<std::vector<DataConn::CommonShortcut>> cm;
        const auto& commons = cm.get("", [] { return g_app.conn->getCommonShortcuts(); });
        bool first = true; const float wrapW = 690.0f, sp = ImGui::GetStyle().ItemSpacing.x; float x = 0;
        for (auto& c : commons) { bool has = false; for (auto& y : list) if (y.common_id == c.id || FoldGreek(y.label) == FoldGreek(c.label)) has = true;
            if (has || hasLine(c.label)) continue;
            if (first) { first = false; ImGui::TextDisabled("Κοινές συντομεύσεις (χωρίς συνεργάτη):"); }
            const std::string lbl = c.label + "  " + (ToCents(c.amount) > 0 ? Eur(c.amount) : std::string("—"));
            const float w = ImGui::CalcTextSize(lbl.c_str()).x + 2 * ImGui::GetStyle().FramePadding.x;
            if (x > 0 && x + w > wrapW) x = 0; else if (x > 0) ImGui::SameLine();
            ImGui::PushID(-c.id - 1);
            if (ImGui::SmallButton(lbl.c_str())) addLine(c.label, c.amount, -1);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Κοινή συντόμευση «%s», χωρίς συνεργάτη", ShowDate(c.label).c_str());
            ImGui::PopID(); x += w + sp; }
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
                ImGui::Text("%s%s · %s", b.contract ? "Σύμβαση: " : "", ShowDate(b.label).c_str(), DateGr(b.date).c_str()); ImGui::SameLine(360);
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
    {   // our own payment: always a line of the month, the last one's amount filled in
        ImGui::AlignTextToFramePadding(); ImGui::TextColored(ImVec4(0.55f, 0.65f, 1.0f, 1), "Αμοιβή διαχείρισης (δική μας)");
        ImGui::SameLine(258); ImGui::SetNextItemWidth(100); UiInputNumberWithHint("##fee", "ποσό", fee.data, sizeof(fee.data));
        ImGui::SameLine(); ImGui::TextDisabled("πάντα μέσα · η τελευταία μένει ως η αμοιβή της πολυκατοικίας (0 αν δεν χρεώνουμε)");
        double v = 0; if (fee.str().empty() || !ParseMoney(fee.str(), v) || ToCents(v) < 0) ok = false; else total += ToCents(v);
    }
    for (size_t i = 0; i < reasons.size(); ) {
        ImGui::PushID((int)i);
        ImGui::SetNextItemWidth(250); UiInputTextWithHint("##w", "αιτία (π.χ. ΔΕΗ κοινοχρήστων)", reasons[i].why.data, sizeof(reasons[i].why.data)); ImGui::SameLine();
        ImGui::SetNextItemWidth(100); UiInputNumberWithHint("##a", "ποσό", reasons[i].amt.data, sizeof(reasons[i].amt.data)); ImGui::SameLine();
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
    ImGui::RadioButton("Ανάλυση στα διαμερίσματα", &split, 0);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Κάθε διαμέρισμα χρωστάει το μερίδιό του");
    ImGui::SameLine(); ImGui::RadioButton("Όλη η πολυκατοικία (ένα σύνολο)", &split, 1);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Χωρίς ανάλυση: τα έξοδα χρεώνονται στην πολυκατοικία ως ένα σύνολο,\nσαν ένα διαμέρισμα που χρωστάει. Ο επόμενος μήνας διαλέγει ξανά.");
    // (the «Μικτή» choice is gone: building or apartments only; a month once saved as mixed opens as apartments)
    if (split == 2) split = 0;
    if (false) ImGui::SetTooltip("Η πολυκατοικία ως ένα ακόμα διαμέρισμα: ένα μέρος τα χρωστάει\nη ίδια (ως σύνολο) και το υπόλοιπο μοιράζεται στα διαμερίσματα.");
    const bool whole = split == 1, mixed = split == 2;
    if (whole) {
        ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "Όλη η πολυκατοικία χρωστάει %s", Eur(FromCents(total)).c_str());
        ImGui::SameLine(); ImGui::TextDisabled("· μία γραμμή, χωρίς μερίδια ενοίκων");
    }
    else if (shares.empty()) ImGui::TextColored(kColOwed, "Η πολυκατοικία δεν έχει διαμερίσματα (Διαμερίσματα & ένοικοι). Διαλέξτε «Όλη η πολυκατοικία».");
    else if (ImGui::SmallButton("Ίσα σε όλους")) {
        const long long n = (long long)shares.size() + (mixed ? 1 : 0), each = total / n, rest = total - each * n;
        for (size_t i = 0; i < shares.size(); i++) shares[i].amt.set(FormatMoney(FromCents(each + ((long long)i < rest ? 1 : 0))));
        if (mixed) bldAmt.set(FormatMoney(FromCents(each)));      // the building: one more part
    }
    if (!whole) {
    ImGui::BeginChild("##billshares", ImVec2(690, std::min(300.0f, ImGui::GetFrameHeightWithSpacing() * (float)(shares.size() + (mixed ? 1 : 0)) + 8.0f)));
    if (mixed) {             // the building as one more apartment, first
        ImGui::AlignTextToFramePadding(); ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "Αδιανέμητα");
        ImGui::SameLine(420); ImGui::SetNextItemWidth(110); UiInputNumberWithHint("##bld", "ποσό", bldAmt.data, sizeof(bldAmt.data));
        double v = 0; if (!bldAmt.str().empty()) { if (!ParseMoney(bldAmt.str(), v) || ToCents(v) < 0) ok = false; else sum += ToCents(v); }
    }
    for (size_t i = 0; i < shares.size(); i++) {
        ImGui::PushID((int)i);
        ImGui::AlignTextToFramePadding();
        if (shares[i].empty) ImGui::TextDisabled("%s · %s", shares[i].apt_label.c_str(), ShowDate(shares[i].name).c_str()); else ImGui::Text("%s · %s", shares[i].apt_label.c_str(), ShowDate(shares[i].name).c_str());
        if (shares[i].empty && ImGui::IsItemHovered()) ImGui::SetTooltip("Κανένας ένοικος καταχωρισμένος: το διαμέρισμα χρεώνεται κανονικά\n(στην καρτέλα της πολυκατοικίας, για αυτό το διαμέρισμα).");
        ImGui::SameLine(420);
        ImGui::SetNextItemWidth(110); UiInputNumberWithHint("##s", "ποσό", shares[i].amt.data, sizeof(shares[i].amt.data));
        double v = 0; if (!shares[i].amt.str().empty()) { if (!ParseMoney(shares[i].amt.str(), v) || ToCents(v) < 0) ok = false; else sum += ToCents(v); }
        ImGui::PopID();
    }
    ImGui::EndChild();
    }
    const bool match = total > 0 && (whole || sum == total);
    if (!whole) ImGui::TextColored(match ? kColIn : kColOwed, "Μερίδια %s από %s%s", Eur(FromCents(sum)).c_str(), Eur(FromCents(total)).c_str(), match ? "" : " · πρέπει να είναι ίσα");
    UiInputText("Σημείωση", note.data, sizeof(note.data));
    if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
    ImGui::BeginDisabled(!ok || !match);
    if (ImGui::Button(editing ? "Αποθήκευση διόρθωσης" : whole ? "Καταχώριση και χρέωση πολυκατοικίας" : "Καταχώριση και χρέωση ενοίκων", ImVec2(280, 0))) {
        std::vector<DataConn::BillReason> rs, keep;
        { DataConn::BillReason f; f.reason = "Αμοιβή διαχείρισης"; ParseMoney(fee.str(), f.amount); f.is_fee = true; f.id = editing ? feeId : -1; rs.push_back(f); }
        for (auto& r : reasons) { DataConn::BillReason x; x.reason = r.why.str(); ParseMoney(r.amt.str(), x.amount); x.partner_id = r.partner; x.id = r.id; rs.push_back(x); if (r.keep) keep.push_back(x); }
        std::vector<JointShare> sh;          // empty = the whole building as one
        if (mixed) { double v = 0; if (!bldAmt.str().empty()) ParseMoney(bldAmt.str(), v);
                     if (ToCents(v) > 0) { JointShare j; j.apartment_id = 0; j.user_id = g_app.conn->buildingClientId(bid); j.amount = v; sh.push_back(j); } }
        if (!whole) for (auto& x : shares) { double v = 0; if (!x.amt.str().empty()) ParseMoney(x.amt.str(), v); if (ToCents(v) <= 0) continue; JointShare j; j.apartment_id = x.apt; j.user_id = x.user; j.amount = v; sh.push_back(j); }
        if (editing) {
            double back = 0;
            if (g_app.conn->editMonthlyBill(editBillId, note.str(), rs, sh, &back)) {
                if (!keep.empty() && !g_app.conn->rememberExpenseShortcuts(bid, keep)) g_app.conn->takeLastError();
                ImGui::CloseCurrentPopup();
            } else if (back < 0) {             // money would have to go back: ask before the month starts over
                g_app.conn->takeLastError(); err.clear(); startOver = true; backRs = rs; backSh = sh; backKeep = keep; backRows.clear();
                for (auto& b : g_app.conn->getMonthlyBills(bid, ym)) if (b.id == editBillId) backBill = b;
                auto newShare = [&](int apt, int user) { long long n = 0; for (auto& j : sh) if (j.apartment_id == apt && j.user_id == user) n += ToCents(j.amount); return n; };
                std::set<std::pair<int,int>> seen;
                for (auto& o : BillSharesView(backBill)) {
                    seen.insert({ o.apartment_id, o.user_id });
                    backRows.push_back({ o.apartment, o.name, o.paid, whole ? (o.apartment_id <= 0 ? FromCents(total) : 0.0) : FromCents(newShare(o.apartment_id, o.user_id)) });
                }
                if (!whole) for (auto& x : shares) if (!seen.count({ x.apt, x.user }) && newShare(x.apt, x.user) > 0) backRows.push_back({ x.apt_label, x.name, 0.0, FromCents(newShare(x.apt, x.user)) });
            } else err = g_app.conn->takeLastError();
        } else if (g_app.conn->addMonthlyBill(bid, ym, note.str(), rs, sh) > 0) {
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
static int g_billFront = -1;            // the card just asked for: it comes to the front, open already or not
void OpenBillWindow(const DataConn::MonthlyBill& b) { OpenBillWindowById(b.id, b.building_id, b.ym); }
void OpenBillWindowById(int billId, int buildingId, const std::string& ym) {
    g_billFront = billId;
    for (auto& w : g_billWins) if (w.id == billId) return;
    g_billWins.push_back({billId, buildingId, ym});
}
std::vector<DataConn::BillShare> BillSharesView(const DataConn::MonthlyBill& b) {
    auto raw = g_app.conn->getBillShares(b.id);
    if (!b.analysed) return raw;
    std::vector<DataConn::BillShare> out; for (auto& s : raw) if (s.apartment_id > 0) out.push_back(s);     // what the building had collected is in the parts below
    std::vector<DataConn::Resident> who; std::map<int, std::string> apt;
    for (auto& w : g_app.conn->getWholeBillPaid(b.id)) {
        auto it = std::find_if(out.begin(), out.end(), [&](const auto& s) { return s.apartment_id == w.apartment_id && s.user_id == w.user_id; });
        if (it == out.end()) {                                  // all paid before: no charge of its own
            if (apt.empty()) { who = g_app.conn->getResidents(b.building_id, true); for (auto& a : g_app.conn->getApartmentsForBuilding(b.building_id)) apt[a.id] = a.label; }
            DataConn::BillShare s; s.user_id = w.user_id; s.apartment_id = w.apartment_id; s.apartment = apt.count(w.apartment_id) ? apt[w.apartment_id] : std::string();
            for (auto& r : who) if (r.user_id == w.user_id) s.name = r.full_name;
            out.push_back(s); it = std::prev(out.end());
        }
        it->amount = FromCents(ToCents(it->amount) + ToCents(w.paid)); it->paid = FromCents(ToCents(it->paid) + ToCents(w.paid));
    }
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& c) { return a.apartment < c.apartment; });
    return out;
}
void DrawBillShares(const char* id, const std::vector<DataConn::BillShare>& shares, const DataConn::MonthlyBill* collect) {
    static std::map<std::string, ListView> gs; static const ListColDef cols[6] = { LC("Διαμ."), LC("Ένοικος"), LC("Μερίδιο"), LC("Πλήρωσε"), LC("Οφείλει"), LCA };
    auto text = [](const DataConn::BillShare& x, int c) -> std::string { switch (c) { case 0: return x.apartment; case 1: return x.name; case 2: return Eur(x.amount); case 3: return Eur(x.paid); case 4: return Eur(x.balance); default: return ""; } };
    gs[id].Numbers({ {2, LN_MONEY, true}, {3, LN_MONEY, false}, {4, LN_MONEY, false} });
    DrawMiniListN(id, gs[id], cols, 6, shares, text, [&](const DataConn::BillShare& x, int c) {
        if (c == 5) { if (collect && ToCents(x.balance) > 0 && !x.charges.empty()) { ImGui::PushID(x.user_id); if (ImGui::SmallButton("Είσπραξη")) OpenCollectShare(*collect, x); ImGui::PopID(); } }
        else if (c == 1) { if (LinkCell(x.name)) { if (x.apartment_id > 0) OpenResident(x.user_id); else OpenUserProfile(x.user_id); } }
        else if (c == 0 && x.apartment_id <= 0) ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "%s", x.apartment.c_str());
        else if (c == 3) { if (ToCents(x.paid) > 0) ImGui::TextColored(kColIn, "%s", Eur(x.paid).c_str()); else ImGui::TextDisabled("—"); }
        else if (c == 4) { if (ToCents(x.balance) > 0) ImGui::TextColored(kColOwed, "%s", Eur(x.balance).c_str()); else ImGui::TextDisabled("—"); }
        else CellText(text(x, c).c_str()); }, [](const DataConn::BillShare&) {},
        [](const DataConn::BillShare& x, int c) -> double { return c == 2 ? x.amount : c == 3 ? x.paid : c == 4 ? x.balance : std::nan(""); });
}
void DrawBillReasons(const char* id, const std::vector<DataConn::BillReason>& reasons, bool paid, const std::string& paidDate, int billId) {
    (void)paid; (void)paidDate;
    static std::map<std::string, ListView> gs; static const ListColDef cols[5] = { LC("Αιτία"), LC("Συνεργάτης"), LC("Ποσό"), LC("Κατάσταση"), LCA };
    auto text = [](const DataConn::BillReason& r, int c) -> std::string {
        switch (c) { case 0: return r.reason; case 1: return r.partner; case 2: return Eur(r.amount);
                     case 3: return r.paid ? "Πληρώθηκε " + DateGr(r.paid_date) + (ToCents(r.from_fund) > 0 ? " · αποθεματικό " + Eur(r.from_fund) : std::string())
                                           : std::string(r.partner_id > 0 ? "Του χρωστάμε" : "Απλήρωτο");
                     default: return ""; } };
    gs[id].Numbers({ {2, LN_MONEY, true} });
    DrawMiniListN(id, gs[id], cols, 5, reasons, text, [&](const DataConn::BillReason& r, int c) {
        if (c == 1) { if (r.partner_id > 0) { if (LinkCell(r.partner)) g_bpCard = r.partner_id; } else ImGui::TextDisabled("—"); }
        else if (c == 3) ImGui::TextColored(r.paid ? kColIn : kColWeOwe, "%s", text(r, c).c_str());
        else if (c == 4) { if (!r.paid && billId > 0 && r.id > 0) { ImGui::PushID(r.id); if (ImGui::SmallButton("Πληρωμή")) OpenPayBillLines(billId, r.id);
                           if (ImGui::IsItemHovered()) ImGui::SetTooltip(r.partner_id > 0 ? "Πληρωμή μόνο αυτής της γραμμής (σε αυτόν τον συνεργάτη)" : "Πληρωμή μόνο αυτής της γραμμής"); ImGui::PopID(); } }
        else CellText(text(r, c).c_str()); }, [](const DataConn::BillReason&) {},
        [](const DataConn::BillReason& r, int c) -> double { return c == 2 ? r.amount : std::nan(""); });
}

void DrawBillBars(const DataConn::MonthlyBill& b) {
    const double tot = b.total > 0.005 ? b.total : 1.0;
    const float labW = 190.0f;
    ImGui::AlignTextToFramePadding(); ImGui::TextColored(kColIn, "Είσπραξη από ενοίκους"); ImGui::SameLine(labW);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.27f, 0.68f, 0.42f, 1));
    ImGui::ProgressBar((float)std::clamp(b.collected / tot, 0.0, 1.0), ImVec2(-1, 0), ("μαζεύτηκαν " + Eur(b.collected) + " από " + Eur(b.total) + (ToCents(b.owed) > 0 ? " · μένουν " + Eur(b.owed) : std::string())).c_str());
    ImGui::PopStyleColor();
    ImGui::AlignTextToFramePadding(); ImGui::TextColored(kColWeOwe, "Πληρωμή εξόδων"); ImGui::SameLine(labW);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.85f, 0.55f, 0.20f, 1));
    const double left = std::max(0.0, MoneySub(b.total, b.paid));
    ImGui::ProgressBar((float)std::clamp(b.paid / tot, 0.0, 1.0), ImVec2(-1, 0), ("πληρώθηκαν " + Eur(b.paid) + " από " + Eur(b.total) + (ToCents(left) > 0 ? " · μένουν " + Eur(left) : std::string())).c_str());
    ImGui::PopStyleColor();
}

// ---- «Πληρωμή»: tick the lines to pay now. Money comes from what the residents paid for the month, then the Αποθεματικό.
static int g_payBill = -1, g_payReason = -1; static bool g_payOpen = false;
void OpenPayBillLines(int billId, int reasonId) { g_payBill = billId; g_payReason = reasonId; g_payOpen = true; }
static void DrawPayBillLinesPopup() {
    static int forBill = -1; static std::set<int> ticked; static std::map<int, double> part; static std::string err; static DataConn::MonthlyBill b; static std::vector<DataConn::BillReason> rs;
    static std::string doneMsg;            // paid: said before the window closes (the month may close with it)
    if (g_payOpen) {
        g_payOpen = false; forBill = g_payBill; err.clear(); doneMsg.clear(); ticked.clear(); part.clear(); rs = g_app.conn->getBillReasons(forBill); b = DataConn::MonthlyBill{};
        int bid = -1; for (int x : g_app.conn->getManagedBuildings()) for (auto& m : g_app.conn->getMonthlyBills(x, "")) if (m.id == forBill) { b = m; bid = x; }
        (void)bid;
        for (auto& r : rs) if (!r.paid && ToCents(r.amount) > 0) part[r.id] = FromCents(ToCents(r.amount) - ToCents(r.paid_amt));       // what is left of each line
        for (auto& r : rs) if (!r.paid && ToCents(r.amount) > 0 && r.id == g_payReason) ticked.insert(r.id);      // nothing ticked, unless «Πληρωμή» was pressed on this very line
        ImGui::OpenPopup("Πληρωμή εξόδων##paylines");
    }
    ImGui::SetNextWindowSize(ImVec2(860, 0), ImGuiCond_Appearing);
    if (!BeginModalFit("Πληρωμή εξόδων##paylines", nullptr, ImGuiWindowFlags_None)) return;
    if (!doneMsg.empty()) {
        ImGui::SetWindowFontScale(1.2f); ImGui::TextColored(kColIn, "Έγινε: %s", doneMsg.c_str()); ImGui::SetWindowFontScale(1.0f);
        ImGui::Spacing(); DrawBillBars(b); ImGui::Spacing();
        if (ImGui::Button("Κλείσιμο", ImVec2(140, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_Enter, false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup(); return;
    }
    ImGui::Text(g_payReason > 0 ? "Πληρωμή μίας γραμμής · έξοδα %s" : "Πληρωμή εξόδων %s", ShowDate(b.ym).c_str()); ImGui::SameLine(); ImGui::TextDisabled("· σύνολο %s", Eur(b.total).c_str());
    ImGui::TextDisabled("Κλικ στις γραμμές που πληρώνετε τώρα· στο «Πληρώνετε τώρα» μπορείτε να βάλετε μέρος του ποσού: το υπόλοιπο μένει οφειλή.");
    long long want = 0; int unpaid = 0;
    {   // the lines to pay, on the list module; what is ticked is added up over every line, not only the page
        std::vector<DataConn::BillReason> lines; for (auto& r : rs) if (r.paid || ToCents(r.amount) != 0) lines.push_back(r);   // a 0 € line is paid along with the others
        std::stable_partition(lines.begin(), lines.end(), [](const auto& r) { return !r.paid; });      // what can be paid first, the paid ones after, faded
        for (auto& r : lines) if (!r.paid) { unpaid++; if (ticked.count(r.id)) want += std::min(ToCents(part[r.id]), ToCents(r.amount) - ToCents(r.paid_amt)); }
        static const ListColDef cols[] = { LC("Έξοδο"), LC("Ποσό"), LC("Έχουν πληρωθεί"), LC("Πληρώνετε τώρα"), LC("Κατάσταση") };
        static ListView g;
        auto text = [](const DataConn::BillReason& r, int c) -> std::string {
            switch (c) { case 0: return r.reason + (r.partner.empty() ? "" : " · " + r.partner); case 1: return Eur(r.amount); case 2: return Eur(r.paid_amt);
                         case 3: return r.paid ? std::string("–") : Eur(FromCents(ToCents(r.amount) - ToCents(r.paid_amt)));
                         case 4: return r.paid ? "ΠΛΗΡΩΘΗΚΕ " + DateGr(r.paid_date) : ToCents(r.paid_amt) > 0 ? std::string("μέρος πληρώθηκε") : std::string("απλήρωτο"); }
            return std::string(); };
        auto cell = [&](const DataConn::BillReason& r, int c) {
            ImGui::PushID(r.id);
            const bool on = ticked.count(r.id) > 0;
            if (r.paid) {                                   // paid: the whole row faded, nothing to tick
                if (c == 0) { TickMark(true, true); ImGui::SameLine(); }
                if (c == 4) ImGui::TextColored(ImVec4(0.40f, 0.75f, 0.50f, 0.85f), "%s", text(r, 4).c_str());
                else ImGui::TextColored(ImVec4(0.55f, 0.57f, 0.62f, 0.65f), "%s", text(r, c).c_str());
                ImGui::PopID(); return;
            }
            if (c == 0) { if (on) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(60, 130, 215, 60)); TickMark(on); ImGui::SameLine(); CellText(text(r, 0).c_str()); } else if (c == 1) CellText(Eur(r.amount).c_str());
            else if (c == 2) { if (ToCents(r.paid_amt) > 0) ImGui::TextColored(kColIn, "%s", Eur(r.paid_amt).c_str()); else ImGui::TextDisabled("—"); }
            else if (c == 3) {
                if (r.paid) ImGui::TextDisabled("—");
                else { const double left = FromCents(ToCents(r.amount) - ToCents(r.paid_amt)); double& v = part[r.id];
                       ImGui::BeginDisabled(!ticked.count(r.id)); ImGui::SetNextItemWidth(110); InputMoney("##part", &v); ImGui::EndDisabled();
                       v = std::clamp(v, 0.0, left);
                       if (ToCents(v) < ToCents(left) && ticked.count(r.id)) { ImGui::SameLine(); ImGui::TextColored(kColOwed, "μένουν %s", Eur(FromCents(ToCents(left) - ToCents(v))).c_str()); } }
            }
            else { if (r.paid) ImGui::TextColored(kColIn, "πληρώθηκε %s", DateGr(r.paid_date).c_str()); else if (ToCents(r.paid_amt) > 0) ImGui::TextColored(kColOwed, "μέρος πληρώθηκε"); else ImGui::TextDisabled("απλήρωτο"); }
            ImGui::PopID(); };
        DrawMiniList("bill_pay_lines", g, cols, 5, lines, text, cell, [&](const DataConn::BillReason& r) { if (!r.paid && ToCents(r.amount) > 0 && !ticked.erase(r.id)) ticked.insert(r.id); });
        if (unpaid < (int)lines.size()) ImGui::TextDisabled("%d από %d έχουν ήδη πληρωθεί (με τα αχνά γράμματα).", (int)lines.size() - unpaid, (int)lines.size());
    }
    if (unpaid > 1) { if (ImGui::SmallButton("Όλες")) { for (auto& r : rs) if (!r.paid && ToCents(r.amount) > 0) ticked.insert(r.id); } ImGui::SameLine(); if (ImGui::SmallButton("Καμία")) ticked.clear(); }
    const long long pot = ToCents(g_app.conn->billCollectedUnspent(forBill)), fund = ToCents(g_app.conn->getFundBalance(b.building_id));
    const long long fromPot = std::min(want, pot), fromFund = want - fromPot;
    ImGui::Spacing();
    ImGui::Text("Πληρώνετε %s", Eur(FromCents(want)).c_str());
    ImGui::TextDisabled("από εισπράξεις του μήνα %s (διαθέσιμες %s)", Eur(FromCents(fromPot)).c_str(), Eur(FromCents(pot)).c_str());
    if (fromFund > 0) ImGui::TextColored(fromFund > fund ? kColOut : kColWeOwe, "από το αποθεματικό %s (υπάρχουν %s → μένουν %s)", Eur(FromCents(fromFund)).c_str(), Eur(FromCents(fund)).c_str(), Eur(FromCents(fund - fromFund)).c_str());
    const bool enough = fromFund <= fund;
    if (!enough) ImGui::TextColored(kColOut, "Το αποθεματικό δεν φτάνει για όλες: βγάλτε κάποιο τικ ή πληρώστε μέρος.");
    if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
    ImGui::BeginDisabled(ticked.empty() || want <= 0 || !enough);
    if (ImGui::Button(ticked.empty() ? "Διαλέξτε τι θα πληρώσετε" : want > 0 && (int)ticked.size() == unpaid ? "Πληρωμή όλων" : "Πληρωμή επιλεγμένων", ImVec2(240, 0))) {
        std::vector<std::pair<int, double>> pays; for (int id : ticked) pays.push_back({ id, part[id] });
        if (g_app.conn->payBillAmounts(forBill, pays, CurrentDateString())) {
            for (auto& m : g_app.conn->getMonthlyBills(b.building_id, b.ym)) if (m.id == forBill) b = m;      // the bars as they are now
            doneMsg = "Πληρώθηκαν " + Eur(FromCents(want)) + (b.status == "open" ? std::string(". Τα υπόλοιπα μένουν ενεργά.") : std::string(". Ο μήνας εξοφλήθηκε και πάει στο «Ιστορικό εξόδων»."));
        } else err = g_app.conn->takeLastError();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(110, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// ---- «Είσπραξη» on a row of a month's expenses: how much that apartment (or the building as one) paid of what it owes.
static DataConn::MonthlyBill g_colBill; static DataConn::BillShare g_colShare; static bool g_colOpen = false;
void OpenCollectShare(const DataConn::MonthlyBill& b, const DataConn::BillShare& s) { g_colBill = b; g_colShare = s; g_colOpen = true; }
static void DrawCollectBillPopup() {
    static double pay = 0; static std::string date, err;
    const DataConn::BillShare& s = g_colShare;
    if (g_colOpen) { g_colOpen = false; err.clear(); date = CurrentDateString(); pay = s.balance; ImGui::OpenPopup("Είσπραξη εξόδων##colbill"); }
    ImGui::SetNextWindowSize(ImVec2(460, 0), ImGuiCond_Appearing);
    if (!BeginModalFit("Είσπραξη εξόδων##colbill", nullptr, ImGuiWindowFlags_None)) return;
    ImGui::Text("Έξοδα %s", ShowDate(g_colBill.ym).c_str());
    ImGui::SameLine(); ImGui::TextDisabled("· %s", s.apartment_id <= 0 ? "όλη η πολυκατοικία" : ("Διαμ. " + s.apartment + (s.name.empty() ? "" : " · " + s.name)).c_str());
    ImGui::Spacing();
    ImGui::Text("Οφείλει"); ImGui::SameLine(120); ImGui::TextColored(kColOwed, "%s", Eur(s.balance).c_str());
    ImGui::AlignTextToFramePadding(); ImGui::Text("Πλήρωσε"); ImGui::SameLine(120); ImGui::SetNextItemWidth(140);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    InputMoney("€##whole", &pay); pay = std::clamp(pay, 0.0, s.balance);
    ImGui::SameLine(); if (ToCents(pay) < ToCents(s.balance)) ImGui::TextColored(kColOwed, "μένουν %s", Eur(MoneySub(s.balance, pay)).c_str()); else ImGui::TextColored(kColIn, "εξοφλείται");
    ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία"); ImGui::SameLine(120); DatePicker("coldate", date, ImVec2(0, 1));
    ImGui::Spacing();
    if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
    ImGui::BeginDisabled(ToCents(pay) <= 0 || date.empty());
    if (ImGui::Button("Καταχώριση", ImVec2(160, 0))) {
        long long left = ToCents(pay);
        MoneyPayment m; m.user_id = s.user_id; m.pay_date = date; m.amount = pay; m.direction = "in"; m.method = kReceiptMethodCodes[0];
        std::vector<Allocation> al;
        for (int cid : s.charges) { const Payment c = g_app.conn->getPaymentById(cid); const long long t = std::min(left, ToCents(c.amount_due) - ToCents(c.amount_paid));
                                    if (t > 0) { al.push_back({-1, cid, FromCents(t)}); left -= t; } }
        if (g_app.conn->recordPayments({ { m, al } })) ImGui::CloseCurrentPopup(); else err = g_app.conn->takeLastError();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(110, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void DrawBillWindows() {
    DrawPayBillLinesPopup();
    DrawCollectBillPopup();
    std::vector<BillWin> wins = g_billWins;
    for (auto& w : wins) {
        struct Ev { std::string date, text; int kind = 0; };     // kind 0 plain, 1 money in, 2 money out
        struct V { DataConn::MonthlyBill b; double deposit = 0, fundBefore = 0, fundAfter = 0; bool fundKnown = false;
                   std::vector<DataConn::BillReason> reasons; std::vector<DataConn::BillShare> shares; std::vector<Ev> events; };
        static std::map<int, Cached<V>> cache;
        const V& v = cache[w.id].get("", [&] { V x; for (auto& b : g_app.conn->getMonthlyBills(w.building, w.ym)) if (b.id == w.id) x.b = b;
            x.deposit = g_app.conn->getFundBalance(w.building); x.reasons = g_app.conn->getBillReasons(w.id); x.shares = g_app.conn->getBillShares(w.id);
            // what happened, in order: logged, every payment of a share, the cost paid (and the Αποθεματικό it took)
            x.events.push_back({ x.b.created_at.substr(0, 10), "Καταχώριση εξόδων " + ShowDate(x.b.ym) + " · " + Eur(x.b.total) + (x.b.whole ? " · σε όλη την πολυκατοικία" : " · σε " + std::to_string(x.shares.size()) + " μερίδια"), 0 });
            for (auto& s : x.shares) { std::set<int> seen;
                for (int cid : s.charges) for (auto& mp : g_app.conn->getMoneyForCharge(cid)) if (seen.insert(mp.id).second)
                    x.events.push_back({ mp.pay_date, s.apartment + " · " + s.name + " πλήρωσε " + Eur(mp.allocated > 0 ? mp.allocated : mp.amount), 1 }); }
            if (x.b.status == "resolved") {
                const auto moves = g_app.conn->pageFundMoves(w.building, 0, 1000000, false);
                const std::string cover = "Κάλυψη κόστους " + x.b.ym + ":";
                for (auto& m : moves) if (ToCents(x.b.covered) > 0 ? m.description.rfind(cover, 0) == 0 : m.date <= x.b.resolved_date) {
                    x.fundAfter = m.balance; x.fundBefore = FromCents(ToCents(m.balance) + ToCents(x.b.covered)); x.fundKnown = true; break; }
                if (!x.fundKnown && ToCents(x.b.covered) == 0) x.fundKnown = true;
                std::string t = "Πληρώθηκε το κόστος " + Eur(x.b.total);
                if (ToCents(x.b.covered) > 0) t += ": εισπράξεις " + Eur(MoneySub(x.b.total, x.b.covered)) + " + αποθεματικό " + Eur(x.b.covered) + " (" + Eur(x.fundBefore) + " → " + Eur(x.fundAfter) + ")";
                else t += " από τις εισπράξεις";
                x.events.push_back({ x.b.resolved_date, t, 2 });
            }
            for (auto& r : x.reasons) if (r.paid)       // every line paid, on its own day
                x.events.push_back({ r.paid_date, "Πληρώθηκε «" + r.reason + "» " + Eur(r.amount) + (r.partner_id > 0 ? " στον συνεργάτη " + r.partner : std::string()) +
                                                  (ToCents(r.from_fund) > 0 ? " (αποθεματικό " + Eur(r.from_fund) + ")" : std::string()), 2 });
            std::stable_sort(x.events.begin(), x.events.end(), [](const Ev& a, const Ev& b) { return a.date < b.date; });
            x.shares = BillSharesView(x.b);             // shown as the apartments stand (a month analysed later: the whole share of each)
            return x; });
        const auto& b = v.b;
        bool open = true;
        ImGui::SetNextWindowSize(ImVec2(680, 560), ImGuiCond_FirstUseEver);
        std::string title = "Έξοδα " + ShowDate(w.ym) + "###billwin_" + std::to_string(w.id);
        if (b.id <= 0) { const int gone = w.id; g_billWins.erase(std::remove_if(g_billWins.begin(), g_billWins.end(), [gone](const BillWin& x) { return x.id == gone; }), g_billWins.end()); continue; }      // it was cancelled
        if (g_billFront == w.id) { ImGui::SetNextWindowFocus(); g_billFront = -1; }
        if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
            const bool res = b.status == "resolved";
            ImGui::Text("Σύνολο %s", Eur(b.total).c_str()); ImGui::SameLine(); ImGui::TextColored(kColIn, "· εισπράχθηκαν %s", Eur(b.collected).c_str());
            if (ToCents(b.owed) > 0) { ImGui::SameLine(); ImGui::TextColored(kColOwed, res ? "· οφειλές προς το αποθεματικό %s" : "· οφειλές %s", Eur(b.owed).c_str()); }
            if (res) { ImGui::TextColored(kColIn, "Πληρώθηκε %s", DateGr(b.resolved_date).c_str()); if (ToCents(b.covered) > 0) { ImGui::SameLine(); ImGui::TextDisabled("(από το αποθεματικό %s)", Eur(b.covered).c_str()); }
                if (v.fundKnown) { ImGui::SameLine(); if (ToCents(b.covered) > 0) ImGui::TextDisabled("· αποθεματικό %s → %s", Eur(v.fundBefore).c_str(), Eur(v.fundAfter).c_str()); else ImGui::TextDisabled("· αποθεματικό εκείνη τη μέρα %s", Eur(v.fundAfter).c_str()); } }
            else {
                ImGui::TextColored(kColWeOwe, "Ενεργό κόστος"); ImGui::SameLine();
                {   double toP = 0; for (auto& r : v.reasons) if (r.partner_id > 0 && !r.paid) toP = FromCents(ToCents(toP) + ToCents(r.amount) - ToCents(r.paid_amt));
                    if (ToCents(toP) > 0) { ImGui::TextColored(kColWeOwe, "· σε συνεργάτες %s", Eur(toP).c_str()); ImGui::SameLine(); } }
                if (ToCents(b.collected) == 0 && ToCents(b.paid) == 0) {
                    if (ImGui::SmallButton("Ακύρωση καταχώρισης")) { const int bid2 = w.id; const std::string lbl = "Έξοδα " + ShowDate(w.ym) + " · " + Eur(b.total);
                        RequestConfirm("Ακύρωση καταχώρισης", { {"Κόστος", lbl, "(ακύρωση)"} }, [bid2]() { g_app.conn->cancelMonthlyBill(bid2); }); }
                    ImGui::SameLine();
                }
                if (ImGui::SmallButton("Πληρωμή εξόδων…")) OpenPayBillLines(w.id);
            }
            if (b.whole) {           // logged on the whole building: it is analysed into the apartments, open or closed
                ImGui::TextColored(kColOwed, "Αδιανέμητα: δεν έχουν αναλυθεί ακόμα στα διαμερίσματα.");
                ImGui::SameLine(); if (ImGui::SmallButton("Ανάλυση στα διαμερίσματα…")) { OpenWholeMonthSplit(w.building, w.id); open = false; }
            }
            if (!res) DrawBillBars(b);
            if (!b.note.empty()) ImGui::TextDisabled("%s", ShowDate(b.note).c_str());
            SectionTitle("Ανάλυση εξόδων");
            DrawBillReasons(("why" + std::to_string(w.id)).c_str(), v.reasons, res, b.resolved_date, res ? -1 : w.id);
            SectionTitle(b.whole ? "Όλη η πολυκατοικία (χωρίς ανάλυση στους ενοίκους)" : "Ανά ένοικο");
            DrawBillShares(("who" + std::to_string(w.id)).c_str(), v.shares, &b);
            SectionTitle("Τι έγινε");
            for (auto& e : v.events) {
                ImGui::TextDisabled("%s", e.date.empty() ? "—" : DateGr(e.date).c_str()); ImGui::SameLine(100);
                if (e.kind == 1) ImGui::TextColored(kColIn, "%s", ShowDate(e.text).c_str()); else if (e.kind == 2) ImGui::TextColored(kColWeOwe, "%s", ShowDate(e.text).c_str()); else CellText(e.text.c_str());
            }
        }
        ImGui::End();
        if (!open) { const int id = w.id; g_billWins.erase(std::remove_if(g_billWins.begin(), g_billWins.end(), [id](const BillWin& x) { return x.id == id; }), g_billWins.end()); }
    }
}