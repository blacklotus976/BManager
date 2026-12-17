# BManager: organisation check and clean-architecture plan (2026-12-13)

Checked against commit `d909dc9` («13th December version for testing»). Nothing in the code was changed for this check.

## 1. Screens: does each one own its file?

Mostly yes: `src/ui/screens/` has 21 files, one per area, and `App.cpp` (467 lines) only dispatches. The places where the names and the wiring disagree:

| What | Where it is now | Why it confuses |
|---|---|---|
| «Διαχείριση» page | `PAGE_JOINT` → `DrawManagementScreen()` in `Management.cpp` + `ManagementBills.cpp` | the enum says JOINT; `Joint.cpp` is a different thing (κοινόχρηστα) |
| «Πακέτα» page | `PAGE_PACKAGES` → `DrawMasterServicesScreen()` inside `Services.cpp` | packages have no file of their own |
| «Πελάτες» page | `PAGE_CLIENTS` → `DrawUsersScreen()` | users vs clients naming |
| Buildings | `PAGE_BUILDINGS` and `PAGE_APARTMENTS` both → `DrawApartmentsScreen()` | two enum values, one page |
| Ledger tabs | the tab bar (Χρεώσεις / Πληρωμές / Αποδείξεις) is written inline in `App.cpp` | screen code living in the dispatcher |
| Dashboard | its «◄ Πίσω» button is inline in `App.cpp` | same |
| `PAGE_CASH` | declared, never drawn, never navigated to | dead |

**Suggestion:** one `Screen` entry per page in a single table (`{ PAGE_X, "Τίτλος", icon, DrawX }`), used by both `Nav.cpp` and `App.cpp`. Rename the enum to what the user sees (`PAGE_MANAGEMENT`, `PAGE_PACKAGES` → `Packages.cpp`), drop `PAGE_CASH` and the `PAGE_APARTMENTS` alias, and move the ledger tab bar and the dashboard button into their own screens.

## 2. Tables: do they all share the list class?

Most lists go through `ListView` (sorting, filters, column order, the Excel sheet, export). These data lists are still drawn by hand with `ImGui::BeginTable`, so they miss all of that:

- `Management.cpp`: `dist` (distribution), `##aptstays`, `mfund` (fund), `mres` (residents)
- `ManagementBills.cpp`: `##backrows`, `##pl`
- `Ledger.cpp`: `rclines` (receipt lines)
- `Charges.cpp`: `rpopen`
- `Clients.cpp`: `usgrid`
- `Settings.cpp`: `accounts`
- `Story.cpp`: `##f`, `##months`

Edit grids (`plan`, `ctnewrows`, `jcrows`, `##pkpick`, the quick-charge picker `##t`) and the «tiles» layouts are fine as they are: they are forms, not lists.

**Suggestion:** move the 12 lists above to `ListView`, starting with `mfund` and `mres` (the most used).

## 3. Leftover and deprecated code

- `src/SqliteConn.cpp.bak_before_partnerfix`: a 441 KB old copy committed by mistake. Delete.
- `src/stockviewer/`: a separate stock/crypto chart app (15 files), not part of BManager or its build. Move to its own repository.
- `DataConn` has 311 methods. **41 are not called by the app.** 30 of them are used only by tools/tests (seeders, `make_*_db`):
  `addPaymentBatch, addService, addServiceUser, advancedSearchPayments, advancedSearchServices, advancedSearchUsers, countFundActions, countManagedBuildings, fundExpense, getAllPayments, getClientOffers, getMasterServiceSummaries, getPaymentsForApartment, getPaymentsForService, getPaymentsForUser, getReceiptPaymentIds, getReceipts, getReceiptsForUser, getRecentMoney, getRecentPayments, getResidentById, getServicesForUser, issueReceipt, pageFundActions, pageMoney, payOutCharge, residentFundMoves, resolveMonthlyBill, setServiceCost, verifyAuditLog`.
  The rest are called nowhere outside the connection itself:
  `countPackageBuyers, pagePackageBuyers, debtAging, getJointSharesFor, getTotalPaid, getTotalPending, moneyByMethod, periodCharges` (plus `logAction` and `errorLogPath`, which are internal helpers).
  **Suggestion:** delete the 8 dead ones. Move the tool-only ones to a `DevTools`/seed interface, so the endpoint list (section 5) holds only what the app really calls.
