// The list module: every table of the app that shows a list.
//
// A list is one ListView object. It keeps what the person did with it (the column order, the sort, the page, the column
// filters, the search), its sums (Σ) and its drawing state. The screen tells it where its rows come from (Bind… for rows
// already in memory, or a ListModel that reads them from the database a page at a time), then draws:
//
//     lv.Numbers({ {ST_SPENT, LN_MONEY, 1} });                                 // which columns are numbers (for Σ)
//     if (lv.Begin("store", "storetable", cols, ST_COUNT, flags, size)) {    // «⋯» menu, columns, header (sort / filter / move)
//         for (auto& r : page) {
//             ImGui::PushID(r.id); lv.Row();                                    // a row (its row sum is filled in by the list)
//             if (lv.Col(ST_NAME)) CellText(r.name.c_str());                    // a column, wherever the person moved it
//             ...
//             ImGui::PopID();
//         }
//         lv.End();                                                            // «Σύνολο» row, the menu, Excel
//     }
//     DrawPager(lv.pager, "storepager");
//
// Everything a list offers comes from here, the same for every list: drag a column's name to move it (remembered in
// columns.ini by name), ▲ ▼ to sort (Shift: a further key), the filter of a column (its values, or "contains"), the
// «⋯» menu with the sums (Σ: under the columns, at the end of each row, of the page or of every page — from the
// database when the list can ask it) and the Excel export of what the list shows.
#pragma once
#include "AppCore.h"
#include "ListSheet.h"

// ---- columns ------------------------------------------------------------------------------------------------------
// A column: its name (also its key in columns.ini), ImGui flags, a width hint, and whether it sorts / filters / moves
// (false: a column of buttons, which stays where it is).
struct ListColDef { const char* name; ImGuiTableColumnFlags flags; float w; bool arrows; };
#define LC(name) { name, ImGuiTableColumnFlags_WidthFixed, 0.0f, true }
#define LCA { "", ImGuiTableColumnFlags_WidthFixed, 0.0f, false }

constexpr int kListMaxRows = 15;                         // no list shows more rows than this on one page (every row: the full-screen view)
// ---- paging -------------------------------------------------------------------------------------------------------
// offset / limit paging; "total" comes from the list's count. A list's pager sizes itself to what fits (autoFit).
struct Pager {
    int offset   = 0;
    int pageSize = kListMaxRows;
    bool autoFit = false; float autoKey = -1.0f;      // set by the list header: as many rows as fit, no scrolling
    int autoRows = 0;                                 // what fits (worked out by the list header)
    std::string listId;                               // the list's id: its chosen page size is remembered in lists.ini (id.rows = N; none: what fits)
    int total    = 0;

    int  CurrentPage() const { return pageSize > 0 ? (offset / pageSize) + 1 : 1; }
    int  TotalPages()  const { return pageSize > 0 ? ((total + pageSize - 1) / pageSize) : 1; }
    bool HasPrev()     const { return offset > 0; }
    bool HasNext()     const { return offset + pageSize < total; }
    int  ShowingFrom() const { return total == 0 ? 0 : offset + 1; }
    int  ShowingTo()   const { return std::min(offset + pageSize, total); }
    void Prev()        { if (HasPrev()) { offset -= pageSize; if (offset < 0) offset = 0; } }
    void Next()        { if (HasNext()) offset += pageSize; }
    void Reset()       { offset = 0; }
};
// [<]  Σελίδα X / Y  (a–b από N)  [>]: true when the page changed. Draws nothing when every row fits on one page.
bool DrawPager(Pager& p, const char* id);
int ListRowsPref(const std::string& listId);        // the page size the person chose for a list (0: what fits)
void SetListRowsPref(const std::string& listId, int rows);

// ---- sorting ------------------------------------------------------------------------------------------------------
// Several keys at once (first = most important), like a spreadsheet's multi-sort: (logical column, ascending)
struct ColSort { SortSpec keys; };
// the list's sort keys in the column numbers its SQL understands (columns without a mapping are dropped)
SortSpec MapSort(const SortSpec& s, std::initializer_list<std::pair<int, int>> map);
std::string SortKeyStr(const SortSpec& s);                       // a short text of the keys (for cache keys)
template <class T> int Cmp3(const T& a, const T& b) { return a < b ? -1 : (b < a ? 1 : 0); }
int CmpText(const std::string& a, const std::string& b);         // Greek-aware, accents and case ignored
int CmpShown(const std::string& x, const std::string& y);        // two cells as shown: dates in time order, numbers by value
// rows in memory sorted by the keys; cmp(col, a, b) returns <0 / 0 / >0 for one column
template <class Row, class Cmp>
void GridSort(std::vector<const Row*>& rows, const ColSort& s, Cmp cmp) {
    if (s.keys.empty()) return;
    std::stable_sort(rows.begin(), rows.end(), [&](const Row* a, const Row* b) {
        for (auto& k : s.keys) { int c = cmp(k.first, *a, *b); if (c != 0) return k.second ? c < 0 : c > 0; }
        return false;
    });
}

