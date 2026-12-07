# The screens' code (src/ui) — how it is laid out

Until 2026-11-30 every screen lived in one `App.cpp` of ~18,200 lines. It is now one file per top-menu tab, plus a few
shared modules. Nothing on screen changed in the split itself (same labels, same ids: the UI test scripts pass
unchanged); the list module became a class (below), and a few things were made easier to read (end of this note).

## Files

| File | What it holds |
|---|---|
| `App.cpp` | `RunApp`: the window, the style, the frame loop, the page switch, the windows any page can open, `ui_prefs.ini` |
| `Nav.cpp` | the navigation bar (icons with their names), page names, the size of the letters |
| `AppCore.cpp` / `.h` | the basics: includes, `UI_NOTE` (tests), dates, money, colours, the confirm modal, `AppState g_app`, `Cached<>`, cards, attachments, the error banner |
| `Pickers.cpp` / `.h` | the search pickers (client / service / package / partner / building), the date range, the filter pickers |
| `ListView.cpp` / `.h` | the list module: every table that shows a list (see below) |
| `Open.h` | the `Open…()` functions: the one way a screen opens another screen's window |
| `Screens.h` | what the screens share besides `Open.h`: the types they pass around, each screen's functions (and the little state) another screen uses, grouped by file |
| `Ui.h` | includes all of the above: every `.cpp` includes just this |
| `screens/Home.cpp` | Αρχική |
| `screens/Dashboard.cpp` | Αναλυτικά σύνολα (from Αρχική) |
| `screens/Clients.cpp` | Πελάτες: the list, the client form, a client's card and its panels |
| `screens/Management.cpp` | Διαχείριση: managed buildings, a building's window (fund, residents, months, deposit) |
| `screens/ManagementBills.cpp` | Διαχείριση: building partners, expense shortcuts, the monthly expenses |
| `screens/Buildings.cpp` | buildings and apartments (timelines, a building's details and charges) |
| `screens/Joint.cpp` | κοινόχρηστα: joint services, charging a building |
| `screens/Services.cpp` | Υπηρεσίες and Πακέτα Υπηρεσιών, their cards |
| `screens/Contracts.cpp` | Συμβάσεις |
| `screens/Ledger.cpp` | Χρεώσεις / Πληρωμές / Αποδείξεις, the payment card |
| `screens/Charges.cpp` | the charge dialogs, installments, «Νέα είσπραξη», paying a partner |
| `screens/Scoring.cpp` | Αξιολόγηση |
| `screens/Partners.cpp` | Συνεργάτες |
| `screens/Offers.cpp` | Προσφορές and the payer ranking |
| `screens/Search.cpp` | Αναζήτηση |
| `screens/Notes.cpp` | Σημειώσεις |
| `screens/Storage.cpp` | Αποθήκη |
| `screens/QuickCharge.cpp` | Συντόμευση Χρέωσης |
| `screens/History.cpp` | Ιστορικό & Ανάλυση (the cube) |
| `screens/Settings.cpp` | Ρυθμίσεις (database, backups, logs, archive) |
| `screens/Story.cpp` | Ιστορικό ενεργειών: three tabs (Υπηρεσίες / Διαχείριση / Συμβάσεις); each thing (charge + its costs, contract, κοινόχρηστο, fund move) with how it is now, a correction form, and its whole history from the audit log |

Rules: a screen's own state stays `static` in its file; another screen reaches it only through a function named for what
it does (`GoToPage`, `OpenManagedBuilding`, `OpenRecordPaymentFor`, …, listed at the end of `Screens.h`). The only shared
variable is `g_app` (the database connection and the loaded lists). What another file uses is declared once in a header (functions
by prototype, types and constants in full). A change to one screen rebuilds one file (~1,000 lines), not 18,000; with
`CL=/MP` the files build side by side.

## The list module: `ListView`

Every list is one `ListView` object. It keeps what the person did with it (column order — also in `columns.ini` by
name —, sort keys, page, column filters, search), its sums settings, and its drawing state (widths measured from the
rows, the «Excel · Σ» menu, the Excel question). There are no hidden hooks: a list says where it begins and ends.

```cpp
static ListModel<SI> m;                         // rows read from the database a page at a time (its view is m.g)
m.Init(ST_COUNT, {{ST_NAME, true}}, 50);
const auto& pg = m.LoadT("store", fetch, count, textOf, ST_COUNT);   // also gives the list its data (filters, Excel, Σ)
m.g.Numbers({ {ST_SPENT, LN_MONEY, 1} });       // which columns are numbers: how Σ writes them, and +1 / -1 / 0 in the row sum
m.numOf = [](const SI& v, int c) -> double { ... };                 // a row's typed numbers
m.dbTotals = [] { return ListDbSums({ {ST_SPENT, total} }); };       // the database's SUM over every page, when it can
if (m.g.Begin("store", "storetable", cols, ST_COUNT, flags, size)) { // «Excel · Σ» button, columns, header (sort / filter / move)
    for (auto& it : pg.rows) {
        ImGui::PushID(it.id); m.g.Row();                             // a row (its row sum is filled in)
        if (m.g.Col(ST_NAME)) CellText(it.name.c_str());             // a column, wherever the person moved it
        ...
        ImGui::PopID();
    }
    m.g.End();                                                       // the «Σύνολο» row, the menu, Excel
}
DrawPager(m.g.pager, "storepager");
```

* Rows already in memory: `lv.Bind(rows, textOf, ncols, numOf)` (the list filters, sorts and pages them), or
  `lv.BindShown(shown, all, textOf, ncols, numOf)` when the screen filtered and sorted them itself.
* Small lists: `DrawMiniListN(id, lv, cols, n, rows, text, cell, click, num)` does all of it in one call.
* A list that reads its own page but wants the search / filters / data of a model: `model.Override(lv, keys, …)`.
* Lines drawn under a row (details) use `ImGui::TableNextRow()`: they are not rows of the list and get no row sum.
* `lv.freezeCols` keeps the first columns in view; `lv.autoPage = false` when the list sets its page size itself.

## Easier to read (2026-11-30)

* The navigation bar names every icon under it; the bar grows with the letters.
* «Αα Γράμματα» (next to the settings): the size of the letters for the whole program, 85–150%, kept in
  `ui_prefs.ini`; also Ctrl + / Ctrl − / Ctrl 0. Paddings and tiles grow with it.
* Hints and notes are brighter.
* Every list's menu button says what it holds: «Excel · Σ ▾» (blue while sums are shown).
* The cube: axis names on their own cards, bigger dots, a colour bar «λίγα → πολλά», and «Τι δείχνει;» explains it
  in plain words.
