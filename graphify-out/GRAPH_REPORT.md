# Graph Report - PropertyManager  (2026-12-07)

## Corpus Check
- 145 files · ~362,736 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 10 file(s) not represented in the graph (top: (none) 3, .bat 3, .zip 2)

## Summary
- 4752 nodes · 11947 edges · 240 communities (198 shown, 42 thin omitted)
- Extraction: 76% EXTRACTED · 24% INFERRED · 0% AMBIGUOUS · INFERRED: 2884 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `1eab43e3`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- DataConn
- string
- PrefsLoad
- ToCents
- vector
- ListView.cpp
- SqliteConn
- ListView
- main
- UiTest.cpp
- XlsxWriter.h
- ToCents
- main
- Money.h
- MonthlyBill
- BManagerDb
- Payment
- Task
- impl_
- MonthPerson
- IActionResult
- SqliteConn.cpp
- QualityRow
- string
- Contract
- Tx.Run
- MonthFund
- PaymentFilter
- Dtos.cs
- main.cpp
- SqliteConn.cpp
- Resident
- PartnerJob
- FundMove
- User
- ImVec2
- CellText
- MediaViewer.cpp
- BuildingPartner
- ReceiptQuery
- ResidentQualityRow
- Receipt
- ResidentsService
- BManager — Architecture Review & Roadmap
- JointOp
- UserDto
- Scenario
- AppCore.cpp
- Partner
- Residency
- StoreMove
- Offer
- Sha256
- AuthService
- ListModel
- CubeKey
- AppState
- ManageScore
- MoneyPayment
- ErrorLog.h
- ClientChargeRow
- CubeHit
- JointServiceSummary
- ListView::Table
- StoreItem
- 1. Showing an edited payment (crucial)
- PartnerDoc
- Attachment
- Seed.cpp
- ImageView
- HttpConn
- DrawSearchScreen
- BuildingPartnerLine
- FundActionRow
- MoneyTotals
- Clients.cpp
- BManager — Roadmap / TODO
- PaymentPlan
- ProfitRow
- SettleRow
- Rf.h
- EntityClientRow
- HomeFigures
- ManagedRow
- MasterService
- DrawPager
- Buildings.cpp
- SqARow
- Κοινόχρηστα — joint charges
- History.cpp
- CubeCell
- ExpenseShortcut
- PartnerStat
- DrawPaymentDialog
- HttpConn.cpp
- ServiceItem
- DeletionRow
- ResidentOwing
- Service
- Face
- ReceiptsService
- seed_demo.cpp
- .call
- MoneyQuery
- BuildingAgg
- ProfileState
- BManager.Api.Contracts
- PRow
- Promotions, offers and contracts — design (not implemented yet)
- BillSuggestion
- CashNow
- AuditRow
- DebtRow
- FundTotals
- IncomeSplit
- PackageBuyer
- PayGroup
- StoreMonth
- GraphNode
- ScenarioMoney
- Page
- BManager — PropertyManager
- ClientOwing
- Note
- SqResults
- ContractInstallment
- Installments (Πληρωμή σε δόσεις)
- BillReason
- ClientMix
- ContractItem
- ContractOwing
- MethodTotal
- ShareTotals
- ServerLink.cpp
- NavIcon
- DrawCube
- PayOrder
- AuthService.cs
- UserRow
- ChargeRow
- JointChargeState
- ScenarioServices
- UI tests (PM_uitest)
- run.sh
- build_linux.sh
- XlsxWriter.h
- DrawJointChargeDialog
- Residency
- SqlBinds
- Story.cpp
- JointLine
- GridState
- UserColId
- ReceiptRow
- Settings.cpp
- JointShare
- MoneyDto
- PaymentSearchBody
- CurrentDateString
- Search.cpp
- Axes
- Settlement
- Nav.cpp
- Pager
- FundAction
- SqContext
- MoneyRow
- MRow
- gen_httpconn_stubs.py
- SettleTotals
- SqMRow
- DrawSubject
- SqlFunctionsInterceptor
- QcPages
- SqlFunctions.cs
- json
- ToJson
- SettleNumbers
- ModeState
- SqARow
- Subject
- ReceiptLineRow
- Blob
- How the database works
- Account
- CubeProf
- TableGeo
- ColGroup
- EntityState
- BManager.Api.csproj
- DontCrashMiddleware
- PaidRow
- JointService
- UserColDef
- OpenOwingRow
- BuildingFund
- EditState
- DueInfo
- LineSrc
- UsageState
- Action
- Allocation
- NavItem
- SheetState
- ListNumKind
- StoryCat
- Resolved
- Equal

## God Nodes (most connected - your core abstractions)
1. `SqliteConn` - 399 edges
2. `DataConn` - 365 edges
3. `ImVec2` - 153 edges
4. `FromCents()` - 142 edges
5. `ToCents()` - 139 edges
6. `Eur()` - 127 edges
7. `CellText()` - 119 edges
8. `HttpConn` - 115 edges
9. `main()` - 96 edges
10. `ColText()` - 87 edges

## Surprising Connections (you probably didn't know these)
- `Εκκαθάριση με συνεργάτη (partner settlement)` --references--> `ComputeSettle()`  [INFERRED]
  README.md → src/Settle.h
- `Parity test (backend must answer exactly like SqliteConn)` --references--> `SqliteConn`  [INFERRED]
  backend/README.md → src/SqliteConn.h
- `Porting the next area` --references--> `SqliteConn`  [INFERRED]
  backend/README.md → src/SqliteConn.h
- `Using it from the app` --references--> `SqliteConn`  [INFERRED]
  backend/README.md → src/SqliteConn.h
