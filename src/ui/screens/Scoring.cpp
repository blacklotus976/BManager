// Αξιολόγηση: one plain table per tab: the name, its scores (src/Score.h) and a label.
#include "Ui.h"
#include "Score.h"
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
static ScVerdict ScJudge(bool loss, const char* lossWhy, double pay, double late) {
    ScVerdict v;
    if (loss) { v.lv = SC_BAD; v.why = lossWhy; }
    else if (pay >= 0 && pay < 40) { v.lv = SC_BAD; v.why = "Πληρώνει στην ώρα του σπάνια"; }
    else if (late > 0.005) { v.lv = SC_LATE; v.why = "Καθυστερεί " + Eur(late); }
    else { v.lv = SC_GOOD; v.why = "Εντάξει"; }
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
    ScBadge(v.lv); ImGui::SameLine(0, 4); ImGui::TextColored(ScColor(v.lv), "%s", ShowDate(v.why).c_str());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Κατηγορία: %s", kScName[v.lv]);
}

using ScoreRow = DataConn::ScoreRow;
struct ScRange { std::string from, to; };
static ScRange ScMonths(int n) {           // whole months: this one and the n - 1 before it
    const std::string t = CurrentDateString(); const int y = std::atoi(t.substr(0, 4).c_str()), m = std::atoi(t.substr(5, 2).c_str()), a = y * 12 + m - n;
    static const int dm[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; const int last = dm[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 1 : 0);
    char f[16], l[16]; std::snprintf(f, sizeof f, "%04d-%02d-01", a / 12, a % 12 + 1); std::snprintf(l, sizeof l, "%04d-%02d-%02d", y, m, last); return { f, l };
}
static ScRange g_scRange;                  // the page's period, the same for all its tabs
static void ScPickRange() {
    static int mode = 3; static ScRange own;
    static const int months[4] = { 1, 3, 6, 12 };
    ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Περίοδος:"); ImGui::SameLine(); ImGui::SetNextItemWidth(200);
    if (ImGui::Combo("##scperiod", &mode, "Αυτός ο μήνας\0Τελευταίοι 3 μήνες\0Τελευταίοι 6 μήνες\0Τελευταίος χρόνος\0Δικές μου ημερομηνίες\0") && mode == 4) own = g_scRange;      // starts from what was shown
    ImGui::SameLine();
    if (mode < 4) { g_scRange = ScMonths(months[mode]); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s – %s", DateGr(g_scRange.from).c_str(), DateGr(g_scRange.to).c_str()); return; }
    CellText("Από:"); ImGui::SameLine(); DatePicker("scfrom", own.from, ImVec2(0, 1)); ImGui::SameLine();
    CellText("Έως:"); ImGui::SameLine(); DatePicker("scto", own.to, ImVec2(0, 1));
    g_scRange = own; if (!own.from.empty() && !own.to.empty() && own.to < own.from) std::swap(g_scRange.from, g_scRange.to);
}
// charges made in the period; what a client owes counts from before it too
static const std::vector<ScoreRow>& ScRows(int by, const ScRange& r, bool card = false) {
    static Cached<std::vector<ScoreRow>> c[2][4];
    return c[card][by].get(r.from + "|" + r.to, [&] { return g_app.conn->scoreRows(by, r.from, r.to); });
}
static std::vector<DataConn::ManageScore> ScFunds(const ScRange& r) { return g_app.conn->manageScores(r.from.substr(0, 7), r.to.substr(0, 7)); }
static std::string ScNum(double v) { char b[16]; if (v < 0) return "—"; std::snprintf(b, sizeof b, "%.0f", v); return b; }
static void ScLabel(const ScVerdict& v) { ImGui::TextColored(ScColor(v.lv), "%s", ShowDate(v.why).c_str()); }

static ScVerdict ClientLabel(const ScoreRow& r) {
    const bool strong = r.profit >= 50, late = ToCents(r.late) > 0;
    if ((r.delay >= 0 && r.delay < 40) || (late && r.clear < 30)) return { SC_BAD, strong ? "Κερδοφόρος, αλλά κακοπληρωτής" : "Κακοπληρωτής" };
    if ((r.delay >= 0 && r.delay < 75) || (late && r.clear < 60)) return { SC_LATE, strong ? "Κερδοφόρος, αλλά αργεί" : "Αργεί να πληρώσει" };
    if (r.delay < 0 && ToCents(r.owed) > 0) return { SC_OWES, "Νέα χρέωση, νωρίς ακόμα" };
    return { SC_GOOD, strong ? "Πολύτιμος πελάτης" : "Καλός πελάτης" };
}
static ScVerdict EarnerLabel(const ScoreRow& r) {
    if (ToCents(r.kept) <= 0) return { SC_BAD, ToCents(r.kept) < 0 ? "Ζημιά" : "Χωρίς κέρδος ακόμα" };
    if (r.both >= 60) return { SC_GOOD, "Πολύ κερδοφόρο" };
    if (r.profit >= 60) return { SC_OWES, "Κερδοφόρο, αλλά σπάνιο" };
    if (r.often >= 60) return { SC_OWES, "Συχνό, με μικρό κέρδος" };
    if (r.both >= 35) return { SC_LATE, "Μέτριο" };
    return { SC_BAD, "Χαμηλό" };
}
// a building's fund, five scores: what is missing from it, how the months are paid without it, how fast it gets its money back,
// how rarely it is needed, how full it is (against an average month's expenses: one month 50, three months 75)
struct FundScores { double owing = -1, months = -1, back = -1, use = -1, level = -1; };
static FundScores FundScoresOf(const DataConn::ManageScore& m) {
    FundScores s; const int closed = m.bills - m.active;
    if (closed > 0) { s.owing = score::Clear(m.owedToDeposit, m.covered); s.use = 100.0 * (1.0 - std::min(1.0, (double)m.usedDeposit / closed)); }
    if (m.inTimeDue > 0.005) s.months = std::clamp(100.0 * m.inTime / m.inTimeDue, 0.0, 100.0);
    if (m.avgRefillDays >= 0) s.back = score::Days(m.avgRefillDays);
    const double month = m.bills > 0 ? m.cost / m.bills : 0; 
    if (ToCents(m.deposit) < 0) s.level = 0; else if (month > 0.005) s.level = score::Against(m.deposit, month); else if (ToCents(m.depositMin) > 0) s.level = score::Against(m.deposit, m.depositMin);
    return s;
}
ScVerdict FundVerdict(const DataConn::ManageScore& m) {
    if (ToCents(m.deposit) < 0) return { SC_BAD, "Αρνητικό αποθεματικό" };
    if (ToCents(m.depositMin) > 0 && ToCents(m.deposit) < ToCents(m.depositMin)) return { SC_BAD, "Κάτω από το όριο" };
    const FundScores s = FundScoresOf(m);
    if (s.owing < 0 && s.months < 0) return { SC_OWES, "Νωρίς ακόμα" };
    // the weakest score names it
    const std::pair<double, const char*> all[] = { { s.owing, "Χρωστάνε στο αποθεματικό" }, { s.back, "Αργούν να το γεμίσουν" }, { s.months, "Δεν πληρώνουν τα έξοδα στην ώρα τους" }, { s.use, "Το χρησιμοποιεί συχνά" }, { s.level, "Χαμηλό αποθεματικό" } };
    const std::pair<double, const char*>* low = nullptr; for (auto& x : all) if (x.first >= 0 && (!low || x.first < low->first)) low = &x;
    if (low->first < 25) return { SC_BAD, low->second };
    if (low->first < 50) return { SC_LATE, low->second };
    return { SC_GOOD, "Υγιές αποθεματικό" };
}

// one tab's table: the name, the scores, the label (last); the worst or the best first until a header is clicked
template <class Row, class Name, class Score, class Label, class Click>
static void ScTable(const char* id, const ListColDef* cols, int n, const std::vector<Row>& rows, Name name, Score sc, Label label, Click click) {
    if (rows.empty()) { ImGui::TextDisabled("Τίποτα να αξιολογηθεί ακόμα."); return; }
    static std::map<std::string, ListView> views; ListView& g = views[id];
    if (g.colShare.empty()) { g.colShare.assign((size_t)n, 160.0f); g.colShare.front() = 260.0f; g.colShare.back() = 280.0f; g.Numbers({}); }
    auto text = [&](const Row& r, int c) -> std::string { return c == 0 ? name(r) : c == n - 1 ? label(r).why : ScNum(sc(r, c)); };
    DrawMiniListN(id, g, cols, n, rows, text, [&](const Row& r, int c) { if (c == 0) CellText(name(r).c_str()); else if (c == n - 1) ScLabel(label(r)); else ScScore(sc(r, c)); }, click,
                  [](const Row&, int) -> double { return std::nan(""); });
}
static void DrawScoreClients(bool contracts) {
    static const ListColDef cols[5] = { LC("Πελάτης"), LC("Κέρδος"), LC("Οφειλές τώρα"), LC("Καθυστέρηση πληρωμών"), LC("Συμπέρασμα") };
    std::vector<ScoreRow> v = ScRows(contracts ? 1 : 0, g_scRange);
    std::stable_sort(v.begin(), v.end(), [](const ScoreRow& a, const ScoreRow& b) { const int x = ClientLabel(a).lv, y = ClientLabel(b).lv; return x != y ? x > y : a.clear < b.clear; });
    ScTable(contracts ? "score_client_contracts" : "score_client_services", cols, 5, v, [](const ScoreRow& r) { return r.name; },
        [](const ScoreRow& r, int c) { return c == 1 ? r.profit : c == 2 ? r.clear : r.delay; }, ClientLabel, [](const ScoreRow& r) { OpenUserProfile(r.id); });
}
static void DrawScoreEarners(bool contracts) {
    static const ListColDef cs[5] = { LC("Υπηρεσία"), LC("Κέρδος"), LC("Συχνότητα"), LC("Κέρδος και συχνότητα"), LC("Συμπέρασμα") }, ck[5] = { LC("Σύμβαση"), LC("Κέρδος"), LC("Συχνότητα"), LC("Κέρδος και συχνότητα"), LC("Συμπέρασμα") };
    std::vector<ScoreRow> v = ScRows(contracts ? 3 : 2, g_scRange);
    std::stable_sort(v.begin(), v.end(), [](const ScoreRow& a, const ScoreRow& b) { return a.both > b.both; });
    ScTable(contracts ? "score_contracts" : "score_services", contracts ? ck : cs, 5, v, [](const ScoreRow& r) { return r.name; },
        [](const ScoreRow& r, int c) { return c == 1 ? r.profit : c == 2 ? r.often : r.both; }, EarnerLabel, [](const ScoreRow&) {});
}
static void DrawScoreBuildings() {
    static Cached<std::vector<DataConn::ManageScore>> cache;
    const auto& rows = cache.get(g_scRange.from + "|" + g_scRange.to, [] { auto v = ScFunds(g_scRange);
        std::stable_sort(v.begin(), v.end(), [](const DataConn::ManageScore& a, const DataConn::ManageScore& b) { return FundVerdict(a).lv > FundVerdict(b).lv; }); return v; });
    static const ListColDef cols[7] = { LC("Πολυκατοικία"), LC("Οφειλές στο αποθεματικό"), LC("Πληρωμή εξόδων μήνα"), LC("Επιστροφή στο αποθεματικό"), LC("Χρήση αποθεματικού"), LC("Ύψος αποθεματικού"), LC("Συμπέρασμα") };
    ScTable("score_buildings", cols, 7, rows, [](const DataConn::ManageScore& m) { return m.address; },
        [](const DataConn::ManageScore& m, int c) { const FundScores s = FundScoresOf(m); return c == 1 ? s.owing : c == 2 ? s.months : c == 3 ? s.back : c == 4 ? s.use : s.level; },
        FundVerdict, [](const DataConn::ManageScore& m) { OpenManagedBuilding(m.building_id); });
}

void DrawScoringScreen() {
    ScPickRange();
    if (!ImGui::BeginTabBar("scoretabs")) return;
    if (ImGui::BeginTabItem("Πελάτες")) {
        if (ImGui::BeginTabBar("scoreclients")) {
            if (ImGui::BeginTabItem("Υπηρεσίες##c")) { DrawScoreClients(false); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Συμβάσεις##c")) { DrawScoreClients(true); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Υπηρεσίες")) { DrawScoreEarners(false); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem("Συμβάσεις")) { DrawScoreEarners(true); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem("Πολυκατοικίες")) { DrawScoreBuildings(); ImGui::EndTabItem(); }
    ImGui::EndTabBar();
}

// On a client's card: the same scores and label as his row on the page (and a managed building's fund label)
void DrawProfileVerdicts(int userId) {      // always the last year
    bool any = false; const ScRange year = ScMonths(12);
    for (int by = 0; by < 2; by++) for (auto& r : ScRows(by, year, true)) if (r.id == userId) {
        any = true; ImGui::TextDisabled(by ? "Συμβάσεις:" : "Υπηρεσίες:"); ImGui::SameLine(120.0f); ScLabel(ClientLabel(r));
        for (auto& [w, v] : { std::pair<const char*, double>{ "κέρδος", r.profit }, { "οφειλές τώρα", r.clear }, { "καθυστέρηση", r.delay } }) { ImGui::SameLine(0, 18); ImGui::TextDisabled("%s", w); ImGui::SameLine(0, 5); ScScore(v); }
    }
    static std::map<int, Cached<std::vector<DataConn::ManageScore>>> funds;
    for (auto& m : funds[userId].get("", [&] { std::vector<DataConn::ManageScore> v; const User u = g_app.conn->getUserById(userId);
            if (u.kind == "building" && u.client_building_id > 0 && g_app.conn->isBuildingManaged(u.client_building_id)) for (auto& x : ScFunds(year)) if (x.building_id == u.client_building_id) v.push_back(x);
            return v; })) { any = true; ImGui::TextDisabled("Αποθεματικό:"); ImGui::SameLine(120.0f); ScLabel(FundVerdict(m)); }
    if (!any) ImGui::TextDisabled("Τίποτα να αξιολογηθεί ακόμα.");
}
