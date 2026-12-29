// Διαχείριση: managed buildings, a building's window (fund, residents, months, deposit), apartments.
#include "Validate.h"
#include "Ui.h"
static std::vector<int> g_ledgerUserIds;               // a resident's ledger window (one per resident)
static int g_resCardUser = -1;       // the resident card that is open (his accounting record)
// Διαχείριση: a name there is always a RESIDENT (his card), even when the money sits on his old client record
void OpenResident(int anyUserId) {
    int r = anyUserId > 0 ? g_app.conn->residentUserFor(anyUserId) : -1;
    if (r > 0) g_resCardUser = r;
}

// RESIDENT WINDOW (opened from a building's residents): only what this person owes as a resident, i.e. his shares of
// the building's joint charges. His own services belong to his profile, not here.
void DrawResidentLedgerWindow() {
    static const char* kMonths[] = { "Ιαν","Φεβ","Μαρ","Απρ","Μαΐ","Ιουν","Ιουλ","Αυγ","Σεπ","Οκτ","Νοε","Δεκ" };
    std::vector<int> ids = g_ledgerUserIds;
    for (size_t i = 0; i < ids.size(); ++i) {
        int uid = ids[i];
        User u = g_app.conn->getUserById(uid);
        bool open = true;
        ImGuiIO& io = ImGui::GetIO();
        float cascade = (float)i * 26.0f;
        std::string title = "Κοινόχρηστα ενοίκου: " + u.full_name + "###ledger_" + std::to_string(uid);
        ImGui::SetNextWindowSize(ImVec2(860, 680), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 920.0f - cascade, 70.0f + cascade), ImGuiCond_FirstUseEver);
        ImGui::Begin(title.c_str(), &open);

        std::string loc = u.address.empty() ? "(χωρίς διαμέρισμα)" : u.address;
        if (!u.apartment.empty()) loc += "  ·  διαμ. " + u.apartment;
        ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1.0f), "%s", loc.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Καρτέλα πελάτη (όλες οι υπηρεσίες)")) OpenUserProfile(uid);
        ImGui::TextDisabled("Εδώ μόνο τα μερίδιά του από κοινόχρηστα. Οι δικές του υπηρεσίες είναι στην καρτέλα του.");

        ProfileState& PS = ProfileStateOf(-uid);          // own state, separate from the profile window
        static std::map<int, int> periodOf; static std::map<int, bool> customOf;
        int& period = periodOf[uid]; bool& custom = customOf[uid];
        {
            ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Ανά"); ImGui::SameLine();
            const char* pn[] = { "Ημέρα", "Εβδομάδα", "Μήνα" };
            for (int k = 0; k < 3; k++) {
                if (k) ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, period == k + 0 ? ImVec4(0.24f, 0.55f, 0.75f, 1.0f) : ImVec4(0.16f, 0.18f, 0.24f, 1.0f));
                if (ImGui::Button(pn[k], ImVec2(90, 0))) period = k;
                ImGui::PopStyleColor();
            }
            ImGui::SameLine(0, 24);
            (void)custom;
            if (DrawDateRange(("lrange" + std::to_string(uid)).c_str(), PS.from, PS.to, true)) { PS.shares.g.pager.Reset(); PS.owed.Reset(); }
        }
        DataConn::PaymentFilter f; f.userId = uid; f.joint = 1; f.fromDate = PS.from; f.toDate = PS.to;

        // totals of his joint shares in the range
        struct Head { DataConn::MoneyTotals t; std::vector<DataConn::GroupedTotals> days; };
        static std::map<int, Cached<Head>> heads;
        const Head& hd = heads[uid].get(PayFilterKey(f), [&] {
            Head h; h.t = g_app.conn->paymentTotals(f); h.days = g_app.conn->paymentTotalsBy(DataConn::PayGroup::Day, f); return h; });
        char buf[48];
        if (ImGui::BeginTable("ledgerstats", 3, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableNextRow();
            struct Tile { const char* label; double v; ImVec4 col; };
            Tile tiles[3] = { {"Χρεώθηκαν (μερίδια)", hd.t.dueAll, ImVec4(0.85f,0.88f,0.95f,1)}, {"Εισπράξεις", hd.t.collected, kColIn}, {"Οφειλές", hd.t.owedIn, kColOwed} };
            for (int k = 0; k < 3; k++) {
                ImGui::TableNextColumn(); ImGui::PushID(k);
                std::snprintf(buf, sizeof(buf), "%s", Eur(tiles[k].v).c_str());
                StatTile(tiles[k].label, buf, tiles[k].col, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 72));
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        // per day / week / month (newest first, paged)
        {
            struct Row { std::string key, label; double due = 0, paid = 0, owed = 0; long long n = 0; };
            std::map<std::string, Row, std::greater<std::string>> by;
            for (auto& d : hd.days) {
                std::string k = period == 0 ? d.key : period == 1 ? WeekStartIso(d.key) : d.key.substr(0, 7);
                Row& r = by[k]; r.key = k;
                r.due = FromCents(ToCents(r.due) + ToCents(d.t.dueAll)); r.paid = FromCents(ToCents(r.paid) + ToCents(d.t.collected));
                r.owed = FromCents(ToCents(r.owed) + ToCents(d.t.owedIn)); r.n += d.t.count;
            }
            std::vector<Row> rows; for (auto& [k, r] : by) rows.push_back(r);
            SectionTitle(period == 0 ? "Ανά ημέρα" : period == 1 ? "Ανά εβδομάδα" : "Ανά μήνα");
            if (rows.empty()) ImGui::TextDisabled("Κανένα κοινόχρηστο σε αυτό το διάστημα.");
            else {
                static const ListColDef cols[5] = { LC("Περίοδος"), LC("Χρεώθηκαν"), LC("Εισπράξεις"), LC("Οφειλές"), LC("Χρεώσεις") };
                static std::map<int, ListView> gs; ListView& g = gs[uid * 4 + period];
                auto label = [&](const Row& x) -> std::string {
                    if (period == 2) return std::string(kMonths[(std::atoi(x.key.substr(5, 2).c_str()) + 11) % 12]) + " " + x.key.substr(0, 4);
                    if (period == 1) return "εβδ. από " + DateGr(x.key);
                    return DateGr(x.key); };
                auto text = [&](const Row& x, int c) -> std::string {
                    switch (c) { case 0: return x.key; case 1: return Eur(x.due); case 2: return Eur(x.paid); case 3: return Eur(x.owed); default: return std::to_string(x.n); } };
                auto cell = [&](const Row& x, int c) {
                    switch (c) {
                        case 0: CellText(label(x).c_str()); break;
                        case 1: ImGui::Text("%s", Eur(x.due).c_str()); break;
                        case 2: ImGui::TextColored(kColIn, "%s", Eur(x.paid).c_str()); break;
                        case 3: ImGui::TextColored(x.owed > 0.005 ? kColOwed : kColMuted, "%s", Eur(x.owed).c_str()); break;
                        default: ImGui::Text("%lld", x.n); } };
                auto text_num_ledgerper = [&](const Row& x, int c) -> double {
                    switch (c) { case 0: return std::nan(""); case 1: return (double)(x.due); case 2: return (double)(x.paid); case 3: return (double)(x.owed); default: return std::nan(""); }  return std::nan(""); };
                g.Numbers({ {1, LN_MONEY, true}, {2, LN_MONEY, false}, {3, LN_MONEY, false} });
                DrawMiniListN("ledgerper", g, cols, 5, rows, text, cell, [](const Row&) {}, text_num_ledgerper);
            }
        }

        // his parts: what is still open (from him or from us), then the whole history
        SectionTitle("Τρέχοντα μερίδια (εκκρεμή)");
        static std::map<int, ListModel<JointShare>> ledOpen, ledHist;
        DrawSharesTable(("ledopen" + std::to_string(uid)).c_str(), ledOpen[uid], uid, -1, PS.from, PS.to, true, 200.0f);
        SectionTitle("Ιστορικό μεριδίων");
        DrawSharesTable(("ledhist" + std::to_string(uid)).c_str(), ledHist[uid], uid, -1, PS.from, PS.to, false, 260.0f);
        ImGui::End();

        if (!open) g_ledgerUserIds.erase(std::remove(g_ledgerUserIds.begin(), g_ledgerUserIds.end(), uid), g_ledgerUserIds.end());
    }
}


// What residents owe today, from which month and towards what. Not our money, except our fees.
static int g_mgSel = -1;                  // the building open on the right

// =====================================================================================================
// ΔΙΑΧΕΙΡΙΣΗ: the buildings we manage as their διαχειριστής (added here on purpose). Only these have κοινόχρηστα:
// a total (one of our services, or an external job / expense such as ΔΕΗ or the antenna) split by hand into the
// apartments, each resident paying his share with a receipt, and what the job costs paid to whoever did it, now or
// later. Each building keeps its own fund: collected from residents − paid for the building. It may go negative.
// =====================================================================================================
static int g_mgTab = -1;                  // a tab to bring forward once (0 fund, 1 charges, 2 residents, 3 expenses, 4 apartments)

struct BuildingFund { int ops = 0, open = 0; double charged = 0, collected = 0, cost = 0, costPaid = 0; };
static const std::map<int, BuildingFund>& BuildingFunds() {
    static Cached<std::map<int, BuildingFund>> c;
    return c.get("", [] {
        std::map<int, BuildingFund> by;
        std::map<int, int> opBuilding;
        for (auto& o : g_app.conn->getJointOps(-1, 0, 1000000)) {
            if (o.building_id <= 0 || o.kind == "fee") continue;          // our management fee is ours, not the building's
            opBuilding[o.id] = o.building_id;
            BuildingFund& f = by[o.building_id];
            f.ops++; if (ToCents(o.paid) < ToCents(o.total)) f.open++;
            f.charged = FromCents(ToCents(f.charged) + ToCents(o.total));
            f.collected = FromCents(ToCents(f.collected) + ToCents(std::min(o.paid, o.total)));
        }
        for (auto& j : g_app.conn->partnerJobs(0, "", "", {{0, false}}, 0, 1000000, 2)) {       // the costs of the joint charges
            auto it = opBuilding.find(j.jointOpId);
            if (it == opBuilding.end()) continue;
            BuildingFund& f = by[it->second];
            f.cost = FromCents(ToCents(f.cost) + ToCents(j.amount));
            f.costPaid = FromCents(ToCents(f.costPaid) + ToCents(j.paid));
        }
        return by; });
}

static void DrawFundTiles(const BuildingFund& f) {
    double owe = MoneySub(f.charged, f.collected), toPay = MoneySub(f.cost, f.costPaid), held = MoneySub(f.collected, f.costPaid);
    if (ImGui::BeginTable("fundtiles", 3, ImGuiTableFlags_SizingStretchSame)) {
        auto tile = [](const char* l, double v, ImVec4 c, const std::string& sub, const char* tip) {
            ImGui::TableNextColumn(); StatTile(l, Eur(v), c, sub.c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 128));
            if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        };
        ImGui::TableNextRow();
        tile("Αποθεματικό κτιρίου (κρατάμε τώρα)", held, held >= 0 ? kColIn : kColOut, "εισπράχθηκαν − πληρώθηκαν",
             "Ό,τι κρατάμε για την πολυκατοικία: όσα μαζέψαμε από τους ενοίκους μείον όσα πληρώσαμε για το κτίριο.\nΑρνητικό = πληρώσαμε πρώτα, μένει να μαζέψουμε.");
        tile("Χρωστάνε οι ένοικοι", owe, owe > 0.005 ? kColOwed : kColMuted, "από " + Eur(f.charged) + " που χρεώθηκαν", nullptr);
        tile("Μένει να πληρώσουμε", toPay, toPay > 0.005 ? kColWeOwe : kColMuted, "από " + Eur(f.cost) + " έξοδα", nullptr);
        ImGui::TableNextRow();
        tile("Χρεώθηκαν στους ενοίκους", f.charged, ImVec4(0.95f, 0.75f, 0.45f, 1), std::to_string(f.ops) + " κοινόχρηστα · " + std::to_string(f.open) + " ανοιχτά", nullptr);
        tile("Εισπράχθηκαν", f.collected, kColIn, "", nullptr);
        tile("Πληρώθηκαν για το κτίριο", f.costPaid, kColOut, "", nullptr);
        ImGui::EndTable();
    }
}

// Who owes what in this building: one line per APARTMENT (it is the apartment that owes, whoever lived there when it was
// charged), plus one for what was charged to the building as a whole. «Είσπραξη»: the apartment pays back, oldest first.
static void DrawManagedResidents(int buildingId) {
    struct R { int apt = -1; std::string label, who; double charged = 0, paid = 0; int n = 0; };
    static Cached<std::vector<R>> rc;
    const auto& rows = rc.get(std::to_string(buildingId), [&] {
        std::vector<R> v;
        for (auto& a : g_app.conn->getApartmentsForBuilding(buildingId)) {
            R r; r.apt = a.id; r.label = a.label;
            for (auto& s : g_app.conn->pageShares(-1, a.id, "", "", false, {{0, false}}, 0, 100000)) {
                if (!s.included) continue;
                r.charged = FromCents(ToCents(r.charged) + ToCents(s.amount));
                r.paid = FromCents(ToCents(r.paid) + ToCents(std::min(s.paid, s.amount)));
                r.n++;
            }
            if (r.n > 0) v.push_back(r);
        }
        {   // months charged to the whole building as one: a row of their own, like one apartment that owes
            R w; w.label = "Αδιανέμητα";
            for (auto& b : g_app.conn->getMonthlyBills(buildingId, "")) {
                if (!b.whole) continue;
                for (auto& s : g_app.conn->getBillShares(b.id)) { w.charged = FromCents(ToCents(w.charged) + ToCents(s.amount)); w.paid = FromCents(ToCents(w.paid) + ToCents(std::min(s.paid, s.amount))); }
                w.n++;
            }
            if (w.n > 0) v.push_back(w);
        }
        std::sort(v.begin(), v.end(), [](const R& a, const R& b) { return MoneySub(a.charged, a.paid) > MoneySub(b.charged, b.paid); });
        return v; });
    static bool onlyOwing = true;
    ImGui::Checkbox("Μόνο όσα χρωστάνε", &onlyOwing);
    ImGui::SameLine(); ImGui::TextDisabled("· χρωστάει το διαμέρισμα, όποιος κι αν έμενε τότε · «Είσπραξη»: εξοφλεί τις παλαιότερες οφειλές πρώτα, και φαίνεται στο κοινόχρηστο του κάθε μήνα");
    std::vector<const R*> shown;
    for (auto& r : rows) if (!onlyOwing || ToCents(r.charged) > ToCents(r.paid)) shown.push_back(&r);
    if (shown.empty()) { ImGui::TextColored(kColIn, onlyOwing ? "Κανένα διαμέρισμα δεν χρωστάει." : "Κανένα κοινόχρηστο ακόμα."); return; }
    static ListView rg; static int rgB = -1; if (rgB != buildingId) { rgB = buildingId; rg = ListView{}; }
    static const ListColDef cols[] = { LC("Διαμέρισμα"), LC("Μερίδια"), LC("Χρεώθηκε"), LC("Πλήρωσε"), LC("Χρωστάει"), LCA };
    auto text = [](const R* const& r, int c) -> std::string { const double owe = MoneySub(r->charged, r->paid); switch (c) {
        case 0: return r->label; case 1: return std::to_string(r->n);
        case 2: return Eur(r->charged); case 3: return Eur(r->paid); case 4: return owe > 0.005 ? Eur(owe) : std::string(); default: return ""; } };
    auto num = [](const R* const& r, int c) -> double { const double owe = MoneySub(r->charged, r->paid); switch (c) {
        case 1: return (double)r->n; case 2: return r->charged; case 3: return r->paid; case 4: return owe > 0.005 ? owe : std::nan(""); default: return std::nan(""); } };
    rg.Numbers({ {1, LN_INT, false}, {2, LN_MONEY, true}, {3, LN_MONEY, false}, {4, LN_MONEY, false} });
    DrawMiniListN("mgmt_residents", rg, cols, 6, shown, text,
        [&](const R* const& r, int c) { const double owe = MoneySub(r->charged, r->paid);
            if (c == 3) ImGui::TextColored(kColIn, "%s", Eur(r->paid).c_str());
            else if (c == 4) { if (owe > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(owe).c_str()); else ImGui::TextDisabled("—"); }
            else if (c == 5) { if (owe > 0.005 && ImGui::SmallButton("Είσπραξη")) OpenRecordPaymentApartment(buildingId, r->apt); }
            else CellText(text(r, c).c_str()); },
        [](const R* const&) {}, num);
}