- `Files` --references--> `RunApp()`  [INFERRED]
  docs/UI_STRUCTURE.md → src/ui/App.cpp

## Import Cycles
- None detected.

## Communities (240 total, 42 thin omitted)

### Community 1 - "string"
Cohesion: 0.06
Nodes (24): SortSpec, AddMonthsClamped(), AptResidentsFrom(), BindText(), BuildPaymentPageWhere(), C(), CostOf(), SqliteConn::getAllNotes() (+16 more)

### Community 2 - "PrefsLoad"
Cohesion: 0.19
Nodes (18): PrefJoin(), PrefOrderApply(), PrefsLoad(), PrefSortParse(), PrefSortStr(), PrefSplit(), PrefsSaveIfChanged(), PrefsSerialize() (+10 more)

### Community 3 - "ToCents"
Cohesion: 0.15
Nodes (13): Style, Date, Header, Int, Money, Muted, Number, SumInt (+5 more)

### Community 4 - "vector"
Cohesion: 0.06
Nodes (16): FromCents(), RoundMoney(), CanonSvcSql(), ColText(), SqliteConn::contractOwings(), SqliteConn::issueDueReceipts(), SqliteConn::residentOwingsByMonth(), ReadBuildingPartner() (+8 more)

### Community 5 - "ListView.cpp"
Cohesion: 0.09
Nodes (35): CmpShown(), ColApply(), ColFilterPopup(), ColKey(), ColLine(), ColLoad(), ColRemember(), ColSaveIfChanged() (+27 more)

### Community 6 - "SqliteConn"
Cohesion: 0.03
Nodes (33): BManager backend (.NET 9, EF Core, SQLite), Parity test (backend must answer exactly like SqliteConn), Porting the next area, Run it, Security checklist (do not skip), Using it from the app, SqliteConn::getMasterServices(), SqliteConn::getMasterServiceSummaries() (+25 more)

### Community 7 - "ListView"
Cohesion: 0.05
Nodes (34): Easier to read (2026-11-30), The list module: `ListView`, The screens' code (src/ui) — how it is laid out, ListNumCol, col, kind, row, ListView (+26 more)

### Community 8 - "main"
Cohesion: 0.10
Nodes (7): 1. Bugs (confirmed), localtime_s(), ArchiveDeletion(), SqliteConn::writeAuditAnchor(), PayDate(), TableRowsJson(), TrimR()

### Community 9 - "UiTest.cpp"
Cohesion: 0.06
Nodes (53): OnFilesDropped(), Active(), AfterRender(), BeforeWindow(), Button(), Centre(), Chord(), Click() (+45 more)

### Community 10 - "XlsxWriter.h"
Cohesion: 0.15
Nodes (23): Cell, isNum, num, style, text, Col(), Crc(), Esc() (+15 more)

### Community 11 - "ToCents"
Cohesion: 0.07
Nodes (83): MoneySub(), ToCents(), Eur(), LinkCell(), MoneyCell(), Cmp3(), CmpText(), ListNum() (+75 more)

### Community 12 - "main"
Cohesion: 0.08
Nodes (22): BindApartment(), MapUserRow(), UserOrderBy(), userToJson(), main(), one(), raw(), main() (+14 more)

### Community 13 - "Money.h"
Cohesion: 0.10
Nodes (14): lastId(), main(), pay(), main(), main(), Q1(), Ago(), Cents() (+6 more)

### Community 15 - "MonthlyBill"
Cohesion: 0.06
Nodes (32): BillShare, amount, apartment, apartment_id, balance, charges, name, paid (+24 more)

### Community 16 - "BManagerDb"
Cohesion: 0.02
Nodes (106): BManagerDb, Allocations, Apartments, Buildings, FundMoves, JointOps, ManagedBuildings, MasterServiceComponents (+98 more)

### Community 17 - "Payment"
Cohesion: 0.06
Nodes (35): ReceiptLine, amount, charge, HttpConn::getAllPayments(), HttpConn::getFuturePayments(), PaymentFrom(), Payment, amount_due (+27 more)

### Community 18 - "Task"
Cohesion: 0.05
Nodes (31): PaymentDto, AmountDue, AmountPaid, ApartmentId, Balance, BatchId, ContractId, CreatedAt (+23 more)

### Community 19 - "impl_"
Cohesion: 0.07
Nodes (21): impl_, clock, dec, duration, eof, fit, fmt, frame (+13 more)

### Community 20 - "MonthPerson"
Cohesion: 0.07
Nodes (27): MonthCell, apartment_id, charged, op, paid, person, MonthOp, date (+19 more)

### Community 21 - "IActionResult"
Cohesion: 0.08
Nodes (10): DoneResult, ErrorResult, IdResult, LabelBody, AuthController, HealthController, BuildingsController, ResidentsController (+2 more)

### Community 22 - "SqliteConn.cpp"
Cohesion: 0.03
Nodes (47): AuditCanonical(), AuditGenesis(), Bind, d, s, text, BindAll(), BuildingToJson() (+39 more)

### Community 23 - "QualityRow"
Cohesion: 0.08
Nodes (24): QualityRow, chargesClient, chargesJoint, cost, daysClient, daysJoint, dueClient, dueJoint (+16 more)

### Community 24 - "string"
Cohesion: 0.09
Nodes (8): AuditCheck, entries, ok, problems, ColFilters, in, text, DataConn

### Community 25 - "Contract"
Cohesion: 0.08
Nodes (24): Contract, batch_id, cancelled, collected, cost, created_at, dates, end_date (+16 more)

