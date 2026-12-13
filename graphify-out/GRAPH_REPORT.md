# Graph Report - BManager  (2026-12-13)

## Corpus Check
- 154 files · ~417,555 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 10 file(s) not represented in the graph (top: (none) 3, .bat 3, .zip 2)

## Summary
- 5402 nodes · 13847 edges · 271 communities (220 shown, 51 thin omitted)
- Extraction: 76% EXTRACTED · 24% INFERRED · 0% AMBIGUOUS · INFERRED: 3380 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `c5cca0e3`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- DataConn
- FromCents
- App.cpp
- MonthlyService
- main
- find
- SqliteConn
- CellText
- .executeQuery
- UiTest.cpp
- XlsxWriter.h
- Management.cpp
- main
- Money.h
- MonthlyBill
- BManagerDb
- Payment
- JointChargeState
- impl_
- MonthPerson
- DrawHistoryScreen
- SqliteConn.cpp
- QualityRow
- string
- Contract
- Pager
- MonthFund
- PaymentFilter
- Dtos.cs
- main.cpp
- CubeCell
- Resident
- PartnerJob
- FundMove
- User
- ImVec2
- ShowDate
- ListSheet.cpp
- BuildingPartner
- ReceiptQuery
- ResidentQualityRow
- Receipt
- Page
- BManager — Architecture Review & Roadmap
- JointShare
- UserDto
- NavIcon
- SqResults
- Partner
- Residency
- StoreMove
- Offer
- Sha256
- UserColId
- ListView.h
- Cached
- AppState
- ManageScore
- MoneyPayment
- ErrorLog.h
- ClientChargeRow
- CubeHit
- JointServiceSummary
- AptAgg
- StoreItem
- 1. Showing an edited payment (crucial)
- PartnerDoc
- Attachment
- Seed.cpp
- vector
- FundAction
- Partners.cpp
- BuildingPartnerLine
- FundActionRow
- MoneyTotals
- Clients.cpp
- BManager — Roadmap / TODO
- PaymentPlan
- ProfitRow
- SqMRow
- cstdlib
- EntityClientRow
- HomeFigures
- ManagedRow
- PackageRow
- ToCents
- BuildingAgg
- Eval
- Κοινόχρηστα — joint charges
- PendingConfirm
- CubeKey
- ExpenseShortcut
- PartnerStat
- RunApp
- QcPages
- ServiceItem
- DeletionRow
- ResidentOwing
- Service
- Blob
- QualityView
- seed_demo.cpp
- .call
- MoneyQuery
- AptAgg
- EntityState
- BManager.Api.Data
- TableGeo
- Promotions, offers and contracts — design (not implemented yet)
- BillSuggestion
- CashNow
- ColFilters
- DebtRow
- FundTotals
- IncomeSplit
- PackageBuyer
- PayGroup
- StoreMonth
- ColGroup
- OpenOwingRow
- ReceiptForm
- SheetState
- ClientOwing
- main
- UsageState
- ReceiptDto
- Installments (Πληρωμή σε δόσεις)
- BManagerDb.OnModelCreating
- ClientMix
- AccountRow
- Item
- MethodTotal
- ShareTotals
- HoveredRowLinks
- StaySeg
- main
- PayOrder
- BillWin
- NavItem
- SheetState
- JointRow
- ListMeasure
- UI tests (PM_uitest)
- run.sh
- build_linux.sh
- StoreLink
- UiInputTextWithHint
- Residency
- PkgDraft
- Sheet
- ResidentRow
- ShareSql
- BuildBlobs
- ListTableInfo
- OfferDiscount
- JointShare
- List
- ReceiptLine
- Ui.h
- Plan
- Axes
- TextBuf
- DataConn
- string
- vector
- SqContext
- MoneyRow
- MRow
- gen_httpconn_stubs.py
- SettleTotals
- SqMRow
- DrawSubject
- SqlFunctionsInterceptor
- QcPages
- ListModel
- Books.cs
- BillSql
- BManager — PropertyManager
- ModeState
- SqARow
- Subject
- ReceiptLineRow
- Blob
- How the database works
- ManagedRowDto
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
- ManagedSql
- BuildingAgg
- SheetState
- ListNumKind
- StoryCat
- Resolved
- AddRowState
- BManager.Api.Contracts
- CommonShortcut
- CommonUse
- main
- RecordDeletionRow
- BuildingDto
- QualityView
- string
- BuildingRow
- OfferUseRow
- ServiceRow
- BuildBlobs
- AllocationRow
- BManager scan: what we have, what we lack (08.12.2026)
- CommonCandidate
- SheetFnInfo
- BackRow
- ReasonSql
- PartnerRow
- Resident
- Money4
- main
- RequireRoleAttribute
- ServerLink.h
- Rf

## God Nodes (most connected - your core abstractions)
1. `SqliteConn` - 419 edges
2. `DataConn` - 383 edges
3. `ImVec2` - 165 edges
4. `FromCents()` - 157 edges
5. `ToCents()` - 150 edges
6. `Eur()` - 134 edges
7. `HttpConn` - 126 edges
8. `CellText()` - 124 edges
9. `main()` - 101 edges
10. `ColText()` - 93 edges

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

