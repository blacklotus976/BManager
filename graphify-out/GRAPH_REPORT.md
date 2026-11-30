# Graph Report - BManager  (2026-11-27)

## Corpus Check
- 72 files · ~294,332 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 9 file(s) not represented in the graph (top: .bat 3, (none) 2, .zip 2)

## Summary
- 3175 nodes · 8440 edges · 181 communities (161 shown, 20 thin omitted)
- Extraction: 86% EXTRACTED · 14% INFERRED · 0% AMBIGUOUS · INFERRED: 1159 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `f4ac0158`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- DataConn
- string
- App.cpp
- Style
- FromCents
- find
- SqliteConn
- CellText
- .executeQuery
- UiTest.cpp
- XlsxWriter.h
- ToCents
- main
- Money.h
- SqARow
- MonthlyBill
- ListExportCtx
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
- Axes
- main.cpp
- CubeCell
- Resident
- PartnerJob
- FundMove
- User
- ImVec2
- Face
- MediaViewer.cpp
- BuildingPartner
- ReceiptQuery
- ResidentQualityRow
- Receipt
- Page
- BManager — Architecture Review & Roadmap
- JointShare
- ListModel
- NavIcon
- SqResults
- Partner
- Residency
- StoreMove
- Offer
- DrawBuildingPartnersTab
- Sha256
- UserColId
- DatePicker.cpp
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
- ImageView
- BuildingFund
- FundAction
- ProfileState
- BuildingPartnerLine
- FundActionRow
- MoneyTotals
- ModeState
- RowScreenRect
- BManager — Roadmap / TODO
- PaymentPlan
- ProfitRow
- SqContext
- SqMRow
- cstdlib
- EntityClientRow
- HomeFigures
- ManagedRow
- PackageRow
- StatTile
- BuildingAgg
- VideoView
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
- .Heat
- MoneyQuery
- CubeProf
- EntityState
- GraphNode
- TableGeo
- Promotions, offers and contracts — design (not implemented yet)
- UserColDef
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
- BManager — PropertyManager
- ClientOwing
- Note
- UsageState
- vector
- Installments (Πληρωμή σε δόσεις)
- BillReason
- ClientMix
- ContractItem
- ContractOwing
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
- main
- SqliteConn::SqliteConn
- ListTableFrame
- Sheet
- JointLine
- Zip
- BuildBlobs
- ListTableInfo
- OfferDiscount
- JointDraft
- Cell
- ReceiptLine
- Has
- Plan
- Has
- TextBuf

## God Nodes (most connected - your core abstractions)
1. `SqliteConn` - 368 edges
2. `DataConn` - 344 edges
3. `FromCents()` - 134 edges
4. `ToCents()` - 130 edges
5. `Eur()` - 121 edges
6. `CellText()` - 113 edges
7. `ColText()` - 83 edges
8. `main()` - 80 edges
9. `RunApp()` - 71 edges
10. `Payment` - 64 edges

## Surprising Connections (you probably didn't know these)
- `Cost / risk` --references--> `ListModel`  [INFERRED]
  docs/SCAN_2026-11-25.md → src/ui/App.cpp
- `1. Bugs (confirmed)` --references--> `DrawReceiptForm()`  [INFERRED]
  docs/SCAN_2026-11-25.md → src/ui/App.cpp
- `1. Bugs (confirmed)` --references--> `DrawPartnerDialogs()`  [INFERRED]
  docs/SCAN_2026-11-25.md → src/ui/App.cpp
- `10. Money handling (implemented)` --references--> `FromCents()`  [INFERRED]
  docs/ARCHITECTURE_REVIEW.md → src/Money.h
- `10. Money handling (implemented)` --references--> `RoundMoney()`  [INFERRED]
  docs/ARCHITECTURE_REVIEW.md → src/Money.h

## Import Cycles
- None detected.

## Communities (181 total, 20 thin omitted)