### Community 26 - "Tx.Run"
Cohesion: 0.06
Nodes (22): BuildingDto, Address, Afm, Area, CreatedAt, Id, PostalCode, ServiceDto (+14 more)

### Community 27 - "MonthFund"
Cohesion: 0.09
Nodes (23): MonthFund, feeOwedEnd, feeOwedStart, feePriorPaidIn, fundEnd, fundStart, items, otherIn (+15 more)

### Community 28 - "PaymentFilter"
Cohesion: 0.09
Nodes (23): PaymentFilter, apartmentId, buildingText, clientText, direction, fromDate, joint, jointOpId (+15 more)

### Community 29 - "Dtos.cs"
Cohesion: 0.03
Nodes (53): ActAsBody, ActiveBody, AllocationDto, Amount, ChargeId, PaymentId, ApartmentDto, BuildingId (+45 more)

### Community 30 - "main.cpp"
Cohesion: 0.28
Nodes (17): AppFolder(), ConfigPath(), DatabaseFileExists(), DirNextToExe(), IsAbsolutePath(), IsEmptyDb(), IsFruitsDb(), IsSmallDb() (+9 more)

### Community 31 - "SqliteConn.cpp"
Cohesion: 0.13
Nodes (15): CubeCell, heat_money, heat_qty, money, qty, rank_money, rank_qty, service_id (+7 more)

### Community 32 - "Resident"
Cohesion: 0.09
Nodes (21): AptResidentRow, apartment, apartment_id, owed, r, Resident, apartment, apartment_id (+13 more)

### Community 33 - "PartnerJob"
Cohesion: 0.09
Nodes (20): ChargeEconomics, costs, incomeChargeId, incomeDue, incomePaid, PartnerJob, amount, balance (+12 more)

### Community 34 - "FundMove"
Cohesion: 0.10
Nodes (21): FundMove, amount, apartment, apartment_id, balance, building_id, charge_id, created_at (+13 more)

### Community 35 - "User"
Cohesion: 0.10
Nodes (20): User, address, afm, apartment, apartment_id, area, building_id, client_building_id (+12 more)

### Community 36 - "ImVec2"
Cohesion: 0.12
Nodes (37): BeginCard(), ChargeLabel(), EndCard(), PayBadge(), LedgerJump(), DrawServiceFilterPicker(), DrawUserFilterPicker(), PickBuilding() (+29 more)

### Community 37 - "CellText"
Cohesion: 0.09
Nodes (58): DrawMainWindow(), CellText(), DateGr(), DrawErrorBanner(), SetFrameDataVersion(), StatTile(), DrawMiniListN(), DrawNavBar() (+50 more)

### Community 38 - "MediaViewer.cpp"
Cohesion: 0.14
Nodes (6): Clock(), DrawZoomable(), OpenWithSystem(), RevealInFolder(), UploadRGBA(), DrawErrorLogWindow()

### Community 39 - "BuildingPartner"
Cohesion: 0.10
Nodes (20): BuildingPartner, active, address, afm, building, building_id, created_at, email (+12 more)

### Community 40 - "ReceiptQuery"
Cohesion: 0.10
Nodes (20): ReceiptCond, Field, Building, Client, Method, Package, Service, id (+12 more)

### Community 41 - "ResidentQualityRow"
Cohesion: 0.10
Nodes (19): ResidentQualityRow, active, apartment, building, building_id, delayDen, delayNum, due (+11 more)

### Community 42 - "Receipt"
Cohesion: 0.07
Nodes (23): Receipt, bank_ref, building_id, created_at, id, issue_date, kind, method (+15 more)

### Community 43 - "ResidentsService"
Cohesion: 0.05
Nodes (37): ResidentDto, Apartment, ApartmentId, Building, BuildingId, CreatedAt, Email, EndDate (+29 more)

### Community 44 - "BManager — Architecture Review & Roadmap"
Cohesion: 0.11
Nodes (18): 11. The client's business (expresshomeservice.gr, crawled 2026-10-11), 12. Receipts (implemented, migration v4), 13. Extensibility: oil (litres) and future service types without schema churn, 14. State after the v7/v8 migrations (2026-10-11), 15. State after migrations v9–v10, 1. What the client actually needs, 2. What exists today (good parts), 3. Problems found (verified on a freshly seeded DB) (+10 more)

### Community 45 - "JointOp"
Cohesion: 0.12
Nodes (17): JointOp, batch_id, building_address, building_id, created_at, excluded, id, included (+9 more)

### Community 46 - "UserDto"
Cohesion: 0.05
Nodes (33): AdvancedUserSearch, Criteria, IdQuery, TextResult, UserDto, Address, Afm, Apartment (+25 more)

### Community 47 - "Scenario"
Cohesion: 0.06
Nodes (11): Compare(), Dump(), FindUser(), J(), Log, lines, main(), Mask() (+3 more)

### Community 48 - "AppCore.cpp"
Cohesion: 0.09
Nodes (41): AllDigits(), CurrentTimestampFolder(), CurrentTimestampString(), DiffAdd(), DirectionBadge(), DirectionColor(), DrawAttachmentsPanel(), DrawAttachmentViewer() (+33 more)

### Community 49 - "Partner"
Cohesion: 0.11
Nodes (17): PartnerRow, jobs, last, owed, p, Partner, active, afm (+9 more)

### Community 50 - "Residency"
Cohesion: 0.17
Nodes (11): Apartment, building_id, id, label, Building, address, afm, area (+3 more)

### Community 51 - "StoreMove"
Cohesion: 0.12
Nodes (16): StoreMove, charge_id, client, date, id, item_id, kind, notes (+8 more)

### Community 52 - "Offer"
Cohesion: 0.11
Nodes (17): Offer, cancel_reason, created_at, given, id, kind, name, note (+9 more)

