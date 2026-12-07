// The list module: every table of the app that shows a list (ListView.h says how a screen uses it).
#include "Ui.h"

// =====================================================================================================================
// paging, sorting, rows
// =====================================================================================================================
// [<]  Σελίδα X / Y  (a–b από N)  [>]   |  N ανά σελίδα       (true when the page changed, so the caller can query again)
bool DrawPager(Pager& p, const char* id) {
    bool changed = false;
    ImGui::PushID(id);
    ImGui::Separator();

    if (!p.HasPrev()) ImGui::BeginDisabled();
    if (ImGui::ArrowButton("##prev", ImGuiDir_Left)) { p.Prev(); changed = true; }
    if (!p.HasPrev()) ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::Text("Σελίδα %d / %d   (%d-%d από %d)",
                p.CurrentPage(), p.TotalPages(),
                p.ShowingFrom(), p.ShowingTo(), p.total);

    ImGui::SameLine();
    if (!p.HasNext()) ImGui::BeginDisabled();
    if (ImGui::ArrowButton("##next", ImGuiDir_Right)) { p.Next(); changed = true; }
    if (!p.HasNext()) ImGui::EndDisabled();

    if (p.autoFit) { ImGui::PopID(); return changed; }
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    CellText("Ανά σελίδα:");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90);
    static const char* kSizes[] = { "10", "20", "50", "100", "200" };
    static const int   kSizeVals[] = { 10, 20, 50, 100, 200 };
    int curIdx = 1;
    for (int i = 0; i < 5; i++) if (kSizeVals[i] == p.pageSize) curIdx = i;
    if (ImGui::Combo("##pagesize", &curIdx, kSizes, 5)) {
        p.pageSize = kSizeVals[curIdx];
        p.Reset();
        changed = true;
    }

    ImGui::PopID();
    return changed;
}

// Click on a column's ▲/▼: a plain click sorts by THAT column alone (so the view always changes, whatever was sorted
// before); the same arrow again clears it. With Shift held the column is added as a further key, like a spreadsheet's
// "then by" (the same arrow again removes it, the other arrow switches its direction).
static void SortToggle(ColSort& st, int col, bool asc, bool add = false) {
    if (!add) {
        bool same = st.keys.size() == 1 && st.keys[0].first == col && st.keys[0].second == asc;
        st.keys.clear();
        if (!same) st.keys.push_back({ col, asc });
        return;
    }
    for (size_t i = 0; i < st.keys.size(); i++) {
        if (st.keys[i].first != col) continue;
        if (st.keys[i].second == asc) st.keys.erase(st.keys.begin() + i);
        else st.keys[i].second = asc;
        return;
    }
    st.keys.push_back({ col, asc });
}
SortSpec MapSort(const SortSpec& s, std::initializer_list<std::pair<int, int>> map) {
    SortSpec out;
    for (auto& k : s) for (auto& m : map) if (m.first == k.first) out.push_back({ m.second, k.second });
    return out;
}
std::string SortKeyStr(const SortSpec& s) {
    std::string r; for (auto& k : s) r += std::to_string(k.first) + (k.second ? "a" : "d") + ","; return r;
}
int CmpText(const std::string& a, const std::string& b) { return Cmp3(FoldGreek(a), FoldGreek(b)); }
// "1.234,56 €", "-12", "45%": the number in a cell, so lists sort by value and not by the text
static bool ListNumber(const std::string& t, double& out) {
    std::string n; for (size_t i = 0; i < t.size(); i++) { unsigned char ch = t[i];
        if (ch == '.') continue; if (ch == ',') { n += '.'; continue; } if (ch == '-' || (ch >= '0' && ch <= '9')) { n += (char)ch; continue; }
        if (ch == ' ' || ch == '%') continue; if (t.compare(i, 3, "€") == 0) { i += 2; continue; } if (t.compare(i, 3, "−") == 0) { n += '-'; i += 2; continue; } if (t[i] == '+') continue; return false; }
    if (n.empty() || n == "-") return false;
    out = std::atof(n.c_str()); return true;
}
// "07/11/2026", "2026-11-07", "2026-11" (and with a time after it) as a number that sorts in time order, or -1
static long long ShownDateKey(const std::string& t) {
    int d = 0, m = 0, y = 0, hh = 0, mm = 0, ss = 0;
    if (t.size() == 10 && t[2] == '/' && t[5] == '/' && std::sscanf(t.c_str(), "%d/%d/%d", &d, &m, &y) == 3) return (y * 10000LL + m * 100 + d) * 1000000LL;
    if (t.size() >= 10 && t[2] == '.' && t[5] == '.' && std::sscanf(t.c_str(), "%d.%d.%d", &d, &m, &y) == 3 && y >= 1900) {
        if (t.size() >= 16) std::sscanf(t.c_str() + 11, "%d:%d", &hh, &mm);
        return (y * 10000LL + m * 100 + d) * 1000000LL + hh * 10000 + mm * 100;
    }
    if (t.size() == 7 && t[2] == '.' && std::sscanf(t.c_str(), "%d.%d", &m, &y) == 2 && y >= 1900) return (y * 10000LL + m * 100) * 1000000LL;
    if (t.size() >= 10 && t[4] == '-' && t[7] == '-' && std::sscanf(t.c_str(), "%d-%d-%d", &y, &m, &d) == 3) {
        if (t.size() >= 19) std::sscanf(t.c_str() + 11, "%d:%d:%d", &hh, &mm, &ss);
        return (y * 10000LL + m * 100 + d) * 1000000LL + hh * 10000 + mm * 100 + ss;
    }
    if (t.size() == 7 && t[4] == '-' && std::sscanf(t.c_str(), "%d-%d", &y, &m) == 2) return (y * 10000LL + m * 100) * 1000000LL;
    return -1;
}
int CmpShown(const std::string& x, const std::string& y) {
    const long long dx = ShownDateKey(x), dy = ShownDateKey(y);
    if (dx >= 0 && dy >= 0) return Cmp3(dx, dy);
    double nx = 0, ny = 0; if (ListNumber(x, nx) && ListNumber(y, ny)) return Cmp3(nx, ny);
    return CmpText(x, y);
}
ImGuiID RowSelectable(const char* label) {
    ImGui::Selectable(label, false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);
    return ImGui::GetItemID();
}
// Evaluate AFTER the row's buttons were submitted, so a double click on a button does not also open the row.
bool RowClick(const char* id) {
    const ImVec2 at = ImGui::GetCursorPos();          // the cell's own content is drawn over it, from the same spot
    const bool c = ImGui::Selectable(id, false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);
    ImGui::SetCursorPos(at);
    return c;
}
bool RowDoubleClicked(ImGuiID rowId) {
    return rowId != 0 && ImGui::IsMouseDoubleClicked(0) && ImGui::GetCurrentContext()->HoveredId == rowId;
}
std::string ListNum(double d) { if (d < 0) return ""; char b[32]; std::snprintf(b, sizeof(b), "%.0f", d); return b; }
std::string ListFilterKey(const ListView& g) {
    std::string k = g.q;
    for (auto& [col, vals] : g.cf.in) { k += "|i" + std::to_string(col); for (auto& v : vals) k += "," + v; }
    for (auto& [col, t] : g.cf.text) k += "|t" + std::to_string(col) + "," + t;
    return k;
}
void ListView::DrawClearFilters() {
    if (!Filtered()) return;
    ImGui::PushID(this);
    if (ImGui::SmallButton("Καθαρισμός φίλτρων στηλών")) ClearFilters();
    ImGui::PopID();
}
// a receipt / partner-document column (hidden while BM_RECEIPTS is off)
bool ListIsDocCol(const char* name) {
    const std::string nm = FoldGreek(name);
    return nm.find(FoldGreek("αποδειξ")) != std::string::npos || nm.find(FoldGreek("τιμολογ")) != std::string::npos || nm.find(FoldGreek("παραστατικ")) != std::string::npos;
}