// What the building's κοινόχρηστα cost: whom we pay, what we already paid, what is left, with Πληρωμή.
static void DrawManagedExpenses(int buildingId) {
    static Cached<std::vector<DataConn::PartnerJob>> ec;
    const auto& all = ec.get(std::to_string(buildingId), [&] {
        std::set<int> ops; for (auto& o : g_app.conn->getJointOps(buildingId, 0, 1000000)) ops.insert(o.id);
        std::vector<DataConn::PartnerJob> v;
        for (auto& j : g_app.conn->partnerJobs(0, "", "", {{0, false}}, 0, 1000000, 2)) if (ops.count(j.jointOpId)) v.push_back(j);
        return v; });
    static bool onlyOwed = false;
    ImGui::Checkbox("Μόνο όσα μένει να πληρώσουμε", &onlyOwed);
    ImGui::SameLine(); ImGui::TextDisabled("· τα έξοδα κάθε κοινοχρήστου (συνεργάτης, ΔΕΗ, ...) - «Πληρωμή»: όλο ή μέρος");
    std::vector<const DataConn::PartnerJob*> shown;
    for (auto& j : all) if (!onlyOwed || j.balance > 0.005) shown.push_back(&j);
    static Pager pager; static int lastB = -1; if (lastB != buildingId) { lastB = buildingId; pager.Reset(); pager.pageSize = 20; }
    pager.total = (int)shown.size(); if (pager.offset >= pager.total) pager.Reset();
    if (shown.empty()) { ImGui::TextDisabled(onlyOwed ? "Δεν μένει τίποτα να πληρώσουμε." : "Κανένα έξοδο ακόμα."); return; }
    float h = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    static ListView xg; static int xgB = -1; if (xgB != buildingId) { xgB = buildingId; xg = ListView{}; }
    static const ListColDef cols[] = { LC("Ημ/νία"), LC("Κοινόχρηστο"), LC("Σε ποιον"), LC("Κόστος"), LC("Πληρώσαμε"), LC("Μένει"), LC("Κατάσταση"), LCA };
    using PJ = DataConn::PartnerJob;
    auto text = [](const PJ* const& j, int c) -> std::string { switch (c) {
        case 0: return DateGr(j->date); case 1: return j->jointLabel.empty() ? j->service : j->jointLabel; case 2: return j->partner_id > 0 ? j->partner : std::string("χωρίς συνεργάτη");
        case 3: return Eur(j->amount); case 4: return j->paid > 0.005 ? Eur(j->paid) : std::string(); case 5: return j->balance > 0.005 ? Eur(j->balance) : std::string();
        case 6: return j->paid + 0.005 >= j->amount ? std::string("πληρώθηκε") : j->paid > 0.005 ? std::string("μέρος") : std::string("απλήρωτο"); default: return ""; } };
    auto text_num_mgmt_expenses = [&](const PJ* const& j, int c) -> double { switch (c) {
        case 0: return std::nan(""); case 1: return std::nan(""); case 2: return std::nan("");
        case 3: return (double)(j->amount); case 4: return (j->paid > 0.005) ? ((double)(j->paid)) : (std::nan("")); case 5: return (j->balance > 0.005) ? ((double)(j->balance)) : (std::nan(""));
        case 6: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
    xg.Numbers({ {3, LN_MONEY, true}, {4, LN_MONEY, false}, {5, LN_MONEY, false} });
    DrawMiniListN("mgmt_expenses", xg, cols, 8, shown, text,
        [&](const PJ* const& j, int c) {
            if (c == 1) { if (LinkCell(text(j, 1))) OpenJointView(j->jointOpId); }
            else if (c == 2) { if (j->partner_id > 0) { if (LinkCell(j->partner)) OpenPartnerProfile(j->partner_id); } else ImGui::TextDisabled("χωρίς συνεργάτη"); }
            else if (c == 4) { if (j->paid > 0.005) ImGui::TextColored(kColOut, "%s", Eur(j->paid).c_str()); else ImGui::TextDisabled("—"); }
            else if (c == 5) { if (j->balance > 0.005) ImGui::TextColored(kColWeOwe, "%s", Eur(j->balance).c_str()); else ImGui::TextDisabled("—"); }
            else if (c == 6) PayBadge(j->amount, j->paid);
            else if (c == 7) { if (j->balance > 0.005 && ImGui::SmallButton("Πληρωμή")) OpenPayOut(*j); }
            else CellText(text(j, c).c_str()); },
        [](const PJ* const& j) { OpenJointView(j->jointOpId); }, text_num_mgmt_expenses);
}

// ---- Αποθεματικό πολυκατοικίας: the balance, what moves it, and the statement ----
static const char* kContributionLabel = "Εισφορά ταμείου";
static int ContributionServiceId() {
    static int sid = -1;
    if (sid > 0) return sid;
    for (auto& j : g_app.conn->getJointCatalog(true)) if (j.service.label == kContributionLabel) { sid = j.service.id; return sid; }
    Service s; s.label = kContributionLabel; s.extra_notes = "Χρήματα των ενοίκων στο αποθεματικό της πολυκατοικίας (όχι έσοδο μας).";
    int jid = g_app.conn->addJointService(s, "equal");
    if (jid > 0) sid = g_app.conn->getJointServiceById(jid).service.id;
    return sid;
}
static const char* FundKindLabel(const std::string& k) {
    if (k == "contribution") return "Εισφορά";
    if (k == "collection") return "Πληρωμή μεριδίου";
    if (k == "expense") return "Έξοδο";
    if (k == "our_bill") return "Υπηρεσία μας";
    if (k == "opening") return "Αρχικό υπόλοιπο";
    return "Διόρθωση";
}

// =====================================================================================================
// Building management, one building: the split editor, the fund, apartments & residents, a resident's card,
// the expense history, and our management fee.
// =====================================================================================================
static const char* kFeeLabel = "Αμοιβή διαχείρισης";
static int FeeServiceId() {
    static int sid = -1;
    if (sid > 0) return sid;
    for (auto& j : g_app.conn->getJointCatalog(true)) if (j.service.label == kFeeLabel) { sid = j.service.id; return sid; }
    Service s; s.label = kFeeLabel; s.extra_notes = "Η αμοιβή μας για τη διαχείριση πολυκατοικίας: έσοδο μας, όχι χρήματα του αποθεματικού.";
    int jid = g_app.conn->addJointService(s, "equal");
    if (jid > 0) sid = g_app.conn->getJointServiceById(jid).service.id;
    return sid;
}

// One split of an amount over the building's residents: who takes part, how much each, who pays it right now.
struct Distribution { std::map<int, bool> in; std::map<int, double> amt, payNow; ReceiptForm rf; };
static void SplitEqually(int bid, double total, Distribution& d) {
    auto residents = g_app.conn->getBuildingResidents(bid);
    int nIn = 0; for (auto& u : residents) if (!d.in.count(u.id) || d.in[u.id]) nIn++;
    if (nIn == 0) return;
    long long each = ToCents(total) / nIn, rest = ToCents(total) - each * nIn; int k = 0;
    for (auto& u : residents) { bool on = !d.in.count(u.id) || d.in[u.id]; d.in[u.id] = on; d.amt[u.id] = on ? FromCents(each + (k < rest ? 1 : 0)) : 0; if (on) k++; }
}
// One split of an amount over the building's residents: who takes part, his share, what he pays now (with his own
// receipt) and so what he still owes. This is the ONLY way a resident comes to owe anything.
// payable = false: only whose part it is (an expense, for information): no payments, no receipts, nobody owes.
static long long DrawDistribution(const char* id, int bid, double total, Distribution& d, bool& ok, bool payable = true) {
    ImGui::PushID(id);
    auto residents = g_app.conn->getBuildingResidents(bid);
    for (auto& u : residents) if (!d.in.count(u.id)) { d.in[u.id] = true; d.amt[u.id] = 0; d.payNow[u.id] = 0; }
    if (ImGui::SmallButton("Ίσα στους επιλεγμένους")) SplitEqually(bid, total, d);
    if (payable) {
        ImGui::SameLine(); if (ImGui::SmallButton("Πληρώνουν όλοι τώρα")) for (auto& u : residents) if (d.in[u.id]) d.payNow[u.id] = d.amt[u.id];
        ImGui::SameLine(); if (ImGui::SmallButton("Κανείς δεν πληρώνει τώρα")) for (auto& u : residents) d.payNow[u.id] = 0;
    } else for (auto& u : residents) d.payNow[u.id] = 0;
    ImGui::SameLine(); if (ImGui::SmallButton("Όλοι")) for (auto& u : residents) d.in[u.id] = true;
    ImGui::SameLine(); if (ImGui::SmallButton("Κανείς")) for (auto& u : residents) { d.in[u.id] = false; d.amt[u.id] = 0; d.payNow[u.id] = 0; }
    long long sum = 0, payingSum = 0, owesSum = 0; int paying = 0;
    if (residents.empty()) ImGui::TextColored(kColOwed, "Η πολυκατοικία δεν έχει ενοίκους (Διαμερίσματα & ένοικοι).");
    else {
        // the shares, on the list module (sort, filter, Excel); the sums below go over every resident, not only the page
        static const ListColDef cols[] = { LCA, LC("Διαμ."), LC("Ένοικος"), LC("Μερίδιο (€)"), LC("Πληρώνει τώρα (€)"), LC("Οφείλει") };
        static std::map<std::string, ListView> views; ListView& g = views[std::string(id) + (payable ? "_pay" : "_info")];
        auto owesOf = [&](int uid) { return payable ? MoneySub(d.amt[uid], d.payNow[uid]) : 0.0; };
        auto text = [&](const auto& u, int c) -> std::string {
            switch (c) { case 0: return d.in[u.id] ? "1" : "0"; case 1: return u.apartment; case 2: return u.full_name; case 3: return Eur(d.amt[u.id]);
                         case 4: return Eur(d.payNow[u.id]); case 5: { double o = owesOf(u.id); return d.in[u.id] && o > 0.005 ? Eur(o) : std::string(); } }
            return std::string(); };
        auto cell = [&](const auto& u, int c) {
            ImGui::PushID(u.id); const bool on = d.in[u.id];
            switch (c) {
            case 0: { bool v = on; if (ImGui::Checkbox("##in", &v)) { d.in[u.id] = v; if (!v) { d.amt[u.id] = 0; d.payNow[u.id] = 0; } } break; }
            case 1: CellText(u.apartment.c_str()); break;
            case 2: if (on) CellText(u.full_name.c_str()); else ImGui::TextDisabled("%s (εξαιρείται)", u.full_name.c_str()); break;
            case 3: ImGui::BeginDisabled(!on); ImGui::SetNextItemWidth(110); InputMoney("##a", &d.amt[u.id]); ImGui::EndDisabled(); break;
            case 4: ImGui::BeginDisabled(!on); ImGui::SetNextItemWidth(125); InputMoney("##p", &d.payNow[u.id]); ImGui::EndDisabled();
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip((kReceipts ? "Όσα δίνει τώρα (όλο, μέρος ή 0): πληρωμή + απόδειξη στο όνομά του. Τα υπόλοιπα τα οφείλει." : "Όσα δίνει τώρα (όλο, μέρος ή 0): πληρωμή στο όνομά του. Τα υπόλοιπα τα οφείλει."));
                    break;
            case 5: { double o = owesOf(u.id); if (on && o > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(o).c_str()); else ImGui::TextDisabled("—"); break; }
            }
            ImGui::PopID(); };
        DrawMiniList("dist", g, cols, payable ? 6 : 4, residents, text, cell, [](const auto&) {});
        for (auto& u : residents) {
            if (d.amt[u.id] < 0) d.amt[u.id] = 0;
            d.payNow[u.id] = payable ? std::max(0.0, std::min(d.payNow[u.id], d.amt[u.id])) : 0.0;
            const double owes = owesOf(u.id);
            if (d.in[u.id]) { sum += ToCents(d.amt[u.id]); if (ToCents(d.payNow[u.id]) > 0) { paying++; payingSum += ToCents(d.payNow[u.id]); } owesSum += ToCents(owes); }
        }
    }
    ok = sum == ToCents(total) && sum > 0;
    if (sum != ToCents(total)) ImGui::TextColored(kColOut, "Τα μερίδια κάνουν %s · το σύνολο είναι %s · διαφορά %s", Eur(FromCents(sum)).c_str(), Eur(total).c_str(),
                                                   Eur(FromCents(ToCents(total) - sum)).c_str());
    else if (sum > 0 && !payable) ImGui::TextColored(kColIn, "Τα μερίδια κάνουν το σύνολο");
    else if (sum > 0) ImGui::TextColored(kColIn, "Τα μερίδια κάνουν το σύνολο · πληρώνονται τώρα %s · μένουν οφειλές %s", Eur(FromCents(payingSum)).c_str(), Eur(FromCents(owesSum)).c_str());
    if (paying > 0) { ok = DrawReceiptForm("distrc", d.rf, FromCents(payingSum), paying, true) && ok; d.rf.issue = true; }   // every resident who pays gets his receipt
    ImGui::PopID();
    return sum;
}
// The residents' shares of a distribution: each pays what he pays now (his receipt), the rest he owes.
static int ChargeDistribution(int bid, const std::string& kind, const std::string& label, const std::string& note, const std::string& date,
                              double total, const Distribution& d, std::string& err) {
    int sid = kind == "contribution" ? ContributionServiceId() : kind == "fee" ? FeeServiceId() : GenericJointServiceId();
    JointOp op; op.building_id = bid; op.source_type = "service"; op.source_id = sid; op.kind = kind; op.label = label; op.note = note; op.op_date = date; op.total = total;
    std::vector<JointShare> shares; bool anyPaid = false;
    for (auto& u : g_app.conn->getBuildingResidents(bid)) {
        auto i = d.in.find(u.id); auto a = d.amt.find(u.id); auto p = d.payNow.find(u.id);
        if (i != d.in.end() && i->second && a != d.amt.end() && ToCents(a->second) > 0) {
            JointShare s; s.apartment_id = u.apartment_id; s.user_id = u.id; s.amount = a->second;
            if (p != d.payNow.end() && ToCents(p->second) > 0) { s.paid = std::min(p->second, a->second); anyPaid = true; }
            shares.push_back(s);
        }
    }
    Receipt rc = ReceiptFromForm(d.rf, -1);
    int id = g_app.conn->chargeJoint(op, {{sid, total}}, shares, 0, -1, -1, (anyPaid && d.rf.issue) ? &rc : nullptr);
    if (id <= 0) err = g_app.conn->takeLastError();
    return id;
}
// What residents of a building owe NOW, per apartment and per resident (current stays; their old client record too).
struct AptOwing { double owed = 0; };
static double ResidentOwesInApartment(int aptId, const std::vector<int>& userIds) {
    long long c = 0;
    for (auto& s : g_app.conn->pageShares(-1, aptId, "", "", true, {{0, false}}, 0, 100000)) {
        if (!s.included || std::find(userIds.begin(), userIds.end(), s.user_id) == userIds.end()) continue;
        c += std::max(0LL, ToCents(s.amount) - ToCents(std::min(s.paid, s.amount)));
    }
    return FromCents(c);
}

static int g_expenseOpen = 0;                     // an action to bring forward as a tab (>0 expense move, <0 -κοινόχρηστο), 0 = none
void OpenMgmtAction(int bid, int key) { g_mgSel = bid; g_expenseOpen = key; GoToPage(PAGE_JOINT); }
// Διαχείριση, on one managed building
void OpenManagedBuilding(int bid) { g_mgSel = bid; GoToPage(PAGE_JOINT); }
void OpenManagedBuildingTab(int bid, int tab) { g_mgSel = bid; g_mgTab = tab; GoToPage(PAGE_JOINT); }
void DrawCommonShortcutsPage();
// a resident's card (the window over every page)
void OpenResidentCard(int uid) { g_resCardUser = uid; }
void OpenResidentLedger(int uid) {
    if (uid < 0) return;
    if (std::find(g_ledgerUserIds.begin(), g_ledgerUserIds.end(), uid) == g_ledgerUserIds.end()) g_ledgerUserIds.push_back(uid);
}
static std::vector<int> g_expenseTabs;            // expense moves open as tabs in the building window

// One action on a building's fund, aggregated from its moves: a funding (all its residents' payments together), an
// expense (what it cost, plus what came back from its split), an opening balance, a correction, our bill paid from it.
struct FundAction {
    int opId = -1, moveId = -1;
    bool toUs = false;                        // our management fee: shown with the fund's actions, but its money is ours
    std::string date, label, note, kindLabel;
    bool isOut = false;
    double in = 0, out = 0, balance = 0;      // what it moved in / out of the fund, the fund after it
    double charged = 0, collected = 0;        // what residents were charged for it and paid so far (the completion bar)
};
static const std::vector<FundAction>& FundActions(int bid) {
    static std::map<int, Cached<std::vector<FundAction>>> cache;
    return cache[bid].get("", [&] {
        std::vector<FundAction> acts;
        std::map<int, size_t> byOp;
        std::map<int, JointOp> ops;
        for (auto& o : g_app.conn->getJointOps(bid, 0, 1000000)) ops[o.id] = o;
        auto opGroup = [&](int opId, const std::string& date) -> FundAction& {
            auto it = byOp.find(opId);
            if (it != byOp.end()) return acts[it->second];
            FundAction a; a.opId = opId;
            auto o = ops.find(opId);
            if (o != ops.end()) {
                a.date = o->second.op_date; a.label = o->second.label; a.note = o->second.note;
                a.kindLabel = o->second.kind == "contribution" ? "Χρηματοδότηση" : o->second.kind == "recharge" ? "Έξοδο" : o->second.kind == "fee" ? "Αμοιβή διαχείρισης" : "Κοινόχρηστο";
                a.toUs = o->second.kind == "fee";
                a.charged = o->second.total; a.collected = std::min(o->second.paid, o->second.total);
            } else { a.date = date; a.kindLabel = "Κοινόχρηστο"; }
            byOp[opId] = acts.size(); acts.push_back(a);
            return acts.back();
        };
        auto moves = g_app.conn->pageFundMoves(bid, 0, 1000000);
        for (auto it = moves.rbegin(); it != moves.rend(); ++it) {          // oldest first
            const auto& m = *it;
            if (m.direction == "out" && m.kind == "expense") {
                if (m.joint_op_id > 0) {                                     // an expense with its split (or an old κοινόχρηστο's cost)
                    FundAction& a = opGroup(m.joint_op_id, m.date);
                    a.out = FromCents(ToCents(a.out) + ToCents(m.amount)); a.isOut = true; a.moveId = m.id; a.kindLabel = "Έξοδο";
                    if (a.label.empty()) a.label = m.description;
                    if (a.note.empty()) a.note = m.note;
                    if (m.date < a.date || a.date.empty()) a.date = m.date;
                } else {
                    FundAction a; a.moveId = m.id; a.date = m.date; a.label = m.description; a.note = m.note; a.kindLabel = "Έξοδο"; a.isOut = true; a.out = m.amount;
                    acts.push_back(a);
                }
            } else if (m.joint_op_id > 0) {                                  // residents' money on a funding / a split (and corrections of it)
                FundAction& a = opGroup(m.joint_op_id, m.date);
                if (m.direction == "in") a.in = FromCents(ToCents(a.in) + ToCents(m.amount)); else a.out = FromCents(ToCents(a.out) + ToCents(m.amount));
            } else {
                FundAction a; a.date = m.date; a.note = m.note; a.isOut = m.direction == "out";
                a.kindLabel = FundKindLabel(m.kind);
                a.label = m.kind == "our_bill" ? "Υπηρεσία μας: " + m.description : m.description;
                if (m.kind == "our_bill") a.moveId = m.id;
                if (a.isOut) a.out = m.amount; else a.in = m.amount;
                acts.push_back(a);
            }
        }
        for (auto& [id, o] : ops) if (!byOp.count(id) && (o.kind == "contribution" || o.kind == "recharge" || o.kind == "fee")) opGroup(id, o.op_date);   // incl. nobody paid yet
        std::stable_sort(acts.begin(), acts.end(), [](const FundAction& x, const FundAction& y) { return x.date < y.date; });
        long long run = 0;
        for (auto& a : acts) { run += ToCents(a.in) - ToCents(a.out); a.balance = FromCents(run); }
        return acts; });
}

// (what apartments owe in the active month is owed to the month, whoever paid its lines: it becomes a debt to the fund when it closes)
static double FundUsedBy(const DataConn::MonthlyBill& b) { return b.status == "open" ? b.from_fund : b.covered; }
static void DrawFundTab(int bid, int mode) {
    std::string today = CurrentDateString();
    static Cached<std::pair<double, DataConn::FundTotals>> bc;
    const auto& bt = bc.get(std::to_string(bid), [&] { return std::make_pair(g_app.conn->getFundBalance(bid), g_app.conn->getFundTotals(bid)); });
    const double bal = bt.first;
    int cid = BuildingClientId(bid);
    static Cached<std::vector<Payment>> obc;
    const auto& ourOpen = obc.get(std::to_string(cid), [&] { return cid > 0 ? g_app.conn->getOpenCharges(cid) : std::vector<Payment>{}; });
    double ourOpenSum = 0; for (auto& p : ourOpen) ourOpenSum = FromCents(ToCents(ourOpenSum) + ToCents(p.balance));

    // ---- what a manager does
    if (mode == 0) {
    if (ImGui::Button("Ενημέρωση Αποθεματικού")) ImGui::OpenPopup("Διόρθωση αποθεματικού");


    // funding the fund / our management fee: a total split over the residents; each pays now what he pays, owes the rest
    auto splitDialog = [&](const char* title, const char* kind, const char* defLabel) {
        ImGui::SetNextWindowSize(ImVec2(720, 0), ImGuiCond_Appearing);
        if (!BeginModalFit(title, nullptr, ImGuiWindowFlags_None)) return;
        const bool fee = std::string(kind) == "fee";
        struct S { double total = 0; std::string date, err; TextBuf label; char note[400] = ""; Distribution d; };
        static std::map<std::string, S> states; S& s = states[title];
        if (ImGui::IsWindowAppearing()) { s = S{}; s.date = today; s.label.set(defLabel); }
        if (fee) ImGui::TextColored(ImVec4(0.55f, 0.65f, 1.0f, 1), "Η αμοιβή μας: ό,τι πληρώνουν και ό,τι χρωστάνε είναι ΔΙΚΟ ΜΑΣ, όχι του αποθεματικού του κτιρίου.");
        else ImGui::TextDisabled("Ό,τι πληρώνουν τώρα μπαίνει στο αποθεματικό· ό,τι μένει το χρωστάνε στο αποθεματικό.");
        ImGui::SetNextItemWidth(380); UiInputText("Αιτία", s.label.data, sizeof(s.label.data));
        ImGui::SetNextItemWidth(160); if (InputMoney("Σύνολο (€)", &s.total)) SplitEqually(bid, s.total, s.d);
        ImGui::SameLine(); ImGui::AlignTextToFramePadding(); CellText("  Ημερομηνία:"); ImGui::SameLine(); DatePicker("dlgdate", s.date, ImVec2(0, 1));
        UiInputTextMultiline("Σχόλιο", s.note, sizeof(s.note), ImVec2(380, 40));
        SectionTitle("Ποιος πληρώνει τι");
        bool ok = true; DrawDistribution("dd", bid, s.total, s.d, ok);
        if (!s.err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(s.err).c_str());
        ImGui::BeginDisabled(ToCents(s.total) <= 0 || s.label.str().empty() || !ok);
        if (FormButton("Καταχώριση", ImVec2(160, 0))) { if (ChargeDistribution(bid, kind, s.label.str(), s.note, s.date, s.total, s.d, s.err) > 0) ImGui::CloseCurrentPopup(); }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    };
    splitDialog("Χρηματοδότηση αποθεματικού", "contribution", "Εισφορά αποθεματικού");

    // an expense of the building: charged and paid from the fund at once, all of it - even when that takes the fund
    // below zero. Its distribution over the residents is recorded with it so they can be managed better (who had how
    // much of it); it never makes anybody owe. Only fundings do.
    ImGui::SetNextWindowSize(ImVec2(720, 0), ImGuiCond_Appearing);
    if (BeginModalFit("Έξοδο της πολυκατοικίας", nullptr, ImGuiWindowFlags_None)) {
        static double total = 0, lastTotal = -1; static std::string date, err; static TextBuf label; static char note[400] = ""; static Distribution d;
        if (ImGui::IsWindowAppearing()) { total = 0; lastTotal = -1; date = today; err.clear(); label.set(""); note[0] = 0; d = Distribution{}; }
        ImGui::SetNextItemWidth(380); UiInputTextWithHint("Αιτία", "π.χ. ΔΕΗ κοινοχρήστων, συντήρηση ανελκυστήρα", label.data, sizeof(label.data));
        ImGui::SetNextItemWidth(160); InputMoney("Σύνολο (€)", &total);
        ImGui::SameLine(); ImGui::AlignTextToFramePadding(); CellText("  Ημερομηνία:"); ImGui::SameLine(); DatePicker("exdate", date, ImVec2(0, 1));
        UiInputTextMultiline("Σχόλιο", note, sizeof(note), ImVec2(380, 40));
        const long long totC = std::max(0LL, ToCents(total)), balC = ToCents(bal);
        if (ToCents(total) != ToCents(lastTotal)) { SplitEqually(bid, total, d); lastTotal = total; }
        SectionTitle("Κατανομή στους ενοίκους");
        ImGui::TextDisabled("Πόσο αναλογεί σε κάθε ένοικο, για την ανάλυση ανά ένοικο. Το έξοδο πληρώνεται όλο από το αποθεματικό τώρα.");
        bool ok = true;
        if (totC > 0) DrawDistribution("exd", bid, total, d, ok, false);
        const double after = FromCents(balC - totC);
        ImGui::Text("Αποθεματικό τώρα %s → μετά ", Eur(bal).c_str()); ImGui::SameLine(0, 0); ImGui::TextColored(after >= 0 ? kColIn : kColOut, "%s", Eur(after).c_str());
        if (after < 0) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.35f, 1), "(το αποθεματικό γίνεται αρνητικό)"); }
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
        ImGui::BeginDisabled(totC <= 0 || label.str().empty() || !ok);
        if (FormButton("Καταχώριση εξόδου", ImVec2(170, 0))) {
            std::vector<JointShare> shares;
            for (auto& u : g_app.conn->getBuildingResidents(bid))
                if (d.in[u.id] && ToCents(d.amt[u.id]) > 0) { JointShare s; s.apartment_id = u.apartment_id; s.user_id = u.id; s.amount = d.amt[u.id]; shares.push_back(s); }
            if (g_app.conn->fundExpenseShared(bid, total, date, label.str(), note, shares) > 0) { err.clear(); ImGui::CloseCurrentPopup(); }
            else err = g_app.conn->takeLastError();
        }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    // one of OUR bills to the building passes through the fund (paid from it), optionally split over the residents
    ImGui::SetNextWindowSize(ImVec2(640, 0), ImGuiCond_Appearing);
    if (BeginModalFit("Πέρασμα χρέωσής μας στο αποθεματικό", nullptr, ImGuiWindowFlags_None)) {
        static int bill = -1; static double amount = 0; static std::string date, err; static bool split = false; static Distribution d;
        if (ImGui::IsWindowAppearing()) { bill = -1; amount = 0; date = today; split = false; d = Distribution{}; err.clear(); }
        ImGui::TextDisabled("Η χρέωση μένει στα δικά μας βιβλία (έσοδο μας). Εδώ καταγράφεται ως έξοδο του αποθεματικού.");
        for (auto& p : ourOpen) {
            ImGui::PushID(p.id);
            std::string l = DateGr(p.year, p.month, p.day) + "  ·  " + ChargeLabel(p) + "  ·  μένουν " + Eur(p.balance);
            if (ImGui::RadioButton(l.c_str(), bill == p.id)) { bill = p.id; amount = p.balance; }
            ImGui::PopID();
        }
        double left = 0; std::string what; for (auto& p : ourOpen) if (p.id == bill) { left = p.balance; what = ChargeLabel(p); }
        bool ok = true;
        if (bill > 0) {
            ImGui::SetNextItemWidth(160); InputMoney("Ποσό (€)", &amount); ImGui::SameLine(); ImGui::TextDisabled("έως %s", Eur(left).c_str());
            ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία:"); ImGui::SameLine(); DatePicker("fbdate", date, ImVec2(0, 1));
            ImGui::Text("Αποθεματικό τώρα %s → μετά %s", Eur(bal).c_str(), Eur(MoneySub(bal, amount)).c_str());
        }
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
        ImGui::BeginDisabled(bill <= 0 || ToCents(amount) <= 0 || ToCents(amount) > ToCents(left) || !ok);
        if (ImGui::Button("Πέρασμα στο αποθεματικό", ImVec2(180, 0))) {
            int opId = split ? ChargeDistribution(bid, "recharge", "Υπηρεσία μας: " + what, "", date, amount, d, err) : -1;
            if (!split || opId > 0) {
                if (g_app.conn->fundPayOurBill(bid, bill, amount, date) > 0) { err.clear(); ImGui::CloseCurrentPopup(); }
                else err = g_app.conn->takeLastError();
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    if (BeginModalFit("Διόρθωση αποθεματικού", nullptr, ImGuiWindowFlags_None)) {
        // plain: money in or out of the fund, how much, why. (The very first entry of a fund is its opening balance.)
        static int sign = 0; static double amount = 0; static std::string date; static TextBuf desc; static std::string err;
        if (ImGui::IsWindowAppearing()) { sign = 0; amount = 0; date = today; desc.set(""); err.clear(); }
        const bool first = g_app.conn->pageFundMoves(bid, 0, 1).empty();
        ImGui::TextDisabled("Αποθεματικό τώρα: %s", Eur(bal).c_str());
        ImGui::RadioButton("Προσθήκη χρημάτων", &sign, 0); ImGui::SameLine(); ImGui::RadioButton("Αφαίρεση χρημάτων", &sign, 1);
        ImGui::SetNextItemWidth(160); InputMoney("Ποσό (€)", &amount);
        ImGui::SetNextItemWidth(400); UiInputTextWithHint("Αιτία (προαιρετικά)", first ? "π.χ. παραλαβή από προηγούμενο διαχειριστή" : "π.χ. λάθος στο προηγούμενο ποσό", desc.data, sizeof(desc.data));
        ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία:"); ImGui::SameLine(); DatePicker("fadate", date, ImVec2(0, 1));
        if (ToCents(amount) > 0) ImGui::TextColored(sign == 0 ? kColIn : kColOut, "Μετά: %s", Eur(FromCents(ToCents(bal) + (sign == 0 ? 1 : -1) * ToCents(amount))).c_str());
        ImGui::TextDisabled("Κάθε αλλαγή μένει γραμμένη στις κινήσεις (με την αιτία, αν γράψετε).");
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
        ImGui::BeginDisabled(ToCents(amount) <= 0);
        if (FormButton("Καταχώριση", ImVec2(150, 0))) {
            std::string why = VTrim(desc.str()); if (why.empty()) why = first ? "Αρχικό υπόλοιπο" : sign == 0 ? "Προσθήκη χρημάτων" : "Αφαίρεση χρημάτων";
            if (g_app.conn->fundAdjust(bid, sign == 0 ? amount : -amount, date, why, first) > 0) { err.clear(); ImGui::CloseCurrentPopup(); }
            else err = g_app.conn->takeLastError();
        }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    return;
    }

    // ---- the deposit's moves, and only those: what was added, what covered a cost, what residents paid back. Our fees are not here.
    SectionTitle("Κινήσεις αποθεματικού");
    enum { DM_DATE, DM_KIND, DM_WHY, DM_WHO, DM_AMT, DM_AFTER, DM_COUNT };
    static const ListColDef cols[DM_COUNT] = {
        { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },   { "Κίνηση", ImGuiTableColumnFlags_WidthFixed, 190.0f, true },
        { "Αιτία", ImGuiTableColumnFlags_WidthFixed, 430.0f, true },   { "Ποιος", ImGuiTableColumnFlags_WidthFixed, 250.0f, true },
        { "Ποσό", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },    { "Αποθεματικό μετά", ImGuiTableColumnFlags_WidthFixed, 130.0f, true } };
    static std::map<int, ListView> grids; ListView& g = grids[bid];
    if (g.order.empty()) { for (int i = 0; i < DM_COUNT; i++) g.order.push_back(i); g.pager.pageSize = 20; }
    static std::map<int, Cached<std::vector<DataConn::FundMove>>> mc;
    // a month paid in steps from the fund: its «Κάλυψη κόστους» moves show as ONE row (the sum; the day of the last; the fund after
    // it), so a month reads as one statement. The moves themselves stay as they were written (the fund's book never changes).
    const auto& moves = mc[bid].get("", [&] {
        std::vector<DataConn::FundMove> all = g_app.conn->pageFundMoves(bid, 0, 1000000), out; std::map<std::string, size_t> at; std::map<std::string, int> n;
        for (auto& m : all) {                                       // newest first: the first of a month is its latest
            const std::string pre = "Κάλυψη κόστους ";
            if (m.direction == "out" && m.description.rfind(pre, 0) == 0) {
                const std::string ym = m.description.substr(pre.size(), m.description.find(':') == std::string::npos ? std::string::npos : m.description.find(':') - pre.size());
                auto it = at.find(ym);
                if (it != at.end()) { auto& t = out[it->second]; t.amount = FromCents(ToCents(t.amount) + ToCents(m.amount));
                                      t.description = pre + ShowDate(ym) + ": μαζί " + std::to_string(++n[ym]) + " πληρωμές από το αποθεματικό (η τελευταία " + DateGr(t.date) + ")"; continue; }
                at[ym] = out.size(); n[ym] = 1;
            }
            const std::string redo = "Επιστροφή στο αποθεματικό: διόρθωση εξόδων ";      // the month started over: what was covered before it is another row
            if (m.description.rfind(redo, 0) == 0) { at.erase(m.description.substr(redo.size())); n.erase(m.description.substr(redo.size())); }
            out.push_back(m);
        }
        return out; });
    auto kindOf = [](const DataConn::FundMove& m) -> std::string {
        if (m.description.rfind("Επιστροφή στο αποθεματικό: διόρθωση", 0) == 0) return "+ Από διόρθωση εξόδων";
        if (m.description.rfind("Από οφειλή", 0) == 0 || m.description.rfind("Επιστροφή στο αποθεματικό", 0) == 0) return "+ Από οφειλή";
        if (m.direction == "out") return m.description.rfind("Κάλυψη", 0) == 0 ? "− Κάλυψη κόστους" : m.kind == "expense" ? "− Παλιό έξοδο" : "− Ενημέρωση";
        return m.kind == "opening" || m.kind == "correction" ? "+ Ενημέρωση" : "+ Παλιά είσπραξη"; };
    auto text = [kindOf](const DataConn::FundMove& m, int col) -> std::string {
        switch (col) { case DM_DATE: return DateGr(m.date); case DM_KIND: return kindOf(m); case DM_WHY: return m.description; case DM_WHO: return m.payer;
                       case DM_AMT: return (m.direction == "out" ? "−" : "+") + Eur(m.amount); case DM_AFTER: return Eur(m.balance); default: return ""; } };
    g.DrawClearFilters();
    std::vector<const DataConn::FundMove*> rows;
    for (auto& m : moves) if (ListRowMatches(m, g, text, DM_COUNT)) rows.push_back(&m);
    g.BindShown(rows, moves, text, DM_COUNT, [](const DataConn::FundMove& m, int c) -> double { return c == DM_AMT ? (m.direction == "out" ? -m.amount : m.amount) : std::nan(""); });
    GridSort(rows, g.sort, [](int col, const DataConn::FundMove& a, const DataConn::FundMove& b) {
        switch (col) { case DM_DATE: return Cmp3(a.date, b.date); case DM_WHY: return CmpText(a.description, b.description); case DM_WHO: return CmpText(a.payer, b.payer);
                       case DM_AMT: return Cmp3(ToCents(a.amount), ToCents(b.amount)); case DM_AFTER: return Cmp3(ToCents(a.balance), ToCents(b.balance)); default: return 0; } });
    g.pager.total = (int)rows.size(); if (g.pager.offset >= g.pager.total) g.pager.Reset();
    if (moves.empty()) { ImGui::TextDisabled("Καμία κίνηση ακόμα."); return; }
    float h = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    g.Numbers({ {DM_AMT, LN_MONEY, true} });
    if (g.Begin("fund_moves." + std::to_string(mode), "fundacts", cols, DM_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
        auto P = [&](int col) { return g.Pos(col); };
        for (int i = g.pager.offset; i < std::min(g.pager.total, g.pager.offset + g.pager.pageSize); i++) {
            const auto& m = *rows[i]; const bool out = m.direction == "out";
            ImGui::PushID(m.id); g.Row();
            ImGui::TableSetColumnIndex(P(DM_DATE)); CellText(DateGr(m.date).c_str());
            ImGui::TableSetColumnIndex(P(DM_KIND)); ImGui::TextColored(out ? kColOut : kColIn, "%s", kindOf(m).c_str());
            ImGui::TableSetColumnIndex(P(DM_WHY)); CellText(m.description.c_str()); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ShowDate(m.description).c_str());
            ImGui::TableSetColumnIndex(P(DM_WHO)); CellText(m.payer.c_str()); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", m.payer.c_str());
            ImGui::TableSetColumnIndex(P(DM_AMT)); ImGui::TextColored(out ? kColOut : kColIn, "%s%s", out ? "−" : "+", Eur(m.amount).c_str());
            ImGui::TableSetColumnIndex(P(DM_AFTER)); ImGui::TextColored(m.balance >= 0 ? ImVec4(0.92f, 0.95f, 1.0f, 1) : kColOut, "%s", Eur(m.balance).c_str());
            ImGui::PopID();
        }
        g.End();
    }
    DrawPager(g.pager, "fundmovespg");
}

// ---- Ιστορικό εξόδων: every expense of the building, with the fund before and after; clicking opens it as a tab
static void DrawExpenseHistory(int bid) {
    static Pager pager; static int lastB = -1; if (lastB != bid) { lastB = bid; pager.Reset(); pager.pageSize = 20; }
    struct Pg { std::vector<DataConn::FundMove> rows; int count = 0; };
    static Cached<Pg> pc;
    const Pg& pg = pc.get(std::to_string(bid) + "|" + std::to_string(pager.offset) + "|" + std::to_string(pager.pageSize), [&] {
        Pg p; p.count = g_app.conn->countFundMoves(bid, true); p.rows = g_app.conn->pageFundMoves(bid, 0, 1000000, true); return p; });
    pager.total = pg.count;
    ImGui::TextDisabled("Κάθε έξοδο που κάναμε για την πολυκατοικία: το αποθεματικό πριν και μετά. Κλικ: λεπτομέρειες, επιμερισμός, πληρωμές και αποδείξεις ανά ένοικο.");
    {   // our management fee is a cost of the building too: its residents pay it straight to us (it never touches the fund)
        static Cached<std::vector<JointOp>> fc;
        const auto& fees = fc.get(std::to_string(bid), [&] { std::vector<JointOp> v; for (auto& o : g_app.conn->getJointOps(bid, 0, 100000)) if (o.kind == "fee") v.push_back(o); return v; });
        if (!fees.empty()) {
            double tot = 0, paid = 0; for (auto& o : fees) { tot = FromCents(ToCents(tot) + ToCents(o.total)); paid = FromCents(ToCents(paid) + ToCents(std::min(o.paid, o.total))); }
            std::string head = "Αμοιβές διαχείρισης (κόστος του κτιρίου, πληρώνεται σε εμάς) · " + std::to_string(fees.size()) + " · " + Eur(tot) +
                               " · μένουν " + Eur(MoneySub(tot, paid)) + "###mgfeehist";
            if (ImGui::CollapsingHeader(head.c_str())) {
                for (auto& o : fees) {
                    ImGui::PushID(o.id);
                    double p2 = std::min(o.paid, o.total), left = MoneySub(o.total, p2);
                    CellText(DateGr(o.op_date).c_str()); ImGui::SameLine(110); if (LinkCell(o.label)) OpenJointView(o.id);
                    ImGui::SameLine(); ImGui::TextColored(ImVec4(0.55f, 0.65f, 1.0f, 1), "%s", Eur(o.total).c_str());
                    ImGui::SameLine(); if (left > 0.005) ImGui::TextColored(kColOwed, "· χρωστάνε %s", Eur(left).c_str()); else ImGui::TextColored(kColIn, "· πληρώθηκε");
                    ImGui::PopID();
                }
            }
        }
    }
    if (pg.count == 0) { ImGui::TextDisabled("Κανένα έξοδο ακόμα."); return; }
    float h = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    static ListView hg; static int hgB = -1; if (hgB != bid) { hgB = bid; hg = ListView{}; }
    static const ListColDef cols[] = { LC("Ημ/νία"), LC("Έξοδο"), LC("Σχόλιο"), LC("Αποθεματικό πριν"), LC("Κόστος"), LC("Αποθεματικό μετά"), LC("Επιμερισμός"), LCA };
    auto split = [](const auto& m, bool& owed) -> std::string {
        owed = false; if (m.joint_op_id <= 0) return "μόνο από το αποθεματικό";
        JointOp op = g_app.conn->getJointOpById(m.joint_op_id); double left = MoneySub(op.total, std::min(op.paid, op.total));
        if (left > 0.005) { owed = true; return "χρωστάνε " + Eur(left); } return "εισπράχθηκε όλο"; };
    auto text = [&](const auto& m, int c) -> std::string { bool o; switch (c) {
        case 0: return DateGr(m.date); case 1: return (m.kind == "our_bill" ? "Υπηρεσία μας: " : "") + m.description; case 2: return m.note;
        case 3: return Eur(FromCents(ToCents(m.balance) + ToCents(m.amount))); case 4: return Eur(-m.amount); case 5: return Eur(m.balance);
        case 6: return split(m, o); default: return ""; } };
    auto text_num_fund_expenses = [&](const auto& m, int c) -> double { bool o; switch (c) {
        case 0: return std::nan(""); case 1: return std::nan(""); case 2: return std::nan("");
        case 3: return std::nan(""); case 4: return (double)(-m.amount); case 5: return std::nan("");
        case 6: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
    hg.Numbers({ {4, LN_MONEY, true} });
    DrawMiniListN("fund_expenses", hg, cols, 8, pg.rows, text,
        [&](const auto& m, int c) {
            if (c == 1) { if (LinkCell(text(m, 1))) g_expenseOpen = m.id; }
            else if (c == 2) ImGui::TextDisabled("%s", ShowDate(m.note).c_str());
            else if (c == 4) ImGui::TextColored(kColOut, "%s", Eur(-m.amount).c_str());
            else if (c == 5) ImGui::TextColored(m.balance >= 0 ? ImVec4(0.92f, 0.95f, 1.0f, 1) : kColOut, "%s", Eur(m.balance).c_str());
            else if (c == 6) { bool o; const std::string t = split(m, o); if (m.joint_op_id <= 0) ImGui::TextDisabled("%s", ShowDate(t).c_str()); else ImGui::TextColored(o ? kColOwed : kColIn, "%s", ShowDate(t).c_str()); }
            else if (c == 7) { if (ImGui::SmallButton("Άνοιγμα")) g_expenseOpen = m.id; }
            else CellText(text(m, c).c_str()); },
        [](const auto& m) { g_expenseOpen = m.id; }, text_num_fund_expenses);
}

// ---- one expense, as its own tab: what it was, the fund before and after, and per resident: share, paid, receipts
// One action of the fund as its own tab (key > 0: an expense move; key < 0: a funding / split, -key = its κοινόχρηστο):
// what it was, what it did to the fund, and per resident: his part, what he paid (with each receipt), what he owes.
static void DrawExpenseDetail(int key) {
    const int moveId = key > 0 ? key : -1;
    DataConn::FundMove m; JointOp op;
    if (moveId > 0) {
        m = g_app.conn->getFundMove(moveId);
        if (m.id < 0) { ImGui::TextDisabled("Η ενέργεια δεν βρέθηκε."); return; }
        if (m.joint_op_id > 0) op = g_app.conn->getJointOpById(m.joint_op_id);
    } else op = g_app.conn->getJointOpById(-key);
    const bool funding = moveId <= 0 && op.kind == "contribution";
    std::string title = moveId > 0 ? (m.kind == "our_bill" ? "Υπηρεσία μας: " : "") + m.description : op.label;
    ImGui::SetWindowFontScale(1.15f); CellText(title.c_str()); ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(); ImGui::TextDisabled("  %s", funding ? "χρηματοδότηση αποθεματικού" : op.kind == "fee" ? "αμοιβή διαχείρισης · χρήματα δικά μας, όχι του αποθεματικού" : "έξοδο της πολυκατοικίας");
    if (moveId > 0) {
        ImGui::Text("%s  ·  κόστος ", DateGr(m.date).c_str()); ImGui::SameLine(0, 0); ImGui::TextColored(kColOut, "%s", Eur(m.amount).c_str());
        ImGui::SameLine(); ImGui::TextDisabled("·  αποθεματικό πριν %s → μετά %s", Eur(FromCents(ToCents(m.balance) + ToCents(m.amount))).c_str(), Eur(m.balance).c_str());
        if (!m.note.empty()) ImGui::TextWrapped("Σχόλιο: %s", ShowDate(m.note).c_str());
        if (m.kind == "our_bill" && m.charge_id > 0) { if (ImGui::SmallButton("Η χρέωσή μας (στα βιβλία μας)")) OpenPaymentView(m.charge_id); }
    } else {
        ImGui::Text("%s", DateGr(op.op_date).c_str());
        if (!op.note.empty()) ImGui::TextWrapped("Σχόλιο: %s", ShowDate(op.note).c_str());
    }
    if (op.id <= 0) {
        // an expense of the fund: whose part it was (information only - nobody owes for it)
        static Cached<std::vector<JointShare>> esc;
        const auto& es = esc.get(std::to_string(moveId), [&] { return g_app.conn->getExpenseShares(moveId); });
        ImGui::Spacing();
        if (es.empty()) { ImGui::TextDisabled("Πληρώθηκε από το αποθεματικό - δεν επιμερίστηκε στους ενοίκους."); return; }
        ImGui::TextDisabled("Πληρώθηκε όλο από το αποθεματικό. Το μερίδιο κάθε ενοίκου είναι ενημερωτικό: δεν χρωστάει κανείς γι' αυτό.");
        {
            static const ListColDef cols[4] = { LC("Διαμ."), LC("Ένοικος"), LC("Μερίδιο"), LC("%") };
            static std::map<int, ListView> gs; ListView& g = gs[moveId];
            auto pct = [&](const JointShare& s) { return m.amount > 0 ? 100.0 * s.amount / m.amount : 0.0; };
            auto text = [&](const JointShare& s, int c) -> std::string {
                char b[24]; std::snprintf(b, sizeof(b), "%.1f%%", pct(s));
                switch (c) { case 0: return s.apartment_label; case 1: return s.user_name; case 2: return Eur(s.amount); default: return b; } };
            auto cell = [&](const JointShare& s, int c) {
                switch (c) { case 0: CellText(s.apartment_label.c_str()); break; case 1: CellText(s.user_name.c_str()); break; case 2: CellText(Eur(s.amount).c_str()); break;
                             default: ImGui::TextDisabled("%.1f%%", pct(s)); } };
            auto text_num_expsh = [&](const JointShare& s, int c) -> double {
                char b[24]; std::snprintf(b, sizeof(b), "%.1f%%", pct(s));
                switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return (double)(s.amount); default: return std::nan(""); }  return std::nan(""); };
            g.Numbers({ {2, LN_MONEY, true} });
            DrawMiniListN("expsh", g, cols, 4, es, text, cell, [](const JointShare& s) { OpenResident(s.user_id); }, text_num_expsh);
        }
        return;
    }
    double got = std::min(op.paid, op.total), left = MoneySub(op.total, got);
    if (ImGui::BeginTable("acttiles", 3, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn(); StatTile("Χρεώθηκαν στους ενοίκους", Eur(op.total), ImVec4(0.95f, 0.75f, 0.45f, 1), nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 78));
        ImGui::TableNextColumn(); StatTile("Εισπράχθηκαν", Eur(got), kColIn, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 78));
        ImGui::TableNextColumn(); StatTile("Χρωστάνε συνολικά", Eur(left), left > 0.005 ? kColOwed : kColMuted, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 78));
        ImGui::EndTable();
    }
// per resident: his share, what he paid, his receipts - one page at a time, sorted in the database
    {
        enum { AR_APT, AR_WHO, AR_SHARE, AR_PAID, AR_OWED, AR_PAYS, AR_COUNT };
        static const ListColDef cols[AR_COUNT] = {
            { "Διαμ.", ImGuiTableColumnFlags_WidthFixed, 70.0f, true },        { "Ένοικος", ImGuiTableColumnFlags_WidthFixed, 200.0f, true },
            { "Μερίδιο", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },      { "Πλήρωσε", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },
            { "Χρωστάει", ImGuiTableColumnFlags_WidthFixed, 160.0f, true },    { "Πληρωμές & αποδείξεις", ImGuiTableColumnFlags_WidthFixed, 300.0f, false } };
        static std::map<int, ListModel<JointShare>> models;
        ListModel<JointShare>& mdl = models[op.id];
        mdl.Init(AR_COUNT, {{AR_APT, true}}, 20);
        const int opId = op.id;
        mdl.g.DrawClearFilters();
        const auto& pg = mdl.LoadT(std::to_string(opId),
            [&](const SortSpec& s, int off, int lim) { return g_app.conn->pageShareRows(opId, {}, MapSort(s, {{AR_APT, 3}, {AR_WHO, 2}, {AR_SHARE, 5}, {AR_PAID, 6}, {AR_OWED, 7}}), off, lim); },
            [&] { return g_app.conn->countShareRows(opId, {}); },
        [](const JointShare& s, int c) -> std::string { switch (c) { case AR_APT: return s.apartment_label; case AR_WHO: return s.user_name; case AR_SHARE: return Eur(s.amount); case AR_PAID: return Eur(std::min(s.paid, s.amount)); case AR_OWED: return Eur(MoneySub(s.amount, std::min(s.paid, s.amount))); default: return ""; } }, AR_COUNT);
        // the payments and receipts of the residents on this page only
        static std::map<std::string, Cached<std::map<int, std::vector<std::pair<MoneyPayment, Receipt>>>>> pc;
        std::string pkey = std::to_string(opId) + "|" + std::to_string(mdl.g.pager.offset) + "|" + SortKeyStr(mdl.g.sort.keys);
        const auto& pays = pc[std::to_string(opId)].get(pkey, [&] {
            std::map<int, std::vector<std::pair<MoneyPayment, Receipt>>> r;
            auto chargeIds = g_app.conn->getJointOpCharges(opId);
            for (auto& s : pg.rows) {
                std::set<int> seen;
                for (int cid : chargeIds) {
                    Payment c = g_app.conn->getPaymentById(cid);
                    if (c.user_id != s.user_id || c.apartment_id != s.apartment_id) continue;
                    for (auto& mp : g_app.conn->getMoneyForCharge(cid)) if (seen.insert(mp.id).second)
                        r[s.id].push_back({mp, mp.receipt_id > 0 ? g_app.conn->getReceiptById(mp.receipt_id) : Receipt{}});
                }
            }
            return r; });
        float th = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
        mdl.g.Numbers({ {AR_SHARE, LN_MONEY, true}, {AR_PAID, LN_MONEY, false}, {AR_OWED, LN_MONEY, false} });
        mdl.numOf = [](const JointShare& x, int c) -> double { const double pd = std::min(x.paid, x.amount); return c == AR_SHARE ? x.amount : c == AR_PAID ? pd : c == AR_OWED ? x.amount - pd : std::nan(""); };
        mdl.dbTotals = [=] { const auto v = g_app.conn->sumShareRows(opId, {}); return v.size() < 3 ? std::vector<double>{} : ListDbSums({ {AR_SHARE, v[0]}, {AR_PAID, v[1]}, {AR_OWED, v[2]} }); };
        if (mdl.g.Begin("expense_detail", "expdet", cols, AR_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, th))) {
            auto P = [&](int c) { return mdl.g.Pos(c); };
            for (auto& s : pg.rows) {
                double paid = std::min(s.paid, s.amount), owe = MoneySub(s.amount, paid);
                ImGui::PushID(s.id); mdl.g.Row();
                ImGui::TableSetColumnIndex(P(AR_APT)); CellText(s.apartment_label.c_str());
                ImGui::TableSetColumnIndex(P(AR_WHO)); if (LinkCell(s.user_name)) OpenResident(s.user_id);
                ImGui::TableSetColumnIndex(P(AR_SHARE)); CellText(Eur(s.amount).c_str());
                ImGui::TableSetColumnIndex(P(AR_PAID)); if (paid > 0.005) ImGui::TextColored(kColIn, "%s", Eur(paid).c_str()); else ImGui::TextDisabled("—");
                ImGui::TableSetColumnIndex(P(AR_OWED)); if (owe > 0.005) { ImGui::TextColored(kColOwed, "%s", Eur(owe).c_str()); ImGui::SameLine(); if (ImGui::SmallButton("Είσπραξη")) { if (s.apartment_id > 0) OpenRecordPaymentApartment(op.building_id, s.apartment_id); else OpenRecordPayment(s.user_id); } } else ImGui::TextDisabled("—");
                ImGui::TableSetColumnIndex(P(AR_PAYS));
                auto it = pays.find(s.id);
                if (it == pays.end() || it->second.empty()) ImGui::TextDisabled("—");
                else for (size_t k = 0; k < it->second.size(); k++) {
                    auto& [mp, rc] = it->second[k];
                    ImGui::PushID((int)k);
                    ImGui::TextDisabled("%s · %s", DateGr(mp.pay_date).c_str(), Eur(mp.amount).c_str());
                    if (kReceipts) { ImGui::SameLine(); if (rc.id > 0) { if (LinkCell(ReceiptNo(rc))) OpenReceiptView(rc.id); } else ImGui::TextColored(kColOwed, "χωρίς απόδειξη"); }
                    ImGui::PopID();
                }
                ImGui::PopID();
            }
            mdl.g.End();
        }
        DrawPager(mdl.g.pager, "expdetpg");
    }
}

// ---- Διαμερίσματα & ένοικοι: the only place apartments and residents are kept. One table: every apartment with who
// lives there NOW (empty ones too); below, collapsed, the residents who have left - fetched only when it is opened.
// Both one page at a time, sorted in the database. Clicking an apartment manages it; clicking a name opens his card.
// the apartment's own details (name -> value, whatever the office wants): one small window, from the list or the card
static int g_axApt = -1; static bool g_axOpen = false; static std::string g_axLabel; static std::vector<ExtraRow> g_axRows;
static void OpenAptExtra(int aptId, const std::string& label, const std::string& json) {
    g_axApt = aptId; g_axLabel = label; g_axOpen = true; g_axRows.clear();
    for (auto& [k, v] : ExtraFromJson(json)) { g_axRows.emplace_back(); g_axRows.back().k.set(k); g_axRows.back().v.set(v); }
    if (g_axRows.empty()) g_axRows.emplace_back();
}
static void DrawAptExtraPopup() {
    static std::string err;
    if (g_axOpen) { g_axOpen = false; err.clear(); ImGui::OpenPopup("Επιπλέον στοιχεία διαμερίσματος"); }
    if (!BeginModalFit("Επιπλέον στοιχεία διαμερίσματος", nullptr, ImGuiWindowFlags_None)) return;
    ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.35f, 1), "Διαμέρισμα %s", g_axLabel.c_str());
    ImGui::TextDisabled("Ό,τι θέλετε, όνομα → τιμή: όροφος, τ.μ., θέση στάθμευσης, ρολόι νερού…");
    int gone = -1;
    for (size_t i = 0; i < g_axRows.size(); i++) {
        ImGui::PushID((int)i);
        ImGui::SetNextItemWidth(170); UiInputTextWithHint("##xk", "όνομα (π.χ. Όροφος)", g_axRows[i].k.data, sizeof(g_axRows[i].k.data)); ImGui::SameLine();
        ImGui::SetNextItemWidth(260); UiInputTextWithHint("##xv", "τιμή", g_axRows[i].v.data, sizeof(g_axRows[i].v.data)); ImGui::SameLine();
        if (ImGui::SmallButton("x")) gone = (int)i;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Αφαίρεση του στοιχείου");
        ImGui::PopID();
    }
    if (gone >= 0) g_axRows.erase(g_axRows.begin() + gone);
    if (ImGui::SmallButton("+ Προσθήκη στοιχείου")) g_axRows.emplace_back();
    if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
    ImGui::Spacing();
    if (FormButton("Αποθήκευση", ImVec2(150, 0))) {
        ExtraList l; for (auto& r : g_axRows) if (!r.k.str().empty() && !r.v.str().empty()) l.push_back({ r.k.str(), r.v.str() });
        if (g_app.conn->setApartmentExtra(g_axApt, l.empty() ? std::string() : ExtraToJson(l))) ImGui::CloseCurrentPopup(); else err = g_app.conn->takeLastError();
    }
    ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
static int g_resAptId = -1;
static bool g_resAptReq = false;        // the card asked for «Διαμέρισμα και ένοικοι»            // the apartment being managed in the popup
static void DrawAptResidentsTab(const BuildingAgg& b) {
    const int bid = b.b.id;
    std::string today = CurrentDateString();
    enum { RA_APT, RA_NAME, RA_PHONE, RA_EMAIL, RA_FROM, RA_TO, RA_OWED, RA_CREATED, RA_EXTRA, RA_MONTH, RA_FUND, RA_COUNT };
    static const ListColDef cols[RA_COUNT] = {
        { "Διαμέρισμα", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },  { "Ένοικος", ImGuiTableColumnFlags_WidthFixed, 220.0f, true },
        { "Τηλέφωνο", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },    { "Email", ImGuiTableColumnFlags_WidthFixed, 210.0f, true },
        { "Από", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },          { "Έως", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },
        { "Χρωστάει τώρα", ImGuiTableColumnFlags_WidthFixed, 120.0f, true }, { "Ημ/νία Εισαγωγής", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },
        { "Επιπλέον", ImGuiTableColumnFlags_WidthFixed, 260.0f, true },
        { "Για αυτό το μήνα", ImGuiTableColumnFlags_WidthFixed, 130.0f, true }, { "Προς αποθεματικό", ImGuiTableColumnFlags_WidthFixed, 130.0f, true } };
    static std::map<int, ListModel<DataConn::AptResidentRow>> curM, prevM;
    static char q[96] = "";
    if (ImGui::Button("+ Διαμέρισμα")) OpenAptDialog(bid, -1, "");
    bool ch = false;
    ImGui::SameLine(); ImGui::TextDisabled("· κλικ στο διαμέρισμα: ένοικοι, αποχώρηση, μετονομασία, η καρτέλα του · το όνομα του ενοίκου είναι μόνο πληροφορία");
    if (!AptSaveError().empty()) { ImGui::TextColored(kColOut, "Ο ένοικος δεν προστέθηκε: %s", AptSaveError().c_str()); ImGui::SameLine(); if (ImGui::SmallButton("OK##apterr")) ClearAptSaveError(); }
    bool openApt = false;
    auto table = [&](const char* id, ListModel<DataConn::AptResidentRow>& mdl, bool previous, float height) {
        if (mdl.g.order.empty()) { mdl.Init(RA_COUNT, previous ? SortSpec{{RA_TO, false}} : SortSpec{{RA_APT, true}}, previous ? 10 : 20);
                                   mdl.g.order = { RA_APT, RA_NAME, RA_PHONE, RA_EMAIL, RA_EXTRA, RA_FROM, RA_TO, RA_OWED, RA_MONTH, RA_FUND, RA_CREATED }; }
        if (previous) mdl.g.offCols = { RA_EXTRA };          // (they are the apartment's, not of who left)
        if (ch) mdl.g.pager.Reset();
        const std::string text = q;
        mdl.g.DrawClearFilters();
        const auto& pg = mdl.LoadT(std::to_string(bid) + "|" + text,
            [&](const SortSpec& s, int off, int lim) { return g_app.conn->pageAptResidents(bid, previous, text, s, off, lim); },
            [&] { return g_app.conn->countAptResidents(bid, previous, text); },
        [](const DataConn::AptResidentRow& r, int c) -> std::string { switch (c) { case RA_EXTRA: return ExtraText(r.extra_json); case RA_APT: return r.apartment; case RA_NAME: return r.r.full_name; case RA_PHONE: return r.r.phone; case RA_EMAIL: return r.r.email; case RA_FROM: return r.r.start_date.empty() ? std::string() : DateGr(r.r.start_date); case RA_TO: return r.r.end_date.empty() ? std::string() : DateGr(r.r.end_date); case RA_OWED: return Eur(r.owed); case RA_MONTH: return Eur(r.owedMonth); case RA_FUND: return Eur(MoneySub(r.owed, r.owedMonth)); case RA_CREATED: return ShowDate(r.r.created_at.substr(0, 10)); default: return ""; } }, RA_COUNT);
        if (pg.count == 0 && previous) { ImGui::TextDisabled("Κανένας πρώην ένοικος."); return; }
        if (pg.count == 0) ImGui::TextDisabled("Κανένα διαμέρισμα ακόμα. Γράψτε στην πρώτη γραμμή (διπλό κλικ) ή «+ Διαμέρισμα».");
        mdl.g.Numbers({ {RA_OWED, LN_MONEY, true}, {RA_MONTH, LN_MONEY, false}, {RA_FUND, LN_MONEY, false} });
        mdl.numOf = [](const DataConn::AptResidentRow& r, int c) -> double { return c == RA_OWED ? r.owed : c == RA_MONTH ? r.owedMonth : c == RA_FUND ? MoneySub(r.owed, r.owedMonth) : std::nan(""); };
        mdl.dbTotals = [=] { const auto v = g_app.conn->sumAptResidents(bid, previous, text); return v.size() < 2 ? std::vector<double>{} : ListDbSums({ {RA_OWED, v[0]}, {RA_MONTH, v[1]}, {RA_FUND, MoneySub(v[0], v[1])} }); };
        if (mdl.g.Begin("apartment_residents", id, cols, RA_COUNT, ImGuiTableFlags_Hideable | ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, height))) {
            if (!previous) {                                                                        // they live there today; dates are for past residents
                ImGui::TableSetColumnEnabled(mdl.g.Pos(RA_FROM), false);
                ImGui::TableSetColumnEnabled(mdl.g.Pos(RA_TO), false);
            }
            auto P = [&](int c) { return mdl.g.Pos(c); };
            // the empty first row: a new apartment (the resident is optional, only information), or a resident into an apartment that exists
            std::vector<ListView::AddField> raf(5); raf[4].col = RA_EXTRA; raf[4].extra = true;
            raf[0].col = RA_APT; raf[0].required = ListView::Always(); raf[0].hint = "π.χ. Α1"; raf[0].check = [](const std::string& t) { return CheckLength(t, 20); };
            raf[1].col = RA_NAME; raf[1].hint = "ένοικος (προαιρετικά)"; raf[1].check = [](const std::string& t) { return CheckLength(t, 120); };
            // (the name is only information now)
            if (false) raf[1].required = [](const ListView::AddVals& v) { auto has = [&](int c) { auto it = v.find(c); return it != v.end() && !it->second.empty(); }; return has(RA_PHONE) || has(RA_EMAIL); };
            raf[2].col = RA_PHONE; raf[2].check = CheckPhone;
            raf[3].col = RA_EMAIL; raf[3].check = CheckEmail;
            if (!previous) mdl.g.AddRow(raf, [bid, today](const ListView::AddVals& v, std::string& e) {
                auto get = [&](int c) { auto it = v.find(c); return it == v.end() ? std::string() : it->second; };
                const std::string apt = get(RA_APT), name = get(RA_NAME);
                if (apt.empty()) { e = "Γράψτε το διαμέρισμα (π.χ. Α1)."; return false; }
                // (the name is only information: a phone / email alone is a resident too)  if (name.empty() && (!get(RA_PHONE).empty() || !get(RA_EMAIL).empty())) { e = "Τηλέφωνο / email χωρίς όνομα ενοίκου: γράψτε και το όνομα."; return false; }
                const bool someone = !name.empty() || !get(RA_PHONE).empty() || !get(RA_EMAIL).empty();
                int aptId = -1;
                for (auto& a : g_app.conn->getApartmentsForBuilding(bid)) if (FoldGreek(a.label) == FoldGreek(apt)) aptId = a.id;
                ExtraList xl = ExtraFromJson(get(RA_EXTRA));
                if (aptId > 0 && !someone && xl.empty()) { e = "Το διαμέρισμα «" + apt + "» υπάρχει ήδη."; return false; }
                if (aptId > 0 && !name.empty()) for (auto& x : g_app.conn->getResidents(bid, false)) if (x.apartment_id == aptId && FoldGreek(x.full_name) == FoldGreek(name)) { e = "Ο/η «" + name + "» μένει ήδη στο " + apt + "."; return false; }
                const bool made = aptId <= 0;
                if (made && (aptId = g_app.conn->addApartment(bid, apt)) <= 0) { e = g_app.conn->takeLastError(); if (e.empty()) e = "Το διαμέρισμα δεν αποθηκεύτηκε."; return false; }
                if (!xl.empty()) {                                   // added to what the apartment has already
                    ExtraList all; for (auto& a : g_app.conn->getApartmentsForBuilding(bid)) if (a.id == aptId) all = ExtraFromJson(a.extra_json);
                    for (auto& kv : xl) { bool had = false; for (auto& o : all) if (o.first == kv.first) { o.second = kv.second; had = true; } if (!had) all.push_back(kv); }
                    if (!g_app.conn->setApartmentExtra(aptId, ExtraToJson(all))) { e = g_app.conn->takeLastError(); return made; }
                }
                if (someone) {
                    DataConn::Resident x; x.apartment_id = aptId; x.full_name = name; x.phone = get(RA_PHONE); x.email = get(RA_EMAIL); x.start_date = today;
                    if (g_app.conn->addResident(x) <= 0) { e = (made ? "Το διαμέρισμα δημιουργήθηκε, ο ένοικος όχι: " : "") + g_app.conn->takeLastError(); g_app.reloadUsers(); return made; }
                }
                g_app.reloadUsers();
                return true; });
            for (size_t i = 0; i < pg.rows.size(); i++) {
                const auto& r = pg.rows[i];
                ImGui::PushID((int)i); mdl.g.Row();
                ImGui::TableSetColumnIndex(P(RA_APT));
                if (LinkCell(r.apartment)) {        // the apartment is what everything is tied to: its card, like a client's
                    int uid = r.r.user_id;
                    if (uid <= 0) for (auto& x : g_app.conn->getResidents(bid, true)) if (x.apartment_id == r.apartment_id) uid = x.user_id;
                    if (uid > 0) OpenResidentCard(uid); else { g_resAptId = r.apartment_id; openApt = true; }
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Η καρτέλα του διαμερίσματος: επισκόπηση, χρέη, κινήσεις, στατιστικά");
                // (the «Ένοικοι…» button is gone: the whole row opens the card, where the resident is changed)
                ImGui::TableSetColumnIndex(P(RA_NAME));
                if (r.r.id <= 0) ImGui::TextDisabled("κενό");
                else if (r.r.full_name.empty()) ImGui::TextDisabled("(χωρίς όνομα)");
                else CellText(r.r.full_name.c_str());      // only information (the resident's card: from the apartment)
                // (was a link to the resident's card)  else if (LinkCell(r.r.full_name)) OpenResident(r.r.user_id);
                ImGui::TableSetColumnIndex(P(RA_PHONE)); CellText(r.r.phone.empty() ? "—" : r.r.phone.c_str());
                ImGui::TableSetColumnIndex(P(RA_EMAIL)); CellText(r.r.email.empty() ? "—" : r.r.email.c_str());
                ImGui::TableSetColumnIndex(P(RA_FROM)); CellText(r.r.start_date.empty() ? "—" : DateGr(r.r.start_date).c_str());
                ImGui::TableSetColumnIndex(P(RA_TO)); CellText(r.r.end_date.empty() ? "—" : DateGr(r.r.end_date).c_str());
                ImGui::TableSetColumnIndex(P(RA_OWED));
                if (r.owed > 0.005) { ImGui::TextColored(kColOwed, "%s", Eur(r.owed).c_str()); ImGui::SameLine(); if (ImGui::SmallButton("Είσπραξη")) OpenRecordPaymentApartment(b.b.id, r.apartment_id); }
                else ImGui::TextDisabled("—");
                if (ImGui::TableSetColumnIndex(P(RA_MONTH))) { if (r.owedMonth > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(r.owedMonth).c_str()); else ImGui::TextDisabled("—"); }
                if (ImGui::TableSetColumnIndex(P(RA_FUND))) { const double f = MoneySub(r.owed, r.owedMonth); if (f > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(f).c_str()); else ImGui::TextDisabled("—"); }
                if (ImGui::TableSetColumnIndex(P(RA_EXTRA))) {
                    const std::string t = ExtraText(r.extra_json);       // only shown: written in the new row above, or from the apartment's card
                    if (t.empty()) ImGui::TextDisabled("—");
                    else { CellText(TruncToWidth(t, ImGui::GetContentRegionAvail().x).c_str()); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nΑλλαγή: από την καρτέλα του διαμερίσματος", ShowDate(t).c_str()); }
                }
                // a click anywhere on the row (not on a button) opens the apartment's card
                if (ImGui::TableGetHoveredRow() == ImGui::TableGetRowIndex() && ImGui::IsMouseClicked(0) && !ImGui::IsAnyItemHovered()) {
                    int uid = r.r.user_id;
                    if (uid <= 0) for (auto& x : g_app.conn->getResidents(bid, true)) if (x.apartment_id == r.apartment_id) uid = x.user_id;
                    if (uid > 0) OpenResidentCard(uid); else { g_resAptId = r.apartment_id; openApt = true; }
                }
                ImGui::TableSetColumnIndex(P(RA_CREATED)); CellText(r.r.created_at.empty() ? "—" : ShowDate(r.r.created_at.substr(0, 10)).c_str());
                ImGui::PopID();
            }
            mdl.g.End();
        }
        DrawPager(mdl.g.pager, (std::string(id) + "pg").c_str());
    };
    const float fullH = ImGui::GetContentRegionAvail().y;
    static bool prevOpen = false;
    table("aptcur", curM[bid], false, std::max(160.0f, (prevOpen ? fullH * 0.55f : fullH - ImGui::GetFrameHeightWithSpacing() * 3.2f) - ImGui::GetFrameHeightWithSpacing() * 1.6f));
    prevOpen = ImGui::CollapsingHeader("Πρώην ένοικοι (έφυγαν)");
    if (prevOpen) table("aptprev", prevM[bid], true, std::max(140.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f));     // fetched only while open

    // the apartment: who lives there, someone moving out, a new resident, a former one coming back, its name
    if (g_resAptReq) { g_resAptReq = false; openApt = true; }
    if (openApt) ImGui::OpenPopup("Διαμέρισμα και ένοικοι");
    ImGui::SetNextWindowSize(ImVec2(620, 0), ImGuiCond_Appearing);
    if (BeginModalFit("Διαμέρισμα και ένοικοι", nullptr, ImGuiWindowFlags_None)) {
        static TextBuf nn, np, ne; static std::string start, endDate, err;
        if (ImGui::IsWindowAppearing()) { nn.set(""); np.set(""); ne.set(""); start = today; endDate = today; err.clear(); }
        std::string lbl; for (auto& a : b.apts) if (a.apt.id == g_resAptId) lbl = a.apt.label;
        ImGui::SetWindowFontScale(1.15f); ImGui::Text("Διαμέρισμα %s", ShowDate(lbl).c_str()); ImGui::SetWindowFontScale(1.0f);
        ImGui::SameLine(); if (ImGui::SmallButton("Μετονομασία")) OpenAptDialog(bid, g_resAptId, lbl);
        auto residents = g_app.conn->getResidents(bid, true);
        SectionTitle("Μένουν σήμερα");
        bool any = false; int ending = -1;
        for (auto& x : residents) if (x.apartment_id == g_resAptId && x.active()) {
            any = true; ImGui::PushID(x.id);
            ImGui::Text("%s  ·  από %s", x.full_name.empty() ? (x.phone.empty() ? "(χωρίς όνομα)" : x.phone.c_str()) : x.full_name.c_str(), DateGr(x.start_date).c_str()); ImGui::SameLine();
            if (ImGui::SmallButton("Καρτέλα")) OpenResident(x.user_id); ImGui::SameLine();
            if (ImGui::SmallButton("Αποχώρηση")) ending = x.id;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Φεύγει / σταματά στην ημερομηνία αποχώρησης. Ό,τι χρωστάει μένει δικό του.");
            ImGui::PopID();
        }
        if (any) { ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Ημερομηνία αποχώρησης:"); ImGui::SameLine(); DatePicker("enddate", endDate, ImVec2(0, 1)); }
        if (ending > 0) { if (g_app.conn->endResident(ending, endDate)) { g_app.reloadUsers(); err.clear(); } else err = g_app.conn->takeLastError(); }
        if (!any) ImGui::TextDisabled("Κανείς - το διαμέρισμα είναι κενό.");
        SectionTitle("Νέος ένοικος");
        ImGui::SetNextItemWidth(280); UiInputText("Ονοματεπώνυμο (προαιρετικά)", nn.data, sizeof(nn.data));
        ImGui::SetNextItemWidth(280); UiInputNumber("Τηλέφωνο", np.data, sizeof(np.data));
        ImGui::SetNextItemWidth(280); UiInputText("Email", ne.data, sizeof(ne.data));
        ImGui::AlignTextToFramePadding(); CellText("Από:"); ImGui::SameLine(); DatePicker("startdate", start, ImVec2(0, 1));
        ImGui::BeginDisabled(nn.str().empty() && np.str().empty() && ne.str().empty());      // the name is only information: a phone or an email is enough
        if (ImGui::Button("Προσθήκη ενοίκου")) {
            DataConn::Resident x; x.apartment_id = g_resAptId; x.full_name = nn.str(); x.phone = np.str(); x.email = ne.str(); x.start_date = start;
            if (g_app.conn->addResident(x) > 0) { g_app.reloadUsers(); nn.set(""); np.set(""); ne.set(""); err.clear(); } else err = g_app.conn->takeLastError();
        }
        ImGui::EndDisabled();
        std::vector<DataConn::Resident> former; std::set<int> activeUsers, seen;
        for (auto& x : residents) if (x.active()) activeUsers.insert(x.user_id);
        for (auto it = residents.rbegin(); it != residents.rend(); ++it)
            if (!it->active() && !activeUsers.count(it->user_id) && seen.insert(it->user_id).second) former.push_back(*it);
        if (!former.empty() && ImGui::CollapsingHeader("Επιστροφή πρώην ενοίκου")) {
            ImGui::TextDisabled("Νέα διαμονή του ίδιου προσώπου (το ιστορικό του συνεχίζει), από την ημερομηνία «Από».");
            for (auto& x : former) {
                ImGui::PushID(x.id);
                ImGui::Text("%s  ·  %s, έως %s", x.full_name.c_str(), x.apartment.c_str(), DateGr(x.end_date).c_str());
                if (x.exit_owed > 0.005) { ImGui::SameLine(); ImGui::TextColored(kColOwed, "έφυγε χρωστώντας %s", Eur(x.exit_owed).c_str()); }
                ImGui::SameLine();
                if (ImGui::SmallButton("Επιστροφή εδώ")) {
                    DataConn::Resident y = x; y.apartment_id = g_resAptId; y.start_date = start; y.end_date.clear();
                    if (g_app.conn->addResident(y, x.id) > 0) { g_app.reloadUsers(); err.clear(); } else err = g_app.conn->takeLastError();
                }
                ImGui::PopID();
            }
        }
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
        ImGui::Spacing(); if (FormCancel("Κλείσιμο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}
static std::set<int> g_resPicked;        // the debts ticked on the open card: none to start with
void DrawResidentCard() {
    DrawAptExtraPopup();
    if (g_resCardUser <= 0) return;
    auto stays = g_app.conn->getResidentStays(g_resCardUser);
    if (stays.empty()) { g_resCardUser = -1; return; }
    bool open = true;
    static int lastShown = -1;           // a newly opened card comes to the front, over the building's window
    if (lastShown != g_resCardUser) { ImGui::SetNextWindowFocus(); lastShown = g_resCardUser; g_resPicked.clear(); }
    ImGui::SetNextWindowSize(ImVec2(1120, 680), ImGuiCond_FirstUseEver);
    std::string title = "Διαμέρισμα " + stays[0].apartment + " · " + stays[0].building + " — " + stays[0].full_name + "###residentcard";
    if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
        const auto& cur = stays[0];
        std::vector<int> ids = {g_resCardUser}; for (auto& s : stays) if (s.legacy_user_id > 0 && std::find(ids.begin(), ids.end(), s.legacy_user_id) == ids.end()) ids.push_back(s.legacy_user_id);
        // ---- the apartment first, then who lives there now
        static bool editRes = false;
        if (editRes) { ImGui::OpenPopup("Στοιχεία ενοίκου"); editRes = false; }
        ImGui::SetWindowFontScale(1.3f); ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.35f, 1), "Διαμέρισμα %s", cur.apartment.c_str()); ImGui::SetWindowFontScale(1.0f);
        ImGui::SameLine(); if (LinkCell(cur.building)) OpenManagedBuilding(cur.building_id);
        ImGui::SameLine(); if (ImGui::SmallButton("Αλλαγή ενοίκου…")) { g_resAptId = cur.apartment_id; g_resAptReq = true; OpenManagedBuilding(cur.building_id); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Νέος ένοικος, αποχώρηση, μετονομασία του διαμερίσματος");
        // who lives in this apartment now (maybe someone else, when this card is of someone who left)
        static Cached<std::vector<DataConn::Resident>> aptStays;
        const auto& here = aptStays.get(std::to_string(cur.apartment_id) + "|" + std::to_string(g_app.conn->dataVersion()), [&] {
            std::vector<DataConn::Resident> v; for (auto& r : g_app.conn->getResidents(cur.building_id, true)) if (r.apartment_id == cur.apartment_id) v.push_back(r); return v; });
        const DataConn::Resident* now = nullptr; for (auto& r : here) if (r.active()) { now = &r; break; }
        ImGui::TextDisabled("Μένει τώρα:"); ImGui::SameLine();
        if (!now) ImGui::TextColored(kColOwed, "κανείς (κενό διαμέρισμα)");
        else if (now->user_id == g_resCardUser) ImGui::TextColored(kColIn, "%s, από %s", now->full_name.c_str(), DateGr(now->start_date).c_str());
        else { ImGui::PushID("nowres"); if (LinkCell(now->full_name.empty() ? std::string("(χωρίς όνομα)") : now->full_name)) OpenResident(now->user_id); ImGui::PopID(); ImGui::SameLine(); ImGui::TextDisabled("(αυτή η καρτέλα: %s, έφυγε %s)", cur.full_name.c_str(), DateGr(cur.end_date).c_str()); }
        if (BeginModalFit("Στοιχεία ενοίκου", nullptr, ImGuiWindowFlags_None)) {
            static TextBuf n, p, e; static char note[300] = ""; static std::string err;
            if (ImGui::IsWindowAppearing()) { n.set(cur.full_name); p.set(cur.phone); e.set(cur.email); std::snprintf(note, sizeof(note), "%s", cur.note.c_str()); err.clear(); }
            ImGui::SetNextItemWidth(280); UiInputText("Ονοματεπώνυμο", n.data, sizeof(n.data));
            ImGui::SetNextItemWidth(280); UiInputNumber("Τηλέφωνο", p.data, sizeof(p.data));
            ImGui::SetNextItemWidth(280); UiInputText("Email", e.data, sizeof(e.data));
            UiInputTextMultiline("Σημείωση", note, sizeof(note), ImVec2(280, 50));
            if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
            if (FormButton("Αποθήκευση", ImVec2(130, 0))) { if (g_app.conn->editResident(cur.id, n.str(), p.str(), e.str(), note)) { g_app.reloadUsers(); ImGui::CloseCurrentPopup(); } else err = g_app.conn->takeLastError(); }
            ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(110, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        if (!cur.note.empty()) ImGui::TextDisabled("Σημείωση: %s", ShowDate(cur.note).c_str());

#if 0   // (the old summary: it counted management fees as «owed to us»; an apartment owes us nothing, only its expenses)
        // ---- the summary: what he owes the fund, what he owes us, what he has paid
        static Cached<DataConn::ShareTotals> stc;
        const auto& T = stc.get(std::to_string(g_resCardUser), [&] { return g_app.conn->shareTotals(-1, ids); });
        const double owes = MoneySub(T.fundCharged, T.fundPaid), feesOwed = MoneySub(T.feeCharged, T.feePaid);
        ImGui::Spacing();
        if (ImGui::BeginTable("rctiles", 3, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); StatTile("Χρωστάει στο αποθεματικό", Eur(owes), owes > 0.005 ? kColOwed : kColIn, owes > 0.005 ? "από χρηματοδοτήσεις" : "εξοφλημένος", ImVec2(ImGui::GetContentRegionAvail().x, 80));
            ImGui::TableNextColumn(); StatTile("Μας χρωστάει (αμοιβές)", Eur(feesOwed), feesOwed > 0.005 ? kColOwed : ImVec4(0.55f, 0.65f, 1.0f, 1), "αμοιβές διαχείρισης", ImVec2(ImGui::GetContentRegionAvail().x, 80));
            ImGui::TableNextColumn(); StatTile("Έχει πληρώσει", Eur(FromCents(ToCents(T.fundPaid) + ToCents(T.feePaid))), kColIn, ("στο αποθεματικό " + Eur(T.fundPaid)).c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 80));
            ImGui::EndTable();
        }
        ImGui::Spacing();
#endif
        // ---- the summary: what the apartment owes the fund, what it still owes in the open month's expenses, what it has paid
        static Cached<std::vector<DataConn::AptCharge>> acc; static Cached<std::vector<DataConn::AptMove>> amc;
        std::string idKey; for (int i : ids) idKey += std::to_string(i) + ",";
        const auto& aCharges = acc.get(idKey, [&] { return g_app.conn->apartmentCharges(ids); });
        const auto& aMoves = amc.get(idKey, [&] { return g_app.conn->apartmentMoves(ids); });
        static std::map<int, std::pair<std::string, std::string>> rcRanges; auto& rcr = rcRanges[g_resCardUser];
        auto inR = [&](const std::string& d) { const std::string x = d.substr(0, 10); return (rcr.first.empty() || x >= rcr.first) && (rcr.second.empty() || x <= rcr.second); };
        auto isCurrent = [](const DataConn::AptCharge& c) { return c.kind == "monthly" && c.status == "open"; };
        long long owFund = 0, owCur = 0, paidAll = 0, paidCur = 0, paidFund = 0;
        for (auto& c : aCharges) if (inR(c.date) && c.balance > 0.005) (isCurrent(c) ? owCur : owFund) += ToCents(c.balance);
        for (auto& m : aMoves) if (inR(m.date)) { paidAll += ToCents(m.paid); (m.toFund ? paidFund : paidCur) += ToCents(m.paid); }
        ImGui::Spacing();
        ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Διάστημα:"); ImGui::SameLine();
        DrawDateRange(("rcdr" + std::to_string(g_resCardUser)).c_str(), rcr.first, rcr.second, true);
        if (ImGui::BeginTable("rctiles2", 3, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); StatTile("Χρωστάει στο αποθεματικό", Eur(FromCents(owFund)), owFund > 0 ? kColOwed : kColIn,
                                               owFund > 0 ? "κλεισμένοι μήνες που κάλυψε το αποθεματικό" : "τίποτα", ImVec2(ImGui::GetContentRegionAvail().x, 92));
            ImGui::TableNextColumn(); StatTile("Χρωστάει στα τρέχοντα έξοδα", Eur(FromCents(owCur)), owCur > 0 ? kColWeOwe : kColIn,
                                               owCur > 0 ? "ο μήνας είναι ακόμα ανοιχτός" : "τίποτα", ImVec2(ImGui::GetContentRegionAvail().x, 92));
            ImGui::TableNextColumn(); StatTile("Έχει πληρώσει", Eur(FromCents(paidAll)), kColIn,
                                               ("τρέχοντα " + Eur(FromCents(paidCur)) + " · αποθεματικό " + Eur(FromCents(paidFund))).c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 92));
            ImGui::EndTable();
        }
        ImGui::Spacing();

        // the charges still open: one row each, paid (all or part) right there, with his receipt
        struct OpenRow { Payment c; std::string kind; int building = -1, op = -1; };
        static Cached<std::vector<OpenRow>> oc;
        const auto& open = oc.get(std::to_string(g_resCardUser), [&] {
            std::vector<OpenRow> out;
            for (int uid : ids) for (auto& c : g_app.conn->getOpenCharges(uid)) {
                if (c.joint_op_id <= 0) continue;                      // only what belongs to the building's fund / our fees
                JointOp op = g_app.conn->getJointOpById(c.joint_op_id);
                out.push_back({c, op.kind, op.building_id, op.id});
            }
            std::sort(out.begin(), out.end(), [](const OpenRow& a, const OpenRow& b) { return std::tie(a.c.year, a.c.month, a.c.day) < std::tie(b.c.year, b.c.month, b.c.day); });
            return out; });
        // his payments, newest first, with what each one paid and its receipt
        struct PayRow { MoneyPayment m; std::string what; };
        static Cached<std::vector<PayRow>> pcache;
        const auto& pays = pcache.get(std::to_string(g_resCardUser), [&] {
            std::vector<PayRow> out;
            for (int uid : ids) for (auto& m : g_app.conn->getMoneyForUser(uid)) {
                if (m.direction != "in") continue;
                std::string what; bool joint = false;
                for (auto& al : g_app.conn->getAllocationsForMoney(m.id)) {
                    Payment c = g_app.conn->getPaymentById(al.charge_id);
                    if (c.joint_op_id <= 0) continue;
                    joint = true; what += (what.empty() ? "" : " · ") + ChargeLabel(c) + " (" + Eur(al.amount) + ")";
                }
                if (joint) out.push_back({m, what});
            }
            for (auto& v : g_app.conn->apartmentMoves(ids)) if (v.payment_id < 0) {      // given through the building, before the month was analysed
                MoneyPayment m; m.pay_date = v.date; m.amount = v.paid; m.direction = "in";
                out.push_back({m, "Έξοδα " + ShowDate(v.ym) + " · μέσω πολυκατοικίας, πριν την ανάλυση"});
            }
            std::sort(out.begin(), out.end(), [](const PayRow& a, const PayRow& b) { return a.m.pay_date != b.m.pay_date ? a.m.pay_date > b.m.pay_date : a.m.id > b.m.id; });
            return out; });

        if (ImGui::BeginTabBar("rctabs")) {
            if (ImGui::BeginTabItem("Επισκόπηση")) {
                ImGui::BeginChild("cardbody", ImVec2(0, 0), ImGuiChildFlags_None);
                DrawDetailsBox("rcapt", "Διαμέρισμα", { { "Πολυκατοικία", cur.building }, { "Διαμέρισμα", cur.apartment },
                    { "Ένοικος σήμερα", now ? now->full_name : std::string("κανείς") }, { "Από", now ? DateGr(now->start_date) : std::string() } }, {});
                ImGui::Spacing();
                {   static Cached<std::string> xc;
                    const std::string& xj = xc.get(std::to_string(cur.apartment_id), [&] { for (auto& a : g_app.conn->getApartmentsForBuilding(cur.building_id)) if (a.id == cur.apartment_id) return a.extra_json; return std::string(); });
                    std::vector<std::pair<std::string, std::string>> xr; for (auto& kv : ExtraFromJson(xj)) xr.push_back(kv);
                    DrawDetailsBox("rcextra", "Επιπλέον στοιχεία διαμερίσματος", xr, [&] { OpenAptExtra(cur.apartment_id, cur.apartment, xj); }); }
                ImGui::Spacing();
                DrawDetailsBox("rcres", "Ένοικος", { { "Ονοματεπώνυμο", cur.full_name }, { "Τηλέφωνο", cur.phone }, { "Email", cur.email },
                    { "Μένει από", DateGr(cur.start_date) }, { "Έφυγε", cur.active() ? std::string("μένει ακόμα") : DateGr(cur.end_date) }, { "Σημείωση", cur.note } },
                    [] { editRes = true; });
                ImGui::Spacing(); SectionTitle("Όλοι οι ένοικοι του διαμερίσματος");
                {   // every stay in the apartment, on the list module
                    static const ListColDef cols[] = { LC("Ένοικος"), LC("Από"), LC("Έως"), LC("Έφυγε χρωστώντας") };
                    static ListView g;
                    auto text = [](const auto& r, int c) -> std::string {
                        switch (c) { case 0: return r.full_name; case 1: return DateGr(r.start_date); case 2: return r.active() ? std::string("μένει τώρα") : DateGr(r.end_date);
                                     case 3: return r.exit_owed > 0.005 ? Eur(r.exit_owed) : std::string(); }
                        return std::string(); };
                    auto cell = [&](const auto& r, int c) {
                        ImGui::PushID(r.id);
                        switch (c) {
                        case 0: if (r.user_id == g_resCardUser) ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.35f, 1), "%s (αυτή η καρτέλα)", r.full_name.c_str()); else if (LinkCell(r.full_name)) OpenResident(r.user_id); break;
                        case 1: CellText(DateGr(r.start_date).c_str()); break;
                        case 2: if (r.active()) ImGui::TextColored(kColIn, "μένει τώρα"); else CellText(DateGr(r.end_date).c_str()); break;
                        case 3: if (r.exit_owed > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(r.exit_owed).c_str()); else ImGui::TextDisabled("—"); break;
                        }
                        ImGui::PopID(); };
                    DrawMiniList("apt_stays", g, cols, 4, here, text, cell, [](const auto&) {});
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            char t1[64]; std::snprintf(t1, sizeof(t1), "Χρέη (%d)###rco", (int)open.size());     // (was «Οφειλές»)
            if (false && ImGui::BeginTabItem(t1)) {      // (the old list: hidden, the new «Χρέη» is below)
                if (open.empty()) { ImGui::Spacing(); ImGui::TextColored(kColIn, "Δεν χρωστάει τίποτα."); }
                else {
                    ImGui::TextDisabled((kReceipts ? "Ό,τι μένει απλήρωτο. «Πληρωμή» = καταχώριση πληρωμής (όλο ή μέρος) με απόδειξη στο όνομά του." : "Ό,τι μένει απλήρωτο. «Πληρωμή» = καταχώριση πληρωμής (όλο ή μέρος)."));
                    {
                        // tick what to collect (all ticked to start with), then «Είσπραξη επιλεγμένων»: one payment over them, like a client's
                        static std::map<int, std::set<int>> unticked; std::set<int>& off = unticked[g_resCardUser];
                        long long selC = 0; int selN = 0; for (auto& o : open) if (!off.count(o.c.id)) { selC += ToCents(o.c.balance); selN++; }
                        if (ImGui::SmallButton("Όλα")) off.clear();
                        ImGui::SameLine(); if (ImGui::SmallButton("Κανένα")) for (auto& o : open) off.insert(o.c.id);
                        ImGui::SameLine(0, 16);
                        ImGui::BeginDisabled(selN == 0);
                        char cb[96]; std::snprintf(cb, sizeof cb, "Είσπραξη επιλεγμένων (%d · %s)", selN, Eur(FromCents(selC)).c_str());
                        if (FormButton(cb)) {
                            std::map<int, std::set<int>> byUser; for (auto& o : open) if (!off.count(o.c.id)) byUser[o.c.user_id].insert(o.c.id);
                            if (!byUser.empty()) { auto& [uid, set] = *byUser.begin(); std::set<int> pick = set;
                                OpenRecordPaymentWhere(uid, [pick](const Payment& c) { return pick.count(c.id) > 0; }, true); }
                        }
                        ImGui::EndDisabled();
                        static const ListColDef cols[7] = { { "Είσπραξη", ImGuiTableColumnFlags_WidthFixed, 70.0f, false }, LC("Ημ/νία"), LC("Για"), LC("Χρέωση"), LC("Πλήρωσε"), LC("Μένει"), LCA };
                        static std::map<int, ListView> gs; ListView& g = gs[g_resCardUser];
                        auto iso = [](int y, int m, int d) { char b[16]; std::snprintf(b, sizeof(b), "%04d-%02d-%02d", y, m, d); return std::string(b); };
                        auto kindName = [](const auto& o) { return std::string(o.kind == "fee" ? "Αμοιβή" : o.kind == "contribution" ? "Χρηματοδότηση" : "Παλιό έξοδο"); };
                        auto text = [&](const auto& o, int c) -> std::string {
                            if (c-- == 0) return std::string();
                            switch (c) { case 0: return iso(o.c.year, o.c.month, o.c.day); case 1: return kindName(o) + " " + ChargeLabel(o.c); case 2: return Eur(o.c.amount_due);
                                         case 3: return Eur(o.c.amount_paid); case 4: return Eur(o.c.balance); default: return ""; } };
                        auto cell = [&](const auto& o, int c) {
                            if (c-- == 0) { bool on = !off.count(o.c.id); if (ImGui::Checkbox("##pick", &on)) { if (on) off.erase(o.c.id); else off.insert(o.c.id); } return; }
                            const bool fee = o.kind == "fee";
                            switch (c) {
                                case 0: CellText(DateGr(o.c.year, o.c.month, o.c.day).c_str()); break;
                                case 1: ImGui::TextColored(fee ? ImVec4(0.55f, 0.65f, 1.0f, 1) : o.kind == "contribution" ? kColIn : kColOwed, "%s", kindName(o).c_str());
                                        ImGui::SameLine(); CellText(ChargeLabel(o.c).c_str()); break;
                                case 2: CellText(Eur(o.c.amount_due).c_str()); break;
                                case 3: MoneyCell(ToCents(o.c.amount_paid), kColIn); break;
                                case 4: ImGui::TextColored(kColOwed, "%s", Eur(o.c.balance).c_str()); break;
                                default: if (ImGui::SmallButton("Πληρωμή")) OpenRecordPaymentFor(o.c); } };
                        auto text_num_rcopen = [&](const auto& o, int c) -> double {
                            if (c-- == 0) return std::nan("");
                            switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return (double)(o.c.amount_due);
                                         case 3: return (double)(o.c.amount_paid); case 4: return (double)(o.c.balance); default: return std::nan(""); }  return std::nan(""); };
                        g.Numbers({ {3, LN_MONEY, true}, {4, LN_MONEY, false}, {5, LN_MONEY, false} });
                        
                        DrawMiniListN("rcopen", g, cols, 7, open, text, cell, [](const auto& o) { g_mgSel = o.building; g_expenseOpen = -o.op; GoToPage(PAGE_JOINT); }, text_num_rcopen);
                    }
                }
                ImGui::EndTabItem();
            }
            // ---- «Χρέη»: what is still unpaid, in two clear groups: the open month's expenses, and what is owed to the fund
            {
                using AC = DataConn::AptCharge;
                std::vector<AC> cur, fund;
                for (auto& c : aCharges) if (c.balance > 0.005 && inR(c.date)) (isCurrent(c) ? cur : fund).push_back(c);
                char tdebt[64]; std::snprintf(tdebt, sizeof(tdebt), "Χρέη (%d)###rco", (int)(cur.size() + fund.size()));
                if (ImGui::BeginTabItem(tdebt)) {
                    if (cur.empty() && fund.empty()) { ImGui::Spacing(); ImGui::TextColored(kColIn, "Δεν χρωστάει τίποτα."); }
                    else {
                        std::set<int>& pick = g_resPicked;
                        long long selC = 0; int selN = 0;
                        for (auto* v : { &cur, &fund }) for (auto& c : *v) if (pick.count(c.charge_id)) { selC += ToCents(c.balance); selN++; }
                        ImGui::TextDisabled("Κλικ στις γραμμές που πληρώνει τώρα· μία πληρωμή για όλες όσες έχουν τικ.");
                        if (ImGui::SmallButton("Όλα")) { for (auto* v : { &cur, &fund }) for (auto& c : *v) pick.insert(c.charge_id); }
                        ImGui::SameLine(); if (ImGui::SmallButton("Κανένα")) pick.clear();
                        ImGui::SameLine(); if (ImGui::SmallButton("Μόνο τρέχοντα")) { pick.clear(); for (auto& c : cur) pick.insert(c.charge_id); }
                        ImGui::SameLine(); if (ImGui::SmallButton("Μόνο αποθεματικό")) { pick.clear(); for (auto& c : fund) pick.insert(c.charge_id); }
                        ImGui::SameLine(0, 16);
                        ImGui::BeginDisabled(selN == 0);
                        char cb[96]; std::snprintf(cb, sizeof cb, "Είσπραξη επιλεγμένων (%d · %s)", selN, Eur(FromCents(selC)).c_str());
                        if (FormButton(cb)) {
                            std::map<int, std::set<int>> byUser;
                            for (auto* v : { &cur, &fund }) for (auto& c : *v) if (pick.count(c.charge_id)) byUser[c.user_id].insert(c.charge_id);
                            OpenRecordPaymentBills(byUser, g_app.userName(byUser.begin()->first));
                        }
                        ImGui::EndDisabled();
                        static bool whyLinked = false;      // the press was on the reason: the row is not ticked too
                        enum { D_PICK, D_YM, D_WHY, D_DUE, D_PAID, D_LEFT, D_ACT, D_N };
                        static const ListColDef cols[D_N] = { { "Επιλογή", ImGuiTableColumnFlags_WidthFixed, 0.0f, false }, LC("Μήνας"), LC("Αιτία"), LC("Μερίδιο"), LC("Πλήρωσε"), LC("Μένει"), LCA };
                        auto text = [](const AC& c, int k) -> std::string {
                            switch (k) { case D_YM: return c.ym; case D_WHY: return c.label; case D_DUE: return Eur(c.due); case D_PAID: return Eur(c.paid); case D_LEFT: return Eur(c.balance); default: return ""; } };
                        auto num = [](const AC& c, int k) -> double { return k == D_DUE ? c.due : k == D_PAID ? c.paid : k == D_LEFT ? c.balance : std::nan(""); };
                        auto drawGroup = [&](const char* id, const char* title, const char* hint, const ImVec4& col, std::vector<AC>& rows, std::map<int, ListView>& gs) {
                            if (rows.empty()) return;
                            long long t = 0; for (auto& c : rows) t += ToCents(c.balance);
                            ImGui::Spacing(); SectionTitle(title); ImGui::SameLine(); ImGui::TextColored(col, "%s", Eur(FromCents(t)).c_str());
                            ImGui::TextDisabled("%s", hint);
                            ListView& g = gs[g_resCardUser]; g.Numbers({ {D_DUE, LN_MONEY, true}, {D_PAID, LN_MONEY, true}, {D_LEFT, LN_MONEY, true} });
                            DrawMiniListN(id, g, cols, D_N, rows, text, [&](const AC& c, int k) {
                                const bool on = pick.count(c.charge_id) > 0;
                                switch (k) {
                                    case D_PICK: TickMark(on); break;      // the row's click turns it
                                    case D_YM: if (on) { ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(60, 130, 215, 60)); ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.35f, 1), "%s", ShowDate(c.ym).c_str()); } else CellText(ShowDate(c.ym).c_str()); break;
                                    case D_WHY: ImGui::PushID(c.charge_id); if (c.bill_id > 0) { if (LinkCell(c.label)) { whyLinked = true; OpenBillWindowById(c.bill_id, c.building_id, c.ym); } } else CellText(c.label.c_str()); ImGui::PopID(); break;
                                    case D_DUE: CellText(Eur(c.due).c_str()); break;
                                    case D_PAID: if (c.paid > 0.005) ImGui::TextColored(kColIn, "%s", Eur(c.paid).c_str()); else ImGui::TextDisabled("—"); break;
                                    case D_LEFT: ImGui::TextColored(col, "%s", Eur(c.balance).c_str()); break;
                                    default: ImGui::PushID(c.charge_id); if (ImGui::SmallButton("Πληρωμή")) { const int cid = c.charge_id; OpenRecordPaymentWhere(c.user_id, [cid](const Payment& p) { return p.id == cid; }, true); } ImGui::PopID();
                                } },
                                [&](const AC& c) { if (whyLinked) { whyLinked = false; return; } if (!pick.erase(c.charge_id)) pick.insert(c.charge_id); }, num);
                        };
                        whyLinked = false;
                        static std::map<int, ListView> gCur, gFund;
                        drawGroup("rcdebtcur", "Τρέχοντα έξοδα (ο μήνας είναι ανοιχτός)", "Πληρωμή εδώ = μπαίνει στα έξοδα του μήνα (ανεβάζει την πράσινη μπάρα).", kColWeOwe, cur, gCur);
                        drawGroup("rcdebtfund", "Προς το αποθεματικό (κλεισμένοι μήνες, χρηματοδοτήσεις)", "Το αποθεματικό τα κάλυψε· πληρωμή εδώ = επιστρέφει στο αποθεματικό.", kColOwed, fund, gFund);
                    }
                    ImGui::EndTabItem();
                }
            }
            // ---- «Κινήσεις»: every payment, by what it paid: the open month's expenses, or older debts (and where the money went)
            if (ImGui::BeginTabItem("Κινήσεις")) {
                using AM = DataConn::AptMove;
                static std::map<int, int> catSel; int& cat = catSel[g_resCardUser];
                auto catOf = [](const AM& m) { return m.kind == "monthly" && !m.toFund ? 1 : 2; };
                long long sum[3] = { 0, 0, 0 }; int cnt[3] = { 0, 0, 0 };
                std::vector<AM> rows;
                for (auto& m : aMoves) if (inR(m.date)) { const int k = catOf(m); sum[0] += ToCents(m.paid); sum[k] += ToCents(m.paid); cnt[0]++; cnt[k]++; if (cat == 0 || cat == k) rows.push_back(m); }
                const char* names[3] = { "Όλες", "Τρέχοντα έξοδα", "Παλιές οφειλές" };
                for (int k = 0; k < 3; k++) {
                    if (k) ImGui::SameLine();
                    char b[96]; std::snprintf(b, sizeof b, "%s (%d · %s)###rcmcat%d", names[k], cnt[k], Eur(FromCents(sum[k])).c_str(), k);
                    const bool sel = cat == k;
                    if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.26f, 0.45f, 0.70f, 1));
                    if (ImGui::Button(b)) cat = k;
                    if (sel) ImGui::PopStyleColor();
                }
                ImGui::TextDisabled("Τρέχοντα: πληρωμή για τον ανοιχτό μήνα (μένει στα έξοδά του). Παλιές: για μήνα που έκλεισε ή χρηματοδότηση (πάει στο αποθεματικό).");
                enum { M_DATE, M_CAT, M_YM, M_WHY, M_PAID, M_OF, M_AFTER, M_TO, M_REC, M_N };
                static const ListColDef cols[M_N] = { LC("Ημ/νία"), LC("Κατηγορία"), LC("Μήνας"), LC("Αιτία"), LC("Πλήρωσε"), LC("Από (χρωστούσε / χρέωση)"), LC("Μένει μετά"), LC("Πήγε σε"), LC("Απόδειξη") };
                auto catName = [&](const AM& m) -> std::string { return catOf(m) == 1 ? "Τρέχοντα έξοδα" : m.kind == "contribution" ? "Χρηματοδότηση" : m.kind == "monthly" ? "Παλιά οφειλή μήνα" : "Παλιά χρέωση"; };
                auto toName = [](const AM& m) -> std::string { return m.toFund ? std::string("Αποθεματικό") : m.kind == "monthly" ? "Έξοδα " + ShowDate(m.ym) : std::string("—"); };
                auto text = [&](const AM& m, int k) -> std::string {
                    switch (k) { case M_DATE: return m.date; case M_CAT: return catName(m); case M_YM: return m.ym; case M_WHY: return m.label; case M_PAID: return Eur(m.paid);
                                 case M_OF: return Eur(m.before) + " / " + Eur(m.due); case M_AFTER: return Eur(MoneySub(m.before, m.paid)); case M_TO: return toName(m);
                                 default: return m.receipt_id > 0 ? "Απόδειξη" : ""; } };
                auto num = [](const AM& m, int k) -> double { return k == M_PAID ? m.paid : k == M_AFTER ? MoneySub(m.before, m.paid) : std::nan(""); };
                static std::map<int, ListView> gs; ListView& g = gs[g_resCardUser]; g.Numbers({ {M_PAID, LN_MONEY, true}, {M_AFTER, LN_MONEY, false} });
                if (rows.empty()) { ImGui::Spacing(); ImGui::TextDisabled("Καμία πληρωμή στο διάστημα."); }
                else DrawMiniListN("rcmoves", g, cols, M_N, rows, text, [&](const AM& m, int k) {
                    const bool c1 = catOf(m) == 1;
                    switch (k) {
                        case M_DATE: CellText(DateGr(m.date).c_str()); break;
                        case M_CAT: ImGui::TextColored(c1 ? kColWeOwe : kColOwed, "%s", catName(m).c_str()); break;
                        case M_YM: CellText(ShowDate(m.ym).c_str()); break;
                        case M_WHY: CellText(m.label.c_str()); break;
                        case M_PAID: ImGui::TextColored(kColIn, "%s", Eur(m.paid).c_str()); break;
                        case M_OF: ImGui::Text("%s", Eur(m.before).c_str()); ImGui::SameLine(0, 4); ImGui::TextDisabled("/ %s", Eur(m.due).c_str()); break;
                        case M_AFTER: { const double a = MoneySub(m.before, m.paid); if (a > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(a).c_str()); else ImGui::TextColored(kColIn, "εξοφλήθηκε"); break; }
                        case M_TO: ImGui::TextColored(m.toFund ? ImVec4(0.55f, 0.80f, 1.0f, 1) : kColWeOwe, "%s", toName(m).c_str()); break;
                        default: ImGui::PushID(m.payment_id * 7 + m.charge_id); if (m.receipt_id > 0) { if (LinkCell("Απόδειξη")) OpenReceiptView(m.receipt_id); } else ImGui::TextDisabled("—"); ImGui::PopID();
                    } }, [](const AM& m) { if (m.receipt_id > 0) OpenReceiptView(m.receipt_id); }, num);
                ImGui::EndTabItem();
            }
            if (false && ImGui::BeginTabItem("Κινήσεις##old")) {      // (the old list by action: hidden)
                ImGui::TextDisabled("Κάθε χρηματοδότηση και αμοιβή που τον αφορά: σύνολο, το μερίδιό του, τι πλήρωσε, τι μένει.");
        enum { RC_DATE, RC_KIND, RC_WHY, RC_TOTAL, RC_SHARE, RC_PAID, RC_OWED, RC_RECEIPT, RC_COUNT };
        static const ListColDef cols[RC_COUNT] = {
            { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },              { "Ενέργεια", ImGuiTableColumnFlags_WidthFixed, 150.0f, false },
            { "Αιτία", ImGuiTableColumnFlags_WidthFixed, 230.0f, true },               { "Σύνολο ενέργειας", ImGuiTableColumnFlags_WidthFixed, 125.0f, true },
            { "Το μερίδιό του", ImGuiTableColumnFlags_WidthFixed, 115.0f, true },      { "Πλήρωσε", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },
            { "Χρωστάει", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },             { "Απόδειξη", ImGuiTableColumnFlags_WidthFixed, 110.0f, false } };
        static std::map<int, ListModel<JointShare>> models;
        ListModel<JointShare>& mdl = models[g_resCardUser];
        mdl.Init(RC_COUNT, {{RC_DATE, false}}, 20);
        mdl.g.DrawClearFilters();
        const auto& pg = mdl.LoadT(std::to_string(g_resCardUser),
            [&](const SortSpec& s, int off, int lim) { return g_app.conn->pageShareRows(-1, ids, MapSort(s, {{RC_DATE, 0}, {RC_WHY, 1}, {RC_TOTAL, 4}, {RC_SHARE, 5}, {RC_PAID, 6}, {RC_OWED, 7}}), off, lim); },
            [&] { return g_app.conn->countShareRows(-1, ids); },
        [](const JointShare& s, int c) -> std::string { switch (c) { case RC_DATE: return DateGr(s.op_date); case RC_WHY: return s.op_label; case RC_TOTAL: return Eur(s.op_total); case RC_SHARE: return Eur(s.amount); case RC_PAID: return Eur(std::min(s.paid, s.amount)); case RC_OWED: return Eur(MoneySub(s.amount, std::min(s.paid, s.amount))); default: return ""; } }, RC_COUNT);
        // the kind of each action and his latest receipt on it: only for the rows on this page
        struct Extra { std::string kind; int building = -1, receipt = -1; };
        static std::map<std::string, Cached<std::map<int, Extra>>> xc;
        const auto& X = xc[std::to_string(g_resCardUser)].get(std::to_string(mdl.g.pager.offset) + "|" + SortKeyStr(mdl.g.sort.keys), [&] {
            std::map<int, Extra> r;
            for (auto& s : pg.rows) {
                JointOp op = g_app.conn->getJointOpById(s.op_id);
                Extra e; e.kind = op.kind; e.building = op.building_id;
                for (int cid : g_app.conn->getJointOpCharges(s.op_id)) {
                    Payment c = g_app.conn->getPaymentById(cid);
                    if (c.user_id != s.user_id) continue;
                    for (auto& mp : g_app.conn->getMoneyForCharge(cid)) if (mp.receipt_id > 0) e.receipt = mp.receipt_id;
                }
                r[s.id] = e;
            }
            return r; });
        float h = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
        mdl.g.Numbers({ {RC_SHARE, LN_MONEY, true}, {RC_PAID, LN_MONEY, false}, {RC_OWED, LN_MONEY, false} });
        mdl.numOf = [](const JointShare& x, int c) -> double { const double pd = std::min(x.paid, x.amount); return c == RC_SHARE ? x.amount : c == RC_PAID ? pd : c == RC_OWED ? x.amount - pd : std::nan(""); };
        mdl.dbTotals = [=] { const auto v = g_app.conn->sumShareRows(-1, ids); return v.size() < 3 ? std::vector<double>{} : ListDbSums({ {RC_SHARE, v[0]}, {RC_PAID, v[1]}, {RC_OWED, v[2]} }); };
        if (mdl.g.Begin("resident_card", "rcacts", cols, RC_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
            auto P = [&](int c) { return mdl.g.Pos(c); };
            for (auto& s : pg.rows) {
                auto xi = X.find(s.id); Extra e = xi != X.end() ? xi->second : Extra{};
                const bool fee = e.kind == "fee";
                std::string kind = fee ? "Αμοιβή διαχείρισης" : e.kind == "contribution" ? "Χρηματοδότηση" : "Παλιό έξοδο (χρεώθηκε)";
                double paid = std::min(s.paid, s.amount), left = MoneySub(s.amount, paid);
                ImGui::PushID(s.id); mdl.g.Row();
                ImGui::TableSetColumnIndex(P(RC_DATE)); CellText(DateGr(s.op_date).c_str());
                ImGui::TableSetColumnIndex(P(RC_KIND)); ImGui::TextColored(fee ? ImVec4(0.55f, 0.65f, 1.0f, 1) : (e.kind == "contribution" ? kColIn : kColOut), "%s", kind.c_str());
                ImGui::TableSetColumnIndex(P(RC_WHY));
                if (LinkCell(s.op_label)) { g_mgSel = e.building; g_expenseOpen = -s.op_id; GoToPage(PAGE_JOINT); }      // the action's report: everybody's part
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Η ενέργεια: σύνολο και κατανομή σε όλους τους ενοίκους");
                ImGui::TableSetColumnIndex(P(RC_TOTAL)); ImGui::TextDisabled("%s", Eur(s.op_total).c_str());
                ImGui::TableSetColumnIndex(P(RC_SHARE)); CellText(Eur(s.amount).c_str());
                ImGui::TableSetColumnIndex(P(RC_PAID)); if (paid > 0.005) ImGui::TextColored(kColIn, "%s", Eur(paid).c_str()); else ImGui::TextDisabled("—");
                ImGui::TableSetColumnIndex(P(RC_OWED)); if (left > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(left).c_str()); else ImGui::TextDisabled("—");
                ImGui::TableSetColumnIndex(P(RC_RECEIPT)); if (e.receipt > 0) { if (LinkCell("Απόδειξη")) OpenReceiptView(e.receipt); } else if (paid > 0.005) ImGui::TextColored(kColOwed, "χωρίς"); else ImGui::TextDisabled("—");
                ImGui::PopID();
            }
            mdl.g.End();
        }
        DrawPager(mdl.g.pager, "rcactpg");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Στατιστικά")) {        // what the apartment was charged and paid, month by month
                static std::map<int, Cached<std::vector<JointShare>>> sc;
                const auto& all = sc[g_resCardUser].get(std::to_string(g_app.conn->dataVersion()), [&] { return g_app.conn->pageShareRows(-1, ids, SortSpec{{0, false}}, 0, 100000); });
                struct M { std::string ym; int n = 0; long long amt = 0, paid = 0; };
                std::map<std::string, M> bym; long long A = 0, P = 0;
                for (auto& x : all) { const std::string ym = x.op_date.substr(0, 7); auto& m = bym[ym]; m.ym = ym; m.n++; m.amt += ToCents(x.amount); m.paid += std::min(ToCents(x.paid), ToCents(x.amount)); A += ToCents(x.amount); P += std::min(ToCents(x.paid), ToCents(x.amount)); }
                if (ImGui::BeginTable("rcstattiles", 4, ImGuiTableFlags_SizingStretchSame)) {
                    ImGui::TableNextRow(); const ImVec2 ts(ImGui::GetContentRegionAvail().x, 70);
                    ImGui::TableNextColumn(); StatTile("Χρεώθηκε", Eur(FromCents(A)), kColLink, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
                    ImGui::TableNextColumn(); StatTile("Πλήρωσε", Eur(FromCents(P)), kColIn, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
                    ImGui::TableNextColumn(); StatTile("Χρωστάει", Eur(FromCents(A - P)), A > P ? kColOwed : kColIn, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
                    ImGui::TableNextColumn(); StatTile("Πληρώνει στην ώρα", A > 0 ? std::to_string((int)std::lround(100.0 * P / A)) + "%" : std::string("—"), kColLink, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70));
                    (void)ts; ImGui::EndTable();
                }
                std::vector<M> v; for (auto& [k, m] : bym) v.push_back(m); std::reverse(v.begin(), v.end());
                static std::map<int, ListView> sg; static const ListColDef cols[4] = { LC("Μήνας"), LC("Χρεώσεις"), LC("Χρεώθηκε"), LC("Πλήρωσε / χρεώθηκε") };
                auto text = [](const M& m, int c) -> std::string { switch (c) { case 0: return ShowDate(m.ym); case 1: return std::to_string(m.n); case 2: return Eur(FromCents(m.amt)); default: return Eur(FromCents(m.paid)) + " / " + Eur(FromCents(m.amt)); } };
                sg[g_resCardUser].Numbers({ {2, LN_MONEY, true} });
                ImGui::Spacing(); SectionTitle("Ανά μήνα");
                DrawMiniListN("rcstats", sg[g_resCardUser], cols, 4, v, text, [&](const M& m, int c) {
                        if (c == 3) ImGui::TextColored(m.paid >= m.amt ? kColIn : kColOwed, "%s", text(m, c).c_str()); else CellText(text(m, c).c_str()); },
                    [](const M&) {}, [](const M& m, int c) -> double { return c == 2 ? FromCents(m.amt) : c == 1 ? (double)m.n : std::nan(""); });
                ImGui::EndTabItem();
            }
            char t3[64]; std::snprintf(t3, sizeof(t3), "Πληρωμές (%d)###rcp", (int)pays.size());
            if (ImGui::BeginTabItem(t3)) {
                if (pays.empty()) { ImGui::Spacing(); ImGui::TextDisabled("Καμία πληρωμή ακόμα."); }
                else {
                    ImGui::TextDisabled("Κάθε πληρωμή του: πότε, πόσα, με ποιον τρόπο, τι εξόφλησε και η απόδειξή της.");
                    {
                        static const ListColDef cols[5] = { LC("Ημ/νία"), LC("Ποσό"), LC("Τρόπος"), LC("Εξόφλησε"), LC("Απόδειξη") };
                        static std::map<int, ListView> gs; ListView& g = gs[g_resCardUser];
                        auto text = [](const auto& p, int c) -> std::string {
                            switch (c) { case 0: return ShowDate(p.m.pay_date); case 1: return Eur(p.m.amount); case 2: return p.m.id < 0 ? std::string("μέσω πολυκατοικίας") : ReceiptMethodName(p.m.method); case 3: return p.what; default: return p.m.id < 0 ? "της πολυκατοικίας" : p.m.receipt_id > 0 ? "με απόδειξη" : "χωρίς απόδειξη"; } };
                        auto cell = [](const auto& p, int c) {
                            switch (c) {
                                case 0: CellText(DateGr(p.m.pay_date).c_str()); break;
                                case 1: ImGui::TextColored(kColIn, "%s", Eur(p.m.amount).c_str()); break;
                                case 2: CellText(p.m.id < 0 ? "μέσω πολυκατοικίας" : ReceiptMethodName(p.m.method).c_str()); break;
                                case 3: CellText(p.what.c_str()); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ShowDate(p.what).c_str()); break;
                                default: if (p.m.id < 0) ImGui::TextDisabled("της πολυκατοικίας"); else if (p.m.receipt_id > 0) ImGui::TextDisabled("Προβολή ►"); else ImGui::TextColored(kColOwed, "χωρίς απόδειξη"); } };
                        auto text_num_rcpays = [&](const auto& p, int c) -> double {
                            switch (c) { case 0: return std::nan(""); case 1: return (double)(p.m.amount); case 2: return std::nan(""); case 3: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
                        g.Numbers({ {1, LN_MONEY, true} });
                        DrawMiniListN("rcpays", g, cols, 5, pays, text, cell, [](const auto& p) { if (p.m.receipt_id > 0) OpenReceiptView(p.m.receipt_id); }, text_num_rcpays);
                    }
                }
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
    if (!open) { g_resCardUser = -1; lastShown = -1; }
}

// A header row of groups over the table's columns (an action and its sub-columns): the label spans its columns.
struct ColGroup { int first = 0, n = 1; std::string label, tip; ImVec4 col = ImVec4(1, 1, 1, 1); int open = 0; };
static void GroupHeaderRow(const std::vector<ColGroup>& groups) {
    ImGuiTable* t = ImGui::GetCurrentTable();
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    for (auto& g : groups) {
        ImGui::TableSetColumnIndex(g.first);
        ImRect a = ImGui::TableGetCellBgRect(t, g.first), b = ImGui::TableGetCellBgRect(t, g.first + g.n - 1);
        ImVec2 mn(a.Min.x, a.Min.y), mx(b.Max.x, a.Max.y);
        // inside the table, and never over its frozen columns
        float lo = t->InnerClipRect.Min.x, hi = t->InnerClipRect.Max.x;
        if (t->FreezeColumnsCount > 0 && g.first >= t->FreezeColumnsCount) lo = std::max(lo, ImGui::TableGetCellBgRect(t, t->FreezeColumnsCount - 1).Max.x);
        mn.x = std::max(mn.x, lo); mx.x = std::min(mx.x, hi);
        if (mx.x <= mn.x + 1) continue;                      // scrolled out of sight
        ImGui::PushClipRect(mn, mx, false);
        ImGui::GetWindowDrawList()->AddRectFilled(mn, mx, ImGui::GetColorU32(ImGuiCol_TableHeaderBg));
        ImGui::SetCursorScreenPos(ImVec2(mn.x + ImGui::GetStyle().CellPadding.x, ImGui::GetCursorScreenPos().y));
        ImGui::TextColored(g.col, "%s", ShowDate(g.label).c_str());
        ImGui::PopClipRect();
        if (ImGui::IsMouseHoveringRect(mn, mx) && ImGui::IsWindowHovered()) {
            if (!g.tip.empty()) ImGui::SetTooltip("%s", g.tip.c_str());
            if (g.open != 0 && ImGui::IsMouseClicked(0)) g_expenseOpen = g.open;
        }
        ImGui::GetWindowDrawList()->AddLine(ImVec2(mn.x, mn.y), ImVec2(mn.x, mx.y), ImGui::GetColorU32(ImGuiCol_TableBorderStrong));
    }
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    for (int c = 0; c < ImGui::TableGetColumnCount(); c++) { ImGui::TableSetColumnIndex(c); ImGui::TableHeader(ImGui::TableGetColumnName(c)); }
}
static void CompletionBar(long long paid, long long total, const std::string& text = "") {
    if (total <= 0) { ImGui::TextDisabled("—"); return; }
    float f = (float)std::min(1.0, (double)paid / (double)total);
    char b[96]; int pct = (int)(f * 100.0f + 0.5f) - (paid < total && f > 0.995f ? 1 : 0);
    if (text.empty()) std::snprintf(b, sizeof(b), "%d%%", pct); else std::snprintf(b, sizeof(b), "%s  %d%%", text.c_str(), pct);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, f >= 0.999f ? kColIn : kColOwed);
    ImGui::ProgressBar(f, ImVec2(-1, 0), b);
    ImGui::PopStyleColor();
}

// ---- Μηνιαία εικόνα: the building one month at a time (the client works in months).
// On top the fund's month: each expense (its cost), each funding (total, paid, owed, completion), our fees (shown, not
// in the fund), then the fund and what residents owed it at the start, the month's totals, and the same at the end:
//     fund + owed (end) = fund + owed (start) - expenses + fundings + residents' shares of expenses ± corrections.
// Below, every resident: for each expense and funding the total, his share, what he paid by the month's end, what he
// owes; optionally what earlier months left unpaid, carried in; and what he owes in total.
static std::string MonthAdd(const std::string& ym, int d) {
    int y = std::atoi(ym.substr(0, 4).c_str()), m = std::atoi(ym.substr(5, 2).c_str()) - 1 + d;
    y += m >= 0 ? m / 12 : -((11 - m) / 12); m = ((m % 12) + 12) % 12;
    char b[16]; std::snprintf(b, sizeof(b), "%04d-%02d", y, m + 1); return b;
}
static std::string MonthTitle(const std::string& ym) {
    static const char* n[] = { "Ιανουάριος", "Φεβρουάριος", "Μάρτιος", "Απρίλιος", "Μάιος", "Ιούνιος",
                               "Ιούλιος", "Αύγουστος", "Σεπτέμβριος", "Οκτώβριος", "Νοέμβριος", "Δεκέμβριος" };
    int m = std::atoi(ym.substr(5, 2).c_str());
    return std::string(m >= 1 && m <= 12 ? n[m - 1] : "?") + " " + ym.substr(0, 4);
}
static void DrawMonthlyTab(int bid) {
    const std::string thisMonth = CurrentDateString().substr(0, 7);
    static std::map<int, std::string> months; static bool carry = true;
    std::string& ym = months.emplace(bid, thisMonth).first->second;
    if (ImGui::ArrowButton("##mprev", ImGuiDir_Left)) ym = MonthAdd(ym, -1);
    ImGui::SameLine(); ImGui::SetWindowFontScale(1.2f); ImGui::AlignTextToFramePadding();
    CellText(MonthTitle(ym).c_str()); ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(); ImGui::BeginDisabled(ym >= thisMonth);
    if (ImGui::ArrowButton("##mnext", ImGuiDir_Right)) ym = MonthAdd(ym, 1);
    ImGui::SameLine(); if (ImGui::Button("Τρέχων μήνας")) ym = thisMonth;
    ImGui::EndDisabled();
    ImGui::SameLine(0, 30); ImGui::Checkbox("Μεταφορά παλαιών οφειλών στον μήνα", &carry);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ό,τι έμεινε απλήρωτο από προηγούμενους μήνες εμφανίζεται στους ενοίκους ως «Προηγούμενο υπόλοιπο»\n"
                                                  "και μπαίνει στο σύνολο που χρωστάνε. Οι χρεώσεις μένουν στους μήνες τους: αλλάζει μόνο η εικόνα.");
    static Cached<DataConn::MonthFund> fc; static Cached<DataConn::MonthResidents> rc;
    const std::string key = std::to_string(bid) + "|" + ym;
    const auto& F = fc.get(key, [&] { return g_app.conn->monthFund(bid, ym); });
    const auto& R = rc.get(key, [&] { return g_app.conn->monthResidents(bid, ym); });
    const ImVec4 kColFee(0.55f, 0.65f, 1.0f, 1);
    auto C = [](double x) { return ToCents(x); };
    auto opOf = [](const DataConn::MonthItem& x) { return x.opId > 0 ? -x.opId : x.moveId > 0 ? x.moveId : 0; };

    // ---- the building's month, as it happened: the start, every action in order, the end. Each row moves the fund and
    // what residents owe it. Expenses take money out (they never make anybody owe); fundings are charged and paid;
    // our fees are owed to us and never touch the fund.
    SectionTitle("Η πολυκατοικία τον μήνα");
    bool anyFee = C(F.feeOwedStart) || C(F.feeOwedEnd) || C(F.feePriorPaidIn);
    for (auto& x : F.items) if (x.kind == "fee") anyFee = true;
    {
        // date and action | the fund before | what the action did | the fund after. Expenses simply take their cost
        // out (shared, done: nothing paid or owed on them); fundings and our fees are charged, paid and owed.
        enum { MF_DATE, MF_ACT, MF_FB, MF_OB, MF_AMT, MF_PAID, MF_OWED, MF_DONE, MF_FA, MF_OA, MF_TOT, MF_FEE, MF_COUNT };
        const int ncol = anyFee ? MF_COUNT : MF_COUNT - 1;
        long long olderPaid = C(F.priorPaidIn);                  // payments in the month for debts that are not this month's actions
        for (auto& x : F.items) if (x.kind == "expense") olderPaid += C(x.paidIn);   // (old expenses that were charged on)
        const bool payRow = olderPaid || C(F.feePriorPaidIn);
        // the rows, worked out first (each with the fund and the debts before and after it), then shown on the list module
        struct FRow { int kind = 1; std::string date, act, label, note, warn; ImVec4 actCol = kColMuted; int op = 0;
                      bool hasBefore = false, hasAmt = false, payable = false, fee = false;
                      long long fb = 0, ob = 0, amt = 0, paid = 0, owedNow = 0, ch = 0, fa = 0, oa = 0, feeA = 0;
                      std::string amtText; ImVec4 amtCol = kColIn; std::string amtTip; };
        std::vector<FRow> rows;
        long long fund = C(F.fundStart), owed = carry ? C(F.owedStart) : 0, fee = carry ? C(F.feeOwedStart) : 0;
        auto closeRow = [&](FRow& r) { r.fa = fund; r.oa = owed; r.feeA = fee; rows.push_back(r); };
        {   FRow r; r.kind = 0; r.date = ym + "-01"; r.act = "Αρχή μήνα"; r.note = carry ? "(με τις οφειλές προηγούμενων μηνών)" : "(χωρίς τις παλιές οφειλές)"; closeRow(r); }
        for (size_t i = 0; i < F.items.size(); i++) {
            const auto& x = F.items[i];
            const long long ch = C(x.charged), pin = C(x.paidIn);
            const bool isFee = x.kind == "fee", isExp = x.kind == "expense", isCorr = x.kind == "correction";
            FRow r; r.date = x.date; r.label = x.label; r.op = (!isCorr && opOf(x) != 0) ? opOf(x) : 0; r.fee = isFee;
            r.act = isExp ? "Έξοδο" : isFee ? "Αμοιβή μας" : isCorr ? "Διόρθωση" : "Χρηματοδότηση";
            r.actCol = isExp ? kColOut : isFee ? kColFee : isCorr ? kColMuted : kColIn;
            r.hasBefore = true; r.fb = fund; r.ob = owed; r.hasAmt = true;
            if (isExp) { r.amtText = "−" + Eur(x.cost); r.amtCol = kColOut; r.amt = -C(x.cost); fund -= C(x.cost); owed += ch; }
            else if (isCorr) { r.amt = C(x.cost); r.amtText = Eur(FromCents(r.amt)); r.amtCol = r.amt >= 0 ? kColIn : kColOut; fund += C(x.cost); }
            else { r.amt = ch; r.amtText = Eur(x.charged); r.amtCol = isFee ? kColFee : kColIn; r.payable = true; r.paid = pin; r.owedNow = ch - pin; r.ch = ch;
                   if (isFee) fee += ch - pin; else { fund += pin; owed += ch - pin; } }
            closeRow(r);
        }
        if (payRow) {
            FRow r; r.kind = 2; r.date = ""; r.act = "Πληρωμές"; r.label = "παλαιότερων οφειλών"; r.actCol = kColIn;
            r.hasBefore = true; r.fb = fund; r.ob = owed; r.hasAmt = true; r.amt = olderPaid; r.amtText = "+" + Eur(FromCents(olderPaid));
            if (C(F.feePriorPaidIn)) r.amtTip = "Και " + Eur(F.feePriorPaidIn) + " για παλιές αμοιβές μας (όχι στο αποθεματικό)";
            fund += olderPaid;
            long long thisMonths = olderPaid - C(F.priorPaidIn);       // old charged expenses of this month: their debt is in this month too
            owed -= carry ? olderPaid : thisMonths;
            if (carry) fee -= C(F.feePriorPaidIn);
            closeRow(r);
        }
        // the end, straight from the database: it must be where the rows led
        {   int y = std::atoi(ym.substr(0, 4).c_str()), mo = std::atoi(ym.substr(5, 2).c_str());
            static const int dm[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
            int last = dm[(mo - 1 + 12) % 12] + (mo == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 1 : 0);
            const bool off = C(F.fundEnd) != fund || (carry && (C(F.owedEnd) != owed || C(F.feeOwedEnd) != fee));
            FRow r; r.kind = 0; r.date = ym + "-" + std::to_string(last); r.act = "Τέλος μήνα"; r.note = off ? "" : "· συμφωνεί με το αποθεματικό";
            if (off) r.warn = "διαφορά αποθεματικού " + Eur(FromCents(C(F.fundEnd) - fund));
            fund = C(F.fundEnd); if (carry) { owed = C(F.owedEnd); fee = C(F.feeOwedEnd); }
            closeRow(r); }

        static const ListColDef cols[MF_COUNT] = { LC("Ημ/νία"), LC("Ενέργεια"), LC("Πριν: αποθεματικό"), LC("Πριν: οφειλές"), LC("Ποσό"), LC("Πληρώθηκε"),
                                                   LC("Οφείλεται"), LC("Ολοκλήρωση"), LC("Μετά: αποθεματικό"), LC("Μετά: οφειλές"), LC("Αποθεματικό + οφειλές"), LC("Μας οφείλουν") };
        static ListView g;
        auto money = [](long long c) { return Eur(FromCents(c)); };
        auto text = [&](const FRow& r, int c) -> std::string {
            switch (c) {
            case MF_DATE: return r.kind == 2 ? std::string("στον μήνα") : DateGr(r.date);
            case MF_ACT: return r.act + " " + r.label + (r.note.empty() ? "" : " " + r.note);
            case MF_FB: return r.hasBefore ? money(r.fb) : std::string();
            case MF_OB: return r.hasBefore ? money(r.ob) : std::string();
            case MF_AMT: return r.amtText;
            case MF_PAID: return r.payable ? money(r.paid) : std::string();
            case MF_OWED: return r.payable ? money(r.owedNow) : std::string();
            case MF_DONE: return r.payable && r.ch ? std::to_string((int)(100 * r.paid / r.ch)) + "%" : std::string();
            case MF_FA: return money(r.fa);
            case MF_OA: return money(r.oa);
            case MF_TOT: return money(r.fa + r.oa);
            case MF_FEE: return money(r.feeA);
            }
            return std::string(); };
        auto signedCell = [](long long c) { ImGui::TextColored(c >= 0 ? kColIn : kColOut, "%s", Eur(FromCents(c)).c_str()); };
        auto cell = [&](const FRow& r, int c) {
            if (r.kind == 0) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(ImGuiCol_TableHeaderBg));
            switch (c) {
            case MF_DATE: if (r.kind == 2) ImGui::TextDisabled("στον μήνα"); else CellText(DateGr(r.date).c_str()); break;
            case MF_ACT:
                if (r.kind == 0) { CellText(r.act.c_str()); ImGui::SameLine(); ImGui::TextDisabled("%s", ShowDate(r.note).c_str());
                                   if (!r.warn.empty()) { ImGui::SameLine(); ImGui::TextColored(kColOut, "%s", r.warn.c_str()); } break; }
                ImGui::TextColored(r.actCol, "%s", ShowDate(r.act).c_str()); ImGui::SameLine();
                if (r.op != 0) { ImGui::PushID(r.op); if (LinkCell(r.label)) g_expenseOpen = r.op; if (ImGui::IsItemHovered()) ImGui::SetTooltip("Η ενέργεια και η κατανομή της στους ενοίκους"); ImGui::PopID(); }
                else CellText(r.label.c_str());
                break;
            case MF_FB: if (r.hasBefore) signedCell(r.fb); break;
            case MF_OB: if (r.hasBefore) MoneyCell(r.ob, kColOwed); break;
            case MF_AMT: if (r.hasAmt) { ImGui::TextColored(r.amtCol, "%s", r.amtText.c_str()); if (!r.amtTip.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", r.amtTip.c_str()); } break;
            case MF_PAID: if (r.payable) MoneyCell(r.paid, kColIn); break;
            case MF_OWED: if (r.payable) MoneyCell(r.owedNow, r.fee ? kColFee : kColOwed); break;
            case MF_DONE: if (r.payable) CompletionBar(r.paid, r.ch); break;
            case MF_FA: signedCell(r.fa); break;
            case MF_OA: MoneyCell(r.oa, kColOwed); break;
            case MF_TOT: signedCell(r.fa + r.oa); break;
            case MF_FEE: MoneyCell(r.feeA, kColFee); break;
            }
        };
        DrawMiniList("mgmt_month_fund", g, cols, ncol, rows, text, cell, [](const FRow&) {});
    }

    // ---- every resident: a group of columns per expense and funding; expenses: whose part (no debt), fundings: debt
    SectionTitle("Ανά ένοικο");
    ImGui::TextDisabled("Ο πίνακας είναι πλάγιος: ένα γκρουπ στηλών ανά ενέργεια. Σύρετε τη μπάρα κάτω από τον πίνακα ή κρατήστε Shift και γυρίστε τον τροχό.");
    if (R.people.empty()) { ImGui::TextDisabled("Κανένας ένοικος και καμία χρέωση αυτόν τον μήνα."); return; }
    std::map<std::tuple<int, int, int>, const DataConn::MonthCell*> cell;
    for (auto& c : R.cells) cell[{c.person, c.apartment_id, c.op}] = &c;
    std::vector<size_t> cols_items;
    for (size_t i = 0; i < F.items.size(); i++) if (F.items[i].kind != "correction") cols_items.push_back(i);
    auto cellKey = [](const DataConn::MonthItem& x) { return x.opId > 0 ? x.opId : -x.moveId; };
    auto debt = [](const DataConn::MonthItem& x) { return x.kind != "expense"; };     // fundings and fees: paid / owes; an expense is done
    auto mine = [&](const DataConn::MonthPerson& p, const DataConn::MonthItem& x, long long& ch, long long& pd) {
        auto it = cell.find({p.person, p.apartment_id, cellKey(x)});
        if (it == cell.end() || C(it->second->charged) == 0) return false;
        ch = C(it->second->charged); pd = std::min(ch, C(it->second->paid)); return true; };
    // what the cell leaves owed: an expense the fund paid (no op of its own, only a share for information) leaves nothing
    auto owedOf = [&](const DataConn::MonthItem& x, long long ch, long long pd) { return x.opId > 0 ? ch - pd : 0; };
    long long sOld = 0;
    // old debts: expenses that were charged on to the residents before expenses stopped being charged - still owed
    auto oldOf = [&](const DataConn::MonthPerson& p) {
        long long o = carry ? C(p.prevOld) : 0;
        for (size_t i : cols_items) {
            if (F.items[i].kind != "expense") continue;
            long long ch, pd; if (mine(p, F.items[i], ch, pd)) o += owedOf(F.items[i], ch, pd);
        }
        return o; };
    for (auto& p : R.people) sOld += oldOf(p);
    if (sOld) ImGui::TextDisabled("Παλιές οφειλές εξόδων: %s · έξοδα που χρεώθηκαν στους ενοίκους πριν την αλλαγή. Μένουν οφειλή προς το αποθεματικό.", Eur(FromCents(sOld)).c_str());
    // the columns: apartment, resident, a group per action of the month, then the totals (they change with the month)
    std::vector<std::string> names = { "Διαμ.", "Ένοικος" };
    struct Grp { size_t item; int first; };
    std::vector<Grp> grps;
    for (size_t i : cols_items) {
        const auto& x = F.items[i]; const bool exp = x.kind == "expense";
        const std::string tag = " · " + x.label + " (" + DateGr(x.date).substr(0, 5) + ")";
        grps.push_back({ i, (int)names.size() });
        names.push_back((exp ? "Κόστος" : x.kind == "fee" ? "Αμοιβή" : "Σύνολο") + tag); names.push_back("Μερίδιο" + tag);
        if (debt(x)) { names.push_back("Πλήρωσε" + tag); names.push_back("Οφείλει" + tag); }
        else names.push_back("% εξόδου" + tag);
    }
    bool feeCol = false; for (size_t i : cols_items) if (F.items[i].kind == "fee") feeCol = true;
    for (auto& p : R.people) if (carry && C(p.prevFee)) feeCol = true;
    const int cPrev = carry ? (names.push_back("Προηγ. υπόλοιπο"), (int)names.size() - 1) : -1;
    const int cPaid = (names.push_back("Πλήρωσε στον μήνα"), (int)names.size() - 1);
    const int cOld = sOld ? (names.push_back("Παλιές οφειλές εξόδων"), (int)names.size() - 1) : -1;
    const int cOwe = (names.push_back("Χρωστάει στο αποθεματικό"), (int)names.size() - 1);
    const int cFee = feeCol ? (names.push_back("Μας χρωστάει (αμοιβές)"), (int)names.size() - 1) : -1;
    static std::vector<std::string> keep; static std::vector<ListColDef> defs;
    if (keep != names) { keep = names; defs.clear(); for (auto& n : keep) defs.push_back({ n.c_str(), ImGuiTableColumnFlags_WidthFixed, 0.0f, true }); }
    // each resident's cells, worked out once: what each shows and how
    struct MC { std::string t; int how = 0; long long c = 0, c2 = 0; ImVec4 col = kColMuted; };   // how: 0 text, 1 dim, 2 money, 3 bar, 4 dim %, 5 grey amount
    struct MRow { const DataConn::MonthPerson* p; std::vector<MC> c; long long owe = 0; };
    std::vector<MRow> rows;
    for (auto& p : R.people) {
        MRow r; r.p = &p; r.c.resize(names.size());
        r.c[0].t = p.apartment; r.c[1].t = p.name;
        long long owe = carry ? C(p.prevFund) : 0, fee = carry ? C(p.prevFee) : 0;
        for (auto& gq : grps) {
            const auto& x = F.items[gq.item]; long long ch = 0, pd = 0; const bool in = mine(p, x, ch, pd);
            const int rest = debt(x) ? 4 : 3;
            if (!in) { for (int k = 0; k < rest; k++) { r.c[gq.first + k].how = 1; r.c[gq.first + k].t = "—"; } continue; }
            r.c[gq.first].how = 5; r.c[gq.first].t = Eur(x.kind == "expense" ? x.cost : x.charged);
            r.c[gq.first + 1].t = Eur(FromCents(ch));
            if (debt(x)) { r.c[gq.first + 2] = { Eur(FromCents(pd)), 2, pd, 0, kColIn }; r.c[gq.first + 3] = { Eur(FromCents(ch - pd)), 2, ch - pd, 0, x.kind == "fee" ? kColFee : kColOwed }; }
            else { long long base = C(x.cost); char b[32]; if (base > 0) std::snprintf(b, sizeof b, "%.1f%%", 100.0 * (double)ch / (double)base); else std::snprintf(b, sizeof b, "—");
                   r.c[gq.first + 2] = { b, 4 }; }
            (x.kind == "fee" ? fee : owe) += owedOf(x, ch, pd);
        }
        if (cPrev >= 0) r.c[cPrev] = { Eur(FromCents(C(p.prevFund) + C(p.prevFee))), 2, C(p.prevFund) + C(p.prevFee), 0, kColOwed };
        r.c[cPaid] = { Eur(FromCents(C(p.paidInMonth))), 2, C(p.paidInMonth), 0, kColIn };
        if (cOld >= 0) { long long o = oldOf(p); r.c[cOld] = { Eur(FromCents(o)), 2, o, 0, kColOwed }; }
        r.owe = owe; r.c[cOwe].t = owe > 0 ? Eur(FromCents(owe)) : std::string();
        if (cFee >= 0) r.c[cFee] = { Eur(FromCents(fee)), 2, fee, 0, kColFee };
        rows.push_back(std::move(r));
    }
    static std::map<int, ListView> views; ListView& g = views[bid]; g.rememberOrder = false;
    auto text = [](const MRow& r, int c) -> std::string { return c < (int)r.c.size() ? r.c[c].t : std::string(); };
    auto drawCell = [&](const MRow& r, int c) {
        const auto& p = *r.p; ImGui::PushID(p.person * 1000 + p.apartment_id);
        if (c == 1) {
            if (LinkCell(p.name)) OpenResident(p.person);
            if (!p.end.empty()) { ImGui::SameLine(); ImGui::TextDisabled("(έφυγε %s)", DateGr(p.end).c_str()); }
            else if (p.start >= ym + "-01") { ImGui::SameLine(); ImGui::TextDisabled("(από %s)", DateGr(p.start).c_str()); }
        } else if (c == cOwe) {
            if (r.owe > 0) { ImGui::TextColored(kColOwed, "%s", Eur(FromCents(r.owe)).c_str()); if (p.end.empty()) { ImGui::SameLine(); if (ImGui::SmallButton("Είσπραξη")) OpenRecordPayment(p.person); } }
            else ImGui::TextDisabled("—");
        } else if (c < (int)r.c.size()) {
            const MC& m = r.c[c];
            if (m.how == 1 || m.how == 4) ImGui::TextDisabled("%s", m.t.c_str());
            else if (m.how == 2) MoneyCell(m.c, m.col);
            else if (m.how == 5) ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1), "%s", m.t.c_str());
            else CellText(m.t.c_str());
            if (c == cPrev && ImGui::IsItemHovered() && m.c) ImGui::SetTooltip("Απλήρωτα από προηγούμενους μήνες:\nστο αποθεματικό %s · σε εμάς (αμοιβές) %s", Eur(p.prevFund).c_str(), Eur(p.prevFee).c_str());
            if (c == cOld && ImGui::IsItemHovered()) ImGui::SetTooltip("Έξοδα που χρεώθηκαν στους ενοίκους πριν την αλλαγή (τώρα τα έξοδα δεν χρεώνονται).\n"
                                                                     "Μένουν οφειλή προς το αποθεματικό και μετράνε στο «Χρωστάει στο αποθεματικό».");
        }
        ImGui::PopID(); };
    DrawMiniList("mgmt_month_residents", g, defs.data(), (int)defs.size(), rows, text, drawCell, [](const MRow&) {});
}

// The building's main screen: the Αποθεματικό is only observed; the timeline is the monthly costs. A cost stays active until it is
// paid; a logged cost opens whole in its own window (where it can also be paid, with the Αποθεματικό if the residents are late).
struct BillTabData { double deposit = 0, minDep = 0; std::vector<DataConn::MonthlyBill> active, done, used; struct Back { DataConn::MonthlyBill b; DataConn::BillShare s; }; std::vector<Back> backRows; };
static const BillTabData& BillData(int bid) {
    static std::map<int, Cached<BillTabData>> cache;
    return cache[bid].get("", [&] {
        BillTabData x; x.deposit = g_app.conn->getFundBalance(bid); x.minDep = g_app.conn->getDepositMin(bid);
        for (auto& b : g_app.conn->getMonthlyBills(bid, "")) {
            if (b.status == "open") {
                x.active.push_back(b);
                if (ToCents(b.from_fund) > 0) x.used.push_back(b);                 // partly paid with fund money: a use of the fund already
                continue; }
            x.done.push_back(b);
            if (ToCents(b.covered) > 0) x.used.push_back(b);
            if (ToCents(b.owed) > 0) for (auto& sh : g_app.conn->getBillShares(b.id)) if (ToCents(sh.balance) > 0) x.backRows.push_back({b, sh});
        }
        return x; });
}

// The main tab: only the costs being managed right now.
static void DrawActiveExpenses(int bid) {
    const BillTabData& v = BillData(bid);
    ImGui::SetWindowFontScale(1.5f); ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "Διαχείριση ενεργών εξόδων"); ImGui::SetWindowFontScale(1.0f);
    static int editBill = -1, editReq = -1;  // the active month being corrected in the popup (-1 = a new month); a request from a row below
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.28f, 0.28f, 1));
    const bool locked = !v.active.empty();        // an issued month is corrected, never issued again: a new one only once it is closed
    ImGui::BeginDisabled(locked);
    if (ImGui::Button("+ Καταχώριση εξόδων μήνα")) { editBill = -1; ImGui::OpenPopup("Μηνιαία έξοδα"); }
    ImGui::EndDisabled();
    ImGui::PopStyleColor();
    if (locked && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Υπάρχουν ενεργά έξοδα: διορθώνονται με «Διόρθωση εξόδων…».\nΝέα έκδοση μόλις πληρωθούν όλα.");
    if (locked) { ImGui::SameLine(); ImGui::TextDisabled("κλειδωμένο: υπάρχουν ενεργά έξοδα (διόρθωση, όχι νέα έκδοση)"); }
    if (editReq > 0) { editBill = editReq; editReq = -1; ImGui::OpenPopup("Μηνιαία έξοδα"); }     // opened here: the same ID scope as the popup
    ImGui::SetNextWindowSize(ImVec2(600, 0), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, ImGui::GetMainViewport()->WorkSize.y * 0.94f));     // a tall month scrolls inside the window, never off the screen
    if (ImGui::IsPopupOpen("Μηνιαία έξοδα")) ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));   // stays centred as lines are added
    if (BeginModalFit("Μηνιαία έξοδα", nullptr, ImGuiWindowFlags_None)) { DrawNewBillPopup(bid, editBill); ImGui::EndPopup(); }
    ImGui::Spacing();
    if (v.active.empty()) {
        ImGui::Spacing(); ImGui::SetWindowFontScale(1.2f); ImGui::TextColored(kColIn, "Κανένα ενεργό έξοδο: όλα πληρώθηκαν."); ImGui::SetWindowFontScale(1.0f);
        ImGui::TextDisabled("Τα επόμενα καταχωρίζονται στο τέλος του μήνα («+ Καταχώριση εξόδων μήνα»).");
        if (false && !v.done.empty()) {    // (the last months: removed, they are in «Ιστορικό εξόδων»)
            ImGui::Spacing(); SectionTitle("Οι τελευταίοι μήνες");
            const size_t n = std::min<size_t>(3, v.done.size());
            for (size_t i = 0; i < n; i++) { const auto& b = v.done[i]; ImGui::PushID(b.id);
                ImGui::Text("Έξοδα %s", ShowDate(b.ym).c_str()); ImGui::SameLine(); ImGui::TextDisabled("· σύνολο %s", Eur(b.total).c_str());
                ImGui::SameLine(); if (ImGui::SmallButton("Καρτέλα μήνα")) OpenBillWindow(b);
                DrawBillBars(b); ImGui::Spacing(); ImGui::PopID(); }
        }
        return; }
    static std::map<int, Cached<std::map<int, std::pair<std::vector<DataConn::BillReason>, std::vector<DataConn::BillShare>>>>> dc;
    // keyed by the bills too: a month logged in this very frame changed the data after `v` was read, and must not be left out
    std::string detKey; for (auto& b : v.active) detKey += std::to_string(b.id) + ",";
    const auto& det = dc[bid].get(detKey, [&] { std::map<int, std::pair<std::vector<DataConn::BillReason>, std::vector<DataConn::BillShare>>> m; for (auto& b : v.active) m[b.id] = { g_app.conn->getBillReasons(b.id), BillSharesView(b) }; return m; });
    ImGui::BeginChild("##activebills");
    for (auto& b : v.active) {
        ImGui::PushID(b.id);
        ImGui::SetWindowFontScale(1.2f); ImGui::Text("Έξοδα %s", ShowDate(b.ym).c_str()); ImGui::SetWindowFontScale(1.0f);
        ImGui::SameLine(); ImGui::TextDisabled("(καταχωρήθηκε %s)", ShowDate(b.created_at).c_str());
        if (ImGui::Button("Πληρωμή εξόδων…")) OpenPayBillLines(b.id);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Πληρώστε όλες ή μόνο κάποιες γραμμές· οι υπόλοιπες μένουν για αργότερα.\nΌταν πληρωθούν όλες, ο μήνας κλείνει και πάει στο «Ιστορικό εξόδων».");
        if (b.whole) { ImGui::SameLine(); if (ImGui::Button("Ανάλυση στα διαμερίσματα…")) OpenWholeMonthSplit(bid, b.id); }
        ImGui::SameLine(0, 24); if (ImGui::SmallButton("Διόρθωση…")) editReq = b.id;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Προσθήκη ή διόρθωση εξόδων και μεριδίων. Όσα πληρώθηκαν μένουν.\nΑν χρειαστεί επιστροφή χρημάτων, ο μήνας ξεκινάει από την αρχή (ρωτάει πρώτα).");
        DrawBillBars(b);
        if (auto it = det.find(b.id); it != det.end()) {
            SectionTitle("Ανάλυση εξόδων"); DrawBillReasons(("awhy" + std::to_string(b.id)).c_str(), it->second.first, false, "", b.id);
            SectionTitle(b.whole ? "Όλη η πολυκατοικία (χωρίς ανάλυση στους ενοίκους)" : "Ανά ένοικο"); DrawBillShares(("awho" + std::to_string(b.id)).c_str(), it->second.second, &b);
        }
        ImGui::Separator(); ImGui::Spacing();
        ImGui::PopID();
    }
    ImGui::EndChild();
}