### Community 54 - "Sha256"
Cohesion: 0.14
Nodes (12): Sha256, buf_, h_, len_, used_, Sha256Hex(), FileSha256(), SqlAppActor() (+4 more)

### Community 55 - "AuthService"
Cohesion: 0.06
Nodes (22): JwtOptions, Audience, ExpiryMinutes, Issuer, Secret, AccountDto, LoginResult, Accounts (+14 more)

### Community 56 - "ListModel"
Cohesion: 0.09
Nodes (27): FoldGreek(), GridSort(), ListData, numbers, texts, totals, values, ListFilterKey() (+19 more)

### Community 57 - "CubeKey"
Cohesion: 0.13
Nodes (13): 2. Weird maths / data rules, 3. What slows the client down when logging his papers, 4. Splitting `ui/App.cpp` — design (done 2026-11-30: see `docs/UI_STRUCTURE.md` for the files as they are), 5. Suggested order of fixes, BManager scan — 25.11.2026, Cost / risk, Rules that keep it safe, Shape (+5 more)

### Community 58 - "AppState"
Cohesion: 0.07
Nodes (14): AppState, conn, dbPath, file, goneNames, jointServices, notes, reloadGen (+6 more)

### Community 59 - "ManageScore"
Cohesion: 0.12
Nodes (16): ManageScore, active, activeOwed, address, avgCollectDays, avgRefillDays, bills, building_id (+8 more)

### Community 60 - "MoneyPayment"
Cohesion: 0.10
Nodes (15): MoneyPayment, allocated, amount, batch_id, created_at, direction, id, method (+7 more)

### Community 61 - "ErrorLog.h"
Cohesion: 0.10
Nodes (19): CsvField(), Path(), ReadAll(), Row, message, source, time, SetFolder() (+11 more)

### Community 62 - "ClientChargeRow"
Cohesion: 0.13
Nodes (14): ClientChargeRow, balance, charge_id, client, contract, cost, costPaid, date (+6 more)

### Community 63 - "CubeHit"
Cohesion: 0.13
Nodes (15): CubeHit, client, date, due, id, kind, label, paid (+7 more)

### Community 64 - "JointServiceSummary"
Cohesion: 0.10
Nodes (19): JointServiceSummary, service, totalDue, totalNet, totalPaid, userNet, users, userTotalDue (+11 more)

### Community 65 - "ListView::Table"
Cohesion: 0.05
Nodes (37): ListMenuPopup(), ListView::Table, anyNum, askAll, askKeep, askSums, baseFont, colSum (+29 more)

### Community 66 - "StoreItem"
Cohesion: 0.12
Nodes (16): StoreItem, active, bought, code, id, last_move, min_stock, name (+8 more)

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

### Community 71 - "ImageView"
Cohesion: 0.18
Nodes (9): ImageView, fitPending_, h_, panX_, panY_, rot_, tex_, w_ (+1 more)

### Community 73 - "HttpConn"
Cohesion: 0.06
Nodes (14): HttpConn::portedCount(), HttpConn, fallback_, host_, https_, lastError_, port_, reason_ (+6 more)

### Community 74 - "DrawSearchScreen"
Cohesion: 0.08
Nodes (29): Files, CardWrapNext(), GoToPage(), PickerState, offset, q, GoToApartment(), OpenClientChargeWith() (+21 more)

### Community 75 - "BuildingPartnerLine"
Cohesion: 0.15
Nodes (13): BuildingPartnerLine, amount, bill_id, building, building_id, created_at, paid_date, partner (+5 more)

### Community 76 - "FundActionRow"
Cohesion: 0.15
Nodes (13): FundActionRow, balance, charged, collected, date, in, label, moveId (+5 more)

### Community 77 - "MoneyTotals"
Cohesion: 0.15
Nodes (13): GroupedTotals, key, t, MoneyTotals, collected, count, dueAll, futureIn (+5 more)

### Community 79 - "Clients.cpp"
Cohesion: 0.13
Nodes (29): DaysFromCivil(), KindLabel(), RowSelectable(), OpenClientCharge(), AptDisplay(), CardContractsSwitch(), CardWithContracts(), DrawAnalysis() (+21 more)

### Community 80 - "BManager — Roadmap / TODO"
Cohesion: 0.17
Nodes (11): BManager — Roadmap / TODO, Key idea: every money line knows *what kind of money* it is, Later — Server, client portal, Viva Wallet, Open questions (client / accountant), Step 1 — Show the money honestly (UI first, tiny schema change), Step 2 — Tax details (needed before any real document), Step 3 — VAT on charges, Step 4 — Payment → right document (+3 more)

### Community 81 - "PaymentPlan"
Cohesion: 0.17
Nodes (12): PaymentPlan, batch_id, created_at, every, id, installments, label, paid (+4 more)

### Community 82 - "ProfitRow"
Cohesion: 0.17
Nodes (12): ProfitRow, avgDays, charged, clients, collected, cost, costOwed, costPaid (+4 more)

### Community 84 - "SettleRow"
Cohesion: 0.06
Nodes (35): SettleCost, amount, id, reason, stage, SettleRow, balance, charge_date (+27 more)

### Community 85 - "Rf.h"
Cohesion: 0.61
Nodes (6): Clean(), IsValidRfCode(), MakeRfCode(), Mod97(), NormalizeRfCode(), main()

### Community 86 - "EntityClientRow"
Cohesion: 0.18
Nodes (10): EntityClientRow, balance, charges, cost, costPaid, due, name, paid (+2 more)

