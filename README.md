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
- **Εφαρμογή** freezes each job's numbers and adds what we owe him to «Χρωστάμε». **Κλείσιμο οριστικά** freezes the
  settlement record itself; it cannot be undone.
- Tables: `settle_terms`, `settle_costs`, `settlements`, `settlement_lines`, `service_split` (migrations v45–v46).
- The tab has a «(i) Πώς δουλεύει» window that explains all this in Greek.

**Main screen.** The four tiles are unchanged: Πληρωθήκαμε, Πληρώσαμε, Μας χρωστάνε, Χρωστάμε. Below them:
- «Μένουν σε εμάς» = in − out − ΦΠΑ of the settlements.
- «Εκκαθαρίσεις με συνεργάτες»: before settlement / to the partner / ΦΠΑ / net profit, plus a line that adds every
  euro back up. The figures come from `settleTotals`.
- «(i) Τι σημαίνουν τα νούμερα» explains the route of the money.

**Partners list.** The «Προς εκκαθάριση» column shows, per partner, the jobs ready to settle and the jobs whose client
still owes (`settleOpenCounts`).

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
- `DB_SCHEMA.md` — the database tables
- `backend/README.md` — the .NET HTTP backend (optional; the app opens the database file by default)
- `graphify-out/graph.html` — an interactive map of the code (open in a browser; `GRAPH_REPORT.md` summarises it)