## Communities (271 total, 51 thin omitted)

### Community 1 - "FromCents"
Cohesion: 0.07
Nodes (21): SortSpec, FromCents(), BindText(), C(), ColText(), SqliteConn::contractOwings(), SqliteConn::getAllNotes(), SqliteConn::getCommonCandidates() (+13 more)

### Community 2 - "App.cpp"
Cohesion: 0.21
Nodes (17): PrefJoin(), PrefOrderApply(), PrefsLoad(), PrefSortParse(), PrefSortStr(), PrefSplit(), PrefsSaveIfChanged(), PrefsSerialize() (+9 more)

### Community 3 - "MonthlyService"
Cohesion: 0.05
Nodes (37): BillReasonDto, Amount, IsFee, Partner, PartnerId, Reason, JointShareDto, Amount (+29 more)

### Community 4 - "main"
Cohesion: 0.18
Nodes (3): ReadStoreItem(), StoreLowSql(), main()

### Community 5 - "find"
Cohesion: 0.07
Nodes (52): SheetColsOf(), AddHowOf(), AddIsNumber(), AddRowOf(), ColApply(), ColFilterPopup(), ColKey(), ColLine() (+44 more)

### Community 6 - "SqliteConn"
Cohesion: 0.03
Nodes (37): BManager backend (.NET 9, EF Core, SQLite), Parity test (backend must answer exactly like SqliteConn), Porting the next area, Run it, Security checklist (do not skip), Using it from the app, SqliteConn::ensureFeeService(), MoneyWhere() (+29 more)

### Community 7 - "CellText"
Cohesion: 0.03
Nodes (56): Easier to read (2026-11-30), The list module: `ListView`, The screens' code (src/ui) — how it is laid out, ColFilters, in, text, ListData, numbers (+48 more)

### Community 8 - ".executeQuery"
Cohesion: 0.09
Nodes (12): 10. Money handling (implemented), 1. Bugs (confirmed), FormatMoney(), RoundMoney(), PayDate(), TrimR(), main(), AddCharge() (+4 more)

### Community 9 - "UiTest.cpp"
Cohesion: 0.06
Nodes (39): FormIgnoreNextEnter(), OnFilesDropped(), SetMainWindow(), Active(), AfterRender(), BeforeWindow(), Button(), Chord() (+31 more)

### Community 10 - "XlsxWriter.h"
Cohesion: 0.08
Nodes (40): Cell, isNum, num, style, text, Col(), Crc(), Esc() (+32 more)

### Community 11 - "Management.cpp"
Cohesion: 0.11
Nodes (29): MoneyCell(), BuildingClientId(), AptOwing, owed, BillData(), BuildingFunds(), ChargeDistribution(), CompletionBar() (+21 more)

### Community 12 - "main"
Cohesion: 0.08
Nodes (13): localtime_s(), BindApartment(), BuildingToJson(), BuildUserPageWhere(), SqliteConn::getBuildings(), SqliteConn::writeAuditAnchor(), MapUserRow(), UserColExpr() (+5 more)

### Community 13 - "Money.h"
Cohesion: 0.10
Nodes (15): OfferDiscount(), lastId(), main(), pay(), main(), main(), Q1(), Ago() (+7 more)

### Community 15 - "MonthlyBill"
Cohesion: 0.05
Nodes (40): BillShare, amount, apartment, apartment_id, balance, charges, name, paid (+32 more)

### Community 16 - "BManagerDb"
Cohesion: 0.10
Nodes (20): BManagerDb, ManagedBuildings, PartnerCosts, PaymentBatches, Residencies, PartnerCostRow, ChargeId, PartnerId (+12 more)

### Community 17 - "Payment"
Cohesion: 0.06
Nodes (36): ReceiptLine, amount, charge, HttpConn::getAllPayments(), HttpConn::getFuturePayments(), PaymentFrom(), Payment, amount_due (+28 more)

### Community 18 - "JointChargeState"
Cohesion: 0.07
Nodes (30): PaymentDto, AmountDue, AmountPaid, ApartmentId, Balance, BatchId, ContractId, CreatedAt (+22 more)

### Community 19 - "impl_"
Cohesion: 0.04
Nodes (37): Clock(), VideoView::Available(), VideoView::Close(), VideoView::IsOpen(), DrawZoomable(), ImageView, fitPending_, h_ (+29 more)

### Community 20 - "MonthPerson"
Cohesion: 0.07
Nodes (27): MonthCell, apartment_id, charged, op, paid, person, MonthOp, date (+19 more)

### Community 21 - "DrawHistoryScreen"
Cohesion: 0.08
Nodes (11): DoneResult, EditBillResult, ErrorResult, IdResult, LabelBody, AuthController, HealthController, BuildingsController (+3 more)

### Community 22 - "SqliteConn.cpp"
Cohesion: 0.03
Nodes (56): AddMonthsClamped(), AptResidentsFrom(), ArchiveDeletion(), AuditCanonical(), AuditGenesis(), Bind, d, s (+48 more)