// =====================================================================================================================
// the column order of every list, remembered between runs
// Each list has an id (the first argument of Begin). Its columns, in the order on screen, are written by NAME to
// columns.ini next to the database, one line per list:   clients = DB ID | ΚΩΔ | ΤΥΠΟΣ | ...
// By name, so a column added in a later version (or a list whose columns change) never scrambles a saved order: names that
// no longer exist are skipped and new columns keep their default place. Columns that cannot be moved (the actions) stay put.
// =====================================================================================================================
static std::map<std::string, std::string> g_colSaved;       // list id -> "name | name | ..."
static std::string g_colPath; static bool g_colDirty = false;
static std::string ColKey(const ListColDef* defs, int l) {        // a column's name in the file (empty / repeated names made unique)
    std::string nm = defs[l].name[0] ? defs[l].name : "#" + std::to_string(l);
    int seen = 0; for (int k = 0; k < l; k++) if (std::string(defs[k].name[0] ? defs[k].name : "#" + std::to_string(k)) == nm) seen++;
    return seen ? nm + " (" + std::to_string(seen + 1) + ")" : nm;
}
static std::string ColLine(const std::vector<int>& order, const ListColDef* defs) {
    std::string s; for (int l : order) s += (s.empty() ? "" : " | ") + ColKey(defs, l); return s;
}
static void ColApply(const std::string& line, std::vector<int>& order, const ListColDef* defs) {
    const int n = (int)order.size();
    std::vector<std::string> names; { size_t a = 0; while (a <= line.size()) { size_t b = line.find(" | ", a); if (b == std::string::npos) b = line.size();
        names.push_back(line.substr(a, b - a)); a = b + 3; } }
    std::vector<int> movable; std::vector<char> used(n, 0);
    for (auto& nm : names) for (int l = 0; l < n; l++) if (!used[l] && defs[l].arrows && ColKey(defs, l) == nm) { movable.push_back(l); used[l] = 1; break; }
    for (int pos = 0; pos < n; pos++) {                                      // a column the file does not know: after the one before it in the list's own order
        const int l = order[pos]; if (used[l] || !defs[l].arrows) continue;
        int at = 0;
        for (int k = pos - 1; k >= 0; k--) { auto it = std::find(movable.begin(), movable.end(), order[k]); if (it != movable.end()) { at = (int)(it - movable.begin()) + 1; break; } }
        movable.insert(movable.begin() + at, l); used[l] = 1;
    }
    std::vector<int> out = order; size_t mi = 0;
    for (int pos = 0; pos < n; pos++) if (defs[order[pos]].arrows) out[pos] = movable[mi++];  // fixed columns (actions) stay where the list puts them
    order = out;
}
void ColLoad(const std::string& path) {
    g_colPath = path; g_colSaved.clear();
    std::ifstream f(std::filesystem::u8path(path)); std::string line;
    while (std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find(" = "); if (eq == std::string::npos) continue;
        g_colSaved[line.substr(0, eq)] = line.substr(eq + 3);
    }
}
void ColSaveIfChanged() {
    if (!g_colDirty || g_colPath.empty()) return;
    std::ofstream f(std::filesystem::u8path(g_colPath), std::ios::trunc);
    if (!f.is_open()) return;
    f << "# Η σειρά των στηλών κάθε λίστας (γράφεται μόνο του όταν σύρετε μια στήλη).\n"
         "# Μία γραμμή ανά λίστα:  όνομα λίστας = στήλη | στήλη | ...   Σβήστε μια γραμμή για να γυρίσει η λίστα στην αρχική σειρά.\n";
    for (auto& [id, v] : g_colSaved) f << id << " = " << v << "\n";
    g_colDirty = false;
}
// per list on screen: the order it had last frame (so a change made here is written, and one made in another copy of the list is taken)
static void ColRemember(const std::string& listId, std::vector<int>& order, const ListColDef* defs) {
    static std::map<const void*, std::pair<std::string, std::string>> seen;      // &order -> (list id, its line last frame)
    auto it = seen.find(&order);
    if (it == seen.end() || it->second.first != listId) {                          // first time: take the saved order
        if (auto sv = g_colSaved.find(listId); sv != g_colSaved.end()) ColApply(sv->second, order, defs);
        const std::string now = ColLine(order, defs);
        if (!g_colSaved.count(listId)) { g_colSaved[listId] = now; g_colDirty = true; }      // every list is in the file
        seen[&order] = { listId, now };
        return;
    }
    const std::string now = ColLine(order, defs);
    std::string& last = it->second.second;
    std::string& saved = g_colSaved[listId];
    if (now != last) { saved = now; last = now; g_colDirty = true; }                 // moved here: write it down
    else if (saved != now) { ColApply(saved, order, defs); last = ColLine(order, defs); }   // moved in another copy of this list
}
void ListView::Remember() { ColRemember(id_, order, defs_); }

// =====================================================================================================================
// the sums (Σ): Όχι -> Όλα -> Κάθετα -> Οριζόντια. Vertical: a «Σύνολο» row under the rows with each number column's sum.
// Horizontal: a «Σύνολο γραμμής» column with each row's sum of its number columns (signed, maybe in two parts). Only the
// columns a list declares (Numbers) are summed, from the rows' own typed values (never read back from the text on screen);
// «Όλες οι σελίδες»: the column sums count every row of the list (the database's SUM when the list can ask it).
// The columns' widths come from the rows' own text (measured once per page / data change, never from last frame's sizes,
// so nothing creeps or shakes); they fill the table, and when they do not fit the letters get smaller (down to 75%).
// =====================================================================================================================
struct ListView::Table {
    ImGuiID id = 0;
    // drawing state of this frame
    bool horiz = false, vert = false, pushedFont = false, inData = false, menuClick = false;
    int extraCol = -1, dataRow = -1;
    float fontScale = 1.0f, baseFont = 0.0f;
    bool noRowSums = false; int mismatch = 0;
    std::vector<char> enabled;                                             // per place: is the column shown
    std::map<int, float> manual;                                           // widths set by hand (per logical column)
    std::pair<std::string, std::vector<float>> seenAuto;                   // the widest the button columns have been
    // measured: the widest text per logical column (base font), the sums
    std::string key;
    std::vector<float> need;
    std::vector<char> num, money, ints;                                    // per logical column: summed? € ? whole numbers?
    std::vector<double> colSum; std::vector<std::array<double, 2>> rowSum; size_t pageRows = 0;
    std::array<double, 2> grand{ 0, 0 }; int parts = 1; bool anyNum = false;
    // the Excel question
    bool askAll = true, askKeep = true, askSums = false;
    // row numbers: the strip's width (0 = off), the numbers of this page's rows, and the default order's numbers by row text
    float gutter = 0.0f, idxTop = 0.0f; bool indented = false;
    std::vector<int> pageNums; std::map<std::string, std::vector<int>> defaultNums;
};
ListView::Idx& ListView::IdxOf(const std::string& listId) { static std::map<std::string, Idx> s; return s[listId]; }

// one number in the strip left of the table, on the current row (right-aligned, clipped to what the table shows)
static void ListIdxCell(const ListView::Table& tb, const char* text, bool header) {
    ImGuiTable* t = ImGui::GetCurrentTable();
    if (!t || tb.gutter <= 0.0f) return;
    const float x1 = t->OuterRect.Min.x - 6.0f, x0 = t->OuterRect.Min.x - tb.gutter;
    const float top = header ? t->OuterRect.Min.y : std::max(t->InnerClipRect.Min.y, tb.idxTop);
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float y = t->RowPosY1 + ImGui::GetStyle().CellPadding.y;
    ImDrawList* dl = t->OuterWindow->DrawList;
    dl->PushClipRect(ImVec2(x0, top), ImVec2(x1 + 6.0f, t->InnerClipRect.Max.y), false);
    dl->AddText(ImVec2(x1 - ts.x, y), ImGui::GetColorU32(header ? ImGuiCol_Text : ImGuiCol_TextDisabled), text);
    dl->PopClipRect();
}
ListView::Sums& ListView::SumsOf(const std::string& listId) { static std::map<std::string, Sums> s; return s[listId]; }
bool ListView::SumRowShown() const { const Sums& s = SumsOf(id_); return s.mode == 1 || s.mode == 2; }
void ListView::Numbers(std::initializer_list<ListNumCol> cols) { if (numsSet_) return; nums_ = cols; numsSet_ = true; }
void ListView::RowParts(std::initializer_list<const char*> names) { if (partsSet_) return; for (auto* n : names) parts_.push_back(n); partsSet_ = true; }
int ListView::PartsN() const { return parts_.size() >= 2 ? 2 : 1; }
std::string ListView::RowHeader() const {
    if (parts_.empty()) return "Σύνολο γραμμής";
    std::string h = "Σ "; for (size_t i = 0; i < parts_.size(); i++) { if (i) h += " | "; h += parts_[i]; } return h;
}
static int ListPartOf(int row) { return std::min(1, std::abs(row) - 1); }
static double ListSignOf(int row) { return row < 0 ? -1.0 : 1.0; }
std::vector<double> ListDbSums(std::initializer_list<std::pair<int, double>> kv) {
    int n = 0; for (auto& [c, v] : kv) n = std::max(n, c + 1);
    std::vector<double> out(n, std::nan("")); for (auto& [c, v] : kv) out[c] = v; return out;
}
// a cell shown as text -> its number (the same reading as the Excel export); false for anything that is not a number
static bool ListCellNumber(const std::string& t, double& v, bool& money, bool& whole) {
    if (t.empty() || t == "—" || t == "-") return false;
    xlsx::Cell c; if (!xlsx::ParseShown(t, c) || !c.isNum || c.style == xlsx::Date) return false;
    if (t.find('%') != std::string::npos) return false;
    v = c.num; money = t.find("\xE2\x82\xAC") != std::string::npos; whole = std::fabs(v - std::round(v)) < 1e-9 && t.find(',') == std::string::npos;
    return true;
}
static std::string ListSumText(double v, bool money, bool whole) {
    if (money) return Eur(v);
    char b[48]; if (whole) std::snprintf(b, sizeof b, "%.0f", v); else { std::snprintf(b, sizeof b, "%.2f", v); for (char* q = b; *q; q++) if (*q == '.') *q = ','; }
    return b;
}
static std::string ListPartsText(const std::array<double, 2>& v, int parts, bool money, bool whole) {
    return parts > 1 ? ListSumText(v[0], money, whole) + " | " + ListSumText(v[1], money, whole) : ListSumText(v[0], money, whole);
}
static const ImVec4 kSumCol(0.95f, 0.80f, 0.35f, 1.0f);
// the list table's font now, as a share of its normal size (the app's own UI scale is not part of it)
static float ListFontNow(const ListView::Table& t) {
    const float base = t.baseFont > 0.0f ? t.baseFont : ImGui::GetFontSize();
    return std::max(0.5f, ImGui::GetFontSize() / base);
}
// Width a list column needs so its name and its header buttons (sort up, sort down, filter) are never squashed.
static float ListColNeed(const ListColDef& d) {
    float name = ImGui::CalcTextSize(d.name).x + 4.0f;
    float arrows = d.arrows ? 3.0f * (ImGui::CalcTextSize("▲").x + 8.0f) + 6.0f : 0.0f;
    return std::max(name, arrows) + ImGui::GetStyle().CellPadding.x * 2.0f + 6.0f;
}

