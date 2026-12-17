// Αρχική: the home page (owings, we owe, notes drawer, scoring preview).
#include "Ui.h"
// Everything we owe, as one list: which partner, for which service / joint charge, how much is left. Opened by the purple tiles.
static bool g_showOwed = false;
void DrawOwedWindow() {
    if (!kWeOwePartners) g_showOwed = false;
    if (!g_showOwed) return;
    static ListModel<DataConn::PartnerJob> m;
    ImGui::SetNextWindowSize(ImVec2(1180, 560), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Οφειλόμενα: όσα οφείλουμε", &g_showOwed)) { ImGui::End(); return; }
    m.Init(PJ_COUNT, {{PJ_DATE, true}}, 20);
    const auto& pg = m.LoadT("owed",
        [&](const SortSpec& s, int off, int lim) { return g_app.conn->partnerJobs(0, "", "", PartnerJobSort(s), off, lim, 1, true); },
        [&] { return g_app.conn->countPartnerJobs(0, "", "", 1, true); }, PartnerJobText, PJ_COUNT);
    m.numOf = [](const DataConn::PartnerJob& j, int c) -> double { return c == PJ_AMOUNT ? j.amount : c == PJ_PAID ? j.paid : std::nan(""); };
    double total = g_app.conn->cashNow().owedOut;
    ImGui::TextColored(kColWeOwe, "Σύνολο οφειλόμενων: %s", Eur(total).c_str()); ImGui::SameLine(); ImGui::TextDisabled("· %d γραμμές", pg.count);
    ImGui::TextDisabled("Κάθε γραμμή είναι κόστος που δεν έχουμε πληρώσει (ή πληρώσαμε μερικώς). «Πληρωμή» πληρώνει όλο ή μέρος· «Άνοιγμα» δείχνει τη χρέωση.");
    if (pg.count == 0) ImGui::TextColored(kColIn, "Δεν οφείλουμε τίποτα.");
    else {
        DrawPartnerJobsTable("owedlist", pg.rows, true, std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2.2f), m.g);
        DrawPager(m.g.pager, "owedpg");
    }
    ImGui::End();
}
static void HomeFiguresRow(const char* id, const DataConn::HomeFigures& f) {
    const int nT = kWeOwePartners ? 4 : 2;      // (we pay / owe partners: out of the screen for now)
    if (!ImGui::BeginTable(id, nT, ImGuiTableFlags_SizingStretchSame)) return;
    ImGui::TableNextRow();
    struct T { const char* l; std::string v; ImVec4 c; std::string s; };
    const double weOwe = MoneySub(f.cost, f.costPaid);
    T tiles[4] = { { "Εισπράξεις", Eur(f.collected), kColIn, "από " + Eur(f.charged) + " που χρεώσαμε" },
                   { "Οφειλές", Eur(f.owed), kColOwed, std::to_string(f.charges) + " χρεώσεις" },
                   { "Πληρωμές", Eur(f.costPaid), kColOut, "από κόστος " + Eur(f.cost) },
                   { "Οφειλόμενα", Eur(weOwe), kColWeOwe, "κόστος απλήρωτο · κλικ" } };
    for (int i = 0; i < nT; i++) { ImGui::TableNextColumn(); ImGui::PushID(i);
        StatTile(tiles[i].l, tiles[i].v, tiles[i].c, tiles[i].s.c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 104));
        if (i == 3) { if (ImGui::IsItemHovered()) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ImGui::SetTooltip("Λίστα με όλα όσα οφείλουμε"); } if (ImGui::IsItemClicked(0)) g_showOwed = true; }
        ImGui::PopID(); }
    ImGui::EndTable();
}

// ---- Home: one look at the whole business. Period figures follow the date filter; what is owed (to us / by us) is always
// the total, any date. Our own income is kept apart from κοινόχρηστα, which is the buildings' money passing through us.
static bool HomeTile(const char* label, const std::string& value, ImVec4 col, const std::string& sub, const char* tip = nullptr) {
    StatTile(label, value, col, sub.c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 96));
    bool hov = ImGui::IsItemHovered();
    if (hov && tip) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ImGui::SetTooltip("%s", tip); }
    return tip && ImGui::IsItemClicked(0);
}
static bool HomeSection(const char* title, const char* hint) {
    ImGui::Spacing();
    ImGui::SetWindowFontScale(1.15f); ImGui::TextColored(ImVec4(0.85f, 0.90f, 1.0f, 1), "%s", title); ImGui::SetWindowFontScale(1.0f);
    if (hint) { ImGui::SameLine(); ImGui::TextDisabled("  %s", hint); }
    return true;
}