### Community 1 - "string"
Cohesion: 0.05
Nodes (29): SortSpec, AddMonthsClamped(), AptResidentsFrom(), BindText(), BuildPaymentPageWhere(), BuildUserPageWhere(), C(), CanonSvcSql() (+21 more)

### Community 2 - "App.cpp"
Cohesion: 0.03
Nodes (154): AddMoney4(), AddPeriodIso(), AllDigits(), ApartmentName(), ApartmentOnDate(), AptDateLabel(), AptDisplay(), AptOwing (+146 more)

### Community 3 - "Style"
Cohesion: 0.15
Nodes (13): Style, Date, Header, Int, Money, Muted, Number, SumInt (+5 more)

### Community 4 - "FromCents"
Cohesion: 0.06
Nodes (18): FromCents(), RoundMoney(), ColText(), SqliteConn::contractOwings(), SqliteConn::getOffers(), SqliteConn::issueDueReceipts(), SqliteConn::residentOwingsByMonth(), MoneyWhere() (+10 more)

### Community 5 - "find"
Cohesion: 0.08
Nodes (31): BeginTableHooked(), ColApply(), ColKey(), ColLine(), ColRemember(), DirectionBadge(), DrawPaymentsTable(), EndTableHooked() (+23 more)

### Community 6 - "SqliteConn"
Cohesion: 0.04
Nodes (21): SqliteConn::ensureFeeService(), SqliteConn::getMasterServiceSummaries(), QueryMoney(), SqliteConn, auditActor_, auditReason_, bgDb_, bgMessage_ (+13 more)

### Community 7 - "CellText"
Cohesion: 0.13
Nodes (79): FoldGreek(), active, BuildingClientId(), CellText(), ChargeLabel(), Cmp3(), CmpText(), DateGr() (+71 more)

### Community 8 - ".executeQuery"
Cohesion: 0.11
Nodes (6): localtime_s(), ArchiveDeletion(), SqliteConn::writeAuditAnchor(), PayDate(), TableRowsJson(), TrimR()

### Community 9 - "UiTest.cpp"
Cohesion: 0.06
Nodes (51): OnFilesDropped(), Active(), AfterRender(), BeforeWindow(), Button(), Centre(), Chord(), Click() (+43 more)

### Community 10 - "XlsxWriter.h"
Cohesion: 0.37
Nodes (10): Col(), Crc(), Esc(), ParseShown(), SheetName(), SheetXml(), T(), Utf8Len() (+2 more)

### Community 11 - "ToCents"
Cohesion: 0.10
Nodes (52): 10. Money handling (implemented), FormatMoney(), MoneySub(), ToCents(), BillData(), BuildBuildings(), BuildingPartnerCombo(), ClientVerdict() (+44 more)

### Community 12 - "main"
Cohesion: 0.08
Nodes (19): BuildingToJson(), SqliteConn::getBuildings(), ReadReceipt(), ReceiptKindSql(), ReceiptWhere(), main(), one(), main() (+11 more)

### Community 13 - "Money.h"
Cohesion: 0.15
Nodes (6): raw(), lastId(), main(), pay(), main(), Ago()

### Community 14 - "SqARow"
Cohesion: 0.18
Nodes (9): SqARow, a, b, current, moves, SqBRow, apts, b (+1 more)

### Community 15 - "MonthlyBill"
Cohesion: 0.07
Nodes (31): BillShare, amount, apartment, apartment_id, balance, charges, name, paid (+23 more)

### Community 16 - "ListExportCtx"
Cohesion: 0.17
Nodes (12): ListExportCtx, cf, defs, distinct, enabled, frame, headerClick, listId (+4 more)

### Community 17 - "Payment"
Cohesion: 0.07
Nodes (29): Payment, amount_due, amount_paid, apartment_id, balance, batch_id, contract_id, created_at (+21 more)