// ---- rows ---------------------------------------------------------------------------------------------------------
ImGuiID RowSelectable(const char* label);        // a full-width selectable under the row (its id, for RowDoubleClicked)
bool RowClick(const char* id);                   // the whole row is one click target (buttons drawn over it keep their own)
bool RowDoubleClicked(ImGuiID rowId);

// ---- numbers (Σ) --------------------------------------------------------------------------------------------------
// A list says which of its columns are numbers: how the sum is written, and how «Σύνολο γραμμής» takes the column:
// +1 adds it (income, price, amount), -1 subtracts it (a cost), 0 leaves it out (columns worked out from the others:
// paid, left, profit... counting them too would count the same money twice). ±2 put it in a second part of the row
// sum, shown side by side («Καθαρό | Οφείλουν»; RowParts names the parts).
enum ListNumKind { LN_MONEY = 1, LN_INT = 2, LN_QTY = 3 };
struct ListNumCol { int col; int kind; int row; };
struct ListNoNums { template <class R> double operator()(const R&, int) const { return std::nan(""); } };
// the database's sums of a list, put on its columns: {column, sum}; every other column NaN (not a number)
std::vector<double> ListDbSums(std::initializer_list<std::pair<int, double>> kv);
std::string ListNum(double d);                   // a whole number as text ("" when negative: none)

// ---- where a list's rows come from --------------------------------------------------------------------------------
// What the list itself reads (the Excel export, the column widths, the filter values, the sums). Bind… and ListModel
// fill it every frame; a list with rows of its own kind can fill it too.
struct ListData {
    // every row as shown, in the list's order: with its search and column filters, or without them (Excel "without filters")
    std::function<std::vector<std::vector<std::string>>(bool filtered)> texts;
    // a column's values (and how many rows have each) among the rows that pass every other filter, containing q
    std::function<std::vector<std::pair<std::string, int>>(int col, const std::string& q)> values;
    // the rows' typed numbers per logical column (NaN: not a number): the page on screen, or every row with the filters
    std::function<std::vector<std::vector<double>>(bool pageOnly)> numbers;
    // the database's sums over every page with the same filters (empty: it cannot say)
    std::function<std::vector<double>()> totals;
};

class ListView {
public:
    // ---- what the person did with the list (kept between frames; the column order also in columns.ini)
    std::vector<int> order;                      // logical column at each place on screen
    ColSort sort;
    Pager pager;
    DataConn::ColFilters cf;                     // each column's filter
    char q[128] = "";                            // the search over every column
    ListData data;                               // where the rows come from (set every frame, cleared by End)
    // every list pages the same way: as many rows as fit on the screen without scrolling, at most kListMaxRows
    int footRows = 0;                            // lines the screen draws under the rows (a total of its own): they take room too
    std::vector<float> colShare;                 // the columns' relative widths, by column (tables that must line up); empty: from their text
    static float HeightFor(int rows);            // the height a list with this many lines needs (its own top row and header included)
    int freezeCols = 0;
    bool rememberOrder = true;                   // false: the column order is not saved in columns.ini (columns that change all the time)                          // columns that stay in view while the table scrolls sideways

    bool Filtered() const { return q[0] || cf.any(); }
    void ClearFilters() { q[0] = 0; cf = {}; pager.Reset(); }
    // a «Καθαρισμός φίλτρων στηλών» button while the list is filtered
    void DrawClearFilters();

    // ---- its numbers (the first call counts; later ones change nothing)
    void Numbers(std::initializer_list<ListNumCol> cols);
    void Numbers(const std::vector<ListNumCol>& cols);                  // columns known only at run time
    void RowParts(std::initializer_list<const char*> names);