### Community 23 - "QualityRow"
Cohesion: 0.08
Nodes (24): QualityRow, chargesClient, chargesJoint, cost, daysClient, daysJoint, dueClient, dueJoint (+16 more)

### Community 24 - "string"
Cohesion: 0.05
Nodes (33): AuditCheck, entries, ok, problems, ContractInstallment, balance, charges, date (+25 more)

### Community 25 - "Contract"
Cohesion: 0.08
Nodes (24): Contract, batch_id, cancelled, collected, cost, created_at, dates, end_date (+16 more)

### Community 26 - "Pager"
Cohesion: 0.06
Nodes (17): ServiceDto, Code, CostPrice, CreatedAt, ExtraNotes, Id, Label, SuggestedPrice (+9 more)

### Community 27 - "MonthFund"
Cohesion: 0.09
Nodes (23): MonthFund, feeOwedEnd, feeOwedStart, feePriorPaidIn, fundEnd, fundStart, items, otherIn (+15 more)

### Community 28 - "PaymentFilter"
Cohesion: 0.09
Nodes (23): PaymentFilter, apartmentId, buildingText, clientText, direction, fromDate, joint, jointOpId (+15 more)

### Community 29 - "Dtos.cs"
Cohesion: 0.04
Nodes (34): ActAsBody, ActiveBody, EndStayBody, LoginBody, ManagedPageBody, Limit, Offset, Sort (+26 more)

### Community 30 - "main.cpp"
Cohesion: 0.28
Nodes (17): AppFolder(), ConfigPath(), DatabaseFileExists(), DirNextToExe(), IsAbsolutePath(), IsEmptyDb(), IsFruitsDb(), IsSmallDb() (+9 more)

### Community 31 - "CubeCell"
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
Cohesion: 0.13
Nodes (31): BeginCard(), EndCard(), DrawServiceFilterPicker(), DrawUserFilterPicker(), PickBuilding(), PickClient(), PickerPopup(), PickPackage() (+23 more)

### Community 37 - "ShowDate"
Cohesion: 0.14
Nodes (30): ShowDate(), ExtraFromJson(), DrawActiveExpenses(), BillWin, building, id, ym, BpSetExtra() (+22 more)

### Community 38 - "ListSheet.cpp"
Cohesion: 0.09
Nodes (54): ChangeCase(), Chars(), CivilFrom(), DateText(), Fail, why, IndexOf(), Join() (+46 more)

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
Nodes (24): Receipt, bank_ref, building_id, created_at, id, issue_date, kind, method (+16 more)

### Community 43 - "Page"
Cohesion: 0.07
Nodes (24): ResidencyDto, ApartmentId, FromDate, Id, ToDate, UserId, ResidentDto, Apartment (+16 more)

### Community 44 - "BManager — Architecture Review & Roadmap"
Cohesion: 0.11
Nodes (18): 11. The client's business (expresshomeservice.gr, crawled 2026-10-11), 12. Receipts (implemented, migration v4), 13. Extensibility: oil (litres) and future service types without schema churn, 14. State after the v7/v8 migrations (2026-10-11), 15. State after migrations v9–v10, 1. What the client actually needs, 2. What exists today (good parts), 3. Problems found (verified on a freshly seeded DB) (+10 more)

### Community 45 - "JointShare"
Cohesion: 0.11
Nodes (18): JointOp, batch_id, building_address, building_id, created_at, excluded, id, included (+10 more)

### Community 46 - "UserDto"
Cohesion: 0.09
Nodes (23): AdvancedUserSearch, Criteria, IdQuery, UserDto, Address, Afm, Apartment, ApartmentId (+15 more)

### Community 47 - "NavIcon"
Cohesion: 0.05
Nodes (12): Compare(), Dump(), FindUser(), J(), Log, lines, main(), Mask() (+4 more)

### Community 48 - "SqResults"
Cohesion: 0.07
Nodes (43): AllDigits(), CurrentTimestampFolder(), CurrentTimestampString(), DaysBetween(), DirectionBadge(), DirectionColor(), DrawAttachmentsPanel(), DrawAttachmentViewer() (+35 more)

### Community 49 - "Partner"
Cohesion: 0.15
Nodes (12): Partner, active, afm, created_at, email, extra_json, iban, id (+4 more)

### Community 50 - "Residency"
Cohesion: 0.17
Nodes (11): Apartment, building_id, id, label, Building, address, afm, area (+3 more)

### Community 51 - "StoreMove"
Cohesion: 0.12
Nodes (16): StoreMove, charge_id, client, date, id, item_id, kind, notes (+8 more)

### Community 52 - "Offer"
Cohesion: 0.12
Nodes (16): Offer, cancel_reason, created_at, given, id, kind, name, note (+8 more)

### Community 54 - "Sha256"
Cohesion: 0.14
Nodes (12): Sha256, buf_, h_, len_, used_, Sha256Hex(), SqlAppActor(), SqlAppReason() (+4 more)

### Community 55 - "UserColId"
Cohesion: 0.08
Nodes (12): JwtOptions, Audience, ExpiryMinutes, Issuer, Secret, LoginResult, Clock, Now (+4 more)