- `getJointServices()` is marked «legacy» in `DataConn.h`. `residents.legacy_user_id` is still read by the management queries, so keep it until the old data is migrated.
- About 2,500 lines of `SqliteConn.cpp` are migrations from schema 1 to 54. They are needed only for very old files. Once every real database is on 54 or later, collapse them into one «create schema 54» script plus the migrations from 54 onwards.
- Test `tests/ui/scripts/08_server_login.txt` clicks the now-faded «.NET» option. Switch it via `config.ini` instead.

## 4. Easing the SQL file

`SqliteConn.cpp` is 10,451 lines with about 717 SQL statements in one class. It is already sorted into 38 `// ---` sections, so the split is mechanical. Proposed layout:

```
src/db/
  Connection.h / .cpp        open, close, transactions, prepared-statement helpers (Bind, ColText), errors
  Schema.cpp                 create tables + migrations (later: one schema-54 script + newer migrations)
  Audit.cpp                  audit log, hash chain, anchors, deletions archive
  repos/
    ClientsRepo.cpp          users, residents, phone-book pickers
    BuildingsRepo.cpp        buildings, apartments, apartment history, managed buildings, deposit limits
    ServicesRepo.cpp         services, packages (master services), offers, store items
    ChargesRepo.cpp          charges, payments, allocations, receipts, installment plans
    ManagementRepo.cpp       monthly bills, building partners, shortcuts, fund, κοινόχρηστα
    ContractsRepo.cpp        contracts
    PartnersRepo.cpp         partners, settlements, partner costs
    ReportsRepo.cpp          totals, metrics, timeline, paged report queries, search
    NotesRepo.cpp, AttachmentsRepo.cpp
  SqliteConn.cpp             thin: implements DataConn by forwarding to the repos
```

Each repo gets the `Connection&` and nothing else. The screens keep calling `DataConn` exactly as today, so the split changes no behaviour and can be done one repo at a time, with the UI test chain run after each.

The .NET backend already has the same shape (`Controllers/` + `Services/` per area). Use the same area names on both sides (Clients, Buildings, Services, Charges, Management, Contracts, Partners, Reports), so a C++ repo and a .NET service match one to one.

## 5. One configuration file: app functions → endpoints

Today `HttpConn.cpp` writes 84 URLs by hand (`"/api/auth/login"`, …). `HttpConnStubs.inc` is generated for the methods that aren't ported yet. Proposal: **one file is the contract**, read by both sides.

`api/endpoints.json` (in the repo, shipped next to the exe):

```json
{
  "version": 1,
  "endpoints": [
    { "fn": "searchUsers",   "area": "clients",  "method": "GET",  "url": "/api/clients/search",
      "params": [ {"name": "q", "type": "string", "in": "query"}, {"name": "offset", "type": "int", "in": "query"}, {"name": "limit", "type": "int", "in": "query"} ],
      "returns": "User[]" },
    { "fn": "addUser",       "area": "clients",  "method": "POST", "url": "/api/clients",
      "params": [ {"name": "user", "type": "User", "in": "body"} ], "returns": "bool" },
    { "fn": "getChargesFor", "area": "charges",  "method": "GET",  "url": "/api/clients/{userId}/charges",
      "params": [ {"name": "userId", "type": "int", "in": "path"} ], "returns": "Charge[]" }
  ]
}
```

And the place it talks to, in `config.ini` (one line per install):

```ini
data_url=sqlite:small.db              ; the C++ connection straight to a file
; data_url=https://office-pc:5080     ; the .NET backend
```

How each side uses it:

- **C++:** a small generator (the same idea as `tools/gen_httpconn_stubs.py`) reads `endpoints.json` and writes `HttpConn` methods, replacing the hand-written URLs and the stubs. `main.cpp` picks `SqliteConn` or `HttpConn` from the scheme of `data_url`. The screens never know which one it is.
- **.NET:** one startup routine reads the same file and maps each entry to its service method (`app.MapMethods(e.url, …)`), or a generator writes the controllers. A test fails when an entry has no matching method.
- **Both:** a check run in CI lists every `DataConn` method that has no entry yet: the port progress, the same thing the settings screen shows today as «N από M κλήσεις».

**Order of work, each step on its own and tested:**
1. Delete the leftovers (backup file, dead methods, `PAGE_CASH`). Move stockviewer out.
2. Screen table in one place; rename the pages.
3. Split `SqliteConn.cpp` into `src/db/` repos, one area per step.
4. Write `endpoints.json` for the 84 calls the server already has; generate `HttpConn` from it.
5. Add the rest area by area, the same order as the repos.
6. Move the 12 hand-drawn lists to `ListView`.
