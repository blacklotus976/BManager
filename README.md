# BManager — PropertyManager

Desktop management app for a building-management / home-services business: clients, buildings & apartments,
services & packages, bills (charges), payments, receipts, attachments, reports. Dear ImGui + GLFW + SQLite,
single static executable.

## Build — Windows (Visual Studio 2022 + vcpkg)

```bat
set VCPKG_ROOT=C:\path\to\vcpkg          :: once, or edit the default inside the script
build_imgui.bat                          :: app + tests -> dist\PropertyManager.exe
build_imgui.bat video                    :: also installs FFmpeg for the in-app video player
```
If CMake complains about the toolset: `set MSVC_TOOLSET=none` and run again.
Works with Dear ImGui 1.91 (vcpkg) and 1.92+: the few font-size calls that differ are behind `IMGUI_VERSION_NUM`
(`src/ui/Nav.cpp`, `src/ui/ListView.cpp`). The script builds and runs every test, `settle` and `store` included, and
refuses a release if one fails.

## Build — Linux

```bash
sudo apt install cmake g++ libglfw3-dev libgl-dev
sudo apt install libavformat-dev libavcodec-dev libswscale-dev libavutil-dev   # optional: in-app video
./build_linux.sh                                                               # app + tests
./build-linux/PropertyManager
```

## Εκκαθάριση με συνεργάτη (partner settlement)

A job done by a partner can be charged «χωρίς κόστος τώρα»: nothing is owed to him yet and the whole amount counts as
ours. Later, in the partner card → **Εκκαθάριση δουλειών**, the jobs the client has paid in full are settled:

```
gross (ΦΠΑ inside) − deductions before ΦΠΑ  →  /1.24  →  net + ΦΠΑ
net − deductions before the split           →  partner % / our %
our % − deductions after the split          =  our profit (before income tax, which is yearly)
partner pays ΦΠΑ on his Τιμολόγιο            →  payable = share + his ΦΠΑ;  ΦΠΑ to the state = ΦΠΑ − his ΦΠΑ
e.g. 100 €, 24%, 60%:  partner 60.00 + ΦΠΑ 7.74 + ours 32.26 = 100.00
```

- One function for the maths: `src/Settle.h` (`ComputeSettle`), used by the screen and by the database.
- **Εφαρμογή** freezes each job's numbers and writes what we owe as our cost (paid from «Πληρωμές» → «Συνεργάτες (κόστη μας)»).
  **Αναίρεση** takes it back while nothing was paid. **Κλείσιμο οριστικά** freezes the settlement record itself; it cannot be undone.
- Tables: `settle_terms`, `settle_costs`, `settlements`, `settlement_lines`, `service_split` (migrations v45–v46, v74–v75). Details: `docs/CLEARANCES.md`.
- The tab has a «(i) Πώς δουλεύει» window that explains all this in Greek.

**Main screen.** The four tiles are unchanged: Πληρωθήκαμε, Πληρώσαμε, Μας χρωστάνε, Χρωστάμε. Below them:
- «Μένουν σε εμάς» = in − out − ΦΠΑ of the settlements.
- «Εκκαθαρίσεις με συνεργάτες»: before settlement / to the partner / ΦΠΑ / net profit, plus a line that adds every
  euro back up. The figures come from `settleTotals`.
- «(i) Τι σημαίνουν τα νούμερα» explains the route of the money.

**Partners list.** The «Προς εκκαθάριση» column shows, per partner, the jobs ready to settle and the jobs whose client
still owes (`settleOpenCounts`).

## Managed buildings: monthly expenses (2026-12-08)

- **One active month per building.** «+ Καταχώριση εξόδων μήνα» is greyed out while a month is active, and
  `addMonthlyBill` refuses a second one.
- **Our fee is always a line of the month** («Αμοιβή διαχείρισης (δική μας)», `monthly_bill_reasons.is_fee`, migration
  v47). It is filled in with the building's last fee and may be 0. The buildings list shows that last fee as «Αμοιβή μας».
  The list also has «Αρχικό αποθεματικό», the «Αρχικό υπόλοιπο» moves, next to «Τρέχον αποθεματικό».
- **Every apartment can be charged.** An apartment with no resident is charged to the building's own client for that
  apartment, so the resident is only information.
- **«Διόρθωση εξόδων…»** corrects the active month (`editMonthlyBill`): lines and shares change. Per person and apartment:
  - a share that grows gets one more charge;
  - a share that shrinks loses what is still owed first;
  - money paid beyond the new share pays what the same person still owes in that month;
  - the rest is returned to them, as an «Επιστροφή» line (an `out` charge, paid) in the same month.
  
  Receipts are never touched; a share whose paid part has a receipt is refused. The window says how much to give back.

## Lists: the empty first row

