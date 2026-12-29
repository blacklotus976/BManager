// The list module: every table of the app that shows a list (ListView.h says how a screen uses it).
#include "Ui.h"
#include "ListSheet.h"
#include "Validate.h"
#include <set>
#include <fstream>
#include <filesystem>

// =====================================================================================================================
// paging, sorting, rows
// =====================================================================================================================
// [<]  Σελίδα X / Y  (a–b από N)  [>]   |  N ανά σελίδα       (true when the page changed, so the caller can query again)
bool DrawPager(Pager& p, const char* id) {
    bool changed = false;
    if (p.total <= p.pageSize) { if (p.offset > 0) { p.Reset(); return true; } return false; }      // everything is on the page: no pages to show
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

    // the page size: «what fits» (the default) or a number the person picks; remembered per list (lists.ini)
    ImGui::SameLine(); ImGui::TextDisabled("|"); ImGui::SameLine();
    CellText("Ανά σελίδα:"); ImGui::SameLine();
    ImGui::SetNextItemWidth(130);
    static const int kSizeVals[] = { 0, 5, 10, kListMaxRows };
    const int chosen = p.listId.empty() ? -1 : ListRowsPref(p.listId);
    const std::string autoLbl = "Όσες χωρούν (" + std::to_string(p.autoRows > 0 ? p.autoRows : p.pageSize) + ")";
    auto lbl = [&](int v) { return v == 0 ? autoLbl : std::to_string(v); };
    const int cur = chosen > 0 ? chosen : (chosen == 0 ? 0 : p.pageSize);
    if (ImGui::BeginCombo("##pagesize", lbl(cur).c_str())) {
        for (int v : kSizeVals) {
            if (v == 0 && p.listId.empty()) continue;
            if (ImGui::Selectable(lbl(v).c_str(), v == cur)) {
                if (!p.listId.empty()) SetListRowsPref(p.listId, v);
                if (v > 0) p.pageSize = v; else if (p.autoRows > 0) p.pageSize = p.autoRows;
                p.Reset(); changed = true;
            }
        }
        ImGui::EndCombo();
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
    ImGui::Selectable(label, false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_NoAutoClosePopups);      // a row in a dialog is not a menu entry: the dialog stays
    return ImGui::GetItemID();
}
// Evaluate AFTER the row's buttons were submitted, so a double click on a button does not also open the row.
bool RowClick(const char* id) {
    const ImVec2 at = ImGui::GetCursorPos();          // the cell's own content is drawn over it, from the same spot
    const bool c = ImGui::Selectable(id, false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_NoAutoClosePopups);      // a row in a dialog is not a menu entry: the dialog stays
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
// lists.ini: per list, whether its first row (a new entry) shows:   clients.addrow = 0
static std::map<std::string, std::string> g_listPrefs; static std::string g_listPrefsPath; static bool g_listPrefsDirty = false;
static std::set<std::string> g_addRowLists;                 // lists that have a first row (their menu offers to turn it off)
bool ListView::AddRowOn(const std::string& listId) { auto it = g_listPrefs.find(listId + ".addrow"); return it == g_listPrefs.end() || it->second != "0"; }
int ListRowsPref(const std::string& listId) { auto it = g_listPrefs.find(listId + ".rows"); if (it == g_listPrefs.end()) return 0; try { return std::clamp(std::stoi(it->second), 0, kListMaxRows); } catch (...) { return 0; } }
void SetListRowsPref(const std::string& listId, int rows) { if (rows > 0) g_listPrefs[listId + ".rows"] = std::to_string(rows); else g_listPrefs.erase(listId + ".rows"); g_listPrefsDirty = true; }
static void SetAddRowOn(const std::string& listId, bool on) { g_listPrefs[listId + ".addrow"] = on ? "1" : "0"; g_listPrefsDirty = true; }
static void ListPrefsSave() {
    if (!g_listPrefsDirty || g_listPrefsPath.empty()) return;
    std::ofstream f(std::filesystem::u8path(g_listPrefsPath), std::ios::trunc); if (!f.is_open()) return;
    f << "# Ρυθμίσεις κάθε λίστας (από το μενού «...»).  λίστα.addrow = 0: χωρίς την πρώτη γραμμή νέας εγγραφής.  λίστα.rows = N: N γραμμές ανά σελίδα (χωρίς: όσες χωρούν).\n";
    for (auto& [k, v] : g_listPrefs) f << k << " = " << v << "\n";
    g_listPrefsDirty = false;
}
void ColLoad(const std::string& path) {
    g_colPath = path; g_colSaved.clear();
    g_listPrefsPath = (std::filesystem::u8path(path).parent_path() / "lists.ini").u8string(); g_listPrefs.clear();
    {   std::ifstream lf(std::filesystem::u8path(g_listPrefsPath)); std::string line;
        while (std::getline(lf, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            const size_t eq = line.find(" = "); if (eq != std::string::npos) g_listPrefs[line.substr(0, eq)] = line.substr(eq + 3);
        } }
    SheetLoad((std::filesystem::u8path(path).parent_path() / "sheets.ini").u8string());      // the formula columns
    std::ifstream f(std::filesystem::u8path(path)); std::string line;
    while (std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find(" = "); if (eq == std::string::npos) continue;
        g_colSaved[line.substr(0, eq)] = line.substr(eq + 3);
    }
}
void ColSaveIfChanged() {
    ListPrefsSave();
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
void ListView::Remember() { if (rememberOrder) ColRemember(id_, order, defs_); }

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
    int addDrawn = 0;                                                      // the first row (new entry) was drawn: it takes a line of the page
    bool faded = false;                                                    // the first row is being written: the rest is dimmed until End
    ImGuiWindow* idleWin = nullptr; ImRect idleRect, idleClip; bool idleHover = false;   // the first row at rest: one band «+ νέα σειρά», painted after the table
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
    // formula columns (ListSheet.h): how many, their values on this page, widths, sums, which are numbers
    int nx = 0; std::vector<std::vector<SheetVal>> fx; std::vector<float> fxW; std::vector<double> fxSum; std::vector<char> fxNum;
    bool bigClick = false, exportReq = false;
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
void ListView::Numbers(const std::vector<ListNumCol>& cols) { if (numsSet_) return; nums_ = cols; numsSet_ = true; }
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
static const char* const kListMenuText = "...";
static float ListBigW() { return ImGui::GetFrameHeight() * 0.82f + 4.0f; }
static float ListMenuW() { return ImGui::CalcTextSize(kListMenuText).x * 0.9f + ImGui::GetFrameHeight() * 1.2f + ListBigW() + 4.0f; }
// the enlarge button: the list as a spreadsheet, full screen (four corners drawn, the same on every machine)
static bool ListBigButton(const char* id) {
    const float h = ImGui::GetFrameHeight() * 0.82f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(h + 4.0f, h));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + h + 4.0f, p.y + h), hov ? IM_COL32(60, 68, 88, 255) : IM_COL32(44, 50, 66, 235), 4.0f);
    dl->AddRect(p, ImVec2(p.x + h + 4.0f, p.y + h), IM_COL32(110, 120, 145, 150), 4.0f);
    const ImU32 c = IM_COL32(230, 237, 248, 255); const float m = h * 0.24f, L = h * 0.22f, x0 = p.x + m + 2.0f, y0 = p.y + m, x1 = p.x + h + 2.0f - m, y1 = p.y + h - m;
    dl->AddLine(ImVec2(x0, y0), ImVec2(x0 + L, y0), c, 1.5f); dl->AddLine(ImVec2(x0, y0), ImVec2(x0, y0 + L), c, 1.5f);
    dl->AddLine(ImVec2(x1, y0), ImVec2(x1 - L, y0), c, 1.5f); dl->AddLine(ImVec2(x1, y0), ImVec2(x1, y0 + L), c, 1.5f);
    dl->AddLine(ImVec2(x0, y1), ImVec2(x0 + L, y1), c, 1.5f); dl->AddLine(ImVec2(x0, y1), ImVec2(x0, y1 - L), c, 1.5f);
    dl->AddLine(ImVec2(x1, y1), ImVec2(x1 - L, y1), c, 1.5f); dl->AddLine(ImVec2(x1, y1), ImVec2(x1, y1 - L), c, 1.5f);
    if (hov) ImGui::SetTooltip("Η λίστα σαν φύλλο Excel σε πλήρη οθόνη: στήλες A, B, C..., νέες στήλες με τύπους");
    return pressed;
}
static bool ListMenuButton(const char* id, bool sums) {
    const float h = ImGui::GetFrameHeight() * 0.82f, w = ListMenuW() - ListBigW() - 4.0f;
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
    if (hov) ImGui::SetTooltip("Επιλογές της λίστας: φύλλο Excel (πλήρης οθόνη ή παράθυρο), στήλες με τύπους, εξαγωγή σε Excel,\nαθροίσματα (Σ) και αρίθμηση γραμμών");
    return pressed;
}
// the menu itself (opened with OpenPopup("##listmenu") in the same ID scope); true when «Εξαγωγή σε Excel» was chosen
static int ListMenuPopup(const std::string& listId, bool hasNumbers, std::map<ImGuiID, std::shared_ptr<ListView::Table>>& tables) {
    int excel = 0;
    if (!ImGui::BeginPopup("##listmenu")) return 0;
    if (ImGui::MenuItem("Φύλλο Excel σε πλήρη οθόνη")) excel = 2;
    {   const size_t nf = SheetColsOf(listId).size();
        if (nf) ImGui::TextDisabled("Στήλες με τύπους: %d (αλλάζουν στο φύλλο)", (int)nf);
        else ImGui::TextDisabled("Νέες στήλες με τύπους (π.χ. E * C): στο φύλλο"); }
    ImGui::Separator();
    if (ImGui::MenuItem("Εξαγωγή σε Excel…")) excel = 1;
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
    if (g_addRowLists.count(listId)) {
        bool on = ListView::AddRowOn(listId);
        if (ImGui::Checkbox("Πρώτη γραμμή για νέα εγγραφή", &on)) SetAddRowOn(listId, on);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Η κενή γραμμή πάνω πάνω, για να γράφετε μια νέα εγγραφή κατευθείαν στη λίστα.\nΗ επιλογή κρατιέται για αυτή τη λίστα.");
        ImGui::Separator();
    }
    CellText("Γραμμές ανά σελίδα:"); ImGui::SameLine();
    {   const int rows = ListRowsPref(listId);
        for (int v : { 0, 5, 10, kListMaxRows }) { if (v) ImGui::SameLine(); if (ImGui::RadioButton(v ? std::to_string(v).c_str() : "όσες χωρούν", rows == v)) SetListRowsPref(listId, v); } }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Το πολύ %d. Όλες οι γραμμές μαζί: στο φύλλο σε πλήρη οθόνη.", kListMaxRows);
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
    ImGui::SetNextItemWidth(280); UiInputTextWithHint("##cfq", "Αναζήτηση τιμής...", search, sizeof(search));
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
float ListView::HeightFor(int rows) {
    const float line = ImGui::GetTextLineHeight(), pad = ImGui::GetStyle().CellPadding.y * 2.0f;
    return ImGui::GetFrameHeight() * 0.82f + ImGui::GetStyle().ItemSpacing.y + line * 2.0f + pad + 6.0f + (line + pad + 1.0f) * (float)std::max(1, rows) + 3.0f;
}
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
        t.bigClick = ListBigButton("##big") || t.bigClick; ImGui::SameLine(0, 4.0f);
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
    bool hasRow = !SheetRowSumOf(id_).empty(); for (auto& nc : nums_) if (nc.row) hasRow = true;   // the table's own row total counts too
    t.vert = st.mode == 1 || st.mode == 2;
    t.horiz = (st.mode == 1 || st.mode == 3) && hasRow && !t.noRowSums;
    t.extraCol = -1; t.dataRow = -1; t.inData = false; t.pushedFont = false;
    // every list looks and works the same: lines, striped rows, columns that resize and hide. It fits the screen: no sideways scrolling
    flags = (flags & ImGuiTableFlags_ScrollY) | ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_Hideable;
    {   auto& fc = SheetColsOf(id_); bool legacy = false;                    // an old sheets.ini: letters in the definition order -> names
        for (auto& c : fc) legacy = legacy || c.legacy;
        if (legacy) { SheetRefs dr; for (int l = 0; l < n_; l++) if (defs_[l].arrows && defs_[l].name[0]) { dr.logical.push_back(l); dr.names.push_back(defs_[l].name); }
                      for (auto& c : fc) if (c.legacy) { c.expr = SheetToNames(c.expr, dr, fc); c.legacy = false; }
                      SheetTouch(); } }
    t.nx = (int)SheetColsOf(id_).size();                                 // the list's formula columns, after its own
    if (!ImGui::BeginTable(tableId, ncols + t.nx + (t.horiz ? 1 : 0), flags, osz)) {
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
// a formula column's width: its widest value or its name (measured with the rows), at the font of now
static float FxWidth(const ListView::Table& tb, int k) {
    const float base = k < (int)tb.fxW.size() && tb.fxW[k] > 0.0f ? tb.fxW[k] : 90.0f;
    return std::floor(std::max(60.0f, base) * ListFontNow(tb)) + ImGui::GetStyle().CellPadding.x * 2.0f;
}

void ListView::SetupColumns(Table& tb) {
    ImGuiTable* t = ImGui::GetCurrentTable();
    const int n = n_;
    const ListColDef* defs = defs_;
    std::vector<float> fin(n, -1.0f);                       // the width of each place (display order), -1 = let it be
    const std::string sumHdr = RowHeader();
    const float sumColW = std::max(ImGui::CalcTextSize(sumHdr.c_str()).x, ImGui::CalcTextSize(PartsN() > 1 ? "-00.000,00 € | 00.000,00 €" : "").x) + ImGui::GetStyle().CellPadding.x * 2.0f + 14.0f;
    const bool horiz = tb.horiz && t->ColumnsCount == n + tb.nx + 1;
    if (t) {
        const float kMaxCol = 420.0f, pad = ImGui::GetStyle().CellPadding.x * 2.0f + 1.0f;
        const float fs = ListFontNow(tb);                                    // this frame's font: sizes below are at 100%
        float avail = t->OuterRect.GetWidth() - ((t->Flags & ImGuiTableFlags_ScrollY) && t->InnerWindow && t->InnerWindow->ScrollbarY ? ImGui::GetStyle().ScrollbarSize : 0.0f) - 4.0f - (horiz ? sumColW + pad : 0.0f);
        for (int k = 0; k < tb.nx; k++) avail -= FxWidth(tb, k) + pad;      // the formula columns keep their own widths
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
            if (l < (int)colShare.size()) { w[d] = colShare[l]; hdr[d] = 0.0f; }          // tables that line up: the same widths whatever they hold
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
    for (int pos = 0; pos < n; pos++) if (std::find(offCols.begin(), offCols.end(), order[pos]) != offCols.end()) ImGui::TableSetColumnEnabled(pos, false);
    {   const auto& fcols = SheetColsOf(id_);                             // the formula columns: after the list's own, in their order
        for (int k = 0; k < tb.nx; k++) {
            const std::string lab = (k < (int)fcols.size() ? fcols[k].name : std::string()) + "###lf" + std::to_string(k);
            ImGui::TableSetupColumn(lab.c_str(), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoSort, FxWidth(tb, k));
        }
    }
    if (!t) return;
    if (horiz) { ImGui::TableSetupColumn((sumHdr + "###lcsum").c_str(), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_NoHide, sumColW); tb.extraCol = n + tb.nx; }
    for (int d = 0; d < n && d < t->ColumnsCount; d++)
        if (fin[d] > 0.0f && std::fabs(t->Columns[d].WidthRequest - fin[d]) > 0.5f) t->Columns[d].WidthRequest = fin[d];
}

// The header row: each column's full name (press and drag it sideways to move the column), then ▲ ▼ and the filter.
// Before it: the automatic page size (as many rows as fit), and the measuring of the rows (widths, sums).
void ListView::HeaderRow(Table& tb) {
    const ListColDef* defs = defs_;
    // The page size. Chosen by the person (lists.ini): that. Else as many rows as fit between the table's top and the bottom of
    // the visible window (a list far down a scrolling page: one screen's worth), never more than kListMaxRows.
    // Pages and their buttons appear only when there are more rows than that.
    const int under = footRows + std::min(tb.addDrawn, 8); tb.addDrawn = 0;
    pager.listId = id_;
    if (const int chosen = ListRowsPref(id_); chosen > 0) { if (pager.pageSize != chosen) { pager.pageSize = chosen; pager.Reset(); } }
    else if (ImGuiTable* t = ImGui::GetCurrentTable(); t && !(t->OuterWindow->Flags & ImGuiWindowFlags_AlwaysAutoResize)) {
        const float line = ImGui::GetTextLineHeight(), pad = ImGui::GetStyle().CellPadding.y * 2.0f, rowH = line + pad + 1.0f, headH = line * 2.0f + pad + 6.0f;
        const bool scroll = (t->Flags & ImGuiTableFlags_ScrollY) != 0;
        const Sums& ss = SumsOf(id_);
        ImGuiWindow* w = t->OuterWindow;
        const float visH = w->InnerClipRect.GetHeight();
        const float top = t->OuterRect.Min.y - w->InnerClipRect.Min.y + w->Scroll.y;          // the table's top in the window's content (does not move when it scrolls)
        float room = scroll ? t->OuterRect.GetHeight() : visH - top - ImGui::GetFrameHeightWithSpacing() * 1.6f;
        if (!scroll && room < visH * 0.45f) room = visH * 0.8f;                                 // far down a long page: a screen's worth
        const float key = room - rowH * (float)under + (float)ss.mode * 0.001f;
        if (!pager.autoFit || std::fabs(key - pager.autoKey) > rowH * 0.5f) {
            pager.autoRows = std::clamp((int)((room - headH) / rowH) - under - ((ss.mode == 1 || ss.mode == 2) ? 1 : 0), 3, kListMaxRows);      // the «Σύνολο» row takes one line
            pager.autoFit = true; pager.autoKey = key;
        }
        if (pager.autoRows != pager.pageSize) { pager.offset = pager.offset / pager.autoRows * pager.autoRows; pager.pageSize = pager.autoRows; }
    }
    else if (pager.pageSize > kListMaxRows || pager.pageSize < 1) { pager.pageSize = kListMaxRows; pager.Reset(); }      // a window that grows with its contents
    tb.enabled.clear();
    for (int d = 0; d < (int)order.size(); d++) tb.enabled.push_back((ImGui::TableGetColumnFlags(d) & ImGuiTableColumnFlags_IsEnabled) ? 1 : 0);
    // ---- measure the rows' text and work out the sums, once per change of data / page / filters / sort / sum mode
    if (data.texts) {
        const Sums& ss = SumsOf(id_);
        std::string key = std::to_string(g_app.conn->dataVersion()) + "|" + std::to_string(g_app.reloadGen) + "|" + std::to_string(pager.offset) + "|" +
                          std::to_string(pager.pageSize) + "|" + std::to_string(ss.mode) + (ss.allPages ? "A" : "P") + "|" + SortKeyStr(sort.keys) + "|" + ListFilterKey(*this) +
                          (IdxOf(id_).on ? (IdxOf(id_).follow ? "|IF" : "|I") : "") + "|S" + std::to_string(SheetGen());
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
            {   // the formula columns: their values on this page, their widths, and (with the sums on) their sums
                const auto& fcols = SheetColsOf(id_); const SheetRefs refs = Refs();
                tb.fx.clear(); tb.fxW.assign(fcols.size(), 0.0f); tb.fxSum.assign(fcols.size(), 0.0); tb.fxNum.assign(fcols.size(), 0);
                for (size_t k = 0; k < fcols.size(); k++) tb.fxW[k] = ImGui::CalcTextSize(fcols[k].name.c_str()).x / fsNow + 16.0f;
                SheetCalc calc(refs, fcols, rows);                               // all the rows: C:C adds up every page
                for (size_t i = from; i < to && !fcols.empty(); i++) {
                    tb.fx.push_back(calc.Row(i));
                    for (size_t k = 0; k < fcols.size(); k++) tb.fxW[k] = std::max(tb.fxW[k], std::min(ImGui::CalcTextSize(tb.fx.back()[k].text.c_str()).x / fsNow + 12.0f, 300.0f));
                }
                if (!fcols.empty() && ss.mode != 0) {
                    const size_t a = ss.allPages ? 0 : from, b = ss.allPages ? rows.size() : to;
                    for (size_t i = a; i < b; i++) { const auto& v = calc.Row(i);
                        for (size_t k = 0; k < v.size(); k++) if (v[k].isNum) { tb.fxSum[k] += v[k].num; tb.fxNum[k] = 1; } }
                }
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
            // the table's own row total (set in the sheet): worked out here from the rows, so it may use formula columns too
            if (ss.mode != 0 && !SheetRowSumOf(id_).empty()) {
                std::vector<SheetCol> c2 = SheetColsOf(id_); SheetCol sc; sc.name = "Σ"; sc.expr = SheetRowSumOf(id_); c2.push_back(sc);
                const SheetRefs refs2 = Refs(); SheetCalc calc2(refs2, c2, rows); const int last = (int)c2.size() - 1;
                tb.rowSum.clear(); tb.parts = 1; tb.anyNum = true; tb.grand = { 0, 0 };
                for (size_t i = from; i < to; i++) { const SheetVal& v = calc2.Get(i, last); tb.rowSum.push_back({ v.isNum ? v.num : 0.0, 0.0 }); }
                const size_t a = ss.allPages ? 0 : from, b = ss.allPages ? rows.size() : to;
                for (size_t i = a; i < b; i++) { const SheetVal& v = calc2.Get(i, last); if (v.isNum) tb.grand[0] += v.num; }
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
    {   const auto& fcols = SheetColsOf(id_); const SheetRefs refs = Refs();
        for (int k = 0; k < tb.nx && k < (int)fcols.size(); k++) {
            if (!ImGui::TableSetColumnIndex(n + k)) continue;
            const SheetCol& c = fcols[k];
            ImGui::TextColored(c.color ? ImGui::ColorConvertU32ToFloat4(c.color | 0xFF000000u) : accent, "%s", ShowDate(c.name).c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Στήλη %s με τύπο:  = %s\nΑλλάζει στο φύλλο της λίστας (το κουμπί μεγέθυνσης ή «...» → Φύλλο Excel).",
                                                          SheetLetter((int)refs.logical.size() + k).c_str(), SheetToLetters(c.expr, refs, fcols).c_str());
        }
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
struct ListView::Draft {
    int uid = 0; AddVals vals; int editing = -1; bool focus = false; std::string err; char buf[512] = ""; bool tried = false; bool choosing = false; int openChoice = -1;
    int leftFrame = -100, seen = -100, focusFrame = -100, askFrame = -100; bool got = false;      // got: the text box took the keyboard since the cell was clicked
    bool Active() const { return editing >= 0 || choosing || openChoice >= 0; }
    // the click that left a cell has not landed yet
    bool Holding() const { const int f = ImGui::GetFrameCount(); return f - leftFrame <= 2 || (ImGui::IsMouseDown(0) && f - leftFrame < 600); }
    bool Empty(const std::vector<AddField>& fields) const {
        for (auto& f : fields) { auto it = vals.find(f.col); if (it == vals.end()) continue; const std::string t = VTrim(it->second); if (!t.empty() && t != f.def) return false; }
        return true;
    }
};
// each list's new rows, kept until the app closes. One set per list object: two buildings' lists never share them
static std::vector<std::shared_ptr<ListView::Draft>>& DraftsOf(const std::string& id) { static std::map<std::string, std::vector<std::shared_ptr<ListView::Draft>>> s; return s[id]; }
void ListView::AddRow(const std::vector<int>& writable, const std::function<bool(const AddVals&, std::string& err)>& commit) {
    std::vector<AddField> f; for (int c : writable) { AddField a; a.col = c; f.push_back(a); }
    AddRow(f, commit);
}
// the row's own buttons at its right end: green ✓ saves, red × drops it (with words when there is room). 0 nothing, 1 save, 2 cancel
static float AddRowButtonsW(bool words) {
    const float h = ImGui::GetTextLineHeight();
    return words ? ImGui::CalcTextSize("Αποθήκευση").x + ImGui::CalcTextSize("Άκυρο").x + h * 2.0f + 4.0f : h * 3.2f + 4.0f;
}
static int AddRowButtons(float right, float y, bool words, const std::string& tip) {
    const float h = ImGui::GetTextLineHeight(); int hit = 0; ImDrawList* dl = ImGui::GetWindowDrawList();
    const float w1 = words ? ImGui::CalcTextSize("Αποθήκευση").x + h : h * 1.6f, w2 = words ? ImGui::CalcTextSize("Άκυρο").x + h : h * 1.6f;
    auto one = [&](const char* id, const char* word, float x, float w, ImU32 col, ImU32 hot, bool tick) {
        ImGui::SetCursorScreenPos(ImVec2(x, y)); const bool press = ImGui::InvisibleButton(id, ImVec2(w, h)); const bool hov = ImGui::IsItemHovered();
        const ImVec2 a(x, y), b(x + w, y + h); dl->AddRectFilled(a, b, hov ? hot : col, 4.0f);
        const ImU32 ink = IM_COL32(255, 255, 255, 255); const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f); const float r = h * 0.26f;
        if (words) { const ImVec2 ts = ImGui::CalcTextSize(word); dl->AddText(ImVec2(c.x - ts.x * 0.5f, a.y), ink, word); }
        else if (tick) { const ImVec2 p[3] = { ImVec2(c.x - r, c.y), ImVec2(c.x - r * 0.25f, c.y + r * 0.8f), ImVec2(c.x + r * 1.1f, c.y - r * 0.8f) }; dl->AddPolyline(p, 3, ink, 0, 2.0f); }
        else { dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), ink, 2.0f); dl->AddLine(ImVec2(c.x + r, c.y - r), ImVec2(c.x - r, c.y + r), ink, 2.0f); }
        return press; };
    if (one("##addsave", "Αποθήκευση", right - w2 - 4.0f - w1, w1, IM_COL32(38, 135, 75, 255), IM_COL32(50, 170, 95, 255), true)) hit = 1;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip.empty() ? "Αποθήκευση της νέας γραμμής" : ShowDate(tip).c_str());
    if (one("##addcancel", "Άκυρο", right - w2, w2, IM_COL32(165, 50, 45, 255), IM_COL32(205, 65, 58, 255), false)) hit = 2;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ακύρωση: σβήνει ό,τι γράφτηκε στη νέα γραμμή");
    return hit;
}
// how to fill a cell, when the screen did not say: from its check (the same functions the forms use)
static std::string AddHowOf(const ListView::AddField& f) {
    if (!f.how.empty()) return f.how;
    if (!f.choices.empty() || f.search) return "Διαλέξτε από τη λίστα.";
    using Fn = std::string (*)(const std::string&);
    if (const Fn* p = f.check.target<Fn>()) {
        if (*p == &CheckPhone) return "Τηλέφωνο";
        if (*p == &CheckEmail) return "Email";
        if (*p == &CheckIban) return "IBAN";
        if (*p == &CheckAfm) return "ΑΦΜ";
        if (*p == &CheckTk) return "Τ.Κ.";
        if (*p == &CheckMoneyNonNeg) return "Ποσό σε €, 0 ή περισσότερο: π.χ. 25 ή 12,50.";
    }
    return f.hint ? std::string("Κείμενο: ") + f.hint + "." : "Κείμενο.";
}
static bool AddIsNumber(const ListView::AddField& f) {
    if (f.number) return true;
    using Fn = std::string (*)(const std::string&);
    const Fn* p = f.check.target<Fn>(); return p && *p == &CheckMoneyNonNeg;
}
void ListView::AddRow(const std::vector<AddField>& fields, const std::function<bool(const AddVals&, std::string& err)>& commit) {
    if (!cur_ || !cur_->inData) return;
    g_addRowLists.insert(id_);                                           // its «...» menu may turn it off
    if (!AddRowOn(id_)) return;
    char self[32]; std::snprintf(self, sizeof self, "#%p", (const void*)this);
    auto& rows = DraftsOf(id_ + self);
    auto fresh = [&] { static int uid = 0; rows.push_back(std::make_shared<Draft>()); rows.back()->uid = ++uid; };
    // the written ones stay in the order they were made; under them always one empty row, once nobody writes in the last one
    for (size_t i = 0; i + 1 < rows.size(); ) { const Draft& d = *rows[i]; if (d.Empty(fields) && !d.Active() && !d.Holding()) rows.erase(rows.begin() + i); else i++; }
    if (rows.empty() || (!rows.back()->Empty(fields) && !rows.back()->Active() && !rows.back()->Holding())) fresh();
    bool writing = false; const auto now = rows;
    for (auto& d : now) writing |= AddRowOne(d, fields, commit);
    // while one is being written, the rest of the list steps back (dimmed until the table ends, not clickable) so it stands out
    if (writing && !cur_->faded) { ImGui::BeginDisabled(true); cur_->faded = true; }
}
bool ListView::AddRowOne(const std::shared_ptr<Draft>& draft, const std::vector<AddField>& fields, const std::function<bool(const AddVals&, std::string& err)>& commit) {
    Draft& st = *draft; cur_->addDrawn++;
    // back from another page: what was written is still here, but nothing is being typed (Enter / Esc do nothing until a cell is clicked)
    const int fnow = ImGui::GetFrameCount();
    if (fnow - st.seen > 2) { st.editing = -1; st.focus = false; st.choosing = false; st.openChoice = -1; }
    st.seen = fnow;
    for (auto& f : fields) if (!f.def.empty() && !st.vals.count(f.col)) st.vals[f.col] = f.def;
    ImGui::TableNextRow();
    if (cur_->gutter > 0.0f) {
        if (cur_->dataRow < 0) { ImGuiTable* it = ImGui::GetCurrentTable(); cur_->idxTop = it && it->ColumnsCount > 0 ? it->Columns[0].ClipRect.Min.y : 0.0f; }
        ListIdxCell(*cur_, "–", false);
    }
    const bool writing = st.editing >= 0 || st.choosing;
    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(writing ? ImVec4(0.22f, 0.40f, 0.26f, 0.75f) : ImVec4(0.20f, 0.30f, 0.22f, 0.35f)));
    ImGui::PushID("##addrow"); ImGui::PushID(st.uid);
    auto trimmed = [&]() { AddVals v; for (auto& [c, t] : st.vals) { const size_t a = t.find_first_not_of(" \t"), b = t.find_last_not_of(" \t"); if (a != std::string::npos) v[c] = t.substr(a, b - a + 1); } return v; };
    auto nameOf = [&](int c) { std::string n = c >= 0 && c < n_ ? defs_[c].name : ""; return n; };
    // what is wrong with the row now: cells typed wrong, then needed cells left empty
    auto problems = [&](const AddVals& v, std::map<int, std::string>* perCell) {
        std::string wrong, missing;
        for (auto& f : fields) {
            auto it = v.find(f.col); const std::string t = it == v.end() ? std::string() : it->second;
            std::string why;
            if (!t.empty() && !f.choices.empty() && std::find(f.choices.begin(), f.choices.end(), t) == f.choices.end()) why = "Διαλέξτε από τη λίστα.";
            else if (!t.empty() && f.search) { const auto m = f.search(t); if (std::find(m.begin(), m.end(), t) == m.end()) why = "Διαλέξτε από τη λίστα."; }
            else if (!t.empty() && f.check) why = f.check(t);
            if (!why.empty()) { if (perCell) (*perCell)[f.col] = why; if (wrong.empty()) wrong = nameOf(f.col) + ": " + why; }
            else if (t.empty() && f.required && f.required(v)) { if (perCell) (*perCell)[f.col] = "Υποχρεωτικό."; missing += (missing.empty() ? "" : ", ") + nameOf(f.col); }
        }
        if (!wrong.empty()) return wrong;
        if (!missing.empty()) return "Λείπει: " + missing + ".";
        return std::string();
    };
    const AddVals now = trimmed();
    std::map<int, std::string> cellErr; const std::string rowErr = problems(now, &cellErr);
    const bool typed = !st.Empty(fields);
    // Enter: when every cell is right, «Να προστεθεί;» with what was written (Enter again adds it, Esc goes back to the row)
    auto save = [&] {
        st.err.clear(); st.tried = true;
        const AddVals v = trimmed();
        bool any = false; for (auto& f : fields) { auto it = v.find(f.col); if (it != v.end() && it->second != f.def) any = true; }
        if (!any) { st.err = "Γράψτε πρώτα τα στοιχεία της νέας εγγραφής."; return; }
        const std::string why = problems(v, nullptr);
        if (!why.empty()) { st.err = why; return; }
        std::vector<FieldDiff> shown;
        for (auto& f : fields) { auto it = v.find(f.col); if (it != v.end()) shown.push_back({ nameOf(f.col), "-", it->second }); }
        auto sp = draft; auto cm = commit;
        st.editing = -1;
        RequestConfirm("Νέα εγγραφή: να προστεθεί;", shown, [sp, cm, v]() {
            if (cm(v, sp->err)) { sp->vals.clear(); sp->editing = -1; sp->err.clear(); sp->tried = false; }
            else if (sp->err.empty()) sp->err = "Δεν αποθηκεύτηκε.";
        });
    };
    // the text cells in order, for Tab / Shift+Tab
    std::vector<int> textCols; for (auto& f : fields) if (f.choices.empty() && !f.search && !f.extra && Col(f.col)) textCols.push_back(f.col);
    auto step = [&](int from, int dir) {
        for (size_t i = 0; i < textCols.size(); i++) if (textCols[i] == from) return textCols[(i + textCols.size() + dir) % textCols.size()];
        return textCols.empty() ? -1 : textCols[0];
    };
    // at rest (nothing written, nothing chosen): no cells, one band over the row; a click opens the row for writing
    const bool holding = st.Holding();
    if (!holding) st.leftFrame = -100000;
    if (st.editing < 0 && !st.choosing && !typed && !holding) {
        st.err.clear(); st.tried = false;
        ImGuiTable* it = ImGui::GetCurrentTable();
        int firstVis = -1; for (int d = 0; it && d < it->ColumnsCount; d++) if (it->Columns[d].IsEnabled) { firstVis = d; break; }
        if (it && firstVis >= 0 && ImGui::TableSetColumnIndex(firstVis)) {
            const bool click = ImGui::Selectable("##newrow", false, ImGuiSelectableFlags_SpanAllColumns, ImVec2(0, ImGui::GetTextLineHeight()));
            cur_->idleHover = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
            const bool click2 = cur_->idleHover && ImGui::IsMouseReleased(0) && !ImGui::IsMouseDragging(0);   // also when something else still held the mouse
            cur_->idleWin = ImGui::GetCurrentWindow(); cur_->idleClip = it->InnerClipRect;
            cur_->idleRect = ImRect(ImVec2(it->WorkRect.Min.x, ImGui::GetItemRectMin().y - ImGui::GetStyle().CellPadding.y), ImVec2(it->WorkRect.Max.x, ImGui::GetItemRectMax().y + ImGui::GetStyle().CellPadding.y));
            if (click || click2) {
                if (!textCols.empty()) { st.editing = textCols[0]; st.focus = true; }
                else if (!fields.empty() && (!fields[0].choices.empty() || fields[0].search)) { st.choosing = true; st.openChoice = fields[0].col; }
            }
        }
        ImGui::PopID(); ImGui::PopID();
        return st.Active();
    }
    bool first = true, cancel = false, popup = false;
    // where the row's buttons go: the last column on screen (over its end; a cell to write in there gives them the room)
    int lastD = -1; ImGuiTable* itb = ImGui::GetCurrentTable();
    for (int d = 0; itb && d < (int)order.size() && d < itb->ColumnsCount; d++) if (itb->Columns[d].IsEnabled) lastD = d;
    const int lastCol = lastD >= 0 ? order[lastD] : -1;
    const bool lastFree = std::none_of(fields.begin(), fields.end(), [&](const AddField& f) { return f.col == lastCol; });
    const bool words = lastFree && lastD >= 0 && itb->Columns[lastD].WorkMaxX - itb->Columns[lastD].WorkMinX >= AddRowButtonsW(true);
    auto roomOf = [&](int c) { return std::max(8.0f, ImGui::GetContentRegionAvail().x - (c == lastCol ? AddRowButtonsW(words) + 6.0f : 0.0f)); };
    // a cell is taken at the press: also when the press ended the typing in another cell
    auto taken = [&](bool click) { return click || (ImGui::IsMouseClicked(0) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax())); };
    for (auto& f : fields) {
        const int c = f.col;
        if (!Col(c)) continue;
        ImGui::PushID(c);
        const std::string t = st.vals.count(c) ? st.vals[c] : std::string();
        const bool need = f.required && f.required(now);
        const std::string how = AddHowOf(f);
        auto ce = cellErr.find(c);
        const bool bad = ce != cellErr.end() && (!t.empty() || st.tried);
        if (bad) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(150, 50, 45, 120));
        else if (need && t.empty()) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(150, 120, 40, 60));
        if (f.extra) {                                                       // «Επιπλέον»: a click opens a window of name = value lines
            static std::vector<std::pair<TextBuf, TextBuf>> rows;
            const std::string shown = (t.empty() ? "+ " + nameOf(c) + "…" : ExtraText(t)) + "##ex";
            ImGui::PushStyleColor(ImGuiCol_Text, t.empty() ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
            if (ImGui::Selectable(shown.c_str(), false, 0, ImVec2(roomOf(c), 0))) {
                rows.clear(); for (auto& [k, x] : ExtraFromJson(t)) { rows.emplace_back(); rows.back().first.set(k); rows.back().second.set(x); }
                rows.emplace_back(); st.editing = -1; st.choosing = true; ImGui::OpenPopup("Επιπλέον στοιχεία##addx");
            }
            ImGui::PopStyleColor();
            ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
            if (BeginModalFit("Επιπλέον στοιχεία##addx", nullptr, ImGuiWindowFlags_None)) {
                popup = true;
                ImGui::TextDisabled("Ό,τι θέλετε: ένα όνομα και η τιμή του σε κάθε γραμμή.");
                for (size_t i = 0; i < rows.size(); ) {
                    ImGui::PushID((int)i);
                    ImGui::SetNextItemWidth(170); UiInputTextWithHint("##k", "όνομα (π.χ. Όροφος)", rows[i].first.data, sizeof(rows[i].first.data)); ImGui::SameLine();
                    ImGui::SetNextItemWidth(260); UiInputTextWithHint("##v", "τιμή", rows[i].second.data, sizeof(rows[i].second.data)); ImGui::SameLine();
                    const bool gone = ImGui::SmallButton("x");
                    ImGui::PopID();
                    if (gone) rows.erase(rows.begin() + i); else i++;
                }
                if (ImGui::SmallButton("+ Γραμμή")) rows.emplace_back();
                ImGui::Spacing();
                static bool typedLast = false;                               // Enter that ends typing in a box is not «OK»
                const bool enterOk = ImGui::IsKeyPressed(ImGuiKey_Enter, false) && !ImGui::IsAnyItemActive() && !typedLast;
                typedLast = ImGui::IsAnyItemActive();
                if (ImGui::Button("OK", ImVec2(120, 0)) || enterOk) {
                    ExtraList xl; for (auto& [k, x] : rows) { const std::string kk = VTrim(k.str()), vv = VTrim(x.str()); if (!kk.empty() || !vv.empty()) xl.push_back({ kk.empty() ? "Σημείωση" : kk, vv }); }
                    if (xl.empty()) st.vals.erase(c); else st.vals[c] = ExtraToJson(xl);
                    st.err.clear(); ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine(); if (ImGui::Button("Άκυρο", ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        } else if (!f.choices.empty() || f.search) {                                // a dropdown: one click opens it
            const std::string shown = (t.empty() ? "+ " + nameOf(c) + (need ? " *" : "") + " (διαλέξτε…)" : t) + "##ch";
            ImGui::PushStyleColor(ImGuiCol_Text, t.empty() ? ImVec4(0.95f, 0.75f, 0.35f, 0.9f) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
            if (ImGui::Selectable(shown.c_str(), false, 0, ImVec2(roomOf(c), 0)) || st.openChoice == c) { st.editing = -1; st.openChoice = -1; st.choosing = true; ImGui::OpenPopup("##choices"); }
            ImGui::PopStyleColor();
            if (ImGui::BeginPopup("##choices")) {
                popup = true;
                auto pickIt = [&](const std::string& o) { st.vals[c] = o; st.err.clear(); if (!textCols.empty()) { st.editing = textCols[0]; st.focus = true; } };
                if (f.search) {        // a search box: only what matches is asked for (30 at most)
                    static char q[128] = ""; if (ImGui::IsWindowAppearing()) { q[0] = 0; ImGui::SetKeyboardFocusHere(); }
                    ImGui::SetNextItemWidth(260); ImGui::InputTextWithHint("##chq", "αναζήτηση…", q, sizeof q);
                    if (!t.empty() && ImGui::Selectable("— κανένας##chnone")) { st.vals[c].clear(); st.err.clear(); ImGui::CloseCurrentPopup(); }
                    if (f.searchPage && f.searchCount) {      // paged, in a box of fixed height: never longer than the screen
                        constexpr int kPer = 8; static int page = 0; static std::string lastQ;
                        if (ImGui::IsWindowAppearing() || lastQ != q) { page = 0; lastQ = q; }
                        const int total = f.searchCount(q), pages = std::max(1, (total + kPer - 1) / kPer);
                        if (page >= pages) page = pages - 1;
                        ImGui::TextDisabled("%s", total == 0 ? "Κανένα αποτέλεσμα." : q[0] ? (std::to_string(total) + " βρέθηκαν").c_str() : "Πρόσφατοι πρώτα · γράψτε για αναζήτηση σε όλα τα στοιχεία");
                        const float rowH = ImGui::GetTextLineHeightWithSpacing() * 2.0f;
                        ImGui::BeginChild("##chlist", ImVec2(340, rowH * (float)std::clamp(total - page * kPer, 1, kPer) + 4));
                        int k = 0;
                        for (auto& [name, detail] : f.searchPage(q, page * kPer, kPer)) {
                            ImGui::PushID(k++);
                            if (ImGui::Selectable("##o", name == t, 0, ImVec2(0, rowH - 2))) { pickIt(name); ImGui::CloseCurrentPopup(); }
                            ImGui::SameLine(8); ImGui::BeginGroup(); CellText(name.c_str()); ImGui::TextDisabled("%s", detail.empty() ? " " : detail.c_str()); ImGui::EndGroup();
                            ImGui::PopID();
                        }
                        ImGui::EndChild();
                        if (pages > 1) {
                            ImGui::BeginDisabled(page <= 0); if (ImGui::ArrowButton("##chprev", ImGuiDir_Left)) page--; ImGui::EndDisabled();
                            ImGui::SameLine(); ImGui::Text("Σελίδα %d / %d", page + 1, pages);
                            ImGui::SameLine(); ImGui::BeginDisabled(page + 1 >= pages); if (ImGui::ArrowButton("##chnext", ImGuiDir_Right)) page++; ImGui::EndDisabled();
                        }
                    } else {
                    const auto m = f.search(q);
                    if (m.empty()) ImGui::TextDisabled("Κανένα αποτέλεσμα.");
                    ImGui::BeginChild("##chlist", ImVec2(300, std::min(m.size(), (size_t)10) * ImGui::GetTextLineHeightWithSpacing() + 4));
                    for (auto& o : m) if (ImGui::Selectable(o.c_str(), o == t)) { pickIt(o); ImGui::CloseCurrentPopup(); }
                    ImGui::EndChild();
                    }
                } else
                for (auto& o : f.choices) if (ImGui::Selectable(o.c_str(), o == t)) pickIt(o);
                ImGui::EndPopup();
            }
        } else if (st.editing == c) {
            // ImGui drops the request while the same press still holds something else (it ended the typing in another cell): asked again until it is taken
            if (st.focus) { std::snprintf(st.buf, sizeof(st.buf), "%s", t.c_str()); st.focus = false; st.got = false; st.askFrame = fnow; st.focusFrame = -100; }
            if (!st.got && fnow - st.focusFrame > 2 && fnow - st.askFrame < 120) { ImGui::SetKeyboardFocusHere(); st.focusFrame = fnow; }
            ImGui::SetNextItemWidth(roomOf(c));
            const std::string hint = nameOf(c);                              // just the column's name inside the empty cell: no instructions
            const bool enter = AddIsNumber(f) ? UiInputNumberWithHint("##w", hint.c_str(), st.buf, sizeof(st.buf), ImGuiInputTextFlags_EnterReturnsTrue)
                                              : UiInputTextWithHint("##w", hint.c_str(), st.buf, sizeof(st.buf), ImGuiInputTextFlags_EnterReturnsTrue);
            st.vals[c] = st.buf; if (ImGui::IsItemActive()) st.got = true;
            if (ImGui::IsItemActive() || enter) st.err.clear();
            if (enter) { save(); if (!st.err.empty()) { st.focus = true; st.editing = c; } }
            else if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) { st.editing = step(c, ImGui::GetIO().KeyShift ? -1 : 1); st.focus = true; }
            else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && (ImGui::IsItemActive() || ImGui::IsItemDeactivated())) cancel = true;   // Esc while typing: the new row is dropped (the text box lets go in the same frame)
            else if (ImGui::IsItemDeactivated() && !st.focus) { st.editing = -1; st.leftFrame = fnow; }      // left by a click elsewhere: what was written stays
            else if (!ImGui::IsItemActive() && !st.focus && fnow - st.focusFrame > 5) st.editing = -1;            // nobody is typing (a window came in front)
        } else {
            const bool lead = !textCols.empty() && c == textCols[0];          // the first text cell says what the row is
            const std::string shown = !t.empty() ? t : (lead ? "+ νέα εγγραφή: " : "+ ") + nameOf(c) + (need ? " *" : "");
            ImGui::PushStyleColor(ImGuiCol_Text, t.empty() ? (need ? ImVec4(0.95f, 0.75f, 0.35f, 0.9f) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
            if (taken(ImGui::Selectable((shown + "##c").c_str(), false, 0, ImVec2(roomOf(c), 0)))) { st.editing = c; st.focus = true; }
            ImGui::PopStyleColor();
        }
        if (ImGui::IsItemHovered() && st.editing != c && bad) {
            ImGui::SetTooltip("%s", ce->second.c_str());
        }
        if (first && (!st.err.empty() || (typed && !rowErr.empty()))) {
            ImGui::SameLine(); ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.40f, 1), "(!)");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", !st.err.empty() ? ShowDate(st.err).c_str() : rowErr.c_str());
        }
        first = false;
        ImGui::PopID();
    }
    st.choosing = popup; st.openChoice = -1;
    // its own buttons, always there while something is written: the only way to save or drop it once nobody is typing
    if (lastD >= 0 && ImGui::TableSetColumnIndex(lastD)) {
        const int hit = AddRowButtons(itb->Columns[lastD].WorkMaxX, itb->RowPosY1 + ImGui::GetStyle().CellPadding.y, words, !st.err.empty() ? st.err : rowErr);
        if (hit == 1) save(); else if (hit == 2) cancel = true;
        // a waiting row is opened again by a click anywhere on it, not only on a cell's own text
        const ImRect band(ImVec2(itb->InnerClipRect.Min.x, itb->RowPosY1), ImVec2(itb->InnerClipRect.Max.x, itb->RowPosY1 + ImGui::GetTextLineHeight() + ImGui::GetStyle().CellPadding.y * 2.0f));
        if (!hit && !cancel && !st.Active() && !popup && !textCols.empty() && ImGui::IsMouseClicked(0) && !ImGui::IsAnyItemHovered() && band.Contains(ImGui::GetIO().MousePos) &&
            ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) { st.editing = textCols[0]; st.focus = true; }
    }
    if (cancel) { st.vals.clear(); st.err.clear(); st.tried = false; st.editing = -1; st.choosing = false; st.openChoice = -1; }
    ImGui::PopID(); ImGui::PopID();
    return writing && !cancel;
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
    FillFormulas(*cur_);
}

// a row's formula cells, as FillRowSum: filled when the row starts, then the row is the list's again
void ListView::FillFormulas(Table& t) {
    if (t.nx <= 0 || t.dataRow < 0 || t.dataRow >= (int)t.fx.size() || t.noRowSums) return;
    ImGuiTable* tb = ImGui::GetCurrentTable();
    if (!tb) return;
    const auto& fcols = SheetColsOf(id_); const auto& v = t.fx[t.dataRow];
    bool any = false;
    for (int k = 0; k < t.nx && k < (int)v.size() && k < (int)fcols.size(); k++) {
        if (!ImGui::TableSetColumnIndex(n_ + k)) continue;
        any = true;
        if (fcols[k].color) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, (fcols[k].color & 0x00FFFFFFu) | 0x45000000u);
        if (!v[k].err.empty()) { ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.40f, 1), "%s", ShowDate(v[k].text).c_str()); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ShowDate(v[k].err).c_str()); }
        else ImGui::TextUnformatted(ShowDate(v[k].text).c_str());
    }
    if (any) { ImGui::TableEndCell(tb); tb->CurrentColumn = -1; }
}

void ListView::End() {
    if (!cur_) return;
    Table& tb = *cur_; cur_ = nullptr;
    if (tb.faded) { ImGui::EndDisabled(); tb.faded = false; }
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
                if (d >= (int)order.size() && d < (int)order.size() + tb.nx) {
                    const int k = d - (int)order.size(); const auto& fcols = SheetColsOf(id_);
                    if (k < (int)tb.fxNum.size() && k < (int)fcols.size() && tb.fxNum[k] && ImGui::TableSetColumnIndex(d))
                        ImGui::TextColored(kSumCol, "%s", SheetFormat(tb.fxSum[k], fcols[k].fmt).c_str());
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
    if (tb.idleWin) {                                 // the first row at rest: one band over the whole row (no column lines), «+ νέα σειρά» in the middle
        ImDrawList* dl = tb.idleWin->DrawList;
        ImRect r = tb.idleRect; r.ClipWith(tb.idleClip);
        dl->PushClipRect(tb.idleClip.Min, tb.idleClip.Max, false);
        dl->AddRectFilled(r.Min, r.Max, tb.idleHover ? IM_COL32(46, 78, 56, 255) : IM_COL32(34, 52, 42, 255));
        const char* lab = "+ νέα σειρά";
        const ImVec2 ts = ImGui::CalcTextSize(lab);
        dl->AddText(ImVec2(r.GetCenter().x - ts.x * 0.5f, r.GetCenter().y - ts.y * 0.5f), tb.idleHover ? IM_COL32(170, 240, 180, 255) : IM_COL32(120, 200, 140, 255), lab);
        dl->PopClipRect();
        tb.idleWin = nullptr;
    }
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
const std::vector<SheetCol>* SheetWorkFor(const std::string& id);
void ListView::Export(Table& tb, const std::vector<std::vector<std::string>>& rows, bool all, const std::string& title, bool filtersKept,
                      const std::string& search, int sums, const std::vector<std::vector<double>>* nums) {
    const ListColDef* defs = defs_;
    std::vector<int> cols;                                       // the logical columns, in their place, that are shown and have a name
    for (size_t d = 0; d < order.size(); d++) {      // a column hidden only for being empty still goes out (with its empty cells)
        const int l = order[d];
        const bool emptyOnly = std::find(emptyOff.begin(), emptyOff.end(), l) != emptyOff.end();
        if (d < tb.enabled.size() && !tb.enabled[d] && !emptyOnly) continue; if (!defs[l].arrows || !defs[l].name[0]) continue; cols.push_back(l); }
    const bool numbered = IdxOf(id_).on;              // the row numbers go first, as on screen
    xlsx::Sheet sh; sh.filterRow = 1; sh.freezeRows = 1;
    sh.name = title.rfind(" - ") != std::string::npos ? title.substr(title.rfind(" - ") + 3) : title;     // the list's own name (the last part of where it is)
    const std::vector<SheetCol>* fw = SheetWorkFor(id_);                          // the formula columns go with it (as the open sheet shows them)
    const auto& fcols = fw ? *fw : SheetColsOf(id_); const SheetRefs refs = Refs();
    { std::vector<xlsx::Cell> h; if (numbered) h.push_back(xlsx::T("#", xlsx::Header)); for (int l : cols) h.push_back(xlsx::T(defs[l].name, xlsx::Header));
      for (auto& c : fcols) h.push_back(xlsx::T(c.name, xlsx::Header)); sh.rows.push_back(h); }
    std::vector<double> fxs(fcols.size(), 0.0); std::vector<char> fxn(fcols.size(), 0);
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
    SheetCalc calc(refs, fcols, rows);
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
        if (!fcols.empty()) { const auto& fv = calc.Row(i);
            for (size_t k = 0; k < fv.size(); k++) { r.push_back(fv[k].isNum ? ShownCell(fv[k].text) : xlsx::T(fv[k].text)); if (fv[k].isNum) { fxs[k] += fv[k].num; fxn[k] = 1; } } }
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
        for (size_t k = 0; k < fcols.size(); k++) r.push_back(fxn[k] ? ShownCell(SheetFormat(fxs[k], fcols[k].fmt)) : xlsx::T(""));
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
    const int menu = ListMenuPopup(id_, !nums_.empty(), tables_);
    if (menu == 2 || menu == 3 || tb.bigClick) OpenSheet(tb, menu != 3);
    tb.bigClick = false;
    const bool click = menu == 1 || tb.exportReq; tb.exportReq = false;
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
    if (BeginModalFit("Εξαγωγή σε Excel", nullptr, ImGuiWindowFlags_None)) {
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
    SheetWindow(tb, title);
    ImGui::PopID();
}

// =====================================================================================================================
// The list as a spreadsheet (the enlarge button, or «...» -> Φύλλο Excel): full screen or in a window over the app. Two
// header rows (A B C..., then the names) and a Σ row, the rows with the list's search, filters and sort, and the formula
// columns: «+ Νέα στήλη με τύπο», then its name, formula, colour and format. Every change is kept in sheets.ini at once,
// and the list itself shows the formula columns too.
// =====================================================================================================================
SheetRefs ListView::Refs() const {
    SheetRefs r;
    for (int pos = 0; pos < (int)order.size(); pos++) { const int l = order[pos];       // like Excel: the letters follow the screen
        if (l >= 0 && l < n_ && defs_[l].arrows && defs_[l].name[0]) { r.logical.push_back(l); r.names.push_back(defs_[l].name); } }
    return r;
}
namespace {
// one line of the suggestions under the formula: what it shows, what it explains, what it puts in
struct SheetSugg { std::string label, hint, insert; };
struct SheetState {
    bool open = false, full = true, appear = false; std::string list; ImGuiID table = 0;
    // the formula columns while the sheet is open: changed here, kept in sheets.ini only when closing with «Αποθήκευση»
    std::vector<SheetCol> work; bool dirty = false; int workGen = 0; int layoutGen = 0;   // layoutGen: a column moved, the table starts afresh (widths by the new places)
    // the formula bar: the column being written (-1 none, work.size() = a new one), its name and formula (with letters)
    int sel = -1, confirmDel = -1; char name[128] = ""; char expr[512] = "";
    bool focusExpr = false; int cursorTo = -1, cursor = 0, exprFrame = -100;
    std::vector<SheetSugg> sugg; int suggSel = 0; bool suggNav = false; int tokStart = 0; std::string tokWas;
    int closeStep = 0; bool closeSave = false; bool helpOpen = false; char helpQ[64] = "";
    std::string dataKey, viewKey; std::vector<std::vector<std::string>> rows; std::vector<std::vector<SheetVal>> fx;
    std::vector<double> sum; std::vector<char> isNum, isMoney; std::vector<int> count; std::vector<float> width;
    // the table's own row total (Σ γραμμής, saved form) and its editor; the totals per row and their sum
    std::string rowSum; char rsBuf[512] = ""; std::string rowTotKey; std::vector<double> rowTot; std::vector<char> rowTotOk; double rowTotAll = 0; bool rowTotMoney = false;
    // the free cells under the rows: "row,col" -> what was written (formulas with [names]); the one being written
    std::map<std::string, std::string> cells; std::string cellAt; char cellBuf[512] = ""; bool cellFocus = false; int cellsGen = 0;
    std::string cellKey; std::map<std::string, SheetVal> cellVals;
};
SheetState g_sheet;

// the word being typed at the cursor: after an open «[» a column's name, else letters/digits (Greek too)
void SheetToken(const std::string& e, int cur, int& st, bool& bracket, bool& inString) {
    int lb = -1; bool q = false;
    for (int i = 0; i < cur && i < (int)e.size(); i++) { const char c = e[i]; if (c == '"') q = !q; else if (!q && c == '[') lb = i; else if (!q && c == ']') lb = -1; }
    inString = q; bracket = false; st = cur;
    if (q) return;
    if (lb >= 0) { st = lb + 1; bracket = true; return; }
    while (st > 0) { const unsigned char c = (unsigned char)e[st - 1]; if (std::isalnum(c) || c >= 0x80 || c == '_') st--; else break; }
}
// what fits the word: columns (by letter or by name) and functions (by name, or by what they do: «μήκος» -> LEN)
std::vector<SheetSugg> SheetSuggest(const std::string& prefix, bool bracket, const SheetRefs& refs, const std::vector<SheetCol>& cols, int self) {
    std::vector<SheetSugg> out;
    std::vector<std::pair<std::string, int>> names;            // every column a formula here may use, with its letter index
    for (size_t i = 0; i < refs.names.size(); i++) names.push_back({ refs.names[i], (int)i });
    for (int k = 0; k < (int)cols.size() && k < self; k++) names.push_back({ cols[k].name, (int)refs.names.size() + k });
    const std::string fp = SheetFold(prefix);
    auto has = [&](const std::string& ins) { for (auto& s : out) if (s.insert == ins) return true; return false; };
    if (bracket) {
        for (auto& [n, i] : names) if (fp.empty() || SheetFold(n).find(fp) != std::string::npos)
            out.push_back({ "[" + n + "]", "στήλη " + SheetLetter(i), n + "]" });
        return out;
    }
    if (prefix.empty()) return out;
    std::string up = prefix; bool ascii = true;
    for (auto& c : up) { if ((unsigned char)c >= 0x80) ascii = false; c = (char)std::toupper((unsigned char)c); }
    if (ascii && std::all_of(up.begin(), up.end(), [](char c) { return c >= 'A' && c <= 'Z'; }))
        for (auto& [n, i] : names) if (SheetLetter(i) == up) out.push_back({ up, "= " + n, up });
    if (ascii) for (auto& f : SheetFunctions()) if (std::string(f.name).rfind(up, 0) == 0)
        out.push_back({ std::string(f.name) + f.args, f.desc, std::string(f.name) + "(" });
    if (fp.size() >= 2) {
        for (auto& f : SheetFunctions()) {
            const std::string ins = std::string(f.name) + "(";
            if (has(ins)) continue;
            if (SheetFold(std::string(f.words) + " " + f.desc).find(fp) != std::string::npos)
                out.push_back({ std::string(f.name) + f.args, f.desc, ins });
        }
        for (auto& [n, i] : names) if (SheetFold(n).find(fp) != std::string::npos && !has("[" + n + "]"))
            out.push_back({ "[" + n + "]", "στήλη " + SheetLetter(i), "[" + n + "]" });
    }
    if (out.size() > 12) out.resize(12);
    return out;
}
int SheetExprCallback(ImGuiInputTextCallbackData* d) {
    SheetState& g = g_sheet;
    if (d->EventFlag == ImGuiInputTextFlags_CallbackAlways) {
        if (g.cursorTo >= 0) { d->CursorPos = d->SelectionStart = d->SelectionEnd = std::min(g.cursorTo, d->BufTextLen); g.cursorTo = -1; }
        g.cursor = d->CursorPos;
    } else if (d->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
        if (!g.sugg.empty()) { const int n = (int)g.sugg.size(); g.suggNav = true; g.suggSel = (g.suggSel + (d->EventKey == ImGuiKey_UpArrow ? n - 1 : 1)) % n; }
    } else if (d->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {       // Tab: the highlighted suggestion goes in
        if (!g.sugg.empty() && g.suggSel < (int)g.sugg.size()) {
            const int st = std::min(g.tokStart, d->CursorPos);
            d->DeleteChars(st, d->CursorPos - st); d->InsertChars(d->CursorPos, g.sugg[g.suggSel].insert.c_str());
            g.sugg.clear(); g.suggNav = false;
        }
    }
    return 0;
}
std::string SheetTrim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
}
// the formula columns the sheet shows while it is open for this list (the export takes those), else nullptr
const std::vector<SheetCol>* SheetWorkFor(const std::string& id) { return g_sheet.open && g_sheet.list == id ? &g_sheet.work : nullptr; }

void ListView::OpenSheet(Table& t, bool fullScreen) {
    g_sheet.open = true; g_sheet.full = true; (void)fullScreen;      /* whole screen only, for now (TODO.md) */ g_sheet.list = id_; g_sheet.table = t.id; g_sheet.sel = -1; g_sheet.appear = true;
    g_sheet.work = SheetColsOf(id_); g_sheet.dirty = false; g_sheet.workGen++; g_sheet.dataKey.clear(); g_sheet.viewKey.clear();
    g_sheet.closeStep = 0; g_sheet.confirmDel = -1; g_sheet.sugg.clear();
    g_sheet.rowSum = SheetRowSumOf(id_); g_sheet.rowTotKey.clear();
    std::snprintf(g_sheet.rsBuf, sizeof g_sheet.rsBuf, "%s", SheetToLetters(g_sheet.rowSum, Refs(), g_sheet.work).c_str());
    g_sheet.cells = SheetCellsOf(id_); g_sheet.cellAt.clear(); g_sheet.cellsGen++; g_sheet.cellKey.clear();
}
void ListView::SheetWindow(Table& tb, const std::string& title) {
    if (!g_sheet.open || g_sheet.list != id_ || g_sheet.table != tb.id || !data.texts) return;
    SheetState& g = g_sheet;
    auto& work = g.work;
    const SheetRefs refs = Refs();
    const int nb = (int)refs.logical.size(), nw = (int)work.size();
    const int frame = ImGui::GetFrameCount();
    if (g.sel > nw) g.sel = -1;
    const bool editing = g.sel >= 0;

    // ---- the formula bar's state: is what is written right, and what would the columns be with it
    std::string nameErr, exprErr, namesForm; std::vector<SheetCol> tmp = work; bool barDirty = false;
    if (editing) {
        const std::string nm = SheetTrim(g.name);
        if (g.sel == nw) { SheetCol c; c.name = nm; c.color = IM_COL32(70, 130, 200, 255); tmp.push_back(c); } else tmp[g.sel].name = nm;
        nameErr = SheetCheckName(nm, refs, work, g.sel == nw ? -1 : g.sel);
        namesForm = SheetToNames(g.expr, refs, tmp);
        exprErr = SheetCheck(namesForm, refs, tmp, g.sel);
        tmp[g.sel].expr = namesForm;
        barDirty = g.sel == nw ? g.expr[0] != 0 : (nm != work[g.sel].name || namesForm != work[g.sel].expr);
    }
    const bool barOk = editing && nameErr.empty() && exprErr.empty();
    const std::vector<SheetCol>& view = (barDirty && barOk) ? tmp : work;     // what is written shows at once, if it is right
    const int nf = (int)view.size();

    int pendingSel = -1;
    auto selectNow = [&](int k) {
        g.sel = k; g.confirmDel = -1; g.sugg.clear(); g.suggNav = false;
        if (k < (int)work.size()) { std::snprintf(g.name, sizeof g.name, "%s", work[k].name.c_str()); std::snprintf(g.expr, sizeof g.expr, "%s", SheetToLetters(work[k].expr, refs, work).c_str()); }
        else { int n = (int)work.size() + 1; std::string nm;
               do { nm = "Στήλη με τύπο " + std::to_string(n++); } while (!SheetCheckName(nm, refs, work, -1).empty());
               std::snprintf(g.name, sizeof g.name, "%s", nm.c_str()); g.expr[0] = 0; }
        g.focusExpr = true; g.cursorTo = (int)std::strlen(g.expr);
    };
    auto selectCol = [&](int k) { pendingSel = k; };               // done after the frame is drawn
    auto insertText = [&](const std::string& s, int replaceFrom) {      // into the formula at the cursor (replacing from `replaceFrom`)
        std::string e = g.expr; const int c = std::min(g.cursor, (int)e.size()); const int st = replaceFrom >= 0 ? std::min(replaceFrom, c) : c;
        std::string ins = s;
        if (replaceFrom < 0 && st > 0 && (std::isalnum((unsigned char)e[st - 1]) || e[st - 1] == ']' || e[st - 1] == ')')) ins = " " + ins;
        e.replace(st, c - st, ins);
        std::snprintf(g.expr, sizeof g.expr, "%s", e.c_str());
        g.cursorTo = st + (int)ins.size(); g.cursor = g.cursorTo; g.focusExpr = true; g.sugg.clear(); g.suggNav = false;
    };
    auto applyBar = [&]() -> bool {
        if (!barOk) return false;
        const std::string nm = SheetTrim(g.name);
        if (g.sel == (int)work.size()) { SheetCol c; c.name = nm; c.expr = namesForm; c.color = IM_COL32(70, 130, 200, 255); work.push_back(c); }
        else { const std::string old = work[g.sel].name; if (old != nm) SheetRenameRefs(work, old, nm); work[g.sel].name = nm; work[g.sel].expr = namesForm; }
        g.dirty = true; g.workGen++;
        std::snprintf(g.expr, sizeof g.expr, "%s", SheetToLetters(work[g.sel].expr, refs, work).c_str());
        return true;
    };

    // ---- the rows (as the list shows them: its search, filters and sort, every page) and the formula values
    const std::string dataKey = std::to_string(g_app.conn->dataVersion()) + "|" + std::to_string(g_app.reloadGen) + "|" + SortKeyStr(sort.keys) + "|" + ListFilterKey(*this);
    if (g.dataKey != dataKey) { g.dataKey = dataKey; g.rows = data.texts(true); g.viewKey.clear(); }
    {   std::string vk = std::to_string(g.workGen) + "|" + std::to_string(nb);
        for (int i = 0; i < nb; i++) vk += "|" + std::to_string(refs.logical[i]);
        for (auto& c : view) vk += "\x1f" + c.name + "\x1e" + c.expr + "\x1e" + std::to_string(c.fmt);
        if (g.viewKey != vk) {
            g.viewKey = vk;
            SheetCalc calc(refs, view, g.rows);
            g.fx.clear(); for (size_t i = 0; i < g.rows.size(); i++) g.fx.push_back(nf ? calc.Row(i) : std::vector<SheetVal>());
            const int nc = nb + nf;
            g.sum.assign(nc, 0.0); g.count.assign(nc, 0); g.isNum.assign(nc, 0); g.isMoney.assign(nc, 0); g.width.assign(nc, 0.0f);
            std::vector<char> text(nc, 0);
            for (size_t i = 0; i < g.rows.size(); i++) {
                for (int c = 0; c < nb; c++) {
                    const int l = refs.logical[c]; const std::string& v = l < (int)g.rows[i].size() ? g.rows[i][l] : std::string();
                    if (i < 300) g.width[c] = std::max(g.width[c], std::min(ImGui::CalcTextSize(ShowDate(v).c_str()).x, 320.0f));
                    double d; if (SheetNumber(v, d)) { g.sum[c] += d; g.count[c]++; if (v.find("\xE2\x82\xAC") != std::string::npos) g.isMoney[c] = 1; }
                    else if (!v.empty() && v != "—" && v != "-") text[c] = 1;
                }
                for (int k = 0; k < nf && k < (int)g.fx[i].size(); k++) {
                    const SheetVal& v = g.fx[i][k];
                    if (i < 300) g.width[nb + k] = std::max(g.width[nb + k], std::min(ImGui::CalcTextSize(v.text.c_str()).x, 320.0f));
                    if (v.isNum) { g.sum[nb + k] += v.num; g.count[nb + k]++; } else if (!v.text.empty()) text[nb + k] = 1;
                }
            }
            for (int c = 0; c < nc; c++) g.isNum[c] = g.count[c] > 0 && !text[c];
            for (int k = 0; k < nf; k++) if (view[k].fmt == 1) g.isMoney[nb + k] = 1;
        }
    }

    // ---- the row totals (Σ γραμμής): the table's own formula, else the amount columns the list adds up across
    {   const std::string rk = g.viewKey + "\x1d" + g.rowSum;
        if (g.rowTotKey != rk) {
            g.rowTotKey = rk; g.rowTot.assign(g.rows.size(), 0.0); g.rowTotOk.assign(g.rows.size(), 0); g.rowTotAll = 0; g.rowTotMoney = false;
            if (!g.rowSum.empty()) {
                std::vector<SheetCol> c2 = view; SheetCol sc; sc.name = "Σ"; sc.expr = g.rowSum; c2.push_back(sc);
                SheetCalc calc2(refs, c2, g.rows); const int last = (int)c2.size() - 1;
                for (size_t i = 0; i < g.rows.size(); i++) { const SheetVal& v = calc2.Get(i, last); if (v.isNum) { g.rowTot[i] = v.num; g.rowTotOk[i] = 1; g.rowTotAll += v.num; } }
                for (int c = 0; c < (int)g.isMoney.size(); c++) if (g.isMoney[c]) g.rowTotMoney = true;
            } else {
                for (size_t i = 0; i < g.rows.size(); i++)
                    for (auto& nc : nums_) { if (!nc.row || nc.col >= (int)g.rows[i].size()) continue;
                        double d; if (SheetNumber(g.rows[i][nc.col], d)) { const double x = (nc.row < 0 ? -1.0 : 1.0) * d; g.rowTot[i] += x; g.rowTotOk[i] = 1; g.rowTotAll += x; }
                        if (nc.kind == LN_MONEY) g.rowTotMoney = true; }
            }
        }
    }
    // ---- the free cells' values (worked out over the whole list)
    {   std::string ck = g.viewKey + "\x1d" + std::to_string(g.cellsGen);
        if (g.cellKey != ck) { g.cellKey = ck; g.cellVals.clear(); for (auto& [at, w] : g.cells) g.cellVals[at] = SheetCellValue(w, refs, view, g.rows); }
    }

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGuiWindowFlags wf = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;
    if (g.full) { ImGui::SetNextWindowPos(vp->WorkPos); ImGui::SetNextWindowSize(vp->WorkSize); wf |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize; }
    else if (g.appear) { ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.75f, vp->WorkSize.y * 0.75f));
                         ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f), 0, ImVec2(0.5f, 0.5f)); }
    if (g.appear) ImGui::SetNextWindowFocus();
    g.appear = false;
    bool open = true, wantClose = false, closeNow = false, dropSel = false; int deleteCol = -1;   // done after the frame is drawn
    const std::string wt = "Φύλλο: " + title + "###listsheet";
    if (ImGui::Begin(wt.c_str(), &open, wf)) {
        if (!open) { wantClose = true; open = true; }
        // ---- the toolbar
        if (ImGui::Button("+ Νέα στήλη με τύπο")) selectCol((int)work.size());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ή κλικ στην κενή στήλη δεξιά. Γράψτε τον τύπο πάνω, στο «fx», και Enter.");
        ImGui::SameLine();
        if (ImGui::Button("Συναρτήσεις")) g.helpOpen = !g.helpOpen;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Τι μπορείτε να γράψετε: οι στήλες, οι πράξεις και όλες οι συναρτήσεις με παραδείγματα");
        ImGui::SameLine();
        if (ExcelButton("##sheetxl", "Εξαγωγή σε Excel: οι στήλες της λίστας και οι στήλες με τύπους (όπως φαίνονται εδώ)")) tb.exportReq = true;
        ImGui::SameLine(); ImGui::TextDisabled("%d γραμμές · %d στήλες + %d με τύπους%s", (int)g.rows.size(), nb, (int)work.size(), g.dirty ? " · αλλαγές που δεν αποθηκεύτηκαν" : "");
        if (Filtered()) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.35f, 1), "· με τα φίλτρα της λίστας"); }

        // ---- the formula bar: always here and always the same size, so nothing moves while typing
        ImGui::Separator();
        bool enterName = false, enterExpr = false;
        ImGui::AlignTextToFramePadding();
        if (editing) ImGui::TextColored(ImVec4(0.35f, 0.80f, 1.0f, 1.0f), "%-3s", SheetLetter(nb + g.sel).c_str()); else ImGui::TextDisabled("   ");
        ImGui::SameLine(); ImGui::BeginDisabled(!editing);
        ImGui::TextUnformatted("Όνομα"); ImGui::SameLine();
        ImGui::SetNextItemWidth(210);
        enterName = UiInputText("##sname", g.name, sizeof g.name, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine(); ImGui::TextUnformatted("fx ="); ImGui::SameLine();
        if (g.focusExpr && editing) { ImGui::SetKeyboardFocusHere(); g.focusExpr = false; }
        ImGui::SetNextItemWidth(std::max(220.0f, ImGui::GetContentRegionAvail().x - 190.0f));
        enterExpr = UiInputTextWithHint("##sexpr", editing ? "π.χ.  E * C     [Τιμή] - [Κόστος]     C / SUM(C:C)" : "", g.expr, sizeof g.expr,
            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackAlways | ImGuiInputTextFlags_CallbackHistory | ImGuiInputTextFlags_CallbackCompletion, SheetExprCallback);
        const bool exprActive = ImGui::IsItemActive(); if (exprActive) g.exprFrame = frame;
        const ImVec2 exprMin = ImGui::GetItemRectMin(), exprMax = ImGui::GetItemRectMax();
        ImGui::SameLine(); ImGui::BeginDisabled(!barOk || !barDirty);
        if (ImGui::Button("Εφαρμογή")) applyBar();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Άκυρο##bar")) { if (g.sel < (int)work.size()) selectCol(g.sel); else dropSel = true; g.focusExpr = false; }
        ImGui::EndDisabled();
        const bool typing = editing && frame - g.exprFrame < 30;      // a click on a column while writing puts its letter in

        // the suggestions for the word at the cursor
        if (editing && exprActive) {
            int st; bool br, instr; SheetToken(g.expr, g.cursor, st, br, instr);
            const std::string word = std::string(g.expr).substr(st, std::max(0, g.cursor - st));
            if (word != g.tokWas || st != g.tokStart) { g.suggSel = 0; g.suggNav = false; }
            g.tokStart = st; g.tokWas = word;
            g.sugg = instr ? std::vector<SheetSugg>() : SheetSuggest(word, br, refs, tmp, g.sel);
        } else if (!editing || frame - g.exprFrame > 10) g.sugg.clear();
        if (enterName || enterExpr) {
            if (enterExpr && g.suggNav && !g.sugg.empty()) { const SheetSugg s = g.sugg[std::min(g.suggSel, (int)g.sugg.size() - 1)]; insertText(s.insert, g.tokStart); }
            else if (!applyBar()) { g.focusExpr = true; g.cursorTo = g.cursor; }       // not right yet: stay in the formula
        }

        // second line: what is wrong, or how to go on; the column's colour, format and delete on the right
        ImGui::AlignTextToFramePadding();
        if (!editing) ImGui::TextDisabled("Κλικ σε μια στήλη με τύπο για να την αλλάξετε, ή στην κενή στήλη δεξιά (ή «+ Νέα στήλη με τύπο») για νέα.");
        else if (!nameErr.empty()) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.40f, 1), "Όνομα: %s", nameErr.c_str());
        else if (!exprErr.empty() && g.expr[0]) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.40f, 1), "Τύπος: %s", exprErr.c_str());
        else if (!g.expr[0]) ImGui::TextDisabled("Γράψτε τον τύπο: γράμματα στηλών (κλικ σε μια στήλη το βάζει), [ για όνομα στήλης, ή το όνομα μιας συνάρτησης.");
        else if (barDirty) ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.50f, 1), "Σωστό. Enter: εφαρμογή · Tab: συμπλήρωση · Esc: πίσω");
        else ImGui::TextDisabled("Στήλη %s = %s", SheetLetter(nb + g.sel).c_str(), g.expr);
        if (editing && g.sel < (int)work.size()) {
            SheetCol& c = work[g.sel];
            const float right = ImGui::GetWindowContentRegionMax().x - 470.0f;
            ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 10.0f, right));
            float col[4] = { 0, 0, 0, 1 };
            { const ImVec4 v = ImGui::ColorConvertU32ToFloat4(c.color ? c.color : IM_COL32(70, 130, 200, 255)); col[0] = v.x; col[1] = v.y; col[2] = v.z; }
            if (ImGui::ColorEdit3("##scol", col, ImGuiColorEditFlags_NoInputs)) { c.color = ImGui::ColorConvertFloat4ToU32(ImVec4(col[0], col[1], col[2], 1)); g.dirty = true; g.workGen++; }
            ImGui::SameLine(); if (ImGui::SmallButton("Χωρίς χρώμα")) { c.color = 0; g.dirty = true; g.workGen++; }
            ImGui::SameLine(); ImGui::SetNextItemWidth(120);
            if (ImGui::Combo("##sfmt", &c.fmt, kSheetFmtNames, 4)) { g.dirty = true; g.workGen++; }
            ImGui::SameLine();
            if (g.confirmDel == g.sel) {
                const auto users = SheetUsersOf(work, c.name);
                if (ImGui::SmallButton("Σίγουρα διαγραφή;")) deleteCol = g.sel;
                if (!users.empty() && ImGui::IsItemHovered()) { std::string u; for (auto& n : users) u += (u.empty() ? "" : ", ") + n; ImGui::SetTooltip("Τη χρησιμοποιούν: %s (θα δείξουν σφάλμα)", u.c_str()); }
                ImGui::SameLine(); if (ImGui::SmallButton("Όχι")) g.confirmDel = -1;
            } else if (ImGui::SmallButton("Διαγραφή στήλης")) g.confirmDel = g.sel;
        } else ImGui::NewLine();

        // the table's row total: a formula of the row (like a formula column), or empty for the list's own (its amounts)
        {   std::vector<SheetCol> c2 = view; SheetCol sc; sc.name = "Σ"; c2.push_back(sc);
            const std::string rsNames = g.rsBuf[0] ? SheetToNames(g.rsBuf, refs, c2) : std::string();
            const std::string rsErr = g.rsBuf[0] ? SheetCheck(rsNames, refs, c2, (int)c2.size() - 1) : std::string();
            const bool rsDirty = rsNames != g.rowSum;
            ImGui::AlignTextToFramePadding(); ImGui::TextColored(kSumCol, "Σ γραμμής ="); ImGui::SameLine();
            ImGui::SetNextItemWidth(std::max(220.0f, ImGui::GetContentRegionAvail().x - 520.0f));
            const bool enter = UiInputTextWithHint("##srowsum", "κενό: τα ποσά που προσθέτει η λίστα  ·  π.χ.  [Τρέχον αποθεματικό] + [Οφειλές]", g.rsBuf, sizeof g.rsBuf, ImGuiInputTextFlags_EnterReturnsTrue);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Το σύνολο κάθε γραμμής (η στήλη Σ δεξιά, και στη λίστα όταν ανοίγετε τα αθροίσματα).\nΓράφεται όπως ένας τύπος στήλης: γράμματα ή [ονόματα], και οι στήλες με τύπους.");
            ImGui::SameLine(); ImGui::BeginDisabled(!rsErr.empty() || !rsDirty);
            if (ImGui::Button("Εφαρμογή##rs") || (enter && rsErr.empty() && rsDirty)) { g.rowSum = rsNames; g.dirty = true; }
            ImGui::EndDisabled();
            ImGui::SameLine(); if (ImGui::Button("Προεπιλογή##rs")) { g.rsBuf[0] = 0; if (!g.rowSum.empty()) { g.rowSum.clear(); g.dirty = true; } }
            ImGui::SameLine();
            if (!rsErr.empty()) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.40f, 1), "%s", rsErr.c_str());
            else if (rsDirty) ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.50f, 1), "Σωστό · Enter: εφαρμογή");
            else ImGui::TextDisabled("%s", g.rowSum.empty() ? (std::any_of(nums_.begin(), nums_.end(), [](const ListNumCol& n) { return n.row != 0; }) ? "τα ποσά της λίστας" : "η λίστα δεν έχει σύνολο γραμμής: γράψτε ένα") : "ο δικός σας τύπος");
        }

        // the dropdown under the formula: the columns and functions that fit what is being typed
        if (!g.sugg.empty() && editing && frame - g.exprFrame < 10) {
            const float x = exprMin.x + ImGui::GetStyle().FramePadding.x + ImGui::CalcTextSize(std::string(g.expr).substr(0, std::min<size_t>(g.tokStart, std::strlen(g.expr))).c_str()).x;
            ImGui::SetNextWindowPos(ImVec2(std::min(x, exprMax.x - 200.0f), exprMax.y + 2.0f));
            ImGui::SetNextWindowSizeConstraints(ImVec2(260, 0), ImVec2(720, 420));
            if (ImGui::Begin("##sheetsugg", nullptr, ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
                for (int i = 0; i < (int)g.sugg.size(); i++) {
                    ImGui::PushID(i);
                    if (ImGui::Selectable(g.sugg[i].label.c_str(), i == g.suggSel, 0, ImVec2(220, 0))) { const SheetSugg s = g.sugg[i]; insertText(s.insert, g.tokStart); ImGui::PopID(); break; }
                    ImGui::SameLine(232); ImGui::TextDisabled("%s", g.sugg[i].hint.c_str());
                    ImGui::PopID();
                }
                ImGui::Separator(); ImGui::TextDisabled("↑ ↓ διαλέγει · Tab βάζει · ή κλικ");
            }
            ImGui::End();
        }

        // ---- the sheet
        const int nc = nb + nf;
        const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
        const bool newCol = editing && g.sel == (int)work.size();
        const int newShown = newCol && !(barDirty && barOk) ? 1 : 0;   // a new column not right yet: its own place, before the empty one
        const int sumIdx = nc + newShown + 2;                          // the row totals: the last column
        auto totText = [&](double v) { return g.rowTotMoney ? Eur(v) : SheetFormat(v, 0); };
        ImGui::PushID(g.layoutGen);
        if (ImGui::BeginTable("##sheet", nc + newShown + 3, flags, ImVec2(0, 0))) {
            ImGui::TableSetupScrollFreeze(1, 2);
            ImGui::TableSetupColumn("##rowid", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("00000").x);
            for (int c = 0; c < nc; c++) {
                const std::string nm = c < nb ? refs.names[c] : view[c - nb].name;
                const float w = std::max({ 70.0f, ImGui::CalcTextSize(nm.c_str()).x + 12.0f, (c < (int)g.width.size() ? g.width[c] : 0.0f) + 12.0f });
                ImGui::TableSetupColumn(("##c" + std::to_string(c)).c_str(), ImGuiTableColumnFlags_WidthFixed, w);
            }
            if (newShown) ImGui::TableSetupColumn("##cdraft", ImGuiTableColumnFlags_WidthFixed, std::max(150.0f, ImGui::CalcTextSize(g.name).x + 16.0f));
            ImGui::TableSetupColumn("##cnew", ImGuiTableColumnFlags_WidthFixed, 150.0f);       // the empty column: a click makes a new one
            ImGui::TableSetupColumn("##csum", ImGuiTableColumnFlags_WidthFixed, std::max(110.0f, ImGui::CalcTextSize(totText(g.rowTotAll).c_str()).x + 16.0f));
            const ImU32 hdrBg = IM_COL32(48, 56, 78, 255), selBg = IM_COL32(40, 90, 140, 255);
            auto isSel = [&](int i) { return editing && i >= nb && i - nb == g.sel; };
            // row 1: the letters
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
            for (int c = 0; c <= nc + newShown + 1; c++) {
                ImGui::TableSetColumnIndex(c); ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, c > 0 && isSel(c - 1) ? selBg : hdrBg);
                if (c == 0) continue;
                const int i = c - 1; const std::string L = SheetLetter(i);
                const float x = (ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(L.c_str()).x) * 0.5f;
                if (x > 0) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + x);
                if (i >= nb && i < nc) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4((view[i - nb].color ? view[i - nb].color : IM_COL32(90, 200, 255, 255)) | 0xFF000000u), "%s", L.c_str());
                else ImGui::TextDisabled("%s", L.c_str());
            }
            ImGui::TableSetColumnIndex(sumIdx); ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, hdrBg); ImGui::TextColored(kSumCol, "Σ");
            // row 2: the names. A formula column's: click to change it. While writing a formula a click puts the column's letter in.
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
            for (int c = 0; c <= nc + newShown + 1; c++) {
                ImGui::TableSetColumnIndex(c); ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, c > 0 && isSel(c - 1) ? selBg : hdrBg);
                if (c == 0) { ImGui::TextDisabled("#"); continue; }
                const int i = c - 1; ImGui::PushID(i);
                if (i >= nc) {                                         // the new column being written, then the empty one
                    if (i == nc && newShown) ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "%s", g.name);
                    else if (ImGui::Selectable("+ νέα στήλη")) selectCol((int)work.size());
                    if (ImGui::IsItemHovered() && !(i == nc && newShown)) ImGui::SetTooltip("Νέα στήλη με τύπο");
                    ImGui::PopID(); continue;
                }
                const std::string nm = i < nb ? refs.names[i] : view[i - nb].name;
                if (i >= nb && view[i - nb].color && !isSel(i)) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, (view[i - nb].color & 0x00FFFFFFu) | 0x80000000u);
                if (ImGui::Selectable(nm.c_str(), isSel(i))) {
                    if (typing && !isSel(i)) insertText(SheetLetter(i), -1);
                    else if (i >= nb) selectCol(i - nb);
                }
                if (i < nb && !typing) {                              // the list's own columns: drag a name onto another to move it (kept as the list's column order)
                    if (ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("SHEETCOL", &i, sizeof i); ImGui::Text("Μετακίνηση: %s", nm.c_str()); ImGui::EndDragDropSource(); }
                    if (ImGui::BeginDragDropTarget()) {
                        if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("SHEETCOL")) {
                            const int from = *(const int*)pl->Data;
                            if (from != i && from >= 0 && from < nb) {
                                const int lf = refs.logical[from], lt = refs.logical[i];
                                auto itf = std::find(order.begin(), order.end(), lf);
                                if (itf != order.end()) { order.erase(itf);
                                    auto itt = std::find(order.begin(), order.end(), lt);
                                    order.insert(from < i ? itt + 1 : itt, lf);
                                    Remember(); g.layoutGen++; g.dataKey.clear(); g.viewKey.clear(); g.rowTotKey.clear(); g.cellKey.clear(); }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                }
                if (ImGui::IsItemHovered()) {
                    if (i >= nb) ImGui::SetTooltip("Στήλη %s = %s\nΚλικ: αλλαγή (όνομα, τύπος, χρώμα, μορφή)", SheetLetter(i).c_str(), SheetToLetters(view[i - nb].expr, refs, view).c_str());
                    else ImGui::SetTooltip("Στήλη %s: στους τύπους %s ή [%s]%s", SheetLetter(i).c_str(), SheetLetter(i).c_str(), nm.c_str(), typing ? "\nΚλικ: μπαίνει στον τύπο" : "\nΣύρετε το όνομα πάνω σε άλλη στήλη για να τη μετακινήσετε");
                }
                ImGui::PopID();
            }
            ImGui::TableSetColumnIndex(sumIdx); ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, hdrBg);
            ImGui::TextColored(kSumCol, "Σ γραμμής");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Το σύνολο κάθε γραμμής: %s\nΑλλάζει στο «Σ γραμμής =» πάνω.", g.rowSum.empty() ? "τα ποσά που προσθέτει η λίστα" : SheetToLetters(g.rowSum, refs, view).c_str());
            // the rows
            ImGuiListClipper clip; clip.Begin((int)g.rows.size());
            while (clip.Step()) for (int r = clip.DisplayStart; r < clip.DisplayEnd; r++) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%d", r + 1);
                const auto& cells = g.rows[r];
                for (int c = 0; c < nb; c++) {
                    if (!ImGui::TableSetColumnIndex(c + 1)) continue;
                    const int l = refs.logical[c];
                    ImGui::TextUnformatted(l < (int)cells.size() ? ShowDate(cells[l]).c_str() : "");
                    if (typing && ImGui::IsItemClicked()) insertText(SheetLetter(c), -1);
                }
                for (int k = 0; k < nf && r < (int)g.fx.size() && k < (int)g.fx[r].size(); k++) {
                    if (!ImGui::TableSetColumnIndex(nb + k + 1)) continue;
                    if (isSel(nb + k)) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(40, 90, 140, 110));
                    else if (view[k].color) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, (view[k].color & 0x00FFFFFFu) | 0x45000000u);
                    const SheetVal& v = g.fx[r][k];
                    ImGui::PushID(r * 4096 + k);
                    if (!v.err.empty()) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.40f, 1));
                    if (ImGui::Selectable((v.text + "##fx").c_str())) { if (typing && !isSel(nb + k)) insertText(SheetLetter(nb + k), -1); else selectCol(k); }
                    if (!v.err.empty()) ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s = %s%s%s", SheetLetter(nb + k).c_str(), SheetToLetters(view[k].expr, refs, view).c_str(), v.err.empty() ? "" : "\n", ShowDate(v.err).c_str());
                    ImGui::PopID();
                }
                for (int c = nc + 1; c <= nc + newShown + 1; c++) if (ImGui::TableSetColumnIndex(c)) {
                    ImGui::PushID(r * 4096 + 4000 + c);
                    if (c == nc + 1 && newShown) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(40, 90, 140, 70));
                    else if (ImGui::Selectable("##newcell", false, 0, ImVec2(0, ImGui::GetTextLineHeight()))) selectCol((int)work.size());
                    ImGui::PopID();
                }
                if (ImGui::TableSetColumnIndex(sumIdx) && r < (int)g.rowTotOk.size() && g.rowTotOk[r]) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(52, 60, 84, 120)); ImGui::TextColored(kSumCol, "%s", totText(g.rowTot[r]).c_str()); }
            }
            // the last row under the list: Σ of each column (or what was written over it)
            ImGui::TableNextRow();
            for (int c = 0; c <= nc + newShown + 1; c++) {
                ImGui::TableSetColumnIndex(c); ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(52, 60, 84, 255));
                if (c == 0) { ImGui::TextColored(kSumCol, "Σ"); continue; }
                const int i = c - 1;
                if (i >= nc) continue;
                // the column's Σ can be overwritten: a click, then a number, a text or a formula (=AVERAGE(C:C)); empty = back to the sum
                const std::string at = "s," + std::to_string(i);
                ImGui::PushID(("sum" + at).c_str());
                if (g.cellAt == at) {
                    if (g.cellFocus) { ImGui::SetKeyboardFocusHere(); g.cellFocus = false; }
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    auto commit = [&] { std::string w = g.cellBuf; const size_t a0 = w.find_first_not_of(" \t");
                        if (a0 != std::string::npos && w[a0] == '=') w = "=" + SheetToNames(w.substr(a0 + 1), refs, view);
                        if (a0 == std::string::npos) g.cells.erase(at); else g.cells[at] = w;
                        g.cellsGen++; g.dirty = true; g.cellAt.clear(); };
                    if (UiInputTextWithHint("##sumw", "=SUM(...) ή κενό", g.cellBuf, sizeof g.cellBuf, ImGuiInputTextFlags_EnterReturnsTrue)) commit();
                    else if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) g.cellAt.clear();
                    else if (ImGui::IsItemDeactivated()) commit();
                } else {
                    auto own = g.cells.find(at); auto vt = g.cellVals.find(at);
                    std::string shown;
                    if (own != g.cells.end() && vt != g.cellVals.end()) shown = "* " + vt->second.text;
                    else if (i < (int)g.isNum.size() && g.isNum[i]) { const int fmt = i >= nb ? view[i - nb].fmt : (g.isMoney[i] ? 1 : 0);
                        shown = fmt == 1 || (fmt == 0 && g.isMoney[i]) ? Eur(g.sum[i]) : SheetFormat(g.sum[i], fmt); }
                    ImGui::PushStyleColor(ImGuiCol_Text, own != g.cells.end() ? ImVec4(1.0f, 0.80f, 0.40f, 1) : kSumCol);
                    if (ImGui::Selectable((shown + "##sums").c_str(), false, 0, ImVec2(0, ImGui::GetTextLineHeight()))) {
                        std::string w = own != g.cells.end() ? own->second : "=SUM(" + SheetLetter(i) + ":" + SheetLetter(i) + ")";
                        if (!w.empty() && w[0] == '=') w = "=" + SheetToLetters(w.substr(1), refs, view);
                        std::snprintf(g.cellBuf, sizeof g.cellBuf, "%s", w.c_str()); g.cellAt = at; g.cellFocus = true; }
                    ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) {
                        if (own != g.cells.end()) ImGui::SetTooltip("Δικό σας: %s\nΚλικ: αλλαγή · σβήστε το για να γυρίσει στο άθροισμα", own->second[0] == '=' ? ("=" + SheetToLetters(own->second.substr(1), refs, view)).c_str() : own->second.c_str());
                        else if (i < (int)g.isNum.size() && g.isNum[i]) ImGui::SetTooltip("Άθροισμα %s · μέσος όρος %s · %d τιμές\nΚλικ: γράψτε δικό σας (π.χ. =AVERAGE(%s:%s))", SheetFormat(g.sum[i], 3).c_str(),
                                                                  SheetFormat(g.count[i] ? g.sum[i] / g.count[i] : 0.0, 3).c_str(), g.count[i], SheetLetter(i).c_str(), SheetLetter(i).c_str());
                        else ImGui::SetTooltip("Κλικ: γράψτε εδώ ένα σύνολο ή τύπο (π.χ. =COUNT(%s:%s))", SheetLetter(i).c_str(), SheetLetter(i).c_str());
                    }
                }
                ImGui::PopID();
            }
            ImGui::TableSetColumnIndex(sumIdx); ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(52, 60, 84, 255));
            if (std::any_of(g.rowTotOk.begin(), g.rowTotOk.end(), [](char c) { return c != 0; })) ImGui::TextColored(kSumCol, "%s", totText(g.rowTotAll).c_str());
            // ---- free cells under the list (like Excel's empty cells): a text, a number or a formula (=SUM(C:C), =MAX(D:D) - MIN(D:D))
            {   int used = -1; for (auto& [at, w] : g.cells) used = std::max(used, std::atoi(at.c_str()));
                const int freeRows = used + 2;          // the rows written in, and one empty row more (writing in it adds the next)
                auto commitCell = [&](const std::string& at) {
                    std::string w = g.cellBuf; const size_t a0 = w.find_first_not_of(" \t");
                    if (a0 != std::string::npos && w[a0] == '=') w = "=" + SheetToNames(w.substr(a0 + 1), refs, view);
                    if (a0 == std::string::npos) g.cells.erase(at); else g.cells[at] = w;
                    g.cellsGen++; g.dirty = true; g.cellAt.clear(); };
                for (int fr = 0; fr < freeRows; fr++) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0); ImGui::TextDisabled(fr == 0 ? "κελιά" : "");
                    if (fr == 0 && ImGui::IsItemHovered()) ImGui::SetTooltip("Ελεύθερα κελιά: κλικ και γράψτε κείμενο, αριθμό ή τύπο με = , π.χ.\n=E2*G4 (κελιά: στήλη και αριθμός γραμμής) · =E2*SUM(G) · =AVERAGE(D) · =COUNTIF(B; \"Ιδιώτης\")\nΜια στήλη χωρίς αριθμό γραμμής είναι ολόκληρη η στήλη.");
                    for (int c = 0; c < nc; c++) {
                        if (!ImGui::TableSetColumnIndex(c + 1)) continue;
                        const std::string at = std::to_string(fr) + "," + std::to_string(c);
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(36, 40, 52, 255));
                        ImGui::PushID(("fc" + at).c_str());
                        if (g.cellAt == at) {
                            if (g.cellFocus) { ImGui::SetKeyboardFocusHere(); g.cellFocus = false; }
                            ImGui::SetNextItemWidth(-FLT_MIN);
                            const bool enter = UiInputText("##fcw", g.cellBuf, sizeof g.cellBuf, ImGuiInputTextFlags_EnterReturnsTrue);
                            if (enter) commitCell(at);
                            else if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) g.cellAt.clear();
                            else if (ImGui::IsItemDeactivated()) commitCell(at);
                        } else {
                            auto it = g.cells.find(at); auto vt = g.cellVals.find(at);
                            const SheetVal* v = vt != g.cellVals.end() ? &vt->second : nullptr;
                            if (v && !v->err.empty()) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.40f, 1));
                            if (ImGui::Selectable(((v ? v->text : std::string()) + "##fcs").c_str(), false, 0, ImVec2(0, ImGui::GetTextLineHeight()))) {
                                std::string w = it != g.cells.end() ? it->second : std::string();
                                if (!w.empty() && w[0] == '=') w = "=" + SheetToLetters(w.substr(1), refs, view);
                                std::snprintf(g.cellBuf, sizeof g.cellBuf, "%s", w.c_str()); g.cellAt = at; g.cellFocus = true; }
                            if (v && !v->err.empty()) ImGui::PopStyleColor();
                            if (ImGui::IsItemHovered() && it != g.cells.end())
                                ImGui::SetTooltip("%s%s%s", it->second[0] == '=' ? ("=" + SheetToLetters(it->second.substr(1), refs, view)).c_str() : it->second.c_str(), v && !v->err.empty() ? "\n" : "", v ? ShowDate(v->err).c_str() : "");
                        }
                        ImGui::PopID();
                    }
                }
            }
            ImGui::EndTable();
        }
        ImGui::PopID();
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive() && frame - g.exprFrame > 2 && g.closeStep == 0 &&
            ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { if (editing) dropSel = true; else wantClose = true; }

        // ---- closing: «save or not?», then «sure?»
        if (wantClose) {
            if (g.dirty || barDirty) { g.closeStep = 1; ImGui::OpenPopup("Κλείσιμο φύλλου"); }
            else closeNow = true;
        }
        if (BeginModalFit("Κλείσιμο φύλλου", nullptr, ImGuiWindowFlags_None)) {
            if (g.closeStep == 1) {
                ImGui::TextUnformatted("Να αποθηκευτούν οι αλλαγές στις στήλες με τύπους;");
                if (barDirty && !barOk) ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.35f, 1), "Ο τύπος που γράφετε τώρα έχει λάθος και δεν θα κρατηθεί.");
                else if (barDirty) ImGui::TextDisabled("Μαζί και ο τύπος που γράφετε τώρα.");
                ImGui::Spacing();
                if (ImGui::Button("Αποθήκευση", ImVec2(150, 0))) { g.closeSave = true; g.closeStep = 2; }
                ImGui::SameLine(); if (ImGui::Button("Χωρίς αποθήκευση", ImVec2(170, 0))) { g.closeSave = false; g.closeStep = 2; }
                ImGui::SameLine(); if (ImGui::Button("Άκυρο", ImVec2(110, 0))) { g.closeStep = 0; ImGui::CloseCurrentPopup(); }
            } else if (g.closeStep == 2) {
                if (g.closeSave) ImGui::TextUnformatted("Σίγουρα; Οι στήλες με τύπους της λίστας θα γίνουν όπως στο φύλλο.");
                else ImGui::TextUnformatted("Σίγουρα; Ό,τι αλλάξατε στο φύλλο θα χαθεί.");
                ImGui::Spacing();
                if (ImGui::Button("Ναι", ImVec2(120, 0))) {
                    if (g.closeSave) { if (barDirty && barOk) applyBar(); SheetColsOf(id_) = work; SheetRowSumOf(id_) = g.rowSum; SheetCellsOf(id_) = g.cells; SheetTouch(); }
                    closeNow = true; g.closeStep = 0; ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(120, 0))) g.closeStep = 1;
            } else ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    ImGui::End();

    // ---- the functions: what can be written, with examples; a click puts it into the formula
    if (g.helpOpen && !closeNow) {
        ImGui::SetNextWindowSize(ImVec2(760, 560), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 790, vp->WorkPos.y + 120), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Συναρτήσεις τύπων###sheethelp", &g.helpOpen, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing)) {
            ImGui::TextWrapped("%s", SheetHelp());
            ImGui::SetNextItemWidth(300); UiInputTextWithHint("##hq", "Αναζήτηση: π.χ. μήκος, άθροισμα, πρόσημο, ημέρες", g.helpQ, sizeof g.helpQ);
            if (editing) { ImGui::SameLine(); ImGui::TextDisabled("Κλικ σε μια συνάρτηση: μπαίνει στον τύπο"); }
            const std::string q = SheetFold(g.helpQ);
            if (ImGui::CollapsingHeader("Οι στήλες αυτής της λίστας")) {
                for (int i = 0; i < nb + (int)work.size(); i++) {
                    const std::string n = i < nb ? refs.names[i] : work[i - nb].name;
                    if (!q.empty() && SheetFold(n).find(q) == std::string::npos) continue;
                    ImGui::PushID(i);
                    if (ImGui::Selectable((SheetLetter(i) + "   [" + n + "]").c_str()) && editing) insertText(SheetLetter(i), -1);
                    ImGui::PopID();
                }
            }
            if (ImGui::BeginTable("##fns", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Συνάρτηση", 0, 1.3f); ImGui::TableSetupColumn("Τι κάνει", 0, 2.2f); ImGui::TableSetupColumn("Παράδειγμα", 0, 1.4f);
                ImGui::TableHeadersRow();
                const char* lastCat = "";
                for (auto& f : SheetFunctions()) {
                    if (!q.empty() && SheetFold(std::string(f.name) + " " + f.desc + " " + f.words + " " + f.cat).find(q) == std::string::npos) continue;
                    if (std::strcmp(lastCat, f.cat) != 0) { lastCat = f.cat; ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0); ImGui::TextColored(kSumCol, "%s", f.cat); }
                    ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0);
                    ImGui::PushID(f.name);
                    if (ImGui::Selectable((std::string(f.name) + f.args).c_str(), false, ImGuiSelectableFlags_SpanAllColumns) && editing) {
                        int st; bool br, instr; SheetToken(g.expr, g.cursor, st, br, instr);
                        insertText(std::string(f.name) + "(", (!br && !instr && st < g.cursor) ? st : -1);
                    }
                    ImGui::PopID();
                    ImGui::TableSetColumnIndex(1); ImGui::TextWrapped("%s", f.desc);
                    ImGui::TableSetColumnIndex(2); ImGui::TextDisabled("%s", f.example);
                }
                ImGui::EndTable();
            }
        }
        ImGui::End();
    }
    if (deleteCol >= 0 && deleteCol < (int)work.size()) { work.erase(work.begin() + deleteCol); g.dirty = true; g.workGen++; dropSel = true; g.confirmDel = -1; }
    if (dropSel) { g.sel = -1; g.sugg.clear(); }
    if (pendingSel >= 0 && !closeNow) selectNow(std::min(pendingSel, (int)work.size()));
    if (closeNow) { g.open = false; g.sel = -1; g.helpOpen = false; g.closeStep = 0; }
}