// Who owes us: clients' own services (joint = false) or residents' κοινόχρηστα shares (joint = true). Click a name to
// see the open charges, «Είσπραξη» to record money from them.
void DrawHomeOwings(const char* id, bool joint, float height) {
    enum { HC_NAME, HC_OWING, HC_N, HC_OLDEST, HC_ACT, HC_COUNT };
    static const ListColDef cols[HC_COUNT] = {
        { "Όνομα", ImGuiTableColumnFlags_WidthStretch, 0.0f, true }, { "Οφείλει", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },
        { "Χρεώσεις", ImGuiTableColumnFlags_WidthFixed, 70.0f, true }, { "Από", ImGuiTableColumnFlags_WidthFixed, 85.0f, true },
        { "", ImGuiTableColumnFlags_WidthFixed, 72.0f, false } };
    struct St { ListView g; char q[128] = ""; std::set<int> open; };
    static St st[2]; St& s = st[joint ? 1 : 0];
    ListView& g = s.g;
    if (g.order.empty()) { for (int i = 0; i < HC_COUNT; i++) g.order.push_back(i); g.sort.keys = { { HC_OWING, false } }; g.pager.pageSize = 10; }
    ImGui::PushID(id);
    
    std::string sk;
    for (auto& k : g.sort.keys) sk += std::to_string(k.first) + (k.second ? "a" : "d");
    struct Pg { std::vector<DataConn::ClientOwing> rows; int count = 0; };
    static Cached<Pg> pc[2];
    const Pg& pg = pc[joint ? 1 : 0].get(std::string(s.q) + "|" + sk + "|" + std::to_string(g.pager.offset) + "|" + std::to_string(g.pager.pageSize), [&] {
        Pg p; p.count = g_app.conn->countClientOwings(s.q, nullptr, joint);
        p.rows = g_app.conn->pageClientOwings(s.q, g.sort.keys, g.pager.offset, g.pager.pageSize, joint); return p; });
    g.pager.total = pg.count;
    static ListModel<DataConn::ClientOwing> owM[2]; ListModel<DataConn::ClientOwing>& om = owM[joint ? 1 : 0]; std::vector<DataConn::ClientOwing> owRows = pg.rows;
    g.DrawClearFilters();
    { const std::string qs = s.q; om.Override(g, g.sort.keys, qs, [=](const SortSpec& ss, int off, int lim) { return g_app.conn->pageClientOwings(qs, ss, off, lim, joint); },
        [](const DataConn::ClientOwing& r, int c) -> std::string { switch (c) { case HC_NAME: return r.name; case HC_OWING: return Eur(r.owing); case HC_N: return std::to_string(r.openCharges); case HC_OLDEST: return DateGr(r.oldest); default: return ""; } }, HC_COUNT, owRows, g.pager.total); }
    if (pg.count == 0) ImGui::TextColored(kColIn, joint ? "Κανένας ένοικος δεν οφείλει κοινόχρηστα." : "Κανένας πελάτης δεν οφείλει.");
    else {
        ImGui::BeginChild("##list", ImVec2(0, height), ImGuiChildFlags_None);
        g.Numbers({ {HC_OWING, LN_MONEY, true} });
        om.numOf = [](const DataConn::ClientOwing& r, int c) -> double { return c == HC_OWING ? r.owing : c == HC_N ? (double)r.openCharges : std::nan(""); };
        om.dbTotals = [&] { double tot = 0; g_app.conn->countClientOwings(s.q, &tot, joint);      // SUM in the database
                std::vector<double> v(HC_COUNT, std::nan("")); v[HC_OWING] = tot; return v; };
        if (g.Begin(std::string("home_owings.") + id, "##t", cols, HC_COUNT, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable)) {
            auto P = [&](int c) { return g.Pos(c); };
            for (auto& r : owRows) {
                ImGui::PushID(r.user_id); g.Row();
                bool isOpen = s.open.count(r.user_id) > 0;
                ImGui::TableSetColumnIndex(P(HC_NAME));
                std::string nm = std::string(isOpen ? "▼ " : "► ") + r.name;
                if (ImGui::Selectable(nm.c_str(), isOpen, ImGuiSelectableFlags_AllowOverlap)) { if (isOpen) s.open.erase(r.user_id); else s.open.insert(r.user_id); }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Κλικ: τι οφείλει · διπλό κλικ: καρτέλα πελάτη");
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) OpenUserProfile(r.user_id);
                ImGui::TableSetColumnIndex(P(HC_OWING)); ImGui::TextColored(kColOwed, "%s", Eur(r.owing).c_str());
                ImGui::TableSetColumnIndex(P(HC_N)); ImGui::Text("%d", r.openCharges);
                ImGui::TableSetColumnIndex(P(HC_OLDEST)); CellText(DateGr(r.oldest).c_str());
                ImGui::TableSetColumnIndex(P(HC_ACT)); if (ImGui::SmallButton("Είσπραξη")) OpenRecordPayment(r.user_id);
                if (isOpen) {
                    ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0);
                    ImGui::Indent(14);
                    static std::map<int, Cached<std::vector<Payment>>> chargeCaches;
                    for (auto& p : chargeCaches[r.user_id].get("", [&] { return g_app.conn->getOpenCharges(r.user_id); })) {
                        if ((p.joint_op_id > 0) != joint) continue;
                        ImGui::PushID(p.id);
                        ImGui::TextDisabled("%s", DateGr(p.year, p.month, p.day).c_str()); ImGui::SameLine();
                        CellText(ChargeLabel(p).c_str());
                        ImGui::SameLine(); ImGui::TextColored(kColOwed, "%s", Eur(p.balance).c_str());
                        ImGui::SameLine(); if (ImGui::SmallButton("Προβολή")) { if (joint) OpenJointView(p.joint_op_id); else OpenPaymentView(p.id); }
                        ImGui::PopID();
                    }
                    ImGui::Unindent(14);
                }
                ImGui::PopID();
            }
            g.End();
        }
        ImGui::EndChild();
        DrawPager(g.pager, "pg");
    }
    ImGui::PopID();
}

// What we owe our partners, biggest first, with «Πληρωμή» on each line.
static void DrawHomeWeOwe(float) {
    static Cached<std::vector<DataConn::PartnerJob>> pc;
    const auto& rows = pc.get("", [] { return g_app.conn->partnerJobs(0, "", "", {{6, false}}, 0, 1000000, 1, true); });
    if (rows.empty()) { ImGui::TextColored(kColIn, "Δεν χρωστάμε τίποτα σε κανέναν."); return; }
    static ListView g; static const ListColDef cols[4] = { LC("Σε ποιον"), LC("Για"), LC("Οφείλουμε"), LCA };
    auto what = [](const DataConn::PartnerJob& j) { return j.service + (j.jointLabel.empty() ? (j.client.empty() ? "" : " · " + j.client) : " · " + j.jointLabel); };
    auto text = [what](const DataConn::PartnerJob& j, int c) -> std::string { switch (c) { case 0: return j.partner.empty() ? "(χωρίς συνεργάτη)" : j.partner; case 1: return what(j); case 2: return Eur(j.balance); default: return ""; } };
    auto text_num_homewo = [what](const DataConn::PartnerJob& j, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return (double)(j.balance); default: return std::nan(""); }  return std::nan(""); };
    g.Numbers({ {2, LN_MONEY, true} });
    DrawMiniListN("homewo", g, cols, 4, rows, text, [&](const DataConn::PartnerJob& j, int c) {
        if (c == 0) { if (j.partner_id > 0) { if (LinkCell(j.partner)) OpenPartnerProfile(j.partner_id); } else ImGui::TextDisabled("(χωρίς συνεργάτη)"); }
        else if (c == 2) ImGui::TextColored(kColWeOwe, "%s", Eur(j.balance).c_str());
        else if (c == 3) { if (ImGui::SmallButton("Πληρωμή")) OpenPayOut(j); }
        else CellText(what(j).c_str()); }, [](const DataConn::PartnerJob&) {}, text_num_homewo);
}