    // ---- rows in memory: the list filters, sorts and pages them itself. textOf(row, col) -> what the column shows.
    // `all` must stay alive until End() (it is read there). Rows of a page: Shown()
    template <class Rows, class TextOf, class NumOf = ListNoNums>
    void Bind(const Rows& all, TextOf textOf, int ncols, NumOf numOf = NumOf());
    // rows the screen filtered and sorted itself (`shown`, in screen order, every page); the filter values come from `all`
    template <class RowT, class Rows, class TextOf, class NumOf = ListNoNums>
    void BindShown(const std::vector<const RowT*>& shown, const Rows& all, TextOf textOf, int ncols, NumOf numOf = NumOf());
    // `all` filtered by the list's search / column filters and sorted by its keys (CmpShown), for drawing a Bind() list
    template <class RowT, class TextOf>
    std::vector<const RowT*> Shown(const std::vector<RowT>& all, TextOf textOf, int ncols) const;

    // ---- drawing
    // The list's table: the «⋯» button above its right end, the columns (widths from their text, in the saved order),
    // the header row (name to drag, ▲ ▼, filter) and, with the sums on, the «Σύνολο γραμμής» column. False: not shown
    // (then no End()). A table that scrolls keeps its header row in view.
    bool Begin(const std::string& listId, const char* tableId, const ListColDef* cols, int ncols, ImGuiTableFlags flags,
               const ImVec2& size = ImVec2(0.0f, 0.0f));
    void Row(ImGuiTableRowFlags flags = 0, float minHeight = 0.0f);     // the next row of the list
    // The empty first row for a new entry ("–" in the numbers strip, never counted, sorted or summed). Click one of its
    // cells to write in it; Tab / Shift+Tab go to the next / previous. While a cell is being typed in, Enter saves and Esc drops the
    // row. A click elsewhere or another page only leaves the cell: the row stays as written until the app closes, and from then on
    // only its own buttons (green: save, red: cancel, at its right end) or typing in it again act on it. commit(values by column, error)
    // creates the entry with the screen's own checks; true = done, the row empties again for the next one; false = nothing was
    // created, what was written stays and the error shows on the row. Call it right after Begin(), before the rows.
    using AddVals = std::map<int, std::string>;
    // One cell of the first row: text, or one of fixed choices (a dropdown). `required(values)` says if it must be filled
    // (it may depend on another cell: a building needs its address); `check(text)` says what is wrong with what was typed.
    // A cell that is wrong turns red with the reason; Enter saves only when every cell is right and every needed one filled.
    struct AddField {
        int col = -1;
        std::vector<std::string> choices;                                // not empty: a dropdown of these
        std::function<std::vector<std::string>(const std::string&)> search; // set: a dropdown with a search box, asking only for what matches (never the whole list)
        // optional, with `search`: the dropdown in pages (name + a grey detail line), no text = the recent ones first
        std::function<std::vector<std::pair<std::string, std::string>>(const std::string&, int offset, int limit)> searchPage;
        std::function<int(const std::string&)> searchCount;
        std::function<bool(const AddVals&)> required;                    // empty: never
        std::function<std::string(const std::string&)> check;            // empty: anything
        const char* hint = nullptr;                                      // shown in the empty cell («υποχρεωτικό» when needed)
        std::string def;                                                 // the value it starts with (a choice's first pick)
        std::string how;                                                 // how to fill it (empty: worked out from `check`: phone, email, amount...)
        bool extra = false;                                              // the «Επιπλέον» key/value data: a click opens a small window to fill it (kept as JSON)
        bool number = false;                                             // a number (amount, %): no Aa / EN-ΕΛ marks (set by itself for an amount check)
    };
    // the first row can be turned off per list in its «...» menu (kept in lists.ini next to the database)
    // Several new rows can wait at once: each one written and left stays under the header, to be opened again, saved or dropped later
    static bool AddRowOn(const std::string& listId);
    void AddRow(const std::vector<AddField>& fields, const std::function<bool(const AddVals&, std::string& err)>& commit);
    void AddRow(const std::vector<int>& writable, const std::function<bool(const AddVals&, std::string& err)>& commit);
    struct Draft;                                                        // one such row
    bool AddRowOne(const std::shared_ptr<Draft>& draft, const std::vector<AddField>& fields, const std::function<bool(const AddVals&, std::string& err)>& commit);      // true: being written
    static std::function<bool(const AddVals&)> Always() { return [](const AddVals&) { return true; }; }
    // for lists drawn by DrawMiniListN: set before drawing, the list draws its empty first row (once; cleared when drawn)
    std::vector<int> offCols;                                            // columns switched off (fields out of the screen for now): never shown, not exported
    std::vector<int> emptyOff;                                           // columns hidden only because no row has anything in them: the Excel export keeps them
    std::vector<int> offerAddCols; std::vector<AddField> offerAddFields; std::function<bool(const AddVals&, std::string& err)> offerAdd;   // fields: with checks / choices (else just the columns)
    void FirstShown() { for (int d = 0; d < (int)order.size(); d++) if (ImGui::TableSetColumnIndex(d)) return; }     // the first column on screen (a switched-off one takes no row click)
    int Pos(int logical) const;                                          // where a column is on screen
    bool Col(int logical) { return ImGui::TableSetColumnIndex(Pos(logical)); }
    void End();                                                          // the «Σύνολο» row, the table's end, menu / Excel