### Community 18 - "JointChargeState"
Cohesion: 0.07
Nodes (28): JointChargeState, buildingId, compCost, compPaid, compPaidManual, compPartner, comps, confirming (+20 more)

### Community 19 - "impl_"
Cohesion: 0.07
Nodes (21): impl_, clock, dec, duration, eof, fit, fmt, frame (+13 more)

### Community 20 - "MonthPerson"
Cohesion: 0.07
Nodes (27): MonthCell, apartment_id, charged, op, paid, person, MonthOp, date (+19 more)

### Community 21 - "DrawHistoryScreen"
Cohesion: 0.12
Nodes (28): DateMinusDays(), DefaultFace(), DrawHistoryScreen(), DrawSheetBar(), EaseTo(), FromQ(), GoToFocusAcrossTime(), Iso() (+20 more)

### Community 22 - "SqliteConn.cpp"
Cohesion: 0.06
Nodes (27): Bind, d, s, text, BindAll(), BuildPayWhere(), SqliteConn::cashNow(), SqliteConn::getAllNotes() (+19 more)

### Community 23 - "QualityRow"
Cohesion: 0.08
Nodes (24): QualityRow, chargesClient, chargesJoint, cost, daysClient, daysJoint, dueClient, dueJoint (+16 more)

### Community 24 - "string"
Cohesion: 0.12
Nodes (7): ColFilters, in, text, Allocation, amount, charge_id, payment_id

### Community 25 - "Contract"
Cohesion: 0.08
Nodes (24): Contract, batch_id, cancelled, collected, cost, created_at, dates, end_date (+16 more)

### Community 26 - "Pager"
Cohesion: 0.18
Nodes (6): Pager, autoFit, autoKey, offset, pageSize, total

### Community 27 - "MonthFund"
Cohesion: 0.09
Nodes (23): MonthFund, feeOwedEnd, feeOwedStart, feePriorPaidIn, fundEnd, fundStart, items, otherIn (+15 more)

### Community 28 - "PaymentFilter"
Cohesion: 0.09
Nodes (23): PaymentFilter, apartmentId, buildingText, clientText, direction, fromDate, joint, jointOpId (+15 more)

### Community 29 - "Axes"
Cohesion: 0.22
Nodes (13): Axes, n, s, si, u, ui, AxisLabel(), BuildAxes() (+5 more)

### Community 30 - "main.cpp"
Cohesion: 0.26
Nodes (15): ConfigPath(), DatabaseFileExists(), DirNextToExe(), IsAbsolutePath(), IsEmptyDb(), IsFruitsDb(), IsSmallDb(), main() (+7 more)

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
Cohesion: 0.14
Nodes (26): CellBox(), DepthAx(), DrawAxes(), DrawCube(), DrawFlight(), DrawHL(), DrawNavIcon(), DrawSliceFrames() (+18 more)

### Community 37 - "Face"
Cohesion: 0.10
Nodes (21): Face, allM, allQ, C, colAx, csm, csq, depth (+13 more)

### Community 38 - "MediaViewer.cpp"
Cohesion: 0.13
Nodes (5): Clock(), DrawZoomable(), OpenWithSystem(), RevealInFolder(), UploadRGBA()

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
Cohesion: 0.10
Nodes (18): Receipt, bank_ref, building_id, created_at, id, issue_date, kind, method (+10 more)

### Community 43 - "Page"
Cohesion: 0.10
Nodes (21): Page, PAGE_APARTMENTS, PAGE_BUILDINGS, PAGE_CASH, PAGE_CLIENTS, PAGE_CONTRACTS, PAGE_DASHBOARD, PAGE_HISTORY (+13 more)

### Community 44 - "BManager — Architecture Review & Roadmap"
Cohesion: 0.11
Nodes (18): 11. The client's business (expresshomeservice.gr, crawled 2026-10-11), 12. Receipts (implemented, migration v4), 13. Extensibility: oil (litres) and future service types without schema churn, 14. State after the v7/v8 migrations (2026-10-11), 15. State after migrations v9–v10, 1. What the client actually needs, 2. What exists today (good parts), 3. Problems found (verified on a freshly seeded DB) (+10 more)

