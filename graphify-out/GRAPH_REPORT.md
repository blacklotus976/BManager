# Graph Report - PropertyManager  (2026-12-29)

## Corpus Check
- 169 files · ~489,113 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 9 file(s) not represented in the graph (top: (none) 3, .bat 3, .zip 2)

## Summary
- 5974 nodes · 15638 edges · 283 communities (230 shown, 53 thin omitted)
- Extraction: 74% EXTRACTED · 26% INFERRED · 0% AMBIGUOUS · INFERRED: 3991 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `de802cd1`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- DataConn
- MRow
- PrefsLoad
- ToCents
- ManagedRowDto
- ListView.cpp
- SqliteConn
- ListView
- main
- UiTest.cpp
- XlsxWriter.h
- Eval
- vector
- Money.h
- Ui.h
- MonthlyBill
- BManagerDb
- Payment
- PaymentDto
- .call
- MonthPerson
- IActionResult
- SheetVal
- QualityRow
- .AddRowOne
- Contract
- Task
- MonthFund
- PaymentFilter
- Buildings.cpp
- main.cpp
- SqliteConn.cpp
- Resident
- PartnerJob
- FundMove
- User
- ExportAllSheets
- DrawHomeScoringPreview
- ReceiptDto
- BuildingPartner
- correct_test.cpp
- ResidentQualityRow
- Receipt
- rewind_test.cpp
- BManager — Architecture Review & Roadmap
- JointOp
- UserDto
- Scenario
- ImVec2
- Partner
- Residency
- StoreMove
- Offer
- ScenarioMoney
- Sha256
- AuthService
- ManageScore
- RewindGroup
- AppState
- ReceiptQuery
- MoneyPayment
- PackagePayout
- ClientChargeRow
- CubeHit
- JointServiceSummary
- ListView::Table
- StoreItem
- 1. Showing an edited payment (crucial)
- PartnerDoc
- Attachment
- Seed.cpp
- DrawMainWindow
- HttpConn
- impl_
- CubeKey
- FundActionRow
- TextBuf
- ListModel
- SettlementLine
- BManager — Roadmap / TODO
- .savePackage
- ProfitRow
- MonthlyBillDto
- SettleRow
- Rf.h
- EntityClientRow
- HomeFigures
- ManagedRow
- DrawKeyPanel
- BuildingFund
- ProfileState
- Pager
- Κοινόχρηστα — joint charges
- History.cpp
- BuildingAgg
- ExpenseShortcut
- PartnerStat
- DrawPaymentDialog
- HttpConn.cpp
- string
- DeletionRow
- ResidentOwing
- Service
- Face
- ReceiptsService
- ShowDate
- json
- MoneyQuery
- ScoreRow
- UserColId
- Task
- PRow
- Promotions, offers and contracts — design (not implemented yet)
- Cached
- main
- CashNow
- AuditRow
- DebtRow
- FundTotals
- IncomeSplit
- PkgForm
- PayGroup
- BManager — PropertyManager
- GraphNode
- BuildingPartnerLine
- Page
- BManager — PropertyManager
- ErrorLog.h
- vector
- SqResults
- Dtos.cs
- Installments (Πληρωμή σε δόσεις)
- BillReason
- ClientMix
- AccountRow
- AptMove
- Scoring.cpp
- ShareTotals
- ServerLink.cpp
- NavIcon
- DrawCube
- PayOrder
- SqliteConn.cpp
- UserRow
- ChargeRow
- JointChargeState
- History, going back, backups, Excel
- UI tests (PM_uitest)
- run.sh
- build_linux.sh
- XlsxWriter.h
- Clients.cpp
- ScTable
- Story.cpp
- JointLine
- MoneyTotals
- ManagedSql
- ReceiptRow
- Settings.cpp
- JointShare
- AptCharge
- Clearances with partners (Εκκαθαρίσεις): how they work now
- JointRow
- Search.cpp
- Axes
- Settlement
- Nav.cpp
- CalendarEvent
- FundAction
- SqContext
- MoneyRow
- PaymentPlan
- gen_httpconn_stubs.py
- SettleTotals
- SqMRow
- DrawSubject
- BManager.Api.Contracts
- QcPages
- SettleNumbers
- json
- BillSql
- AppCore.cpp
- ModeState
- Screens.h
- Subject
- ReceiptLineRow
- Blob
- 8. Every table (version 75: 61 tables, 101 links)
- CommonUse
- CubeProf
- TableGeo
- ColGroup
- EntityState
- BManager.Api.csproj
- ShareSql
- BackupInfo
- JointService
- SqlBinds
- OpenOwingRow
- ServiceRow
- EditState
- QualityView
- PartnerHit
- The database: where it stands
- ChSql
- SheetState
- UserColDef
- StoryCat
- ContractInstallment
- ListView::Draft
- MasterService
- Note
- SqARow
- seed_demo.cpp
- CommonCandidate
- UsageState
- ReadResident
- BackRow
- vector
- ScFunds
- CommonShortcut
- Score.h
- BillSuggestion
- RecordDeletionRow
- StoreMonth
- PackageBuyer
- CalItem
- BuildingRow
- OfferUseRow
- NavItem
- FundScores
- AllocationRow
- BManager scan: what we have, what we lack (08.12.2026)
- ToCents
- ClientOwing
- main
- ContractOwing
- ServerLink.h

## God Nodes (most connected - your core abstractions)
1. `SqliteConn` - 484 edges
2. `DataConn` - 432 edges
3. `FromCents()` - 176 edges
4. `ToCents()` - 174 edges
5. `ImVec2` - 173 edges
6. `Eur()` - 138 edges
7. `CellText()` - 134 edges
8. `HttpConn` - 126 edges
9. `ShowDate()` - 121 edges
10. `main()` - 115 edges

## Surprising Connections (you probably didn't know these)
- `Εκκαθάριση με συνεργάτη (partner settlement)` --references--> `ComputeSettle()`  [INFERRED]
  README.md → src/Settle.h
- `The numbers (100 €, ΦΠΑ 24%, partner 60%)` --references--> `ComputeSettle()`  [INFERRED]
  docs/CLEARANCES.md → src/Settle.h
- `5. Where it is in the code` --references--> `DrawGoBack()`  [INFERRED]
  docs/HISTORY_AND_BACKUPS.md → src/ui/screens/Story.cpp
- `Lists: the empty first row` --references--> `DrawMiniListN()`  [INFERRED]
  README.md → src/ui/ListView.h
- `Forms: the keyboard (2026-12-08)` --references--> `Button()`  [INFERRED]
  README.md → tests/ui/UiTest.cpp

## Import Cycles
- None detected.

## Communities (283 total, 53 thin omitted)

### Community 1 - "MRow"
Cohesion: 0.09
Nodes (20): MRow, Allocated, Amount, BatchId, CreatedAt, Direction, Id, Method (+12 more)

### Community 2 - "PrefsLoad"
Cohesion: 0.18
Nodes (20): PrefJoin(), PrefOrderApply(), PrefsLoad(), PrefSortParse(), PrefSortStr(), PrefSplit(), PrefsSaveIfChanged(), PrefsSerialize() (+12 more)