### Community 87 - "HomeFigures"
Cohesion: 0.18
Nodes (9): HomeFigures, charged, charges, collected, cost, costPaid, owed, scheduledIn (+1 more)

### Community 88 - "ManagedRow"
Cohesion: 0.18
Nodes (11): ManagedRow, address, afm, apartments, building_id, email, fund, owed (+3 more)

### Community 89 - "MasterService"
Cohesion: 0.40
Nodes (4): MasterService, created_at, id, label

### Community 90 - "DrawPager"
Cohesion: 0.12
Nodes (29): CostCell(), InputMoney(), QtyStr(), DrawPager(), ListDbSums(), MapSort(), RowClick(), DrawBuildingClientCharges() (+21 more)

### Community 91 - "Buildings.cpp"
Cohesion: 0.11
Nodes (31): SubstrCI(), DrawMiniList(), AddMoney4(), AptDateLabel(), AptNewResident, email, from, name (+23 more)

### Community 92 - "SqARow"
Cohesion: 0.20
Nodes (4): VideoView::Available(), VideoView::Close(), VideoView::IsOpen(), VideoView

### Community 93 - "Κοινόχρηστα — joint charges"
Cohesion: 0.20
Nodes (9): Attachments (photos, videos, PDFs): how they are stored, Error log, Kinds (split logic) — add new ones without changing the database, One charge, many views — nothing counted twice, Residents over time (no overlaps), The rule, What gets stored (migration v11), Where it is in the app (+1 more)

### Community 94 - "History.cpp"
Cohesion: 0.14
Nodes (33): Approach(), BuildAxes(), DateMinusDays(), DefaultFace(), DepthAx(), DrawHistoryScreen(), DrawSheetBar(), Ease() (+25 more)

### Community 95 - "CubeCell"
Cohesion: 0.15
Nodes (13): CubeKey, address, area, code, id, money, name, phone (+5 more)

### Community 96 - "ExpenseShortcut"
Cohesion: 0.20
Nodes (10): ExpenseShortcut, amount, building_id, id, label, last_used, partner, partner_id (+2 more)

### Community 97 - "PartnerStat"
Cohesion: 0.20
Nodes (10): PartnerStat, active, cost, jobs, lastJob, name, owedNow, paid (+2 more)

### Community 98 - "DrawPaymentDialog"
Cohesion: 0.06
Nodes (64): 10. Money handling (implemented), FormatMoney(), ParseMoney(), ComputeSettle(), BeginGuardedModal(), MoneyFieldHint(), TextBuf, data (+56 more)

### Community 100 - "ServiceItem"
Cohesion: 0.33
Nodes (6): ServiceItem, code, item_id, name, qty, unit_cost

### Community 101 - "DeletionRow"
Cohesion: 0.22
Nodes (9): DeletionRow, deleted_at, entity, hidden, id, label, record_id, restored_at (+1 more)

### Community 102 - "ResidentOwing"
Cohesion: 0.22
Nodes (9): ResidentOwing, apartment, building, building_id, name, owed, to, user_id (+1 more)

### Community 103 - "Service"
Cohesion: 0.22
Nodes (8): Service, code, cost_price, created_at, extra_notes, id, label, suggested_price

### Community 104 - "Face"
Cohesion: 0.08
Nodes (30): AxisLabel(), BucketRange(), CellBox(), DrawFaceGrid(), DrawFaceSheet(), DrawHL(), Face, allM (+22 more)

### Community 105 - "ReceiptsService"
Cohesion: 0.08
Nodes (18): ReceiptsService, ChargeState, Direction, Status, Error, IssuedNow, MethodRef, Method (+10 more)

### Community 106 - "seed_demo.cpp"
Cohesion: 0.36
Nodes (5): Day(), Equal(), main(), NextMonth(), Rnd()

### Community 107 - ".call"
Cohesion: 0.12
Nodes (9): HttpConn::getMasterServices(), HttpConn::getMasterServiceSummaries(), HttpConn::healthy(), HttpConn::setupNeeded(), ListFrom(), MasterServiceFrom(), ResidentFrom(), ServiceFrom() (+1 more)

### Community 108 - "MoneyQuery"
Cohesion: 0.25
Nodes (8): MoneyQuery, direction, fromDate, method, oursOnly, receipt, text, toDate

### Community 109 - "BuildingAgg"
Cohesion: 0.07
Nodes (26): AptAgg, apt, collected, former, formerUserIds, owedIn, owedOut, paidOut (+18 more)

### Community 110 - "ProfileState"
Cohesion: 0.08
Nodes (24): QualityView, blkJ, blkS, blkT, from, g, more, q (+16 more)

### Community 111 - "BManager.Api.Contracts"
Cohesion: 0.24
Nodes (6): Snapshots, BManager.Api.Data, BManager.Api.Services, BManager.Api.Data.Entities, BManager.Api.Controllers, BManager.Api.Contracts

### Community 112 - "PRow"
Cohesion: 0.09
Nodes (23): PRow, AmountDue, AmountPaid, ApartmentId, Balance, BatchId, ChargeDate, ContractId (+15 more)

### Community 113 - "Promotions, offers and contracts — design (not implemented yet)"
Cohesion: 0.29
Nodes (6): 1. Principles, 2. Tables, 3. How a charge gets its price, 4. UI, 5. Phasing, Promotions, offers and contracts — design (not implemented yet)

### Community 115 - "BillSuggestion"
Cohesion: 0.29
Nodes (7): BillSuggestion, charge_id, contract, date, due, label, owed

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

### Community 121 - "PackageBuyer"
Cohesion: 0.29
Nodes (7): PackageBuyer, count, due, name, paid, parts, user_id