### Community 45 - "JointShare"
Cohesion: 0.05
Nodes (39): JointOp, batch_id, building_address, building_id, created_at, excluded, id, included (+31 more)

### Community 46 - "ListModel"
Cohesion: 0.18
Nodes (11): ListFilterKey(), ListModel, allCache, cache, distinct, filteredCache, g, lastFilter (+3 more)

### Community 47 - "NavIcon"
Cohesion: 0.11
Nodes (19): NavIcon, IC_BOLT, IC_BOX, IC_BUILDING, IC_CHART, IC_COINS, IC_CONTRACT, IC_CUBE (+11 more)

### Community 48 - "SqResults"
Cohesion: 0.11
Nodes (17): SqResults, apartments, buildings, mgmt, notes, offers, packages, partners (+9 more)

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
Cohesion: 0.12
Nodes (16): Offer, cancel_reason, created_at, given, id, kind, name, note (+8 more)

### Community 53 - "DrawBuildingPartnersTab"
Cohesion: 0.11
Nodes (23): BpSetExtra(), ColFilterPopup(), DistinctFn, DrawBuildingPartnerCard(), DrawBuildingPartnerDialog(), DrawBuildingPartnerLines(), DrawBuildingPartnersTab(), DrawPartnerProfile() (+15 more)

### Community 54 - "Sha256"
Cohesion: 0.19
Nodes (7): Sha256, buf_, h_, len_, used_, Sha256Hex(), FileSha256()

### Community 55 - "UserColId"
Cohesion: 0.12
Nodes (17): UserColId, UCOL_ADDR, UCOL_AFM, UCOL_APT, UCOL_AREA, UCOL_CODE, UCOL_COUNT, UCOL_CREATED (+9 more)

### Community 56 - "DatePicker.cpp"
Cohesion: 0.16
Nodes (10): DatePickerState, hasSelection, navMonth, navYear, selDay, selMonth, selYear, DayOfWeekLocal() (+2 more)

### Community 57 - "Cached"
Cohesion: 0.14
Nodes (13): 1. Bugs (confirmed), 2. Weird maths / data rules, 3. What slows the client down when logging his papers, 4. Splitting `ui/App.cpp` — design (not done), 5. Suggested order of fixes, BManager scan — 25.11.2026, Cost / risk, Rules that keep it safe (+5 more)

### Community 58 - "AppState"
Cohesion: 0.13
Nodes (11): AppState, conn, dbPath, goneNames, jointServices, notes, reloadGen, serviceIdx (+3 more)

### Community 59 - "ManageScore"
Cohesion: 0.12
Nodes (16): ManageScore, active, activeOwed, address, avgCollectDays, avgRefillDays, bills, building_id (+8 more)

### Community 60 - "MoneyPayment"
Cohesion: 0.12
Nodes (15): MoneyPayment, allocated, amount, batch_id, created_at, direction, id, method (+7 more)

### Community 61 - "ErrorLog.h"
Cohesion: 0.22
Nodes (9): CsvField(), Path(), ReadAll(), Row, message, source, time, SetFolder() (+1 more)

### Community 62 - "ClientChargeRow"
Cohesion: 0.13
Nodes (14): ClientChargeRow, balance, charge_id, client, contract, cost, costPaid, date (+6 more)

### Community 63 - "CubeHit"
Cohesion: 0.13
Nodes (15): CubeHit, client, date, due, id, kind, label, paid (+7 more)

### Community 64 - "JointServiceSummary"
Cohesion: 0.14
Nodes (13): JointServiceSummary, service, totalDue, totalNet, totalPaid, userNet, users, userTotalDue (+5 more)