### Community 3 - "ToCents"
Cohesion: 0.05
Nodes (43): BillReasonDto, Amount, IsFee, Partner, PartnerId, Reason, JointShareDto, Amount (+35 more)

### Community 4 - "ManagedRowDto"
Cohesion: 0.09
Nodes (21): ManagedPageBody, Limit, Offset, Sort, Text, ManagedRowDto, Address, Afm (+13 more)

### Community 5 - "ListView.cpp"
Cohesion: 0.07
Nodes (49): SheetColsOf(), SheetGen(), SheetRowSumOf(), ColApply(), ColFilterPopup(), ColKey(), ColLine(), ColLoad() (+41 more)

### Community 6 - "SqliteConn"
Cohesion: 0.03
Nodes (36): BManager backend (.NET 9, EF Core, SQLite), Parity test (backend must answer exactly like SqliteConn), Porting the next area, Run it, Security checklist (do not skip), Using it from the app, SqliteConn::contractsToPackages(), SqliteConn::errorLogPath() (+28 more)

### Community 7 - "ListView"
Cohesion: 0.03
Nodes (46): 2. Tables: do they all share the list class?, 3. Leftover and deprecated code, 4. Easing the SQL file, 5. One configuration file: app functions → endpoints, BManager: organisation check and clean-architecture plan (2026-12-13), Easier to read (2026-11-30), The list module: `ListView`, The screens' code (src/ui) — how it is laid out (+38 more)

### Community 8 - "main"
Cohesion: 0.10
Nodes (13): 1. Bugs (confirmed), FormatMoney(), RoundMoney(), SqliteConn::ensureFeeService(), PayDate(), TrimR(), main(), main() (+5 more)

### Community 9 - "UiTest.cpp"
Cohesion: 0.06
Nodes (55): FormIgnoreNextEnter(), OnFilesDropped(), SetMainWindow(), Active(), AfterRender(), BeforeWindow(), Button(), Centre() (+47 more)

### Community 10 - "XlsxWriter.h"
Cohesion: 0.08
Nodes (40): Cell, isNum, num, style, text, Col(), Crc(), Esc() (+32 more)

### Community 11 - "Eval"
Cohesion: 0.07
Nodes (63): ChangeCase(), Chars(), CivilFrom(), DateText(), DaysFrom(), Eval, calc_, check_ (+55 more)

### Community 12 - "vector"
Cohesion: 0.05
Nodes (21): FromCents(), SqliteConn::contractOwings(), SqliteConn::getAllPayments(), SqliteConn::getCommonCandidates(), SqliteConn::getCommonShortcuts(), SqliteConn::getFuturePayments(), SqliteConn::getManagedBuildings(), SqliteConn::getMasterServices() (+13 more)

### Community 13 - "Money.h"
Cohesion: 0.09
Nodes (17): lastId(), main(), pay(), main(), Q1(), main(), Need(), Ago() (+9 more)

### Community 14 - "Ui.h"
Cohesion: 0.12
Nodes (34): CollectInstallments(), CtEditLines(), CtFrom(), CtItems(), CtNeed(), CtNewPackage, code, name (+26 more)

### Community 15 - "MonthlyBill"
Cohesion: 0.04
Nodes (44): MonthlyBill, analysed, analysed_parts, building_id, building_paid, collected, covered, created_at (+36 more)

### Community 16 - "BManagerDb"
Cohesion: 0.10
Nodes (20): BManagerDb, ManagedBuildings, PartnerCosts, PaymentBatches, Residencies, PartnerCostRow, ChargeId, PartnerId (+12 more)

### Community 17 - "Payment"
Cohesion: 0.06
Nodes (35): ReceiptLine, amount, charge, HttpConn::getAllPayments(), HttpConn::getFuturePayments(), PaymentFrom(), Payment, amount_due (+27 more)

### Community 18 - "PaymentDto"
Cohesion: 0.05
Nodes (46): MoneyDto, Allocated, Amount, BatchId, CreatedAt, Direction, Id, Method (+38 more)

### Community 19 - ".call"
Cohesion: 0.09
Nodes (11): HttpConn::getMasterServices(), HttpConn::getMasterServiceSummaries(), HttpConn::healthy(), HttpConn::setupNeeded(), HttpConn::HttpConn(), ListFrom(), MasterServiceFrom(), ServiceFrom() (+3 more)

### Community 20 - "MonthPerson"
Cohesion: 0.07
Nodes (27): MonthCell, apartment_id, charged, op, paid, person, MonthOp, date (+19 more)

### Community 21 - "IActionResult"
Cohesion: 0.07
Nodes (12): DoneResult, EditBillResult, ErrorResult, IdResult, LabelBody, AuthController, HealthController, BuildingsController (+4 more)

### Community 22 - "SheetVal"
Cohesion: 0.12
Nodes (15): SheetCalc, memo_, ranges_, SheetFnInfo, args, cat, desc, example (+7 more)

### Community 23 - "QualityRow"
Cohesion: 0.08
Nodes (24): QualityRow, chargesClient, chargesJoint, cost, daysClient, daysJoint, dueClient, dueJoint (+16 more)

### Community 24 - ".AddRowOne"
Cohesion: 0.08
Nodes (22): AddHowOf(), AddIsNumber(), AddRowButtons(), AddRowButtonsW(), DraftsOf(), AddField, check, choices (+14 more)

### Community 25 - "Contract"
Cohesion: 0.08
Nodes (26): Contract, batch_id, cancelled, collected, cost, created_at, dates, end_date (+18 more)

### Community 26 - "Task"
Cohesion: 0.05
Nodes (26): BuildingDto, Address, Afm, Area, CreatedAt, Id, PostalCode, ServiceDto (+18 more)

### Community 27 - "MonthFund"
Cohesion: 0.09
Nodes (23): MonthFund, feeOwedEnd, feeOwedStart, feePriorPaidIn, fundEnd, fundStart, items, otherIn (+15 more)

### Community 28 - "PaymentFilter"
Cohesion: 0.09
Nodes (23): PaymentFilter, apartmentId, buildingText, clientText, direction, fromDate, joint, jointOpId (+15 more)

### Community 29 - "Buildings.cpp"
Cohesion: 0.08
Nodes (39): SubstrCI(), AddMoney4(), AptDateLabel(), AptSaveError(), AptTimeline(), BuildBuildings(), BuildingOpenJoints(), ClearAptSaveError() (+31 more)

### Community 30 - "main.cpp"
Cohesion: 0.24
Nodes (18): AppFolder(), ConfigPath(), DatabaseFileExists(), DirNextToExe(), IsAbsolutePath(), IsEmptyDb(), IsFruitsDb(), IsSmallDb() (+10 more)

### Community 31 - "SqliteConn.cpp"
Cohesion: 0.13
Nodes (15): CubeCell, heat_money, heat_qty, money, qty, rank_money, rank_qty, service_id (+7 more)

### Community 32 - "Resident"
Cohesion: 0.08
Nodes (23): AptResidentRow, apartment, apartment_id, extra_json, owed, owedMonth, r, Resident (+15 more)