### Community 56 - "ListView.h"
Cohesion: 0.12
Nodes (36): Cmp3(), CmpShown(), CmpText(), DrawMiniList(), GridSort(), count, ListNoNums, ListNum() (+28 more)

### Community 57 - "Cached"
Cohesion: 0.13
Nodes (13): 2. Weird maths / data rules, 3. What slows the client down when logging his papers, 4. Splitting `ui/App.cpp` — design (done 2026-11-30: see `docs/UI_STRUCTURE.md` for the files as they are), 5. Suggested order of fixes, BManager scan — 25.11.2026, Cost / risk, Rules that keep it safe, Shape (+5 more)

### Community 58 - "AppState"
Cohesion: 0.07
Nodes (14): AppState, conn, dbPath, file, goneNames, jointServices, notes, reloadGen (+6 more)

### Community 59 - "ManageScore"
Cohesion: 0.12
Nodes (16): ManageScore, active, activeOwed, address, avgCollectDays, avgRefillDays, bills, building_id (+8 more)

### Community 60 - "MoneyPayment"
Cohesion: 0.08
Nodes (19): Allocation, amount, charge_id, payment_id, MoneyPayment, allocated, amount, batch_id (+11 more)

### Community 61 - "ErrorLog.h"
Cohesion: 0.24
Nodes (9): CsvField(), Path(), ReadAll(), Row, message, source, time, SetFolder() (+1 more)

### Community 62 - "ClientChargeRow"
Cohesion: 0.12
Nodes (16): ClientChargeRow, balance, charge_id, client, contract, cost, costPaid, date (+8 more)

### Community 63 - "CubeHit"
Cohesion: 0.13
Nodes (15): CubeHit, client, date, due, id, kind, label, paid (+7 more)

### Community 64 - "JointServiceSummary"
Cohesion: 0.10
Nodes (19): JointServiceSummary, service, totalDue, totalNet, totalPaid, userNet, users, userTotalDue (+11 more)

### Community 65 - "AptAgg"
Cohesion: 0.04
Nodes (47): ListView::Table, anyNum, askAll, askKeep, askSums, baseFont, bigClick, colSum (+39 more)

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

### Community 71 - "vector"
Cohesion: 0.07
Nodes (13): SqliteConn::getAllPayments(), SqliteConn::getFuturePayments(), SqliteConn::getJointServices(), SqliteConn::getManagedBuildings(), SqliteConn::getMasterServices(), SqliteConn::getMasterServiceSummaries(), SqliteConn::getOffers(), QueryMoney() (+5 more)

### Community 73 - "FundAction"
Cohesion: 0.05
Nodes (22): HttpConn::accounts(), HttpConn::portedCount(), HttpConn, Account, active, created_at, id, last_login_at (+14 more)

### Community 74 - "Partners.cpp"
Cohesion: 0.08
Nodes (27): Files, CardWrapNext(), GoToPage(), GoToApartment(), DrawNotesDrawer(), DrawOwedWindow(), OpenManagedBuilding(), OpenManagedBuildingTab() (+19 more)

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
Cohesion: 0.20
Nodes (12): AptDisplay(), CardContractsSwitch(), CardWithContracts(), ExtraRowsJson(), ExtraToJson(), LoadExtraRows(), OpenAddUser(), OpenAddUserKind() (+4 more)

### Community 80 - "BManager — Roadmap / TODO"
Cohesion: 0.15
Nodes (12): BManager — Roadmap / TODO, Key idea: every money line knows *what kind of money* it is, Later — Server, client portal, Viva Wallet, Open questions (client / accountant), Step 1 — Show the money honestly (UI first, tiny schema change), Step 2 — Tax details (needed before any real document), Step 3 — VAT on charges, Step 4 — Payment → right document (+4 more)

### Community 81 - "PaymentPlan"
Cohesion: 0.17
Nodes (12): PaymentPlan, batch_id, created_at, every, id, installments, label, paid (+4 more)

### Community 82 - "ProfitRow"
Cohesion: 0.17
Nodes (12): ProfitRow, avgDays, charged, clients, collected, cost, costOwed, costPaid (+4 more)

### Community 84 - "SqMRow"
Cohesion: 0.06
Nodes (35): SettleCost, amount, id, reason, stage, SettleRow, balance, charge_date (+27 more)

### Community 85 - "cstdlib"
Cohesion: 0.42
Nodes (6): Clean(), IsValidRfCode(), MakeRfCode(), Mod97(), NormalizeRfCode(), main()

### Community 86 - "EntityClientRow"
Cohesion: 0.18
Nodes (10): EntityClientRow, balance, charges, cost, costPaid, due, name, paid (+2 more)

### Community 87 - "HomeFigures"
Cohesion: 0.18
Nodes (9): HomeFigures, charged, charges, collected, cost, costPaid, owed, scheduledIn (+1 more)

### Community 88 - "ManagedRow"
Cohesion: 0.15
Nodes (13): ManagedRow, address, afm, apartments, building_id, email, fee, fund (+5 more)

### Community 89 - "PackageRow"
Cohesion: 0.29
Nodes (6): MasterService, code, created_at, id, label, special_code