### Community 122 - "PayGroup"
Cohesion: 0.29
Nodes (7): PayGroup, Apartment, ApartmentUser, Day, Service, User, UserService

### Community 123 - "StoreMonth"
Cohesion: 0.40
Nodes (5): StoreMonth, bought, month, spent, used

### Community 124 - "GraphNode"
Cohesion: 0.09
Nodes (19): GraphNode, cols, offset, pos, rows, table, total, vel (+11 more)

### Community 126 - "Page"
Cohesion: 0.09
Nodes (22): Page, PAGE_APARTMENTS, PAGE_BUILDINGS, PAGE_CASH, PAGE_CLIENTS, PAGE_CONTRACTS, PAGE_DASHBOARD, PAGE_HISTORY (+14 more)

### Community 127 - "BManager — PropertyManager"
Cohesion: 0.29
Nodes (6): BManager — PropertyManager, Build — Linux, Build — Windows (Visual Studio 2022 + vcpkg), Data, Docs, Εκκαθάριση με συνεργάτη (partner settlement)

### Community 128 - "ClientOwing"
Cohesion: 0.33
Nodes (6): ClientOwing, name, oldest, openCharges, owing, user_id

### Community 130 - "Note"
Cohesion: 0.33
Nodes (5): Note, content, created_at, id, title

### Community 131 - "SqResults"
Cohesion: 0.10
Nodes (20): SqResults, apartments, bpartners, buildings, contracts, mgmt, notes, offers (+12 more)

### Community 132 - "ContractInstallment"
Cohesion: 0.29
Nodes (7): ContractInstallment, balance, charges, date, due, future, paid

### Community 133 - "Installments (Πληρωμή σε δόσεις)"
Cohesion: 0.40
Nodes (4): Installments (Πληρωμή σε δόσεις), Paying the installments, The one receipt, What is stored (migration v12)

### Community 134 - "BillReason"
Cohesion: 0.40
Nodes (5): BillReason, amount, partner, partner_id, reason

### Community 135 - "ClientMix"
Cohesion: 0.40
Nodes (5): ClientMix, contracts, packages, services, user_id

### Community 136 - "ContractItem"
Cohesion: 0.40
Nodes (5): ContractItem, amount, cost, label, service_id

### Community 137 - "ContractOwing"
Cohesion: 0.40
Nodes (5): ContractOwing, late, name, owed, user_id

### Community 138 - "MethodTotal"
Cohesion: 0.40
Nodes (5): MethodTotal, count, method, receipted, total

### Community 139 - "ShareTotals"
Cohesion: 0.40
Nodes (5): ShareTotals, feeCharged, feePaid, fundCharged, fundPaid

### Community 140 - "ServerLink.cpp"
Cohesion: 0.15
Nodes (12): Connect(), DataConn, HttpConn, IsLocalHost(), Load(), Running(), Settings, dll (+4 more)

### Community 141 - "NavIcon"
Cohesion: 0.10
Nodes (20): NavIcon, IC_BOLT, IC_BOX, IC_BUILDING, IC_CHART, IC_COINS, IC_CONTRACT, IC_CUBE (+12 more)

### Community 142 - "DrawCube"
Cohesion: 0.19
Nodes (19): DrawAxes(), DrawCube(), DrawFlight(), DrawSliceFrames(), EaseOutCubic(), EaseOutQuint(), FaceQuad(), Hash() (+11 more)

### Community 143 - "PayOrder"
Cohesion: 0.50
Nodes (4): PayOrder, DateAsc, DateDesc, ResolutionDesc

### Community 144 - "AuthService.cs"
Cohesion: 0.12
Nodes (8): BackendOptions, DbPath, TimeZone, BootstrapOptions, AdminPassword, RequireRoleAttribute, Roles, BManager.Api.Configuration

### Community 145 - "UserRow"
Cohesion: 0.11
Nodes (19): Users, UserRow, Afm, ApartmentId, ClientBuildingId, Code, CreatedAt, Email (+11 more)

### Community 146 - "ChargeRow"
Cohesion: 0.11
Nodes (18): Charges, ChargeRow, AmountDue, AmountPaid, ApartmentId, Balance, BatchId, ChargeDate (+10 more)

### Community 148 - "JointChargeState"
Cohesion: 0.05
Nodes (40): JointDraft, rows, total, JointRow, amount, apartment_id, apt_label, included (+32 more)

### Community 154 - "XlsxWriter.h"
Cohesion: 0.22
Nodes (9): StoreLink, current, id, last, money, moves, name, qty (+1 more)

### Community 155 - "DrawJointChargeDialog"
Cohesion: 0.23
Nodes (16): SortKeyStr(), DrawJointChargeDialog(), DrawJointOpsTable(), DrawJointServiceDialog(), DrawJointServicesScreen(), GenericJointServiceId(), JointDefaultCost(), JointLines() (+8 more)

### Community 156 - "Residency"
Cohesion: 0.22
Nodes (6): Residency, apartment_id, from_date, id, to_date, user_id

### Community 157 - "SqlBinds"
Cohesion: 0.13
Nodes (8): BuildUserPageWhere(), SqliteConn::contractPayScores(), SqliteConn::settleOpenCounts(), MoneyWhere(), SqlBinds, b, where, UserColExpr()

### Community 158 - "Story.cpp"
Cohesion: 0.36
Nodes (13): ActionColor(), ActionWord(), DrawActionRecords(), DrawStoryScreen(), Field(), FieldName(), FlatJson(), IsManageTable() (+5 more)

### Community 159 - "JointLine"
Cohesion: 0.33
Nodes (6): JointLine, cost, costPaid, partner, service_id, total