### Community 33 - "PartnerJob"
Cohesion: 0.09
Nodes (20): ChargeEconomics, costs, incomeChargeId, incomeDue, incomePaid, PartnerJob, amount, balance (+12 more)

### Community 34 - "FundMove"
Cohesion: 0.09
Nodes (22): FundMove, amount, apartment, apartment_id, balance, building_id, charge_id, created_at (+14 more)

### Community 35 - "User"
Cohesion: 0.10
Nodes (20): User, address, afm, apartment, apartment_id, area, building_id, client_building_id (+12 more)

### Community 36 - "ExportAllSheets"
Cohesion: 0.19
Nodes (6): DbFieldWord(), DbTableWord(), DbValueWord(), ExportAllSheets(), FlatJson(), JsonField()

### Community 37 - "DrawHomeScoringPreview"
Cohesion: 0.09
Nodes (39): Files, TruncToWidth(), GoToPage(), GoToApartment(), OpenContractView(), DrawHomeResidentOwings(), DrawHomeScoringPreview(), DrawHomeScreen() (+31 more)

### Community 38 - "ReceiptDto"
Cohesion: 0.10
Nodes (19): ReceiptDto, BankRef, BuildingId, CreatedAt, Id, IssueDate, Kind, Method (+11 more)

### Community 39 - "BuildingPartner"
Cohesion: 0.10
Nodes (20): BuildingPartner, active, address, afm, building, building_id, created_at, email (+12 more)

### Community 40 - "correct_test.cpp"
Cohesion: 0.17
Nodes (14): Dump(), Key, main(), Old(), One(), Rows, Sql(), State() (+6 more)

### Community 41 - "ResidentQualityRow"
Cohesion: 0.10
Nodes (19): ResidentQualityRow, active, apartment, building, building_id, delayDen, delayNum, due (+11 more)

### Community 42 - "Receipt"
Cohesion: 0.07
Nodes (23): Receipt, bank_ref, building_id, created_at, id, issue_date, kind, method (+15 more)

### Community 43 - "rewind_test.cpp"
Cohesion: 0.43
Nodes (12): path, Copy(), Last(), Line(), main(), One(), Rows, Scenario() (+4 more)

### Community 44 - "BManager — Architecture Review & Roadmap"
Cohesion: 0.11
Nodes (18): 11. The client's business (expresshomeservice.gr, crawled 2026-10-11), 12. Receipts (implemented, migration v4), 13. Extensibility: oil (litres) and future service types without schema churn, 14. State after the v7/v8 migrations (2026-10-11), 15. State after migrations v9–v10, 1. What the client actually needs, 2. What exists today (good parts), 3. Problems found (verified on a freshly seeded DB) (+10 more)

### Community 45 - "JointOp"
Cohesion: 0.12
Nodes (17): JointOp, batch_id, building_address, building_id, created_at, excluded, id, included (+9 more)

### Community 46 - "UserDto"
Cohesion: 0.08
Nodes (23): AdvancedUserSearch, Criteria, IdQuery, UserDto, Address, Afm, Apartment, ApartmentId (+15 more)

### Community 47 - "Scenario"
Cohesion: 0.04
Nodes (13): Compare(), Dump(), FindUser(), J(), Log, lines, main(), Mask() (+5 more)

### Community 48 - "ImVec2"
Cohesion: 0.08
Nodes (38): BeginCard(), EndCard(), DrawServiceFilterPicker(), DrawUserFilterPicker(), PageArrows(), PickBuilding(), PickClient(), PickerPopup() (+30 more)

### Community 49 - "Partner"
Cohesion: 0.15
Nodes (12): Partner, active, afm, created_at, email, extra_json, iban, id (+4 more)

### Community 50 - "Residency"
Cohesion: 0.10
Nodes (18): Apartment, building_id, extra_json, id, label, Building, address, afm (+10 more)

### Community 51 - "StoreMove"
Cohesion: 0.11
Nodes (18): StoreMove, charge_id, client, contract, contract_id, date, id, item_id (+10 more)

### Community 52 - "Offer"
Cohesion: 0.12
Nodes (16): Offer, cancel_reason, created_at, given, id, kind, name, note (+8 more)

### Community 54 - "Sha256"
Cohesion: 0.13
Nodes (13): Sha256, buf_, h_, len_, used_, Sha256Hex(), FileSha256(), SqlAppActor() (+5 more)

### Community 55 - "AuthService"
Cohesion: 0.07
Nodes (13): JwtOptions, Audience, ExpiryMinutes, Issuer, Secret, LoginResult, Clock, Now (+5 more)

### Community 56 - "ManageScore"
Cohesion: 0.11
Nodes (18): ManageScore, active, activeOwed, address, avgCollectDays, avgRefillDays, bills, building_id (+10 more)

### Community 57 - "RewindGroup"
Cohesion: 0.12
Nodes (15): RewindGroup, added, changed, first, key, kind, last, parts (+7 more)

### Community 58 - "AppState"
Cohesion: 0.07
Nodes (14): AppState, conn, dbPath, file, goneNames, jointServices, notes, reloadGen (+6 more)

### Community 59 - "ReceiptQuery"
Cohesion: 0.10
Nodes (20): ReceiptCond, Field, Building, Client, Method, Package, Service, id (+12 more)

### Community 60 - "MoneyPayment"
Cohesion: 0.11
Nodes (15): MoneyPayment, allocated, amount, batch_id, created_at, direction, id, method (+7 more)

### Community 61 - "PackagePayout"
Cohesion: 0.22
Nodes (7): PackagePayout, cost, mode, payNow, pct, service_id, vat

### Community 62 - "ClientChargeRow"
Cohesion: 0.11
Nodes (16): ClientChargeRow, balance, charge_id, client, contract, cost, costPaid, date (+8 more)

### Community 63 - "CubeHit"
Cohesion: 0.13
Nodes (15): CubeHit, client, date, due, id, kind, label, paid (+7 more)

### Community 64 - "JointServiceSummary"
Cohesion: 0.10
Nodes (19): JointServiceSummary, service, totalDue, totalNet, totalPaid, userNet, users, userTotalDue (+11 more)

### Community 65 - "ListView::Table"
Cohesion: 0.04
Nodes (48): ListView::Table, addDrawn, anyNum, askAll, askKeep, askSums, baseFont, bigClick (+40 more)

### Community 66 - "StoreItem"
Cohesion: 0.07
Nodes (26): StoreItem, active, bought, code, id, last_move, min_stock, name (+18 more)

### Community 67 - "1. Showing an edited payment (crucial)"
Cohesion: 0.14
Nodes (13): 1.1 In every list (Πληρωμές, timeline, client ledger), 1.2 Payment view window → new tab **«Ιστορικό αλλαγών»**, 1.3 Editing, 1.4 Towards the customer, 1. Showing an edited payment (crucial), 2.1 Receipt view, 2.2 Issuing, 2.3 Receipts tab (+5 more)

### Community 68 - "PartnerDoc"
Cohesion: 0.14
Nodes (14): PartnerDoc, amount, charge_id, date, id, method, notes, number (+6 more)