### Community 65 - "AptAgg"
Cohesion: 0.13
Nodes (15): AptAgg, apt, collected, former, formerUserIds, owedIn, owedOut, paidOut (+7 more)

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

### Community 72 - "BuildingFund"
Cohesion: 0.14
Nodes (13): BuildingFund, charged, collected, cost, costPaid, open, ops, BuildingFunds() (+5 more)

### Community 73 - "FundAction"
Cohesion: 0.14
Nodes (14): FundAction, balance, charged, collected, date, in, isOut, kindLabel (+6 more)

### Community 74 - "ProfileState"
Cohesion: 0.14
Nodes (14): ProfileState, charges, from, jfrom, jto, offers, owed, owedJ (+6 more)

### Community 75 - "BuildingPartnerLine"
Cohesion: 0.15
Nodes (13): BuildingPartnerLine, amount, bill_id, building, building_id, created_at, paid_date, partner (+5 more)

### Community 76 - "FundActionRow"
Cohesion: 0.15
Nodes (13): FundActionRow, balance, charged, collected, date, in, label, moveId (+5 more)

### Community 77 - "MoneyTotals"
Cohesion: 0.15
Nodes (13): GroupedTotals, key, t, MoneyTotals, collected, count, dueAll, futureIn (+5 more)

### Community 78 - "ModeState"
Cohesion: 0.15
Nodes (12): ModeState, focusAx, focusId, hadBefore, inverse, selInit, svcBeforeInverse, svcKey (+4 more)

### Community 79 - "RowScreenRect"
Cohesion: 0.50
Nodes (4): RowScreenRect, center, key, table

### Community 80 - "BManager — Roadmap / TODO"
Cohesion: 0.17
Nodes (11): BManager — Roadmap / TODO, Key idea: every money line knows *what kind of money* it is, Later — Server, client portal, Viva Wallet, Open questions (client / accountant), Step 1 — Show the money honestly (UI first, tiny schema change), Step 2 — Tax details (needed before any real document), Step 3 — VAT on charges, Step 4 — Payment → right document (+3 more)

### Community 81 - "PaymentPlan"
Cohesion: 0.17
Nodes (12): PaymentPlan, batch_id, created_at, every, id, installments, label, paid (+4 more)

### Community 82 - "ProfitRow"
Cohesion: 0.17
Nodes (12): ProfitRow, avgDays, charged, clients, collected, cost, costOwed, costPaid (+4 more)

### Community 83 - "SqContext"
Cohesion: 0.17
Nodes (11): SqContext, aptMoves, aptsOf, buildings, currentResidents, mgmt, pastResidents, pkgsOfService (+3 more)

### Community 84 - "SqMRow"
Cohesion: 0.17
Nodes (12): SqMRow, amount, bid, blob, building, date, key, kind (+4 more)

### Community 85 - "cstdlib"
Cohesion: 0.36
Nodes (7): Clean(), IsValidRfCode(), MakeRfCode(), Mod97(), NormalizeRfCode(), lastPaymentId(), main()

### Community 86 - "EntityClientRow"
Cohesion: 0.18
Nodes (10): EntityClientRow, balance, charges, cost, costPaid, due, name, paid (+2 more)

### Community 87 - "HomeFigures"
Cohesion: 0.18
Nodes (9): HomeFigures, charged, charges, collected, cost, costPaid, owed, scheduledIn (+1 more)

### Community 88 - "ManagedRow"
Cohesion: 0.18
Nodes (11): ManagedRow, address, afm, apartments, building_id, email, fund, owed (+3 more)

### Community 89 - "PackageRow"
Cohesion: 0.18
Nodes (10): PackageRow, components, parts, pkg, total, totalCost, MasterService, created_at (+2 more)

### Community 90 - "StatTile"
Cohesion: 0.22
Nodes (15): BeginCard(), CardContractsSwitch(), CardWithContracts(), DaysUntilDate(), DrawAnalysis(), DrawDashboardScreen(), DrawDaySectionHeader(), DrawPackageViewWindow() (+7 more)