### Community 90 - "ToCents"
Cohesion: 0.09
Nodes (90): MoneySub(), ToCents(), CellText(), CostCell(), DateGr(), DaysFromCivil(), Eur(), LinkCell() (+82 more)

### Community 91 - "BuildingAgg"
Cohesion: 0.11
Nodes (30): SubstrCI(), AddMoney4(), AptDateLabel(), AptNewResident, email, from, name, phone (+22 more)

### Community 92 - "Eval"
Cohesion: 0.12
Nodes (18): DaysFrom(), Eval, calc_, check_, p_, row_, self_, src_ (+10 more)

### Community 93 - "Κοινόχρηστα — joint charges"
Cohesion: 0.20
Nodes (9): Attachments (photos, videos, PDFs): how they are stored, Error log, Kinds (split logic) — add new ones without changing the database, One charge, many views — nothing counted twice, Residents over time (no overlaps), The rule, What gets stored (migration v11), Where it is in the app (+1 more)

### Community 94 - "PendingConfirm"
Cohesion: 0.16
Nodes (30): Approach(), DepthAx(), DrawHistoryScreen(), DrawSheetBar(), Ease(), EaseTo(), FromQ(), GoToFocusAcrossTime() (+22 more)

### Community 95 - "CubeKey"
Cohesion: 0.11
Nodes (19): CubeKey, address, area, code, id, money, name, phone (+11 more)

### Community 96 - "ExpenseShortcut"
Cohesion: 0.17
Nodes (12): ExpenseShortcut, amount, building_id, common, common_id, id, label, last_used (+4 more)

### Community 97 - "PartnerStat"
Cohesion: 0.20
Nodes (10): PartnerStat, active, cost, jobs, lastJob, name, owedNow, paid (+2 more)

### Community 98 - "RunApp"
Cohesion: 0.07
Nodes (67): ParseMoney(), DrawMainWindow(), ChargeLabel(), MoneyFieldHint(), TextBuf, data, DatePicker(), SplitCents() (+59 more)

### Community 99 - "QcPages"
Cohesion: 0.12
Nodes (3): BuildingFrom(), HttpConn::getBuildings(), ToJson()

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
Cohesion: 0.17
Nodes (11): Service, code, cost_price, created_at, extra_notes, id, label, own_price (+3 more)

### Community 104 - "Blob"
Cohesion: 0.10
Nodes (21): Face, allM, allQ, C, colAx, csm, csq, depth (+13 more)

### Community 105 - "QualityView"
Cohesion: 0.08
Nodes (17): ReceiptsService, ChargeState, Direction, Status, Error, IssuedNow, MethodRef, Method (+9 more)

### Community 106 - "seed_demo.cpp"
Cohesion: 0.12
Nodes (15): DatePickerState, hasSelection, navMonth, navYear, selDay, selMonth, selYear, DayOfWeekLocal() (+7 more)

### Community 107 - ".call"
Cohesion: 0.10
Nodes (9): HttpConn::getMasterServiceSummaries(), HttpConn::healthy(), HttpConn::setupNeeded(), HttpConn::HttpConn(), ListFrom(), ServiceFrom(), UrlEncode(), UserFrom() (+1 more)

### Community 108 - "MoneyQuery"
Cohesion: 0.25
Nodes (8): MoneyQuery, direction, fromDate, method, oursOnly, receipt, text, toDate

### Community 109 - "AptAgg"
Cohesion: 0.17
Nodes (10): AptAgg, apt, collected, former, formerUserIds, owedIn, owedOut, paidOut (+2 more)

### Community 110 - "EntityState"
Cohesion: 0.14
Nodes (14): ProfileState, charges, from, jfrom, jto, offers, owed, owedJ (+6 more)

### Community 112 - "TableGeo"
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

### Community 117 - "ColFilters"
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

### Community 124 - "ColGroup"
Cohesion: 0.09
Nodes (19): GraphNode, cols, offset, pos, rows, table, total, vel (+11 more)

### Community 126 - "ReceiptForm"
Cohesion: 0.09
Nodes (22): Page, PAGE_APARTMENTS, PAGE_BUILDINGS, PAGE_CASH, PAGE_CLIENTS, PAGE_CONTRACTS, PAGE_DASHBOARD, PAGE_HISTORY (+14 more)

### Community 127 - "SheetState"
Cohesion: 0.04
Nodes (50): RowDoubleClicked(), SheetState, appear, cellAt, cellBuf, cellFocus, cellKey, cells (+42 more)

### Community 128 - "ClientOwing"
Cohesion: 0.33
Nodes (6): ClientOwing, name, oldest, openCharges, owing, user_id

### Community 130 - "main"
Cohesion: 0.11
Nodes (4): CostOf(), RunSums(), ShareRowsWhere(), main()

### Community 131 - "UsageState"
Cohesion: 0.09
Nodes (20): SqResults, apartments, bpartners, buildings, contracts, mgmt, notes, offers (+12 more)

### Community 132 - "ReceiptDto"
Cohesion: 0.09
Nodes (19): ReceiptDto, BankRef, BuildingId, CreatedAt, Id, IssueDate, Kind, Method (+11 more)