// The Αποθεματικό as a gauge: the bar is the money there now, the lighter part what comes back when the residents pay what it
// covered, the yellow mark the limit it must stay above. Drag the mark (or click on the bar) to move the limit, then save it.
static void DepositGauge(int bid, double deposit, double minDep, double comesBack) {
    static int pendB = -1; static double pending = -1; static std::string err;
    if (pendB != bid) { pendB = bid; pending = -1; err.clear(); }
    const double shownMin = pending >= 0 ? pending : minDep;
    const double top = std::max({ deposit + comesBack, shownMin, minDep, 100.0 }) * 1.25;
    const float H = 40.0f, W = std::max(200.0f, ImGui::GetContentRegionAvail().x - 12.0f);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 b0(p0.x + 6, p0.y + 22), b1(p0.x + 6 + W, p0.y + 22 + H);
    auto X = [&](double v) { return b0.x + (float)(std::clamp(v, 0.0, top) / top) * W; };
    const bool hasMin = ToCents(shownMin) > 0, neg = ToCents(deposit) < 0, below = hasMin && ToCents(deposit) < ToCents(shownMin);
    dl->AddRectFilled(b0, b1, IM_COL32(28, 32, 42, 255), 6.0f);
    if (hasMin) dl->AddRectFilled(b0, ImVec2(X(shownMin), b1.y), IM_COL32(120, 40, 40, 70), 6.0f, ImDrawFlags_RoundCornersLeft);   // the danger zone under the limit
    if (deposit > 0.005) dl->AddRectFilled(b0, ImVec2(std::max(b0.x + 6, X(deposit)), b1.y), below ? IM_COL32(215, 80, 65, 255) : IM_COL32(70, 185, 105, 255), 6.0f);
    if (neg) { dl->AddRectFilled(b0, ImVec2(b0.x + 10, b1.y), IM_COL32(230, 60, 50, 255), 6.0f, ImDrawFlags_RoundCornersLeft); }
    if (comesBack > 0.005) {                              // what comes back when the residents pay what the deposit covered
        const float x0 = X(std::max(0.0, deposit)), x1 = X(std::max(0.0, deposit) + comesBack);
        dl->AddRectFilled(ImVec2(x0, b0.y + 7), ImVec2(x1, b1.y - 7), IM_COL32(240, 170, 70, 120), 3.0f);
        for (float x = x0 + 4; x < x1 - 2; x += 8) dl->AddLine(ImVec2(x, b1.y - 8), ImVec2(std::min(x + 6, x1), b0.y + 8), IM_COL32(255, 210, 140, 90), 1.0f);
    }
    dl->AddRect(b0, b1, IM_COL32(90, 100, 120, 255), 6.0f);
    // the amounts: now, and 0 / the scale's end
    {   char b[64]; std::snprintf(b, sizeof b, "%s", Eur(deposit).c_str());
        const ImVec2 ts = ImGui::CalcTextSize(b); const float tx = std::clamp(X(std::max(0.0, deposit)) - ts.x - 8, b0.x + 6, b1.x - ts.x - 6);
        dl->AddText(ImVec2(tx, (b0.y + b1.y - ts.y) * 0.5f), IM_COL32(245, 248, 252, 255), b);
        dl->AddText(ImVec2(b0.x, b1.y + 3), IM_COL32(140, 150, 170, 255), "0");
        const std::string e = Eur(top); dl->AddText(ImVec2(b1.x - ImGui::CalcTextSize(e.c_str()).x, b1.y + 3), IM_COL32(140, 150, 170, 255), e.c_str()); }
    // the limit: a yellow mark with a handle on top
    const float lx = X(shownMin);
    const ImU32 yc = pending >= 0 ? IM_COL32(255, 235, 120, 255) : IM_COL32(250, 200, 60, 255);
    if (hasMin || pending >= 0) {
        dl->AddLine(ImVec2(lx, b0.y - 6), ImVec2(lx, b1.y + 2), yc, 3.0f);
        dl->AddTriangleFilled(ImVec2(lx - 8, b0.y - 16), ImVec2(lx + 8, b0.y - 16), ImVec2(lx, b0.y - 4), yc);
        char b[64]; std::snprintf(b, sizeof b, "όριο %s", Eur(shownMin).c_str());
        const ImVec2 ts = ImGui::CalcTextSize(b);
        dl->AddText(ImVec2(std::clamp(lx + 12, b0.x, b1.x - ts.x), b0.y - 20), yc, b);
    } else dl->AddText(ImVec2(b0.x + 4, b0.y - 20), IM_COL32(150, 160, 180, 255), "Χωρίς όριο: σύρετε πάνω στην μπάρα για να βάλετε");
    // drag anywhere on the bar: the limit follows (rounded to 10 €, 1 € with Shift)
    ImGui::SetCursorScreenPos(ImVec2(b0.x, b0.y - 18));
    ImGui::InvisibleButton("##depgauge", ImVec2(W, H + 18));
    if (ImGui::IsItemHovered()) { ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        ImGui::SetTooltip("Αποθεματικό τώρα %s%s\nΣύρετε (ή κάντε κλικ) για να μετακινήσετε το όριο · Shift: ανά 1 €", Eur(deposit).c_str(), comesBack > 0.005 ? ("\nΕπιστρέφουν " + Eur(comesBack) + " όταν πληρώσουν οι ένοικοι (ριγέ)").c_str() : ""); }
    if (ImGui::IsItemActive()) {
        const double v = std::clamp((double)(ImGui::GetIO().MousePos.x - b0.x) / W, 0.0, 1.0) * top;
        const double step = ImGui::GetIO().KeyShift ? 1.0 : 10.0;
        pending = std::round(v / step) * step; err.clear();
    }
    ImGui::SetCursorScreenPos(ImVec2(p0.x, b1.y + 24));
    if (pending >= 0 && ToCents(pending) != ToCents(minDep)) {
        ImGui::TextColored(ImVec4(1.0f, 0.90f, 0.45f, 1), "Νέο όριο: %s (ήταν %s)", Eur(pending).c_str(), ToCents(minDep) > 0 ? Eur(minDep).c_str() : "χωρίς όριο");
        ImGui::SameLine();
        if (ImGui::SmallButton("Αποθήκευση ορίου")) { if (g_app.conn->setDepositMin(bid, pending)) pending = -1; else err = g_app.conn->takeLastError(); }
        ImGui::SameLine(); if (ImGui::SmallButton("Άκυρο")) pending = -1;
        ImGui::SameLine(); if (ImGui::SmallButton("Χωρίς όριο")) pending = 0;
    } else if (pending >= 0) pending = -1;
    if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
}