    // the sums settings of a list (by its id: copies of the same list share them)
    struct Sums { int mode = 0; bool allPages = false; };              // mode: 0 none, 1 both, 2 vertical, 3 horizontal
    static Sums& SumsOf(const std::string& listId);
    // row numbers (#): a narrow strip left of the table, always first, never moved; follow = the numbers stay with their
    // rows when the list is sorted (else they are always 1, 2, 3... from the top)
    struct Idx { bool on = false; bool follow = false; };
    static Idx& IdxOf(const std::string& listId);
    bool SumRowShown() const;                                            // the «Σύνολο» row is drawn under the rows

    // ---- the list module's own state (per table: one list may be drawn in several windows)
    struct Table;        // its drawing state, the rows' widths and sums (worked out when data / page / filters / sort / Σ change)
private:
    std::string id_;
    const ListColDef* defs_ = nullptr; int n_ = 0;
    std::vector<ListNumCol> nums_; bool numsSet_ = false;
    std::vector<std::string> parts_; bool partsSet_ = false;
    std::map<ImGuiID, std::shared_ptr<Table>> tables_;
    Table* cur_ = nullptr;
    void FillRowSum(Table& t);
    void FillFormulas(Table& t);
    SheetRefs Refs() const;                                              // the columns a formula sees: A, B, C... in the screen's own order
    void OpenSheet(Table& t, bool fullScreen);
    void SheetWindow(Table& t, const std::string& title);               // the list as a spreadsheet (full screen or a window)
    void SetupColumns(Table& t);
    void HeaderRow(Table& t);
    void Remember();
    void Ended(Table& t, const ImRect& outer);
    void Export(Table& t, const std::vector<std::vector<std::string>>& rows, bool all, const std::string& title, bool filtersKept,
                const std::string& search, int sums, const std::vector<std::vector<double>>* nums);
    std::string RowHeader() const;
    int PartsN() const;
    template <class RowT, class TextOf> bool Matches(const RowT& r, const TextOf& textOf, int ncols, int skipCol = -1) const;
};

// columns.ini: the order of every list's columns, by name (loaded at start, written when a column is moved)
void ColLoad(const std::string& path);
void ColSaveIfChanged();
bool ListIsDocCol(const char* name);              // a receipt / partner-document column (hidden while BM_RECEIPTS is off)
std::string ListFilterKey(const ListView& g);     // the search and column filters as text (cache keys)