### Community 133 - "Installments (Πληρωμή σε δόσεις)"
Cohesion: 0.40
Nodes (4): Installments (Πληρωμή σε δόσεις), Paying the installments, The one receipt, What is stored (migration v12)

### Community 134 - "BManagerDb.OnModelCreating"
Cohesion: 0.10
Nodes (20): MasterServiceComponents, MasterServices, ServiceCosts, ServiceUsers, MasterServiceComponentRow, MasterServiceId, RemovedAt, ServiceId (+12 more)

### Community 135 - "ClientMix"
Cohesion: 0.40
Nodes (5): ClientMix, contracts, packages, services, user_id

### Community 136 - "AccountRow"
Cohesion: 0.09
Nodes (19): Accounts, Apartments, UserDeletions, AccountRow, Active, CreatedAt, Id, LastLoginAt (+11 more)

### Community 137 - "Item"
Cohesion: 0.11
Nodes (16): Centre(), ImGuiTestEngine_FindItemDebugLabel(), ImGuiTestEngineHook_ItemAdd(), ImGuiTestEngineHook_ItemInfo(), ImGuiTestEngineHook_Log(), Item, bb, clip (+8 more)

### Community 138 - "MethodTotal"
Cohesion: 0.40
Nodes (5): MethodTotal, count, method, receipted, total

### Community 139 - "ShareTotals"
Cohesion: 0.40
Nodes (5): ShareTotals, feeCharged, feePaid, fundCharged, fundPaid

### Community 140 - "HoveredRowLinks"
Cohesion: 0.21
Nodes (10): Connect(), IsLocalHost(), Load(), Running(), Settings, dll, host, port (+2 more)

### Community 141 - "StaySeg"
Cohesion: 0.10
Nodes (20): NavIcon, IC_BOLT, IC_BOX, IC_BUILDING, IC_CHART, IC_COINS, IC_CONTRACT, IC_CUBE (+12 more)

### Community 142 - "main"
Cohesion: 0.18
Nodes (19): CellCoord(), DrawAxes(), DrawCube(), DrawFlight(), DrawSliceFrames(), EaseOutCubic(), EaseOutQuint(), FaceQuad() (+11 more)

### Community 143 - "PayOrder"
Cohesion: 0.50
Nodes (4): PayOrder, DateAsc, DateDesc, ResolutionDesc

### Community 144 - "BillWin"
Cohesion: 0.14
Nodes (7): BackendOptions, DbPath, TimeZone, BootstrapOptions, AdminPassword, Snapshots, BManager.Api.Configuration

### Community 145 - "NavItem"
Cohesion: 0.08
Nodes (26): Users, UserRow, Afm, ApartmentId, ClientBuildingId, Code, CreatedAt, Email (+18 more)

### Community 146 - "SheetState"
Cohesion: 0.11
Nodes (18): Charges, ChargeRow, AmountDue, AmountPaid, ApartmentId, Balance, BatchId, ChargeDate (+10 more)

### Community 148 - "JointRow"
Cohesion: 0.05
Nodes (40): JointDraft, rows, total, JointRow, amount, apartment_id, apt_label, included (+32 more)

### Community 154 - "StoreLink"
Cohesion: 0.22
Nodes (9): StoreLink, current, id, last, money, moves, name, qty (+1 more)

### Community 155 - "UiInputTextWithHint"
Cohesion: 0.09
Nodes (61): Forms: the keyboard (2026-12-08), FoldGreek(), BeginGuardedModal(), BeginModalFit(), DeleteButtonBottomRight(), DiffAdd(), DrawConfirmModal(), DrawNoticeModal() (+53 more)

### Community 156 - "Residency"
Cohesion: 0.12
Nodes (11): ApartmentFrom(), HttpConn::getMasterServices(), MasterServiceFrom(), MoneyFrom(), ResidencyFrom(), Residency, apartment_id, from_date (+3 more)

### Community 157 - "PkgDraft"
Cohesion: 0.10
Nodes (16): PkgDraft, code, err, find, fixed, fixedPrice, label, lineFinal (+8 more)

### Community 158 - "Sheet"
Cohesion: 0.36
Nodes (13): ActionColor(), ActionWord(), DrawActionRecords(), DrawStoryScreen(), Field(), FieldName(), FlatJson(), IsManageTable() (+5 more)

### Community 159 - "ResidentRow"
Cohesion: 0.11
Nodes (19): Residents, ResidentRow, ApartmentId, CreatedAt, Email, EndDate, ExitOwed, FullName (+11 more)

### Community 160 - "ShareSql"
Cohesion: 0.10
Nodes (18): ChSql, Apt, Dir, Due, Id, Locked, Paid, User (+10 more)

### Community 161 - "BuildBlobs"
Cohesion: 0.12
Nodes (17): UserColId, UCOL_ADDR, UCOL_AFM, UCOL_APT, UCOL_AREA, UCOL_CODE, UCOL_COUNT, UCOL_CREATED (+9 more)

### Community 162 - "ListTableInfo"
Cohesion: 0.12
Nodes (16): Receipts, ReceiptRow, BankRef, BuildingId, CreatedAt, Id, IssueDate, Method (+8 more)