### Community 69 - "Attachment"
Cohesion: 0.14
Nodes (13): Attachment, created_at, entity, entity_id, file_name, id, kind, note (+5 more)

### Community 70 - "Seed.cpp"
Cohesion: 0.13
Nodes (13): Bundle, name, parts, CatSvc, amount, label, notes, pkg (+5 more)

### Community 71 - "DrawMainWindow"
Cohesion: 0.13
Nodes (19): 1. Screens: does each one own its file?, DrawMainWindow(), DrawErrorBanner(), SetFrameDataVersion(), RowClick(), NavBarH(), OpenContractForPackage(), HomeJumpToNotes() (+11 more)

### Community 73 - "HttpConn"
Cohesion: 0.05
Nodes (22): HttpConn::accounts(), HttpConn::portedCount(), HttpConn, Account, active, created_at, id, last_login_at (+14 more)

### Community 74 - "impl_"
Cohesion: 0.04
Nodes (39): Clock(), VideoView::Available(), VideoView::Close(), VideoView::IsOpen(), DrawZoomable(), ImageView, fitPending_, h_ (+31 more)

### Community 75 - "CubeKey"
Cohesion: 0.18
Nodes (11): CubeKey, address, area, code, id, money, name, phone (+3 more)

### Community 76 - "FundActionRow"
Cohesion: 0.15
Nodes (13): FundActionRow, balance, charged, collected, date, in, label, moveId (+5 more)

### Community 77 - "TextBuf"
Cohesion: 0.12
Nodes (14): TextBuf, data, AptNewResident, email, from, name, phone, ReceiptForm (+6 more)

### Community 78 - "ListModel"
Cohesion: 0.09
Nodes (31): CmpShown(), GridSort(), ListData, numbers, texts, totals, values, ListFilterKey() (+23 more)

### Community 79 - "SettlementLine"
Cohesion: 0.09
Nodes (21): SettlementLine, charge_date, charge_id, charged, client, client_paid, cost_charge_id, cutoff_date (+13 more)

### Community 80 - "BManager — Roadmap / TODO"
Cohesion: 0.15
Nodes (12): BManager — Roadmap / TODO, Key idea: every money line knows *what kind of money* it is, Later — Server, client portal, Viva Wallet, Open questions (client / accountant), Step 1 — Show the money honestly (UI first, tiny schema change), Step 2 — Tax details (needed before any real document), Step 3 — VAT on charges, Step 4 — Payment → right document (+4 more)

### Community 81 - ".savePackage"
Cohesion: 0.12
Nodes (5): SqliteConn::getJointServices(), SqliteConn::getMasterServiceSummaries(), serviceToJson(), VTrimStr(), main()

### Community 82 - "ProfitRow"
Cohesion: 0.17
Nodes (12): ProfitRow, avgDays, charged, clients, collected, cost, costOwed, costPaid (+4 more)

### Community 83 - "MonthlyBillDto"
Cohesion: 0.14
Nodes (14): MonthlyBillDto, BuildingId, Collected, Covered, CreatedAt, Id, Note, OpId (+6 more)

### Community 84 - "SettleRow"
Cohesion: 0.05
Nodes (45): SettleCost, amount, id, item_id, reason, stage, SettleOffer, item_id (+37 more)

### Community 85 - "Rf.h"
Cohesion: 0.26
Nodes (8): Clean(), IsValidRfCode(), MakeRfCode(), Mod97(), NormalizeRfCode(), main(), Lower(), main()

### Community 86 - "EntityClientRow"
Cohesion: 0.18
Nodes (10): EntityClientRow, balance, charges, cost, costPaid, due, name, paid (+2 more)

### Community 87 - "HomeFigures"
Cohesion: 0.18
Nodes (9): HomeFigures, charged, charges, collected, cost, costPaid, owed, scheduledIn (+1 more)

### Community 88 - "ManagedRow"
Cohesion: 0.09
Nodes (22): BillShare, amount, apartment, apartment_id, balance, charges, name, paid (+14 more)

### Community 89 - "DrawKeyPanel"
Cohesion: 0.24
Nodes (12): DaysFromCivil(), AxisLabel(), BucketRange(), DrawFaceGrid(), DrawFaceList(), DrawFaceSheet(), DrawHL(), DrawKeyPanel() (+4 more)

### Community 90 - "BuildingFund"
Cohesion: 0.29
Nodes (7): BuildingFund, charged, collected, cost, costPaid, open, ops

### Community 91 - "ProfileState"
Cohesion: 0.14
Nodes (14): ProfileState, charges, from, jfrom, jto, offers, owed, owedJ (+6 more)

### Community 92 - "Pager"
Cohesion: 0.14
Nodes (8): Pager, autoFit, autoKey, autoRows, listId, offset, pageSize, total

### Community 93 - "Κοινόχρηστα — joint charges"
Cohesion: 0.20
Nodes (9): Attachments (photos, videos, PDFs): how they are stored, Error log, Kinds (split logic) — add new ones without changing the database, One charge, many views — nothing counted twice, Residents over time (no overlaps), The rule, What gets stored (migration v11), Where it is in the app (+1 more)

### Community 94 - "History.cpp"
Cohesion: 0.14
Nodes (32): Approach(), DateMinusDays(), DbMode(), DepthAx(), DrawHistoryScreen(), DrawSheetBar(), Ease(), EaseTo() (+24 more)

### Community 95 - "BuildingAgg"
Cohesion: 0.09
Nodes (21): AptAgg, apt, collected, former, formerUserIds, owedIn, owedOut, paidOut (+13 more)

### Community 96 - "ExpenseShortcut"
Cohesion: 0.17
Nodes (12): ExpenseShortcut, amount, building_id, common, common_id, id, label, last_used (+4 more)

### Community 97 - "PartnerStat"
Cohesion: 0.20
Nodes (10): PartnerStat, active, cost, jobs, lastJob, name, owedNow, paid (+2 more)

### Community 98 - "DrawPaymentDialog"
Cohesion: 0.07
Nodes (58): Where it is in the code, OfferDiscount(), ComputeSettle(), set, SplitCents(), AddPeriodIso(), ApartmentName(), ApartmentOnDate() (+50 more)

### Community 99 - "HttpConn.cpp"
Cohesion: 0.11
Nodes (4): BuildingFrom(), HttpConn::getBuildings(), IdOf(), ToJson()

### Community 100 - "string"
Cohesion: 0.05
Nodes (22): MethodTotal, count, method, receipted, total, PartnerRow, jobs, last (+14 more)

### Community 101 - "DeletionRow"
Cohesion: 0.22
Nodes (9): DeletionRow, deleted_at, entity, hidden, id, label, record_id, restored_at (+1 more)

### Community 102 - "ResidentOwing"
Cohesion: 0.22
Nodes (9): ResidentOwing, apartment, building, building_id, name, owed, to, user_id (+1 more)

### Community 103 - "Service"
Cohesion: 0.13
Nodes (14): Service, code, cost_price, created_at, extra_notes, id, label, own_price (+6 more)