// «Αποθεματικό», one tab: its buttons, its bar, and under them every move
static void DrawDepositTab(int bid) {
    const BillTabData& v = BillData(bid);
    long long toDeposit = 0; for (auto& b : v.done) toDeposit += ToCents(b.owed);
    if (ImGui::Button("Όριο αποθεματικού")) ImGui::OpenPopup("Όριο αποθεματικού");
    ImGui::SameLine(); DrawFundTab(bid, 0);
    if (BeginModalFit("Όριο αποθεματικού", nullptr, ImGuiWindowFlags_None)) {
        static TextBuf amt; static std::string err;
        if (ImGui::IsWindowAppearing()) { amt.set(FormatMoney(v.minDep)); err.clear(); }
        ImGui::TextWrapped("Το αποθεματικό πρέπει να μένει πάνω από αυτό το ποσό. Αν πέσει κάτω, φαίνεται ως πρόβλημα εδώ και στην Αξιολόγηση. 0 = χωρίς όριο.");
        UiInputNumber("Ελάχιστο ποσό", amt.data, sizeof(amt.data));
        double val = 0; const bool ok = ParseMoney(amt.str(), val) && ToCents(val) >= 0;
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
        ImGui::BeginDisabled(!ok);
        if (FormButton("Αποθήκευση", ImVec2(150, 0))) { if (g_app.conn->setDepositMin(bid, val)) ImGui::CloseCurrentPopup(); else err = g_app.conn->takeLastError(); }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::Spacing();
    {   // how much there is, how much is owed to it, how much it will be with that
        static std::map<int, Cached<long long>> fo;
        const long long funding = fo[bid].get("", [&] {        // fundings not paid yet (the months' debts are in toDeposit)
            long long c = 0; std::map<int, bool> counts;
            for (auto& a : g_app.conn->getApartmentsForBuilding(bid)) for (auto& s : g_app.conn->pageShares(-1, a.id, "", "", true, {{0, false}}, 0, 100000)) {
                auto it = counts.find(s.op_id);
                if (it == counts.end()) { const std::string k = g_app.conn->getJointOpById(s.op_id).kind; it = counts.emplace(s.op_id, k != "fee" && k != "monthly").first; }
                if (it->second) c += std::max(0LL, ToCents(s.amount) - ToCents(s.paid));
            }
            return c; });
        const long long owedFund = toDeposit + funding, with = ToCents(v.deposit) + owedFund;
        if (ImGui::BeginTable("fundtop", 3, ImGuiTableFlags_SizingStretchSame)) {
            auto sz = [] { return ImVec2(ImGui::GetContentRegionAvail().x, 92); };
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); StatTile("Αποθεματικό τώρα", Eur(v.deposit), ToCents(v.deposit) >= 0 ? kColIn : kColOut, ToCents(v.deposit) < 0 ? "αρνητικό: πληρώσαμε με χρήματα που δεν υπάρχουν ακόμα" : "τα χρήματα που υπάρχουν", sz());
            ImGui::TableNextColumn(); StatTile("Οφειλές προς το αποθεματικό", Eur(FromCents(owedFund)), owedFund > 0 ? kColOwed : kColMuted, owedFund > 0 ? "όσα πρέπει να του επιστραφούν" : "δεν του χρωστάει κανείς", sz());
            ImGui::TableNextColumn(); StatTile("Σύνολο με τις οφειλές", Eur(FromCents(with)), with >= 0 ? kColIn : kColOut, "πόσο θα είναι αν πληρωθούν όλες", sz());
            ImGui::EndTable();
        }
    }
    ImGui::Spacing();
    ImGui::TextWrapped("Αποθεματικό: η εγγύηση της πολυκατοικίας. Δεν αλλάζει από τα μηνιαία έξοδα. Μειώνεται μόνο όταν καλύψει κόστος επειδή οι ένοικοι άργησαν, και ξαναγεμίζει όταν εκείνοι πληρώσουν ή όταν προστεθεί χρηματοδότηση.");
    const bool hasMin = ToCents(v.minDep) > 0, below = hasMin && ToCents(v.deposit) < ToCents(v.minDep);
    if (ToCents(v.deposit) < 0) ImGui::TextColored(kColOut, "ΠΡΟΒΛΗΜΑ: το αποθεματικό είναι αρνητικό.");
    else if (below) ImGui::TextColored(kColOut, "ΠΡΟΒΛΗΜΑ: το αποθεματικό είναι %s κάτω από το όριο των %s.", Eur(MoneySub(v.minDep, v.deposit)).c_str(), Eur(v.minDep).c_str());
    else if (hasMin) ImGui::TextColored(kColIn, "Εντάξει: %s πάνω από το όριο των %s.", Eur(MoneySub(v.deposit, v.minDep)).c_str(), Eur(v.minDep).c_str());
    else ImGui::TextDisabled("Δεν έχει οριστεί ελάχιστο όριο.");
    DepositGauge(bid, v.deposit, v.minDep, FromCents(toDeposit));
    ImGui::Spacing();
    DrawFundTab(bid, 1);
}