### Community 163 - "OfferDiscount"
Cohesion: 0.26
Nodes (12): SetConfigValues(), WriteConfigSettings(), AfterLogin(), BeginServerSwitch(), DrawDataConnectionSettings(), DrawServerLogin(), InitGraphNodes(), PollServerSwitch() (+4 more)

### Community 164 - "JointShare"
Cohesion: 0.06
Nodes (29): BillReason, amount, from_fund, id, is_fee, paid, paid_date, partner (+21 more)

### Community 165 - "List"
Cohesion: 0.04
Nodes (45): AccountDto, AllocationDto, Amount, ChargeId, PaymentId, ApartmentDto, BuildingId, Id (+37 more)

### Community 166 - "ReceiptLine"
Cohesion: 0.13
Nodes (15): PaymentSearchBody, AmountDueQuery, AmountPaidQuery, Day, Direction, IdQuery, Month, Notes (+7 more)

### Community 167 - "Ui.h"
Cohesion: 0.11
Nodes (18): CurrentDateString(), PickerState, offset, q, OpenClientChargeWith(), ExtraRow, k, v (+10 more)

### Community 168 - "Plan"
Cohesion: 0.26
Nodes (9): TruncToWidth(), ResetSearchForm(), SqCell(), SqChipWidth(), SqLinkCell(), SqNeedles(), SqRow(), SqSection() (+1 more)

### Community 169 - "Axes"
Cohesion: 0.19
Nodes (15): Axes, n, s, si, u, ui, AxisLabel(), BuildAxes() (+7 more)

### Community 171 - "TextBuf"
Cohesion: 0.14
Nodes (14): Settlement, closed_at, created_at, cutoff_rule, gross, id, lines, notes (+6 more)

### Community 173 - "DataConn"
Cohesion: 0.10
Nodes (20): RunApp(), ColLoad(), DrawNavBar(), DrawNavIcon(), ExportTitle(), JumpToLedger(), LedgerJumpFrame(), NavBarH() (+12 more)

### Community 178 - "string"
Cohesion: 0.16
Nodes (6): Pager, autoFit, autoKey, offset, pageSize, total

### Community 180 - "vector"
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

### Community 188 - "SqlFunctionsInterceptor"
Cohesion: 0.16
Nodes (4): AuditScope, Actor, Reason, SqlFunctionsInterceptor

### Community 189 - "QcPages"
Cohesion: 0.17
Nodes (8): QcPages, done, key, kPage, rows, started, QcTable(), QcWords()

### Community 190 - "ListModel"
Cohesion: 0.15
Nodes (12): ListModel, allCache, cache, dbTotals, filteredCache, g, lastFilter, lastPage (+4 more)

### Community 191 - "Books.cs"
Cohesion: 0.12
Nodes (15): FundMoves, JointOps, PaymentPlans, FundMoveRow, BuildingId, Id, JointOpRow, BatchId (+7 more)

### Community 192 - "BillSql"
Cohesion: 0.14
Nodes (14): BillSql, BuildingId, Collected, Covered, CreatedAt, Id, Note, OpId (+6 more)

### Community 193 - "BManager — PropertyManager"
Cohesion: 0.08
Nodes (24): BManager — PropertyManager, Build — Linux, Build — Windows (Visual Studio 2022 + vcpkg), Charging a service: one step at a time (2026-12-08), Data, Docs, Lists as spreadsheets: formula columns (2026-12-08), Lists: the empty first row (+16 more)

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

### Community 200 - "ManagedRowDto"
Cohesion: 0.15
Nodes (13): ManagedRowDto, Address, Afm, Apartments, BuildingId, Email, Fee, Fund (+5 more)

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
Cohesion: 0.25
Nodes (6): JointService, active, id, kind, service, OpenJointServiceDialog()

### Community 209 - "UserColDef"
Cohesion: 0.29
Nodes (6): UserColDef, name, pinned, residence, value, width_flag

### Community 210 - "OpenOwingRow"
Cohesion: 0.22
Nodes (9): OpenOwingRow, balance, charge_id, client, date, due, from, fromName (+1 more)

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

### Community 217 - "ManagedSql"
Cohesion: 0.15
Nodes (13): ManagedSql, Address, Afm, Apts, Bid, Code, Email, Feec (+5 more)

### Community 218 - "BuildingAgg"
Cohesion: 0.17
Nodes (11): BuildingAgg, active, apts, b, collected, displayName, owedIn, owedOut (+3 more)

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

### Community 223 - "AddRowState"
Cohesion: 0.18
Nodes (10): AddRowState, buf, choosing, editing, err, focus, leftFrame, openChoice (+2 more)

### Community 240 - "BManager.Api.Contracts"
Cohesion: 0.51
Nodes (3): BManager.Api.Services, BManager.Api.Controllers, BManager.Api.Contracts

### Community 241 - "CommonShortcut"
Cohesion: 0.18
Nodes (9): CommonShortcut, amount, buildings, id, label, sort, total, usedIn (+1 more)