### Community 104 - "Face"
Cohesion: 0.10
Nodes (21): Face, allM, allQ, C, colAx, csm, csq, depth (+13 more)

### Community 105 - "ReceiptsService"
Cohesion: 0.05
Nodes (30): ReceiptsService, ChargeState, Direction, Status, DueInfo, Batch, Joint, Paid (+22 more)

### Community 106 - "ShowDate"
Cohesion: 0.10
Nodes (74): CellText(), ChargeLabel(), DateGr(), DirectionBadge(), LinkCell(), PayBadge(), SeriesLabel(), StatTile() (+66 more)

### Community 107 - "json"
Cohesion: 0.18
Nodes (4): ApartmentFrom(), MoneyFrom(), ResidencyFrom(), ResidentFrom()

### Community 108 - "MoneyQuery"
Cohesion: 0.25
Nodes (8): MoneyQuery, direction, fromDate, method, oursOnly, receipt, text, toDate

### Community 109 - "ScoreRow"
Cohesion: 0.12
Nodes (16): ScoreRow, both, clear, cleared, clients, delay, id, jobs (+8 more)

### Community 110 - "UserColId"
Cohesion: 0.12
Nodes (17): UserColId, UCOL_ADDR, UCOL_AFM, UCOL_APT, UCOL_AREA, UCOL_CODE, UCOL_COUNT, UCOL_CREATED (+9 more)

### Community 111 - "Task"
Cohesion: 0.07
Nodes (9): AccountDto, ResidencyDto, ApartmentId, FromDate, Id, ToDate, UserId, ValueResult (+1 more)

### Community 112 - "PRow"
Cohesion: 0.09
Nodes (23): PRow, AmountDue, AmountPaid, ApartmentId, Balance, BatchId, ChargeDate, ContractId (+15 more)

### Community 113 - "Promotions, offers and contracts — design (not implemented yet)"
Cohesion: 0.29
Nodes (6): 1. Principles, 2. Tables, 3. How a charge gets its price, 4. UI, 5. Phasing, Promotions, offers and contracts — design (not implemented yet)

### Community 114 - "Cached"
Cohesion: 0.13
Nodes (13): 2. Weird maths / data rules, 3. What slows the client down when logging his papers, 4. Splitting `ui/App.cpp` — design (done 2026-11-30: see `docs/UI_STRUCTURE.md` for the files as they are), 5. Suggested order of fixes, BManager scan — 25.11.2026, Cost / risk, Rules that keep it safe, Shape (+5 more)

### Community 115 - "main"
Cohesion: 0.08
Nodes (13): localtime_s(), ArchiveDeletion(), BindApartment(), BuildingToJson(), SqliteConn::ensureContractSumService(), SqliteConn::getBuildings(), SqliteConn::writeAuditAnchor(), MapUserRow() (+5 more)

### Community 116 - "CashNow"
Cohesion: 0.33
Nodes (5): CashNow, moneyIn, moneyOut, owedIn, owedOut

### Community 117 - "AuditRow"
Cohesion: 0.12
Nodes (16): AuditRow, action, actor, at, id, newData, oldData, reason (+8 more)

### Community 118 - "DebtRow"
Cohesion: 0.29
Nodes (7): DebtRow, oldest, over90, total, upTo30, upTo90, user_id

### Community 119 - "FundTotals"
Cohesion: 0.29
Nodes (7): FundTotals, collections, contributions, expenses, in, ourBills, out

### Community 120 - "IncomeSplit"
Cohesion: 0.29
Nodes (7): IncomeSplit, contracts, contractsOwed, contractsScheduled, fees, feesOwed, servicesOwed

### Community 121 - "PkgForm"
Cohesion: 0.12
Nodes (15): PkgForm, active, code, err, lines, name, oCode, oName (+7 more)

### Community 122 - "PayGroup"
Cohesion: 0.29
Nodes (7): PayGroup, Apartment, ApartmentUser, Day, Service, User, UserService

### Community 123 - "BManager — PropertyManager"
Cohesion: 0.12
Nodes (16): BManager — PropertyManager, Build — Linux, Build — Windows (Visual Studio 2022 + vcpkg), Charging a service: one step at a time (2026-12-08), Data, Docs, Fixed, Lists as spreadsheets: formula columns (2026-12-08) (+8 more)

### Community 124 - "GraphNode"
Cohesion: 0.12
Nodes (14): GraphNode, cols, offset, pos, rows, table, total, vel (+6 more)

### Community 125 - "BuildingPartnerLine"
Cohesion: 0.14
Nodes (14): BuildingPartnerLine, amount, bill_id, building, building_id, created_at, paid, paid_date (+6 more)

### Community 126 - "Page"
Cohesion: 0.10
Nodes (21): Page, PAGE_APARTMENTS, PAGE_BUILDINGS, PAGE_CLIENTS, PAGE_CONTRACTS, PAGE_DASHBOARD, PAGE_HISTORY, PAGE_HOME (+13 more)

### Community 127 - "BManager — PropertyManager"
Cohesion: 0.04
Nodes (50): RowDoubleClicked(), SheetState, appear, cellAt, cellBuf, cellFocus, cellKey, cells (+42 more)

### Community 128 - "ErrorLog.h"
Cohesion: 0.11
Nodes (19): CsvField(), Path(), ReadAll(), Row, message, source, time, SetFolder() (+11 more)

### Community 130 - "vector"
Cohesion: 0.07
Nodes (28): SortSpec, AptResidentsFrom(), BindText(), BuildUserPageWhere(), C(), CanonSvcSql(), ColText(), ContractWhere() (+20 more)

### Community 131 - "SqResults"
Cohesion: 0.09
Nodes (21): SqResults, apartments, bpartners, buildings, calendar, contracts, mgmt, notes (+13 more)

### Community 132 - "Dtos.cs"
Cohesion: 0.03
Nodes (68): ActAsBody, ActiveBody, AllocationDto, Amount, ChargeId, PaymentId, ApartmentDto, BuildingId (+60 more)

### Community 133 - "Installments (Πληρωμή σε δόσεις)"
Cohesion: 0.40
Nodes (4): Installments (Πληρωμή σε δόσεις), Paying the installments, The one receipt, What is stored (migration v12)

### Community 134 - "BillReason"
Cohesion: 0.10
Nodes (20): MasterServiceComponents, MasterServices, ServiceCosts, ServiceUsers, MasterServiceComponentRow, MasterServiceId, RemovedAt, ServiceId (+12 more)

### Community 135 - "ClientMix"
Cohesion: 0.40
Nodes (5): ClientMix, contracts, packages, services, user_id

### Community 136 - "AccountRow"
Cohesion: 0.09
Nodes (19): Accounts, Apartments, UserDeletions, AccountRow, Active, CreatedAt, Id, LastLoginAt (+11 more)

### Community 137 - "AptMove"
Cohesion: 0.11
Nodes (17): AptMove, before, bill_id, building_id, charge_id, date, due, kind (+9 more)