// ---- the «⋯» menu: Excel, the sums and which pages they count ----------------------------------------------------------
static const char* const kSumModeMenu[4] = { "Όχι", "Όλα (γραμμή κάτω και στήλη δεξιά)", "Μόνο κάθετα (γραμμή «Σύνολο» κάτω)", "Μόνο οριζόντια (στήλη «Σύνολο γραμμής» δεξιά)" };
// the list's button above its right end: says what it holds (Excel and the sums), lit blue while the sums are on
static const char* const kListMenuText = "Excel · Σ";
static float ListMenuW() { return ImGui::CalcTextSize(kListMenuText).x * 0.9f + ImGui::GetFrameHeight() * 1.2f; }
static bool ListMenuButton(const char* id, bool sums) {
    const float h = ImGui::GetFrameHeight() * 0.82f, w = ListMenuW();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), sums ? (hov ? IM_COL32(70, 120, 190, 255) : IM_COL32(55, 100, 165, 245)) : (hov ? IM_COL32(60, 68, 88, 255) : IM_COL32(44, 50, 66, 235)), 4.0f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), sums ? IM_COL32(130, 180, 255, 200) : IM_COL32(110, 120, 145, 150), 4.0f);
    const float fs = ImGui::GetFontSize() * 0.9f;
    const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, kListMenuText);
    const float tri = h * 0.16f, tx = p.x + (w - ts.x - tri * 3.0f) * 0.5f;
    dl->AddText(ImGui::GetFont(), fs, ImVec2(tx, p.y + (h - ts.y) * 0.5f), IM_COL32(230, 237, 248, 255), kListMenuText);
    const ImVec2 tc(tx + ts.x + tri * 2.0f, p.y + h * 0.5f);                   // ▾: it opens a menu
    dl->AddTriangleFilled(ImVec2(tc.x - tri, tc.y - tri * 0.5f), ImVec2(tc.x + tri, tc.y - tri * 0.5f), ImVec2(tc.x, tc.y + tri * 0.7f), IM_COL32(230, 237, 248, 255));
    if (hov) ImGui::SetTooltip("Εξαγωγή της λίστας σε Excel, και τα αθροίσματα (Σ): κάτω από τις στήλες, στο τέλος κάθε γραμμής,\nμόνο της σελίδας ή όλων των σελίδων");
    return pressed;
}
// the menu itself (opened with OpenPopup("##listmenu") in the same ID scope); true when «Εξαγωγή σε Excel» was chosen
static bool ListMenuPopup(const std::string& listId, bool hasNumbers, std::map<ImGuiID, std::shared_ptr<ListView::Table>>& tables) {
    bool excel = false;
    if (!ImGui::BeginPopup("##listmenu")) return false;
    if (ImGui::MenuItem("Εξαγωγή σε Excel…")) excel = true;
    ListView::Sums& st = ListView::SumsOf(listId);
    ImGui::Separator();
    ImGui::TextDisabled("Αθροίσματα (Σ) των στηλών με αριθμούς");
    for (int k = 0; k < 4; k++) if (ImGui::RadioButton(kSumModeMenu[k], st.mode == k)) {
        st.mode = k; for (auto& [tid, t] : tables) { t->noRowSums = false; t->mismatch = 0; } }
    ImGui::Separator();
    const bool off = st.mode == 0 || st.mode == 3;
    if (off) ImGui::BeginDisabled();
    ImGui::Checkbox("Και οι σελίδες που δεν φαίνονται", &st.allPages);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Το «Σύνολο» κάτω μετράει όλες τις σελίδες της λίστας (με τα φίλτρα της), όχι μόνο αυτή που φαίνεται");
    if (off) ImGui::EndDisabled();
    if (!hasNumbers) ImGui::TextDisabled("(αυτή η λίστα δεν έχει στήλες με ποσά)");
    ImGui::Separator();
    ListView::Idx& ix = ListView::IdxOf(listId);
    ImGui::Checkbox("Αρίθμηση γραμμών (#)", &ix.on);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Μια στήλη με τον αριθμό κάθε γραμμής, πάντα πρώτη (δεν μετακινείται)");
    if (!ix.on) ImGui::BeginDisabled();
    if (ImGui::RadioButton("Οι αριθμοί μένουν 1, 2, 3… από πάνω προς τα κάτω", !ix.follow)) ix.follow = false;
    if (ImGui::RadioButton("Οι αριθμοί αλλάζουν με την ταξινόμηση (ακολουθούν τις γραμμές)", ix.follow)) ix.follow = true;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Κάθε γραμμή κρατά τον αριθμό που έχει στη λίστα χωρίς ταξινόμηση");
    if (!ix.on) ImGui::EndDisabled();
    ImGui::Separator();
    if (ImGui::Button("Κλείσιμο##listmenu")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return excel;
}

// ---- a column's filter: search, tick the distinct values, or keep only rows containing the text --------------------------
static void ColFilterPopup(int col, const char* name, DataConn::ColFilters& cf, Pager& pager,
                           const std::function<std::vector<std::pair<std::string, int>>(int, const std::string&)>& values) {
    static char search[128] = "";
    if (ImGui::IsWindowAppearing()) { search[0] = 0; ImGui::SetKeyboardFocusHere(); }
    ImGui::TextDisabled("%s", name);
    ImGui::SetNextItemWidth(280); ImGui::InputTextWithHint("##cfq", "Αναζήτηση τιμής...", search, sizeof(search));
    if (ImGui::SmallButton("Μόνο όσα περιέχουν το κείμενο") && search[0]) { cf.text[col] = search; cf.in.erase(col); pager.Reset(); }
    ImGui::SameLine();
    if (ImGui::SmallButton("Καθαρισμός")) { cf.in.erase(col); cf.text.erase(col); pager.Reset(); }
    if (cf.text.count(col) && !cf.text[col].empty()) ImGui::TextColored(ImVec4(0.35f, 0.80f, 1.0f, 1.0f), "περιέχει: %s", cf.text[col].c_str());
    ImGui::Separator();
    auto vals = values(col, search);
    ImGui::BeginChild("##cfvals", ImVec2(380, 260));
    for (auto& [v, n] : vals) {
        auto& sel = cf.in[col];
        bool on = sel.count(v) > 0;
        std::string label = (v.empty() ? std::string("(κενό)") : v) + "  (" + std::to_string(n) + ")##" + v;
        if (ImGui::Checkbox(label.c_str(), &on)) { if (on) sel.insert(v); else sel.erase(v); pager.Reset(); }
    }
    if (vals.empty()) ImGui::TextDisabled("Καμία τιμή.");
    ImGui::EndChild();
    if (cf.in.count(col) && cf.in[col].empty()) cf.in.erase(col);
}

// =====================================================================================================================
// drawing a list
// =====================================================================================================================
int ListView::Pos(int logical) const {
    for (int d = 0; d < (int)order.size(); d++) if (order[d] == logical) return d;
    return 0;
}

bool ListView::Begin(const std::string& listId, const char* tableId, const ListColDef* cols, int ncols, ImGuiTableFlags flags, const ImVec2& size) {
    id_ = listId; defs_ = cols; n_ = ncols;
    if ((int)order.size() != ncols) { order.clear(); for (int i = 0; i < ncols; i++) order.push_back(i); }
    Remember();
    const ImGuiID tid = ImGui::GetID(tableId);
    std::shared_ptr<Table>& tp = tables_[tid];
    if (!tp) tp = std::make_shared<Table>();
    Table& t = *tp; t.id = tid; cur_ = nullptr;
    // the list's own top row: empty, only the «⋯» at its right end (Excel, sums). It belongs to the table: its height comes
    // out of the table's own (a table given a height keeps its total), so nothing below moves and nothing overlaps the columns
    ImVec2 osz = size;
    {   const float bh = ImGui::GetFrameHeight() * 0.82f, gap = ImGui::GetStyle().ItemSpacing.y;
        const float x0 = ImGui::GetCursorPosX(), availW = size.x > 0.0f ? size.x : ImGui::GetContentRegionAvail().x + (size.x < 0.0f ? size.x : 0.0f);
        ImGui::PushID(tableId);
        ImGui::SetCursorPosX(x0 + std::max(0.0f, availW - ListMenuW()));
        t.menuClick = ListMenuButton("##excel", SumsOf(id_).mode != 0);
        ImGui::PopID();
        ImGui::SetCursorPosX(x0);
        if (osz.y > 0.0f) osz.y = std::max(bh * 3.0f, osz.y - bh - gap);
    }
    {   const Idx& ix = IdxOf(id_);       // the row numbers' strip: the table moves right by its width
        t.gutter = ix.on ? ImGui::CalcTextSize("00000").x + 10.0f : 0.0f;
        t.indented = t.gutter > 0.0f;
        if (t.indented) { ImGui::Indent(t.gutter); if (osz.x > 0.0f) osz.x = std::max(50.0f, osz.x - t.gutter); }
    }
    const Sums& st = SumsOf(id_);
    bool hasRow = false; for (auto& nc : nums_) if (nc.row) hasRow = true;
    t.vert = st.mode == 1 || st.mode == 2;
    t.horiz = (st.mode == 1 || st.mode == 3) && hasRow && !t.noRowSums;
    t.extraCol = -1; t.dataRow = -1; t.inData = false; t.pushedFont = false;
    flags &= ~ImGuiTableFlags_ScrollX;                                   // a list fits the screen: no sideways scrolling
    if (!ImGui::BeginTable(tableId, ncols + (t.horiz ? 1 : 0), flags, osz)) {
        // not shown: still answer the menu (it lives outside the table)
        if (t.indented) { ImGui::Unindent(t.gutter); t.indented = false; }
        Ended(t, ImRect(ImGui::GetCursorScreenPos(), ImGui::GetCursorScreenPos()));
        data = ListData{};
        return false;
    }
    cur_ = &t;
    t.baseFont = ImGui::GetFontSize();                                   // the normal size here (with the app's UI scale)
#if IMGUI_VERSION_NUM >= 19200
    if (t.fontScale < 0.995f) { ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * t.fontScale); t.pushedFont = true; }
#else
    if (t.fontScale < 0.995f) { ImGui::SetWindowFontScale(t.fontScale); t.pushedFont = true; }   // ImGui 1.91
#endif
    if (flags & (ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX)) ImGui::TableSetupScrollFreeze(freezeCols, (flags & ImGuiTableFlags_ScrollY) ? 1 : 0);
    SetupColumns(t);
    HeaderRow(t);
    t.inData = true; t.dataRow = -1;
    return true;
}