### Community 242 - "CommonUse"
Cohesion: 0.18
Nodes (10): CommonUse, amount, bill_id, building, building_id, partner, partner_id, partnerActive (+2 more)

### Community 244 - "RecordDeletionRow"
Cohesion: 0.20
Nodes (10): RecordDeletions, RecordDeletionRow, DeletedAt, Entity, Hidden, Id, Label, RecordId (+2 more)

### Community 245 - "BuildingDto"
Cohesion: 0.25
Nodes (7): BuildingDto, Address, Afm, Area, CreatedAt, Id, PostalCode

### Community 246 - "QualityView"
Cohesion: 0.22
Nodes (9): QualityView, blkJ, blkS, blkT, from, g, more, q (+1 more)

### Community 247 - "string"
Cohesion: 0.31
Nodes (5): BucketRange(), CellBox(), DateMinusDays(), DrawHL(), FindFolded()

### Community 248 - "BuildingRow"
Cohesion: 0.25
Nodes (8): Buildings, BuildingRow, Address, Afm, Area, CreatedAt, Id, PostalCode

### Community 249 - "OfferUseRow"
Cohesion: 0.25
Nodes (8): OfferUses, OfferUseRow, ChargeId, CreatedAt, Discount, Id, ListPrice, OfferId

### Community 250 - "ServiceRow"
Cohesion: 0.25
Nodes (8): Services, ServiceRow, Code, CreatedAt, ExtraNotes, Id, Label, SuggestedPrice

### Community 251 - "BuildBlobs"
Cohesion: 0.36
Nodes (7): BuildBlobs(), BuildFace(), CellIdx(), InvPos(), RankHeat(), SlabOf(), Slabs()

### Community 252 - "AllocationRow"
Cohesion: 0.29
Nodes (7): Allocations, AllocationRow, Amount, ChargeId, CreatedAt, Id, PaymentId

### Community 253 - "BManager scan: what we have, what we lack (08.12.2026)"
Cohesion: 0.29
Nodes (6): 1. What we have (working and tested), 2. What we lack: small, inside today's requests, 3. What we lack: bigger, already planned, 4. Housekeeping, BManager scan: what we have, what we lack (08.12.2026), Suggested order

### Community 254 - "CommonCandidate"
Cohesion: 0.29
Nodes (6): CommonCandidate, amount, buildings, label, total, uses

### Community 255 - "SheetFnInfo"
Cohesion: 0.29
Nodes (7): SheetFnInfo, args, cat, desc, example, name, words

### Community 256 - "BackRow"
Cohesion: 0.29
Nodes (7): BackRow, apt, name, now, owe, paid, was

### Community 257 - "ReasonSql"
Cohesion: 0.33
Nodes (6): ReasonSql, Amount, IsFee, Partner, PartnerId, Reason

### Community 258 - "PartnerRow"
Cohesion: 0.33
Nodes (5): PartnerRow, jobs, last, owed, p

### Community 260 - "Money4"
Cohesion: 0.40
Nodes (5): Money4, collected, owedIn, owedOut, paidOut

### Community 261 - "main"
Cohesion: 0.70
Nodes (4): check(), main(), parses(), rejects()

## Knowledge Gaps
- **2187 isolated node(s):** `net9.0`, `Microsoft.EntityFrameworkCore.Sqlite (9.0.8)`, `Microsoft.Extensions.Identity.Core (9.0.8)`, `Microsoft.IdentityModel.JsonWebTokens (8.14.0)`, `Swashbuckle.AspNetCore (9.0.4)` (+2182 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 2825 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **51 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `BManager backend (.NET 9, EF Core, SQLite)` connect `SqliteConn` to `.executeQuery`, `Pager`, `MonthlyService`?**
  _High betweenness centrality (0.332) - this node is a cross-community bridge._
- **Are the 17 inferred relationships involving `SqliteConn` (e.g. with `Parity test (backend must answer exactly like SqliteConn)` and `Porting the next area`) actually correct?**
  _`SqliteConn` has 17 INFERRED edges - model-reasoned connections that need verification._
- **What connects `net9.0`, `Microsoft.EntityFrameworkCore.Sqlite (9.0.8)`, `Microsoft.Extensions.Identity.Core (9.0.8)` to the rest of the system?**
  _2187 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `DataConn` be split into smaller, more focused modules?**
  _Cohesion score 0.009523809523809525 - nodes in this community are weakly interconnected._
- **Why does `MonthlyService` connect `MonthlyService` to `BillSql`, `ShareSql`, `ReasonSql`, `List`, `SqliteConn`, `BManager.Api.Data`, `JointChargeState`, `UserColId`, `ManagedSql`, `Pager`, `Dtos.cs`?**
  _High betweenness centrality (0.177) - this node is a cross-community bridge._
- **Should `FromCents` be split into smaller, more focused modules?**
  _Cohesion score 0.07026307026307026 - nodes in this community are weakly interconnected._
- **Why does `Tx` connect `Pager` to `MonthlyService`, `SqliteConn`, `QualityView`, `Page`, `BillWin`, `JointChargeState`?**
  _High betweenness centrality (0.154) - this node is a cross-community bridge._