// ---- Ιστορικό εξόδων: every month logged, one row each, with how it went: how many paid, what paid the cost (what was
// collected, and the Αποθεματικό for the rest), the Αποθεματικό on the day the cost was paid, what is still owed from that
// month. Above it the months together. Clicking a row opens the month's card (reasons, shares, payments, what happened).
// ---- Μήνα με μήνα: a small cube of this building alone. Months across the top. Above: every expense reason ever used (one
// row per name, as it repeats), each month what was issued for it and whether it was paid. Below: every apartment (and the
// building as one, for months charged that way), each month what it was told to pay and what it paid.
// ---- Μήνα με μήνα: what was issued and what was paid, by a time step (each issue, month, 3 months, 6 months, year), over a
// range of months (the last 6, or free). One step at a time, «◀ step ▶»; or every step of the range in columns. Every cell is
// paid / issued; «—» when nothing was issued in that step. The building as one comes first.
static std::string AddMonthsYm(const std::string& ym, int n) {
    int y = std::atoi(ym.substr(0, 4).c_str()), m = std::atoi(ym.substr(5, 2).c_str()) - 1 + n;
    y += (m >= 0 ? m / 12 : -((11 - m) / 12)); m = ((m % 12) + 12) % 12;
    char b[16]; std::snprintf(b, sizeof(b), "%04d-%02d", y, m + 1); return b;
}
// a month and a year, no day
static bool MonthYearPicker(const char* id, std::string& ym) {
    static const char* kMon[12] = { "Ιανουάριος", "Φεβρουάριος", "Μάρτιος", "Απρίλιος", "Μάιος", "Ιούνιος", "Ιούλιος", "Αύγουστος", "Σεπτέμβριος", "Οκτώβριος", "Νοέμβριος", "Δεκέμβριος" };
    int y = std::atoi(ym.substr(0, 4).c_str()), m = std::atoi(ym.substr(5, 2).c_str());
    if (m < 1 || m > 12) m = 1;
    const int nowY = std::atoi(CurrentDateString().substr(0, 4).c_str());
    bool ch = false;
    ImGui::PushID(id);
    ImGui::SetNextItemWidth(140);
    if (ImGui::BeginCombo("##m", kMon[m - 1])) { for (int k = 1; k <= 12; k++) if (ImGui::Selectable(kMon[k - 1], k == m)) { m = k; ch = true; } ImGui::EndCombo(); }
    ImGui::SameLine(0, 4); ImGui::SetNextItemWidth(80);
    if (ImGui::BeginCombo("##y", std::to_string(y).c_str())) { for (int k = nowY + 1; k >= nowY - 15; k--) if (ImGui::Selectable(std::to_string(k).c_str(), k == y)) { y = k; ch = true; } ImGui::EndCombo(); }
    ImGui::PopID();
    if (ch) { char b[16]; std::snprintf(b, sizeof(b), "%04d-%02d", y, m); ym = b; }
    return ch;
}