// The widths, worked out BEFORE the columns are set up (so even the first frame of a table that comes back is right): from
// the rows' own text (measured), never from last frame's sizes; they fill the table; when they do not fit, the font gets
// smaller (to 75%) and every column shrinks alike, never below its own header.
void ListView::SetupColumns(Table& tb) {
    ImGuiTable* t = ImGui::GetCurrentTable();
    const int n = n_;
    const ListColDef* defs = defs_;
    std::vector<float> fin(n, -1.0f);                       // the width of each place (display order), -1 = let it be
    const std::string sumHdr = RowHeader();
    const float sumColW = std::max(ImGui::CalcTextSize(sumHdr.c_str()).x, ImGui::CalcTextSize(PartsN() > 1 ? "-00.000,00 € | 00.000,00 €" : "").x) + ImGui::GetStyle().CellPadding.x * 2.0f + 14.0f;
    const bool horiz = tb.horiz && t->ColumnsCount == n + 1;
    if (t) {
        const float kMaxCol = 420.0f, pad = ImGui::GetStyle().CellPadding.x * 2.0f + 1.0f;
        const float fs = ListFontNow(tb);                                    // this frame's font: sizes below are at 100%
        float avail = t->OuterRect.GetWidth() - ((t->Flags & ImGuiTableFlags_ScrollY) && t->InnerWindow && t->InnerWindow->ScrollbarY ? ImGui::GetStyle().ScrollbarSize : 0.0f) - 4.0f - (horiz ? sumColW + pad : 0.0f);
        auto& man = tb.manual;                                               // a width set by hand stays
        if (t->LastResizedColumn >= 0 && t->LastResizedColumn < n) man[order[t->LastResizedColumn]] = t->Columns[t->LastResizedColumn].WidthRequest;
        // a column of buttons (no header arrows): the widest its buttons have been since the data changed (buttons do not stretch
        // with their column, so this never creeps); a text column without measured rows: only its header
        auto& sa = tb.seenAuto;
        {   const std::string k = std::to_string(g_app.conn->dataVersion()) + "|" + std::to_string(n);
            if (sa.first != k) { sa.first = k; sa.second.assign(n, 0.0f); }
            for (int d = 0; d < n && d < t->ColumnsCount; d++)
                if (!defs[order[d]].arrows) sa.second[d] = std::max(sa.second[d], std::min(t->Columns[d].WidthAuto / fs, 600.0f)); }
        float sum = 0.0f; std::vector<float> w(n, 0.0f), hdr(n, 0.0f);
        for (int d = 0; d < n && d < t->ColumnsCount; d++) {
            if (!t->Columns[d].IsEnabled) continue;
            avail -= pad;
            const int l = order[d];
            if (auto it = man.find(l); it != man.end()) { w[d] = -it->second; avail -= it->second; continue; }
            const ListColDef& def = defs[l];
            hdr[d] = (ListColNeed(def) - pad) / fs;                                                  // the header, at 100%
            const float text = def.arrows && l < (int)tb.need.size() && tb.need[l] > 0.0f ? tb.need[l] : sa.second[d];
            w[d] = std::max(hdr[d], std::min(text + 6.0f, kMaxCol));
            sum += w[d];
        }
        float scale = 1.0f, font = 1.0f;
        if (sum > 0.0f) { scale = avail / sum; if (scale < 1.0f) font = std::max(0.75f, scale); }
        if (std::fabs(tb.fontScale - font) > 0.02f) tb.fontScale = std::floor(font * 50.0f) / 50.0f;      // steps of 2%: no shaking
        const float f2 = tb.fontScale;
        for (int d = 0; d < n; d++) fin[d] = w[d] > 0.0f ? std::floor(std::max(w[d] * scale, hdr[d] * f2)) : w[d] < 0.0f ? -w[d] : -1.0f;
        {   // the pixels lost to rounding go to the last column, so the columns end exactly at the table's edge (no empty strip)
            float used = 0.0f; int lastD = -1; for (int d = 0; d < n; d++) if (w[d] > 0.0f) { used += fin[d]; lastD = d; }
            const float rest = std::floor(avail - used);
            if (lastD >= 0 && rest > 0.0f && rest < 60.0f) fin[lastD] += rest;
        }
    }
    for (int pos = 0; pos < n; pos++) {
        const ListColDef& d = defs[order[pos]];
        ImGuiTableColumnFlags f = (d.flags & ~ImGuiTableColumnFlags_WidthStretch) | ImGuiTableColumnFlags_WidthFixed;
        // the id belongs to the place, not to the name ("###lcN"): Dear ImGui (1.92+) follows a column by its id and would put a
        // moved column back where it was, so a column dragged to another place would not move at all on screen
        const std::string label = std::string(d.name) + "###lc" + std::to_string(pos);
        ImGui::TableSetupColumn(label.c_str(), f | ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoSort,
                                fin[pos] > 0.0f ? fin[pos] : ListColNeed(d));
    }
    if (!kReceipts)                                          // BM_RECEIPTS off: receipt / document columns are not shown
        for (int pos = 0; pos < n; pos++) if (ListIsDocCol(defs[order[pos]].name)) ImGui::TableSetColumnEnabled(pos, false);
    if (!t) return;
    if (horiz) { ImGui::TableSetupColumn((sumHdr + "###lcsum").c_str(), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_NoHide, sumColW); tb.extraCol = n; }
    for (int d = 0; d < n && d < t->ColumnsCount; d++)
        if (fin[d] > 0.0f && std::fabs(t->Columns[d].WidthRequest - fin[d]) > 0.5f) t->Columns[d].WidthRequest = fin[d];
}