### Community 138 - "Scoring.cpp"
Cohesion: 0.28
Nodes (11): ClientCategoryCell(), ClientCategoryText(), ClientVerdict(), EarnerLabel(), ScBadge(), ScColor(), ScJudge(), ScLabel() (+3 more)

### Community 139 - "ShareTotals"
Cohesion: 0.40
Nodes (5): ShareTotals, feeCharged, feePaid, fundCharged, fundPaid

### Community 140 - "ServerLink.cpp"
Cohesion: 0.18
Nodes (10): Connect(), IsLocalHost(), Load(), Running(), Settings, dll, host, port (+2 more)

### Community 141 - "NavIcon"
Cohesion: 0.10
Nodes (20): NavIcon, IC_BOLT, IC_BOX, IC_BUILDING, IC_CHART, IC_COINS, IC_CONTRACT, IC_CUBE (+12 more)

### Community 142 - "DrawCube"
Cohesion: 0.17
Nodes (18): CellBox(), DrawAxes(), DrawCube(), DrawFlight(), EaseOutCubic(), EaseOutQuint(), FaceQuad(), Hash() (+10 more)

### Community 143 - "PayOrder"
Cohesion: 0.50
Nodes (4): PayOrder, DateAsc, DateDesc, ResolutionDesc

### Community 144 - "SqliteConn.cpp"
Cohesion: 0.03
Nodes (48): AddMonthsClamped(), AuditCanonical(), AuditGenesis(), Bind, d, s, text, BindAll() (+40 more)

### Community 145 - "UserRow"
Cohesion: 0.08
Nodes (26): Users, UserRow, Afm, ApartmentId, ClientBuildingId, Code, CreatedAt, Email (+18 more)

### Community 146 - "ChargeRow"
Cohesion: 0.11
Nodes (18): Charges, ChargeRow, AmountDue, AmountPaid, ApartmentId, Balance, BatchId, ChargeDate (+10 more)

### Community 148 - "JointChargeState"
Cohesion: 0.07
Nodes (28): JointChargeState, buildingId, compCost, compPaid, compPaidManual, compPartner, comps, confirming (+20 more)

### Community 149 - "History, going back, backups, Excel"
Cohesion: 0.17
Nodes (11): 1. The history (audit log), 2. Going back (menu «Ιστορικό» → tab «Επιστροφή»), 3. Backups, 4. Everything in Excel, 5. Where it is in the code, 6. Planned (not built), History, going back, backups, Excel, Limits (+3 more)

### Community 154 - "XlsxWriter.h"
Cohesion: 0.22
Nodes (9): StoreLink, current, id, last, money, moves, name, qty (+1 more)

### Community 155 - "Clients.cpp"
Cohesion: 0.14
Nodes (24): AptDisplay(), CardContractsSwitch(), CardWithContracts(), DrawAnalysis(), DrawDetailsBox(), DrawLineGraphs(), DrawProfitSplit(), DrawUsageStats() (+16 more)

### Community 156 - "ScTable"
Cohesion: 0.29
Nodes (10): ClientLabel(), DrawProfileVerdicts(), DrawScoreClients(), DrawScoreEarners(), DrawScoringScreen(), ScMonths(), ScPickRange(), ScRows() (+2 more)

### Community 158 - "Story.cpp"
Cohesion: 0.32
Nodes (16): ActionColor(), ActionWord(), DrawActionRecords(), DrawGoBack(), DrawStoryScreen(), Field(), FieldName(), GroupName() (+8 more)

### Community 159 - "JointLine"
Cohesion: 0.11
Nodes (19): Residents, ResidentRow, ApartmentId, CreatedAt, Email, EndDate, ExitOwed, FullName (+11 more)

### Community 160 - "MoneyTotals"
Cohesion: 0.15
Nodes (13): GroupedTotals, key, t, MoneyTotals, collected, count, dueAll, futureIn (+5 more)

### Community 161 - "ManagedSql"
Cohesion: 0.15
Nodes (13): ManagedSql, Address, Afm, Apts, Bid, Code, Email, Feec (+5 more)

### Community 162 - "ReceiptRow"
Cohesion: 0.12
Nodes (16): Receipts, ReceiptRow, BankRef, BuildingId, CreatedAt, Id, IssueDate, Method (+8 more)

### Community 163 - "Settings.cpp"
Cohesion: 0.15
Nodes (19): SetConfigValues(), WriteConfigSettings(), AfterLogin(), BeginServerSwitch(), DrawDataConnectionSettings(), DrawNodeGraphOverlay(), DrawServerLogin(), FindRowCenter() (+11 more)

### Community 164 - "JointShare"
Cohesion: 0.07
Nodes (29): BillReason, amount, from_fund, id, is_fee, paid, paid_amt, paid_date (+21 more)

### Community 165 - "AptCharge"
Cohesion: 0.13
Nodes (14): AptCharge, balance, bill_id, building_id, charge_id, date, due, kind (+6 more)

### Community 166 - "Clearances with partners (Εκκαθαρίσεις): how they work now"
Cohesion: 0.18
Nodes (10): Choices made, easy to change, Clearances with partners (Εκκαθαρίσεις): how they work now, Contracts, Products from the store, Still open, The idea, The numbers (100 €, ΦΠΑ 24%, partner 60%), The steps (+2 more)

### Community 167 - "JointRow"
Cohesion: 0.14
Nodes (12): JointDraft, rows, total, JointRow, amount, apartment_id, apt_label, included (+4 more)

### Community 168 - "Search.cpp"
Cohesion: 0.23
Nodes (15): ResetSearchForm(), SqCalendar(), SqCell(), SqChipWidth(), SqCompute(), SqDRow, blob, e (+7 more)

### Community 169 - "Axes"
Cohesion: 0.15
Nodes (17): Axes, n, s, si, u, ui, BuildAxes(), BuildBlobs() (+9 more)

### Community 171 - "Settlement"
Cohesion: 0.14
Nodes (14): Settlement, closed_at, created_at, cutoff_rule, gross, id, lines, notes (+6 more)

### Community 173 - "Nav.cpp"
Cohesion: 0.14
Nodes (16): DrawBarLights(), DrawBarSnow(), DrawNavBar(), DrawNavIcon(), DrawSantaHat(), ExportTitle(), JumpToLedger(), LedgerJumpFrame() (+8 more)

### Community 178 - "CalendarEvent"
Cohesion: 0.18
Nodes (10): CalendarEvent, amount, bill_id, building_id, date, detail, kind, ref_id (+2 more)

### Community 180 - "FundAction"
Cohesion: 0.14
Nodes (14): FundAction, balance, charged, collected, date, in, isOut, kindLabel (+6 more)

### Community 181 - "SqContext"
Cohesion: 0.14
Nodes (11): SqContext, aptMoves, aptsOf, buildings, currentResidents, mgmt, pastResidents, pkgsOfService (+3 more)

### Community 182 - "MoneyRow"
Cohesion: 0.15
Nodes (13): Money, MoneyRow, Amount, BatchId, CreatedAt, Direction, Id, Method (+5 more)

### Community 183 - "PaymentPlan"
Cohesion: 0.17
Nodes (12): PaymentPlan, batch_id, created_at, every, id, installments, label, paid (+4 more)