### Community 91 - "BuildingAgg"
Cohesion: 0.18
Nodes (11): BuildingAgg, active, apts, b, collected, displayName, owedIn, owedOut (+3 more)

### Community 92 - "VideoView"
Cohesion: 0.20
Nodes (4): VideoView::Available(), VideoView::Close(), VideoView::IsOpen(), VideoView

### Community 93 - "Κοινόχρηστα — joint charges"
Cohesion: 0.20
Nodes (9): Attachments (photos, videos, PDFs): how they are stored, Error log, Kinds (split logic) — add new ones without changing the database, One charge, many views — nothing counted twice, Residents over time (no overlaps), The rule, What gets stored (migration v11), Where it is in the app (+1 more)

### Community 94 - "PendingConfirm"
Cohesion: 0.20
Nodes (10): FieldDiff, field, newVal, oldVal, PendingConfirm, diffs, onConfirm, open (+2 more)

### Community 95 - "CubeKey"
Cohesion: 0.17
Nodes (13): CubeKey, address, area, code, id, money, name, phone (+5 more)

### Community 96 - "ExpenseShortcut"
Cohesion: 0.20
Nodes (10): ExpenseShortcut, amount, building_id, id, label, last_used, partner, partner_id (+2 more)

### Community 97 - "PartnerStat"
Cohesion: 0.20
Nodes (10): PartnerStat, active, cost, jobs, lastJob, name, owedNow, paid (+2 more)

### Community 98 - "RunApp"
Cohesion: 0.07
Nodes (73): ParseMoney(), BeginGuardedModal(), BuildPlanLines(), ColLoad(), ColSaveIfChanged(), CostCell(), DiffAdd(), DrawAttachmentsPanel() (+65 more)

### Community 99 - "QcPages"
Cohesion: 0.24
Nodes (6): QcPages, done, key, kPage, rows, started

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

### Community 104 - "Blob"
Cohesion: 0.22
Nodes (9): Blob, base, colM, colQ, half, hi, lo, rM (+1 more)

### Community 105 - "QualityView"
Cohesion: 0.14
Nodes (14): GridState, cf, order, pager, q, QualityView, blkJ, blkS (+6 more)

### Community 106 - "seed_demo.cpp"
Cohesion: 0.36
Nodes (5): Day(), Equal(), main(), NextMonth(), Rnd()

### Community 107 - ".Heat"
Cohesion: 0.48
Nodes (5): SqlAppActor(), SqlAppReason(), SqlAuditHash(), SqlFold(), SqlHeat()

### Community 108 - "MoneyQuery"
Cohesion: 0.25
Nodes (8): MoneyQuery, direction, fromDate, method, oursOnly, receipt, text, toDate

### Community 109 - "CubeProf"
Cohesion: 0.25
Nodes (8): CubeProf, build, builds, draw, frame, frames, load, loads

### Community 110 - "EntityState"
Cohesion: 0.25
Nodes (8): EntityState, charges, clients, from, ops, selClient, selOp, to

### Community 111 - "GraphNode"
Cohesion: 0.25
Nodes (8): GraphNode, cols, offset, pos, rows, table, total, vel

### Community 112 - "TableGeo"
Cohesion: 0.25
Nodes (8): TableGeo, cmax, cmin, cw, ok, rh, x0, y0

### Community 113 - "Promotions, offers and contracts — design (not implemented yet)"
Cohesion: 0.29
Nodes (6): 1. Principles, 2. Tables, 3. How a charge gets its price, 4. UI, 5. Phasing, Promotions, offers and contracts — design (not implemented yet)

### Community 114 - "UserColDef"
Cohesion: 0.29
Nodes (6): UserColDef, name, pinned, residence, value, width_flag

### Community 115 - "BillSuggestion"
Cohesion: 0.29
Nodes (7): BillSuggestion, charge_id, contract, date, due, label, owed

