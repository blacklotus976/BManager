// Αξιολόγηση: clients, managed buildings and residents in categories.
#include "Ui.h"
static int g_scoringTab = -1;       // a tab to bring forward once
static const ImVec4 kScGood(0.35f, 0.80f, 0.45f, 1), kScOwes(0.45f, 0.70f, 1.0f, 1), kScWarn(0.98f, 0.78f, 0.25f, 1), kScBad(0.95f, 0.35f, 0.35f, 1);
static ImVec4 ScColor(int lv) { return lv == SC_GOOD ? kScGood : lv == SC_OWES ? kScOwes : lv == SC_LATE ? kScWarn : kScBad; }
static const char* kScName[SC_N] = { "Εντάξει", "Χρωστάει τώρα", "Καθυστερεί", "Πρόβλημα" };
// the category's sign, drawn: a check (green), a clock (blue), "!" in a triangle (yellow), "!" in a circle (red)
static void ScBadge(int lv, float size = 0) {
    if (size <= 0) size = ImGui::GetTextLineHeight();
    ImVec2 p = ImGui::GetCursorScreenPos(); ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 col = ImGui::GetColorU32(ScColor(lv)), ink = IM_COL32(20, 22, 28, 255);
    const float r = size * 0.5f, w = std::max(1.5f, r * 0.22f); ImVec2 c(p.x + r, p.y + r);
    if (lv == SC_GOOD) {
        dl->AddCircleFilled(c, r, col, 20);
        dl->AddLine(ImVec2(c.x - r * 0.45f, c.y + r * 0.02f), ImVec2(c.x - r * 0.1f, c.y + r * 0.38f), ink, w);
        dl->AddLine(ImVec2(c.x - r * 0.1f, c.y + r * 0.38f), ImVec2(c.x + r * 0.5f, c.y - r * 0.35f), ink, w);
    } else if (lv == SC_OWES) {
        dl->AddCircleFilled(c, r, col, 20);
        dl->AddLine(c, ImVec2(c.x, c.y - r * 0.6f), ink, w); dl->AddLine(c, ImVec2(c.x + r * 0.45f, c.y + r * 0.1f), ink, w);
    } else if (lv == SC_LATE) {
        dl->AddTriangleFilled(ImVec2(c.x, p.y), ImVec2(p.x + size, p.y + size), ImVec2(p.x, p.y + size), col);
        dl->AddLine(ImVec2(c.x, c.y - r * 0.25f), ImVec2(c.x, c.y + r * 0.35f), ink, w * 0.9f);
        dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.68f), std::max(1.0f, r * 0.12f), ink);
    } else {
        dl->AddCircleFilled(c, r, col, 20);
        dl->AddLine(ImVec2(c.x, c.y - r * 0.55f), ImVec2(c.x, c.y + r * 0.15f), IM_COL32_WHITE, w);
        dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.5f), std::max(1.0f, r * 0.13f), IM_COL32_WHITE);
    }
    ImGui::Dummy(ImVec2(size, size));
}
void ScScore(double v) {            // a 0-100 score, coloured; "—" = nothing to rate
    if (v < 0) { ImGui::TextDisabled("—"); return; }
    ImGui::TextColored(v >= 60 ? kScGood : v >= 35 ? kScWarn : kScBad, "%.0f", v);
}
static void ScMoney(double v, const ImVec4& col) { if (v > 0.005 || v < -0.005) ImGui::TextColored(col, "%s", Eur(v).c_str()); else ImGui::TextDisabled("—"); }
static ScVerdict ScJudge(bool loss, const char* lossWhy, double pay, double late) {
    ScVerdict v;
    if (loss) { v.lv = SC_BAD; v.why = lossWhy; }
    else if (pay >= 0 && pay < 40) { v.lv = SC_BAD; v.why = "Πληρώνει στην ώρα του σπάνια"; }
    else if (late > 0.005) { v.lv = SC_LATE; v.why = "Καθυστερεί " + Eur(late); }
    else { v.lv = SC_GOOD; v.why = "Εντάξει"; }
    return v;
}
// A building's deposit, on its own: nothing about its residents' habits here.
ScVerdict FundVerdict(const DataConn::ManageScore& m) {
    ScVerdict v; v.lv = SC_BAD;
    const bool heavy = m.bills > 0 && m.usedDeposit * 2 > m.bills, slow = m.avgRefillDays > 60.0;
    if (m.deposit < -0.005) v.why = "Αρνητικό αποθεματικό";
    else if (ToCents(m.depositMin) > 0 && ToCents(m.deposit) < ToCents(m.depositMin)) v.why = "Κάτω από το όριο";
    else if (heavy) { v.lv = SC_LATE; v.why = "Χρειάζεται συχνά το αποθεματικό"; }
    else if (slow) { v.lv = SC_LATE; v.why = "Αργεί να ξαναγεμίσει"; }
    else if (ToCents(m.owedToDeposit) > 0) { v.lv = SC_OWES; v.why = "Περιμένει επιστροφές " + Eur(m.owedToDeposit); }
    else { v.lv = SC_GOOD; v.why = "Υγιές αποθεματικό"; }
    return v;
}
// the same rule, in each list's own words
static ScVerdict ClientVerdict(bool loss, double pay, double owes) {
    ScVerdict v = ScJudge(loss, "Ζημιογόνος πελάτης", pay, owes);
    if (!loss && v.lv == SC_BAD) v.why = "Κακός πληρωτής"; else if (v.lv == SC_LATE) v.why = "Χρωστάει " + Eur(owes); else if (v.lv == SC_GOOD) v.why = "Καλός πελάτης";
    return v;
}
// the client's category in a list cell (the badge and its words), as the Αξιολόγηση page shows it
std::string ClientCategoryText(bool loss, double pay, double owes) { return ClientVerdict(loss, pay, owes).why; }
void ClientCategoryCell(bool loss, double pay, double owes) {
    const ScVerdict v = ClientVerdict(loss, pay, owes);
    ScBadge(v.lv); ImGui::SameLine(0, 4); ImGui::TextColored(ScColor(v.lv), "%s", v.why.c_str());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Κατηγορία: %s", kScName[v.lv]);
}
static ScVerdict ResidentVerdict(double pay, double owes) {
    ScVerdict v = ScJudge(false, "", pay, owes);
    if (v.lv == SC_BAD) v.why = "Κακός πληρωτής"; else if (v.lv == SC_LATE) v.why = "Χρωστάει " + Eur(owes); else v.why = "Καλός πληρωτής";
    return v;
}
// the filter on top of every list: all, or one category (with how many are in each)
static void ScFilter(const char* id, int& filter, const int counts[SC_N]) {
    ImGui::PushID(id);
    if (ImGui::RadioButton("Όλοι", filter < 0)) filter = -1;
    for (int lv = 0; lv < SC_N; lv++) {
        if (lv == SC_OWES) continue;
        ImGui::SameLine(0, 18); ScBadge(lv); ImGui::SameLine(0, 4);
        char l[64]; std::snprintf(l, sizeof(l), "%s (%d)##f%d", kScName[lv], counts[lv], lv);
        if (ImGui::RadioButton(l, filter == lv)) filter = lv;
    }
    ImGui::SameLine(0, 30); ScBadge(SC_OWES); ImGui::SameLine(0, 4);
    char l[64]; std::snprintf(l, sizeof(l), "Χρωστάνε τώρα (%d)##fo", counts[SC_OWES]);
    if (ImGui::RadioButton(l, filter == SC_OWES)) filter = SC_OWES;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Όσοι έχουν οτιδήποτε ανοιχτό, πρόσφατο ή παλιό, σε όποια κατηγορία κι αν είναι");
    ImGui::PopID();
}
static void ScCategory(const ScVerdict& v, double owes) {
    ScBadge(v.lv); ImGui::SameLine(0, 6); ImGui::TextColored(ScColor(v.lv), "%s", v.why.c_str());
    if (owes > 0.005) { ImGui::SameLine(0, 10); ScBadge(SC_OWES); if (ImGui::IsItemHovered()) ImGui::SetTooltip("Χρωστάει τώρα %s", Eur(owes).c_str()); }
}
// a row counts in a category, and also under «χρωστάνε τώρα» when it owes anything
static bool ScShow(int filter, int lv, double owes) { return filter < 0 || (filter == SC_OWES ? owes > 0.005 : lv == filter); }
// how the scores and the categories are worked out, in plain words with an example
static void ScHowItWorks() {
    if (ImGui::SmallButton("Πώς βγαίνουν οι βαθμοί;")) ImGui::OpenPopup("schow");
    ImGui::SetNextWindowSize(ImVec2(700, 0), ImGuiCond_Appearing);
    if (ImGui::BeginPopup("schow")) {
        ImGui::PushTextWrapPos(670);
        const ImVec4 hd(0.35f, 0.80f, 1.0f, 1.0f);
        ImGui::TextColored(hd, "Κέρδος");
        ImGui::TextWrapped("Κέρδος = ό,τι του χρεώσαμε για δικές μας υπηρεσίες − ό,τι μας κόστισαν (συνεργάτες). Είναι το κέρδος όταν εισπραχθούν όλα.");
        ImGui::TextWrapped("Κέρδος τώρα = ό,τι έχει ήδη πληρώσει − το κόστος. Η διαφορά των δύο είναι αυτό που χρωστάει.");
        ImGui::TextWrapped("Βαθμός κέρδους = 100 × κέρδος / το μεγαλύτερο κέρδος πελάτη στο ίδιο διάστημα. Ο πιο κερδοφόρος = 100, οι άλλοι αναλογικά, ζημιά = 0.");
        ImGui::Spacing(); ImGui::TextColored(hd, "Βαθμός πληρωμής (0-100): πόσο συχνά πληρώνει στην ώρα του");
        CellText("      βαθμός = 100 × (ευρώ που πληρώθηκαν μέσα σε 30 μέρες από τη χρέωση) / (ευρώ που έπρεπε να έχουν πληρωθεί ως σήμερα)");
        ImGui::TextWrapped("«Έπρεπε να έχουν πληρωθεί» = ό,τι έχει πληρώσει (νωρίς ή αργά) + ό,τι χρωστάει εδώ και πάνω από 30 μέρες. Οι πρόσφατες χρεώσεις (έως 30 μέρες) δεν μετράνε ακόμα: δεν έχουν αργήσει.");
        ImGui::TextWrapped("Παράδειγμα: χρεώσεις 126,68 €. Πλήρωσε αμέσως 66,68 €. Χρωστάει 20 € από πριν 75 μέρες και 40 € από πριν 49 μέρες. "
                           "Στην ώρα του: 66,68 €. Έπρεπε: 66,68 + 20 + 40 = 126,68 €. Βαθμός = 100 × 66,68 / 126,68 = 53.");
        ImGui::TextWrapped("Αξίζει = ρίζα(βαθμός κέρδους × βαθμός πληρωμής): ψηλά μόνο όταν φέρνει κέρδος ΚΑΙ πληρώνει στην ώρα του. 100 και 0 → 0.");
        ImGui::Spacing(); ImGui::TextColored(hd, "Κατηγορίες (η πρώτη που ισχύει)");
        ImGui::TextWrapped("1. Πρόβλημα: ζημιά ακόμα κι όταν εισπραχθούν όλα (για πολυκατοικία: αρνητικό αποθεματικό), ή βαθμός πληρωμής κάτω από 40.");
        ImGui::TextWrapped("2. Καθυστερεί: χρωστάει κάτι που χρεώθηκε πριν από πάνω από 30 μέρες.");
        ImGui::TextWrapped("3. Εντάξει: όλα τα υπόλοιπα.");
        ImGui::TextWrapped("Χωριστά, το μπλε ρολόι «Χρωστάει τώρα» μπαίνει σε όποιον έχει οτιδήποτε ανοιχτό (πρόσφατο ή παλιό), για παρακολούθηση.");
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
}
static void ScLegend() {
    const int order[SC_N] = { SC_GOOD, SC_LATE, SC_BAD, SC_OWES };
    for (int k = 0; k < SC_N; k++) { if (k) ImGui::SameLine(0, 12); ScBadge(order[k]); ImGui::SameLine(0, 4); ImGui::TextDisabled("%s", kScName[order[k]]); }
    ImGui::SameLine(0, 20); ScHowItWorks();
}


// ---- clients (not the buildings we manage, not residents)
static void DrawScoringClients() {
    static std::string from, to; static int filter = -1; static char q[96] = ""; static Pager pager{0, 25, 0};
    bool ch = DrawDateRange("scc", from, to, true);
    ImGui::SameLine(); 

    // Period data drives profit/income. All-time data drives "owes now" and "late now" — because a debt isn't
    // a period concept: a charge from last year is still owed today, even if this month's filter is empty.
    struct Row {
        int uid; std::string name;
        double charged = 0, cost = 0, profit = 0;              // period
        double owes = 0, late = 0;                             // ALL-TIME (owes now, overdue now)
        double profitNow = 0;                                  // period: collected − cost
        double psc = -1, pay = -1, worth = -1;
        double mixS = 0, mixP = 0, mixC = 0;                   // period: charged as single services, packages, contracts
        ScVerdict v;
    };
    static Cached<std::vector<Row>> cache;
    const auto& all = cache.get(from + "|" + to, [&] {
        const auto mix = g_app.conn->clientMix(from, to);
        std::set<int> managedClients;                                     // none left out: a building we bill is rated like any client
        auto qsPeriod = g_app.conn->clientQuality(0, from, to);
        auto qsAll    = g_app.conn->clientQuality(0, "",  "");           // all-time: same shape, no date filter
        std::unordered_map<int, const DataConn::QualityRow*> allTime;
        for (auto& r : qsAll) allTime[r.user_id] = &r;
        double maxProfit = 0;
        for (auto& r : qsPeriod) if (!managedClients.count(r.user_id)) maxProfit = std::max(maxProfit, MoneySub(r.income, r.cost));
        std::vector<Row> out;
        for (auto& r : qsPeriod) {
            if (r.chargesClient == 0 || managedClients.count(r.user_id)) continue;
            Row w;
            w.uid = r.user_id; w.name = r.name;
            w.charged = r.income; w.cost = r.cost; w.profit = MoneySub(r.income, r.cost);
            // what he owes from what was charged in the same period: «Χρεώσαμε» and «Οφείλει» always speak of the same charges
            w.owes = r.openClient; w.late = r.overdueClient;
            w.profitNow = MoneySub(w.profit, r.openClient);            // collected − cost for the period
            w.pay  = DataConn::QualityRow::OnTime(r.onTimeClient, r.dueClient);
            w.psc  = maxProfit > 0.005 ? std::max(0.0, 100.0 * w.profit / maxProfit) : 0.0;
            w.worth = w.pay < 0 ? w.psc : std::sqrt(w.psc * w.pay);
            w.v = ClientVerdict(w.profit < -0.005, w.pay, w.owes);
            for (auto& mx : mix) if (mx.user_id == w.uid) { w.mixS = mx.services; w.mixP = mx.packages; w.mixC = mx.contracts; }
            out.push_back(w);
        }
        (void)allTime;
        return out; });

    int counts[SC_N] = {0, 0, 0, 0};
    for (auto& r : all) { counts[r.v.lv]++; if (r.owes > 0.005) counts[SC_OWES]++; }
    ScFilter("sccf", filter, counts);
    std::vector<const Row*> rows; std::string fq = FoldGreek(q);
    for (auto& r : all)
        if (ScShow(filter, r.v.lv, r.owes) && (fq.empty() || FoldGreek(r.name).find(fq) != std::string::npos))
            rows.push_back(&r);
        static const ListColDef cols[14] = {
        { "Κατηγορία", ImGuiTableColumnFlags_WidthFixed, 160.0f, true }, { "Πελάτης", ImGuiTableColumnFlags_WidthStretch, 1.8f, true },
        { "Χρεώσαμε", ImGuiTableColumnFlags_WidthFixed, 90.0f, true }, { "Κόστος", ImGuiTableColumnFlags_WidthFixed, 90.0f, true },
        { "Κέρδος", ImGuiTableColumnFlags_WidthFixed, 90.0f, true }, { "Οφείλει τώρα", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },
        { "Καθυστερεί", ImGuiTableColumnFlags_WidthFixed, 95.0f, true }, { "Κέρδος τώρα", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },
        { "Βαθμός κέρδους", ImGuiTableColumnFlags_WidthFixed, 110.0f, true }, { "Βαθμός πληρωμής", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },
        { "Αξίζει", ImGuiTableColumnFlags_WidthFixed, 80.0f, true }, LC("Υπηρεσίες"), LC("Πακέτα"), LC("Συμβάσεις")
    };
    static ListView g; static int lastFilter = -2;
    if (g.order.empty()) { for (int i = 0; i < 14; i++) g.order.push_back(i); g.sort.keys = { { 0, true } }; g.pager.pageSize = 25; }
    if (ch || lastFilter != filter) { g.pager.Reset(); lastFilter = filter; }
    auto scText = [](const Row& r, int c) -> std::string {
        switch (c) { case 0: return kScName[r.v.lv]; case 1: return r.name; case 2: return Eur(r.charged); case 3: return Eur(r.cost); case 4: return Eur(r.profit); case 5: return Eur(r.owes); case 6: return Eur(r.late); case 7: return Eur(r.profitNow); case 8: return ListNum(r.psc); case 9: return ListNum(r.pay); case 11: return Eur(r.mixS); case 12: return Eur(r.mixP); case 13: return Eur(r.mixC); default: return ListNum(r.worth); } };
    g.DrawClearFilters();
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row* r) { return !ListRowMatches(*r, g, scText, 14); }), rows.end());
    auto scNum = [](const Row& r, int c) -> double { switch (c) { case 2: return r.charged; case 3: return r.cost; case 4: return r.profit; case 5: return r.owes; case 6: return r.late; case 7: return r.profitNow; default: return std::nan(""); } };
    g.RowParts({ "Κέρδος", "Οφείλει" });
    g.Numbers({ {2, LN_MONEY, 1}, {3, LN_MONEY, -1}, {4, LN_MONEY, 0}, {5, LN_MONEY, 2}, {6, LN_MONEY, false}, {7, LN_MONEY, false} });
    g.BindShown(rows, all, scText, 14, scNum);
    g.pager.total = (int)rows.size(); if (g.pager.offset >= g.pager.total) g.pager.Reset();
    GridSort(rows, g.sort, [](int c, const Row& a, const Row& b) {
        switch (c) {
            case 0: return Cmp3(a.v.lv, b.v.lv); case 1: return CmpText(a.name, b.name);
            case 2: return Cmp3(ToCents(a.charged), ToCents(b.charged)); case 3: return Cmp3(ToCents(a.cost), ToCents(b.cost));
            case 4: return Cmp3(ToCents(a.profit), ToCents(b.profit)); case 5: return Cmp3(ToCents(a.owes), ToCents(b.owes));
            case 6: return Cmp3(ToCents(a.late), ToCents(b.late)); case 7: return Cmp3(ToCents(a.profitNow), ToCents(b.profitNow));
            case 8: return Cmp3(a.psc, b.psc); case 9: return Cmp3(a.pay, b.pay); case 11: return Cmp3(ToCents(a.mixS), ToCents(b.mixS)); case 12: return Cmp3(ToCents(a.mixP), ToCents(b.mixP)); case 13: return Cmp3(ToCents(a.mixC), ToCents(b.mixC)); default: return Cmp3(a.worth, b.worth);
        }
    });
    float h = std::max(180.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    if (g.Begin("scoring_clients", "scc", cols, 14, ImGuiTableFlags_Hideable | ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
        ImGui::TableSetColumnEnabled(g.Pos(6), false);      // owing and being late are the same thing
        ImGui::TableSetColumnEnabled(g.Pos(7), false);      // the period's cash: not needed to rate a client
        auto P = [&](int c) { return g.Pos(c); };
        for (int i = g.pager.offset; i < std::min(g.pager.total, g.pager.offset + g.pager.pageSize); i++) {
            const Row& r = *rows[i];
            ImGui::PushID(r.uid); g.Row();
            ImGui::TableSetColumnIndex(P(0)); ScCategory(r.v, r.owes);
            ImGui::TableSetColumnIndex(P(1)); if (LinkCell(r.name)) OpenUserProfile(r.uid);
            ImGui::TableSetColumnIndex(P(2)); CellText(Eur(r.charged).c_str());
            ImGui::TableSetColumnIndex(P(3)); ScMoney(r.cost, kColOut);
            ImGui::TableSetColumnIndex(P(4)); ImGui::TextColored(r.profit >= 0 ? kColIn : kColOut, "%s", Eur(r.profit).c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Κέρδος περιόδου = χρεώσαμε %s − κόστος %s\n(τι θα μείνει όταν εισπραχθούν όλα όσα χρεώθηκαν)", Eur(r.charged).c_str(), Eur(r.cost).c_str());
            ImGui::TableSetColumnIndex(P(5)); ScMoney(r.owes, kColOwed);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Όσα μας οφείλει σήμερα από τις χρεώσεις αυτής της περιόδου");
            ImGui::TableSetColumnIndex(P(6)); ScMoney(r.late, kScWarn);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Από αυτά, όσα χρεώθηκαν πριν από πάνω από 30 μέρες");
            ImGui::TableSetColumnIndex(P(7)); ImGui::TextColored(r.profitNow >= 0 ? kColIn : kColOut, "%s", Eur(r.profitNow).c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ρευστό περιόδου: εισπράξεις %s − κόστος %s", Eur(MoneySub(r.charged, r.profit == 0 ? 0 : 0)).c_str(), Eur(r.cost).c_str());
            ImGui::TableSetColumnIndex(P(8)); ScScore(r.psc);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("100 × κέρδος / μεγαλύτερο κέρδος πελάτη στην περίοδο\nΟ καλύτερος πελάτης = 100. Ζημιά = 0.");
            ImGui::TableSetColumnIndex(P(9)); ScScore(r.pay);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(
                "Βαθμός πληρωμής (0-100):\n"
                "  • Ευρώ που πληρώθηκαν σε ≤ 30 μέρες από τη χρέωση: μετράνε στο 100%%.\n"
                "  • Ευρώ που πληρώθηκαν μετά από 30 μέρες: μετράνε στο 0%%.\n"
                "  • Απλήρωτα που χρωστιούνται πάνω από 30 μέρες: μετράνε στο 0%% (τιμωρία).\n"
                "  • Απλήρωτα έως 30 μέρες: δεν μετράνε καθόλου (δεν έχουν αργήσει ακόμα).\n"
                "  Βαθμός = 100 × (πληρωμένα στην ώρα) / (πληρωμένα + καθυστερούμενα).\n"
                "  — : δεν υπάρχει τίποτα να μετρηθεί.");
            ImGui::TableSetColumnIndex(P(11)); ScMoney(r.mixS, kColMuted); ImGui::TableSetColumnIndex(P(12)); ScMoney(r.mixP, kColMuted); ImGui::TableSetColumnIndex(P(13)); ScMoney(r.mixC, kColMuted);
            ImGui::TableSetColumnIndex(P(10)); ScScore(r.worth);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Αξίζει = τετραγωνική ρίζα (βαθμός κέρδους × βαθμός πληρωμής)\nΨηλό μόνο αν φέρνει κέρδος ΚΑΙ πληρώνει στην ώρα του.\nΠαράδειγμα: 100 × 25 → ρίζα(2500) = 50.");
            ImGui::PopID();
        }
        g.End();
    }
    DrawPager(g.pager, "sccpg");
}


// ---- the buildings we manage: their fund, how well their residents pay, what our fee brings
// A building as MANAGED: how much its deposit gets used and how fast it comes back, how fast its residents pay.
// Its bills as our client are rated separately under Πελάτες.
static void DrawScoringBuildings() {
    static std::string from, to; static int filter = -1;
    DrawDateRange("scb", from, to);
    struct Row { DataConn::ManageScore m; double residentsOwe = 0, late = 0, pay = -1; ScVerdict v; };
    static Cached<std::vector<Row>> cache;
    const auto& all = cache.get(from + "|" + to, [&] {
        std::map<int, std::pair<double, double>> idx; std::map<int, Row> by;
        for (auto& q : g_app.conn->residentQuality(from, to)) { idx[q.building_id].first += q.onTime; idx[q.building_id].second += q.due; }
        std::map<int, std::pair<double, double>> now;
        for (auto& q : g_app.conn->residentQuality("", "")) { now[q.building_id].first += q.fundOpen; now[q.building_id].second += q.fundOverdue; }
        std::vector<Row> out;
        for (auto& m : g_app.conn->manageScores(from.size() >= 7 ? from.substr(0, 7) : "", to.size() >= 7 ? to.substr(0, 7) : "")) {
            Row r; r.m = m; r.residentsOwe = now[m.building_id].first; r.late = now[m.building_id].second;
            r.pay = DataConn::QualityRow::OnTime(idx[m.building_id].first, idx[m.building_id].second);
            r.v = FundVerdict(m);
            out.push_back(r);
        }
        return out; });
    int counts[SC_N] = {0, 0, 0, 0}; for (auto& r : all) { counts[r.v.lv]++; }
    ScFilter("scbf", filter, counts);
    ImGui::TextDisabled("Μόνο το αποθεματικό: πόσο χρησιμοποιείται, πόσο γρήγορα γεμίζει, αν είναι πάνω από το όριο. Οι ένοικοι είναι στο επόμενο, οι χρεώσεις μας στους Πελάτες.");
    std::vector<const Row*> rows; for (auto& r : all) if (filter < 0 || filter == r.v.lv) rows.push_back(&r);
    static const ListColDef cols[14] = {
        { "Κατηγορία", ImGuiTableColumnFlags_WidthFixed, 160.0f, true }, { "Πολυκατοικία", ImGuiTableColumnFlags_WidthStretch, 1.8f, true },
        { "Αποθεματικό", ImGuiTableColumnFlags_WidthFixed, 100.0f, true }, { "Έξοδα", ImGuiTableColumnFlags_WidthFixed, 90.0f, true },
        { "Μήνες χωρίς αποθεματικό", ImGuiTableColumnFlags_WidthFixed, 110.0f, true }, { "Χρήσεις αποθεματικού", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },
        { "Πήραμε από αποθεματικό", ImGuiTableColumnFlags_WidthFixed, 120.0f, true }, { "Χρωστούν στο αποθεματικό", ImGuiTableColumnFlags_WidthFixed, 120.0f, true },
        { "Μέρες για να ξαναγεμίσει", ImGuiTableColumnFlags_WidthFixed, 120.0f, true }, { "Μέρες είσπραξης", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Καθυστερούν", ImGuiTableColumnFlags_WidthFixed, 100.0f, true }, { "Βαθμός πληρωμής", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },
        { "Ανανεώθηκε το αποθεματικό", ImGuiTableColumnFlags_WidthFixed, 130.0f, true }, { "Όριο αποθεματικού", ImGuiTableColumnFlags_WidthFixed, 110.0f, true } };
    static ListView g; static int lastF = -2;
    if (g.order.empty()) { for (int i = 0; i < 14; i++) g.order.push_back(i); g.sort.keys = { { 0, true } }; g.pager.pageSize = 25; }
    if (lastF != filter) { g.pager.Reset(); lastF = filter; }
    auto daysTxt = [](double d) { char b[32]; if (d < 0) return std::string(); std::snprintf(b, sizeof(b), "%.0f", d); return std::string(b); };
    auto sbText = [daysTxt](const Row& r, int c) -> std::string {
        switch (c) { case 0: return kScName[r.v.lv]; case 1: return r.m.address; case 2: return Eur(r.m.deposit); case 3: return Eur(r.m.cost);
                     case 4: return std::to_string(r.m.bills - r.m.active - r.m.usedDeposit) + " / " + std::to_string(r.m.bills - r.m.active); case 5: return std::to_string(r.m.usedDeposit);
                     case 6: return Eur(r.m.covered); case 7: return Eur(r.m.owedToDeposit); case 8: return daysTxt(r.m.avgRefillDays); case 9: return daysTxt(r.m.avgCollectDays); case 10: return Eur(r.late); case 12: return Eur(r.m.renewed); case 13: return Eur(r.m.depositMin); default: return daysTxt(r.pay); } };
    g.DrawClearFilters();
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row* r) { return !ListRowMatches(*r, g, sbText, 14); }), rows.end());
    auto sbNum = [](const Row& r, int c) -> double { switch (c) { case 2: return r.m.deposit; case 3: return r.m.cost; case 5: return (double)r.m.usedDeposit; case 6: return r.m.covered;
        case 7: return r.m.owedToDeposit; case 10: return r.late; case 12: return r.m.renewed; case 13: return r.m.depositMin; default: return std::nan(""); } };
    g.Numbers({ {2, LN_MONEY, false}, {3, LN_MONEY, true}, {5, LN_INT, false}, {6, LN_MONEY, false}, {7, LN_MONEY, false}, {10, LN_MONEY, false}, {12, LN_MONEY, false}, {13, LN_MONEY, false} });
    g.BindShown(rows, all, sbText, 14, sbNum);
    g.pager.total = (int)rows.size(); if (g.pager.offset >= g.pager.total) g.pager.Reset();
    GridSort(rows, g.sort, [](int c, const Row& a, const Row& b) {
        switch (c) { case 0: return Cmp3(a.v.lv, b.v.lv); case 1: return CmpText(a.m.address, b.m.address); case 2: return Cmp3(ToCents(a.m.deposit), ToCents(b.m.deposit));
                     case 3: return Cmp3(ToCents(a.m.cost), ToCents(b.m.cost)); case 4: return Cmp3(a.m.bills - a.m.active - a.m.usedDeposit, b.m.bills - b.m.active - b.m.usedDeposit);
                     case 5: return Cmp3(a.m.usedDeposit, b.m.usedDeposit); case 6: return Cmp3(ToCents(a.m.covered), ToCents(b.m.covered)); case 7: return Cmp3(ToCents(a.m.owedToDeposit), ToCents(b.m.owedToDeposit));
                     case 8: return Cmp3(a.m.avgRefillDays, b.m.avgRefillDays); case 9: return Cmp3(a.m.avgCollectDays, b.m.avgCollectDays); case 10: return Cmp3(ToCents(a.late), ToCents(b.late));
                     case 12: return Cmp3(ToCents(a.m.renewed), ToCents(b.m.renewed)); case 13: return Cmp3(ToCents(a.m.depositMin), ToCents(b.m.depositMin)); default: return Cmp3(a.pay, b.pay); }
    });
    auto days = [](double d) { if (d < 0) ImGui::TextDisabled("—"); else ImGui::Text("%.0f", d); };
    float h = std::max(180.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    if (g.Begin("scoring_buildings", "scb", cols, 14, ImGuiTableFlags_Hideable | ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
        for (int hide : {9, 10, 11}) ImGui::TableSetColumnEnabled(g.Pos(hide), false);      // those are the residents', in the next tab
        auto P = [&](int c) { return g.Pos(c); };
        for (int i = g.pager.offset; i < std::min(g.pager.total, g.pager.offset + g.pager.pageSize); i++) {
            const Row& r = *rows[i];
            ImGui::PushID(r.m.building_id); g.Row();
            ImGui::TableSetColumnIndex(P(0)); ScCategory(r.v, r.residentsOwe);
            ImGui::TableSetColumnIndex(P(1)); if (LinkCell(r.m.address)) { OpenManagedBuilding(r.m.building_id); }
            ImGui::TableSetColumnIndex(P(2)); ImGui::TextColored(r.m.deposit >= 0 ? kColIn : kColOut, "%s", Eur(r.m.deposit).c_str());
            ImGui::TableSetColumnIndex(P(3)); CellText(Eur(r.m.cost).c_str());
            ImGui::TableSetColumnIndex(P(4)); ImGui::Text("%d / %d", r.m.bills - r.m.active - r.m.usedDeposit, r.m.bills - r.m.active);
            ImGui::TableSetColumnIndex(P(5)); ImGui::Text("%d", r.m.usedDeposit);
            ImGui::TableSetColumnIndex(P(6)); ScMoney(r.m.covered, kScWarn);
            ImGui::TableSetColumnIndex(P(7)); ScMoney(r.m.owedToDeposit, kColOwed);
            ImGui::TableSetColumnIndex(P(8)); days(r.m.avgRefillDays);
            ImGui::TableSetColumnIndex(P(9)); days(r.m.avgCollectDays);
            ImGui::TableSetColumnIndex(P(10)); ScMoney(r.late, kScWarn);
            ImGui::TableSetColumnIndex(P(11)); ScScore(r.pay);
            ImGui::TableSetColumnIndex(P(12)); ScMoney(r.m.renewed, kColIn);
            ImGui::TableSetColumnIndex(P(13)); ScMoney(r.m.depositMin, kColMuted);
            ImGui::PopID();
        }
        g.End();
    }
    DrawPager(g.pager, "scbpg");
}

// ---- each building's residents as a group: how good payers they are
static void DrawScoringBuildingResidents() {
    static std::string from, to; DrawDateRange("scbr", from, to);
    struct Row { int bid; std::string addr; int n = 0, gone = 0, bad = 0, owing = 0; double sum = 0; int rated = 0; double avg = -1, best = -1, worst = -1, owed = 0, delaySum = 0; int delayN = 0; double delay = -1; std::string cat; int lv = SC_GOOD; };
    static Cached<std::vector<Row>> cache;
    const auto& rows = cache.get(from + "|" + to, [&] {
        std::map<int, Row> by; std::map<std::pair<int, int>, double> nowOwed;
        for (auto& x : g_app.conn->residentQuality("", "")) nowOwed[{x.building_id, x.user_id}] = x.fundOpen;
        for (auto& x : g_app.conn->residentQuality(from, to)) {
            Row& r = by[x.building_id]; r.bid = x.building_id; r.addr = x.building; r.n++; if (!x.active) r.gone++;
            const double pay = DataConn::QualityRow::OnTime(x.onTime, x.due), owed = nowOwed[{x.building_id, x.user_id}];
            if (pay >= 0) { r.sum += pay; r.rated++; r.best = std::max(r.best, pay); r.worst = r.worst < 0 ? pay : std::min(r.worst, pay); if (pay < 40) r.bad++; }
            if (owed > 0.005) { r.owing++; r.owed = FromCents(ToCents(r.owed) + ToCents(owed)); }
            if (x.AvgDelay() >= 0) { r.delaySum += x.AvgDelay(); r.delayN++; }
        }
        std::vector<Row> out;
        for (auto& [k, r] : by) {
            if (r.rated > 0) r.avg = r.sum / r.rated; if (r.delayN > 0) r.delay = r.delaySum / r.delayN;
            if (r.avg >= 0 && r.avg < 40) { r.cat = "Κακοί πληρωτές"; r.lv = SC_BAD; } else if (r.bad > 0) { r.cat = "Κάποιοι κακοί πληρωτές"; r.lv = SC_LATE; }
            else if (r.owing > 0) { r.cat = "Κάποιοι χρωστούν"; r.lv = SC_OWES; } else { r.cat = "Καλοί πληρωτές"; r.lv = SC_GOOD; }
            out.push_back(r);
        }
        return out; });
    ImGui::TextDisabled("Οι ένοικοι κάθε πολυκατοικίας μαζί. Βαθμός = μέσος όρος του βαθμού πληρωμής τους.");
    static ListView g; static const ListColDef cols[10] = { LC("Κατηγορία"), LC("Πολυκατοικία"), LC("Ένοικοι"), LC("Έφυγαν"), LC("Μέσος βαθμός"), LC("Καλύτερος"), LC("Χειρότερος"), LC("Κακοί πληρωτές"), LC("Χρωστούν τώρα"), LC("Μέση καθυστέρηση (μέρες)") };
    auto text = [](const Row& r, int c) -> std::string { switch (c) { case 0: return r.cat; case 1: return r.addr; case 2: return std::to_string(r.n); case 3: return std::to_string(r.gone); case 4: return ListNum(r.avg); case 5: return ListNum(r.best); case 6: return ListNum(r.worst); case 7: return std::to_string(r.bad); case 8: return Eur(r.owed); default: return ListNum(r.delay); } };
    auto text_num_scbr = [&](const Row& r, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return (double)(r.n); case 3: return (double)(r.gone); case 4: return std::nan(""); case 5: return std::nan(""); case 6: return std::nan(""); case 7: return (double)(r.bad); case 8: return (double)(r.owed); default: return std::nan(""); }  return std::nan(""); };
    g.Numbers({ {2, LN_INT, false}, {3, LN_INT, false}, {7, LN_INT, false}, {8, LN_MONEY, true} });
    DrawMiniListN("scbr", g, cols, 10, rows, text, [&](const Row& r, int c) {
        if (c == 0) ImGui::TextColored(ScColor(r.lv), "%s", r.cat.c_str()); else if (c >= 4 && c <= 6) ScScore(c == 4 ? r.avg : c == 5 ? r.best : r.worst); else if (c == 8) ScMoney(r.owed, kColOwed); else CellText(text(r, c).c_str()); },
        [](const Row& r) { OpenManagedBuilding(r.bid); }, text_num_scbr);
}

// ---- contracts alone: who pays them well, who finishes them, who cancels early
static void DrawScoringContracts() {
    struct Row { int uid; std::string name; int total = 0, running = 0, done = 0, cancelled = 0, cancelledOwing = 0; double value = 0, collected = 0, owed = 0, sched = 0, pay = -1; std::string cat; int lv = SC_GOOD; };
    static Cached<std::vector<Row>> cache;
    const auto& rows = cache.get("", [] {
        std::map<int, Row> by; auto ps = g_app.conn->contractPayScores();
        for (auto& k : g_app.conn->pageContracts(0, 0, "", {}, 0, 1000000)) {
            Row& r = by[k.user_id]; r.uid = k.user_id; r.name = k.user_name; r.total++;
            if (k.cancelled) { r.cancelled++; if (k.open) r.cancelledOwing++; } else if (k.open) r.running++; else r.done++;
            r.value = FromCents(ToCents(r.value) + ToCents(k.total)); r.collected = FromCents(ToCents(r.collected) + ToCents(k.collected));
            r.owed = FromCents(ToCents(r.owed) + ToCents(k.owedNow)); r.sched = FromCents(ToCents(r.sched) + ToCents(k.scheduled));
        }
        std::vector<Row> out;
        for (auto& [u, r] : by) {
            if (auto it = ps.find(u); it != ps.end()) r.pay = DataConn::QualityRow::OnTime(it->second.first, it->second.second);
            if (r.pay >= 0 && r.pay < 40) { r.cat = "Κακός πληρωτής"; r.lv = SC_BAD; } else if (r.cancelled * 2 > r.total) { r.cat = "Ακυρώνει συχνά"; r.lv = SC_LATE; }
            else if (ToCents(r.owed) > 0) { r.cat = "Χρωστάει"; r.lv = SC_OWES; } else if (r.done > 0) { r.cat = "Ολοκληρώνει και πληρώνει"; r.lv = SC_GOOD; } else { r.cat = "Πληρώνει κανονικά"; r.lv = SC_GOOD; }
            out.push_back(r);
        }
        return out; });
    ImGui::TextDisabled("Μόνο οι συμβάσεις. Μετράνε και στους Πελάτες, γιατί είναι χρεώσεις όπως οι υπηρεσίες.");
    static ListView g; static const ListColDef cols[12] = { LC("Κατηγορία"), LC("Πελάτης"), LC("Συμβάσεις"), LC("Σε ισχύ"), LC("Ολοκληρώθηκαν"), LC("Ακυρώθηκαν"), LC("Ακυρ. με οφειλή"), LC("Αξία"), LC("Πληρώθηκαν"), LC("Χρωστάει"), LC("Μελλοντικές"), LC("Βαθμός πληρωμής") };
    auto text = [](const Row& r, int c) -> std::string { switch (c) { case 0: return r.cat; case 1: return r.name; case 2: return std::to_string(r.total); case 3: return std::to_string(r.running); case 4: return std::to_string(r.done); case 5: return std::to_string(r.cancelled); case 6: return std::to_string(r.cancelledOwing); case 7: return Eur(r.value); case 8: return Eur(r.collected); case 9: return Eur(r.owed); case 10: return Eur(r.sched); default: return ListNum(r.pay); } };
    if (rows.empty()) { ImGui::TextDisabled("Καμία σύμβαση ακόμα."); return; }
    auto text_num_scct = [&](const Row& r, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return (double)(r.total); case 3: return (double)(r.running); case 4: return (double)(r.done); case 5: return (double)(r.cancelled); case 6: return (double)(r.cancelledOwing); case 7: return (double)(r.value); case 8: return (double)(r.collected); case 9: return (double)(r.owed); case 10: return (double)(r.sched); default: return std::nan(""); }  return std::nan(""); };
    g.Numbers({ {2, LN_INT, false}, {3, LN_INT, false}, {4, LN_INT, false}, {5, LN_INT, false}, {6, LN_INT, false}, {7, LN_MONEY, true}, {8, LN_MONEY, false}, {9, LN_MONEY, false}, {10, LN_MONEY, false} });
    DrawMiniListN("scct", g, cols, 12, rows, text, [&](const Row& r, int c) {
        if (c == 0) ImGui::TextColored(ScColor(r.lv), "%s", r.cat.c_str()); else if (c == 9) ScMoney(r.owed, kColOwed); else if (c == 11) ScScore(r.pay); else CellText(text(r, c).c_str()); }, [](const Row& r) { OpenUserProfile(r.uid); }, text_num_scct);
}

// ---- what each service, package and contract earns and costs
static void DrawProfitAnalysis(bool services) {
    static std::string from[2], to[2]; DrawDateRange(services ? "profs" : "profp", from[services], to[services], true);
    static Cached<std::vector<DataConn::ProfitRow>> cache[2];
    const auto& rows = cache[services].get(from[services] + "|" + to[services], [&] {
        std::vector<DataConn::ProfitRow> v; for (auto& r : g_app.conn->profitAnalysis(from[services], to[services])) if ((r.kind == "service") == services) v.push_back(r); return v; });
    auto kindName = [](const std::string& k) -> const char* { return k == "contract" ? "Σύμβαση" : k == "package" ? "Πακέτο" : "Υπηρεσία"; };
    struct Sum { double charged = 0, cost = 0, collected = 0, owed = 0, costOwed = 0; } tot, byK[3];
    auto add = [](Sum& t, const DataConn::ProfitRow& r) { t.charged = FromCents(ToCents(t.charged) + ToCents(r.charged)); t.cost = FromCents(ToCents(t.cost) + ToCents(r.cost)); t.collected = FromCents(ToCents(t.collected) + ToCents(r.collected)); t.owed = FromCents(ToCents(t.owed) + ToCents(r.owed)); t.costOwed = FromCents(ToCents(t.costOwed) + ToCents(r.costOwed)); };
    for (auto& r : rows) { add(tot, r); add(byK[r.kind == "service" ? 0 : r.kind == "package" ? 1 : 2], r); }
    auto margin = [](double ch, double co) { return ToCents(ch) > 0 ? 100.0 * (ch - co) / ch : 0.0; };
    if (ImGui::BeginTable("proftiles", 5, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow(); const ImVec2 sz(0, 86); (void)sz;
        auto tile = [](const char* t, const std::string& v, ImVec4 col, const char* sub) { ImGui::TableNextColumn(); StatTile(t, v, col, sub, ImVec2(ImGui::GetContentRegionAvail().x, 86)); };
        char m[48]; std::snprintf(m, sizeof(m), "περιθώριο %.0f%%", margin(tot.charged, tot.cost));
        tile("Χρεώσαμε", Eur(tot.charged), ImVec4(0.55f, 0.65f, 1.0f, 1), nullptr); tile("Κόστος", Eur(tot.cost), kColOut, nullptr);
        tile("Κέρδος", Eur(MoneySub(tot.charged, tot.cost)), tot.charged >= tot.cost ? kColIn : kColOut, m);
        tile("Μας χρωστούν", Eur(tot.owed), tot.owed > 0.005 ? kColOwed : kColMuted, nullptr); if (kWeOwePartners) tile("Χρωστάμε", Eur(tot.costOwed), tot.costOwed > 0.005 ? kColWeOwe : kColMuted, nullptr);
        ImGui::EndTable();
    }
    if (!services) {   struct K { const char* n; Sum* s; } ks[2] = { {"Πακέτα", &byK[1]}, {"Συμβάσεις", &byK[2]} };
        for (auto& k : ks) { ImGui::Text("%s:", k.n); ImGui::SameLine(); ImGui::TextDisabled("χρεώσαμε %s · κόστος %s · κέρδος %s (%.0f%%) · χρωστούν %s", Eur(k.s->charged).c_str(), Eur(k.s->cost).c_str(), Eur(MoneySub(k.s->charged, k.s->cost)).c_str(), margin(k.s->charged, k.s->cost), Eur(k.s->owed).c_str()); } }
    ImGui::Spacing();
    ImGui::TextDisabled(services ? "Ποια υπηρεσία φέρνει το μεγαλύτερο κέρδος (πρώτη η καλύτερη) και τι μας χρωστούν γι' αυτή." : "Κάθε πακέτο και κάθε σύμβαση: κέρδος και οφειλές. Από κάτω οι πελάτες με συμβάσεις: πώς πληρώνουν.");
    static ListView gg[2]; ListView& g = gg[services]; static const ListColDef cols[14] = { LC("Είδος"), LC("Όνομα"), LC("Χρεώσεις"), LC("Πελάτες"), LC("Χρεώσαμε"), LC("Κόστος"), LC("Κέρδος"), LC("Περιθώριο %"), LC("Εισπράξαμε"), LC("Μας χρωστούν"), LC("Χρωστάμε"), LC("Μέρες είσπραξης"), LC("Κατηγορία"), LC("Βαθμός κέρδους") };
    if (g.order.empty()) { g.order = { 12, 13, 0, 1, 6, 7, 4, 5, 8, 9, 10, 2, 3, 11 }; g.pager.pageSize = 15; g.sort.keys = { { 13, false } }; }
    // the label (green / yellow / orange / red) and the score: 100 = the one that brings the most profit, a loss = 0
    double maxProfit = 0; for (auto& r : rows) maxProfit = std::max(maxProfit, MoneySub(r.charged, r.cost));
    auto score = [maxProfit](const DataConn::ProfitRow& r) { const double p = MoneySub(r.charged, r.cost); return maxProfit > 0.005 && p > 0 ? 100.0 * p / maxProfit : 0.0; };
    auto level = [=](const DataConn::ProfitRow& r) -> int {             // 0 green, 1 yellow, 2 orange, 3 red
        const double p = MoneySub(r.charged, r.cost);
        if (p < -0.005) return 3;
        if (ToCents(r.charged) > 0 && r.owed > 0.3 * r.charged) return 2;
        if (margin(r.charged, r.cost) < 20.0 || score(r) < 25.0) return 1;
        return 0; };
    static const char* kLvName[4] = { "Κερδοφόρο", "Μικρό κέρδος", "Χρωστάνε πολλά", "Ζημιά" };
    static const ImVec4 kLvCol[4] = { ImVec4(0.35f, 0.80f, 0.45f, 1), ImVec4(0.98f, 0.85f, 0.30f, 1), ImVec4(1.0f, 0.58f, 0.20f, 1), ImVec4(0.95f, 0.35f, 0.35f, 1) };
    auto text = [=](const DataConn::ProfitRow& r, int c) -> std::string { char b[32]; switch (c) { case 0: return kindName(r.kind); case 1: return r.label; case 2: return std::to_string(r.lines); case 3: return std::to_string(r.clients); case 4: return Eur(r.charged); case 5: return Eur(r.cost); case 6: return Eur(MoneySub(r.charged, r.cost)); case 7: std::snprintf(b, sizeof(b), "%.0f", margin(r.charged, r.cost)); return b; case 8: return Eur(r.collected); case 9: return Eur(r.owed); case 10: return Eur(r.costOwed); case 12: return kLvName[level(r)]; case 13: return ListNum(score(r)); default: return ListNum(r.avgDays); } };
    if (rows.empty()) { ImGui::TextDisabled("Καμία χρέωση σε αυτό το διάστημα."); return; }
    auto text_num_profit = [=](const DataConn::ProfitRow& r, int c) -> double { char b[32]; switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return (double)(r.lines); case 3: return (double)(r.clients); case 4: return (double)(r.charged); case 5: return (double)(r.cost); case 6: return (double)(MoneySub(r.charged, r.cost)); case 7: std::snprintf(b, sizeof(b), "%.0f", margin(r.charged, r.cost)); return std::nan(""); case 8: return (double)(r.collected); case 9: return (double)(r.owed); case 10: return (double)(r.costOwed); case 12: return (double)level(r); case 13: return score(r); default: return std::nan(""); }  return std::nan(""); };
    g.RowParts({ "Καθαρό", "Οφείλουν" });
    g.Numbers({ {2, LN_INT, false}, {3, LN_INT, false}, {4, LN_MONEY, 0}, {5, LN_MONEY, -1}, {6, LN_MONEY, 0}, {8, LN_MONEY, 1}, {9, LN_MONEY, 2}, {10, LN_MONEY, false}, {12, LN_INT, false}, {13, LN_INT, false} });
    DrawMiniListN(services ? "profit_s" : "profit_p", g, cols, 14, rows, text, [&](const DataConn::ProfitRow& r, int c) {
        const double pr = MoneySub(r.charged, r.cost);
        if (c == 12) { const int lv = level(r); ImGui::TextColored(kLvCol[lv], "● %s", kLvName[lv]);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Πράσινο: κερδοφόρο · Κίτρινο: περιθώριο κάτω από 20%% ή βαθμός κάτω από 25\nΠορτοκαλί: χρωστάνε πάνω από το 30%% όσων χρεώσαμε · Κόκκινο: ζημιά\nΤο κόστος περιλαμβάνει ό,τι οφείλεται στον συνεργάτη από εκκαθάριση."); }
        else if (c == 13) ScScore(score(r));
        else if (c == 6 || c == 7) ImGui::TextColored(pr >= 0 ? kColIn : kColOut, "%s", text(r, c).c_str()); else if (c == 9) ScMoney(r.owed, kColOwed); else if (c == 10) ScMoney(r.costOwed, kColWeOwe); else CellText(text(r, c).c_str()); }, [](const DataConn::ProfitRow&) {}, text_num_profit);
}

// ---- the residents of the buildings we manage: how they pay
static void DrawScoringResidents() {
    static std::string from, to; static int filter = -1, bld = -1; static char q[96] = ""; static Pager pager{0, 25, 0};
    bool ch = DrawDateRange("scr", from, to);
    ImGui::SameLine(); 
    struct Row { int uid, bid; std::string name, addr, apt; bool active; double charged, owed, feeOpen, late, pay; ScVerdict v; double delay; };
    static Cached<std::vector<Row>> cache;
    const auto& all = cache.get(from + "|" + to, [&] {
        std::vector<Row> out;
        std::map<std::pair<int, int>, DataConn::ResidentQualityRow> now;     // today, every date
        for (auto& x : g_app.conn->residentQuality("", "")) now[{x.building_id, x.user_id}] = x;
        for (auto& x0 : g_app.conn->residentQuality(from, to)) {
            DataConn::ResidentQualityRow x = x0; const auto& n = now[{x0.building_id, x0.user_id}];
            x.fundOpen = n.fundOpen; x.feeOpen = n.feeOpen; x.fundOverdue = n.fundOverdue; x.feeOverdue = n.feeOverdue;
            Row r{x.user_id, x.building_id, x.name, x.building, x.apartment, x.active, x.fundCharged + x.feeCharged, x.fundOpen, x.feeOpen,
                  x.fundOverdue + x.feeOverdue, DataConn::QualityRow::OnTime(x.onTime, x.due), {}};
            r.delay = x0.AvgDelay();
            r.v = ResidentVerdict(r.pay, r.owed + r.feeOpen);
            if (!r.active && r.owed + r.feeOpen > 0.005 && r.v.lv >= SC_LATE) r.v.why = "Έφυγε χρωστώντας " + Eur(r.owed + r.feeOpen);
            out.push_back(r);
            now.erase({x0.building_id, x0.user_id});
        }
        // whoever still owes from before the period is listed too (period figures 0)
        for (auto& [k, x] : now) {
            if (x.fundOpen + x.feeOpen <= 0.005) continue;
            Row r{x.user_id, x.building_id, x.name, x.building, x.apartment, x.active, 0, x.fundOpen, x.feeOpen,
                  x.fundOverdue + x.feeOverdue, DataConn::QualityRow::OnTime(x.onTime, x.due), {}};
            r.delay = x.AvgDelay();
            r.v = ResidentVerdict(r.pay, r.owed + r.feeOpen);
            if (!r.active && r.v.lv >= SC_LATE) r.v.why = "Έφυγε χρωστώντας " + Eur(r.owed + r.feeOpen);
            out.push_back(r);
        }
        return out; });
    std::map<int, std::string> blds; for (auto& r : all) blds[r.bid] = r.addr;
    ImGui::SameLine(); ImGui::SetNextItemWidth(220);
    if (ImGui::BeginCombo("##scrb", bld < 0 ? "Όλες οι πολυκατοικίες" : blds[bld].c_str())) {
        if (ImGui::Selectable("Όλες οι πολυκατοικίες", bld < 0)) { bld = -1; ch = true; }
        for (auto& [b, a] : blds) if (ImGui::Selectable(a.c_str(), bld == b)) { bld = b; ch = true; }
        ImGui::EndCombo();
    }
    int counts[SC_N] = {0, 0, 0, 0}; for (auto& r : all) if (bld < 0 || r.bid == bld) { counts[r.v.lv]++; if (r.owed + r.feeOpen > 0.005) counts[SC_OWES]++; }
    ScFilter("scrf", filter, counts);
    ImGui::TextDisabled("Κάθε ένοικος: πόσο χρεώθηκε από τα μηνιαία έξοδα, πόσο γρήγορα πληρώνει και πόσο καθυστερεί. «Καθυστερεί» = ό,τι χρεώθηκε πριν από 30+ μέρες.");
    std::vector<const Row*> rows; std::string fq = FoldGreek(q);
    for (auto& r : all) if (ScShow(filter, r.v.lv, r.owed + r.feeOpen) && (bld < 0 || r.bid == bld) && (fq.empty() || FoldGreek(r.name + " " + r.apt).find(fq) != std::string::npos)) rows.push_back(&r);
        static const ListColDef cols[10] = {
        { "Κατηγορία", ImGuiTableColumnFlags_WidthFixed, 160.0f, true }, { "Ένοικος", ImGuiTableColumnFlags_WidthStretch, 1.6f, true },
        { "Πολυκατοικία", ImGuiTableColumnFlags_WidthStretch, 1.4f, true }, { "Διαμ.", ImGuiTableColumnFlags_WidthFixed, 60.0f, true },
        { "Χρεώθηκε", ImGuiTableColumnFlags_WidthFixed, 90.0f, true }, { "Χρωστάει για έξοδα", ImGuiTableColumnFlags_WidthFixed, 120.0f, true },
        { "Μας χρωστάει", ImGuiTableColumnFlags_WidthFixed, 100.0f, true }, { "Καθυστερεί", ImGuiTableColumnFlags_WidthFixed, 90.0f, true },
        { "Βαθμός πληρωμής", ImGuiTableColumnFlags_WidthFixed, 110.0f, true }, { "Μέση καθυστέρηση (μέρες)", ImGuiTableColumnFlags_WidthFixed, 130.0f, true }
    };
    static ListView g; static int lastFilter = -2;
    if (g.order.empty()) { for (int i = 0; i < 10; i++) g.order.push_back(i); g.sort.keys = { { 0, true } }; g.pager.pageSize = 25; }
    if (ch || lastFilter != filter) { g.pager.Reset(); lastFilter = filter; }
    auto srText = [](const Row& r, int c) -> std::string {
        char b[32];
        switch (c) { case 0: return kScName[r.v.lv]; case 1: return r.name; case 2: return r.addr; case 3: return r.apt; case 4: return Eur(r.charged); case 5: return Eur(r.owed);
                     case 6: return Eur(r.feeOpen); case 7: return Eur(r.late); case 8: if (r.pay < 0) return ""; std::snprintf(b, sizeof(b), "%.0f", r.pay); return b;
                     default: if (r.delay < 0) return ""; std::snprintf(b, sizeof(b), "%.0f", r.delay); return b; } };
    g.DrawClearFilters();
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row* r) { return !ListRowMatches(*r, g, srText, 10); }), rows.end());
    auto srNum = [](const Row& r, int c) -> double { switch (c) { case 4: return r.charged; case 5: return r.owed; case 6: return r.feeOpen; case 7: return r.late; default: return std::nan(""); } };
    g.Numbers({ {4, LN_MONEY, true}, {5, LN_MONEY, false}, {6, LN_MONEY, false}, {7, LN_MONEY, false} });
    g.BindShown(rows, all, srText, 10, srNum);
    g.pager.total = (int)rows.size(); if (g.pager.offset >= g.pager.total) g.pager.Reset();
    GridSort(rows, g.sort, [](int c, const Row& a, const Row& b) {
        switch (c) { case 0: return Cmp3(a.v.lv, b.v.lv); case 1: return CmpText(a.name, b.name); case 2: return CmpText(a.addr, b.addr); case 3: return CmpText(a.apt, b.apt);
                     case 4: return Cmp3(ToCents(a.charged), ToCents(b.charged)); case 5: return Cmp3(ToCents(a.owed), ToCents(b.owed));
                     case 6: return Cmp3(ToCents(a.feeOpen), ToCents(b.feeOpen)); case 7: return Cmp3(ToCents(a.late), ToCents(b.late)); case 8: return Cmp3(a.pay, b.pay); default: return Cmp3(a.delay, b.delay); }
    });
    float h = std::max(180.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    if (g.Begin("scoring_residents", "scr", cols, 10, ImGuiTableFlags_Hideable | ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
        ImGui::TableSetColumnEnabled(g.Pos(6), false);      // fees are charged to the building, not to residents
        ImGui::TableSetColumnEnabled(g.Pos(7), false);      // owing and being late are the same thing
        auto P = [&](int c) { return g.Pos(c); };
        for (int i = g.pager.offset; i < std::min(g.pager.total, g.pager.offset + g.pager.pageSize); i++) {
            const Row& r = *rows[i];
            ImGui::PushID(i); g.Row();
            ImGui::TableSetColumnIndex(P(0)); ScCategory(r.v, r.owed + r.feeOpen);
            ImGui::TableSetColumnIndex(P(1)); if (LinkCell(r.name)) OpenResident(r.uid);
            if (!r.active) { ImGui::SameLine(); ImGui::TextDisabled("(έφυγε)"); }
            ImGui::TableSetColumnIndex(P(2)); CellText(r.addr.c_str());
            ImGui::TableSetColumnIndex(P(3)); CellText(r.apt.c_str());
            ImGui::TableSetColumnIndex(P(4)); CellText(Eur(r.charged).c_str());
            ImGui::TableSetColumnIndex(P(5)); ScMoney(r.owed, kColOwed);
            ImGui::TableSetColumnIndex(P(6)); ScMoney(r.feeOpen, kColOwed);
            ImGui::TableSetColumnIndex(P(7)); ScMoney(r.late, kScWarn);
            ImGui::TableSetColumnIndex(P(8)); ScScore(r.pay);
            ImGui::TableSetColumnIndex(P(9)); if (r.delay < 0) ImGui::TextDisabled("—"); else ImGui::Text("%.0f", r.delay);
            ImGui::PopID();
        }
        g.End();
    }
    DrawPager(g.pager, "scrpg");
}

void DrawScoringScreen() {
    ImGui::SetWindowFontScale(1.3f); CellText("Αξιολόγηση"); ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(0, 24); ScLegend();
    ImGui::TextDisabled("Τι μας αποφέρει κέρδος και ποιος πληρώνει: πρώτα οι υπηρεσίες, μετά οι πελάτες, μετά οι συμβάσεις και τα πακέτα. Οι πολυκατοικίες που διαχειριζόμαστε είναι στη Διαχείριση.");
    if (ImGui::BeginTabBar("scoretabs")) {
        if (ImGui::BeginTabItem("Υπηρεσίες")) { ImGui::Spacing(); DrawProfitAnalysis(true); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Πελάτες", nullptr, g_scoringTab == 0 ? ImGuiTabItemFlags_SetSelected : 0)) { ImGui::Spacing(); DrawScoringClients(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Συμβάσεις & πακέτα")) {
            ImGui::Spacing();
            ImGui::BeginChild("##scpk", ImVec2(0, ImGui::GetContentRegionAvail().y * 0.55f)); DrawProfitAnalysis(false); ImGui::EndChild();
            SectionTitle("Πελάτες με συμβάσεις: πώς πληρώνουν"); DrawScoringContracts();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    g_scoringTab = -1; // Reset after use
}

// On a client's card: the category (its sign and its name), why, and the score. A managed building gets two: as a client of
// ours, and its management (the fund). All-time, the same rule as the Αξιολόγηση page.
void DrawProfileVerdicts(int userId) {
    struct V { bool any = false; ScVerdict v; double score = -1; std::string what; };
    struct Both { V client, manage; };
    static std::map<int, Cached<Both>> cache;
    const User u = g_app.conn->getUserById(userId);
    const Both& b = cache[userId].get(std::to_string((int)(ImGui::GetTime() / 5.0)), [&] {
        Both x;
        for (auto& r : g_app.conn->clientQuality(userId, "", "")) if (r.user_id == userId && r.chargesClient > 0) {
            const double pay = DataConn::QualityRow::OnTime(r.onTimeClient, r.dueClient);
            x.client.any = true; x.client.v = ClientVerdict(MoneySub(r.income, r.cost) < -0.005, pay, r.openClient);
            x.client.score = pay; x.client.what = "Ως πελάτης";
        }
        if (u.kind == "building" && u.client_building_id > 0 && g_app.conn->isBuildingManaged(u.client_building_id))
            for (auto& m : g_app.conn->manageScores("", "")) if (m.building_id == u.client_building_id) {
                x.manage.any = true; x.manage.v = FundVerdict(m); x.manage.what = "Διαχείριση (αποθεματικό)";
                double on = 0, due = 0; for (auto& q : g_app.conn->residentQuality("", "")) if (q.building_id == m.building_id) { on += q.onTime; due += q.due; }
                x.manage.score = DataConn::QualityRow::OnTime(on, due);
            }
        return x; });
    auto one = [](const V& v, const char* scoreWord) {
        ImGui::TextDisabled("%s:", v.what.c_str()); ImGui::SameLine();
        ScBadge(v.v.lv, ImGui::GetTextLineHeight() * 1.15f); ImGui::SameLine();
        ImGui::TextColored(ScColor(v.v.lv), "%s", kScName[v.v.lv]); ImGui::SameLine();
        ImGui::TextDisabled("· %s · %s", v.v.why.c_str(), scoreWord); ImGui::SameLine(0, 4); ScScore(v.score);
    };
    if (!b.client.any && !b.manage.any) { ImGui::TextDisabled("Τίποτα να αξιολογηθεί ακόμα."); return; }
    if (b.client.any) one(b.client, "βαθμός πληρωμής");
    if (b.manage.any) one(b.manage, "βαθμός πληρωμής ενοίκων");
}