### Community 184 - "gen_httpconn_stubs.py"
Cohesion: 0.31
Nodes (7): arg_names(), hand_written(), main(), pure_virtuals(), split_top(), strip_comments(), strip_defaults()

### Community 185 - "SettleTotals"
Cohesion: 0.15
Nodes (13): SettleTotals, deductions, gross, partnerShare, partnerVat, payable, profit, settled (+5 more)

### Community 186 - "SqMRow"
Cohesion: 0.15
Nodes (13): SqMRow, amount, bid, blob, building, date, key, kind (+5 more)

### Community 187 - "DrawSubject"
Cohesion: 0.25
Nodes (8): DrawEditSave(), EditLine, chargeId, date, due, out, paid, what

### Community 188 - "BManager.Api.Contracts"
Cohesion: 0.06
Nodes (19): BackendOptions, DbPath, TimeZone, BootstrapOptions, AdminPassword, AuditScope, Actor, Reason (+11 more)

### Community 189 - "QcPages"
Cohesion: 0.24
Nodes (6): QcPages, done, key, kPage, rows, started

### Community 190 - "SettleNumbers"
Cohesion: 0.18
Nodes (11): SettleNumbers, base, gross, net, ourProfit, partnerShare, partnerVat, payable (+3 more)

### Community 191 - "json"
Cohesion: 0.12
Nodes (15): FundMoves, JointOps, PaymentPlans, FundMoveRow, BuildingId, Id, JointOpRow, BatchId (+7 more)

### Community 192 - "BillSql"
Cohesion: 0.14
Nodes (14): BillSql, BuildingId, Collected, Covered, CreatedAt, Id, Note, OpId (+6 more)

### Community 193 - "AppCore.cpp"
Cohesion: 0.04
Nodes (102): Forms: the keyboard (2026-12-08), FoldGreek(), AllDigits(), BeginGuardedModal(), CostCell(), CurrentTimestampFolder(), CurrentTimestampString(), DaysBetween() (+94 more)

### Community 194 - "ModeState"
Cohesion: 0.18
Nodes (11): ModeState, focusAx, focusId, hadBefore, inverse, selInit, svcBeforeInverse, svcKey (+3 more)

### Community 195 - "Screens.h"
Cohesion: 0.18
Nodes (8): ExtraRow, k, v, Money4, collected, owedIn, owedOut, paidOut

### Community 196 - "Subject"
Cohesion: 0.12
Nodes (17): Action, actor, at, firstId, rows, summary, Subject, acts (+9 more)

### Community 197 - "ReceiptLineRow"
Cohesion: 0.22
Nodes (9): ReceiptLines, ReceiptLineRow, Amount, ChargeDate, ChargeId, Id, Label, ReceiptId (+1 more)

### Community 198 - "Blob"
Cohesion: 0.22
Nodes (9): Blob, base, colM, colQ, half, hi, lo, rM (+1 more)

### Community 199 - "8. Every table (version 75: 61 tables, 101 links)"
Cohesion: 0.11
Nodes (17): 1. The idea in one picture, 2. Money, 3. Contracts and the catalogue, 4. Partners and clearances, 5. Building management, 6. The history (audit log), 7. Where it lives in the code, 8. Every table (version 75: 61 tables, 101 links) (+9 more)

### Community 200 - "CommonUse"
Cohesion: 0.18
Nodes (10): CommonUse, amount, bill_id, building, building_id, partner, partner_id, partnerActive (+2 more)

### Community 201 - "CubeProf"
Cohesion: 0.25
Nodes (8): CubeProf, build, builds, draw, frame, frames, load, loads

### Community 202 - "TableGeo"
Cohesion: 0.25
Nodes (8): TableGeo, cmax, cmin, cw, ok, rh, x0, y0

### Community 203 - "ColGroup"
Cohesion: 0.25
Nodes (7): ColGroup, col, first, label, n, open, tip

### Community 204 - "EntityState"
Cohesion: 0.25
Nodes (8): EntityState, charges, clients, from, ops, selClient, selOp, to

### Community 205 - "BManager.Api.csproj"
Cohesion: 0.29
Nodes (6): net9.0, Microsoft.EntityFrameworkCore.Sqlite (9.0.8), Microsoft.Extensions.Identity.Core (9.0.8), Microsoft.IdentityModel.JsonWebTokens (8.14.0), Swashbuckle.AspNetCore (9.0.4), Microsoft.NET.Sdk.Web

### Community 206 - "ShareSql"
Cohesion: 0.20
Nodes (10): ShareSql, Apt, AptId, Bal, Cid, Due, IsOut, Name (+2 more)

### Community 207 - "BackupInfo"
Cohesion: 0.20
Nodes (8): BackupInfo, bytes, charges, clients, lastChange, name, ok, version

### Community 208 - "JointService"
Cohesion: 0.29
Nodes (5): JointService, active, id, kind, service

### Community 209 - "SqlBinds"
Cohesion: 0.22
Nodes (4): MoneyWhere(), SqlBinds, b, where

### Community 210 - "OpenOwingRow"
Cohesion: 0.20
Nodes (10): OpenOwingRow, balance, charge_id, client, date, due, from, fromName (+2 more)

### Community 211 - "ServiceRow"
Cohesion: 0.25
Nodes (8): Services, ServiceRow, Code, CreatedAt, ExtraNotes, Id, Label, SuggestedPrice

### Community 212 - "EditState"
Cohesion: 0.17
Nodes (10): EditState, key, msg, msgErr, reason, v, ResolveCharge(), Resolved (+2 more)

### Community 215 - "QualityView"
Cohesion: 0.22
Nodes (9): QualityView, blkJ, blkS, blkT, from, g, more, q (+1 more)

### Community 216 - "PartnerHit"
Cohesion: 0.25
Nodes (7): PartnerHit, afm, email, id, name, phone, trade

### Community 217 - "The database: where it stands"
Cohesion: 0.33
Nodes (5): Is it final? Not yet, Last versions, Now, Open question, The database: where it stands

### Community 218 - "ChSql"
Cohesion: 0.25
Nodes (8): ChSql, Apt, Dir, Due, Id, Locked, Paid, User

### Community 219 - "SheetState"
Cohesion: 0.40
Nodes (5): SheetState, find, money, winM, winQ

### Community 220 - "UserColDef"
Cohesion: 0.29
Nodes (6): UserColDef, name, pinned, residence, value, width_flag

### Community 221 - "StoryCat"
Cohesion: 0.50
Nodes (4): StoryCat, CAT_CONTRACTS, CAT_MANAGE, CAT_SERVICES

### Community 222 - "ContractInstallment"
Cohesion: 0.29
Nodes (7): ContractInstallment, balance, charges, date, due, future, paid

### Community 223 - "ListView::Draft"
Cohesion: 0.11
Nodes (15): ListView::Draft, askFrame, buf, choosing, editing, err, focus, focusFrame (+7 more)

### Community 224 - "MasterService"
Cohesion: 0.29
Nodes (6): MasterService, code, created_at, id, label, special_code