### Community 116 - "CashNow"
Cohesion: 0.33
Nodes (5): CashNow, moneyIn, moneyOut, owedIn, owedOut

### Community 117 - "ColFilters"
Cohesion: 0.29
Nodes (6): ContractTotals, collected, count, owedNow, scheduled, total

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
Cohesion: 0.29
Nodes (7): ColGroup, col, first, label, n, open, tip

### Community 125 - "OpenOwingRow"
Cohesion: 0.29
Nodes (7): OpenOwingRow, balance, charge_id, client, date, due, label

### Community 126 - "ReceiptForm"
Cohesion: 0.29
Nodes (7): ReceiptForm, bank, date, issue, method, paper, rf

### Community 127 - "BManager — PropertyManager"
Cohesion: 0.33
Nodes (5): BManager — PropertyManager, Build — Linux, Build — Windows (Visual Studio 2022 + vcpkg), Data, Docs

### Community 128 - "ClientOwing"
Cohesion: 0.33
Nodes (6): ClientOwing, name, oldest, openCharges, owing, user_id

### Community 130 - "Note"
Cohesion: 0.33
Nodes (5): Note, content, created_at, id, title

### Community 131 - "UsageState"
Cohesion: 0.33
Nodes (6): UsageState, from, money, pick, to, unit

### Community 132 - "vector"
Cohesion: 0.12
Nodes (16): ContractInstallment, balance, charges, date, due, future, paid, Ago() (+8 more)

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

### Community 140 - "HoveredRowLinks"
Cohesion: 0.40
Nodes (5): HoveredRowLinks, active, originKey, table, targetKeys

### Community 141 - "StaySeg"
Cohesion: 0.40
Nodes (5): StaySeg, current, from, to, user_id

### Community 142 - "main"
Cohesion: 0.70
Nodes (4): check(), main(), parses(), rejects()

### Community 143 - "PayOrder"
Cohesion: 0.50
Nodes (4): PayOrder, DateAsc, DateDesc, ResolutionDesc

### Community 144 - "BillWin"
Cohesion: 0.50
Nodes (4): BillWin, building, id, ym

### Community 145 - "NavItem"
Cohesion: 0.50
Nodes (4): NavItem, icon, label, page

### Community 146 - "SheetState"
Cohesion: 0.50
Nodes (4): SheetState, money, winM, winQ

### Community 148 - "JointRow"
Cohesion: 0.20
Nodes (9): JointRow, amount, apartment_id, apt_label, included, paid, reason, user_id (+1 more)

### Community 149 - "ListMeasure"
Cohesion: 0.18
Nodes (11): ListMeasure, anyNum, colSum, grand, ints, key, money, need (+3 more)

### Community 154 - "StoreLink"
Cohesion: 0.22
Nodes (9): StoreLink, current, id, last, money, moves, name, qty (+1 more)

### Community 155 - "main"
Cohesion: 0.12
Nodes (6): BindApartment(), MapUserRow(), ReadResident(), userToJson(), main(), UserByName()

### Community 156 - "SqliteConn::SqliteConn"
Cohesion: 0.08
Nodes (25): AuditCheck, entries, ok, problems, Residency, apartment_id, from_date, id (+17 more)

### Community 157 - "ListTableFrame"
Cohesion: 0.29
Nodes (7): ListTableFrame, dataRow, extraCol, horiz, inData, pushedFont, vert

### Community 158 - "Sheet"
Cohesion: 0.25
Nodes (7): Sheet, filterRow, freezeCols, freezeRows, name, rows, widths

### Community 159 - "JointLine"
Cohesion: 0.33
Nodes (6): JointLine, cost, costPaid, partner, service_id, total

### Community 160 - "Zip"
Cohesion: 0.43
Nodes (4): Zip, central, count, out