// The header row: each column's full name (press and drag it sideways to move the column), then ▲ ▼ and the filter.
// Before it: the automatic page size (as many rows as fit), and the measuring of the rows (widths, sums).
void ListView::HeaderRow(Table& tb) {
    const ListColDef* defs = defs_;
    if (ImGuiTable* t = ImGui::GetCurrentTable(); autoPage && t && !(t->OuterWindow->Flags & ImGuiWindowFlags_AlwaysAutoResize)) {
        const float line = ImGui::GetTextLineHeight(), pad = ImGui::GetStyle().CellPadding.y * 2.0f, rowH = line + pad + 1.0f, headH = line * 2.0f + pad + 6.0f;
        const bool scroll = (t->Flags & ImGuiTableFlags_ScrollY) != 0;
        const Sums& ss = SumsOf(id_);
        const float key = (scroll ? t->OuterRect.GetHeight() : ImGui::GetWindowHeight()) + (float)ss.mode * 0.001f;
        if (!pager.autoFit || key != pager.autoKey) {
            const float room = scroll ? t->OuterRect.GetHeight() : ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.4f;
            const int fit = std::max(5, (int)((room - headH) / rowH) - ((ss.mode == 1 || ss.mode == 2) ? 1 : 0));      // the «Σύνολο» row takes one line
            pager.autoFit = true; pager.autoKey = key;
            if (fit != pager.pageSize) { pager.offset = pager.offset / fit * fit; pager.pageSize = fit; }
        }
    }
    tb.enabled.clear();
    for (int d = 0; d < (int)order.size(); d++) tb.enabled.push_back((ImGui::TableGetColumnFlags(d) & ImGuiTableColumnFlags_IsEnabled) ? 1 : 0);
    // ---- measure the rows' text and work out the sums, once per change of data / page / filters / sort / sum mode
    if (data.texts) {
        const Sums& ss = SumsOf(id_);
        std::string key = std::to_string(g_app.conn->dataVersion()) + "|" + std::to_string(g_app.reloadGen) + "|" + std::to_string(pager.offset) + "|" +
                          std::to_string(pager.pageSize) + "|" + std::to_string(ss.mode) + (ss.allPages ? "A" : "P") + "|" + SortKeyStr(sort.keys) + "|" + ListFilterKey(*this) +
                          (IdxOf(id_).on ? (IdxOf(id_).follow ? "|IF" : "|I") : "");
        if (tb.key != key) {
            tb.key = key;
            const auto rows = data.texts(true);
            const int nl = [&] { int mx = 0; for (int l : order) mx = std::max(mx, l + 1); return mx; }();
            tb.need.assign(nl, 0.0f); tb.num.assign(nl, 0); tb.money.assign(nl, 0); tb.ints.assign(nl, 1); tb.colSum.assign(nl, 0.0);
            tb.rowSum.clear(); tb.grand = { 0, 0 }; tb.parts = 1; tb.anyNum = false;
            const size_t from = std::min(rows.size(), (size_t)std::max(0, pager.offset));
            const size_t to = std::min(rows.size(), from + (size_t)std::max(1, pager.pageSize));
            tb.pageRows = to - from;
            // row numbers that follow the rows: each row keeps its place in the list without a sort (remembered by its text
            // the last time the list was shown unsorted; a row never seen unsorted gets its place on screen)
            tb.pageNums.clear();
            if (IdxOf(id_).on && IdxOf(id_).follow) {
                auto join = [](const std::vector<std::string>& r) { std::string k; for (auto& c : r) { k += c; k += '\x1f'; } return k; };
                if (sort.keys.empty()) { tb.defaultNums.clear(); for (size_t i = 0; i < rows.size(); i++) tb.defaultNums[join(rows[i])].push_back((int)i + 1); }
                std::map<std::string, size_t> used;
                for (size_t i = from; i < to; i++) {
                    auto it = tb.defaultNums.find(join(rows[i])); size_t& u = used[join(rows[i])];
                    tb.pageNums.push_back(it != tb.defaultNums.end() && u < it->second.size() ? it->second[u++] : (int)i + 1);
                }
            }
            const float fsNow = ListFontNow(tb);
            for (size_t i = from; i < to; i++) for (int l = 0; l < nl && l < (int)rows[i].size(); l++) {
                const std::string shown = ShowDate(rows[i][l]);
                tb.need[l] = std::max(tb.need[l], std::min(ImGui::CalcTextSize(shown.c_str()).x / fsNow, 420.0f));      // at 100% size
            }
            if (ss.mode != 0 && !nums_.empty()) {
                for (auto& nc : nums_) if (nc.col >= 0 && nc.col < nl) { tb.num[nc.col] = 1; tb.money[nc.col] = nc.kind == LN_MONEY; tb.ints[nc.col] = nc.kind == LN_INT; tb.anyNum = true; }
                std::vector<double> pageSum(nl, 0.0);
                if (data.numbers) for (auto& v : data.numbers(true)) {           // the page's rows, as the query returned them
                    std::array<double, 2> rs{ 0, 0 };
                    for (auto& nc : nums_) { if (nc.col >= nl || nc.col >= (int)v.size() || std::isnan(v[nc.col])) continue;
                        pageSum[nc.col] += v[nc.col]; if (nc.row) rs[ListPartOf(nc.row)] += ListSignOf(nc.row) * v[nc.col]; }
                    tb.rowSum.push_back(rs);
                }
                if (!ss.allPages) tb.colSum = pageSum;
                else {
                    // the database's SUM over every page (same filters): only the sums travel. A search or a column filter is
                    // applied here, not in the SQL, so then the list's own rows are added up instead
                    std::vector<double> db; if (!Filtered() && data.totals) db = data.totals();
                    if (!db.empty()) { for (auto& nc : nums_) if (nc.col < nl && nc.col < (int)db.size() && !std::isnan(db[nc.col])) tb.colSum[nc.col] = db[nc.col]; }
                    else if (data.numbers) for (auto& v : data.numbers(false))
                        for (auto& nc : nums_) if (nc.col < nl && nc.col < (int)v.size() && !std::isnan(v[nc.col])) tb.colSum[nc.col] += v[nc.col];
                }
                tb.parts = PartsN();
                for (auto& nc : nums_) if (nc.row && nc.col < nl) tb.grand[ListPartOf(nc.row)] += ListSignOf(nc.row) * tb.colSum[nc.col];
            }
        }
    }
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    ListIdxCell(tb, "#", true);
    const int n = (int)order.size();
    const ImVec4 accent(0.35f, 0.80f, 1.0f, 1.0f);
    int swapA = -1, swapB = -1;
    for (int d = 0; d < n; d++) {
        if (!ImGui::TableSetColumnIndex(d)) continue;           // hidden column
        const int l = order[d];
        const ListColDef& def = defs[l];
        ImGui::PushID(l);
        if (!def.arrows) { CellText(def.name); ImGui::PopID(); continue; }

        int ki = -1;
        for (size_t q2 = 0; q2 < sort.keys.size(); q2++) if (sort.keys[q2].first == l) ki = (int)q2;
        const bool sorted = ki >= 0;
        const bool sAsc = sorted && sort.keys[ki].second;
        const bool sDesc = sorted && !sort.keys[ki].second;
        std::string title = std::string(def.name) + ((sorted && sort.keys.size() > 1) ? " " + std::to_string(ki + 1) : std::string());
        // the whole header box drags the column (the name line, and the free room next to ▲ ▼ and the filter)
        const ImVec2 tp = ImGui::GetCursorScreenPos();
        const float lineH = ImGui::GetTextLineHeight(), cw = std::max(8.0f, ImGui::GetContentRegionAvail().x);
        const float tw = std::min(ImGui::CalcTextSize(title.c_str()).x, 420.0f);
        ImGui::InvisibleButton("##name", ImVec2(std::max(cw, 24.0f), lineH));
        bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2, 0));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.06f));
        auto btn = [&](const char* label, bool active) {
            if (active) ImGui::PushStyleColor(ImGuiCol_Text, accent);
            bool c = ImGui::SmallButton(label);
            if (active) ImGui::PopStyleColor();
            return c;
        };
        if (btn("▲##a", sAsc))  { SortToggle(sort, l, true, ImGui::GetIO().KeyShift);  pager.Reset(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ταξινόμηση: από το μικρότερο στο μεγαλύτερο (Α → Ω)");
        ImGui::SameLine();
        if (btn("▼##d", sDesc)) { SortToggle(sort, l, false, ImGui::GetIO().KeyShift); pager.Reset(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ταξινόμηση: από το μεγαλύτερο στο μικρότερο (Ω → Α)");
        if (data.values) {
            ImGui::SameLine();
            if (btn("   ##f", cf.active(l))) ImGui::OpenPopup("##colfilter");
            {   // a magnifying glass, drawn so it looks the same on every machine
                const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                const float r = (b.y - a.y) * 0.24f; const ImVec2 o((a.x + b.x) * 0.5f - r * 0.3f, (a.y + b.y) * 0.5f - r * 0.3f);
                const ImU32 col = ImGui::GetColorU32(cf.active(l) ? accent : ImGui::GetStyleColorVec4(ImGuiCol_Text));
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddCircle(o, r, col, 12, 1.4f);
                dl->AddLine(ImVec2(o.x + r * 0.7f, o.y + r * 0.7f), ImVec2(o.x + r * 1.8f, o.y + r * 1.8f), col, 1.6f);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Φίλτρο στήλης: αναζήτηση και επιλογή τιμών");
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        {   ImGui::SameLine(0, 0);
            const float rest = ImGui::GetContentRegionAvail().x;
            if (rest > 2.0f) { ImGui::InvisibleButton("##grab", ImVec2(rest, ImGui::GetFrameHeight() * 0.8f)); hov |= ImGui::IsItemHovered(); act |= ImGui::IsItemActive(); }
        }
        {   const bool drag = act && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f);
            ImDrawList* hdl = ImGui::GetWindowDrawList();
            ImGuiTable* tbl = ImGui::GetCurrentTable();
            if (drag && tbl) {
                // the column follows the mouse: it swaps with a neighbour once the mouse passes the middle of that neighbour
                // (so right after a swap the opposite swap cannot fire: no jumping back and forth)
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                const float mx = ImGui::GetIO().MousePos.x;
                const ImGuiTableColumn& me = tbl->Columns[d];
                if (d + 1 < n && defs[order[d + 1]].arrows) { const ImGuiTableColumn& nb = tbl->Columns[d + 1]; if (mx > (nb.MinX + nb.MaxX) * 0.5f) { swapA = d; swapB = d + 1; } }
                if (swapA < 0 && d > 0 && defs[order[d - 1]].arrows) { const ImGuiTableColumn& nb = tbl->Columns[d - 1]; if (mx < (nb.MinX + nb.MaxX) * 0.5f) { swapA = d; swapB = d - 1; } }
                hdl->AddRectFilled(ImVec2(me.MinX, tbl->RowPosY1), ImVec2(me.MaxX, tbl->RowPosY2), ImGui::GetColorU32(ImVec4(0.35f, 0.80f, 1.0f, 0.22f)));
                ImDrawList* fg = ImGui::GetForegroundDrawList();
                const ImVec2 ts = ImGui::CalcTextSize(title.c_str()), mp = ImGui::GetIO().MousePos;
                fg->AddRectFilled(ImVec2(mp.x + 10, mp.y - ts.y - 10), ImVec2(mp.x + 22 + ts.x, mp.y - 4), IM_COL32(30, 60, 85, 235), 4.0f);
                fg->AddRect(ImVec2(mp.x + 10, mp.y - ts.y - 10), ImVec2(mp.x + 22 + ts.x, mp.y - 4), IM_COL32(90, 200, 255, 255), 4.0f);
                fg->AddText(ImVec2(mp.x + 16, mp.y - ts.y - 7), IM_COL32(235, 245, 255, 255), title.c_str());
            } else if (hov) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("%s\nΣύρετε τη στήλη δεξιά ή αριστερά (από οπουδήποτε στον τίτλο της): μετακίνηση\n▲ / ▼ ταξινόμηση κατά αυτή τη στήλη (κλικ ξανά: αφαίρεση)\nShift+κλικ στο ▲ / ▼: δεύτερο κριτήριο", def.name);
            }
            const ImU32 tc = ImGui::GetColorU32((hov || act) ? ImVec4(1.0f, 1.0f, 1.0f, 1.0f) : ImGui::GetStyleColorVec4(ImGuiCol_Text));      // the sort shows on ▲ / ▼, never as a blue (link-like) name
            hdl->PushClipRect(tp, ImVec2(tp.x + cw, tp.y + lineH), true);
            hdl->AddText(tp, tc, title.c_str());
            if (hov || act) hdl->AddLine(ImVec2(tp.x, tp.y + lineH), ImVec2(tp.x + tw, tp.y + lineH), ImGui::GetColorU32(ImVec4(0.35f, 0.80f, 1.0f, 0.7f)), 1.0f);
            hdl->PopClipRect();
        }
        if (data.values && ImGui::BeginPopup("##colfilter")) { ColFilterPopup(l, def.name, cf, pager, data.values); ImGui::EndPopup(); }
        ImGui::PopID();
    }
    if (tb.extraCol >= 0 && ImGui::TableSetColumnIndex(tb.extraCol)) {
        ImGui::TextColored(kSumCol, "%s", RowHeader().c_str());
        if (PartsN() > 1 && ImGui::IsItemHovered()) ImGui::SetTooltip("Κάθε γραμμή: τα εισπραγμένα μείον το κόστος | ό,τι οφείλεται ακόμα");
    }
    if (swapA >= 0) std::swap(order[swapA], order[swapB]);
}

// a row of the list starts: its row sum goes straight into its «Σύνολο γραμμής» cell, then the row is the list's again
// (as after TableNextRow: TableNextColumn starts at the first column). Lines under a row (details) are drawn with
// ImGui::TableNextRow and have no row sum.
void ListView::FillRowSum(Table& t) {
    if (t.extraCol < 0 || t.dataRow < 0 || !t.anyNum || t.dataRow >= (int)t.rowSum.size()) return;
    ImGuiTable* tb = ImGui::GetCurrentTable();
    if (!tb) return;
    if (ImGui::TableSetColumnIndex(t.extraCol)) {
        bool money = false, whole = true; for (size_t l = 0; l < t.num.size(); l++) if (t.num[l]) { if (t.money[l]) money = true; if (!t.ints[l]) whole = false; }
        ImGui::TextColored(kSumCol, "%s", ListPartsText(t.rowSum[t.dataRow], t.parts, money, whole).c_str());
    }
    ImGui::TableEndCell(tb); tb->CurrentColumn = -1;
}
void ListView::Row(ImGuiTableRowFlags flags, float minHeight) {
    ImGui::TableNextRow(flags, minHeight);
    if (!cur_ || !cur_->inData) return;
    cur_->dataRow++;
    if (cur_->gutter > 0.0f) {
        Table& t = *cur_;
        if (t.dataRow == 0) { ImGuiTable* it = ImGui::GetCurrentTable(); t.idxTop = it && it->ColumnsCount > 0 ? it->Columns[0].ClipRect.Min.y : 0.0f; }   // under the header
        const int num = t.dataRow < (int)t.pageNums.size() ? t.pageNums[t.dataRow] : std::max(0, pager.offset) + t.dataRow + 1;
        ListIdxCell(t, std::to_string(num).c_str(), false);
    }
    FillRowSum(*cur_);
}

void ListView::End() {
    if (!cur_) return;
    Table& tb = *cur_; cur_ = nullptr;
    ImGuiTable* t = ImGui::GetCurrentTable();
    const ImRect outer = t ? t->OuterRect : ImRect();
    std::vector<float> lines; float ly1 = 0, ly2 = 0; ImGuiWindow* lwin = nullptr; ImRect lclip;
    if (t && tb.inData) {
        const int drawn = tb.dataRow + 1;
        // a list that does not draw the rows it was given (the row sums would land on the wrong rows): it gets none
        if (tb.horiz && drawn > 0) {          // (a page that just changed size can differ for a frame or two)
            tb.mismatch = (size_t)drawn != tb.pageRows ? tb.mismatch + 1 : 0;
            if (tb.mismatch >= 8) tb.noRowSums = true;
        }
        if (tb.vert && tb.anyNum) {
            ImGui::TableNextRow(0, 0.0f);
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(52, 60, 84, 255));
            const Sums& st = SumsOf(id_);
            bool labelled = false;
            for (int d = 0; d < t->ColumnsCount; d++) {
                if (d == tb.extraCol) {
                    if (ImGui::TableSetColumnIndex(d)) { bool mo = false, wh = true; for (size_t l = 0; l < tb.num.size(); l++) if (tb.num[l]) { if (tb.money[l]) mo = true; if (!tb.ints[l]) wh = false; }
                        ImGui::TextColored(kSumCol, "%s", ListPartsText(tb.grand, tb.parts, mo, wh).c_str()); }
                    continue;
                }
                if (d >= (int)order.size()) continue;
                const int l = order[d];
                if (l < 0 || l >= (int)tb.num.size()) continue;
                if (!ImGui::TableSetColumnIndex(d)) continue;
                if (tb.num[l]) ImGui::TextColored(kSumCol, "%s", ListSumText(tb.colSum[l], tb.money[l], tb.ints[l]).c_str());
                else if (!labelled) { labelled = true; ImGui::TextColored(kSumCol, st.allPages ? "Σύνολο όλων" : "Σύνολο σελίδας");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip(st.allPages ? "Όλες οι σελίδες της λίστας (με τα φίλτρα της)" : "Μόνο η σελίδα που φαίνεται"); }
            }
            // the row's solid colour sits over the table's own column lines: draw them again on top (same place, same colour)
            {   int lastVis = -1; for (int d = 0; d < t->ColumnsCount; d++) if (t->Columns[d].IsEnabled && t->Columns[d].IsVisibleX) lastVis = d;
                if (lastVis >= 0 && ImGui::TableSetColumnIndex(lastVis)) {
                    ly1 = t->RowPosY1; ly2 = ly1 + ImGui::GetTextLineHeight() + ImGui::GetStyle().CellPadding.y * 2.0f;
                    lwin = t->InnerWindow; lclip = t->InnerClipRect;
                    for (int d = 0; d < t->ColumnsCount; d++) {
                        const ImGuiTableColumn& c = t->Columns[d];
                        if (c.IsEnabled && c.IsVisibleX && d != lastVis) lines.push_back(c.MaxX);
                    }
                }
            }
        }
        tb.inData = false;
    }
#if IMGUI_VERSION_NUM >= 19200
    if (tb.pushedFont) { ImGui::PopFont(); tb.pushedFont = false; }
#else
    if (tb.pushedFont) { ImGui::SetWindowFontScale(1.0f); tb.pushedFont = false; }
#endif      // pushed inside the table (its own window when it scrolls): popped there too
    ImGui::EndTable();
    if (tb.indented) { ImGui::Unindent(tb.gutter); tb.indented = false; }
    if (lwin) {                                       // after the table is merged: on top of everything it drew
        ImDrawList* dl = lwin->DrawList;
        dl->PushClipRect(lclip.Min, lclip.Max, false);
        for (float x : lines) dl->AddLine(ImVec2(x, ly1), ImVec2(x, ly2), IM_COL32(84, 96, 128, 255), 1.0f);
        dl->PopClipRect();
    }
    Ended(tb, outer);
    data = ListData{};                                // the rows were lent for this frame only
}

// =====================================================================================================================
// Excel
// =====================================================================================================================
static std::string g_exportDone, g_exportErr; static double g_exportUntil = 0;
static std::string ExportFileName(const std::string& title) {
    std::string n; for (char ch : title) { if (ch == '\\' || ch == '/' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') n += '-'; else n += ch; }
    while (!n.empty() && (n.back() == ' ' || n.back() == '.')) n.pop_back();
    if (n.empty()) n = "Εξαγωγή";
    return n + " " + CurrentDateString() + ".xlsx";
}
// Save As: where the workbook goes (empty = cancelled). Documents the first time.
static std::string SaveXlsxDialog(const std::string& defaultName) {
#ifdef BM_UI_TEST
    if (const char* d = std::getenv("BM_UI_EXPORT_DIR")) {          // tests: no dialog; a second export of the same list gets " (2)"
        std::string base = std::string(d) + "\\" + defaultName.substr(0, defaultName.size() - 5), path = base + ".xlsx";
        for (int i = 2; std::filesystem::exists(std::filesystem::u8path(path)); i++) path = base + " (" + std::to_string(i) + ").xlsx";
        return path;
    }
#endif
    std::string result;
#ifdef _WIN32
    HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool weInit = SUCCEEDED(hrInit);
    if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE) return result;
    IFileSaveDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
        COMDLG_FILTERSPEC spec[] = { { L"Βιβλίο εργασίας Excel (*.xlsx)", L"*.xlsx" } };
        dlg->SetFileTypes(1, spec); dlg->SetFileTypeIndex(1); dlg->SetDefaultExtension(L"xlsx");
        dlg->SetTitle(L"Εξαγωγή σε Excel");
        dlg->SetFileName(xlsx::detail::Widen(defaultName).c_str());
        IShellItem* docs = nullptr;
        if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&docs)))) { dlg->SetDefaultFolder(docs); docs->Release(); }
        DWORD o = 0; dlg->GetOptions(&o); dlg->SetOptions(o | FOS_OVERWRITEPROMPT | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        if (SUCCEEDED(dlg->Show(GetActiveWindow()))) {
            IShellItem* it = nullptr;
            if (SUCCEEDED(dlg->GetResult(&it))) {
                PWSTR w = nullptr;
                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &w))) {
                    const int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
                    if (len > 1) { std::string b(len, '\0'); WideCharToMultiByte(CP_UTF8, 0, w, -1, b.data(), len, nullptr, nullptr); result = b.c_str(); }
                    CoTaskMemFree(w);
                }
                it->Release();
            }
        }
        dlg->Release();
    }
    if (weInit) CoUninitialize();