### Community 160 - "GridState"
Cohesion: 0.43
Nodes (4): Zip, central, count, out

### Community 161 - "UserColId"
Cohesion: 0.12
Nodes (17): UserColId, UCOL_ADDR, UCOL_AFM, UCOL_APT, UCOL_AREA, UCOL_CODE, UCOL_COUNT, UCOL_CREATED (+9 more)

### Community 162 - "ReceiptRow"
Cohesion: 0.12
Nodes (16): Receipts, ReceiptRow, BankRef, BuildingId, CreatedAt, Id, IssueDate, Method (+8 more)

### Community 163 - "Settings.cpp"
Cohesion: 0.26
Nodes (12): SetConfigValues(), WriteConfigSettings(), AfterLogin(), BeginServerSwitch(), DrawDataConnectionSettings(), DrawServerLogin(), InitGraphNodes(), PollServerSwitch() (+4 more)

### Community 164 - "JointShare"
Cohesion: 0.12
Nodes (16): JointShare, amount, apartment_id, apartment_label, building_address, exclude_reason, id, included (+8 more)

### Community 165 - "MoneyDto"
Cohesion: 0.13
Nodes (15): MoneyDto, Allocated, Amount, BatchId, CreatedAt, Direction, Id, Method (+7 more)

### Community 166 - "PaymentSearchBody"
Cohesion: 0.13
Nodes (15): PaymentSearchBody, AmountDueQuery, AmountPaidQuery, Day, Direction, IdQuery, Month, Notes (+7 more)

### Community 167 - "CurrentDateString"
Cohesion: 0.28
Nodes (11): CurrentDateString(), DaysBetween(), RepDaysFromCivil(), DrawOfferClaim(), DrawOfferDialog(), DrawOffersListTab(), DrawOffersScreen(), OfferStateText() (+3 more)

### Community 168 - "Search.cpp"
Cohesion: 0.29
Nodes (12): TruncToWidth(), ResetSearchForm(), SqCell(), SqChipWidth(), SqCompute(), SqHit(), SqLinkCell(), SqNeedles() (+4 more)

### Community 169 - "Axes"
Cohesion: 0.18
Nodes (13): Axes, n, s, si, u, ui, BuildBlobs(), BuildFace() (+5 more)

### Community 171 - "Settlement"
Cohesion: 0.14
Nodes (14): Settlement, closed_at, created_at, cutoff_rule, gross, id, lines, notes (+6 more)

### Community 173 - "Nav.cpp"
Cohesion: 0.16
Nodes (10): RunApp(), SetMainWindow(), DrawNavIcon(), ExportTitle(), JumpToLedger(), LedgerJumpFrame(), PageLabel(), SetTextScale() (+2 more)

### Community 178 - "Pager"
Cohesion: 0.16
Nodes (6): Pager, autoFit, autoKey, offset, pageSize, total

### Community 180 - "FundAction"
Cohesion: 0.14
Nodes (14): FundAction, balance, charged, collected, date, in, isOut, kindLabel (+6 more)

### Community 181 - "SqContext"
Cohesion: 0.14
Nodes (11): SqContext, aptMoves, aptsOf, buildings, currentResidents, mgmt, pastResidents, pkgsOfService (+3 more)

### Community 182 - "MoneyRow"
Cohesion: 0.15
Nodes (13): Money, MoneyRow, Amount, BatchId, CreatedAt, Direction, Id, Method (+5 more)

### Community 183 - "MRow"
Cohesion: 0.15
Nodes (13): MRow, Allocated, Amount, BatchId, CreatedAt, Direction, Id, Method (+5 more)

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
Cohesion: 0.19
Nodes (12): DrawChargeEditor(), DrawEditSave(), DrawSubject(), EditLine, chargeId, date, due, out (+4 more)

### Community 189 - "QcPages"
Cohesion: 0.21
Nodes (6): QcPages, done, key, kPage, rows, started

### Community 190 - "SqlFunctions.cs"
Cohesion: 0.20
Nodes (3): AuditScope, Actor, Reason

### Community 191 - "json"
Cohesion: 0.20
Nodes (5): ApartmentFrom(), BuildingFrom(), HttpConn::getBuildings(), MoneyFrom(), ResidencyFrom()

### Community 192 - "ToJson"
Cohesion: 0.27
Nodes (3): IdOf(), ToJson(), UserFrom()

### Community 193 - "SettleNumbers"
Cohesion: 0.18
Nodes (11): SettleNumbers, base, gross, net, ourProfit, partnerShare, partnerVat, payable (+3 more)

### Community 194 - "ModeState"
Cohesion: 0.18
Nodes (11): ModeState, focusAx, focusId, hadBefore, inverse, selInit, svcBeforeInverse, svcKey (+3 more)

### Community 195 - "SqARow"
Cohesion: 0.18
Nodes (9): SqARow, a, b, current, moves, SqBRow, apts, b (+1 more)

### Community 196 - "Subject"
Cohesion: 0.18
Nodes (11): Subject, acts, cat, first, firstId, id, key, kind (+3 more)

### Community 197 - "ReceiptLineRow"
Cohesion: 0.22
Nodes (9): ReceiptLines, ReceiptLineRow, Amount, ChargeDate, ChargeId, Id, Label, ReceiptId (+1 more)

### Community 198 - "Blob"
Cohesion: 0.22
Nodes (9): Blob, base, colM, colQ, half, hi, lo, rM (+1 more)

### Community 199 - "How the database works"
Cohesion: 0.25
Nodes (7): 1. The idea in one picture, 2. Money, 3. Contracts and the catalogue, 4. Building management, 5. The history (audit log), How the database works, Where it lives in the code