static void DrawMonthGrid(int bid) {
    struct Cell { long long amt = 0, paid = 0; };
    struct Line { std::string key, name; long long amt = 0, paid = 0; };
    struct Bill { int id = -1; std::string ym, made; std::vector<Line> reasons, shares; };
    struct Raw { std::vector<Bill> bills; std::vector<std::string> aptOrder; bool anyWhole = false; };
    static const std::string kWhole = "Αδιανέμητα";      // logged on the building, not given to the apartments yet
    static std::map<int, Cached<Raw>> rc;
    const Raw& raw = rc[bid].get(std::to_string((long long)g_app.conn->dataVersion()), [&] {
        Raw x;
        for (auto& a : g_app.conn->getApartmentsForBuilding(bid)) x.aptOrder.push_back("Διαμ. " + a.label);
        for (auto& b : g_app.conn->getMonthlyBills(bid, "")) {
            Bill o; o.id = b.id; o.ym = b.ym; o.made = b.created_at;
            for (auto& r : g_app.conn->getBillReasons(b.id))
                o.reasons.push_back({ FoldGreek(VTrim(r.reason)), VTrim(r.reason), ToCents(r.amount), std::min(ToCents(r.paid_amt), ToCents(r.amount)) });
            for (auto& sh : BillSharesView(b)) {
                const bool w = b.whole || sh.apartment_id <= 0; if (w) x.anyWhole = true;
                const std::string k = w ? kWhole : "Διαμ. " + sh.apartment;
                o.shares.push_back({ k, k, ToCents(sh.amount), std::min(ToCents(sh.paid), ToCents(sh.amount)) });
            }
            x.bills.push_back(std::move(o));
        }
        std::sort(x.bills.begin(), x.bills.end(), [](const Bill& a, const Bill& b) { return a.ym != b.ym ? a.ym < b.ym : a.id < b.id; });
        return x; });

    // the controls: the step, the range, the step being viewed
    struct St { int step = 1, range = 0, cur = -1; bool all = false; std::string from, to; int colPage = 0; std::string orderKey; std::vector<int> order; };     // colPage, order: the same for the three tables
    static std::map<int, St> sts; St& st = sts[bid];
    const std::string nowYm = CurrentDateString().substr(0, 7);
    if (st.to.empty()) { st.to = nowYm; st.from = AddMonthsYm(nowYm, -5); }
    static const char* kSteps[5] = { "Ανά έκδοση εξόδων", "Ανά μήνα", "Ανά τρίμηνο", "Ανά εξάμηνο", "Ανά έτος" };
    static const char* kRanges[2] = { "Τελευταίοι 6 μήνες", "Ελεύθερη επιλογή μηνών" };
    bool ch = false;
    ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Βήμα:"); ImGui::SameLine(); ImGui::SetNextItemWidth(190);
    if (ImGui::BeginCombo("##mgstep", kSteps[st.step])) { for (int k = 0; k < 5; k++) if (ImGui::Selectable(kSteps[k], k == st.step)) { st.step = k; ch = true; } ImGui::EndCombo(); }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ανά έκδοση: κάθε καταχώριση εξόδων χωριστά (αν εκδόθηκαν δύο σε έναν μήνα).\nΤα μεγαλύτερα βήματα αθροίζουν τους μήνες τους.");
    ImGui::SameLine(0, 18); ImGui::TextDisabled("Διάστημα:"); ImGui::SameLine(); ImGui::SetNextItemWidth(200);
    if (ImGui::BeginCombo("##mgrange", kRanges[st.range])) { for (int k = 0; k < 2; k++) if (ImGui::Selectable(kRanges[k], k == st.range)) { st.range = k; ch = true; } ImGui::EndCombo(); }
    std::string from = st.from, to = st.to;
    if (st.range == 0) { to = nowYm; from = AddMonthsYm(nowYm, -5); }
    else {
        ImGui::SameLine(0, 12); ImGui::TextDisabled("Από"); ImGui::SameLine(); if (MonthYearPicker("mgfrom", st.from)) ch = true;
        ImGui::SameLine(0, 12); ImGui::TextDisabled("έως"); ImGui::SameLine(); if (MonthYearPicker("mgto", st.to)) ch = true;
        if (st.from > st.to) std::swap(st.from, st.to);
        from = st.from; to = st.to;
    }
    // the steps of the range, in order
    struct Step { std::string key, label; };
    auto keyOf = [&](const std::string& ym, int billId) -> std::string {
        const int y = std::atoi(ym.substr(0, 4).c_str()), m = std::atoi(ym.substr(5, 2).c_str());
        char b[32];
        switch (st.step) {
            case 0: std::snprintf(b, sizeof(b), "%s#%09d", ym.c_str(), billId); return b;
            case 2: std::snprintf(b, sizeof(b), "%04d-Q%d", y, (m - 1) / 3 + 1); return b;
            case 3: std::snprintf(b, sizeof(b), "%04d-H%d", y, (m - 1) / 6 + 1); return b;
            case 4: std::snprintf(b, sizeof(b), "%04d", y); return b;
            default: return ym;
        } };
    auto labelOf = [&](const std::string& key) -> std::string {
        switch (st.step) {
            case 2: return key.substr(6) + "ο τρίμηνο " + key.substr(0, 4);
            case 3: return key.substr(6) + "ο εξάμηνο " + key.substr(0, 4);
            case 4: return key;
            default: return ShowDate(key.substr(0, 7));
        } };
    std::vector<Step> steps;
    if (st.step == 0) {
        std::map<std::string, int> perMonth, seenInMonth;
        for (auto& b : raw.bills) if (b.ym >= from && b.ym <= to) perMonth[b.ym]++;
        for (auto& b : raw.bills) if (b.ym >= from && b.ym <= to) {
            std::string l = ShowDate(b.ym); if (perMonth[b.ym] > 1) l += " (" + std::to_string(++seenInMonth[b.ym]) + "η έκδοση)";
            steps.push_back({ keyOf(b.ym, b.id), l });
        }
    } else for (std::string m = from; m <= to; m = AddMonthsYm(m, 1)) { const std::string k = keyOf(m, 0); if (steps.empty() || steps.back().key != k) steps.push_back({ k, labelOf(k) }); }
    if (ch || st.cur < 0 || st.cur >= (int)steps.size()) st.cur = (int)steps.size() - 1;       // a new choice: the latest step
    // the totals, by row and by step
    std::map<std::string, std::map<std::string, Cell>> rr, aa; std::vector<std::string> reasons; std::map<std::string, std::string> rname;
    for (auto& b : raw.bills) {
        if (b.ym < from || b.ym > to) continue;
        const std::string k = keyOf(b.ym, b.id);
        for (auto& l : b.reasons) { if (!rname.count(l.key)) { rname[l.key] = l.name; reasons.push_back(l.key); } Cell& c = rr[l.key][k]; c.amt += l.amt; c.paid += l.paid; }
        for (auto& l : b.shares) { Cell& c = aa[l.key][k]; c.amt += l.amt; c.paid += l.paid; }
    }
    std::vector<std::string> apts;
    if (raw.anyWhole) apts.push_back(kWhole);                 // the building as one: first
    for (auto& a : raw.aptOrder) apts.push_back(a);
    for (auto& [k, v] : aa) if (std::find(apts.begin(), apts.end(), k) == apts.end()) apts.push_back(k);     // an apartment since removed

    if (raw.bills.empty()) { ImGui::Spacing(); ImGui::TextDisabled("Δεν έχουν καταχωριστεί μηνιαία έξοδα ακόμα."); return; }
    // «◀ the step we view ▶»
    ImGui::Spacing();
    bool moved = false;
    if (steps.empty()) { ImGui::TextDisabled("Καμία έκδοση εξόδων σε αυτό το διάστημα."); return; }
    ImGui::BeginDisabled(st.cur <= 0); if (ImGui::ArrowButton("##mgprev", ImGuiDir_Left)) { st.cur--; moved = true; } ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Προηγούμενο");
    ImGui::SameLine();
    ImGui::SetWindowFontScale(1.2f);
    {   const std::string l = steps[st.cur].label; const float w = std::max(260.0f, ImGui::CalcTextSize(l.c_str()).x + 30);
        const float x0 = ImGui::GetCursorPosX(); ImGui::SetCursorPosX(x0 + (w - ImGui::CalcTextSize(l.c_str()).x) * 0.5f);
        ImGui::AlignTextToFramePadding(); ImGui::TextColored(kColLink, "%s", l.c_str()); ImGui::SameLine(x0 + w); }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::BeginDisabled(st.cur >= (int)steps.size() - 1); if (ImGui::ArrowButton("##mgnext", ImGuiDir_Right)) { st.cur++; moved = true; } ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Επόμενο");
    ImGui::SameLine(); ImGui::TextDisabled("%d / %d", st.cur + 1, (int)steps.size());
    ImGui::SameLine(0, 24); ImGui::Checkbox("Όλο το διάστημα σε στήλες", &st.all);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Μία στήλη για κάθε βήμα του διαστήματος (όσα δεν χωράνε: στην επόμενη σελίδα στηλών).\nΧωρίς αυτό: μόνο το βήμα που βλέπετε και το σύνολο του διαστήματος.");
    ImGui::TextDisabled("Κάθε κελί: πληρώθηκε / εκδόθηκε · πράσινο = πληρώθηκε όλο · πορτοκαλί = χρωστιέται · — = δεν εκδόθηκε τίποτα. Περάστε το ποντίκι για λεπτομέρειες.");

    auto cellDraw = [](const Cell* c, const char* owedWord) {
        if (!c || c->amt == 0) { ImGui::TextDisabled("—"); return; }
        ImGui::TextColored(c->paid >= c->amt ? kColIn : kColOwed, "%s / %s", Eur(FromCents(c->paid)).c_str(), Eur(FromCents(c->amt)).c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Εκδόθηκαν %s\nΠληρώθηκαν %s\n%s %s", Eur(FromCents(c->amt)).c_str(), Eur(FromCents(c->paid)).c_str(), owedWord, Eur(FromCents(c->amt - c->paid)).c_str());
    };
    // every step in columns: as many as fit the width, the rest on the next page of columns (the same for the three tables)
    constexpr float kFirstW = 240.0f, kStepW = 175.0f, kTotW = 210.0f;
    std::vector<int> shown;                                   // which steps are columns
    if (st.all) {
        const int per = std::max(1, (int)((ImGui::GetContentRegionAvail().x - kFirstW - kTotW) / kStepW)), pages = ((int)steps.size() + per - 1) / per;
        if (moved || ch) st.colPage = st.cur / per;                        // the arrows bring the step into view
        st.colPage = std::clamp(st.colPage, 0, pages - 1);
        for (int k = st.colPage * per; k < std::min((int)steps.size(), (st.colPage + 1) * per); k++) shown.push_back(k);
        if (pages > 1) {
            ImGui::BeginDisabled(st.colPage <= 0); if (ImGui::ArrowButton("##mgcolprev", ImGuiDir_Left)) st.colPage--; ImGui::EndDisabled();
            ImGui::SameLine(); ImGui::Text("Στήλες %d–%d από %d", shown.front() + 1, shown.back() + 1, (int)steps.size());
            ImGui::SameLine(); ImGui::BeginDisabled(st.colPage >= pages - 1); if (ImGui::ArrowButton("##mgcolnext", ImGuiDir_Right)) st.colPage++; ImGui::EndDisabled();
        }
    } else shown.push_back(st.cur);
    const int nc = (int)shown.size() + 2;                      // the name, the steps, the total
    // one table of the three, on the list module: same columns, same widths, and a column moved in one moves in all
    struct GridView { std::string key; ListView g; std::vector<std::string> names; std::vector<ListColDef> defs; };
    static std::map<std::string, GridView> gvs;
    std::string colKey = std::to_string(st.step); for (int k : shown) colKey += "|" + steps[k].key;
    if (st.orderKey != colKey) { st.orderKey = colKey; st.order.clear(); for (int i = 0; i < nc; i++) st.order.push_back(i); }
    auto viewOf = [&](const char* id, const char* first, const char* last) -> GridView& {
        GridView& v = gvs[std::string(id) + "#" + std::to_string(bid)];
        if (v.key != colKey) {
            v.key = colKey; v.g = ListView{}; v.g.rememberOrder = false; v.names.clear(); v.defs.clear();
            v.names.push_back(first); for (int k : shown) v.names.push_back(steps[k].label); v.names.push_back(last);
            for (auto& n : v.names) v.defs.push_back({ n.c_str(), ImGuiTableColumnFlags_WidthFixed, 0.0f, true });
            v.g.colShare.assign((size_t)nc, kStepW); v.g.colShare.front() = kFirstW; v.g.colShare.back() = kTotW;
        }
        v.g.order = st.order; return v; };
    auto markCur = [&](int c) { if (st.all && c >= 1 && c <= (int)shown.size() && shown[c - 1] == st.cur) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, ImGui::GetColorU32(ImVec4(0.30f, 0.55f, 0.90f, 0.16f))); };
    auto grid = [&](const char* id, const char* first, const std::vector<std::string>& rows, const std::map<std::string, std::map<std::string, Cell>>& data,
                    const std::map<std::string, std::string>* names, const char* owedWord, float maxH) {
        GridView& v = viewOf(id, first, st.all ? "Σύνολο" : "Σύνολο διαστήματος"); ListView& g = v.g;
        auto cellOf = [&](const std::string& row, int c) -> Cell {        // a step's cell; the last column: every step of the range
            Cell r; auto it = data.find(row); if (it == data.end() || c < 1) return r;
            if (c <= (int)shown.size()) { auto jt = it->second.find(steps[shown[c - 1]].key); return jt == it->second.end() ? r : jt->second; }
            for (auto& s : steps) { auto jt = it->second.find(s.key); if (jt != it->second.end()) { r.amt += jt->second.amt; r.paid += jt->second.paid; } }
            return r; };
        auto text = [&](const std::string& row, int c) -> std::string {
            if (c == 0) return names ? names->at(row) : row;
            const Cell x = cellOf(row, c); return x.amt == 0 ? std::string("—") : Eur(FromCents(x.paid)) + " / " + Eur(FromCents(x.amt)); };
        g.DrawClearFilters();
        std::vector<const std::string*> list; for (auto& r : rows) if (ListRowMatches(r, g, text, nc)) list.push_back(&r);
        GridSort(list, g.sort, [&](int c, const std::string& a, const std::string& b) { return c == 0 ? CmpText(text(a, 0), text(b, 0)) : Cmp3(cellOf(a, c).amt, cellOf(b, c).amt); });
        g.pager.total = (int)list.size(); if (g.pager.offset >= g.pager.total) g.pager.Reset();
        g.BindShown(list, rows, text, nc);
        g.footRows = 1;                                                    // our own «Σύνολο»: paid / issued
        ImGui::PushID(id);
        if (g.Begin(id, "##grid", v.defs.data(), nc, ImGuiTableFlags_ScrollY, ImVec2(0, std::min(ListView::HeightFor(g.pager.total + 1), maxH)))) {
            for (int i = g.pager.offset; i < std::min(g.pager.total, g.pager.offset + g.pager.pageSize); i++) {
                const std::string& row = *list[i]; g.Row();
                for (int d = 0; d < nc; d++) {
                    if (!ImGui::TableSetColumnIndex(d)) continue;
                    const int c = g.order[d]; markCur(c);
                    if (c == 0) { if (row == kWhole) ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.45f, 1), "%s", text(row, 0).c_str()); else CellText(text(row, 0).c_str()); }
                    else { const Cell x = cellOf(row, c); cellDraw(&x, owedWord); }
                }
            }
            ImGui::TableNextRow();
            for (int d = 0; d < nc; d++) {
                if (!ImGui::TableSetColumnIndex(d)) continue;
                const int c = g.order[d]; markCur(c);
                if (c == 0) { ImGui::TextColored(kColLink, "Σύνολο"); continue; }
                Cell t; for (auto* r : list) { const Cell x = cellOf(*r, c); t.amt += x.amt; t.paid += x.paid; } cellDraw(&t, owedWord);
            }
            g.End();
        }
        DrawPager(g.pager, "pg");
        ImGui::PopID();
        st.order = g.order;
    };
    // ---- the fund at the end of each step (now, for the step still running), in the same columns
    struct FundAt { bool known = false; double start = 0, end = 0; };
    static std::map<int, Cached<std::vector<FundAt>>> fc;
    const auto& fund = fc[bid].get(std::to_string(st.step) + "|" + from + "|" + to + "|" + nowYm, [&] {
        std::vector<FundAt> v; std::vector<DataConn::FundMove> moves; double before = 0;
        for (size_t k = 0; k < steps.size(); k++) {
            FundAt f; std::string last;                      // the step's last month inside the range
            for (std::string m = from; m <= to; m = AddMonthsYm(m, 1)) if (st.step == 0 ? m == steps[k].key.substr(0, 7) : keyOf(m, 0) == steps[k].key) { if (last.empty() && m <= nowYm && k == 0) before = g_app.conn->monthFund(bid, m).fundStart; if (m <= nowYm) last = m; }
            if (!last.empty()) {
                f.known = true; f.start = before;
                const bool again = st.step == 0 && k + 1 < steps.size() && steps[k + 1].key.substr(0, 7) == last;      // issued again in the same month: up to the next issue
                if (!again) f.end = g_app.conn->monthFund(bid, last).fundEnd;
                else {
                    if (moves.empty()) moves = g_app.conn->pageFundMoves(bid, 0, 1000000, true);
                    const int nextId = std::atoi(steps[k + 1].key.substr(8).c_str()); std::string made; for (auto& b : raw.bills) if (b.id == nextId) made = b.made;
                    long long c = 0; for (auto& m : moves) if (m.date.substr(0, 7) <= last && m.created_at < made) c += (m.direction == "in" ? 1 : -1) * ToCents(m.amount);
                    f.end = FromCents(c);
                }
                before = f.end;
            }
            v.push_back(f);
        }
        return v; });
    const float fundH = ListView::HeightFor(1);
    auto fundRow = [&] {
        GridView& v = viewOf("mg_fund", "Αποθεματικό", "Μεταβολή διαστήματος"); ListView& g = v.g;
        auto change = [](double d) { return (ToCents(d) > 0 ? "+" : "") + Eur(d); };
        double a = 0, z = 0; bool any = false; for (auto& f : fund) if (f.known) { if (!any) a = f.start; z = f.end; any = true; }
        const std::vector<int> one{ 0 };
        auto text = [&](const int&, int c) -> std::string {
            if (c == 0) return "Στο τέλος του βήματος";
            if (c > (int)shown.size()) return any ? change(MoneySub(z, a)) : std::string("—");
            const FundAt& f = fund[shown[c - 1]]; return f.known ? Eur(f.end) : std::string("—"); };
        const std::vector<const int*> list{ &one[0] };
        g.pager.total = 1; g.BindShown(list, one, text, nc);
        ImGui::PushID("mg_fund");
        if (g.Begin("mg_fund", "##grid", v.defs.data(), nc, ImGuiTableFlags_ScrollY, ImVec2(0, fundH))) {
            g.Row();
            for (int d = 0; d < nc; d++) {
                if (!ImGui::TableSetColumnIndex(d)) continue;
                const int c = g.order[d]; markCur(c); const std::string t = text(0, c);
                if (c == 0) CellText(t.c_str());
                else if (t == "—") ImGui::TextDisabled("—");
                else if (c > (int)shown.size()) ImGui::TextColored(ToCents(MoneySub(z, a)) < 0 ? kColOut : kColIn, "%s", ShowDate(t).c_str());
                else {
                    const FundAt& f = fund[shown[c - 1]]; const double by = MoneySub(f.end, f.start);
                    ImGui::TextColored(ToCents(f.end) < 0 ? kColOut : kColIn, "%s", ShowDate(t).c_str());
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Στην αρχή %s\nΣτο τέλος %s\nΜεταβολή %s", Eur(f.start).c_str(), Eur(f.end).c_str(), change(by).c_str());
                    if (ToCents(by) != 0) { ImGui::SameLine(); ImGui::TextDisabled("(%s)", change(by).c_str()); }
                }
            }
            g.End();
        }
        ImGui::PopID();
        st.order = g.order;
    };
    const float fundBlock = fundH + ImGui::GetFrameHeightWithSpacing() * 2.0f;
    const float avail = ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 3.0f - fundBlock;
    SectionTitle("Αιτίες εξόδων (πληρώθηκε / εκδόθηκε)");
    if (reasons.empty()) ImGui::TextDisabled("Καμία αιτία εξόδων σε αυτό το διάστημα.");
    else grid("mg_reasons", "Αιτία", reasons, rr, &rname, "Μένει να πληρωθεί", std::max(140.0f, avail * 0.45f));
    ImGui::Spacing();
    SectionTitle("Διαμερίσματα (πλήρωσαν / τους αναλογούσε)");
    grid("mg_apts", "Διαμέρισμα", apts, aa, nullptr, "Χρωστάει", std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() - fundBlock));
    ImGui::Spacing();
    SectionTitle("Αποθεματικό (πόσο είχε)");
    fundRow();
}