#endif
    return result;
}
// asks where, writes it, says how it went (a note at the bottom right with Open / Folder)
bool SaveWorkbook(const std::string& title, const std::vector<xlsx::Sheet>& sheets) {
    const std::string path = SaveXlsxDialog(ExportFileName(title));
    if (path.empty()) return false;
    std::string err;
    if (!xlsx::Write(path, sheets, err)) { g_exportErr = err; g_exportDone.clear(); g_exportUntil = ImGui::GetTime() + 15; errlog::Write("export", err); return false; }
    g_exportDone = path; g_exportErr.clear(); g_exportUntil = ImGui::GetTime() + 15;
    return true;
}
void DrawExportNote() {
    if ((g_exportDone.empty() && g_exportErr.empty()) || ImGui::GetTime() > g_exportUntil) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 16, vp->WorkPos.y + vp->WorkSize.y - 16), ImGuiCond_Always, ImVec2(1, 1));
    ImGui::SetNextWindowBgAlpha(0.96f);
    if (ImGui::Begin("##exportnote", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
        if (!g_exportErr.empty()) ImGui::TextColored(kColOut, "Η εξαγωγή απέτυχε: %s", g_exportErr.c_str());
        else {
            const std::string file = std::filesystem::u8path(g_exportDone).filename().u8string();
            ImGui::TextColored(kColIn, "Αποθηκεύτηκε σε Excel:"); ImGui::SameLine(); ImGui::TextUnformatted(file.c_str());
#ifdef _WIN32
            if (ImGui::SmallButton("Άνοιγμα")) { ShellExecuteW(nullptr, L"open", xlsx::detail::Widen(g_exportDone).c_str(), nullptr, nullptr, SW_SHOWNORMAL); g_exportUntil = 0; }
            ImGui::SameLine();
            if (ImGui::SmallButton("Φάκελος")) { const std::wstring a = L"/select,\"" + xlsx::detail::Widen(g_exportDone) + L"\""; ShellExecuteW(nullptr, L"open", L"explorer.exe", a.c_str(), nullptr, SW_SHOWNORMAL); g_exportUntil = 0; }
            ImGui::SameLine();
#endif
        }
        if (ImGui::SmallButton("×")) g_exportUntil = 0;
    }
    ImGui::End();
}
// a value as shown on screen -> its Excel cell (numbers, money, dates become values; codes and phones stay text)
static xlsx::Cell ShownCell(const std::string& s) { xlsx::Cell c; if (xlsx::ParseShown(s, c)) return c; return xlsx::T(s); }
// the second sheet: what, when, how much
xlsx::Sheet ExportInfoSheet(const std::string& title, const std::vector<std::pair<std::string, std::string>>& lines) {
    xlsx::Sheet info; info.name = "Πληροφορίες"; info.freezeRows = 0;
    info.rows.push_back({ xlsx::T(title, xlsx::Title) });
    info.rows.push_back({});
    info.rows.push_back({ xlsx::T("Εξαγωγή", xlsx::SumLabel), xlsx::T(CurrentTimestampString()) });
    for (auto& [k, v] : lines) info.rows.push_back({ xlsx::T(k, xlsx::SumLabel), xlsx::T(v) });
    info.widths = { 28, 70 };
    return info;
}
// the «Excel» button: a small green sheet and the word, drawn so it looks the same on every machine
bool ExcelButton(const char* id, const char* tip) {
    const float h = ImGui::GetFrameHeight() * 0.82f, w = ImGui::CalcTextSize("Excel").x + h + 14;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hov ? IM_COL32(40, 110, 70, 255) : IM_COL32(30, 80, 52, 235), 4.0f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), IM_COL32(90, 190, 120, hov ? 255 : 150), 4.0f);
    const float s = h - 8; const ImVec2 b(p.x + 5, p.y + 4);
    dl->AddRectFilled(b, ImVec2(b.x + s, b.y + s), IM_COL32(33, 115, 70, 255), 2.0f);
    dl->AddLine(ImVec2(b.x + s * 0.28f, b.y + s * 0.25f), ImVec2(b.x + s * 0.72f, b.y + s * 0.75f), IM_COL32(255, 255, 255, 255), 1.6f);
    dl->AddLine(ImVec2(b.x + s * 0.72f, b.y + s * 0.25f), ImVec2(b.x + s * 0.28f, b.y + s * 0.75f), IM_COL32(255, 255, 255, 255), 1.6f);
    dl->AddText(ImVec2(b.x + s + 5, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f), IM_COL32(230, 250, 235, 255), "Excel");
    if (hov && tip) ImGui::SetTooltip("%s", tip);
    return pressed;
}