### Community 225 - "Note"
Cohesion: 0.29
Nodes (6): Note, content, created_at, id, remind_on, title

### Community 226 - "SqARow"
Cohesion: 0.18
Nodes (9): SqARow, a, b, current, moves, SqBRow, apts, b (+1 more)

### Community 227 - "seed_demo.cpp"
Cohesion: 0.15
Nodes (8): ColFilters, in, text, Day(), Equal(), main(), NextMonth(), Rnd()

### Community 230 - "CommonCandidate"
Cohesion: 0.29
Nodes (6): CommonCandidate, amount, buildings, label, total, uses

### Community 231 - "UsageState"
Cohesion: 0.33
Nodes (6): UsageState, from, money, pick, to, unit

### Community 234 - "BackRow"
Cohesion: 0.40
Nodes (5): BackRow, apt, name, now, paid

### Community 238 - "vector"
Cohesion: 0.04
Nodes (39): AuditCheck, entries, ok, problems, ContractItem, amount, cost, label (+31 more)

### Community 240 - "ScFunds"
Cohesion: 0.33
Nodes (5): ScFunds(), ScNum(), ScRange, from, to

### Community 241 - "CommonShortcut"
Cohesion: 0.18
Nodes (9): CommonShortcut, amount, buildings, id, label, sort, total, usedIn (+1 more)

### Community 243 - "BillSuggestion"
Cohesion: 0.29
Nodes (7): BillSuggestion, charge_id, contract, date, due, label, owed

### Community 244 - "RecordDeletionRow"
Cohesion: 0.20
Nodes (10): RecordDeletions, RecordDeletionRow, DeletedAt, Entity, Hidden, Id, Label, RecordId (+2 more)

### Community 245 - "StoreMonth"
Cohesion: 0.40
Nodes (5): StoreMonth, bought, month, spent, used

### Community 246 - "PackageBuyer"
Cohesion: 0.29
Nodes (7): PackageBuyer, count, due, name, paid, parts, user_id

### Community 247 - "CalItem"
Cohesion: 0.20
Nodes (10): CalItem, amount, bill, building, detail, kind, ref, title (+2 more)

### Community 248 - "BuildingRow"
Cohesion: 0.25
Nodes (8): Buildings, BuildingRow, Address, Afm, Area, CreatedAt, Id, PostalCode

### Community 249 - "OfferUseRow"
Cohesion: 0.25
Nodes (8): OfferUses, OfferUseRow, ChargeId, CreatedAt, Discount, Id, ListPrice, OfferId

### Community 250 - "NavItem"
Cohesion: 0.40
Nodes (5): NavItem, caption, icon, label, page

### Community 251 - "FundScores"
Cohesion: 0.25
Nodes (9): DrawScoreBuildings(), FundScores, back, level, months, owing, use, FundScoresOf() (+1 more)

### Community 252 - "AllocationRow"
Cohesion: 0.29
Nodes (7): Allocations, AllocationRow, Amount, ChargeId, CreatedAt, Id, PaymentId

### Community 253 - "BManager scan: what we have, what we lack (08.12.2026)"
Cohesion: 0.29
Nodes (6): 1. What we have (working and tested), 2. What we lack: small, inside today's requests, 3. What we lack: bigger, already planned, 4. Housekeeping, BManager scan: what we have, what we lack (08.12.2026), Suggested order

### Community 256 - "ToCents"
Cohesion: 0.07
Nodes (97): 10. Money handling (implemented), MoneySub(), ParseMoney(), ToCents(), BeginModalFit(), CurrentDateString(), Eur(), InputMoney() (+89 more)

### Community 257 - "ClientOwing"
Cohesion: 0.33
Nodes (6): ClientOwing, name, oldest, openCharges, owing, user_id

### Community 260 - "main"
Cohesion: 0.70
Nodes (4): check(), main(), parses(), rejects()

### Community 264 - "ContractOwing"
Cohesion: 0.25
Nodes (8): ContractOwing, late, monthly, name, owed, past, pastMonths, user_id

## Knowledge Gaps
- **2411 isolated node(s):** `Allocated`, `Amount`, `BatchId`, `CreatedAt`, `Direction` (+2406 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 3097 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **53 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `BManager backend (.NET 9, EF Core, SQLite)` connect `SqliteConn` to `main`, `Task`, `ToCents`?**
  _High betweenness centrality (0.266) - this node is a cross-community bridge._
- **Are the 22 inferred relationships involving `SqliteConn` (e.g. with `Parity test (backend must answer exactly like SqliteConn)` and `Porting the next area`) actually correct?**
  _`SqliteConn` has 22 INFERRED edges - model-reasoned connections that need verification._
- **What connects `Allocated`, `Amount`, `BatchId` to the rest of the system?**
  _2411 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `DataConn` be split into smaller, more focused modules?**
  _Cohesion score 0.009569377990430622 - nodes in this community are weakly interconnected._
- **Why does `DataConn` connect `DataConn` to `vector`, `MonthlyBill`, `Payment`, `MonthPerson`, `QualityRow`, `Contract`, `MonthFund`, `PaymentFilter`, `SqliteConn.cpp`, `Resident`, `PartnerJob`, `FundMove`, `ExportAllSheets`, `BuildingPartner`, `ResidentQualityRow`, `Scenario`, `StoreMove`, `ScenarioMoney`, `Sha256`, `ManageScore`, `RewindGroup`, `AppState`, `ReceiptQuery`, `PackagePayout`, `ClientChargeRow`, `CubeHit`, `JointServiceSummary`, `StoreItem`, `PartnerDoc`, `HttpConn`, `CubeKey`, `FundActionRow`, `SettlementLine`, `ProfitRow`, `SettleRow`, `EntityClientRow`, `HomeFigures`, `ManagedRow`, `ExpenseShortcut`, `PartnerStat`, `string`, `DeletionRow`, `ResidentOwing`, `MoneyQuery`, `ScoreRow`, `CashNow`, `AuditRow`, `DebtRow`, `FundTotals`, `IncomeSplit`, `PayGroup`, `BuildingPartnerLine`, `vector`, `ClientMix`, `AptMove`, `ShareTotals`, `PayOrder`, `XlsxWriter.h`, `MoneyTotals`, `JointShare`, `AptCharge`, `Settlement`, `CalendarEvent`, `PaymentPlan`, `SettleTotals`, `CommonUse`, `BackupInfo`, `PartnerHit`, `ContractInstallment`, `seed_demo.cpp`, `CommonCandidate`, `vector`, `CommonShortcut`, `BillSuggestion`, `StoreMonth`, `PackageBuyer`, `ClientOwing`, `ContractOwing`?**
  _High betweenness centrality (0.172) - this node is a cross-community bridge._
- **Should `MRow` be split into smaller, more focused modules?**
  _Cohesion score 0.09473684210526316 - nodes in this community are weakly interconnected._
- **Why does `Tx` connect `Task` to `ToCents`, `SqliteConn`, `ReceiptsService`, `PaymentDto`, `BManager.Api.Contracts`?**
  _High betweenness centrality (0.145) - this node is a cross-community bridge._