// ---- templates ----------------------------------------------------------------------------------------------------
template <class RowT, class TextOf>
bool ListView::Matches(const RowT& r, const TextOf& textOf, int ncols, int skipCol) const {
    for (auto& [col, vals] : cf.in) if (col != skipCol && !vals.empty() && !vals.count(ShowDate(textOf(r, col)))) return false;
    for (auto& [col, t] : cf.text) if (col != skipCol && !t.empty() && FoldGreek(ShowDate(textOf(r, col))).find(FoldGreek(t)) == std::string::npos) return false;
    if (q[0]) {
        const std::string fq = FoldGreek(q); bool any = false;
        for (int c = 0; c < ncols && !any; c++) any = FoldGreek(ShowDate(textOf(r, c))).find(fq) != std::string::npos;
        if (!any) return false;
    }
    return true;
}
// a row passes the list's search and column filters (except skipCol's own filter)
template <class Row, class TextOf>
bool ListRowMatches(const Row& r, const ListView& g, const TextOf& textOf, int ncols, int skipCol = -1) {
    for (auto& [col, vals] : g.cf.in) if (col != skipCol && !vals.empty() && !vals.count(ShowDate(textOf(r, col)))) return false;
    for (auto& [col, t] : g.cf.text) if (col != skipCol && !t.empty() && FoldGreek(ShowDate(textOf(r, col))).find(FoldGreek(t)) == std::string::npos) return false;
    if (g.q[0]) {
        const std::string fq = FoldGreek(g.q); bool any = false;
        for (int c = 0; c < ncols && !any; c++) any = FoldGreek(ShowDate(textOf(r, c))).find(fq) != std::string::npos;
        if (!any) return false;
    }
    return true;
}
template <class RowT, class TextOf>
std::vector<const RowT*> ListView::Shown(const std::vector<RowT>& all, TextOf textOf, int ncols) const {
    std::vector<const RowT*> v; for (auto& r : all) if (ListRowMatches(r, *this, textOf, ncols)) v.push_back(&r);
    if (sort.keys.empty() || v.size() < 2) return v;
    // the sorted columns' texts are made once per row, not once per comparison
    std::vector<std::vector<std::string>> t(v.size()); for (size_t i = 0; i < v.size(); i++) for (auto& k : sort.keys) t[i].push_back(textOf(*v[i], k.first));
    std::vector<size_t> at(v.size()); for (size_t i = 0; i < at.size(); i++) at[i] = i;
    std::stable_sort(at.begin(), at.end(), [&](size_t a, size_t b) {
        for (size_t k = 0; k < sort.keys.size(); k++) { const int c = CmpShown(t[a][k], t[b][k]); if (c != 0) return sort.keys[k].second ? c < 0 : c > 0; }
        return false; });
    std::vector<const RowT*> out; out.reserve(v.size()); for (size_t i : at) out.push_back(v[i]);
    return out;
}
// rows -> their texts / numbers (helpers of Bind)
template <class Ptrs, class TextOf>
std::vector<std::vector<std::string>> ListTexts(const Ptrs& rows, const TextOf& textOf, int ncols) {
    std::vector<std::vector<std::string>> out; out.reserve(rows.size());
    for (auto* r : rows) { std::vector<std::string> cells(ncols); for (int c = 0; c < ncols; c++) cells[c] = ShowDate(textOf(*r, c)); out.push_back(std::move(cells)); }
    return out;
}
template <class Ptrs, class NumOf>
std::vector<std::vector<double>> ListNumbers(const Ptrs& rows, const NumOf& numOf, int ncols, const Pager* page) {
    size_t from = 0, to = rows.size();
    if (page) { from = std::min(rows.size(), (size_t)std::max(0, page->offset)); to = std::min(rows.size(), from + (size_t)std::max(1, page->pageSize)); }
    std::vector<std::vector<double>> out; out.reserve(to - from);
    for (size_t i = from; i < to; i++) { std::vector<double> n(ncols); for (int c = 0; c < ncols; c++) n[c] = numOf(*rows[i], c); out.push_back(std::move(n)); }
    return out;
}
// a column's values among the rows passing the other filters
template <class Rows, class TextOf>
std::vector<std::pair<std::string, int>> ListValues(const Rows& rows, const ListView& g, const TextOf& textOf, int ncols, int col, const std::string& search) {
    std::map<std::string, int> n; const std::string fq = FoldGreek(search);
    for (auto& r : rows) if (ListRowMatches(r, g, textOf, ncols, col)) { std::string v = ShowDate(textOf(r, col)); if (fq.empty() || FoldGreek(v).find(fq) != std::string::npos) n[v]++; }
    std::vector<std::pair<std::string, int>> v(n.begin(), n.end());
    std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return CmpShown(a.first, b.first) < 0; });       // dates in time order, numbers by size
    return v;
}
template <class Rows, class TextOf, class NumOf>
void ListView::Bind(const Rows& all, TextOf textOf, int ncols, NumOf numOf) {
    using R = std::decay_t<decltype(*std::begin(all))>;
    const Rows* rows = &all;
    data.texts = [this, rows, textOf, ncols](bool filtered) {
        std::vector<const R*> v;
        for (auto& r : *rows) if (!filtered || ListRowMatches(r, *this, textOf, ncols)) v.push_back(&r);
        GridSort(v, sort, [&](int c, const R& a, const R& b) { return CmpShown(textOf(a, c), textOf(b, c)); });
        return ListTexts(v, textOf, ncols); };
    data.values = [this, rows, textOf, ncols](int col, const std::string& s) { return ListValues(*rows, *this, textOf, ncols, col, s); };
    if constexpr (std::is_same_v<NumOf, ListNoNums>) data.numbers = nullptr;
    else data.numbers = [this, rows, textOf, numOf, ncols](bool pageOnly) {
        std::vector<const R*> v; for (auto& r : *rows) if (ListRowMatches(r, *this, textOf, ncols)) v.push_back(&r);
        GridSort(v, sort, [&](int c, const R& a, const R& b) { return CmpShown(textOf(a, c), textOf(b, c)); });
        return ListNumbers(v, numOf, ncols, pageOnly ? &pager : nullptr); };
    data.totals = nullptr;
}
template <class RowT, class Rows, class TextOf, class NumOf>
void ListView::BindShown(const std::vector<const RowT*>& shown, const Rows& all, TextOf textOf, int ncols, NumOf numOf) {
    const std::vector<const RowT*>* sh = &shown; const Rows* rows = &all;
    data.texts = [this, sh, rows, textOf, ncols](bool filtered) {
        if (filtered) return ListTexts(*sh, textOf, ncols);
        std::vector<const RowT*> v; for (auto& r : *rows) v.push_back(&r);
        GridSort(v, sort, [&](int c, const RowT& a, const RowT& b) { return CmpShown(textOf(a, c), textOf(b, c)); });
        return ListTexts(v, textOf, ncols); };
    data.values = [this, rows, textOf, ncols](int col, const std::string& s) { return ListValues(*rows, *this, textOf, ncols, col, s); };
    if constexpr (std::is_same_v<NumOf, ListNoNums>) data.numbers = nullptr;
    else data.numbers = [this, sh, numOf, ncols](bool pageOnly) { return ListNumbers(*sh, numOf, ncols, pageOnly ? &pager : nullptr); };
    data.totals = nullptr;
}