Clients, services, our partners, a building's partners and its apartments & residents start with an empty row ("–" in
the numbers strip). Double-click a cell and write, Tab moves to the next cell, Enter saves, and the row empties for the
next entry. Each list checks its own rules (a name is required, no duplicate service or apartment, a resident needs an
apartment). Errors show as (!) on the row. The code is in `ListView::AddRow`, or `offerAdd` for lists drawn by
`DrawMiniListN`.

## Lists as spreadsheets: formula columns (2026-12-08)
Every list has two buttons at its top right: the enlarge button (the list as a spreadsheet, full screen or in a window)
and «...» (the sheet, sums, row numbers, Excel export).
- Like Excel: letters A, B, C... over the column names, in the order the list shows its columns, a row-number column, a
  Σ row, and an empty column on the right: a click there (or «+ Νέα στήλη με τύπο») starts a new formula column.
- The formula bar at the top («Όνομα», «fx =») never moves. While typing, a dropdown suggests columns (by letter, by name
  after «[», or by part of the name) and functions (by name, or by what they do: «μήκος» finds LEN); ↑ ↓ choose, Tab puts
  it in. A click on a column while typing puts its letter in. Enter applies, Esc goes back.
- Nothing wrong is accepted: unknown columns or functions (SIZE → «μήπως εννοείτε LEN»), a column after this one, wrong
  argument counts, empty or duplicate names. The reason shows in red under the bar. Data problems (÷0 in one row) show in
  that cell only.
- Formulas are SAVED with column names ([Τιμή]), shown with letters: moving a column changes its letter in the formula,
  never the result. Renaming a formula column renames it in the formulas that use it.
- About 70 functions: numbers (SUM, AVERAGE, ROUND, SIGN, MOD...), whole columns (C:C with SUM, SUMPRODUCT, COUNTIF, SUMIF,
  RANK, LARGE...), texts (LEN, LEFT, SUBSTITUTE, SEARCH...), logic (IF, IFERROR, AND, CHOOSE...), dates (TODAY, YEAR,
  DAYS...). «Συναρτήσεις» opens a searchable list with examples; a click puts one into the formula.
- Changes stay in the sheet until it is closed: «Να αποθηκευτούν;» then «Σίγουρα;». Kept in `sheets.ini` next to
  `columns.ini` (the app, never the database), per list; the list itself and the Excel export show them.
- Not done: a separate OS window (needs ImGui's docking edition; left for later).

## Lists: the first row follows the rules (2026-12-08)
The empty first row of clients, partners, services and a building's apartments adds an entry in place, with the same
rules as the forms (`src/ui/Validate.*`, shared):
- A click starts writing (Tab / Enter / Esc as in a form). Choice cells open their list on click (a client's type:
  Ιδιώτης / Επιχείρηση / Πολυκατοικία). Required cells are marked; a building needs its address instead of a name.
- Checked while typing, the cell turns red with the reason: ΑΦΜ (9 digits + check digit, not used by another client),
  Τ.Κ. (5 digits), phone (Greek 10 digits or +country), email, IBAN (country, length, mod-97), amounts (not negative),
  lengths, and duplicates (partner / service name, client / service code).
- Enter saves only when everything is right; otherwise the reason shows on the row (the «(!)» mark).

## Charging a service: one step at a time (2026-12-08)
The charge window («Στοιχεία Πληρωμής») is six sections that open one after another: who (only from the services side),
which service (only from a client), how much, how much is paid now, our cost (which partner; «Τώρα, όλο» or «Μέρος τώρα /
αργότερα», or settled later with the partner), products used. A filled section stays open with a summary in its title.
Save is enabled once the cost step is reached; products are optional. Editing an existing charge opens every section.

## Forms: the keyboard (2026-12-08)
Every form (new client, service, partner, monthly expenses, payments...) works from the keyboard:
- **Tab**, **↓**: the next field. **Shift+Tab**, **↑**: the previous one. **←/→** at the start or end of a text also move to the previous or next field.
- **Enter**: saves (the form's Αποθήκευση / Καταχώριση), then confirms in the confirm window. In a multi-line text Enter is a new line.
- **Esc**: closes without saving; if something was typed, it asks first («Απόρριψη αλλαγών;»).
- A wrong value (phone, ΑΦΜ, email, Τ.Κ., a ΑΦΜ or code already used) shows in red beside the field, and Save, button or Enter, waits until it is right. The new-client form follows the same rules as the list's first row.
- In code: `FormButton` / `FormCancel` (AppCore) in place of `ImGui::Button` for a form's save and cancel; `FormKeysFrame()` once a frame. UI test: `tests/ui/scripts/12_form_keys.txt` (fresh db).

## Text fields: «Aa» and «EN/ΕΛ» (2026-12-08)
Every text field (forms, lists' first row, filters, the sheet's formula bar, the extra «όνομα → τιμή» details) shows two small marks at its right end:
- **Aa**: amber while letters come out as capitals (Caps Lock on, or Shift held), grey otherwise.
- **EN / ΕΛ**: the keyboard's language right now (blue EN, green ΕΛ); Alt+Shift switches it. Hover for a short explanation.
- Dimmed until you type in the field; very narrow cells show them only while typing. Numbers-only fields have none.
- In code: `UiInputText`, `UiInputTextWithHint`, `UiInputTextMultiline` (src/ui/TextMarks.h) in place of ImGui's; every screen uses them. On Linux the language is taken from the last letter typed, and Caps Lock is not shown.

## Problems: fixed and still open (2026-12-29)

### Fixed

| Problem | Now |
|---|---|
| The history of a clearance was empty | Every job with its numbers and deductions |
| What we owe partners: 420 € in one place, 290 € in another | One number everywhere. The partner list was counting what the clients owe |
| After a clearance the app pointed to a hidden screen | It points to «Πληρωμές» → «Συνεργάτες (κόστη μας)» |
| Contracts with partners never reached clearance | One job per service and partner, ready when the contract is over (paid, or cancelled with nothing owed) |
| A contract distributed after it was paid | Its jobs are ready at once |
| No way to take back a wrong clearance | «Αναίρεση», until the partner is paid or the clearance is closed |
| The products a job took were not shown in the clearance | A «!» and a ready list. The amount is typed by hand |
| A charge waiting for clearance could not be deleted, nor its contract cancelled | Both work |
| After «Επιστροφή» the history check could complain for no reason | Fixed, also for databases where it had already happened |

The data side is covered by tests. The new screens still have to be tried by hand.

### Still open

**Clearances**
- The partner card's «Κινήσεις» and «Στατιστικά» do not show contracts shared by several partners. They are only in «Εκκαθάριση δουλειών».
- A service with no suggested % starts at 0% for the partner. Check it before clearing.

**Backups**
- The daily copies are on the same disk as the database, and they do not include `attachments/`.
- There is no button to copy the database to a folder of your choice (planned).

**Choosing the database**
- The path is typed by hand and not checked. «Επιλογή βάσης…» is planned.
- A folder with a Greek name may fail to open. Not tried yet.

**Excel of everything**
- Links to charges, payments and contracts are bare numbers, and there are many sheets.

**Database**
- `empty.db` (in `build/Release`) opens with a warning: two old checkpoints do not match its history. It was there before these changes.
- `cleared_service_costs` and `cleared_cost_lines` are leftovers that no screen reads. `fruits.db` has 42 and 49 rows in them: look before removing them.
- An upgrade cannot be taken back, and an older copy of the app should not open an upgraded file. Keep a copy first.

**HTTP backend**
- It does not have everything the app does: some functions only work with the database file.

### To decide

1. Backup to a chosen folder: only with a button, or every day by itself?
2. One clear Excel, or a second technical one with everything?
3. When the catalogue goes back in time, a newer service that is still used stays. Is that right?
4. Is `small.db` only for tests, and does the real database start empty?

Bigger plans (ΦΠΑ, documents, myDATA, logins, server) are in `ROADMAP.md`.

## Data

- `data.db` (SQLite, WAL mode) next to the executable, plus `data.db-wal` / `data.db-shm` while it runs.
- `attachments/` next to the database: attached files, named by their SHA-256.
- `backups/`: a daily copy of the database and the audit-log checkpoints.
- Move or back up the database **with** its `attachments/` folder (close the app first, or copy the -wal/-shm too).

## Docs

- `docs/ARCHITECTURE_REVIEW.md` — data model, integrity rules, roadmap
- `docs/UI_PROPOSALS.md` — edit history / receipts UI, search at 70k clients
- `docs/PROMOTIONS_DESIGN.md` — contracts, promotions and offers (design)
- `docs/JOINT_CHARGES.md` — Κοινόχρηστα: costs split across a building's apartments; error log
- `docs/INSTALLMENTS.md` — installment plans and their single receipt
- `docs/UI_STRUCTURE.md` — the screens, one file each under `src/ui/screens/`
- `docs/HISTORY_AND_BACKUPS.md` — history, going back, backups, Excel, and what is planned
- `docs/DATABASE_NOTES.md` — where the database stands, what is not final
- `docs/CLEARANCES.md` — how clearances with partners work
- `DB_SCHEMA.md` — the database: how it works, and every table with its columns (picture: `docs/db_schema.png`)
- `backend/README.md` — the .NET HTTP backend (optional; the app opens the database file by default)
- `graphify-out/graph.html` — an interactive map of the code (open in a browser; `GRAPH_REPORT.md` summarises it)