// The list as a workbook: the columns in their current order (hidden ones and the actions left out), its filters and sort,
// one page or every page, and (asked) the sums; a second sheet says what was exported.
void ListView::Export(Table& tb, const std::vector<std::vector<std::string>>& rows, bool all, const std::string& title, bool filtersKept,
                      const std::string& search, int sums, const std::vector<std::vector<double>>* nums) {
    const ListColDef* defs = defs_;
    std::vector<int> cols;                                       // the logical columns, in their place, that are shown and have a name
    for (size_t d = 0; d < order.size(); d++) { const int l = order[d]; if (d < tb.enabled.size() && !tb.enabled[d]) continue; if (!defs[l].arrows || !defs[l].name[0]) continue; cols.push_back(l); }
    const bool numbered = IdxOf(id_).on;              // the row numbers go first, as on screen
    xlsx::Sheet sh; sh.filterRow = 1; sh.freezeRows = 1;
    sh.name = title.rfind(" - ") != std::string::npos ? title.substr(title.rfind(" - ") + 3) : title;     // the list's own name (the last part of where it is)
    { std::vector<xlsx::Cell> h; if (numbered) h.push_back(xlsx::T("#", xlsx::Header)); for (int l : cols) h.push_back(xlsx::T(defs[l].name, xlsx::Header)); sh.rows.push_back(h); }
    // phones, ΑΦΜ, IBAN and codes are text even when they look like numbers
    auto textCol = [&](int l) { const std::string n = FoldGreek(defs[l].name); for (const char* k : { "τηλ", "αφμ", "iban", "κωδ", "τκ", "αριθμ" }) if (n.find(FoldGreek(k)) != std::string::npos) return true; return false; };
    size_t from = 0, to = rows.size();
    if (!all) { from = std::min(rows.size(), (size_t)std::max(0, pager.offset)); to = std::min(rows.size(), from + (size_t)std::max(1, pager.pageSize)); }
    // the sums (asked at every export): the list's own number columns
    const bool vert = sums == 1 || sums == 2, horiz = sums == 1 || sums == 3;
    std::vector<char> num(cols.size(), 0), money(cols.size(), 0), whole(cols.size(), 1);
    std::vector<signed char> rowCol(cols.size(), 0);
    for (size_t k = 0; k < cols.size(); k++) for (auto& nc : nums_) if (nc.col == cols[k]) { num[k] = 1; money[k] = nc.kind == LN_MONEY; whole[k] = nc.kind == LN_INT; rowCol[k] = (signed char)nc.row; }
    bool anyNum = false, rMoney = false, rWhole = true; for (size_t k = 0; k < cols.size(); k++) if (num[k]) { anyNum = true; if (money[k]) rMoney = true; if (!whole[k]) rWhole = false; }
    const int nParts = PartsN();
    if (horiz && anyNum) { if (nParts > 1) for (auto& nm : parts_) sh.rows[0].push_back(xlsx::T(("Σ " + nm).c_str(), xlsx::Header));
                           else sh.rows[0].push_back(xlsx::T(RowHeader().c_str(), xlsx::Header)); }
    std::vector<double> colSum(cols.size(), 0.0); std::array<double, 2> grand{ 0, 0 };
    for (size_t i = from; i < to; i++) {
        const std::vector<std::string>& cells = rows[i];
        std::vector<xlsx::Cell> r; if (numbered) r.push_back(ShownCell(std::to_string(i + 1)));
        for (int l : cols) r.push_back(l >= (int)cells.size() ? xlsx::T("") : textCol(l) ? xlsx::T(cells[l]) : ShownCell(cells[l]));
        std::array<double, 2> rs{ 0, 0 };
        for (size_t k = 0; k < cols.size(); k++) { if (!num[k]) continue; double v; bool mo, wh;
            if (nums && i < nums->size()) { v = cols[k] < (int)(*nums)[i].size() ? (*nums)[i][cols[k]] : std::nan(""); if (std::isnan(v)) continue; }      // the row's typed numbers
            else if (!(cols[k] < (int)cells.size() && ListCellNumber(cells[cols[k]], v, mo, wh))) continue;                          // (filters dropped for the export)
            colSum[k] += v; if (rowCol[k]) rs[ListPartOf(rowCol[k])] += ListSignOf(rowCol[k]) * v; }
        grand[0] += rs[0]; grand[1] += rs[1];
        if (horiz && anyNum) for (int pi = 0; pi < nParts; pi++) r.push_back(ShownCell(ListSumText(rs[pi], rMoney, rWhole)));
        sh.rows.push_back(r);
    }
    if (vert && anyNum) {
        std::vector<xlsx::Cell> r; bool labelled = false;
        if (numbered) r.push_back(xlsx::T(""));
        for (size_t k = 0; k < cols.size(); k++) {
            if (num[k]) r.push_back(ShownCell(ListSumText(colSum[k], money[k], whole[k])));
            else if (!labelled) { labelled = true; r.push_back(xlsx::T(all ? "Σύνολο (όλες οι σελίδες)" : "Σύνολο σελίδας", xlsx::Header)); }
            else r.push_back(xlsx::T(""));
        }
        if (horiz) for (int pi = 0; pi < nParts; pi++) r.push_back(ShownCell(ListSumText(grand[pi], rMoney, rWhole)));
        sh.rows.push_back(r);
    }
    std::string sortText; for (auto& [col, asc] : sort.keys) { if (col < 0) continue; bool known = false; for (size_t d = 0; d < order.size(); d++) if (order[d] == col) known = true; if (!known) continue;
        if (!sortText.empty()) sortText += ", "; sortText += std::string(defs[col].name) + (asc ? " (αύξουσα)" : " (φθίνουσα)"); }
    std::string filt; if (!search.empty()) filt = "αναζήτηση «" + search + "»";
    for (auto& [col, vals] : cf.in) if (!vals.empty()) { if (!filt.empty()) filt += "; "; filt += std::string(defs[col].name) + ": " + std::to_string(vals.size()) + " τιμές"; }
    for (auto& [col, t] : cf.text) if (!t.empty()) { if (!filt.empty()) filt += "; "; filt += std::string(defs[col].name) + " περιέχει «" + t + "»"; }
    const int pages = pager.pageSize > 0 ? (int)((rows.size() + pager.pageSize - 1) / pager.pageSize) : 1;
    std::vector<xlsx::Sheet> sheets = { sh, ExportInfoSheet(title, {
        { "Γραμμές", std::to_string(to - from) + (all ? "" : " (μία σελίδα από τις " + std::to_string(pages) + ")") },
        { "Σελίδες", all ? "όλες (" + std::to_string(pages) + ")" : "μόνο η σελίδα " + std::to_string(pager.offset / std::max(1, pager.pageSize) + 1) },
        { "Ταξινόμηση", sortText.empty() ? "όπως στη λίστα" : sortText },
        { "Φίλτρα / αναζήτηση", filt.empty() ? "κανένα" : filtersKept ? filt : "αφαιρέθηκαν για την εξαγωγή (στη λίστα: " + filt + ")" } }) };
    SaveWorkbook(title, sheets);
}