// A list read from the database a page at a time. Its view (order, sort, page, filters) is `g`; the rows are fetched
// again whenever any of them changes. While something is searched / filtered, every row is read and matched here.
// (A list that reads its page itself and only needs the search / filters / data from here: Override, with its own view.)
template <class Row> struct ListModel {
    ListView g;
    ListView* other = nullptr;                                // Override: the list's own view (its filters, its data)
    ListView& V() { return other ? *other : g; }
    struct Pg { std::vector<Row> rows; int count = 0; };
    Cached<Pg> cache;
    void Init(int ncols, SortSpec defaultSort, int pageSize) {
        if (!g.order.empty()) return;
        for (int i = 0; i < ncols; i++) g.order.push_back(i);
        g.sort.keys = defaultSort; g.pager.pageSize = std::min(pageSize, kListMaxRows);
    }
    // fetch(sort, offset, limit) -> rows of that page; count() -> all rows; key = whatever else the query depends on
    template <class Fetch, class Count> const Pg& Load(const std::string& key, Fetch fetch, Count count) {
        const Pg& p = cache.get(key + "|" + SortKeyStr(g.sort.keys) + "|" + std::to_string(g.pager.offset) + "|" + std::to_string(g.pager.pageSize), [&] {
            Pg r; r.count = count(); r.rows = fetch(g.sort.keys, g.pager.offset, g.pager.pageSize); return r; });
        g.pager.total = p.count; lastPage = &p.rows;
        if (g.pager.offset > 0 && g.pager.offset >= g.pager.total) g.pager.Reset();
        return p;
    }
    Cached<std::vector<Row>> allCache; Cached<Pg> filteredCache;
    template <class Fetch> const std::vector<Row>& All(const std::string& key, Fetch fetch) {
        return allCache.get(key + "|" + SortKeyStr(g.sort.keys), [&] { return fetch(g.sort.keys, 0, 1000000); });
    }
    // the numbers of a row (NaN: not a number column) and, when its SQL can, the database's sums over every page (same filters)
    std::function<double(const Row&, int)> numOf;
    std::function<std::vector<double>()> dbTotals;
    const std::vector<Row>* lastPage = nullptr;              // the page the list drew this frame
    // the list's data (g.data) from this model: texts and filter values from every row, numbers of the page / of every row
    template <class Fetch, class TextOf> void SetData(const std::string& key, Fetch fetch, TextOf textOf, int ncols) {
        ListView& v0 = V();
        v0.data.texts = [this, key, fetch, textOf, ncols](bool filtered) {
            const auto& all = All(key, fetch);
            std::vector<const Row*> v; for (auto& r : all) if (!filtered || ListRowMatches(r, V(), textOf, ncols)) v.push_back(&r);
            GridSort(v, V().sort, [&](int c, const Row& a, const Row& b) { return CmpShown(textOf(a, c), textOf(b, c)); });
            return ListTexts(v, textOf, ncols); };
        v0.data.values = [this, key, fetch, textOf, ncols](int col, const std::string& s) { return ListValues(All(key, fetch), V(), textOf, ncols, col, s); };
        v0.data.numbers = [this, key, fetch, textOf, ncols](bool pageOnly) -> std::vector<std::vector<double>> {
            if (!numOf) return {};
            if (pageOnly) { std::vector<const Row*> v; if (lastPage) for (auto& r : *lastPage) v.push_back(&r); return ListNumbers(v, numOf, ncols, nullptr); }
            const auto& all = All(key, fetch);
            std::vector<const Row*> v; for (auto& r : all) if (ListRowMatches(r, V(), textOf, ncols)) v.push_back(&r);
            GridSort(v, V().sort, [&](int c, const Row& a, const Row& b) { return CmpShown(textOf(a, c), textOf(b, c)); });
            return ListNumbers(v, numOf, ncols, nullptr); };
        v0.data.totals = [this]() -> std::vector<double> { if (!dbTotals) return {}; return dbTotals(); };
    }
    template <class Fetch, class Count, class TextOf> const Pg& LoadT(const std::string& key, Fetch fetch, Count count, TextOf textOf, int ncols) {
        SetData(key, fetch, textOf, ncols);
        return LoadF(key, fetch, count, textOf, ncols);
    }
    // For a list that keeps its own view and reads its page itself (into `rows`, `total`): the list's data comes from here,
    // and while something is searched / filtered (in `view`), its page and total too. keys: the sort its query uses.
    std::string lastFilter;
    template <class Fetch, class TextOf> void Override(ListView& view, const SortSpec& keys, const std::string& key, Fetch fetch, TextOf textOf, int ncols, std::vector<Row>& rows, int& total) {
        other = &view;
        g.sort.keys = keys; SetData(key, fetch, textOf, ncols); lastPage = &rows;
        Pager& pager = view.pager;
        const std::string fk = ListFilterKey(view);
        if (fk != lastFilter) { lastFilter = fk; pager.Reset(); }
        if (fk.empty()) return;
        const auto& all = All(key, fetch);
        const Pg& p = filteredCache.get(key + "|" + SortKeyStr(keys) + "|" + fk + "|" + std::to_string(pager.offset) + "|" + std::to_string(pager.pageSize), [&] {
            Pg r; for (auto& row : all) if (ListRowMatches(row, view, textOf, ncols)) { if (r.count >= pager.offset && r.count < pager.offset + pager.pageSize) r.rows.push_back(row); r.count++; }
            return r; });
        rows = p.rows; total = p.count;
    }
    template <class Fetch, class Count, class TextOf> const Pg& LoadF(const std::string& key, Fetch fetch, Count count, TextOf textOf, int ncols) {
        if (!g.Filtered()) return Load(key, fetch, count);
        const auto& all = All(key, fetch);
        const Pg& p = filteredCache.get(key + "|" + SortKeyStr(g.sort.keys) + "|" + ListFilterKey(g) + "|" + std::to_string(g.pager.offset) + "|" + std::to_string(g.pager.pageSize), [&] {
            Pg r; for (auto& row : all) if (ListRowMatches(row, g, textOf, ncols)) { if (r.count >= g.pager.offset && r.count < g.pager.offset + g.pager.pageSize) r.rows.push_back(row); r.count++; }
            return r; });
        g.pager.total = p.count; lastPage = &p.rows;
        if (g.pager.offset > 0 && g.pager.offset >= g.pager.total) g.pager.Reset();
        return p;
    }
};