### Community 200 - "Account"
Cohesion: 0.25
Nodes (8): HttpConn::accounts(), Account, active, created_at, id, last_login_at, role, username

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

### Community 207 - "PaidRow"
Cohesion: 0.29
Nodes (7): PaidRow, Alloc, AllocId, Money, NAlloc, PayId, RStatus

### Community 208 - "JointService"
Cohesion: 0.29
Nodes (5): JointService, active, id, kind, service

### Community 209 - "UserColDef"
Cohesion: 0.29
Nodes (6): UserColDef, name, pinned, residence, value, width_flag

### Community 210 - "OpenOwingRow"
Cohesion: 0.29
Nodes (7): OpenOwingRow, balance, charge_id, client, date, due, label

### Community 211 - "BuildingFund"
Cohesion: 0.29
Nodes (7): BuildingFund, charged, collected, cost, costPaid, open, ops

### Community 212 - "EditState"
Cohesion: 0.29
Nodes (6): EditState, key, msg, msgErr, reason, v

### Community 213 - "DueInfo"
Cohesion: 0.33
Nodes (6): DueInfo, Batch, Joint, Paid, Plan, Receipted

### Community 214 - "LineSrc"
Cohesion: 0.33
Nodes (6): LineSrc, Cents, ChargeDate, Id, Label, ServiceId

### Community 215 - "UsageState"
Cohesion: 0.33
Nodes (6): UsageState, from, money, pick, to, unit

### Community 216 - "Action"
Cohesion: 0.33
Nodes (6): Action, actor, at, firstId, rows, summary

### Community 217 - "Allocation"
Cohesion: 0.40
Nodes (4): Allocation, amount, charge_id, payment_id

### Community 218 - "NavItem"
Cohesion: 0.40
Nodes (5): NavItem, caption, icon, label, page

### Community 219 - "SheetState"
Cohesion: 0.40
Nodes (5): SheetState, find, money, winM, winQ

### Community 220 - "ListNumKind"
Cohesion: 0.50
Nodes (4): ListNumKind, LN_INT, LN_MONEY, LN_QTY

### Community 221 - "StoryCat"
Cohesion: 0.50
Nodes (4): StoryCat, CAT_CONTRACTS, CAT_MANAGE, CAT_SERVICES

### Community 222 - "Resolved"
Cohesion: 0.67
Nodes (3): Resolved, id, kind

## Knowledge Gaps
- **1888 isolated node(s):** `net9.0`, `Microsoft.EntityFrameworkCore.Sqlite (9.0.8)`, `Microsoft.Extensions.Identity.Core (9.0.8)`, `Microsoft.IdentityModel.JsonWebTokens (8.14.0)`, `Swashbuckle.AspNetCore (9.0.4)` (+1883 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 2484 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **42 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `BManager backend (.NET 9, EF Core, SQLite)` connect `SqliteConn` to `main`, `Tx.Run`?**
  _High betweenness centrality (0.291) - this node is a cross-community bridge._
- **Are the 17 inferred relationships involving `SqliteConn` (e.g. with `Parity test (backend must answer exactly like SqliteConn)` and `Porting the next area`) actually correct?**
  _`SqliteConn` has 17 INFERRED edges - model-reasoned connections that need verification._
- **What connects `net9.0`, `Microsoft.EntityFrameworkCore.Sqlite (9.0.8)`, `Microsoft.Extensions.Identity.Core (9.0.8)` to the rest of the system?**
  _1888 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `DataConn` be split into smaller, more focused modules?**
  _Cohesion score 0.009345794392523364 - nodes in this community are weakly interconnected._
- **Why does `Tx` connect `Tx.Run` to `SqliteConn`, `ReceiptsService`, `ResidentsService`, `UserDto`, `BManager.Api.Contracts`, `BManagerDb`, `Task`?**
  _High betweenness centrality (0.291) - this node is a cross-community bridge._
- **Should `string` be split into smaller, more focused modules?**
  _Cohesion score 0.058613659531090725 - nodes in this community are weakly interconnected._
- **Why does `DataConn` connect `DataConn` to `ClientOwing`, `string`, `ContractInstallment`, `BillReason`, `ClientMix`, `ContractItem`, `ContractOwing`, `MethodTotal`, `ShareTotals`, `MonthlyBill`, `PayOrder`, `Payment`, `MonthPerson`, `ScenarioServices`, `QualityRow`, `string`, `Contract`, `XlsxWriter.h`, `MonthFund`, `PaymentFilter`, `SqliteConn.cpp`, `Resident`, `PartnerJob`, `FundMove`, `BuildingPartner`, `ReceiptQuery`, `ResidentQualityRow`, `Settlement`, `Scenario`, `Partner`, `StoreMove`, `Sha256`, `SettleTotals`, `AppState`, `ManageScore`, `ClientChargeRow`, `CubeHit`, `JointServiceSummary`, `StoreItem`, `PartnerDoc`, `HttpConn`, `BuildingPartnerLine`, `FundActionRow`, `MoneyTotals`, `PaymentPlan`, `ProfitRow`, `SettleRow`, `EntityClientRow`, `HomeFigures`, `ManagedRow`, `CubeCell`, `ExpenseShortcut`, `PartnerStat`, `ServiceItem`, `DeletionRow`, `ResidentOwing`, `MoneyQuery`, `BillSuggestion`, `CashNow`, `AuditRow`, `DebtRow`, `FundTotals`, `IncomeSplit`, `PackageBuyer`, `PayGroup`, `StoreMonth`, `ScenarioMoney`?**
  _High betweenness centrality (0.202) - this node is a cross-community bridge._