### Community 161 - "BuildBlobs"
Cohesion: 0.31
Nodes (8): BuildBlobs(), BuildFace(), CellCoord(), CellIdx(), InvPos(), RankHeat(), SlabOf(), Slabs()

### Community 162 - "ListTableInfo"
Cohesion: 0.29
Nodes (7): ListTableInfo, baseFont, cols, fontScale, listId, mismatch, noRowSums

### Community 163 - "OfferDiscount"
Cohesion: 0.50
Nodes (3): OfferDiscount(), main(), Q1()

### Community 164 - "JointDraft"
Cohesion: 0.50
Nodes (3): JointDraft, rows, total

### Community 165 - "Cell"
Cohesion: 0.33
Nodes (6): Cell, isNum, num, style, text, N()

### Community 166 - "ReceiptLine"
Cohesion: 0.67
Nodes (3): ReceiptLine, amount, charge

### Community 171 - "TextBuf"
Cohesion: 0.18
Nodes (10): AptNewResident, email, from, name, phone, ExtraRow, k, v (+2 more)

## Knowledge Gaps
- **1329 isolated node(s):** `field`, `oldVal`, `newVal`, `requested`, `open` (+1324 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 1780 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **20 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `DataConn` connect `DataConn` to `ClientOwing`, `vector`, `BillReason`, `ClientMix`, `ContractItem`, `ContractOwing`, `MethodTotal`, `ShareTotals`, `CellText`, `ToCents`, `main`, `MonthlyBill`, `PayOrder`, `MonthPerson`, `QualityRow`, `string`, `Contract`, `StoreLink`, `MonthFund`, `SqliteConn::SqliteConn`, `PaymentFilter`, `CubeCell`, `Resident`, `PartnerJob`, `FundMove`, `BuildBlobs`, `ReceiptLine`, `BuildingPartner`, `ReceiptQuery`, `ResidentQualityRow`, `Partner`, `StoreMove`, `AppState`, `ManageScore`, `ClientChargeRow`, `CubeHit`, `JointServiceSummary`, `StoreItem`, `PartnerDoc`, `BuildingPartnerLine`, `FundActionRow`, `MoneyTotals`, `PaymentPlan`, `ProfitRow`, `EntityClientRow`, `HomeFigures`, `ManagedRow`, `PackageRow`, `CubeKey`, `ExpenseShortcut`, `PartnerStat`, `ServiceItem`, `DeletionRow`, `ResidentOwing`, `MoneyQuery`, `BillSuggestion`, `CashNow`, `ColFilters`, `DebtRow`, `FundTotals`, `IncomeSplit`, `PackageBuyer`, `PayGroup`, `StoreMonth`?**
  _High betweenness centrality (0.253) - this node is a cross-community bridge._
- **Are the 13 inferred relationships involving `SqliteConn` (e.g. with `main()` and `main()`) actually correct?**
  _`SqliteConn` has 13 INFERRED edges - model-reasoned connections that need verification._
- **What connects `field`, `oldVal`, `newVal` to the rest of the system?**
  _1329 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `DataConn` be split into smaller, more focused modules?**
  _Cohesion score 0.0076045627376425855 - nodes in this community are weakly interconnected._
- **Why does `SqliteConn` connect `SqliteConn` to `string`, `FromCents`, `vector`, `.executeQuery`, `Receipt`, `main`, `Money.h`, `cstdlib`, `SqliteConn.cpp`, `main`, `SqliteConn::SqliteConn`, `ErrorLog.h`?**
  _High betweenness centrality (0.067) - this node is a cross-community bridge._
- **Should `string` be split into smaller, more focused modules?**
  _Cohesion score 0.053992221459620224 - nodes in this community are weakly interconnected._
- **Why does `JointChargeState` connect `JointChargeState` to `App.cpp`, `JointDraft`, `TextBuf`, `SqContext`, `ReceiptForm`?**
  _High betweenness centrality (0.038) - this node is a cross-community bridge._