// Home only: a slim tab on the right edge of the window. Hovering it slides a board in from the right, up to half
// the window wide, with the 10 newest notes as sticky notes; it slides away when the mouse leaves it.
static void DrawNotesDrawer() {
    static Cached<std::vector<Note>> nc;
    const auto& notes = nc.get("", [] {
        auto v = g_app.conn->getAllNotes();
        std::sort(v.begin(), v.end(), [](const Note& a, const Note& b) { return a.created_at > b.created_at; });
        if (v.size() > 10) v.resize(10);
        return v; });
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float tab = 24.0f, maxW = vp->WorkSize.x * 0.5f;
    const float right = vp->WorkPos.x + vp->WorkSize.x;
    static float w = 0.0f; static bool open = false;
    ImVec2 mp = ImGui::GetIO().MousePos;
    bool inY = mp.y >= vp->WorkPos.y && mp.y <= vp->WorkPos.y + vp->WorkSize.y;
    bool anyPopup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    if (inY && mp.x >= right - tab && mp.x <= right) open = true;
    else if (open && !anyPopup && (mp.x < right - tab - w - 12.0f || !inY)) open = false;
    float target = open ? maxW : 0.0f;
    w += (target - w) * std::min(1.0f, ImGui::GetIO().DeltaTime * 12.0f);
    if (std::fabs(w - target) < 0.5f) w = target;

    ImGui::SetNextWindowPos(ImVec2(right - tab - w, vp->WorkPos.y));
    ImGui::SetNextWindowSize(ImVec2(tab + w, vp->WorkSize.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.10f, 0.11f, 0.14f, w > 1.0f ? 0.98f : 0.0f));
    ImGui::Begin("##notesdrawer", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoScrollbar);
    if (!anyPopup) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());     // above the page, below dialogs
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // the tab: a yellow strip on the window's right edge with «ΣΗΜΕΙΩΣΕΙΣ» written downwards
    ImVec2 t0(right - tab, vp->WorkPos.y + vp->WorkSize.y * 0.30f), t1(right, vp->WorkPos.y + vp->WorkSize.y * 0.70f);
    dl->AddRectFilled(t0, t1, open ? IM_COL32(240, 200, 80, 255) : IM_COL32(200, 165, 60, 220), 6.0f, ImDrawFlags_RoundCornersLeft);
    {
        const char* word = "ΣΗΜΕΙΩΣΕΙΣ"; float yy = t0.y + 14.0f;
        for (const char* c = word; *c; ) {
            int len = ((unsigned char)*c >= 0xC0) ? 2 : 1;
            std::string ch(c, len); ImVec2 sz = ImGui::CalcTextSize(ch.c_str());
            dl->AddText(ImVec2(t0.x + (tab - sz.x) * 0.5f, yy), IM_COL32(40, 30, 10, 255), ch.c_str());
            yy += sz.y; c += len;
        }
    }
    if (w > 60.0f) {
        ImGui::SetCursorPos(ImVec2(16, 14));
        ImGui::BeginChild("##board", ImVec2(w - 24.0f, vp->WorkSize.y - 28.0f), ImGuiChildFlags_None);
        ImGui::SetWindowFontScale(1.25f); ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.45f, 1), "Σημειώσεις"); ImGui::SetWindowFontScale(1.0f);
        ImGui::SameLine(); ImGui::TextDisabled("  οι 10 πιο πρόσφατες");
        if (ImGui::Button("+ Νέα σημείωση")) OpenAddNote();
        ImGui::SameLine(); if (ImGui::Button("Όλες οι σημειώσεις ►")) { GoToPage(PAGE_NOTES); open = false; }
        ImGui::Spacing();
        if (notes.empty()) ImGui::TextDisabled("Καμία σημείωση. Γράψτε ό,τι θέλετε να θυμάστε.");
        const float cardW = 230.0f, cardH = 170.0f, gap = 14.0f;
        int perRow = std::max(1, (int)((ImGui::GetContentRegionAvail().x + gap) / (cardW + gap)));
        static const ImVec4 paper[] = { {0.98f, 0.90f, 0.55f, 1}, {0.70f, 0.90f, 0.98f, 1}, {0.98f, 0.75f, 0.78f, 1}, {0.75f, 0.95f, 0.72f, 1} };
        for (int i = 0; i < (int)notes.size(); i++) {
            const Note& n = notes[i];
            if (i % perRow) ImGui::SameLine(0, gap);
            ImGui::PushID(n.id);
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            float tilt = (i % 3 - 1) * 2.0f;          // a little untidy, like a real board
            ImU32 bg = ImGui::GetColorU32(paper[i % 4]);
            dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(ImVec2(p0.x + 4, p0.y + 6 + tilt), ImVec2(p0.x + cardW + 4, p0.y + cardH + 6 + tilt), IM_COL32(0, 0, 0, 90), 4.0f);
            dl->AddRectFilled(ImVec2(p0.x, p0.y + tilt), ImVec2(p0.x + cardW, p0.y + cardH + tilt), bg, 4.0f);
            dl->AddCircleFilled(ImVec2(p0.x + cardW * 0.5f, p0.y + 8 + tilt), 6.0f, IM_COL32(200, 50, 50, 255));      // the pin
            bool clicked = ImGui::InvisibleButton("##card", ImVec2(cardW, cardH));
            if (ImGui::IsItemHovered()) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ImGui::SetTooltip("Κλικ για επεξεργασία"); }
            if (clicked) OpenEditNote(n);
            ImVec4 ink(0.15f, 0.12f, 0.08f, 1);
            std::string title = n.title.empty() ? std::string("(χωρίς τίτλο)") : n.title;
            dl->PushClipRect(ImVec2(p0.x + 8, p0.y + tilt), ImVec2(p0.x + cardW - 8, p0.y + cardH + tilt - 6), true);
            dl->AddText(nullptr, ImGui::GetFontSize() * 1.1f, ImVec2(p0.x + 10, p0.y + 20 + tilt), ImGui::GetColorU32(ink), title.c_str(), nullptr, cardW - 20);
            std::string body = n.content.substr(0, std::min<size_t>(n.content.size(), 220));
            dl->AddText(nullptr, ImGui::GetFontSize() * 0.92f, ImVec2(p0.x + 10, p0.y + 46 + tilt), IM_COL32(60, 50, 35, 255), body.c_str(), nullptr, cardW - 20);
            if (!n.created_at.empty())
                dl->AddText(ImVec2(p0.x + 10, p0.y + cardH - 22 + tilt), IM_COL32(110, 95, 70, 255), DateGr(n.created_at.substr(0, 10)).c_str());
            dl->PopClipRect();
            ImGui::PopID();
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}
static void DrawHomeResidentOwings() {
    static Cached<std::vector<DataConn::ResidentOwing>> cache;
    const auto& rows = cache.get("", [] { return g_app.conn->residentOwingsByMonth(); });
    long long total = 0; std::set<int> who; for (auto& r : rows) { total += ToCents(r.owed); who.insert(r.user_id); }
    HomeSection("Οφειλές ενοίκων", rows.empty() ? "κανείς δεν χρωστάει" : (std::to_string(who.size()) + " ένοικοι · " + Eur(FromCents(total))).c_str());
    if (rows.empty()) return;
    ImGui::TextDisabled("Χρήματα των πολυκατοικιών, όχι δικά μας. Οι παλαιότερες πρώτες.");
    {
        static ListView g; static const ListColDef cols[7] = { LC("Μήνας"), LC("Πολυκατοικία"), LC("Διαμ."), LC("Ένοικος"), LC("Οφειλή"), LC("Προς"), LCA };
        auto text = [](const DataConn::ResidentOwing& r, int c) -> std::string { switch (c) { case 0: return ShowDate(r.ym); case 1: return r.building; case 2: return r.apartment; case 3: return r.name; case 4: return Eur(r.owed); default: return r.to == "cost" ? "Ενεργό κόστος μήνα" : r.to == "deposit" ? "Αποθεματικό" : "Παλιό αποθεματικό"; } };
        auto text_num_homeresow = [&](const DataConn::ResidentOwing& r, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return std::nan(""); case 3: return std::nan(""); case 4: return (double)(r.owed); default: return std::nan(""); }  return std::nan(""); };
        g.Numbers({ {4, LN_MONEY, true} });
        DrawMiniListN("homeresow", g, cols, 7, rows, text, [&](const DataConn::ResidentOwing& r, int c) {
            if (c == 6) { if (ImGui::SmallButton("Είσπραξη")) OpenRecordPayment(r.user_id); if (ImGui::IsItemHovered()) ImGui::SetTooltip((kReceipts ? "Πληρωμή του ενοίκου (όλο ή μέρος), με απόδειξη στο όνομά του" : "Πληρωμή του ενοίκου (όλο ή μέρος)")); }
            else if (c == 1) { if (LinkCell(r.building)) { OpenManagedBuilding(r.building_id); } } else if (c == 3) { if (LinkCell(r.name)) OpenResident(r.user_id); }
            else if (c == 4) ImGui::TextColored(kColOwed, "%s", Eur(r.owed).c_str()); else CellText(text(r, c).c_str()); }, [](const DataConn::ResidentOwing&) {}, text_num_homeresow);
    }
}