// The payment ranking of clients (Προσφορές, and each client's profile): state of one such table.
struct QualityView { ListView g; char q[128] = ""; std::string from, to; bool blkS = true, blkJ = true, blkT = true, more = false; };

// A small list on the module whose rows are already in memory: text(row, col) is what a column shows (for sorting,
// filtering, Excel), cell(row, col) draws it, click(row) when the row is clicked; num(row, col) its numbers (Σ).
template <class Row, class Text, class Cell, class Click, class Num>
void DrawMiniListN(const char* id, ListView& g, const ListColDef* cols, int n, const std::vector<Row>& all, Text text, Cell cell, Click click, Num num,
                   std::function<std::vector<double>()> dbTotals = {}) {
    if (g.order.empty()) {
        for (int i = 0; i < n; i++) g.order.push_back(i); g.pager.pageSize = 10;
        // a list with a date column opens with the most recent first (the person may sort otherwise)
        if (g.sort.keys.empty()) for (int i = 0; i < n; i++) { const std::string nm = cols[i].name; if (nm.rfind("Ημ", 0) == 0 || nm.rfind("ΗΜ", 0) == 0) { g.sort.keys = { { i, false } }; break; } }
    }
    ImGui::PushID(id);
    g.DrawClearFilters();
    const std::vector<const Row*> rows = g.Shown(all, text, n);
    g.pager.total = (int)rows.size(); if (g.pager.offset >= g.pager.total) g.pager.Reset();
    g.BindShown(rows, all, text, n, num);
    if (dbTotals) g.data.totals = [&g, dbTotals]() -> std::vector<double> { return dbTotals(); };
    // many columns keep their natural widths and scroll sideways (a squeezed header is unreadable); columns nobody filled in take no room
    // a table that scrolls sideways gets the height of its rows (else Dear ImGui squeezes it into what is left of the window)
    const int shownRows = std::max(1, std::min(g.pager.pageSize, g.pager.total - g.pager.offset)) + (g.SumRowShown() ? 1 : 0) + (g.offerAdd ? 1 : 0);
    const float listH = n > 7 ? ImGui::GetTextLineHeight() * 2.0f + ImGui::GetStyle().CellPadding.y * 2.0f + 8.0f
                              + shownRows * (ImGui::GetTextLineHeight() + ImGui::GetStyle().CellPadding.y * 2.0f + 1.0f) + ImGui::GetStyle().ScrollbarSize + 4.0f : 0.0f;
    if (g.Begin(id, "##list", cols, n, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_Hideable | (n > 7 ? ImGuiTableFlags_ScrollX : 0), ImVec2(0, listH))) {
        g.emptyOff.clear();
        if (!all.empty()) for (int c = 0; c < n; c++) {
            if (!cols[c].arrows) continue;
            bool any = false; int seen = 0;
            for (auto& r : all) { if (++seen > 500) { any = true; break; } if (!text(r, c).empty()) { any = true; break; } }
            if (g.offerAdd && (std::find(g.offerAddCols.begin(), g.offerAddCols.end(), c) != g.offerAddCols.end() || std::any_of(g.offerAddFields.begin(), g.offerAddFields.end(), [c](const ListView::AddField& f) { return f.col == c; }))) any = true;   // a column to write in stays
            if (!any) g.emptyOff.push_back(c);
            if (std::find(g.offCols.begin(), g.offCols.end(), c) != g.offCols.end()) continue;      // switched off: stays off
            ImGui::TableSetColumnEnabled(g.Pos(c), any && (kReceipts || !ListIsDocCol(cols[c].name)));
        }
        if (g.offerAdd) { auto commit = std::move(g.offerAdd); g.offerAdd = {}; if (!g.offerAddFields.empty()) g.AddRow(g.offerAddFields, commit); else g.AddRow(g.offerAddCols, commit); }
        for (int i = g.pager.offset; i < std::min(g.pager.total, g.pager.offset + g.pager.pageSize); i++) {
            ImGui::PushID(i); g.Row();
            ImGuiID rowId = 0;
            for (int d = 0; d < n; d++) {
                ImGui::TableSetColumnIndex(d);
                if (std::find(g.offCols.begin(), g.offCols.end(), g.order[d]) != g.offCols.end()) continue;
                if (rowId == 0) { rowId = RowSelectable("##row"); ImGui::SameLine(0, 0); }
                cell(*rows[i], g.order[d]);
            }
            if (rowId != 0 && ImGui::IsMouseClicked(0) && ImGui::GetCurrentContext()->HoveredId == rowId) click(*rows[i]);
            ImGui::PopID();
        }
        g.End();
    }
    DrawPager(g.pager, "pg");
    ImGui::PopID();
}
template <class Row, class Text, class Cell, class Click>
void DrawMiniList(const char* id, ListView& g, const ListColDef* cols, int n, const std::vector<Row>& all, Text text, Cell cell, Click click) {
    DrawMiniListN(id, g, cols, n, all, text, cell, click, ListNoNums{});
}

// ---- Excel ----------------------------------------------------------------------------------------------------------
bool SaveWorkbook(const std::string& title, const std::vector<xlsx::Sheet>& sheets);   // Save As, write, the note
void DrawExportNote();                                                                    // the note after an export
xlsx::Sheet ExportInfoSheet(const std::string& title, const std::vector<std::pair<std::string, std::string>>& lines);
bool ExcelButton(const char* id, const char* tip);                                        // the green «Excel» button