// After a list's table: the «⋯» menu (its button is above the table's top right corner), the question, the export.
// Runs while the list's own function is still on the stack, so its rows can still be read.
void ListView::Ended(Table& tb, const ImRect& outer) {
    if (!data.texts || !defs_) { tb.menuClick = false; return; }
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    const ImVec2 sp = w->DC.CursorPos, spl = w->DC.CursorPosPrevLine; const ImVec2 cls = w->DC.CurrLineSize, pls = w->DC.PrevLineSize;
    const float clb = w->DC.CurrLineTextBaseOffset, plb = w->DC.PrevLineTextBaseOffset; const bool same = w->DC.IsSameLine, setp = w->DC.IsSetPos;
    const ImVec2 cmax = w->DC.CursorMaxPos, imax = w->DC.IdealMaxPos;
    const float bh = ImGui::GetFrameHeight() * 0.82f, bw = ListMenuW();
    w->DC.CursorPos = ImVec2(std::max(outer.Min.x, outer.Max.x - bw - 2), outer.Min.y - bh - 3);
    ImGui::PushID((int)tb.id);
    if (tb.menuClick) ImGui::OpenPopup("##listmenu");
    tb.menuClick = false;
    const bool click = ListMenuPopup(id_, !nums_.empty(), tables_);
    w->DC.CursorPos = sp; w->DC.CursorPosPrevLine = spl; w->DC.CurrLineSize = cls; w->DC.PrevLineSize = pls; w->DC.CurrLineTextBaseOffset = clb;
    w->DC.PrevLineTextBaseOffset = plb; w->DC.IsSameLine = same; w->DC.IsSetPos = setp; w->DC.CursorMaxPos = cmax; w->DC.IdealMaxPos = imax;
    static std::vector<std::vector<std::string>> rows, rowsAll; static std::string search;
    const std::string title = ExportTitle();
    auto filterText = [&] {
        std::string f; if (!search.empty()) f = "αναζήτηση «" + search + "»";
        for (auto& [col, vals] : cf.in) if (!vals.empty()) { if (!f.empty()) f += ", "; f += std::string(defs_[col].name) + ": " + std::to_string(vals.size()) + " τιμές"; }
        for (auto& [col, t] : cf.text) if (!t.empty()) { if (!f.empty()) f += ", "; f += std::string(defs_[col].name) + " περιέχει «" + t + "»"; }
        return f; };
    if (click) {
        rows = data.texts(true);
        search = q;
        const bool filtered = Filtered();
        rowsAll = filtered ? data.texts(false) : rows;
        if (filtered && rowsAll.size() < rows.size()) rowsAll = rows;          // a list that cannot read its rows without filters
        tb.askAll = true; tb.askKeep = true; tb.askSums = SumsOf(id_).mode != 0;
        ImGui::OpenPopup("Εξαγωγή σε Excel");                  // always asked: the pages, the filters, the sums
    }
    ImGui::SetNextWindowSize(ImVec2(560, 0), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Εξαγωγή σε Excel", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const std::string filt = filterText();
        const auto& use = tb.askKeep ? rows : rowsAll;
        ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "%s", title.c_str());
        ImGui::TextDisabled("Οι στήλες θα είναι όπως φαίνονται τώρα (σειρά, ποιες φαίνονται) και οι γραμμές με την ταξινόμηση της λίστας.");
        if (!filt.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.35f, 1), "Προσοχή: η λίστα είναι φιλτραρισμένη (%s).", filt.c_str());
            if (ImGui::RadioButton("Με τα φίλτρα##keep", tb.askKeep)) tb.askKeep = true;
            ImGui::SameLine(); ImGui::TextDisabled("%d γραμμές, όπως στη λίστα", (int)rows.size());
            if (ImGui::RadioButton("Χωρίς φίλτρα και αναζήτηση##drop", !tb.askKeep)) { tb.askKeep = false; tb.askAll = true; }
            ImGui::SameLine(); ImGui::TextDisabled("%d γραμμές (η λίστα στην οθόνη μένει όπως είναι)", (int)rowsAll.size());
        }
        const int ps = std::max(1, pager.pageSize), pages = (int)((use.size() + ps - 1) / ps), page = pager.offset / ps + 1;
        if (pages > 1) {
            ImGui::Spacing();
            ImGui::TextDisabled("%d γραμμές σε %d σελίδες.", (int)use.size(), pages);
            if (ImGui::RadioButton("Όλες οι σελίδες", tb.askAll)) tb.askAll = true;
            ImGui::SameLine(); ImGui::TextDisabled("%d γραμμές", (int)use.size());
            if (!tb.askKeep) ImGui::BeginDisabled();
            if (ImGui::RadioButton("Μόνο η σελίδα που φαίνεται", !tb.askAll)) tb.askAll = false;
            ImGui::SameLine(); ImGui::TextDisabled("σελίδα %d (%d γραμμές)", page, (int)std::min<size_t>(ps, rows.size() - std::min(rows.size(), (size_t)(page - 1) * ps)));
            if (!tb.askKeep) ImGui::EndDisabled();
        } else tb.askAll = true;
        ImGui::Spacing();
        {   const int lm = SumsOf(id_).mode;
            ImGui::TextUnformatted("Να μπουν και τα αθροίσματα (Σ);"); ImGui::SameLine();
            if (ImGui::RadioButton("Ναι##sumsy", tb.askSums)) tb.askSums = true; ImGui::SameLine();
            if (ImGui::RadioButton("Όχι##sumsn", !tb.askSums)) tb.askSums = false;
            if (tb.askSums) ImGui::TextDisabled("%s · %s", lm == 2 ? "μόνο γραμμή «Σύνολο» κάτω" : lm == 3 ? "μόνο στήλη «Σύνολο γραμμής» δεξιά" : "γραμμή «Σύνολο» κάτω και στήλη «Σύνολο γραμμής» δεξιά",
                                                (tb.askAll || !tb.askKeep) ? "από όλες τις σελίδες που εξάγονται" : "μόνο από τη σελίδα που εξάγεται"); }
        ImGui::Spacing();
        if (ImGui::Button("Εξαγωγή…", ImVec2(160, 0))) { const int lm = SumsOf(id_).mode;
            std::vector<std::vector<double>> nums;                // the same rows' typed numbers (the list's filters kept: same rows, same order)
            if (tb.askSums && tb.askKeep && data.numbers) nums = data.numbers(false);
            Export(tb, use, tb.askAll || !tb.askKeep, title, tb.askKeep, search, tb.askSums ? (lm == 0 ? 1 : lm) : 0, nums.size() == use.size() ? &nums : nullptr); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine(); if (ImGui::Button("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopID();
}