#if 0   // (the first month grid: every month in columns, no step / range)
static void DrawMonthGridOld(int bid) {
    struct Cell { long long amt = 0, paid = 0; };
    struct G { std::vector<std::string> months; std::vector<std::string> reasons, apts; std::map<std::string, std::map<std::string, Cell>> r, a; };
    static std::map<int, Cached<G>> gc;
    const G& g = gc[bid].get(std::to_string((int)(ImGui::GetTime() / 3.0)), [&] {
        G x; std::set<std::string> ms; std::map<std::string, std::string> rname; std::vector<std::string> aptOrder;
        for (auto& a : g_app.conn->getApartmentsForBuilding(bid)) aptOrder.push_back("Διαμ. " + a.label);
        bool whole = false;
        for (auto& b : g_app.conn->getMonthlyBills(bid, "")) {
            ms.insert(b.ym);
            for (auto& r : g_app.conn->getBillReasons(b.id)) {
                const std::string k = FoldGreek(VTrim(r.reason)); if (!rname.count(k)) { rname[k] = VTrim(r.reason); x.reasons.push_back(k); }
                Cell& c = x.r[k][b.ym]; c.amt += ToCents(r.amount); c.paid += std::min(ToCents(r.paid_amt), ToCents(r.amount));
            }
            for (auto& sh : g_app.conn->getBillShares(b.id)) {
                const std::string k = b.whole || sh.apartment_id <= 0 ? std::string("Όλη η πολυκατοικία") : "Διαμ. " + sh.apartment;
                if (k == "Όλη η πολυκατοικία") whole = true;
                Cell& c = x.a[k][b.ym]; c.amt += ToCents(sh.amount); c.paid += std::min(ToCents(sh.paid), ToCents(sh.amount));
            }
        }
        x.months.assign(ms.begin(), ms.end());
        for (auto& k : x.reasons) k = rname[k] + "\x1f" + k;      // shown name + key
        for (auto& a : aptOrder) if (x.a.count(a)) x.apts.push_back(a);
        for (auto& [k, v] : x.a) if (std::find(x.apts.begin(), x.apts.end(), k) == x.apts.end() && k != "Όλη η πολυκατοικία") x.apts.push_back(k);
        if (whole) x.apts.push_back("Όλη η πολυκατοικία");
        return x; });
    if (g.months.empty()) { ImGui::Spacing(); ImGui::TextDisabled("Δεν έχουν καταχωριστεί μηνιαία έξοδα ακόμα."); return; }
    ImGui::TextDisabled("Ανά μήνα: πράσινο = πληρώθηκε όλο · πορτοκαλί = χρωστιέται (μέρος ή όλο) · — = δεν υπήρχε τον μήνα. Περάστε το ποντίκι για λεπτομέρειες.");
    auto cellDraw = [](const Cell* c, const char* owedWord) {
        if (!c || c->amt == 0) { ImGui::TextDisabled("—"); return; }
        const bool done = c->paid >= c->amt;
        if (done) ImGui::TextColored(kColIn, "%s", Eur(FromCents(c->amt)).c_str());
        else if (c->paid > 0) ImGui::TextColored(kColOwed, "%s / %s", Eur(FromCents(c->paid)).c_str(), Eur(FromCents(c->amt)).c_str());
        else ImGui::TextColored(kColOwed, "%s", Eur(FromCents(c->amt)).c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ποσό %s\nΠληρώθηκαν %s\n%s %s", Eur(FromCents(c->amt)).c_str(), Eur(FromCents(c->paid)).c_str(), owedWord, Eur(FromCents(c->amt - c->paid)).c_str());
    };
    auto grid = [&](const char* id, const char* first, const std::vector<std::string>& rows, const std::map<std::string, std::map<std::string, Cell>>& data, bool keyed, const char* owedWord) {
        const int nc = (int)g.months.size() + 2;
        const float h = std::min(ImGui::GetFrameHeightWithSpacing() * (rows.size() + 2.5f), ImGui::GetContentRegionAvail().y * 0.48f);
        if (!ImGui::BeginTable(id, std::min(nc, 512), ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit, ImVec2(0, std::max(120.0f, h)))) return;
        ImGui::TableSetupScrollFreeze(1, 1);
        ImGui::TableSetupColumn(first, ImGuiTableColumnFlags_WidthFixed, 230.0f);
        for (auto& m : g.months) ImGui::TableSetupColumn(ShowDate(m).c_str(), ImGuiTableColumnFlags_WidthFixed, 120.0f);
        ImGui::TableSetupColumn("Σύνολο", ImGuiTableColumnFlags_WidthFixed, 140.0f);
        ImGui::TableHeadersRow();
        Cell totAll; std::map<std::string, Cell> colTot;
        for (auto& row : rows) {
            const std::string shown = keyed ? row.substr(0, row.find('\x1f')) : row, key = keyed ? row.substr(row.find('\x1f') + 1) : row;
            auto it = data.find(key);
            ImGui::TableNextRow(); ImGui::TableNextColumn(); CellText(shown.c_str());
            Cell sum;
            for (auto& m : g.months) {
                ImGui::TableNextColumn();
                const Cell* c = nullptr; if (it != data.end()) { auto jt = it->second.find(m); if (jt != it->second.end()) c = &jt->second; }
                cellDraw(c, owedWord);
                if (c) { sum.amt += c->amt; sum.paid += c->paid; colTot[m].amt += c->amt; colTot[m].paid += c->paid; }
            }
            ImGui::TableNextColumn(); cellDraw(&sum, owedWord); totAll.amt += sum.amt; totAll.paid += sum.paid;
        }
        ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextColored(kColLink, "Σύνολο μήνα");
        for (auto& m : g.months) { ImGui::TableNextColumn(); auto t = colTot.find(m); cellDraw(t == colTot.end() ? nullptr : &t->second, owedWord); }
        ImGui::TableNextColumn(); cellDraw(&totAll, owedWord);
        ImGui::EndTable();
    };
    SectionTitle("Αιτίες εξόδων ανά μήνα (τι εκδόθηκε, πληρώθηκε ή χρωστιέται)");
    grid("mg_reasons", "Αιτία", g.reasons, g.r, true, "Μένει να πληρωθεί");
    ImGui::Spacing();
    SectionTitle("Διαμερίσματα ανά μήνα (τι τους αναλογούσε, τι πλήρωσαν)");
    grid("mg_apts", "Διαμέρισμα", g.apts, g.a, false, "Χρωστάει");
}

#endif

struct MonthRow { DataConn::MonthlyBill b; int shares = 0, paidUp = 0; double fundBefore = 0, fundAfter = 0; bool fundKnown = false; };
// «Ως πολυκατοικία»: the months logged on the whole building (one line, nobody's share yet), and what was collected on them.
// Each is split later into the apartments: first each apartment's share, then of what was already collected who paid what.
// Only then is it a normal month: in the end only the apartments pay.
static bool g_wholeTabReq = false;
void OpenBuildingWholeMonths(int bid) { OpenManagedBuilding(bid); g_wholeTabReq = true; }
static int g_wholeSplitReq = -1;
static int g_splitBid = -1;
void OpenWholeMonthSplit(int bid, int billId) { g_splitBid = bid; g_wholeSplitReq = billId; }
static int WholeMonthsCount(int bid) {
    int n = 0; for (auto& b : g_app.conn->getMonthlyBills(bid, "")) if (b.whole) n++; return n;
}
// the analysis of a month logged on the whole building, opened from the month's card (old or current) and drawn on top of
// everything: nothing collected = only the shares; all collected = each paid its share; some collected = shares, then who paid what
void DrawWholeSplitWindow() {
    const int bid = g_splitBid;
    static int splitId = -1; bool openSplit = false;
    if (g_wholeSplitReq > 0) { splitId = g_wholeSplitReq; g_wholeSplitReq = -1; openSplit = true; }
    if (bid <= 0) return;
    static Cached<std::vector<DataConn::MonthlyBill>> bc;
    const auto& bills = bc.get(std::to_string(bid) + "|" + std::to_string((long long)g_app.conn->dataVersion()), [&] { return g_app.conn->getMonthlyBills(bid, ""); });
    if (openSplit) ImGui::OpenPopup("Ανάλυση στα διαμερίσματα");
    // ---- the split: shares first, then who paid what of what was collected
    ImGui::SetNextWindowSize(ImVec2(960, 0), ImGuiCond_Appearing);
    if (BeginModalFit("Ανάλυση στα διαμερίσματα", nullptr, ImGuiWindowFlags_None)) {
        struct R { int apt, user; std::string label, name; double share = 0, paid = 0; };
        static std::vector<R> rows; static std::string err;
        DataConn::MonthlyBill b; for (auto& x : bills) if (x.id == splitId) b = x;
        if (ImGui::IsWindowAppearing()) {
            rows.clear(); err.clear();
            const auto res = g_app.conn->getResidents(bid, false);
            for (auto& a : g_app.conn->getApartmentsForBuilding(bid))
                for (auto& r : res) if (r.apartment_id == a.id && r.active()) { rows.push_back({ a.id, r.user_id, a.label, r.full_name }); break; }
            // nothing filled in: the shares and who paid are written freely, with the helpers below
        }
        if (b.id <= 0) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); return; }
        const long long C = ToCents(b.collected), T = ToCents(b.total);
        const bool needPaid = C > 0 && C < T;            // only some collected: who paid what is written too
        ImGui::SetWindowFontScale(1.15f); ImGui::Text("Έξοδα %s · %s", ShowDate(b.ym).c_str(), b.status == "open" ? "τρέχων μήνας" : "παλιός μήνας"); ImGui::SetWindowFontScale(1.0f);
        {   long long s0 = 0, p0 = 0; for (auto& r : rows) { s0 += ToCents(r.share); p0 += ToCents(r.paid); }
            auto target = [](const char* what, long long done, long long goal) {   // a clear target: goal, written, left
                const long long left = goal - done;
                ImGui::Text("%s", what); ImGui::SameLine(300);
                ImGui::ProgressBar(goal > 0 ? std::min(1.0f, (float)done / (float)goal) : 1.0f, ImVec2(220, 0), (Eur(FromCents(done)) + " / " + Eur(FromCents(goal))).c_str());
                ImGui::SameLine();
                if (left == 0) ImGui::TextColored(kColIn, "σωστό"); else ImGui::TextColored(kColOut, "%s %s", left > 0 ? "μένουν" : "περισσεύουν", Eur(FromCents(std::llabs(left))).c_str()); };
            target(needPaid ? "1. Μοιράστε τα έξοδα:" : "Μοιράστε τα έξοδα:", s0, T);
            if (needPaid) target("2. Ποιος πλήρωσε τα εισπραγμένα:", p0, C);
            else if (C <= 0) ImGui::TextDisabled("Δεν έχει εισπραχθεί τίποτα: κάθε διαμέρισμα θα χρωστάει το μερίδιό του.");
            else ImGui::TextDisabled("Έχουν εισπραχθεί όλα: κάθε διαμέρισμα έχει πληρώσει το μερίδιό του.");
        }
        ImGui::Separator();
        if (rows.empty()) ImGui::TextColored(kColOwed, "Η πολυκατοικία δεν έχει διαμερίσματα με ενοίκους.");
        long long ss = 0, sp = 0; bool over = false;
        for (auto& r : rows) { ss += ToCents(r.share); sp += ToCents(r.paid); }
        const long long restS = ToCents(b.total) - ss, restP = ToCents(b.collected) - sp;     // still to give out, before this frame's edits
        // helpers: equal shares, shares by what each had paid, what was collected spread by the shares; or clear
        auto spread = [&](long long total, auto weightOf, auto set) {        // exact cents by weight (equal when every weight is 0)
            long long W = 0; for (auto& r : rows) W += weightOf(r);
            const long long n = (long long)rows.size(); if (n == 0) return;
            long long given = 0; std::vector<long long> part(rows.size());
            for (size_t i = 0; i < rows.size(); i++) { part[i] = W > 0 ? total * weightOf(rows[i]) / W : total / n; given += part[i]; }
            for (size_t i = 0; given < total && !rows.empty(); i = (i + 1) % rows.size()) { if (W == 0 || weightOf(rows[i]) > 0) { part[i]++; given++; } }
            for (size_t i = 0; i < rows.size(); i++) set(rows[i], part[i]);
        };
        ImGui::TextDisabled("Μερίδια:"); ImGui::SameLine();
        if (ImGui::SmallButton("Ίσα##s")) spread(ToCents(b.total), [](const R&) { return 0LL; }, [](R& r, long long c) { r.share = FromCents(c); });
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ίσο μερίδιο σε κάθε διαμέρισμα");
        if (needPaid) ImGui::SameLine();
        if (needPaid && ImGui::SmallButton("Τα υπόλοιπα όπως τα πληρωμένα##s") && sp > 0) {
            spread(restS, [](const R& r) { return ToCents(r.paid); }, [](R& r, long long c) { r.share = FromCents(ToCents(r.share) + c); }); }
        if (needPaid && ImGui::IsItemHovered()) ImGui::SetTooltip("Ό,τι μένει από τα έξοδα μοιράζεται ανάλογα με όσα έχει πληρώσει το καθένα");
        ImGui::SameLine(); if (ImGui::SmallButton("Καθαρισμός##s")) for (auto& r : rows) r.share = 0;
        if (needPaid) { ImGui::SameLine(0, 24); ImGui::TextDisabled("Πληρωμένα:"); ImGui::SameLine(); }
        if (needPaid && ImGui::SmallButton("Ανάλογα με τα μερίδια##p") && ss > 0) {
            spread(ToCents(b.collected), [](const R& r) { return ToCents(r.share); }, [](R& r, long long c) { r.paid = FromCents(c); }); }
        if (needPaid && ImGui::IsItemHovered()) ImGui::SetTooltip("Όσα εισπράχθηκαν μοιράζονται ανάλογα με το μερίδιο του καθενός");
        if (needPaid) { ImGui::SameLine(); if (ImGui::SmallButton("Καθαρισμός##p")) for (auto& r : rows) r.paid = 0; }
        ss = 0; sp = 0;
        // who paid what is asked only when a part was collected: nothing = nobody paid, all = everybody paid his share
        if (!rows.empty() && ImGui::BeginTable(needPaid ? "wsplit" : "wsplit1", needPaid ? 5 : 3, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("Διαμέρισμα", 0, 130); ImGui::TableSetupColumn("Ένοικος", 0, 220); ImGui::TableSetupColumn(needPaid ? "1. Μερίδιο" : "Μερίδιο", 0, 190);
            if (needPaid) { ImGui::TableSetupColumn("2. Είχε πληρώσει", 0, 190); ImGui::TableSetupColumn("Θα χρωστάει", 0, 110); }
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < rows.size(); i++) {
                auto& r = rows[i]; ImGui::PushID((int)i); ImGui::TableNextRow();
                ImGui::TableNextColumn(); CellText(r.label.c_str());
                ImGui::TableNextColumn(); CellText(r.name.empty() ? "(χωρίς όνομα)" : r.name.c_str());
                ImGui::TableNextColumn(); ImGui::SetNextItemWidth(110); ImGui::InputDouble("##s", &r.share, 0, 0, "%.2f"); r.share = std::max(0.0, RoundMoney(r.share));
                if (restS > 0) { ImGui::SameLine(); if (ImGui::SmallButton("+υπόλ.##s")) r.share = FromCents(ToCents(r.share) + restS);
                                 if (ImGui::IsItemHovered()) ImGui::SetTooltip("Όλο το υπόλοιπο των εξόδων (%s) σε αυτό", Eur(FromCents(restS)).c_str()); }
                if (!needPaid) { r.paid = C <= 0 ? 0.0 : r.share; ss += ToCents(r.share); sp += ToCents(r.paid); ImGui::PopID(); continue; }
                ImGui::TableNextColumn(); ImGui::SetNextItemWidth(110); ImGui::InputDouble("##p", &r.paid, 0, 0, "%.2f"); r.paid = std::max(0.0, RoundMoney(r.paid));
                {   const long long room = std::min(restP, ToCents(r.share) - ToCents(r.paid));          // as much as is left, up to its share
                    if (room > 0) { ImGui::SameLine(); if (ImGui::SmallButton("+υπόλ.##p")) r.paid = FromCents(ToCents(r.paid) + room);
                                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Από όσα εισπράχθηκαν και δεν έχουν δοθεί: %s σε αυτό (ως το μερίδιό του)", Eur(FromCents(room)).c_str()); } }
                ImGui::TableNextColumn(); const long long o = ToCents(r.share) - ToCents(r.paid);
                if (o < 0) { over = true; ImGui::TextColored(kColOut, "πάνω από το μερίδιο"); } else if (o == 0) ImGui::TextColored(kColIn, "εξοφλημένο"); else ImGui::TextColored(kColOwed, "%s", Eur(FromCents(o)).c_str());
                ss += ToCents(r.share); sp += ToCents(r.paid);
                ImGui::PopID();
            }
            ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextDisabled("Σύνολο"); ImGui::TableNextColumn();
            ImGui::TableNextColumn(); ImGui::TextColored(ss == T ? kColIn : kColOut, "%s / %s", Eur(FromCents(ss)).c_str(), Eur(b.total).c_str());
            if (needPaid) {
                ImGui::TableNextColumn(); ImGui::TextColored(sp == C ? kColIn : kColOut, "%s / %s", Eur(FromCents(sp)).c_str(), Eur(b.collected).c_str());
                ImGui::TableNextColumn(); ImGui::TextColored(kColOwed, "%s", Eur(FromCents(ss - sp)).c_str());
            }
            ImGui::EndTable();
        }
        const long long ds = ToCents(b.total) - ss, dp = ToCents(b.collected) - sp;
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
        ImGui::BeginDisabled(rows.empty() || ds != 0 || dp != 0 || over);
        if (ds != 0 || dp != 0) { ImGui::TextColored(kColOut, needPaid ? "Συμπληρώστε και τα δύο για να γίνει η ανάλυση." : "Μοιράστε όλα τα έξοδα για να γίνει η ανάλυση."); }
        if (FormButton("Ανάλυση", ImVec2(150, 0))) {
            std::vector<DataConn::WholeSplit> v; for (auto& r : rows) { DataConn::WholeSplit w; w.apartment_id = r.apt; w.user_id = r.user; w.share = r.share; w.paid = r.paid; v.push_back(w); }
            if (g_app.conn->splitWholeBill(splitId, v)) { g_app.reloadAll(); ImGui::CloseCurrentPopup(); } else err = g_app.conn->takeLastError();
        }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}
static void DrawExpenseHistoryTab(int bid) {
    const BillTabData& v = BillData(bid);
    struct H { std::vector<MonthRow> rows; double total = 0, collected = 0, covered = 0, owed = 0; int covers = 0; };
    static std::map<int, Cached<H>> hc;
    const H& h = hc[bid].get("", [&] {
        H x;
        const auto moves = g_app.conn->pageFundMoves(bid, 0, 1000000, false);          // newest first, each with the fund right after it
        std::vector<DataConn::MonthlyBill> all = v.done; for (auto& b : v.active) all.push_back(b);
        std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.ym > b.ym; });
        for (auto& b : all) {
            MonthRow r; r.b = b;
            for (auto& s : BillSharesView(b)) { r.shares++; if (ToCents(s.balance) <= 0) r.paidUp++; }
            if (b.status == "resolved") {
                const std::string cover = "Κάλυψη κόστους " + b.ym + ":";
                for (auto& m : moves) {
                    if (ToCents(b.covered) > 0 ? m.description.rfind(cover, 0) == 0 : m.date <= b.resolved_date) {
                        r.fundAfter = m.balance; r.fundBefore = ToCents(b.covered) > 0 ? FromCents(ToCents(m.balance) + ToCents(b.covered)) : m.balance; r.fundKnown = true; break; }
                }
                if (!r.fundKnown && ToCents(b.covered) == 0) r.fundKnown = true;         // no move before that day: the fund was empty
                x.covered = FromCents(ToCents(x.covered) + ToCents(b.covered)); if (ToCents(b.covered) > 0) x.covers++;
            }
            x.total = FromCents(ToCents(x.total) + ToCents(b.total)); x.collected = FromCents(ToCents(x.collected) + ToCents(b.collected));
            x.owed = FromCents(ToCents(x.owed) + ToCents(b.owed));
            x.rows.push_back(r);
        }
        return x; });
    if (h.rows.empty()) { ImGui::TextDisabled("Κανένας μήνας ακόμα."); return; }
    // the months together
    if (ImGui::BeginTable("histtiles", 5, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        const ImVec2 ts(ImGui::GetContentRegionAvail().x / 5 - 8, 70);
        ImGui::TableNextColumn(); StatTile((std::to_string(h.rows.size()) + " μήνες · κόστος").c_str(), Eur(h.total), ImVec4(0.95f, 0.75f, 0.45f, 1), nullptr, ts);
        ImGui::TableNextColumn(); StatTile("Μέσο κόστος μήνα", Eur(FromCents(ToCents(h.total) / (long long)h.rows.size())), kColMuted, nullptr, ts);
        ImGui::TableNextColumn(); StatTile("Εισπράχθηκαν από ενοίκους", Eur(h.collected), kColIn, nullptr, ts);
        ImGui::TableNextColumn(); StatTile(("Από το αποθεματικό (" + std::to_string(h.covers) + " μήνες)").c_str(), Eur(h.covered), ToCents(h.covered) > 0 ? kColOut : kColMuted, nullptr, ts);
        ImGui::TableNextColumn(); StatTile("Χρωστάνε ακόμα", Eur(h.owed), ToCents(h.owed) > 0 ? kColOwed : kColMuted, nullptr, ts);
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Κάθε μήνας: πόσοι πλήρωσαν, με τι πληρώθηκε το κόστος, το αποθεματικό τη μέρα της πληρωμής, τι χρωστάνε ακόμα. Κλικ: η καρτέλα του μήνα.");
    enum { H_YM, H_SPLIT, H_TOTAL, H_COL, H_WHO, H_HOW, H_FUND, H_LEFT, H_PAID, H_WHAT, H_N };
    static const ListColDef cols[H_N] = { LC("Μήνας"), LC("Στα διαμερίσματα"), LC("Κόστος"), LC("Εισπράχθηκαν"), LC("Πλήρωσαν"), LC("Πληρώθηκε από"), LC("Αποθεματικό στην πληρωμή"),
                                          LC("Χρωστούν από τον μήνα"), LC("Ημ/νία πληρωμής"), LC("Τι έγινε") };
    auto how = [](const MonthRow& r) -> std::string {
        if (r.b.status != "resolved") return "—";
        if (ToCents(r.b.covered) <= 0) return "εισπράξεις";
        if (ToCents(r.b.covered) >= ToCents(r.b.total)) return "αποθεματικό " + Eur(r.b.covered);
        return "εισπράξεις + αποθεματικό " + Eur(r.b.covered); };
    auto what = [](const MonthRow& r) -> std::string {
        const bool res = r.b.status == "resolved", owe = ToCents(r.b.owed) > 0;
        if (!res) return owe ? "ενεργός: μαζεύουμε" : "ενεργός: μαζεύτηκαν όλα, να πληρωθεί";
        if (ToCents(r.b.covered) <= 0) return "πληρώθηκε από τις εισπράξεις";
        return owe ? "το αποθεματικό κάλυψε, οι οφειλές του επιστρέφουν" : "το αποθεματικό κάλυψε και ξαναγέμισε"; };
    auto text = [&](const MonthRow& r, int c) -> std::string { switch (c) {
        case H_YM: return ShowDate(r.b.ym); case H_TOTAL: return Eur(r.b.total); case H_COL: return Eur(r.b.collected);
        case H_WHO: return r.b.whole ? (r.paidUp ? "η πολυκατοικία" : "όχι ακόμα") : std::to_string(r.paidUp) + " / " + std::to_string(r.shares);
        case H_SPLIT: return r.b.whole ? "αναμένεται" : "αναλύθηκε";
        case H_HOW: return how(r);
        case H_FUND: return r.b.status != "resolved" || !r.fundKnown ? "—" : ToCents(r.b.covered) > 0 ? Eur(r.fundBefore) + " → " + Eur(r.fundAfter) : Eur(r.fundAfter);
        case H_LEFT: return Eur(r.b.owed); case H_PAID: return r.b.status == "resolved" ? ShowDate(r.b.resolved_date) : "ενεργός";
        case H_WHAT: return what(r); default: return ""; } };
    auto num = [](const MonthRow& r, int c) -> double { switch (c) { case H_TOTAL: return r.b.total; case H_COL: return r.b.collected; case H_LEFT: return r.b.owed; default: return std::nan(""); } };
    static std::map<int, ListView> hG;
    hG[bid].Numbers({ {H_TOTAL, LN_MONEY, true}, {H_COL, LN_MONEY, false}, {H_LEFT, LN_MONEY, false} });
    DrawMiniListN("hist", hG[bid], cols, H_N, h.rows, text, [&](const MonthRow& r, int c) {
        if (c == H_YM) { if (LinkCell(text(r, c))) OpenBillWindow(r.b); }
        else if (c == H_SPLIT) { if (r.b.whole) ImGui::TextColored(kColOwed, "%s", text(r, c).c_str()); else ImGui::TextDisabled("%s", text(r, c).c_str()); }
        else if (c == H_COL) ImGui::TextColored(kColIn, "%s", text(r, c).c_str());
        else if (c == H_WHO) ImGui::TextColored(r.shares > 0 && r.paidUp == r.shares ? kColIn : kColOwed, "%s", text(r, c).c_str());
        else if (c == H_HOW) { if (ToCents(r.b.covered) > 0) ImGui::TextColored(kColOut, "%s", text(r, c).c_str()); else CellText(text(r, c).c_str()); }
        else if (c == H_LEFT) { if (ToCents(r.b.owed) > 0) ImGui::TextColored(kColOwed, "%s", text(r, c).c_str()); else ImGui::TextDisabled("—"); }
        else if (c == H_PAID && r.b.status != "resolved") ImGui::TextColored(kColWeOwe, "ενεργός");
        else CellText(text(r, c).c_str()); },
        [](const MonthRow& r) { OpenBillWindow(r.b); }, num);
}

static void DrawManagedBuilding(int bid) {
    const BuildingAgg* agg = nullptr;
    for (auto& x : BuildBuildings()) if (x.b.id == bid) agg = &x;
    if (!agg) { g_mgSel = -1; return; }
    // The way out: a yellow back arrow above the address. The window's own X stays
    // as a generic "close this window" (it does NOT close the app), but the arrow is
    // the intended navigation so nobody confuses the two.
    ImGui::PushStyleColor(ImGuiCol_Text,            ImVec4(0.98f, 0.78f, 0.25f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Button,          ImVec4(0.22f, 0.18f, 0.06f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,   ImVec4(0.38f, 0.30f, 0.10f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,    ImVec4(0.48f, 0.38f, 0.14f, 1.00f));
    if (ImGui::ArrowButton("##mgback", ImGuiDir_Left)) g_mgSel = -1;
    ImGui::PopStyleColor(4);
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.98f, 0.78f, 0.25f, 1.0f), "Πίσω");
    ImGui::SameLine(0, 18);
    const ImVec2 nameEnd = ImGui::GetCursorScreenPos();      // the «!» (also a client of ours) goes here
    {   // (the building's name is the window's title; its details are in its client card)
        const char* lbl = "Τέλος διαχείρισης…"; const float w = ImGui::CalcTextSize(lbl).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SameLine(ImGui::GetContentRegionMax().x - w);
        if (ImGui::Button(lbl)) { const std::string nm = agg->displayName;
            RequestConfirm("Τέλος διαχείρισης πολυκατοικίας", { {"Πολυκατοικία", nm, "εκτός διαχείρισης"} }, [bid]() { g_app.conn->setBuildingManaged(bid, false); }); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Βγαίνει από τη Διαχείριση. Το αποθεματικό και οι πληρωμές μένουν στα βιβλία.");
    }
    // is this building ALSO a client of ours for our own services? a «!» beside its name; hovering shows it, a click goes to its card
    int cid = BuildingClientId(bid);
    if (cid > 0) {
        static Cached<DataConn::MoneyTotals> tc;
        DataConn::PaymentFilter f; f.userId = cid; f.direction = "in"; f.joint = 2;      // our own services only: its monthly costs as a whole building are not ours
        const auto& t = tc.get(std::to_string(cid), [&] { return g_app.conn->paymentTotals(f); });
        if (t.count > 0) {
            const double owes = MoneySub(t.dueAll, t.paidAll);
            const ImVec2 afterHeader = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos(nameEnd);
            const float sz = ImGui::GetFrameHeight();
            const ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##isclient", ImVec2(sz, sz))) OpenUserProfile(cid);
            const bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImU32 col = owes > 0.005 ? IM_COL32(250, 200, 60, 255) : IM_COL32(120, 170, 255, 255);
            dl->AddTriangleFilled(ImVec2(p.x + sz * 0.5f, p.y + 2), ImVec2(p.x + sz - 2, p.y + sz - 2), ImVec2(p.x + 2, p.y + sz - 2), col);
            dl->AddLine(ImVec2(p.x + sz * 0.5f, p.y + sz * 0.36f), ImVec2(p.x + sz * 0.5f, p.y + sz * 0.64f), IM_COL32(25, 25, 30, 255), 2.2f);
            dl->AddCircleFilled(ImVec2(p.x + sz * 0.5f, p.y + sz * 0.76f), 1.6f, IM_COL32(25, 25, 30, 255));
            if (hov && !ImGui::IsPopupOpen("##isclientpop")) { ImGui::SetNextWindowPos(ImVec2(p.x, p.y + sz)); ImGui::OpenPopup("##isclientpop"); }
            if (ImGui::BeginPopup("##isclientpop", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextColored(ImVec4(0.75f, 0.85f, 1.0f, 1), "Η πολυκατοικία είναι και πελάτης μας για υπηρεσίες");
                ImGui::Text("%lld χρεώσεις, %s", t.count, Eur(t.dueAll).c_str());
                if (owes > 0.005) ImGui::TextColored(kColOwed, "Μας χρωστάει %s", Eur(owes).c_str()); else ImGui::TextColored(kColIn, "Όλες εξοφλημένες");
                ImGui::Spacing(); ImGui::TextColored(kColLink, "Κλικ εδώ: η καρτέλα της ως πελάτη ►");
                const bool inPop = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
                if (inPop && ImGui::IsMouseClicked(0)) { OpenUserProfile(cid); ImGui::CloseCurrentPopup(); }
                else if (!inPop && !hov) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::SetCursorScreenPos(afterHeader);
        }
    }
    ImGui::Spacing();
    // two tabs: the fund (every action together) and the apartments & residents (each one's own part)
    if (ImGui::BeginTabBar("mgbtabs")) {
        auto tab = [&](const char* name, int idx) { return ImGui::BeginTabItem(name, nullptr, (g_mgTab == idx || (idx == 2 && g_mgTab == 0)) ? ImGuiTabItemFlags_SetSelected : 0); };
        if (tab("Ενεργά έξοδα", 2)) { DrawActiveExpenses(bid); ImGui::EndTabItem(); }
        if (tab("Αποθεματικό", 5)) { DrawDepositTab(bid); ImGui::EndTabItem(); }       // its bar, its buttons and every move, together
        if (tab("Ιστορικό εξόδων", 7)) { DrawExpenseHistoryTab(bid); ImGui::EndTabItem(); }
        {   static Cached<int> wc; const int nW = wc.get(std::to_string(bid) + "|" + std::to_string((long long)g_app.conn->dataVersion()), [&] { return WholeMonthsCount(bid); });
            const std::string t = nW > 0 ? "Ως πολυκατοικία (" + std::to_string(nW) + " προς ανάλυση)###wholetab" : std::string("Ως πολυκατοικία###wholetab");
            (void)t; /* (the «Ως πολυκατοικία» tab is gone: a month's card analyses it, the history shows which need it) */ } 
        if (ImGui::BeginTabItem("Μήνα με μήνα")) { DrawMonthGrid(bid); ImGui::EndTabItem(); }
        if (tab("Διαμερίσματα & ένοικοι", 4)) { DrawAptResidentsTab(*agg); ImGui::EndTabItem(); }
        if (tab("Συνεργάτες πολυκατοικίας", 8)) { DrawBuildingPartnersTab(bid); ImGui::EndTabItem(); }
        if (tab("Συντομεύσεις εξόδων", 9)) { DrawExpenseShortcutsTab(bid); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
        g_mgTab = -1;
    }
    // an action clicked anywhere (a funding, an expense, our fee): its report in its own window
    static int actionWin = 0;
    if (g_expenseOpen != 0) { actionWin = g_expenseOpen; g_expenseOpen = 0; ImGui::SetNextWindowFocus(); }
    if (actionWin != 0) {
        bool open = true;
        ImGui::SetNextWindowSize(ImVec2(860, 560), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Ενέργεια αποθεματικού###fundaction", &open, ImGuiWindowFlags_NoCollapse)) DrawExpenseDetail(actionWin);
        ImGui::End();
        if (!open) actionWin = 0;
    }
}
// ---- Κέρδη: what managing earns us (management fees), every building together; they count in our totals.
// Totals and the list from the database, one page at a time, sorted there.
static void DrawManagementEarnings() {
    static std::string from, to;
    bool ch = DrawDateRange("mgearn", from, to);
    struct Tot { int n = 0; double charged = 0, collected = 0; };
    static Cached<Tot> tc;
    const Tot& T = tc.get(from + "|" + to, [&] { Tot t; t.n = g_app.conn->countFees(from, to, &t.charged, &t.collected); return t; });
    const double left = MoneySub(T.charged, T.collected);
    if (ImGui::BeginTable("earntiles", 3, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn(); StatTile("Αμοιβές που χρεώσαμε", Eur(T.charged), ImVec4(0.55f, 0.65f, 1.0f, 1), (std::to_string(T.n) + " χρεώσεις").c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 86));
        ImGui::TableNextColumn(); StatTile("Εισπράξαμε (καθαρό κέρδος)", Eur(T.collected), kColIn, "χωρίς κόστος", ImVec2(ImGui::GetContentRegionAvail().x, 86));
        ImGui::TableNextColumn(); StatTile("Μένουν να εισπραχθούν", Eur(left), left > 0.005 ? kColOwed : kColMuted, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 86));
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Μόνο οι αμοιβές διαχείρισης: έσοδο μας, ξεχωριστό από τα αποθεματικά των πολυκατοικιών. «+ Αμοιβή διαχείρισης» στο αποθεματικό κάθε πολυκατοικίας.");
    enum { EA_DATE, EA_BLD, EA_WHY, EA_CHG, EA_COL, EA_LEFT, EA_ACT, EA_COUNT };
    static const ListColDef cols[EA_COUNT] = {
        { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },         { "Πολυκατοικία", ImGuiTableColumnFlags_WidthFixed, 220.0f, true },
        { "Αιτία", ImGuiTableColumnFlags_WidthFixed, 220.0f, true },          { "Χρεώθηκε", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Εισπράχθηκε", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },    { "Μένει", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },
        { "", ImGuiTableColumnFlags_WidthFixed, 80.0f, false } };
    static ListModel<JointOp> mdl;
    mdl.Init(EA_COUNT, {{EA_DATE, false}}, 20);
    if (ch) mdl.g.pager.Reset();
    mdl.g.DrawClearFilters();
    const auto& pg = mdl.LoadT(from + "|" + to,
        [&](const SortSpec& s, int off, int lim) { return g_app.conn->pageFees(from, to, s, off, lim); },          // same column numbers as the SQL
        [&] { return T.n; },
        [](const JointOp& o, int c) -> std::string { switch (c) { case EA_DATE: return DateGr(o.op_date); case EA_BLD: return o.building_address; case EA_WHY: return o.label; case EA_CHG: return Eur(o.total); case EA_COL: return Eur(std::min(o.paid, o.total)); case EA_LEFT: return Eur(MoneySub(o.total, std::min(o.paid, o.total))); default: return ""; } }, EA_COUNT);
    if (pg.count == 0) { ImGui::TextDisabled("Καμία αμοιβή διαχείρισης σε αυτό το διάστημα."); return; }
    float h = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    mdl.g.Numbers({ {EA_CHG, LN_MONEY, true}, {EA_COL, LN_MONEY, false}, {EA_LEFT, LN_MONEY, false} });
    mdl.numOf = [](const JointOp& o, int c) -> double { const double pd = std::min(o.paid, o.total); return c == EA_CHG ? o.total : c == EA_COL ? pd : c == EA_LEFT ? o.total - pd : std::nan(""); };
    mdl.dbTotals = [=] { return ListDbSums({ {EA_CHG, T.charged}, {EA_COL, T.collected}, {EA_LEFT, T.charged - T.collected} }); };
    if (mdl.g.Begin("management_earnings", "earn", cols, EA_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
        auto P = [&](int c) { return mdl.g.Pos(c); };
        for (auto& o : pg.rows) {
            double got = std::min(o.paid, o.total), l = MoneySub(o.total, got);
            ImGui::PushID(o.id); mdl.g.Row();
            ImGui::TableSetColumnIndex(P(EA_DATE)); CellText(DateGr(o.op_date).c_str());
            ImGui::TableSetColumnIndex(P(EA_BLD)); if (LinkCell(o.building_address)) g_mgSel = o.building_id;
            ImGui::TableSetColumnIndex(P(EA_WHY)); CellText(o.label.c_str());
            ImGui::TableSetColumnIndex(P(EA_CHG)); CellText(Eur(o.total).c_str());
            ImGui::TableSetColumnIndex(P(EA_COL)); ImGui::TextColored(kColIn, "%s", Eur(got).c_str());
            ImGui::TableSetColumnIndex(P(EA_LEFT)); if (l > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(l).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(EA_ACT)); if (ImGui::SmallButton("Άνοιγμα")) { g_mgSel = o.building_id; g_expenseOpen = -o.id; }
            ImGui::PopID();
        }
        mdl.g.End();
    }
    DrawPager(mdl.g.pager, "earnpg");
}

static void DrawManagedList() {
    DrawBuildingDialogs();
    // a jump from elsewhere (search, a client's apartment, ...): open that building's window if we manage it
    int gotoApt = -1, gotoBld = -1;
    if (TakeApartmentGoto(gotoApt, gotoBld) && gotoBld > 0) g_mgSel = gotoBld;
    if (gotoApt > 0)
        for (auto& b : BuildBuildings()) for (auto& a : b.apts) if (a.apt.id == gotoApt) { g_mgSel = b.b.id; SelectBuildingApartment(a.apt.id); g_mgTab = 4; }
    static Cached<std::vector<int>> mc;
    const auto& managed = mc.get("", [] { return g_app.conn->getManagedBuildings(); });
    if (g_mgSel > 0 && std::find(managed.begin(), managed.end(), g_mgSel) == managed.end()) g_mgSel = -1;

    if (ImGui::Button("+ Πολυκατοικία σε διαχείριση")) ImGui::OpenPopup("##mgadd");
    static int mgPick = -1; static TextBuf mgFund; static std::string mgErr; static bool mgLimitReset = true;
    if (ImGui::BeginPopup("##mgadd")) {
      if (mgPick > 0) {          // step 2: the fund it starts with
        ImGui::Text("Ανάληψη διαχείρισης: %s", g_app.conn->getBuildingById(mgPick).address.c_str());
        ImGui::Spacing();
        ImGui::AlignTextToFramePadding(); CellText("Αρχικό αποθεματικό (€):"); ImGui::SameLine();
        ImGui::SetNextItemWidth(140); UiInputTextWithHint("##mgfund", "0,00", mgFund.data, sizeof(mgFund.data));
        ImGui::TextDisabled("Ό,τι υπάρχει ήδη στο ταμείο της πολυκατοικίας την ημέρα που την αναλαμβάνουμε (0 αν δεν υπάρχει).");
        static TextBuf mgLimit; if (mgLimitReset) { mgLimit.set(""); mgLimitReset = false; }     // empty for every building (step 2 is not a new window)
        ImGui::AlignTextToFramePadding(); CellText("Όριο αποθεματικού (€):"); ImGui::SameLine();
        ImGui::SetNextItemWidth(140); UiInputNumberWithHint("##mglimit", "0,00", mgLimit.data, sizeof(mgLimit.data));
        ImGui::TextDisabled("Κάτω από αυτό η πολυκατοικία σημειώνεται ως πρόβλημα (0 = χωρίς όριο). Αλλάζει όποτε θέλετε από το Αποθεματικό.");
        double v = 0, lim = 0; const bool okAmt = (mgFund.str().empty() || (ParseMoney(mgFund.str(), v) && ToCents(v) >= 0)) &&
                                                  (mgLimit.str().empty() || (ParseMoney(mgLimit.str(), lim) && ToCents(lim) >= 0));
        if (!okAmt) ImGui::TextColored(kColOut, "Μη έγκυρο ποσό.");
        if (!mgErr.empty()) ImGui::TextColored(kColOut, "%s", mgErr.c_str());
        ImGui::BeginDisabled(!okAmt);
        if (ImGui::Button("Ανάληψη διαχείρισης", ImVec2(200, 0))) {
            mgErr.clear();
            if (g_app.conn->setBuildingManaged(mgPick, true)) {
                if (ToCents(v) > 0 && g_app.conn->fundAdjust(mgPick, v, CurrentDateString(), "Αρχικό αποθεματικό", true) <= 0) mgErr = g_app.conn->takeLastError();
                if (mgErr.empty() && ToCents(lim) > 0 && !g_app.conn->setDepositMin(mgPick, lim)) mgErr = g_app.conn->takeLastError();
                if (mgErr.empty()) { g_mgSel = mgPick; mgPick = -1; ImGui::CloseCurrentPopup(); }
            } else mgErr = g_app.conn->takeLastError();
        }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(100, 0))) { mgPick = -1; mgErr.clear(); }
      } else {
        ImGui::TextDisabled("Ποια πολυκατοικία αναλαμβάνουμε;");
        static char aq[96] = ""; ImGui::SetNextItemWidth(300); UiInputTextWithHint("##mgaddq", "Αναζήτηση...", aq, sizeof(aq));
        int n = 0;
        ImGui::BeginChild("##mgaddlist", ImVec2(360, 260));
        for (auto& u : g_app.users) {
            if (u.kind != "building" || u.client_building_id <= 0) continue;
            if (std::find(managed.begin(), managed.end(), u.client_building_id) != managed.end()) continue;
            if (aq[0] && !SubstrCI(u.full_name + " " + u.afm, aq)) continue;
            ImGui::PushID(u.id);
            if (ImGui::Selectable(u.full_name.c_str(), false, ImGuiSelectableFlags_DontClosePopups)) { mgPick = u.client_building_id; mgFund.set(""); mgLimitReset = true; mgErr.clear(); }
            ImGui::PopID(); n++;
        }
        if (n == 0) ImGui::TextDisabled("Καμία άλλη πολυκατοικία-πελάτης.");
        ImGui::EndChild();
        ImGui::Separator();
        ImGui::TextDisabled("Νέα πολυκατοικία: «Πελάτες» → «+ Νέος Πελάτης» → Πολυκατοικία.");
      }
        ImGui::EndPopup();
    } else mgPick = -1;

    // one row per managed building: where its deposit and its residents stand today
    struct Row { DataConn::ManagedRow r; double minDep = 0, monthOwed = 0, fundOwed = 0, score = -1; bool active = false; std::string fundState; bool fundBad = false; };
    static Cached<std::vector<Row>> rc;
    const auto& rows = rc.get("", [] {
        std::map<int, DataConn::ManageScore> ms; for (auto& m : g_app.conn->manageScores("", "")) ms[m.building_id] = m;
        std::vector<Row> out;
        for (auto& r : g_app.conn->pageManagedBuildings("", {}, 0, 1000000)) {
            Row x; x.r = r; x.minDep = g_app.conn->getDepositMin(r.building_id);
            for (auto& b : g_app.conn->getMonthlyBills(r.building_id, "")) { if (b.status == "open") { x.active = true; x.monthOwed = FromCents(ToCents(x.monthOwed) + ToCents(b.owed)); } else x.fundOwed = FromCents(ToCents(x.fundOwed) + ToCents(b.owed)); }
            ScVerdict v = FundVerdict(ms[r.building_id]); x.fundState = v.why; x.fundBad = v.lv != SC_GOOD;
            out.push_back(x);
        }
        return out; });
    ImGui::TextDisabled("%d πολυκατοικίες σε διαχείριση", (int)managed.size());
    ImGui::TextWrapped("Αρχικό αποθεματικό: ό,τι είχε το ταμείο όταν την αναλάβαμε· τρέχον: ό,τι έχει σήμερα. Αμοιβή μας: η αμοιβή διαχείρισης του τελευταίου μήνα που καταχωρίστηκε. Αποθεματικό: η εγγύηση της πολυκατοικίας, και το όριο κάτω από το οποίο βγαίνει προειδοποίηση. Για αυτό το μήνα: ό,τι χρωστούν για το ενεργό κόστος, «-» όταν δεν υπάρχει. Προς αποθεματικό: ό,τι κάλυψε το αποθεματικό και οι ένοικοι δεν έχουν επιστρέψει.");
    if (rows.empty()) ImGui::TextDisabled("Καμία ακόμα. «+ Πολυκατοικία σε διαχείριση» για να προσθέσετε.");
    else {
        enum { MB_ADDR, MB_STATE, MB_INIT, MB_FUND, MB_FEE, MB_MIN, MB_FSTATE, MB_SCORE, MB_OWED, MB_MONTH, MB_TOFUND, MB_APTS, MB_AFM, MB_PHONE, MB_EMAIL, MB_SPECIAL, MB_CODE, MB_COUNT };
        static const ListColDef cols[MB_COUNT] = { LC("Διεύθυνση"), LC("Έξοδα"), LC("Αρχικό αποθεματικό"), LC("Τρέχον αποθεματικό"), LC("Αμοιβή μας"), LC("Όριο"), LC("Κατάσταση αποθεματικού"), LC("Βαθμός ενοίκων"), LC("Σύνολο οφειλών"), LC("Για αυτό το μήνα"), LC("Προς αποθεματικό"), LC("Διαμερ."), LC("ΑΦΜ"), LC("Τηλέφωνο"), LC("Email"), LC("Ειδ. κωδ."), LC("Κωδ.") };
        static ListView g;
        g.offCols = { MB_AFM, MB_PHONE, MB_SCORE, MB_APTS };      // ΑΦΜ and phone: out of this list (they are in the building's card), so the rest has room
        auto text = [](const Row& x, int c) -> std::string { const auto& r = x.r; switch (c) { case MB_ADDR: return r.address; case MB_STATE: return x.active ? "Ενεργή" : "Αναμένεται στο τέλος του μήνα"; case MB_INIT: return Eur(r.initialFund); case MB_FUND: return Eur(r.fund); case MB_FEE: return r.fee < 0 ? "-" : Eur(r.fee); case MB_MIN: return ToCents(x.minDep) > 0 ? Eur(x.minDep) : "-"; case MB_FSTATE: return x.fundState;
            case MB_SCORE: return x.score < 0 ? "-" : ListNum(x.score); case MB_OWED: return Eur(r.owed); case MB_MONTH: return x.active ? Eur(x.monthOwed) : "-"; case MB_TOFUND: return Eur(x.fundOwed); case MB_APTS: return std::to_string(r.apartments); case MB_AFM: return r.afm; case MB_PHONE: return r.phone; case MB_EMAIL: return r.email; case MB_SPECIAL: return r.special_code; default: return std::to_string(r.user_id); } };
        auto text_num_mglist = [&](const Row& x, int c) -> double { const auto& r = x.r; switch (c) { case MB_ADDR: return std::nan(""); case MB_STATE: return std::nan(""); case MB_INIT: return r.initialFund; case MB_FUND: return (double)(r.fund); case MB_FEE: return r.fee < 0 ? std::nan("") : r.fee; case MB_MIN: return std::nan(""); case MB_FSTATE: return std::nan("");
            case MB_SCORE: return std::nan(""); case MB_OWED: return (double)(r.owed); case MB_MONTH: return (x.active) ? ((double)(x.monthOwed)) : (std::nan("")); case MB_TOFUND: return (double)(x.fundOwed); case MB_APTS: return (double)(r.apartments); case MB_AFM: return std::nan(""); case MB_PHONE: return std::nan(""); case MB_EMAIL: return std::nan(""); case MB_SPECIAL: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
        // no row total: the initial fund, the fund now and our fee are different kinds of money (adding them means nothing);
        // the user can set a total of their own in the sheet
        g.Numbers({ {MB_INIT, LN_MONEY, false}, {MB_FUND, LN_MONEY, false}, {MB_FEE, LN_MONEY, false}, {MB_OWED, LN_MONEY, false}, {MB_MONTH, LN_MONEY, false}, {MB_TOFUND, LN_MONEY, false}, {MB_APTS, LN_INT, false} });
        DrawMiniListN("mglist", g, cols, MB_COUNT, rows, text, [&](const Row& x, int c) {
            if (c == MB_STATE) ImGui::TextColored(x.active ? kColWeOwe : kColMuted, "%s", text(x, c).c_str());
            else if (c == MB_FUND) ImGui::TextColored(x.r.fund >= 0 ? kColIn : kColOut, "%s", text(x, c).c_str());
            else if (c == MB_FSTATE) ImGui::TextColored(x.fundBad ? kColOut : kColIn, "%s", x.fundState.c_str());
            else if (c == MB_SCORE) ScScore(x.score);
            else if (c == MB_OWED || c == MB_TOFUND || c == MB_MONTH) { const std::string t = text(x, c); const bool some = t != "-" && t != Eur(0); if (some) ImGui::TextColored(kColOwed, "%s", ShowDate(t).c_str()); else ImGui::TextDisabled("%s", t == "-" ? "-" : "—"); }
            else CellText(text(x, c).c_str()); }, [](const Row& x) { g_mgSel = x.r.building_id; }, text_num_mglist);
    }

    // the building's window: fund, κοινόχρηστα, residents, expenses, apartments -- full screen beside the nav
    if (g_mgSel > 0) {
        bool open = true;
        ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y + NavBarH()), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, vp->WorkSize.y - NavBarH()), ImGuiCond_Appearing);
        std::string title = "Καρτέλα πολυκατοικίας: " + g_app.conn->getBuildingById(g_mgSel).address + "###mgwindow";
        if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse)) DrawManagedBuilding(g_mgSel);
        ImGui::End();
        if (!open) g_mgSel = -1;
    }
}

// ---- «Όλες οι πολυκατοικίες» (a tab of Διαχείριση, after «Συνήθεις συντομεύσεις»): every building side by side, through time.
// 1) the common expense reasons as columns, each building a row, for one time step (◀ ▶), with the total and what is not common;
// 2) each building's fund at the end of every step; 3) the same funds in 3D (drag to turn, it moves smoothly to new values).
static void DrawFund3D(const char* id, const char* what, float width, const std::vector<std::string>& names, const std::vector<std::string>& stepLabels, const std::vector<std::vector<double>>& vals, int curStep) {
    const int B = (int)names.size(), S = (int)stepLabels.size();
    if (B == 0 || S == 0) return;
    struct View { float yaw = -0.55f, pitch = 0.30f; std::vector<std::vector<float>> shown; float hi = -1; };
    static std::map<std::string, View> views; View& v = views[id];
    const float dt = ImGui::GetIO().DeltaTime;
    double hiT = 1; for (auto& r : vals) for (double x : r) hiT = std::max(hiT, std::fabs(x));
    if (v.hi < 0) v.hi = (float)hiT; else v.hi += ((float)hiT - v.hi) * std::min(1.0f, dt * 5);
    if ((int)v.shown.size() != B) v.shown.assign(B, {});
    bool moving = false;
    for (int b = 0; b < B; b++) {
        if ((int)v.shown[b].size() != S) v.shown[b].assign(S, 0.0f);
        for (int s = 0; s < S; s++) { const float t = (float)vals[b][s]; float& d = v.shown[b][s]; d += (t - d) * std::min(1.0f, dt * 6); if (std::fabs(t - d) > 0.005f * v.hi) moving = true; }
    }
    (void)moving;      // the app draws every frame, so the values glide on their own
    ImGui::TextDisabled("σύρετε για να γυρίσει · κάθε λωρίδα μία πολυκατοικία, ύψος = %s", what);
    const ImVec2 sz(width, 400);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, sz);
    if (ImGui::IsItemActive()) { const ImVec2 d = ImGui::GetIO().MouseDelta; v.yaw += d.x * 0.008f; v.pitch = std::clamp(v.pitch + d.y * 0.006f, -0.1f, 1.3f); }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + sz.x, p0.y + sz.y), IM_COL32(22, 26, 34, 255), 6);
    const float cy = std::cos(v.yaw), sy = std::sin(v.yaw), cp = std::cos(v.pitch), spt = std::sin(v.pitch);
    const ImVec2 c(p0.x + sz.x * 0.46f, p0.y + sz.y * 0.66f); const float sc = std::min(sz.x * 0.30f, sz.y * 0.40f);
    auto P = [&](float x, float y, float z, float* depth = nullptr) {       // x: time, y: fund, z: building
        const float x1 = x * cy - z * sy, z1 = x * sy + z * cy;
        const float y1 = y * cp - z1 * spt, z2 = y * spt + z1 * cp;
        if (depth) *depth = z2;
        const float f = 1.0f / (1.0f + z2 * 0.18f);
        return ImVec2(c.x + x1 * sc * f, c.y - y1 * sc * f); };
    auto X = [&](int s) { return S == 1 ? 0.0f : -1.0f + 2.0f * s / (S - 1); };
    if (S == 1) { dl->AddLine(P(-1, 0, -1), P(1, 0, -1), IM_COL32(60, 70, 90, 255)); dl->AddLine(P(-1, 0, 1), P(1, 0, 1), IM_COL32(60, 70, 90, 255)); }
    auto Z = [&](int b) { return B == 1 ? 0.0f : -0.9f + 1.8f * b / (B - 1); };
    auto Y = [&](float val) { return 0.9f * val / std::max(1.0f, v.hi); };
    // the floor grid and the time labels
    for (int s = 0; s < S; s++) { dl->AddLine(P(X(s), 0, -1), P(X(s), 0, 1), IM_COL32(60, 70, 90, 255)); if (s == S - 1 || s % std::max(1, (S + 4) / 5) == 0) dl->AddText(P(X(s), 0, 1.12f), IM_COL32(150, 160, 180, 255), stepLabels[s].c_str()); }
    dl->AddLine(P(-1, 0, -1), P(-1, 0.9f, -1), IM_COL32(80, 90, 110, 255));
    dl->AddText(P(-1, 0.95f, -1), IM_COL32(150, 160, 180, 255), Eur(v.hi).c_str());
    // the ribbons, back to front
    std::vector<std::pair<float, int>> order; for (int b = 0; b < B; b++) { float d; P(0, 0, Z(b), &d); order.push_back({ -d, b }); }
    std::sort(order.begin(), order.end());
    const int lastS = S - 1;
    int hovB = -1, hovS = -1; float hovD = 1e9f; const ImVec2 mp = ImGui::GetIO().MousePos;
    for (auto& [dd, b] : order) {
        (void)dd;
        const ImU32 col = ImColor::HSV((float)b / std::max(1, B) * 0.85f, 0.55f, 0.95f, 1.0f), fill = ImColor::HSV((float)b / std::max(1, B) * 0.85f, 0.55f, 0.75f, 0.45f);
        for (int s = 0; s + 1 <= lastS; s++) {
            const float a = v.shown[b][s], e = v.shown[b][s + 1];
            const ImVec2 q[4] = { P(X(s), 0, Z(b)), P(X(s), Y(a), Z(b)), P(X(s + 1), Y(e), Z(b)), P(X(s + 1), 0, Z(b)) };
            dl->AddConvexPolyFilled(q, 4, fill);
            dl->AddLine(q[1], q[2], col, 2.5f);
        }
        for (int s = 0; s <= lastS; s++) {       // a bar from the floor at every step: with one step (one issue) it is all there is
            const float hw = S == 1 ? 0.35f : std::min(0.12f, 0.8f / S);
            const float yv = Y(v.shown[b][s]);
            const ImVec2 bq[4] = { P(X(s) - hw, 0, Z(b)), P(X(s) - hw, yv, Z(b)), P(X(s) + hw, yv, Z(b)), P(X(s) + hw, 0, Z(b)) };
            if (S <= 3) { dl->AddConvexPolyFilled(bq, 4, fill); dl->AddLine(bq[1], bq[2], col, 2.5f); }
            else dl->AddLine(P(X(s), 0, Z(b)), P(X(s), yv, Z(b)), fill, 2.0f);
            const ImVec2 pt = P(X(s), Y(v.shown[b][s]), Z(b));
            dl->AddCircleFilled(pt, s == curStep ? 5.0f : 3.0f, s == curStep ? IM_COL32(255, 220, 90, 255) : col);
            const float d = (pt.x - mp.x) * (pt.x - mp.x) + (pt.y - mp.y) * (pt.y - mp.y); if (d < hovD && d < 120) { hovD = d; hovB = b; hovS = s; }
        }
        dl->AddText(P(1.08f, Y(v.shown[b][lastS]), Z(b)), col, names[b].c_str());
    }
    if (hovB >= 0 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s: %s %s", names[hovB].c_str(), stepLabels[hovS].c_str(), what, Eur(vals[hovB][hovS]).c_str());
}

static void DrawAllBuildingsOverview() {
    struct Raw {
        std::vector<int> bids; std::map<int, std::string> name;
        std::vector<DataConn::CommonShortcut> commons;
        std::map<int, std::vector<DataConn::CommonUse>> uses;           // by common id
        std::map<int, std::vector<DataConn::MonthlyBill>> bills;           // by building: its months
    };
    static Cached<Raw> rc;
    const Raw& raw = rc.get("", [] {
        Raw x;
        x.bids = g_app.conn->getManagedBuildings();
        for (int b : x.bids) { x.name[b] = g_app.conn->getBuildingById(b).address; x.bills[b] = g_app.conn->getMonthlyBills(b, ""); }
        x.commons = g_app.conn->getCommonShortcuts();
        for (auto& c : x.commons) x.uses[c.id] = g_app.conn->getCommonShortcutUses(c.id);
        return x; });
    if (raw.bids.empty()) { ImGui::TextDisabled("Καμία πολυκατοικία σε διαχείριση ακόμα."); return; }

    // the controls, as in «Μήνα με μήνα»: the expenses table and the fund each have their own
    struct St { int step = 0, range = 0, cur = -1; std::string from, to; };
    struct Steps { std::vector<std::string> keys, labels, lastYm; std::string from, to; std::function<std::string(const std::string&)> keyOf; };
    const std::string nowYm = CurrentDateString().substr(0, 7);
    auto controls = [&](const char* id, St& st) -> Steps {
        ImGui::PushID(id);
        if (st.to.empty()) { st.to = nowYm; st.from = AddMonthsYm(nowYm, -11); }
        static const char* kSteps[5] = { "Ανά έκδοση εξόδων", "Ανά μήνα", "Ανά τρίμηνο", "Ανά εξάμηνο", "Ανά έτος" };      // smallest first
        static const char* kRanges[2] = { "Τελευταίοι 12 μήνες", "Ελεύθερη επιλογή μηνών" };
        bool ch = false;
        ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Βήμα:"); ImGui::SameLine(); ImGui::SetNextItemWidth(200);
        if (ImGui::BeginCombo("##abstep", kSteps[st.step])) { for (int k = 0; k < 5; k++) if (ImGui::Selectable(kSteps[k], k == st.step)) { st.step = k; ch = true; } ImGui::EndCombo(); }
        ImGui::SameLine(0, 18); ImGui::TextDisabled("Διάστημα:"); ImGui::SameLine(); ImGui::SetNextItemWidth(200);
        if (ImGui::BeginCombo("##abrange", kRanges[st.range])) { for (int k = 0; k < 2; k++) if (ImGui::Selectable(kRanges[k], k == st.range)) { st.range = k; ch = true; } ImGui::EndCombo(); }
        Steps r; r.from = st.from; r.to = st.to;
        if (st.range == 0) { r.to = nowYm; r.from = AddMonthsYm(nowYm, -11); }
        else {
            ImGui::SameLine(0, 12); ImGui::TextDisabled("Από"); ImGui::SameLine(); if (MonthYearPicker("abfrom", st.from)) ch = true;
            ImGui::SameLine(0, 12); ImGui::TextDisabled("έως"); ImGui::SameLine(); if (MonthYearPicker("abto", st.to)) ch = true;
            if (st.from > st.to) std::swap(st.from, st.to);
            r.from = st.from; r.to = st.to;
        }
        const int step = st.step;      // 0 per issue (only the months some building issued expenses), 1 month, 2 quarter, 3 half, 4 year
        r.keyOf = [step](const std::string& ym) -> std::string {
            const int y = std::atoi(ym.substr(0, 4).c_str()), m = std::atoi(ym.substr(5, 2).c_str()); char b[32];
            switch (step) { case 2: std::snprintf(b, sizeof b, "%04d-Q%d", y, (m - 1) / 3 + 1); return b; case 3: std::snprintf(b, sizeof b, "%04d-H%d", y, (m - 1) / 6 + 1); return b;
                            case 4: return ym.substr(0, 4); default: return ym; } };
        auto labelOf = [step](const std::string& k) -> std::string {
            switch (step) { case 2: return k.substr(6) + "ο τρίμ. " + k.substr(0, 4); case 3: return k.substr(6) + "ο εξάμ. " + k.substr(0, 4); case 4: return k; default: return ShowDate(k); } };
        std::set<std::string> issued; for (auto& [b, v] : raw.bills) for (auto& m : v) issued.insert(m.ym);
        for (std::string m = r.from; m <= r.to; m = AddMonthsYm(m, 1)) {
            if (step == 0 && !issued.count(m)) continue;
            const std::string k = r.keyOf(m); if (r.keys.empty() || r.keys.back() != k) { r.keys.push_back(k); r.labels.push_back(labelOf(k)); r.lastYm.push_back(m); } else r.lastYm.back() = m; }
        if (!r.keys.empty() && (ch || st.cur < 0 || st.cur >= (int)r.keys.size())) st.cur = (int)r.keys.size() - 1;
        ImGui::PopID();
        return r; };
    static St st, fst;
    const Steps sp = controls("exp", st);
    if (sp.keys.empty()) return;
    const std::string from = sp.from, to = sp.to; const auto& keys = sp.keys; const auto& labels = sp.labels; const auto keyOf = sp.keyOf;
    const int nB = (int)raw.bids.size(), nC = (int)raw.commons.size();
    std::map<int, int> bix; for (int i = 0; i < nB; i++) bix[raw.bids[i]] = i;

    // ---- 1) the common reasons, one step at a time
    ImGui::Spacing(); SectionTitle("Κοινές αιτίες ανά πολυκατοικία");
    if (ImGui::ArrowButton("##abprev", ImGuiDir_Left) && st.cur > 0) st.cur--;
    ImGui::SameLine(); ImGui::SetWindowFontScale(1.15f); ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.35f, 1), "%s", labels[st.cur].c_str()); ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(); if (ImGui::ArrowButton("##abnext", ImGuiDir_Right) && st.cur + 1 < (int)keys.size()) st.cur++;
    ImGui::SameLine(); ImGui::TextDisabled("«Εκτός κοινών» = σύνολο εξόδων − κοινές αιτίες · «Πληρώθηκαν» = από τα διαμερίσματα · «Από αποθεματικό» = όσα πλήρωσε το ταμείο.");
    {
        const std::string K = keys[st.cur];
        std::vector<std::vector<long long>> cell(nB, std::vector<long long>(nC, 0)); std::vector<long long> tot(nB, 0);
        for (int ci = 0; ci < nC; ci++) {
            auto it = raw.uses.find(raw.commons[ci].id); if (it == raw.uses.end()) continue;
            for (auto& u : it->second) if (u.ym >= from && u.ym <= to && keyOf(u.ym) == K && bix.count(u.building_id)) cell[bix[u.building_id]][ci] += ToCents(u.amount);
        }
        // per building in the step: expenses, what the apartments paid, what the fund paid, what is still owed, the month's state
        std::vector<long long> got(nB, 0), fromFund(nB, 0), owed(nB, 0); std::vector<int> open(nB, 0), done(nB, 0);
        for (int i = 0; i < nB; i++) { auto it = raw.bills.find(raw.bids[i]); if (it != raw.bills.end()) for (auto& m : it->second) if (m.ym >= from && m.ym <= to && keyOf(m.ym) == K) {
            tot[i] += ToCents(m.total); fromFund[i] += ToCents(m.from_fund); owed[i] += ToCents(m.owed);
            got[i] += ToCents(m.collected);        // what the residents paid (refunds taken off)
            if (m.status == "open") open[i]++; else done[i]++; } }
        // columns: the building, each common reason, then the six of the step
        struct ReasonsView { ListView g; std::vector<std::string> names; std::vector<ListColDef> defs; };
        static std::map<std::string, ReasonsView> rvs; std::string rkey; for (auto& c : raw.commons) rkey += c.label + "|";
        ReasonsView& rv = rvs[rkey]; const int n = 1 + nC + 6;
        if (rv.defs.empty()) {
            rv.names.push_back("Πολυκατοικία"); for (auto& c : raw.commons) rv.names.push_back(c.label);
            for (const char* t : { "Σύνολο εξόδων", "Εκτός κοινών", "Πληρώθηκαν (διαμερίσματα)", "Από αποθεματικό", "Οφείλονται", "Κατάσταση" }) rv.names.push_back(t);
            for (auto& t : rv.names) rv.defs.push_back({ t.c_str(), ImGuiTableColumnFlags_WidthFixed, 0.0f, true });
            std::vector<ListNumCol> nums; for (int c = 1; c < n - 1; c++) nums.push_back({ c, LN_MONEY, 0 }); rv.g.Numbers(nums);
            static bool once = false; if (!once) { once = true; ListView::Sums& su = ListView::SumsOf("all_reasons"); su.mode = 2; su.allPages = true; }      // the «Σύνολο» row, until «⋯» says otherwise
        }
        std::vector<int> rowsB; for (int i = 0; i < nB; i++) rowsB.push_back(i);
        auto cents = [&](int i, int c) -> long long {
            if (c >= 1 && c <= nC) return cell[i][c - 1];
            long long common = 0; switch (c - nC) { case 1: return tot[i]; case 2: for (long long x : cell[i]) common += x; return tot[i] - common; case 3: return got[i]; case 4: return fromFund[i]; case 5: return owed[i]; default: return 0; } };
        auto stateOf = [&](int i) -> std::string { return open[i] ? (done[i] ? "Ενεργός (+ εξοφλημένοι)" : "Ενεργός μήνας: τρέχοντα") : done[i] ? "Εξοφλήθηκε" : "—"; };
        auto text = [&](const int& i, int c) -> std::string { return c == 0 ? raw.name.at(raw.bids[i]) : c == n - 1 ? stateOf(i) : cents(i, c) ? Eur(FromCents(cents(i, c))) : std::string("—"); };
        DrawMiniListN("all_reasons", rv.g, rv.defs.data(), n, rowsB, text, [&](const int& i, int c) {
            const std::string t = text(i, c); const int k = c - nC;
            if (c == 0) { if (LinkCell(t)) OpenManagedBuilding(raw.bids[i]); }
            else if (t == "—") ImGui::TextDisabled("—");
            else if (c == n - 1) ImGui::TextColored(open[i] ? kColWeOwe : kColMuted, "%s", ShowDate(t).c_str());
            else if (k == 2) ImGui::TextColored(kColWeOwe, "%s", ShowDate(t).c_str()); else if (k == 3) ImGui::TextColored(kColIn, "%s", ShowDate(t).c_str());
            else if (k == 4) ImGui::TextColored(kColOut, "%s", ShowDate(t).c_str()); else if (k == 5) ImGui::TextColored(kColOwed, "%s", ShowDate(t).c_str());
            else CellText(t.c_str()); }, [&](const int& i) { OpenManagedBuilding(raw.bids[i]); },
            [&](const int& i, int c) -> double { return c == 0 || c == n - 1 ? std::nan("") : FromCents(cents(i, c)); });
        if (nC == 0) ImGui::TextDisabled("Καμία κοινή αιτία ακόμα: φτιάξτε στο «Συνήθεις συντομεύσεις».");
    }

    // ---- 2) the funds: their own step / range; buildings as rows, steps as columns
    ImGui::Spacing(); SectionTitle("Αποθεματικό κάθε πολυκατοικίας στο τέλος κάθε βήματος");
    const Steps fs = controls("fund", fst);
    if (fs.keys.empty()) return;
    // the picture always has at least 6 steps, so every «Βήμα» looks the same: when the choice gives fewer, the ones before it come first
    int pad = 0; std::vector<std::string> gLabels = fs.labels, gLast = fs.lastYm;
    {   std::string m = fs.from; const std::string k0 = fs.keys.front();
        if (fst.step == 0) m = fs.keys.front(); else while (fs.keyOf(AddMonthsYm(m, -1)) == k0) m = AddMonthsYm(m, -1);
        while ((int)gLast.size() < 6) {
            const std::string last = AddMonthsYm(m, -1), k = fs.keyOf(last); m = last; while (fs.keyOf(AddMonthsYm(m, -1)) == k) m = AddMonthsYm(m, -1);
            gLast.insert(gLast.begin(), last); pad++;
            gLabels.insert(gLabels.begin(), fst.step == 2 ? k.substr(6) + "ο τρίμ. " + k.substr(0, 4) : fst.step == 3 ? k.substr(6) + "ο εξάμ. " + k.substr(0, 4) : fst.step == 4 ? k : ShowDate(k));
        } }
    struct FundOwed { std::vector<std::vector<double>> fund, owed; };
    static std::map<std::string, Cached<FundOwed>> fc;
    const std::string fkey = std::to_string(fst.step) + "|" + fs.from + "|" + fs.to;
    const FundOwed& fo = fc[fkey].get(fkey, [&] {
        FundOwed r; r.fund.assign(nB, std::vector<double>(gLast.size(), 0)); r.owed = r.fund;
        for (int i = 0; i < nB; i++) for (size_t s2 = 0; s2 < gLast.size(); s2++) { const auto mf = g_app.conn->monthFund(raw.bids[i], gLast[s2]); r.fund[i][s2] = mf.fundEnd; r.owed[i][s2] = mf.owedEnd; }
        // the step that reaches today: what is owed to the funds right now (the active month's is owed to the month, not to them)
        if (!fs.lastYm.empty() && fs.lastYm.back() >= nowYm)
            for (int i = 0; i < nB; i++) {
                long long now = 0; auto it = raw.bills.find(raw.bids[i]);
                if (it != raw.bills.end()) for (auto& m : it->second) if (m.status != "open") now += ToCents(m.owed);
                r.owed[i].back() = std::max(r.owed[i].back(), FromCents(now));
            }
        return r; });
    if (ImGui::ArrowButton("##fprev", ImGuiDir_Left) && fst.cur > 0) fst.cur--;
    ImGui::SameLine(); ImGui::SetWindowFontScale(1.15f); ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.35f, 1), "%s", fs.labels[fst.cur].c_str()); ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(); if (ImGui::ArrowButton("##fnext", ImGuiDir_Right) && fst.cur + 1 < (int)fs.keys.size()) fst.cur++;
    ImGui::SameLine(); ImGui::TextDisabled("κάθε κελί: αποθεματικό · γκρι: όσα του χρωστάνε τα διαμερίσματα");
    {   // as many steps as fit the width; the rest on the next page of columns
        const int per = std::max(1, (int)((ImGui::GetContentRegionAvail().x - 230.0f) / 200.0f)), nS = (int)fs.keys.size(), pages = (nS + per - 1) / per;
        static int colPage = 0, lastCur = -1; static std::string lastKey;
        if (lastCur != fst.cur || lastKey != fkey) { lastCur = fst.cur; lastKey = fkey; colPage = fst.cur / per; }
        colPage = std::clamp(colPage, 0, pages - 1); const int s0 = colPage * per, s1 = std::min(nS, s0 + per), n = 1 + s1 - s0;
        if (pages > 1) {
            ImGui::BeginDisabled(colPage <= 0); if (ImGui::ArrowButton("##fcolprev", ImGuiDir_Left)) colPage--; ImGui::EndDisabled();
            ImGui::SameLine(); ImGui::Text("Στήλες %d–%d από %d", s0 + 1, s1, nS);
            ImGui::SameLine(); ImGui::BeginDisabled(colPage >= pages - 1); if (ImGui::ArrowButton("##fcolnext", ImGuiDir_Right)) colPage++; ImGui::EndDisabled();
        }
        static std::string viewKey; static ListView g; static std::vector<std::string> names; static std::vector<ListColDef> defs;
        const std::string vk = fkey + "|" + std::to_string(s0) + "|" + std::to_string(s1);
        if (viewKey != vk) {
            viewKey = vk; g = ListView{}; g.rememberOrder = false; names.assign(1, "Πολυκατοικία"); names.insert(names.end(), fs.labels.begin() + s0, fs.labels.begin() + s1);
            defs.clear(); for (auto& t : names) defs.push_back({ t.c_str(), ImGuiTableColumnFlags_WidthFixed, 0.0f, true });
            std::vector<ListNumCol> nums; for (int c = 1; c < n; c++) nums.push_back({ c, LN_MONEY, 0 }); g.Numbers(nums);
        }
        std::vector<int> rowsB; for (int i = 0; i < nB; i++) rowsB.push_back(i);
        auto text = [&](const int& i, int c) -> std::string { return c == 0 ? raw.name.at(raw.bids[i]) : Eur(fo.fund[i][s0 + c - 1 + pad]); };
        DrawMiniListN("all_funds", g, defs.data(), n, rowsB, text, [&](const int& i, int c) {
            if (c == 0) { if (LinkCell(text(i, 0))) OpenManagedBuilding(raw.bids[i]); return; }
            const int s2 = s0 + c - 1, g2 = s2 + pad; const double v = fo.fund[i][g2], prev = s2 ? fo.fund[i][g2 - 1] : v, ow = fo.owed[i][g2];
            if (s2 == fst.cur) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(70, 60, 25, 255));
            ImGui::TextColored(v < 0 ? kColOut : v + 0.005 < prev ? kColOwed : v > prev + 0.005 ? kColIn : ImVec4(0.85f, 0.85f, 0.85f, 1), "%s", Eur(v).c_str());
            if (ImGui::IsItemHovered() && s2) ImGui::SetTooltip("Αλλαγή από το προηγούμενο βήμα: %s%s", v >= prev ? "+" : "", Eur(MoneySub(v, prev)).c_str());
            if (ow > 0.005) { ImGui::SameLine(); ImGui::TextDisabled("οφ. %s", Eur(ow).c_str()); } },
            [&](const int& i) { OpenManagedBuilding(raw.bids[i]); }, [&](const int& i, int c) -> double { return c == 0 ? std::nan("") : fo.fund[i][s0 + c - 1 + pad]; });
    }
    // ---- 3) the same in 3D: the fund, and next to it what the apartments owe it
    ImGui::Spacing(); SectionTitle("Στον χρόνο (3D): αποθεματικό και οφειλές");
    std::vector<std::string> names; for (int b : raw.bids) names.push_back(raw.name.at(b));
    const float half = std::max(260.0f, (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f);
    ImGui::BeginGroup(); CellText("Αποθεματικό"); DrawFund3D("fund3d", "αποθεματικό", half, names, gLabels, fo.fund, fst.cur + pad); ImGui::EndGroup();
    ImGui::SameLine();
    ImGui::BeginGroup(); CellText("Οφειλές διαμερισμάτων προς το αποθεματικό"); DrawFund3D("owed3d", "οφειλές", half, names, gLabels, fo.owed, fst.cur + pad); ImGui::EndGroup();
}

void DrawManagementScreen() {
    ImGui::SetWindowFontScale(1.2f); CellText("Διαχείριση"); ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(); ImGui::TextDisabled("  οι πολυκατοικίες που διαχειριζόμαστε · κλικ σε γραμμή: αποθεματικό, διαμερίσματα & ένοικοι, έξοδα");
    static int lastSel = -1; bool jump = g_mgSel > 0 && g_mgSel != lastSel; lastSel = g_mgSel;
    if (ImGui::BeginTabBar("mgmain")) {
        if (ImGui::BeginTabItem("Πολυκατοικίες", nullptr, jump ? ImGuiTabItemFlags_SetSelected : 0)) { DrawManagedList(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Συνήθεις συντομεύσεις")) { DrawCommonShortcutsPage(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Ιστορικό / Πρόοδος")) { ImGui::BeginChild("allbld"); DrawAllBuildingsOverview(); ImGui::EndChild(); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
}