static void DrawHomeScoringPreview() {
    static int mainTab = 0;   // 0 = Πελάτες, 1 = Πολυκατοικίες
    static int subTab  = 0;   // 0 = Χρωστάνε τώρα, 1 = Καθυστερήσεις (30+ ημέρες)

    static const char*  kLevelName[]  = { "Εντάξει", "Χρωστάει", "Χρωστάει", "Πρόβλημα" };
    static const ImVec4 kLevelColor[] = {
        ImVec4(0.35f, 0.80f, 0.45f, 1.0f),
        ImVec4(0.45f, 0.70f, 1.00f, 1.0f),
        ImVec4(0.98f, 0.78f, 0.25f, 1.0f),
        ImVec4(0.95f, 0.35f, 0.35f, 1.0f),
    };
    struct Verdict { int lv; std::string why; };
    auto verdict = [](bool loss, const char* lossWhy, double pay, double late) -> Verdict {
        if (loss)                 return { 3, std::string(lossWhy) };
        if (pay >= 0 && pay < 40) return { 3, std::string("Πληρώνει στην ώρα του σπάνια") };
        if (late > 0.005)         return { 2, std::string() };
        return { 0, std::string("Εντάξει") };
    };

    struct Row {
        int  id = -1, building_id = -1;
        int kind = 0;                // 0 a client's services, 1 a client's contracts, 2 a building's resident
        std::string name;
        double owes = 0, late = 0;
        int  level = 0;
        std::string why;
    };
    static Cached<std::vector<Row>> cache;
    const auto& allRows = cache.get("", [&] {
        std::vector<Row> out;
        auto qs = g_app.conn->clientQuality(0, "", "");

        std::map<int, DataConn::ContractOwing> ct;
        for (auto& o : g_app.conn->contractOwings()) ct[o.user_id] = o;
        for (auto& q : qs) {                                  // a building we bill counts here too, as a client
            if (q.chargesClient == 0) continue;
            const auto cit = ct.find(q.user_id);
            Row r; r.kind = 0; r.id = q.user_id; r.name = q.name;
            r.owes = cit == ct.end() ? q.openClient : MoneySub(q.openClient, cit->second.owed);
            r.late = cit == ct.end() ? q.overdueClient : MoneySub(q.overdueClient, cit->second.late);
            double pay = DataConn::QualityRow::OnTime(q.onTimeClient, q.dueClient);
            bool loss = MoneySub(q.income, q.cost) < -0.005;
            auto v = verdict(loss, "Ζημιά ακόμα κι όταν εισπραχθούν όλα", pay, r.owes);
            r.level = v.lv; r.why = v.why;
            out.push_back(r);
        }
        for (auto& [uid, o] : ct) {
            Row r; r.kind = 1; r.id = uid; r.name = o.name; r.owes = o.owed; r.late = o.late;
            auto v = verdict(false, "", -1, o.owed); r.level = v.lv; r.why = v.why;
            out.push_back(r);
        }
        for (auto& rq : g_app.conn->residentQuality("", "")) {
            Row r; r.kind = 2; r.id = rq.user_id; r.building_id = rq.building_id; r.name = rq.name + " · " + rq.building + (rq.apartment.empty() ? "" : " " + rq.apartment);
            r.owes = FromCents(ToCents(rq.fundOpen) + ToCents(rq.feeOpen)); r.late = FromCents(ToCents(rq.fundOverdue) + ToCents(rq.feeOverdue));
            auto v = verdict(false, "", DataConn::QualityRow::OnTime(rq.onTime, rq.due), r.owes); r.level = v.lv; r.why = v.why;
            out.push_back(r);
        }
        return out;
    });

    ImGui::BeginChild("scoring_preview", ImVec2(0, 480), ImGuiChildFlags_Border);
    ImGui::TextColored(ImVec4(0.85f, 0.90f, 1.0f, 1), "Γρήγορη Εικόνα Οφειλών");
    ImGui::Separator();

    static Cached<std::vector<DataConn::ManageScore>> lowC;
    static const std::vector<DataConn::ManageScore>* lowP = nullptr;
    if (ImGui::BeginTabBar("preview_main")) {
        if (ImGui::BeginTabItem("Πελάτες με υπηρεσίες")) { mainTab = 0; ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Πελάτες με συμβάσεις")) { mainTab = 1; ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Ένοικοι πολυκατοικιών")) { mainTab = 2; ImGui::EndTabItem(); }
        if (kWeOwePartners && ImGui::BeginTabItem("Οφειλές μας")) { mainTab = 3; ImGui::EndTabItem(); }
        if (!kWeOwePartners && mainTab == 3) mainTab = 0;
        {   const auto& low = lowC.get("", [] { std::vector<DataConn::ManageScore> v; for (auto& m : g_app.conn->manageScores("", "")) if (ToCents(m.deposit) < 0 || (ToCents(m.depositMin) > 0 && ToCents(m.deposit) < ToCents(m.depositMin))) v.push_back(m); return v; });
            lowP = &low;
            const std::string lbl = "Χαμηλά αποθεματικά (" + std::to_string(low.size()) + ")###lowdep";
            ImGui::PushStyleColor(ImGuiCol_Text, low.empty() ? ImGui::GetStyleColorVec4(ImGuiCol_Text) : kColOut);
            const bool on = ImGui::BeginTabItem(lbl.c_str());
            ImGui::PopStyleColor();
            if (on) { mainTab = 4; ImGui::EndTabItem(); }
        }
        {   // the store: every product with its stock, the ones below their warning limit first (and counted on the tab)
            static Cached<int> lowN;
            const int nLow = lowN.get("", [] { return g_app.conn->countStoreItems("", true); });
            const std::string lbl = "Αποθήκη" + (nLow > 0 ? " (" + std::to_string(nLow) + " χαμηλά)" : std::string()) + "###homestore";
            ImGui::PushStyleColor(ImGuiCol_Text, nLow > 0 ? kColOwed : ImGui::GetStyleColorVec4(ImGuiCol_Text));
            const bool on = ImGui::BeginTabItem(lbl.c_str());
            ImGui::PopStyleColor();
            if (on) { mainTab = 5; ImGui::EndTabItem(); }
        }
        ImGui::EndTabBar();
    }
    // every tab is submitted before any content (a tab whose content ended the bar early hid the tabs after it)
    if (mainTab == 4 && lowP) {
        const auto& low = *lowP;
                if (low.empty()) ImGui::TextColored(kColIn, "Όλα τα αποθεματικά είναι πάνω από το όριό τους.");
                else {
                    static ListView g; static const ListColDef cols[4] = { LC("Πολυκατοικία"), LC("Αποθεματικό"), LC("Όριο"), LC("Λείπουν") };
                    auto text = [](const DataConn::ManageScore& m, int c) -> std::string { switch (c) { case 0: return m.address; case 1: return Eur(m.deposit); case 2: return Eur(m.depositMin); default: return Eur(MoneySub(m.depositMin, m.deposit)); } };
                    auto text_num_lowdeps = [&](const DataConn::ManageScore& m, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return (double)(m.deposit); case 2: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
                    g.Numbers({ {1, LN_MONEY, true} });
                    DrawMiniListN("lowdeps", g, cols, 4, low, text, [&](const DataConn::ManageScore& m, int c) {
                        if (c == 0) { if (LinkCell(m.address)) { OpenManagedBuilding(m.building_id); } } else if (c == 2) CellText(text(m, c).c_str()); else ImGui::TextColored(kColOut, "%s", text(m, c).c_str()); }, [](const DataConn::ManageScore&) {}, text_num_lowdeps);
                }
        ImGui::EndChild(); return;
    }
    if (mainTab == 5) {
                const bool lowOnly = true;              // the home page shows only what is below its limit
                if (ImGui::SmallButton("Αποθήκη ►")) GoToPage(PAGE_STORAGE);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Όλη η αποθήκη: προϊόντα, αγορές, κινήσεις");
                ImGui::SameLine(); ImGui::TextDisabled("· το όριο ειδοποίησης μπαίνει στην «Επεξεργασία» κάθε προϊόντος");
                static ListView g; static Pager& pg = g.pager;
                if (g.order.empty()) { for (int i = 0; i < 5; i++) g.order.push_back(i); pg.pageSize = 10; }
                struct Pg { std::vector<DataConn::StoreItem> rows; int count = 0; };
                static Cached<Pg> pc;
                const Pg& page = pc.get(std::to_string(lowOnly) + "|" + std::to_string(pg.offset) + "|" + std::to_string(pg.pageSize), [&] {
                    Pg r; r.count = g_app.conn->countStoreItems("", lowOnly); r.rows = g_app.conn->pageStoreItems("", 0, 1000000, lowOnly); return r; });
                pg.total = page.count;
                if (page.count == 0) ImGui::TextColored(kColIn, "Κανένα προϊόν κάτω από το όριό του.");
                else {
                    ImGui::BeginChild("##storelist", ImVec2(0, std::max(120.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f)));
                    static ListView hg;
                    static const ListColDef cols[] = { LC("Προϊόν"), LC("Απόθεμα"), LC("Όριο"), LC("Προμηθευτής"), LCA };
                    auto text = [](const DataConn::StoreItem& it, int c) -> std::string { switch (c) { case 0: return it.name; case 1: return QtyStr(it.stock);
                        case 2: return it.min_stock > 0 ? QtyStr(it.min_stock) : std::string(); case 3: return it.partners; default: return ""; } };
                    auto text_num_home_store = [&](const DataConn::StoreItem& it, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return (double)(it.stock);
                        case 2: return std::nan(""); case 3: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
                    hg.Numbers({ {1, LN_QTY, false} });
                    DrawMiniListN("home_store", hg, cols, 5, page.rows, text,
                        [&](const DataConn::StoreItem& it, int c) {
                            if (c == 0) { CellText(it.name.c_str()); UI_NOTE(it.name.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax()); }
                            else if (c == 1) { if (it.stock < 0) ImGui::TextColored(kColOut, "%s", QtyStr(it.stock).c_str());
                                               else if (it.low()) ImGui::TextColored(kColOwed, "%s  χαμηλό", QtyStr(it.stock).c_str()); else CellText(QtyStr(it.stock).c_str()); }
                            else if (c == 4) { if (ImGui::SmallButton("Αγορά")) OpenStoreBuy(it.id);
                                               if (ImGui::IsItemHovered()) ImGui::SetTooltip("Αγορά: πόσα τεμάχια μπαίνουν στην αποθήκη"); }
                            else { const std::string t = text(it, c); if (t.empty()) ImGui::TextDisabled("—"); else CellText(t.c_str()); } },
                        [](const DataConn::StoreItem& it) { OpenStoreCard(it.id); }, text_num_home_store);
                    ImGui::EndChild();
                }
                DrawStorePurchase();
        ImGui::EndChild(); return;
    }
    // Counts on the labels: the only honest way for the user to see the filter working,
    // because "owes now" and "late" are usually the same people at different depths.
    if (mainTab == 3) {                                                             // what we owe partners, one line per cost
        if (ImGui::SmallButton("Πληρωμές συνεργατών ►")) JumpToLedger(2);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Η λίστα με όσα χρωστάμε, για πληρωμή");
        ImGui::SameLine(); if (ImGui::SmallButton("Συνεργάτες ►")) GoToPage(PAGE_PARTNERS);
        DrawHomeWeOwe(std::max(180.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2.0f));
        ImGui::EndChild(); return;
    }
    if (mainTab == 2) { DrawHomeResidentOwings(); ImGui::EndChild(); return; }      // residents: who owes, from which month, towards what
    std::vector<const Row*> shown;
    for (auto& r : allRows) {
        if (r.kind != mainTab) continue;
        if (subTab == 0 ? r.owes > 0.005 : r.late > 0.005) shown.push_back(&r);
    }

    if (shown.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled(subTab == 0
            ? (mainTab == 2 ? "Κανένας ένοικος δεν χρωστάει." : "Κανένας πελάτης δεν χρωστάει.")
            : (mainTab == 2 ? "Καμία καθυστέρηση σε ενοίκους." : "Καμία καθυστέρηση σε πελάτες."));
        ImGui::EndChild();
        return;
    }

    // One ListView per (mainTab, subTab) pair, so each of the four views keeps its own
    // sort AND gets the right default sort:
    //   "owes now"  → sorted by "Χρωστάει τώρα" (col 1), biggest total owed first
    //   "late"      → sorted by "Καθυστερεί"    (col 2), biggest overdue amount first
    static ListView grids[3][2];
    ListView& g = grids[mainTab][subTab];
    static const ListColDef cols[5] = {
        { "Όνομα",         ImGuiTableColumnFlags_WidthStretch, 3.0f,   true },
        { "Χρωστάει",      ImGuiTableColumnFlags_WidthFixed,   120.0f, true },
        { "",              ImGuiTableColumnFlags_WidthFixed,   110.0f, false },
        { "Κατάσταση",     ImGuiTableColumnFlags_WidthStretch, 2.5f,   true },
        { "Ενέργειες",     ImGuiTableColumnFlags_WidthFixed,   190.0f, false },
    };
    if (g.order.empty()) {
        for (int i = 0; i < 5; i++) g.order.push_back(i);
        g.sort.keys = {{ subTab == 0 ? 1 : 2, false }};
        g.pager.pageSize = 10;
    }

    std::stable_sort(shown.begin(), shown.end(), [&](const Row* a, const Row* b) {
        for (auto& [col, asc] : g.sort.keys) {
            int c = 0;
            switch (col) {
                case 0: c = CmpText(a->name, b->name); break;
                case 1: c = Cmp3(ToCents(a->owes), ToCents(b->owes)); break;
                case 2: c = Cmp3(ToCents(a->late), ToCents(b->late)); break;
                case 3: c = Cmp3(a->level, b->level); break;
                default: break;
            }
            if (c != 0) return asc ? c < 0 : c > 0;
        }
        return false;
    });

    auto pvText = [](const Row& r, int c) -> std::string { return c == 0 ? r.name : c == 1 ? Eur(r.owes) : c == 3 ? std::string(kLevelName[r.level]) + " " + r.why : std::string(); };
    g.DrawClearFilters();
    shown.erase(std::remove_if(shown.begin(), shown.end(), [&](const Row* r) { return !ListRowMatches(*r, g, pvText, 5); }), shown.end());
    static std::vector<Row> pvAll; pvAll.clear();            // this tab's rows (the column filters' values come from them)
    for (auto& r : allRows) if (r.kind == mainTab && (subTab == 0 ? r.owes > 0.005 : r.late > 0.005)) pvAll.push_back(r);
    g.BindShown(shown, pvAll, pvText, 5, [](const Row& r, int c) -> double { return c == 1 ? r.owes : std::nan(""); });
    // which of a client's open bills belong to this tab: his services (not contract installments, not κοινόχρηστα), his contract's, a resident's
    const int kindNow = mainTab;
    auto ofTab = [kindNow](const Payment& c) {
        if (c.direction != "in" || c.status == "future") return false;
        return kindNow == 0 ? (c.contract_id <= 0 && c.joint_op_id <= 0) : kindNow == 1 ? c.contract_id > 0 : true; };
    static std::set<std::pair<int, int>> expanded;          // (tab, client) whose open bills are shown under the name
    g.pager.total = (int)shown.size();
    if (g.pager.offset >= g.pager.total) g.pager.Reset();

    float pagerH = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y * 3.0f;
    float tableH = std::max(100.0f, ImGui::GetContentRegionAvail().y - pagerH);
    g.Numbers({ {1, LN_MONEY, true} });
    if (g.Begin("home_scoring", mainTab == 0 ? "cprevtbl" : mainTab == 1 ? "kprevtbl" : "bprevtbl", cols, 5, ImGuiTableFlags_Hideable | ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable, ImVec2(0, tableH))) {
        
        
        ImGui::TableSetColumnEnabled(g.Pos(2), false);      // owing and being late are the same thing here
        
        auto P = [&](int c) { return g.Pos(c); };
        const int end = std::min(g.pager.total, g.pager.offset + g.pager.pageSize);
        for (int i = g.pager.offset; i < end; i++) {
            const Row* r = shown[i];
            ImGui::PushID(r->kind == 2 ? -r->id * 1000 - r->building_id : r->id);
            g.Row();
            ImGui::TableSetColumnIndex(P(0));
            if (LinkCell(r->name)) {
                if (r->kind == 2) OpenResident(r->id); else OpenUserProfile(r->id);
            }
            ImGui::TableSetColumnIndex(P(1));
            ImGui::TextColored(r->owes > 0.005 ? kColOwed : kColMuted, "%s", Eur(r->owes).c_str());
            ImGui::TableSetColumnIndex(P(2));
            ImGui::TextColored(r->late > 0.005 ? kLevelColor[2] : kColMuted, "%s", Eur(r->late).c_str());
            ImGui::TableSetColumnIndex(P(3));
            ImGui::TextColored(kLevelColor[r->level], "%s", kLevelName[r->level]);
            ImGui::SameLine(0, 6);
            ImGui::TextDisabled("%s", r->why.c_str());
            ImGui::TableSetColumnIndex(P(4));
            const std::pair<int, int> ek = { mainTab, r->id };
            const bool isOpen = expanded.count(ek) > 0;
            if (ImGui::SmallButton("Είσπραξη")) OpenRecordPaymentWhere(r->id, ofTab, false);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(mainTab == 0 ? (kReceipts ? "Πληρωμή των υπηρεσιών του (όλο ή μέρος), με απόδειξη" : "Πληρωμή των υπηρεσιών του (όλο ή μέρος)") : mainTab == 1 ? (kReceipts ? "Πληρωμή των δόσεων της σύμβασης που οφείλονται, με απόδειξη" : "Πληρωμή των δόσεων της σύμβασης που οφείλονται") : (kReceipts ? "Πληρωμή του ενοίκου, με απόδειξη" : "Πληρωμή του ενοίκου"));
            ImGui::SameLine();
            if (ImGui::SmallButton(isOpen ? "▲ Χρεώσεις" : "▼ Χρεώσεις")) { if (isOpen) expanded.erase(ek); else expanded.insert(ek); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Οι ανοιχτές χρεώσεις του, μία-μία, με «Είσπραξη» σε κάθε μία");
            if (isOpen) {                                         // his open bills of this tab, each with its own Είσπραξη
                static std::map<int, Cached<std::vector<Payment>>> oc;
                const auto& bills = oc[r->id].get("", [&] { return g_app.conn->getOpenCharges(r->id); });
                // one row per open bill, in the list's own columns: what (date + service), how much is owed, from how much, the buttons
                int shownBills = 0;
                for (auto& c : bills) {
                    if (!ofTab(c)) continue;
                    shownBills++; ImGui::PushID(c.id);
                    ImGui::TableNextRow(); ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(34, 40, 56, 255));
                    if (ImGui::TableSetColumnIndex(P(0))) { ImGui::Indent(18); ImGui::TextDisabled("%s", DateGr(c.year, c.month, c.day).c_str()); ImGui::SameLine();
                        CellText(ChargeLabel(c).c_str()); ImGui::Unindent(18); }
                    if (ImGui::TableSetColumnIndex(P(1))) ImGui::TextColored(kColOwed, "%s", Eur(c.balance).c_str());
                    if (ImGui::TableSetColumnIndex(P(3))) { if (ToCents(c.amount_paid) > 0) ImGui::TextDisabled("μέρος: πληρώθηκαν %s από %s", Eur(c.amount_paid).c_str(), Eur(c.amount_due).c_str());
                                                            else ImGui::TextDisabled("ανοιχτή χρέωση"); }
                    if (ImGui::TableSetColumnIndex(P(4))) { if (ImGui::SmallButton("Είσπραξη")) OpenRecordPaymentFor(c);
                        ImGui::SameLine(); if (ImGui::SmallButton("Προβολή")) { if (c.joint_op_id > 0) OpenJointView(c.joint_op_id); else OpenPaymentView(c.id); } }
                    ImGui::PopID();
                }
                if (shownBills == 0) { ImGui::TableNextRow(); if (ImGui::TableSetColumnIndex(P(0))) { ImGui::Indent(18); ImGui::TextDisabled("Καμία ανοιχτή χρέωση εδώ."); ImGui::Unindent(18); } }
            }
            ImGui::PopID();
        }
        g.End();
    }
    DrawPager(g.pager, mainTab == 0 ? "cprevpg" : "bprevpg");
    ImGui::EndChild();
}


void DrawHomeScreen() {
    std::string today = CurrentDateString();
    int y = 0, m = 0, d = 0; std::sscanf(today.c_str(), "%d-%d-%d", &y, &m, &d);
    {
        std::time_t t = std::time(nullptr); std::tm tmv{}; localtime_s(&tmv, &t);
        const char* hello = tmv.tm_hour < 12 ? "Καλημέρα" : (tmv.tm_hour < 18 ? "Καλό απόγευμα" : "Καλησπέρα");
        ImGui::SetWindowFontScale(1.4f); ImGui::TextColored(ImVec4(0.92f, 0.95f, 1.0f, 1.0f), "%s", hello); ImGui::SetWindowFontScale(1.0f);
        ImGui::SameLine(); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("  %s", DateGr(today).c_str());
    }
    
    // (no quick buttons here: charging has its own page, «Χρέωση»; collecting and paying are in the owings below)

    // ---- the period: quick choices + any custom dates
    static std::string from, to;
    static bool inited = false;
    (void)inited;      // empty dates: the selector starts on «Αυτός ο μήνας» and fills them
    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
    DrawDateRange("home", from, to);
    std::string periodTitle = from.empty() && to.empty() ? std::string("όλες οι ημερομηνίες")
                            : (from.empty() ? std::string("…") : DateGr(from)) + " – " + (to.empty() ? std::string("…") : DateGr(to));
    // explicit safety net: any date-range change forces the two period caches to re-query, even if the key
    // logic ever changes (nothing depends on this — the keys already include the dates — but this makes the
    // "date change ⇒ new numbers" guarantee obvious to anyone reading the code later)
    static std::string lastHFrom, lastHTo;
    if (lastHFrom != from || lastHTo != to) { lastHFrom = from; lastHTo = to; }

    struct HomeData { DataConn::CashNow cash; DataConn::HomeFigures cl, bd; };
    static Cached<HomeData> cache;
    const HomeData& hd = cache.get(from + "|" + to, [&] {
        HomeData r;
        DataConn::MoneyQuery mq; mq.fromDate = from; mq.toDate = to; mq.oursOnly = true;
        double in = 0, out = 0;
        g_app.conn->countMoney(mq, &in, &out);
        r.cash.moneyIn = in; r.cash.moneyOut = out;
        r.cl = g_app.conn->homeFigures(0, from, to);
        r.bd = g_app.conn->homeFigures(1, from, to);
        return r;
    });

    // ---- our money, all together: what came in, what went out, what is owed to us, what we owe
    // (our services + our management fees; the buildings' funds are not our money and are not here)
    // Our money (our services + our management fees; the buildings' funds are not ours and are shown apart).
    //  · Πληρωθήκαμε / Πληρώσαμε: money that moved for the charges of the chosen period.
    //  · Debts and the profit table: everything up to today (a debt is not a period thing). A bill is owed once its
    //    date has come; bills dated later are "scheduled" and shown apart.
    //      owed to us = charged − collected       we owe = cost − paid
    //      profit now = collected − paid · + owed to us · − we owe · both = charged − cost  (= now + owed − we owe)
    // OWINGS ARE ALWAYS "NOW", NEVER PERIOD-FILTERED.
    // A bill charged 6 months ago that is still unpaid is still owed today; the period
    // filter must not hide it. Only money that actually moved (paid in / paid out)
    // belongs to the period — that is the "profit/cost of the period" side, already
    // covered by the first two tiles. Open debts survive every period.
    struct Owings { double owedToUs = 0, weOwe = 0; };
    static Cached<Owings> owingsCache;
    const Owings& ow = owingsCache.get("", [&] {
        Owings o;
        DataConn::PaymentFilter f;
        f.status = 1;         // resolved charges only (exclude scheduled / future)
        f.owed = 2;           // still owed (balance > 0.005)
        f.requireUser = true; // exclude joint-cost lines (user_id=NULL); only client and building-as-client costs
        f.oursOnly = true;    // what residents owe their building's fund is not owed to us
        auto t = g_app.conn->paymentTotals(f);
        o.owedToUs = t.owedIn;
        o.weOwe = t.owedOut;
        return o;
    });
    
    static Cached<DataConn::IncomeSplit> splitC;
    const DataConn::IncomeSplit& sp = splitC.get(from + "|" + to, [&] { return g_app.conn->incomeSplit(from, to); });
    // our business: services (the management fee is one of them) and contracts, with their costs
    const double gotPaidP = hd.cash.moneyIn;
    const double gotServices = MoneySub(gotPaidP, sp.contracts);
    const double paidOutP = hd.cash.moneyOut;
    const double owedToUs = ow.owedToUs;
    const double servicesOwed = MoneySub(owedToUs, sp.contractsOwed);
    const double weOwe = ow.weOwe;
    // the settlements of the period (by settle date): computed first, the «what stays with us» line uses their ΦΠΑ
    static Cached<DataConn::SettleTotals> settleC;
    const DataConn::SettleTotals& stt = settleC.get(from + "|" + to, [&] { return g_app.conn->settleTotals(from, to); });

    HomeSection("Η επιχείρησή μας: υπηρεσίες και συμβάσεις", periodTitle.c_str());
    {   // «(i) Τι σημαίνουν τα νούμερα»: top right, the whole route of the money in plain Greek
        const char* lbl = "(i) Τι σημαίνουν τα νούμερα";
        const float w = ImGui::CalcTextSize(lbl).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SameLine(); ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - w));
        if (ImGui::SmallButton(lbl)) ImGui::OpenPopup("Τα νούμερα της αρχικής");
        ImGui::SetNextWindowSize(ImVec2(std::min(800.0f, ImGui::GetMainViewport()->WorkSize.x - 60.0f), std::min(700.0f, ImGui::GetMainViewport()->WorkSize.y - 60.0f)), ImGuiCond_Appearing);
        bool infoOpen = true;
        if (BeginModalFit("Τα νούμερα της αρχικής", &infoOpen)) {
            auto H = [](const char* t) { ImGui::Spacing(); ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "%s", t); };
            auto P = [](const char* t) { ImGui::TextWrapped("%s", t); };
            H("Οι τέσσερις βασικές κάρτες");
            P("• Πληρωθήκαμε (περίοδος): όσα χρήματα μπήκαν μέσα στην περίοδο από πελάτες, για υπηρεσίες, αμοιβές διαχείρισης και συμβάσεις. "
              "Είναι το ποσό όπως το πλήρωσε ο πελάτης, με τον ΦΠΑ μέσα.\n"
              "• Πληρώσαμε (περίοδος): όσα χρήματα δώσαμε σε συνεργάτες μέσα στην περίοδο.\n"
              "• Μας χρωστάνε: όλες οι χρεώσεις που δεν έχουν εξοφληθεί, οποιασδήποτε ημερομηνίας. Κλικ: η λίστα.\n"
              "• Χρωστάμε: όλα τα κόστη προς συνεργάτες που δεν έχουμε πληρώσει, οποιασδήποτε ημερομηνίας. Κλικ: η λίστα.");
            P("Τα αποθεματικά των πολυκατοικιών δεν είναι δικά μας χρήματα, γι' αυτό δεν μετράνε εδώ.");
            H("«Μένουν σε εμάς»");
            P("Πληρωθήκαμε − Πληρώσαμε − ΦΠΑ των εκκαθαρίσεων της περιόδου. Δηλαδή ό,τι μένει πραγματικά σε εμάς από τα χρήματα που κινήθηκαν, "
              "αφού βγει ο ΦΠΑ που ανήκει στο κράτος. Είναι πριν τον φόρο εισοδήματος, που υπολογίζεται μία φορά τον χρόνο.");
            H("Δουλειές με συνεργάτη «χωρίς κόστος τώρα»: η διαδρομή των χρημάτων");
            P("1. Χρέωση: χρεώνουμε τον πελάτη π.χ. 100 €. Δεν χρωστάμε τίποτα στον συνεργάτη ακόμα. Όλα τα 100 € φαίνονται δικά μας "
              "(κάρτα «Πριν την εκκαθάριση»).\n"
              "2. Πληρωμή πελάτη: τα 100 € μπαίνουν στο «Πληρωθήκαμε». Μόνο μια εξοφλημένη δουλειά μπορεί να εκκαθαριστεί.\n"
              "3. Εκκαθάριση (καρτέλα συνεργάτη → «Εκκαθάριση δουλειών»): τα 100 € μοιράζονται:\n"
              "     ΦΠΑ μέσα στην τιμή: 100 − 100/1,24 = 19,35 €\n"
              "     Καθαρό: 80,65 €. Από αυτό αφαιρούνται οι κρατήσεις «πριν τη μοιρασιά» (υλικά κ.λπ.)\n"
              "     Μοιρασιά, π.χ. 60%: 48,39 € του συνεργάτη, 32,26 € δικά μας\n"
              "     Από το δικό μας μέρος αφαιρούνται οι κρατήσεις «μετά τη μοιρασιά» (π.χ. δικός μας εργάτης)\n"
              "     Ο συνεργάτης μάς κόβει Τιμολόγιο 48,39 + 24% ΦΠΑ 11,61 = 60,00 €\n"
              "4. Μετά την εκκαθάριση:\n"
              "     60,00 € φεύγουν από εμάς προς τον συνεργάτη: μπαίνουν στο «Χρωστάμε» και, όταν τον πληρώσουμε, στο «Πληρώσαμε».\n"
              "     7,74 € είναι ΦΠΑ προς το κράτος (19,35 που εισπράξαμε − 11,61 που συμψηφίζουμε από το Τιμολόγιό του).\n"
              "     32,26 € μένουν σε εμάς (καθαρό κέρδος προ φόρου).\n"
              "     Έλεγχος: 60,00 + 7,74 + 32,26 = 100,00 €.");
            H("Οι κάρτες «Εκκαθαρίσεις με συνεργάτες»");
            P("• Πριν την εκκαθάριση: δουλειές που περιμένουν. Μέχρι να εκκαθαριστούν, όλο το ποσό είναι προσωρινά δικό μας.\n"
              "• Στον συνεργάτη: όσα του αναλογούν από τις εκκαθαρίσεις της περιόδου (μερίδιο + ΦΠΑ του Τιμολογίου του).\n"
              "• ΦΠΑ: όσα ανήκουν στο κράτος από τις εκκαθαρίσεις της περιόδου. Δεν είναι χαμένα χρήματα, απλώς δεν ήταν ποτέ δικά μας.\n"
              "• Καθαρό κέρδος (προ φόρου): όσα μένουν σε εμάς μετά από όλα.\n"
              "Η γραμμή από κάτω δείχνει πού πήγε κάθε ευρώ: χρεώσαμε = ΦΠΑ + συνεργάτης + κρατήσεις + δικά μας.");
            H("Οι κρατήσεις");
            P("Υλικά, εργάτες, άλλα έξοδα μιας δουλειάς. Δηλώνονται στη χρέωση ή στην «Εκκαθάριση δουλειών». "
              "«Πριν τη μοιρασιά»: τις μοιραζόμαστε με τον συνεργάτη. «Μετά τη μοιρασιά»: τις σηκώνουμε μόνοι μας. "
              "«Πριν τον ΦΠΑ»: μόνο αν το εγκρίνει ο λογιστής.");
            ImGui::Spacing(); ImGui::Separator();
            if (ImGui::Button("Κατάλαβα", ImVec2(140, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    if (ImGui::BeginTable("homemoney", kWeOwePartners ? 4 : 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn(); HomeTile("Πληρωθήκαμε (περίοδος)", Eur(gotPaidP), kColIn, "υπηρεσίες " + Eur(gotServices) + " · συμβάσεις " + Eur(sp.contracts),
                                           "Ό,τι μπήκε μέσα στην περίοδο για υπηρεσίες (και την αμοιβή διαχείρισης) και συμβάσεις, για όποια χρέωση κι αν ήταν, με τον ΦΠΑ μέσα. Χωρίς τα αποθεματικά των πολυκατοικιών.");
        if (kWeOwePartners) {
        ImGui::TableNextColumn(); HomeTile("Πληρώσαμε (περίοδος)", Eur(paidOutP), kColOut, "σε συνεργάτες για τις δουλειές μας",
                                           "Ό,τι πληρώσαμε σε συνεργάτες για δουλειές της περιόδου (και όσα τους δώσαμε από εκκαθαρίσεις).");
        }
        
        ImGui::TableNextColumn(); if (HomeTile("Μας χρωστάνε (όλα τα ανοιχτά)", Eur(owedToUs), kColOwed, "υπηρεσίες " + Eur(servicesOwed) + " · συμβάσεις " + Eur(sp.contractsOwed),
                                               "Όλα τα ανοιχτά τιμολόγια που δεν έχουν εξοφληθεί ακόμα — ανεξάρτητα από την περίοδο. Όταν πληρωθούν, εμφανίζονται στα έσοδα της περιόδου πληρωμής.")) GoToPage(PAGE_SCORING);
                                               
        if (kWeOwePartners) {
        ImGui::TableNextColumn(); if (HomeTile("Χρωστάμε (όλα τα ανοιχτά)", Eur(weOwe), kColWeOwe, "όλες οι ημερομηνίες · ανοιχτές οφειλές",
                                               "Όλα τα ανοιχτά κόστη προς συνεργάτες (και όσα τους αναλογούν από εκκαθαρίσεις) — ανεξάρτητα από την περίοδο. Κλικ: η λίστα.")) g_showOwed = true;
        }
        ImGui::EndTable();
    }
    {   // what really stays with us from the money that moved: in − out − the ΦΠΑ of the settled jobs (never ours)
        const long long keep = ToCents(gotPaidP) - ToCents(paidOutP) - ToCents(stt.vatToState);
        ImGui::TextColored(keep >= 0 ? kColIn : kColOwed, "Μένουν σε εμάς (περίοδος): %s", Eur(FromCents(keep)).c_str());
        ImGui::SameLine(); ImGui::TextDisabled("= πληρωθήκαμε %s − πληρώσαμε %s − ΦΠΑ εκκαθαρίσεων %s · πριν τον φόρο εισοδήματος",
                                               Eur(gotPaidP).c_str(), Eur(paidOutP).c_str(), Eur(stt.vatToState).c_str());
    }
    if (ToCents(sp.contractsScheduled) > 0) ImGui::TextDisabled("Μελλοντικές δόσεις συμβάσεων (δεν οφείλονται ακόμα): %s", Eur(sp.contractsScheduled).c_str());

    // ---- Εκκαθαρίσεις: a job charged «χωρίς κόστος τώρα» is first all ours (gross, ΦΠΑ inside = «πριν την εκκαθάριση»);
    // once settled it is split: the partner's part leaves us (owed, then paid), the ΦΠΑ goes to its own label, the rest is ours.
    if (stt.settled > 0 || stt.waiting > 0) {
        ImGui::Spacing();
        HomeSection("Εκκαθαρίσεις με συνεργάτες", (std::to_string(stt.settled) + " δουλειές εκκαθαρίστηκαν στην περίοδο · " +
                                                    std::to_string(stt.waiting) + " περιμένουν").c_str());
        if (ImGui::BeginTable("homesettle", 4, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); HomeTile("Πριν την εκκαθάριση", Eur(stt.waitingGross), kColMuted,
                                               std::to_string(stt.waiting) + " δουλειές · εισπράχθηκαν " + Eur(stt.waitingPaid),
                                               "Δουλειές με συνεργάτη «χωρίς κόστος τώρα» που δεν έχουν εκκαθαριστεί: μέχρι τότε όλο το ποσό (με τον ΦΠΑ μέσα) είναι προσωρινά δικό μας. Όλες οι ημερομηνίες.");
            ImGui::TableNextColumn(); HomeTile("Στον συνεργάτη", Eur(stt.payable), kColOut,
                                               "μερίδιο " + Eur(stt.partnerShare) + " + ΦΠΑ Τιμολογίου " + Eur(stt.partnerVat),
                                               "Φεύγουν από εμάς προς τον συνεργάτη. Μπαίνουν στα «Χρωστάμε» μέχρι να πληρωθεί, μετά στα «Πληρώσαμε».");
            ImGui::TableNextColumn(); HomeTile("ΦΠΑ", Eur(stt.vatToState), kColWeOwe,
                                               "εισπράξαμε " + Eur(stt.vat) + " − συμψηφίζουμε " + Eur(stt.partnerVat),
                                               "Ανήκει στο κράτος, δεν είναι χαμένα χρήματα: ο ΦΠΑ μέσα στην τιμή του πελάτη, μείον τον ΦΠΑ στο Τιμολόγιο του συνεργάτη.");
            ImGui::TableNextColumn(); HomeTile("Καθαρό κέρδος (προ φόρου)", Eur(stt.profit), kColIn,
                                               "μετά από ΦΠΑ, συνεργάτη και κρατήσεις",
                                               "Όσα μένουν σε εμάς από τις εκκαθαρισμένες δουλειές. Ο φόρος εισοδήματος υπολογίζεται ετήσια στο σύνολο.");
            ImGui::EndTable();
        }
        if (stt.settled > 0)
            ImGui::TextDisabled("Πού πήγαν: χρεώσαμε %s = ΦΠΑ %s + συνεργάτης %s + κρατήσεις %s + δικά μας %s",
                                Eur(stt.gross).c_str(), Eur(stt.vatToState).c_str(), Eur(stt.payable).c_str(), Eur(stt.deductions).c_str(), Eur(stt.profit).c_str());
    }
    ImGui::Spacing();
    DrawHomeScoringPreview();

    DrawNoteDialog();
}