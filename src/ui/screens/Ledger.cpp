// Χρεώσεις / Πληρωμές / Αποδείξεις: the ledger tabs, the payments list, receipts, the payment card.
#include "Ui.h"
static std::vector<int> g_viewPaymentIds;
void OpenPaymentView(int id) {
    if (id < 0) return;
    if (std::find(g_viewPaymentIds.begin(), g_viewPaymentIds.end(), id) == g_viewPaymentIds.end())
        g_viewPaymentIds.push_back(id);
}

// ---------------------------------------------------------------------------
// PAYMENTS SCREEN (heaviest filter set, per spec)
// ---------------------------------------------------------------------------
static std::string g_payStartDate, g_payEndDate;
static int g_payUserFilter = -1;
static int g_payServiceFilter = -1;
static int g_payStatusFilter = 0; // 0=all,1=future,2=resolved
static const char* kStatusNames[] = { "Όλα", "Αναμένονται", "Λήξιμα" };
static int g_payDirectionFilter = 0; // 0=all,1=in,2=out
static const char* kDirectionFilterNames[] = { "Όλες", "Εισπράξεις", "Πληρωμές" };

static const ListColDef kPaymentListCols[13] = {
    { "ΚΩΔ",        ImGuiTableColumnFlags_WidthFixed, 100.0f, true  },
    { "ΗΜ/ΝΙΑ",     ImGuiTableColumnFlags_WidthFixed, 140.0f, true  },
    { "ΠΕΛΑΤΗΣ",    ImGuiTableColumnFlags_WidthFixed, 200.0f, true  },
    { "ΥΠΗΡΕΣΙΑ",   ImGuiTableColumnFlags_WidthFixed, 260.0f, true  },
    { "ΤΥΠΟΣ",      ImGuiTableColumnFlags_WidthFixed, 120.0f, true  },
    { "ΚΑΤΑΣΤΑΣΗ",  ImGuiTableColumnFlags_WidthFixed, 150.0f, true  },
    { "ΠΟΣΟ",       ImGuiTableColumnFlags_WidthFixed, 120.0f, true  },
    { "ΠΛΗΡΩΜΕΝΟ",  ImGuiTableColumnFlags_WidthFixed, 150.0f, true  },
    { "ΣΗΜΕΙΩΣΕΙΣ", ImGuiTableColumnFlags_WidthFixed, 190.0f, true  },
    { "ΑΠΟΔΕΙΞΗ",   ImGuiTableColumnFlags_WidthFixed, 130.0f, true  },
    { "ΕΝΕΡΓΕΙΕΣ",  ImGuiTableColumnFlags_WidthFixed, 310.0f, false },
    { "ΕΚΤΕΛΕΣΤΗΣ ΥΠΗΡΕΣΙΑΣ", ImGuiTableColumnFlags_WidthFixed, 200.0f, false },
    { "ΗΜ/ΝΙΑ ΕΙΣΑΓΩΓΗΣ", ImGuiTableColumnFlags_WidthFixed, 160.0f, true },
};
// the payments list's defaults (kept in ui_prefs.ini): the order of its columns and its sort (newest first). Each tab of
// Πληρωμές has a list of its own (its page, its column filters), starting from these and handing its sort back.
static ListView PaymentsListInit() { ListView v; v.order = { 0, 1, 12, 2, 3, 4, 5, 6, 7, 8, 9, 11, 10 }; v.sort.keys = { { 1, false } }; return v; }
static ListView g_paymentsList = PaymentsListInit();
ListView& PaymentsList() { return g_paymentsList; }
static const char* const kPaymentSortNames[] = { "ΚΩΔ", "ΗΜ/ΝΙΑ", "ΠΕΛΑΤΗΣ", "ΥΠΗΡΕΣΙΑ", "ΤΥΠΟΣ", "ΚΑΤΑΣΤΑΣΗ", "ΠΟΣΟ", "ΠΛΗΡΩΜΕΝΟ", "ΣΗΜΕΙΩΣΕΙΣ" };
static const int kPaymentSortCols[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };


static void DrawPaymentsTable(const std::vector<const Payment*>& rows, ListView& pl) {
    pl.Numbers({ {6, LN_MONEY, true}, {7, LN_MONEY, false} });
    if (!pl.Begin("payments", "paymentstable", kPaymentListCols, 13,
            ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
            ImGuiTableFlags_Resizable | ImGuiTableFlags_Hideable)) return;
    auto P = [&](int logical) { return pl.Pos(logical); };
    // who carried out the service we paid for (partner name, or #-1): looked up for this page's paid-out lines only
    std::string outIds; for (const Payment* pp : rows) if (pp->direction == "out") outIds += (outIds.empty() ? "" : ",") + std::to_string(pp->id);
    static Cached<std::map<int, std::string>> execCache;
    const auto& execOf = execCache.get(outIds, [&] {
        std::map<int, std::string> m;
        if (outIds.empty()) return m;
        std::vector<std::string> cols; std::vector<std::vector<std::string>> rs; std::string err;
        g_app.conn->executeRawQuery("SELECT pc.charge_id, p.name FROM partner_costs pc JOIN partners p ON p.id = pc.partner_id WHERE pc.charge_id IN (" + outIds + ")", cols, rs, err);
        for (auto& r : rs) if (r.size() >= 2) m[std::atoi(r[0].c_str())] = r[1];
        return m; });
    for (const Payment* pp : rows) {
        const Payment& p = *pp;
        ImGui::PushID(p.id);
        pl.Row();
        ImGuiID rowId = 0;
        { char idb[16]; std::snprintf(idb, sizeof(idb), "%d", p.id); ImGui::TableSetColumnIndex(P(0)); rowId = RowSelectable(idb); }
        ImGui::TableSetColumnIndex(P(1)); CellText(DateGr(p.year, p.month, p.day).c_str());
        ImGui::TableSetColumnIndex(P(12)); ImGui::TextDisabled("%s", ShowDate(p.created_at).c_str());
        ImGui::TableSetColumnIndex(P(2));
        if (p.direction == "out") ImGui::TextDisabled("—");        // what we pay has no client
        else CellText((g_app.userName(p.user_id)).c_str());
        ImGui::TableSetColumnIndex(P(11));
        if (p.direction == "out") { auto it = execOf.find(p.id); CellText(it != execOf.end() ? it->second.c_str() : "#-1"); }
        else ImGui::TextDisabled("—");
        ImGui::TableSetColumnIndex(P(3)); CellText((ChargeLabel(p)).c_str());
        ImGui::TableSetColumnIndex(P(4)); ImGui::TextColored(DirectionColor(p.direction), "%s", DirectionBadge(p.direction));
        ImGui::TableSetColumnIndex(P(5)); StatusCell(p);
        ImGui::TableSetColumnIndex(P(6)); CellText(Eur(p.amount_due).c_str());
        ImGui::TableSetColumnIndex(P(7)); CellText(Eur(p.amount_paid).c_str());
        ImGui::TableSetColumnIndex(P(8)); CellText((p.notes).c_str());
        ImGui::TableSetColumnIndex(P(9));
        if (p.receipt_id > 0) {
            static std::map<int, std::pair<std::string, bool>> rno;          // receipt id -> ("Α-000012", void?)
            static long long rnoVer = -1;
            if (rnoVer != g_app.conn->dataVersion()) { rno.clear(); rnoVer = g_app.conn->dataVersion(); }
            auto it = rno.find(p.receipt_id);
            if (it == rno.end()) {
                Receipt r = g_app.conn->getReceiptById(p.receipt_id);
                char b[32]; std::snprintf(b, sizeof(b), "%s-%06d", SeriesLabel(r.series).c_str(), r.number);
                it = rno.emplace(p.receipt_id, std::make_pair(std::string(b), r.status == "void")).first;
            }
            ImGui::PushStyleColor(ImGuiCol_Text, it->second.second ? ImVec4(0.60f,0.60f,0.62f,1) : kColLink);
            if (ImGui::SmallButton((it->second.first + (it->second.second ? " (ακυρ.)" : "")).c_str())) OpenReceiptView(p.receipt_id);
            ImGui::PopStyleColor();
        } else if (p.status == "future") ImGui::TextDisabled("—");
        else if (p.direction == "in" && p.amount_paid > 0.005) ImGui::TextColored(kColOwed, "χωρίς απόδειξη");
        else ImGui::TextDisabled("—");
        ImGui::TableSetColumnIndex(P(10));
        if (ImGui::SmallButton("Προβολή")) OpenPaymentView(p.id);
        if (p.status == "future") {
            ImGui::SameLine();
            if (ImGui::SmallButton("Επίλυση")) OpenResolvePayment(p);
        }
        if (RowDoubleClicked(rowId)) OpenPaymentView(p.id);
        ImGui::PopID();
    }
    pl.End();
}

void DrawPaymentsScreen(int jointFilter) {
    static std::map<int, ListView> payLists; ListView& pl = payLists[jointFilter];      // this tab's list
    if (pl.order.empty()) { pl.order = g_paymentsList.order; pl.sort = g_paymentsList.sort; }
    ImGui::TextDisabled("Προβολή πληρωμών. Για νέα χρέωση: Υπηρεσίες → Χρέωση, ή Πακέτα → Χρέωση πακέτου.");
    // ---- filters: one framed box; each filter is a block that moves to the next line when it doesn't fit ----
    static bool missingReceiptOnly = false;
    ImGui::BeginChild("payfilters", ImVec2(0, 0), ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY);
    {
        const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        bool first = true;
        auto flow = [&](float width) {                      // SameLine only if the next block still fits
            if (!first) {
                float x = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x * 3.0f;
                if (x + width <= right) ImGui::SameLine(0, ImGui::GetStyle().ItemSpacing.x * 3.0f);
            }
            first = false;
        };
        auto label = [](const char* l) { ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s", l); ImGui::SameLine(); };
        flow(560); ImGui::BeginGroup(); DrawDateRange("payfilt", g_payStartDate, g_payEndDate, true); ImGui::EndGroup();
        int u = g_payUserFilter, sv = g_payServiceFilter;
        flow(290); ImGui::BeginGroup(); DrawUserFilterPicker("Πελάτης:", g_payUserFilter, 210.0f); ImGui::EndGroup();
        flow(300); ImGui::BeginGroup(); DrawServiceFilterPicker("Υπηρεσία:", g_payServiceFilter, 210.0f); ImGui::EndGroup();
        if (u != g_payUserFilter || sv != g_payServiceFilter) pl.pager.Reset();
        flow(230); ImGui::BeginGroup(); label("Κατάσταση:"); ImGui::SetNextItemWidth(130);
        ImGui::Combo("##filt_status", &g_payStatusFilter, kStatusNames, 3); ImGui::EndGroup();
        flow(230); ImGui::BeginGroup(); label("Τύπος:"); ImGui::SetNextItemWidth(160);
        ImGui::Combo("##filt_direction", &g_payDirectionFilter, kDirectionFilterNames, 3); ImGui::EndGroup();
        if (kReceipts) { flow(200); ImGui::Checkbox("Μόνο χωρίς απόδειξη", &missingReceiptOnly);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Εισπράξεις για τις οποίες δεν έχει εκδοθεί απόδειξη (ή η απόδειξή τους ακυρώθηκε)."); } else missingReceiptOnly = false;
        bool any = !g_payStartDate.empty() || !g_payEndDate.empty() || g_payUserFilter > 0 || g_payServiceFilter > 0 ||
                   g_payStatusFilter != 0 || g_payDirectionFilter != 0 || missingReceiptOnly;
        flow(170);
        ImGui::BeginDisabled(!any);
        if (ImGui::Button("Καθαρισμός φίλτρων")) {
            g_payStartDate.clear(); g_payEndDate.clear(); g_payUserFilter = -1; g_payServiceFilter = -1;
            g_payStatusFilter = 0; g_payDirectionFilter = 0; missingReceiptOnly = false;
        }
        ImGui::EndDisabled();
    }
    ImGui::EndChild();

    // --- Detect filter changes -> reset pager ---
    static std::string lastStart, lastEnd;
    static int lastUser = -2, lastSvc = -2, lastStat = -1, lastDir = -1;
    static bool lastMissing = false;
    if (lastStart != g_payStartDate || lastEnd != g_payEndDate ||
        lastUser != g_payUserFilter || lastSvc != g_payServiceFilter ||
        lastStat != g_payStatusFilter || lastDir != g_payDirectionFilter || lastMissing != missingReceiptOnly) {
        lastMissing = missingReceiptOnly;
        pl.pager.Reset();
        lastStart = g_payStartDate; lastEnd = g_payEndDate;
        lastUser = g_payUserFilter; lastSvc = g_payServiceFilter;
        lastStat = g_payStatusFilter; lastDir = g_payDirectionFilter;
    }

    // Translate the combo indexes into the string form the SQL layer expects.
    std::string statusStr = (g_payStatusFilter == 1) ? "future" :
                            (g_payStatusFilter == 2) ? "resolved" : "";
    std::string dirStr    = (g_payDirectionFilter == 1) ? "in" :
                            (g_payDirectionFilter == 2) ? "out" : "";

    // --- Query one page from SQL (cached until data, filters, page or sort change) ---
    std::string sortKey;
    for (auto& k : pl.sort.keys) sortKey += std::to_string(k.first) + (k.second ? "a" : "d");
    char pk[256];
    std::snprintf(pk, sizeof(pk), "%s|%s|%d|%d|%s|%s|%d|%d|%d|%s", g_payStartDate.c_str(), g_payEndDate.c_str(), g_payUserFilter,
                  g_payServiceFilter, statusStr.c_str(), dirStr.c_str(), pl.pager.offset, pl.pager.pageSize,
                  (int)missingReceiptOnly, sortKey.c_str());
    static Cached<std::pair<std::vector<Payment>, int>> pageCache;
    const auto& pc = pageCache.get(std::string(pk) + "|" + std::to_string(jointFilter), [&] {
        return std::make_pair(
            g_app.conn->pagePayments(g_payStartDate, g_payEndDate, g_payUserFilter, g_payServiceFilter, statusStr, dirStr,
                                     pl.pager.offset, pl.pager.pageSize, pl.sort.keys, missingReceiptOnly, jointFilter),
            g_app.conn->countPayments(g_payStartDate, g_payEndDate, g_payUserFilter, g_payServiceFilter, statusStr, dirStr,
                                      missingReceiptOnly, jointFilter));
    });
    std::vector<Payment> page = pc.first;
    pl.pager.total = pc.second;
    static std::map<int, ListModel<Payment>> payM; ListModel<Payment>& pm = payM[jointFilter];
    pl.DrawClearFilters();
    pm.numOf = [](const Payment& p, int c) -> double { return c == 6 ? p.amount_due : c == 7 ? p.amount_paid : std::nan(""); };
    pm.dbTotals = [=] {                                   // SUM in the database over every page (only when asked: «όλες οι σελίδες»)
        const auto t = g_app.conn->sumPayments(g_payStartDate, g_payEndDate, g_payUserFilter, g_payServiceFilter, statusStr, dirStr, missingReceiptOnly, jointFilter);
        std::vector<double> v(13, std::nan("")); v[6] = t.first; v[7] = t.second; return v; };
    pm.Override(pl, pl.sort.keys, std::string(pk).substr(0, 0) + g_payStartDate + "|" + g_payEndDate + "|" + std::to_string(g_payUserFilter) + "|" + std::to_string(g_payServiceFilter) + "|" + statusStr + "|" + dirStr + "|" + std::to_string((int)missingReceiptOnly),
        [&](const SortSpec& ss, int off, int lim) { return g_app.conn->pagePayments(g_payStartDate, g_payEndDate, g_payUserFilter, g_payServiceFilter, statusStr, dirStr, off, lim, ss, missingReceiptOnly, jointFilter); },
        [](const Payment& p, int c) -> std::string { switch (c) { case 0: return std::to_string(p.id); case 1: return DateGr(p.year, p.month, p.day); case 2: return p.direction == "out" ? std::string() : g_app.userName(p.user_id); case 3: return ChargeLabel(p); case 4: return DirectionBadge(p.direction); case 5: return p.status; case 6: return Eur(p.amount_due); case 7: return Eur(p.amount_paid); case 8: return p.notes; case 12: return ShowDate(p.created_at); default: return ""; } }, 13, page, pl.pager.total);

    std::vector<const Payment*> payRows;
    payRows.reserve(page.size());
    for (auto& p : page) payRows.push_back(&p);

    float pagerH = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y * 3.0f;
    ImGui::BeginChild("paycards", ImVec2(0, -pagerH), false);
    DrawPaymentsTable(payRows, pl); ImGui::EndChild(); DrawPager(pl.pager, "paypager");      // only the list (no cards view)
    g_paymentsList.order = pl.order; g_paymentsList.sort = pl.sort;      // ui_prefs.ini keeps the last one
}

// ---------------------------------------------------------------------------
// DRILL-DOWN WINDOWS: User Profile -> Service Detail -> Payment Viewer.
// Bare minimum per spec: the Payment Viewer is a dead end, nowhere further to go.
// ---------------------------------------------------------------------------

// Opens the Add-Payment dialog pre-bound to a specific service: if that service
// has exactly one owner, the owner is filled in silently (no extra prompt,
// matching how single-owner services already behave elsewhere); if it has more
// than one (a joint service), a small picker asks which owner first.
static bool g_showPayOwnerPick = false;
static bool g_payOwnerPickWasOpen = false;
static int g_payPickServiceId = -1;

void DrawPayOwnerPickPopup() {
    if (g_showPayOwnerPick && !g_payOwnerPickWasOpen) {
        ImGui::OpenPopup("Για ποιον ιδιοκτήτη είναι η πληρωμή;");
    }
    g_payOwnerPickWasOpen = g_showPayOwnerPick;
    if (!g_showPayOwnerPick) return;
    ImGui::SetNextWindowSize(ImVec2(320, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal("Για ποιον ιδιοκτήτη είναι η πληρωμή;", g_showPayOwnerPick, ImGuiWindowFlags_None)) {
        auto roster = g_app.conn->getUsersForService(g_payPickServiceId);
        for (auto& u : roster) {
            if (ImGui::Selectable(u.full_name.c_str())) {
                OpenAddPaymentFor(u.id, g_payPickServiceId);
                g_showPayOwnerPick = false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::Spacing();
        if (FormCancel("Ακύρωση")) { g_showPayOwnerPick = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

void DrawPaymentViewWindow() {
    std::vector<int> ids = g_viewPaymentIds;
    for (size_t i = 0; i < ids.size(); ++i) {
        int pid = ids[i];
        Payment p = g_app.conn->getPaymentById(pid);
        bool open = true;

        ImGuiIO& io = ImGui::GetIO();
        float cascade = (float)i * 26.0f;
        std::string title = "Πληρωμή #" + std::to_string(pid) + "###payment_" + std::to_string(pid);
        ImGui::SetNextWindowSize(ImVec2(400, 0), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 440.0f - cascade, 80.0f + cascade),
                                ImGuiCond_FirstUseEver);
        ImGui::Begin(title.c_str(), &open);

        ImGui::TextColored(DirectionColor(p.direction), "%s", DirectionBadge(p.direction));
        ImGui::SameLine(0, 16); if (ImGui::SmallButton("Επεξεργασία")) StartEditPayment(p);
        if (p.status == "future") { ImGui::SameLine(); if (ImGui::SmallButton("Επίλυση")) OpenResolvePayment(p); }
        ImGui::Separator();

        // Clickable: opens a *new* profile / service window (or focuses the
        // existing one if this exact id already has a window open).
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.72f, 1.0f, 1.0f));
        if (ImGui::Selectable(("Πελάτης: " + g_app.userName(p.user_id)).c_str()))
            OpenUserProfile(p.user_id);
        if (ImGui::Selectable(("Υπηρεσία: " + g_app.serviceLabel(p.service_id)).c_str()))
            OpenServiceDetail(p.service_id);
        if (p.joint_op_id > 0) {
            static Cached<JointOp> jop;
            const JointOp& o = jop.get(std::to_string(p.joint_op_id), [&] { return g_app.conn->getJointOpById(p.joint_op_id); });
            std::string s = "Μερίδιο κοινοχρήστου: " + o.label + " (" + o.building_address + ", " + o.op_date +
                            ", σύνολο " + Eur(o.total) + ")";
            if (ImGui::Selectable(s.c_str())) OpenJointView(o.id);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Άνοιγμα της κοινόχρηστης χρέωσης: όλα τα μερίδια και οι εξαιρέσεις");
        }
        if (p.batch_id > 0) {
            static Cached<DataConn::PaymentPlan> plc;
            const auto& pl = plc.get(std::to_string(p.batch_id), [&] { return g_app.conn->getPlanForBatch(p.batch_id); });
            if (pl.id > 0) {
                std::string s = "Πρόγραμμα δόσεων: " + pl.label + " · " + std::to_string(pl.paidInstallments) + "/" + std::to_string(pl.installments) +
                                " εξοφλημένες · " + FormatMoney(pl.paid) + " / " + Eur(pl.total);
                if (!kReceipts) CellText(s.c_str());
                else if (pl.receipt_id > 0) { if (ImGui::Selectable((s + " · απόδειξη εκδόθηκε").c_str())) OpenReceiptView(pl.receipt_id); }
                else CellText((s + (pl.receipt_mode == "end" ? " · απόδειξη με την τελευταία δόση" : " · απόδειξη ανά δόση")).c_str());
            }
        }
        ImGui::PopStyleColor();
        {
            static std::map<int, Cached<DataConn::ChargeEconomics>> ecoCaches;
            const DataConn::ChargeEconomics& eco = ecoCaches[pid].get("", [&] { return g_app.conn->chargeEconomics(pid); });
            if (!eco.costs.empty() || p.direction == "out") {
                SectionTitle("Κόστος και συνεργάτες");
                if (eco.incomeChargeId > 0)
                    ImGui::Text("Τι πήραμε: χρεώθηκε %s · εισπράχθηκε %s", Eur(eco.incomeDue).c_str(), Eur(eco.incomePaid).c_str());
                for (auto& c : eco.costs) {
                    ImGui::PushID(c.charge_id);
                    ImGui::PushStyleColor(ImGuiCol_Text, kColLink);
                    if (ImGui::Selectable(c.partner.c_str(), false, 0, ImVec2(ImGui::CalcTextSize(c.partner.c_str()).x, 0))) OpenPartnerProfile(c.partner_id);
                    ImGui::PopStyleColor();
                    ImGui::SameLine(); ImGui::Text("· κόστος %s · πληρώθηκε %s", Eur(c.amount).c_str(), Eur(c.paid).c_str());
                    if (c.balance > 0.005) { ImGui::SameLine(); ImGui::TextColored(kColOwed, "· οφείλεται %s", Eur(c.balance).c_str()); }
                    if (c.charge_id != pid) { ImGui::SameLine(); if (ImGui::SmallButton("Άνοιγμα")) OpenPaymentView(c.charge_id); }
                    ImGui::PopID();
                }
                if (!eco.costs.empty() && eco.incomeChargeId > 0)
                    ImGui::TextColored(eco.incomeDue - eco.costDue() >= 0 ? kColIn : kColOut, "Κέρδος: %s", Eur(MoneySub(eco.incomeDue, eco.costDue())).c_str());
            }
        }
        if (p.used_offer_id > 0)
            ImGui::TextColored(kColOwed, "%% Προσφορά: %s  ·  τιμή καταλόγου %s, έκπτωση %s", p.used_offer_name.c_str(), Eur(p.used_list_price).c_str(), Eur(p.used_discount).c_str());
        {
            // Where it happened = where the client currently lives (derived by JOIN).
            User owner = g_app.conn->getUserById(p.user_id);
            if (!owner.address.empty()) {
                std::string loc = owner.address;
                if (!owner.apartment.empty())   loc += ", διαμ. " + owner.apartment;
                if (!owner.area.empty())        loc += " · " + owner.area;
                if (!owner.postal_code.empty()) loc += " · Τ.Κ. " + owner.postal_code;
                ImGui::TextDisabled("Τοποθεσία: %s", loc.c_str());
            }
        }

        ImGui::Separator();
        ImGui::Text("Ημερομηνία: %04d-%02d-%02d", p.year, p.month, p.day);
        if (!p.created_at.empty()) ImGui::TextDisabled("Καταχωρήθηκε: %s", ShowDate(p.created_at).c_str());
        ImGui::Text("Οφειλόμενο: %s", Eur(p.amount_due).c_str());
        ImGui::Text("Πληρωμένο: %s", Eur(p.amount_paid).c_str());
        ImGui::Text("Κατάσταση: %s", p.status.c_str());
        if (p.status == "future" && !p.resolution_date.empty()) ImGui::Text("Ημ/νία επίλυσης: %s", ShowDate(p.resolution_date).c_str());
        if (!p.resolved_at.empty()) ImGui::TextDisabled("Επιλύθηκε στις: %s", p.resolved_at.c_str());
        { std::vector<std::string> cc; std::vector<std::vector<std::string>> rr; std::string ee;
          g_app.conn->executeRawQuery("SELECT completed_on FROM charges WHERE id = " + std::to_string(p.id), cc, rr, ee);
          if (!rr.empty() && !rr[0][0].empty()) ImGui::Text("Ολοκληρώθηκε: %s", DateGr(rr[0][0]).c_str()); }
        if (!p.notes.empty()) ImGui::TextWrapped("Σημειώσεις: %s", p.notes.c_str());
        // the money behind this line (bills and payments are separate)
        auto money = g_app.conn->getMoneyForCharge(p.id);
        if (!money.empty()) {
            SectionTitle("Εισπράξεις / πληρωμές");
            for (auto& m : money) {
                ImGui::Text("%s · %s (εδώ %s) · %s", ShowDate(m.pay_date).c_str(), Eur(m.amount).c_str(), Eur(m.allocated).c_str(),
                            m.method == "unspecified" ? "τρόπος —" : ReceiptMethodName(m.method).c_str());
                if (!m.created_at.empty()) { ImGui::SameLine(); ImGui::TextDisabled("· καταχωρήθηκε %s", ShowDate(m.created_at).c_str()); }
                if (kReceipts && m.receipt_id > 0) { ImGui::SameLine(); ImGui::PushID(m.id); if (ImGui::SmallButton("Απόδειξη")) OpenReceiptView(m.receipt_id); ImGui::PopID(); }
            }
        }
        // every receipt tied to this charge (through the money paid on it)
        if (kReceipts) {
            std::set<int> rids; for (auto& m : money) if (m.receipt_id > 0) rids.insert(m.receipt_id);
            if (p.receipt_id > 0) rids.insert(p.receipt_id);
            SectionTitle(("Αποδείξεις (" + std::to_string(rids.size()) + ")").c_str());
            if (rids.empty()) ImGui::TextDisabled(p.direction == "out" ? "Πληρωμή προς τρίτο: δεν εκδίδεται απόδειξη." : (p.status == "future" ? "Προγραμματισμένη: δεν έχει πληρωθεί ακόμα." : "Καμία απόδειξη για αυτή τη χρέωση."));
            for (int rid : rids) {
                Receipt r = g_app.conn->getReceiptById(rid);
                ImGui::PushID(rid);
                ImGui::Text("%s · %s · %s · %s", ReceiptNo(r).c_str(), DateGr(r.issue_date).c_str(), Eur(r.total).c_str(), r.kind == "joint" ? "κοινόχρηστα" : "προσωπική χρήση");
                if (r.status == "void") { ImGui::SameLine(); ImGui::TextColored(kColOut, "ΑΚΥΡΩΜΕΝΗ"); }
                ImGui::SameLine(); if (ImGui::SmallButton("Άνοιγμα απόδειξης")) OpenReceiptView(rid);
                ImGui::PopID();
            }
        }
        DrawAttachmentsPanel("charge", p.id);

        // the very end: deleting this charge
        ImGui::Spacing(); ImGui::Separator();
        ImGui::TextDisabled((kReceipts ? "Η διαγραφή αφαιρεί τη χρέωση. Αν έχει εκδοθεί απόδειξη, το πρόγραμμα δεν την επιτρέπει (ακυρώστε πρώτα την απόδειξη)." : "Η διαγραφή αφαιρεί τη χρέωση."));
        {   const int id = pid;
            DeleteButtonBottomRight("Διαγραφή πληρωμής", "Πληρωμή #", std::to_string(id), nullptr, [id]() -> std::string {
                if (!g_app.conn->removePayment(id)) return g_app.conn->takeLastError();
                g_viewPaymentIds.erase(std::remove(g_viewPaymentIds.begin(), g_viewPaymentIds.end(), id), g_viewPaymentIds.end());
                return ""; }, nullptr); }
        ImGui::End();

        if (!open) {
            g_viewPaymentIds.erase(std::remove(g_viewPaymentIds.begin(), g_viewPaymentIds.end(), pid),
                                   g_viewPaymentIds.end());
        }
    }
}


// =====================================================================================================
// RECEIPTS (Αποδείξεις) -- filtered list, read-only receipt view, cancel (void) + reissue,
// and "Νέα είσπραξη": money against a client's open bills (partial, several bills at once, rest = credit).
// =====================================================================================================
static int  g_receiptViewId = -1;
static bool g_showReceiptView = false;

void OpenReceiptView(int id) { if (!kReceipts) return; g_receiptViewId = id; g_showReceiptView = id > 0; }

std::string ReceiptNo(const Receipt& r) {
    char b[32]; std::snprintf(b, sizeof(b), "%s-%06d", SeriesLabel(r.series).c_str(), r.number); return b;
}

// --- filters (each one set narrows the list) ---
static int g_rcClient = -1, g_rcService = -1, g_rcPackage = -1, g_rcBuilding = -1, g_rcMethod = -1;
static std::string g_rcFrom, g_rcTo;
static int g_rcStatus = 0;
static TextBuf g_rcNumber;
static int g_rcOffset = 0;
static const int kRcPage = 50;

void DrawReceiptsScreen(const char* kindFilter) {
    ImGui::TextDisabled("Οι αποδείξεις δεν αλλάζουν και δεν διαγράφονται. Ένα λάθος διορθώνεται με ακύρωση (με αιτιολογία) και νέα απόδειξη.");
    // ---------------- filters ----------------
    ImGui::BeginChild("rcfilters", ImVec2(0, 0), ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY);
    DrawDateRange("rcrange", g_rcFrom, g_rcTo, true);
    ImGui::SameLine(); ImGui::SetNextItemWidth(150);
    { const char* st[] = { "Όλες", "Σε ισχύ", "Ακυρωμένες" }; ImGui::Combo("##rcstatus", &g_rcStatus, st, 3); }
    ImGui::SameLine(); ImGui::SetNextItemWidth(260);
    UiInputTextWithHint("##rcnum", "Αρ. απόδειξης / χειρόγραφης / τράπεζας / RF", g_rcNumber.data, sizeof(g_rcNumber.data));

    // one row of plain filters, like the other tabs (each one set narrows the list); every picker searches and pages
    DrawUserFilterPicker("Πελάτης:", g_rcClient, 200);
    ImGui::SameLine(); DrawServiceFilterPicker("Υπηρεσία:", g_rcService, 200);
    ImGui::SameLine(); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Πακέτο:"); ImGui::SameLine();
    PickPackage("rcpkg", g_rcPackage, 200, "Όλα");
    ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Πολυκατοικία:"); ImGui::SameLine();
    PickBuilding("rcbld", g_rcBuilding, 220, "Όλες");
    ImGui::SameLine(); ImGui::TextDisabled("Τρόπος:"); ImGui::SameLine();
    {
        ImGui::SetNextItemWidth(170);
        if (ImGui::BeginCombo("##rcmeth", g_rcMethod < 0 ? "Όλοι" : kReceiptMethodNames[g_rcMethod])) {
            if (ImGui::Selectable("Όλοι", g_rcMethod < 0)) g_rcMethod = -1;
            for (int i = 0; i < IM_ARRAYSIZE(kReceiptMethodNames); i++)
                if (ImGui::Selectable(kReceiptMethodNames[i], i == g_rcMethod)) g_rcMethod = i;
            ImGui::EndCombo();
        }
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Καθαρισμός φίλτρων")) {
        g_rcClient = g_rcService = g_rcPackage = g_rcBuilding = g_rcMethod = -1;
        g_rcFrom.clear(); g_rcTo.clear(); g_rcStatus = 0; g_rcNumber.set("");
    }
    ImGui::EndChild();

    // ---------------- query (cached) ----------------
    DataConn::ReceiptQuery q;
    q.matchAll = true; q.fromDate = g_rcFrom; q.toDate = g_rcTo; q.status = g_rcStatus; q.number = g_rcNumber.str();
    q.kind = kindFilter;
    const bool managedView = (strcmp(kindFilter, "managed") == 0);
    auto cond = [&](DataConn::ReceiptCond::Field f, int id, const std::string& text = "") {
        DataConn::ReceiptCond rc; rc.field = f; rc.id = id; rc.text = text; q.conds.push_back(rc);
    };
    if (g_rcClient > 0)   cond(DataConn::ReceiptCond::Field::Client, g_rcClient);
    if (g_rcService > 0)  cond(DataConn::ReceiptCond::Field::Service, g_rcService);
    if (g_rcPackage > 0)  cond(DataConn::ReceiptCond::Field::Package, g_rcPackage);
    if (g_rcBuilding > 0) cond(DataConn::ReceiptCond::Field::Building, g_rcBuilding);
    if (g_rcMethod >= 0)  cond(DataConn::ReceiptCond::Field::Method, -1, kReceiptMethodCodes[g_rcMethod]);
    static std::map<std::string, ListView> rcGrids; ListView& rcGrid = rcGrids[kindFilter];      // each tab its own list
    if (rcGrid.order.empty()) rcGrid.order = { 0, 1, 9, 2, 7, 3, 4, 5, 6, 8 };
    q.sort = rcGrid.sort.keys;
    std::string key = std::string(kindFilter) + "#" + SortKeyStr(q.sort) + "#" + g_rcFrom + "|" + g_rcTo + "|" + std::to_string(g_rcStatus) + "|" + q.number + "|" +
                      std::to_string(g_rcClient) + "|" + std::to_string(g_rcService) + "|" + std::to_string(g_rcPackage) + "|" +
                      std::to_string(g_rcBuilding) + "|" + std::to_string(g_rcMethod);
    static std::string lastKey;
    if (key != lastKey) { g_rcOffset = 0; lastKey = key; }
    struct RcPage { std::vector<Receipt> rows; long long count = 0; double total = 0; };
    static Cached<RcPage> pageCache;
    const RcPage& pg = pageCache.get(key + "#" + std::to_string(g_rcOffset), [&] {
        RcPage r;
        r.count = g_app.conn->countReceipts(q, &r.total);
        r.rows = g_app.conn->searchReceipts(q, g_rcOffset, kRcPage);
        return r;
    });

    static std::map<std::string, ListModel<Receipt>> rcM; ListModel<Receipt>& rm = rcM[kindFilter];
    std::vector<Receipt> rcRows = pg.rows; int rcTotal = (int)pg.count;
    rcGrid.DrawClearFilters();
    { rcGrid.autoPage = false; rcGrid.pager.pageSize = kRcPage; rcGrid.pager.offset = g_rcOffset;      // the receipts page themselves (◄ ►)
      rm.Override(rcGrid, q.sort, key, [&](const SortSpec& ss, int off, int lim) { DataConn::ReceiptQuery qq = q; qq.sort = ss; return g_app.conn->searchReceipts(qq, off, lim); },
        [managedView](const Receipt& r, int c) -> std::string {
            const std::string status = r.status == "void" ? "ΑΚΥΡΩΜΕΝΗ" : "σε ισχύ", who = r.user_id > 0 ? g_app.userName(r.user_id) : std::string();
            std::string refs = r.paper_ref.empty() ? "" : "χειρ. " + r.paper_ref; if (!r.bank_ref.empty()) refs += (refs.empty() ? "" : " · ") + r.bank_ref;
            if (c == 0) return ReceiptNo(r);
            if (c == 1) return DateGr(r.issue_date);
            if (c == 9) return r.created_at;
            if (managedView) {
                if (c == 2) { static std::map<int, std::string> bld; auto it = bld.find(r.id);          // a receipt never changes its building
                              if (it == bld.end()) { std::string addr; for (auto& l : g_app.conn->getReceiptLines(r.id)) if (l.charge.joint_op_id > 0) { addr = g_app.conn->getJointOpById(l.charge.joint_op_id).building_address; break; } it = bld.emplace(r.id, addr).first; }
                              return it->second; }
                switch (c) { case 3: return who; case 4: return ReceiptMethodName(r.method); case 5: return refs; case 6: return Eur(r.total); case 7: return status; default: return ""; }
            }
            switch (c) { case 2: return who; case 3: return ReceiptMethodName(r.method); case 4: return refs; case 5: return Eur(r.total); case 6: return status; case 7: return r.kind == "joint" ? "Κοινόχρηστα" : "Προσωπική χρήση"; default: return ""; } },
        10, rcRows, rcTotal);
      g_rcOffset = rcGrid.pager.offset; }
    ImGui::Text("%d αποδείξεις", rcTotal);
    ImGui::SameLine(); ImGui::TextDisabled("·  σύνολο σε ισχύ: %s", Eur(pg.total).c_str());
    ImGui::SameLine(0, 30);
    if (ImGui::SmallButton("◄") && g_rcOffset > 0) g_rcOffset = std::max(0, g_rcOffset - kRcPage);
    ImGui::SameLine(); ImGui::Text("%d-%d", rcTotal ? g_rcOffset + 1 : 0, std::min(rcTotal, g_rcOffset + kRcPage));
    ImGui::SameLine();
    if (ImGui::SmallButton("►") && g_rcOffset + kRcPage < rcTotal) g_rcOffset += kRcPage;

    
    
    
        // In the managed view, resolve each receipt's building and recipient once per page.
    // - "Building" comes from the receipt's first joint-op charge, OR from the payor if the
    //   payor is a building-as-client.
    // - "Recipient" is the resident's name + apartment (found through residents.user_id or
    //   residents.legacy_user_id — same resolution used elsewhere), or "(το κτίριο)" if the
    //   payor is a building itself.
    // This is what makes Διαχείριση unambiguous: you always see which building, and which
    // resident (or that the building paid for itself).
    struct RecInfo { std::string building, recipient; };
    std::map<int, RecInfo> recInfo;
    if (managedView) {
        static Cached<std::map<int, RecInfo>> recInfoCache;
        std::string infoKey;
        for (auto& r : rcRows) infoKey += std::to_string(r.id) + ",";
        recInfo = recInfoCache.get(infoKey, [&] {
            std::map<int, RecInfo> m;
            for (auto& r : rcRows) {
                RecInfo x;
                for (auto& l : g_app.conn->getReceiptLines(r.id)) {
                    const Payment& ch = l.charge;
                    if (x.building.empty()) {
                        if (ch.joint_op_id > 0) {
                            JointOp op = g_app.conn->getJointOpById(ch.joint_op_id);
                            if (!op.building_address.empty()) x.building = op.building_address;
                        }
                        if (x.building.empty() && ch.user_id > 0) {
                            User u = g_app.conn->getUserById(ch.user_id);
                            if (u.kind == "building" && u.client_building_id > 0)
                                x.building = g_app.conn->getBuildingById(u.client_building_id).address;
                        }
                    }
                    if (x.recipient.empty() && ch.user_id > 0) {
                        User u = g_app.conn->getUserById(ch.user_id);
                        if (u.kind == "building") x.recipient = "(το κτίριο)";
                        else {
                            int resUser = g_app.conn->residentUserFor(ch.user_id);
                            if (resUser > 0) {
                                auto stays = g_app.conn->getResidentStays(resUser);
                                if (!stays.empty())
                                    x.recipient = stays.front().full_name + (stays.front().apartment.empty() ? "" : " · " + stays.front().apartment);
                            }
                            if (x.recipient.empty()) x.recipient = u.full_name;
                        }
                    }
                    if (!x.building.empty() && !x.recipient.empty()) break;
                }
                m[r.id] = x;
            }
            return m;
        });
    }

    static const ListColDef rcColsManaged[10] = {
        { "Αριθμός",       ImGuiTableColumnFlags_WidthFixed,   130.0f, true },
        { "Ημ/νία",        ImGuiTableColumnFlags_WidthFixed,   110.0f, true },
        { "Πολυκατοικία",  ImGuiTableColumnFlags_WidthStretch, 1.8f,   true },
        { "Αποδέκτης (ένοικος ή κτίριο)", ImGuiTableColumnFlags_WidthStretch, 2.0f, true },
        { "Τρόπος",        ImGuiTableColumnFlags_WidthFixed,   130.0f, true },
        { "Αναφορές",      ImGuiTableColumnFlags_WidthStretch, 1.4f,   true },
        { "Σύνολο",        ImGuiTableColumnFlags_WidthFixed,   100.0f, true },
        { "Κατάσταση",     ImGuiTableColumnFlags_WidthFixed,   110.0f, true },
        { "",              ImGuiTableColumnFlags_WidthFixed,    80.0f, false },
        { "Ημ/νία Εισαγωγής",  ImGuiTableColumnFlags_WidthFixed,   150.0f, true } };
    static const ListColDef rcColsClients[10] = {
        { "Αριθμός",   ImGuiTableColumnFlags_WidthFixed,   130.0f, true },
        { "Ημ/νία",    ImGuiTableColumnFlags_WidthFixed,   130.0f, true },
        { "Πελάτης",   ImGuiTableColumnFlags_WidthStretch, 1.8f,   true },
        { "Τρόπος",    ImGuiTableColumnFlags_WidthFixed,   130.0f, true },
        { "Αναφορές",  ImGuiTableColumnFlags_WidthFixed,   200.0f, true },
        { "Σύνολο",    ImGuiTableColumnFlags_WidthFixed,   110.0f, true },
        { "Κατάσταση", ImGuiTableColumnFlags_WidthFixed,   130.0f, true },
        { "Για",       ImGuiTableColumnFlags_WidthFixed,   160.0f, true },
        { "",          ImGuiTableColumnFlags_WidthFixed,    90.0f, false },
        { "Ημ/νία Εισαγωγής", ImGuiTableColumnFlags_WidthFixed, 150.0f, true } };
    const ListColDef* rcCols = managedView ? rcColsManaged : rcColsClients;
    const int tc = managedView ? 6 : 5;                                     // «Σύνολο»: the receipts in force (a void one counts nothing)
    rcGrid.Numbers({ {tc, LN_MONEY, true} });
    rm.numOf = [tc](const Receipt& r, int c) -> double { return c == tc && r.status != "void" ? r.total : std::nan(""); };
    rm.dbTotals = [q, tc] { double t = 0; g_app.conn->countReceipts(q, &t); return ListDbSums({ {tc, t} }); };
    if (rcGrid.Begin(std::string("receipts") + (kindFilter[0] ? std::string(".") + kindFilter : std::string()), "rctable", rcCols, 10, ImGuiTableFlags_Hideable | ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable)) {
        if (!managedView) ImGui::TableSetColumnEnabled(rcGrid.Pos(7), kindFilter[0] == 0);   // "Για" only when unfiltered
        auto P = [&](int c) { return rcGrid.Pos(c); };
        for (auto& r : rcRows) {
            bool isVoid = r.status == "void";
            ImGui::PushID(r.id); rcGrid.Row();
            if (isVoid) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.55f, 0.58f, 1));
            ImGui::TableSetColumnIndex(P(0));
            if (ImGui::Selectable(ReceiptNo(r).c_str(), g_receiptViewId == r.id, ImGuiSelectableFlags_SpanAllColumns)) OpenReceiptView(r.id);
            ImGui::TableSetColumnIndex(P(1)); CellText(DateGr(r.issue_date).c_str());
            ImGui::TableSetColumnIndex(P(9)); CellText(ShowDate(r.created_at).c_str());
            if (managedView) {
                const auto& x = recInfo[r.id];
                ImGui::TableSetColumnIndex(P(2)); CellText(x.building.empty() ? "—" : x.building.c_str());
                ImGui::TableSetColumnIndex(P(3)); CellText(x.recipient.empty() ? "—" : x.recipient.c_str());
                ImGui::TableSetColumnIndex(P(4)); CellText(ReceiptMethodName(r.method).c_str());
                ImGui::TableSetColumnIndex(P(5));
                std::string refs = r.paper_ref.empty() ? "" : "χειρ. " + r.paper_ref;
                if (!r.bank_ref.empty()) refs += (refs.empty() ? "" : " · ") + r.bank_ref;
                CellText(refs.c_str());
                ImGui::TableSetColumnIndex(P(6)); ImGui::Text("%s", Eur(r.total).c_str());
                ImGui::TableSetColumnIndex(P(7));
                if (isVoid) ImGui::TextColored(kColOut, "ΑΚΥΡΩΜΕΝΗ");
                else ImGui::TextColored(ImVec4(0.45f, 0.80f, 0.50f, 1), "σε ισχύ");
                ImGui::TableSetColumnIndex(P(8)); if (ImGui::SmallButton("Προβολή")) OpenReceiptView(r.id);
            } else {
                ImGui::TableSetColumnIndex(P(2)); CellText(r.user_id > 0 ? g_app.userName(r.user_id).c_str() : "—");
                ImGui::TableSetColumnIndex(P(3)); CellText(ReceiptMethodName(r.method).c_str());
                ImGui::TableSetColumnIndex(P(4));
                std::string refs = r.paper_ref.empty() ? "" : "χειρ. " + r.paper_ref;
                if (!r.bank_ref.empty()) refs += (refs.empty() ? "" : " · ") + r.bank_ref;
                CellText(refs.c_str());
                ImGui::TableSetColumnIndex(P(5)); ImGui::Text("%s", Eur(r.total).c_str());
                ImGui::TableSetColumnIndex(P(6));
                if (isVoid) ImGui::TextColored(kColOut, "ΑΚΥΡΩΜΕΝΗ");
                else ImGui::TextColored(ImVec4(0.45f, 0.80f, 0.50f, 1), "σε ισχύ");
                if (ImGui::TableSetColumnIndex(P(7))) CellText(r.kind == "joint" ? "Κοινόχρηστα" : "Προσωπική χρήση");
                ImGui::TableSetColumnIndex(P(8)); if (ImGui::SmallButton("Προβολή")) OpenReceiptView(r.id);
            }
            if (isVoid) ImGui::PopStyleColor();
            ImGui::PopID();
        }
        rcGrid.End();
    }
    g_rcOffset = rcGrid.pager.offset;              // a sort / filter click goes back to the first page
}

// ---------------- receipt view (read-only) + void + reissue ----------------
static TextBuf g_voidReason;
static ReceiptForm g_reissueForm;

void DrawReceiptViewWindow() {
    if (!kReceipts) return;                                  // BM_RECEIPTS off
    if (!g_showReceiptView || g_receiptViewId <= 0) return;
    static Cached<std::tuple<Receipt, std::vector<DataConn::ReceiptLine>, std::vector<MoneyPayment>>> cache;
    const auto& data = cache.get(std::to_string(g_receiptViewId), [] {
        return std::make_tuple(g_app.conn->getReceiptById(g_receiptViewId), g_app.conn->getReceiptLines(g_receiptViewId),
                               g_app.conn->getReceiptMoney(g_receiptViewId));
    });
    const Receipt& r = std::get<0>(data);
    const auto& lines = std::get<1>(data);
    const auto& money = std::get<2>(data);
    if (r.id < 0) { g_showReceiptView = false; return; }

    // what each line was for and who gets the money: a client's money is ours; a resident's goes to the fund, a fee to us
    static Cached<std::vector<std::string>> whatCache;
    const auto& whatFor = whatCache.get(std::to_string(g_receiptViewId), [&] {
        std::vector<std::string> v;
        for (auto& l : lines) {
            std::string what = ChargeLabel(l.charge), to = "προς εμάς";
            if (l.charge.notes.rfind("Πακέτο:", 0) == 0) what += "  (" + l.charge.notes + ")";
            if (l.charge.joint_op_id > 0) {
                JointOp op = g_app.conn->getJointOpById(l.charge.joint_op_id);
                if (!op.label.empty()) what = op.label;
                if (!op.building_address.empty()) what += "  · " + op.building_address;
                to = op.kind == "fee" ? "προς εμάς (αμοιβή διαχείρισης)" : op.kind == "monthly" ? "για τα έξοδα της πολυκατοικίας" : "προς το αποθεματικό της πολυκατοικίας";
            }
            v.push_back(what + "  → " + to);
        }
        return v; });

    ImGui::SetNextWindowSize(ImVec2(720, 560), ImGuiCond_FirstUseEver);
    std::string title = "Απόδειξη " + ReceiptNo(r) + "###receiptview";
    if (!ImGui::Begin(title.c_str(), &g_showReceiptView, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    bool isVoid = r.status == "void";

    ImGui::SetWindowFontScale(1.3f);
    ImGui::Text("ΑΠΟΔΕΙΞΗ ΕΙΣΠΡΑΞΗΣ  %s", ReceiptNo(r).c_str());
    ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(0, 20);
    if (isVoid) ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1), "[ ΑΚΥΡΩΜΕΝΗ ]");
    else ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.50f, 1), "[ σε ισχύ ]");
    {   const float bw = ImGui::CalcTextSize("Κλείσιμο").x + ImGui::GetStyle().FramePadding.x * 2;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - bw));
        if (ImGui::Button("Κλείσιμο##rcview")) g_showReceiptView = false; }
    ImGui::Text("%s  ·  %s", ShowDate(r.issue_date).c_str(), r.user_id > 0 ? g_app.userName(r.user_id).c_str() : "—");
    if (!r.created_at.empty()) { ImGui::SameLine(); ImGui::TextDisabled("· καταχωρήθηκε %s", ShowDate(r.created_at).c_str()); }
    ImGui::TextColored(r.kind == "joint" ? ImVec4(0.95f, 0.75f, 0.30f, 1) : ImVec4(0.55f, 0.80f, 0.95f, 1), "Είδος: %s", r.kind == "joint" ? "κοινόχρηστα (μερίδια πολυκατοικίας)" : "προσωπική χρήση (δικές του υπηρεσίες)");
    ImGui::Text("Τρόπος: %s", ReceiptMethodName(r.method).c_str());
    if (!r.bank_ref.empty()) { ImGui::SameLine(); ImGui::TextDisabled("·  Αναφορά: %s", r.bank_ref.c_str()); }
    if (!r.paper_ref.empty()) { ImGui::SameLine(); ImGui::TextDisabled("·  Χειρόγραφη: %s", r.paper_ref.c_str()); }
    ImGui::Text("RF: %s", r.rf_code.c_str());
    ImGui::SameLine(); if (ImGui::SmallButton("Αντιγραφή RF")) ImGui::SetClipboardText(r.rf_code.c_str());
    if (isVoid) ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.45f, 1), "Ακυρώθηκε %s: %s", r.voided_at.c_str(), r.void_reason.c_str());
    ImGui::Separator();

    // the document: who received what from whom, for what - nothing on it leads anywhere
    {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.13f, 0.14f, 0.17f, 1));
        ImGui::BeginChild("rcdoc", ImVec2(0, std::max(180.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 4.5f)), ImGuiChildFlags_Borders);
        ImGui::TextDisabled("Για");
        {   // the receipt's lines, on the list module
            struct RL { std::string date, what; double amount; };
            std::vector<RL> rl; for (size_t li = 0; li < lines.size(); li++) rl.push_back({ DateGr(lines[li].charge.year, lines[li].charge.month, lines[li].charge.day), whatFor[li], lines[li].amount });
            static const ListColDef cols[] = { LC("Ημ/νία"), LC("Περιγραφή"), LC("Ποσό") };
            static ListView g;
            auto text = [](const RL& r, int c) -> std::string { return c == 0 ? r.date : c == 1 ? r.what : Eur(r.amount); };
            DrawMiniList("receipt_lines", g, cols, 3, rl, text, [&](const RL& r, int c) { CellText(text(r, c).c_str()); }, [](const RL&) {});
        }
        double unallocated = 0;
        for (auto& m : money) unallocated += m.amount - m.allocated;
        if (ToCents(unallocated) > 0) ImGui::TextDisabled("Ποσό χωρίς χρέωση: %s", Eur(unallocated).c_str());
        ImGui::Separator();
        ImGui::SetWindowFontScale(1.25f); ImGui::Text("Σύνολο: %s", Eur(r.total).c_str()); ImGui::SetWindowFontScale(1.0f);
        if (!money.empty()) {
            std::string when; for (auto& m : money) when += (when.empty() ? "" : ", ") + DateGr(m.pay_date) + " " + ReceiptMethodName(m.method);
            ImGui::TextDisabled("Εισπράχθηκε: %s", when.c_str());
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }
    DrawAttachmentsPanel("receipt", r.id);
    ImGui::Spacing();
    if (!isVoid) {
        if (ImGui::Button("Ακύρωση απόδειξης…")) { g_voidReason.set(""); ImGui::OpenPopup("Ακύρωση απόδειξης"); }
        if (BeginModalFit("Ακύρωση απόδειξης", nullptr, ImGuiWindowFlags_None)) {
            ImGui::TextWrapped("Η απόδειξη %s θα μείνει στα βιβλία ως ΑΚΥΡΩΜΕΝΗ. Οι πληρωμές της ξεκλειδώνουν για διόρθωση και νέα απόδειξη.", ReceiptNo(r).c_str());
            UiInputTextMultiline("Αιτιολογία", g_voidReason.data, sizeof(g_voidReason.data), ImVec2(420, 60));
            bool ok = g_voidReason.str().size() >= 5;
            if (!ok) ImGui::TextDisabled("Απαιτείται αιτιολογία (τουλάχιστον 5 χαρακτήρες).");
            ImGui::BeginDisabled(!ok);
            if (ImGui::Button("Ακύρωση απόδειξης", ImVec2(180, 0))) {
                g_app.conn->setAuditReason(g_voidReason.str());
                g_app.conn->voidReceipt(r.id, g_voidReason.str());
                g_app.conn->setAuditReason("");
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Πίσω", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    } else {
        // reissue for the same money (whose receipt is now void)
        bool anyFree = false;
        for (auto& m : money) if (m.receipt_id == r.id) anyFree = true;
        if (anyFree) {
            if (ImGui::CollapsingHeader("Νέα απόδειξη για τις ίδιες πληρωμές")) {
                double tot = 0; for (auto& m : money) tot += m.amount;
                bool ok = DrawReceiptForm("reissue", g_reissueForm, tot, (int)money.size());
                ImGui::BeginDisabled(!ok || !g_reissueForm.issue);
                if (ImGui::Button("Έκδοση", ImVec2(150, 0))) {
                    std::vector<int> ids; for (auto& m : money) ids.push_back(m.id);
                    int nid = g_app.conn->issueReceiptForMoney(ReceiptFromForm(g_reissueForm, r.user_id), ids);
                    if (nid > 0) { g_reissueForm = ReceiptForm{}; OpenReceiptView(nid); }
                }
                ImGui::EndDisabled();
            }
        } else {
            ImGui::TextDisabled("Οι πληρωμές αυτής της απόδειξης έχουν ήδη νέα απόδειξη.");
        }
    }
    ImGui::End();
}

// «Είσπραξη» / «Πληρωμή» on one bill: the usual dialog with this bill filled in. Any amount up to what is left can
// be entered; the bill closes only when it is filled.
void OpenRecordPaymentFor(const Payment& p) {
    double left = MoneySub(p.amount_due, p.amount_paid);
    if (left < 0) left = 0;
    if (p.direction == "out") {
        DataConn::PartnerJob j; j.charge_id = p.id; j.balance = left; j.service = ChargeLabel(p);
        j.partner = p.partner_id > 0 ? g_app.conn->getPartner(p.partner_id).name : std::string("Πληρωμή");
        OpenPayOut(j);
        return;
    }
    std::set<int> future; if (p.status == "future") future.insert(p.id);
    OpenRecordPaymentFor(p.user_id, { { p.id, left } }, future);
}

// Mode: 4 our clients' services, 7 their contracts (the same list, each with its own filters)
// Later documents: a receipt for money a client already paid without one, a partner's document for what we already paid him
static int g_lateRcCharge = -1, g_lateDocCharge = -1;
static void DrawLateDocPopups() {
    static ReceiptForm rf; static std::string err;
    if (g_lateRcCharge > 0) { ImGui::OpenPopup("Απόδειξη για όσα πληρώθηκαν"); rf = ReceiptForm{}; rf.issue = true; rf.date = CurrentDateString(); err.clear(); }
    static int rcFor = -1; if (g_lateRcCharge > 0) { rcFor = g_lateRcCharge; g_lateRcCharge = -1; }
    if (BeginModalFit("Απόδειξη για όσα πληρώθηκαν", nullptr, ImGuiWindowFlags_None)) {
        const Payment ch = g_app.conn->getPaymentById(rcFor);
        std::vector<int> ids; double tot = 0;
        for (auto& m : g_app.conn->getMoneyForCharge(rcFor)) if (m.receipt_id <= 0 && m.direction == "in") { ids.push_back(m.id); tot = FromCents(ToCents(tot) + ToCents(m.amount)); }
        ImGui::Text("%s · %s", g_app.userName(ch.user_id).c_str(), ChargeLabel(ch).c_str());
        if (ids.empty()) ImGui::TextColored(kColIn, "Όλα όσα πληρώθηκαν για αυτή τη χρέωση έχουν ήδη απόδειξη.");
        else {
            ImGui::TextDisabled("%d %s χωρίς απόδειξη · %s: η απόδειξη βγαίνει γι' αυτά, ακριβώς αυτό το ποσό", (int)ids.size(), ids.size() == 1 ? "πληρωμή" : "πληρωμές", Eur(tot).c_str());
            ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            const bool ok = DrawReceiptForm("laterc", rf, tot, (int)ids.size());
            if (!err.empty()) ImGui::TextColored(kColOut, "%s", err.c_str());
            ImGui::BeginDisabled(!ok || !rf.issue);
            if (ImGui::Button("Έκδοση τώρα", ImVec2(180, 0))) {
                const int nid = g_app.conn->issueReceiptForMoney(ReceiptFromForm(rf, ch.user_id), ids);
                if (nid > 0) { ImGui::CloseCurrentPopup(); OpenReceiptView(nid); } else err = g_app.conn->takeLastError();
            }
            ImGui::EndDisabled(); ImGui::SameLine();
        }
        if (FormCancel("Κλείσιμο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    static int docFor = -1; static int type = 0; static TextBuf number, notes; static std::string date;
    if (g_lateDocCharge > 0) { ImGui::OpenPopup("Παραστατικό συνεργάτη για όσα πληρώσαμε"); docFor = g_lateDocCharge; g_lateDocCharge = -1; type = 0; number.set(""); notes.set(""); date = CurrentDateString(); err.clear(); }
    if (BeginModalFit("Παραστατικό συνεργάτη για όσα πληρώσαμε", nullptr, ImGuiWindowFlags_None)) {
        const Payment ch = g_app.conn->getPaymentById(docFor);
        const double amt = g_app.conn->paidWithoutDoc(docFor);
        ImGui::Text("%s", ChargeLabel(ch).c_str());
        if (ToCents(amt) <= 0) ImGui::TextColored(kColIn, "Όλα όσα πληρώσαμε γι' αυτό έχουν ήδη παραστατικό.");
        else {
            ImGui::TextDisabled("Πληρώσαμε %s χωρίς παραστατικό: το παραστατικό καταγράφεται γι' αυτό το ποσό", Eur(amt).c_str());
            ImGui::RadioButton("Τιμολόγιο", &type, 0); ImGui::SameLine(); ImGui::RadioButton("Απόδειξη", &type, 1);
            ImGui::SetNextItemWidth(220); UiInputTextWithHint("Αριθμός##late", type == 0 ? "αρ. τιμολογίου" : "αρ. απόδειξης", number.data, sizeof(number.data));
            ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία παραστατικού:"); ImGui::SameLine(); DatePicker("latedocdate", date, ImVec2(0, 1));
            ImGui::SetNextItemWidth(320); UiInputTextWithHint("Σημείωση##late", "προαιρετικά", notes.data, sizeof(notes.data));
            if (!err.empty()) ImGui::TextColored(kColOut, "%s", err.c_str());
            ImGui::BeginDisabled(date.size() != 10);
            if (FormButton("Καταχώριση παραστατικού", ImVec2(220, 0))) {
                if (g_app.conn->addPartnerDocLater(docFor, type == 0 ? "invoice" : "receipt", number.str(), date, notes.str()) > 0) ImGui::CloseCurrentPopup();
                else err = g_app.conn->takeLastError();
            }
            ImGui::EndDisabled(); ImGui::SameLine();
        }
        if (FormCancel("Κλείσιμο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

template <int Mode> static void DrawBillsClients() {
    static std::string from, to; static int userId = -1, payState = 1; static bool showFuture = true; static bool noReceipt = false;
    static char text[128] = "";
    enum { BC_DATE, BC_WHO, BC_WHAT, BC_DUE, BC_PAID, BC_LEFT, BC_STATE, BC_ACT, BC_LOGGED, BC_COUNT };
    static const ListColDef cols[BC_COUNT] = {
        { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },      { "Πελάτης", ImGuiTableColumnFlags_WidthFixed, 200.0f, true },
        { "Τι χρεώθηκε", ImGuiTableColumnFlags_WidthFixed, 260.0f, true }, { "Ποσό", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },
        { "Πληρώθηκαν", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },  { "Μένουν", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },
        { "Κατάσταση", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },   { "", ImGuiTableColumnFlags_WidthFixed, 150.0f, false },
        { "Ημ/νία Εισαγωγής", ImGuiTableColumnFlags_WidthFixed, 150.0f, true } };
    static ListModel<Payment> m;
    m.Init(BC_COUNT, {{BC_DATE, false}}, 20);
    if (Mode == 4 && LedgerJump() == 1) { from.clear(); to.clear(); userId = -1; payState = 1; text[0] = 0; m.g.pager.Reset(); }      // from the home page: everything still owed
    if (m.g.order.back() == BC_LOGGED) m.g.order = { BC_DATE, BC_LOGGED, BC_WHO, BC_WHAT, BC_DUE, BC_PAID, BC_LEFT, BC_STATE, BC_ACT };
    Pager& pager = m.g.pager;
    ImGui::TextDisabled("Οι υπηρεσίες και τα πακέτα που χρεώσαμε σε πελάτες. Μένουν ανοιχτά μέχρι να εξοφληθούν - η είσπραξη μπορεί να είναι και μέρος του ποσού.");
    bool ch = DrawDateRange("bilcl", from, to);
    DrawUserFilterPicker("Πελάτης:", userId, 240); ImGui::SameLine();
    ImGui::SetNextItemWidth(150); ch |= ImGui::Combo("##pay", &payState, "Όλες\0Ανοιχτές (οφείλονται)\0Εξοφλημένες\0"); ImGui::SameLine();
    ch |= ImGui::Checkbox("και προγραμματισμένες", &showFuture); ImGui::SameLine();
    if (!kReceipts) noReceipt = false;
    else if (ImGui::Checkbox("Χωρίς απόδειξη", &noReceipt)) { ch = true; if (noReceipt) payState = 0; }      // owed or not: every charge paid without a receipt
    ImGui::SameLine();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Μόνο όσες πληρώθηκαν (όλο ή μέρος) χωρίς απόδειξη για αυτά τα χρήματα: «Απόδειξη» για να βγει τώρα");
    
    if (ch) pager.Reset();
    DataConn::PaymentFilter f; f.fromDate = from; f.toDate = to; f.userId = userId > 0 ? userId : -1; f.direction = "in"; f.joint = Mode;
    f.status = showFuture ? 0 : 1; f.owed = payState == 1 ? 2 : (payState == 2 ? 1 : 0); f.text = text; f.missingReceipt = noReceipt;
    std::string key = from + "|" + to + "|" + std::to_string(f.userId) + "|" + std::to_string(f.status) + "|" + std::to_string(f.owed) + "|" + text + (noReceipt ? "|nr" : "");
    static Cached<DataConn::MoneyTotals> tc;
    const DataConn::MoneyTotals& t = tc.get(key, [&] { return g_app.conn->paymentTotals(f); });
    // every sort / page change fetches exactly that page from the database
    auto bcFetch = [&](const SortSpec& s, int off, int lim) {
            DataConn::PaymentFilter q = f;
            q.sort = MapSort(s, {{BC_DATE, 0}, {BC_WHO, 1}, {BC_WHAT, 2}, {BC_DUE, 3}, {BC_PAID, 4}, {BC_LEFT, 5}, {BC_STATE, 6}, {BC_LOGGED, 7}});
            return g_app.conn->findPayments(q, DataConn::PayOrder::DateDesc, off, lim); };
    auto bcText = [](const Payment& p, int c) -> std::string {
        const double left = MoneySub(p.amount_due, p.amount_paid);
        switch (c) { case BC_DATE: return DateGr(p.year, p.month, p.day); case BC_WHO: return g_app.userName(p.user_id); case BC_WHAT: return ChargeLabel(p);
                     case BC_DUE: return Eur(p.amount_due); case BC_PAID: return Eur(p.amount_paid); case BC_LEFT: return Eur(left);
                     case BC_LOGGED: return ShowDate(p.created_at); case BC_STATE: return p.status == "future" ? "Προγραμματισμένη" : left <= 0.005 ? "Εξοφλήθηκε" : p.amount_paid > 0.005 ? "Μερικώς" : "Απλήρωτη"; default: return ""; } };
    m.g.DrawClearFilters();
    const auto& pg = m.LoadF(key, bcFetch, [&] { return (int)t.count; }, bcText, BC_COUNT);
    auto bcNum = [](const Payment& p, int c) -> double { return c == BC_DUE ? p.amount_due : c == BC_PAID ? p.amount_paid : c == BC_LEFT ? p.amount_due - p.amount_paid : std::nan(""); };
    m.SetData(key, bcFetch, bcText, BC_COUNT);
    m.numOf = bcNum;
    m.dbTotals = [due = t.dueAll, paid = t.paidAll] {          // the database's sums of this very query (paymentTotals, same filter)
        std::vector<double> v(BC_COUNT, std::nan("")); v[BC_DUE] = due; v[BC_PAID] = paid; v[BC_LEFT] = due - paid; return v; };
    ImGui::Text("%d χρεώσεις  ·  ", pg.count); ImGui::SameLine(0, 0);
    ImGui::TextColored(ImVec4(0.55f, 0.80f, 1.0f, 1), "χρεώθηκαν %s", Eur(t.dueAll).c_str()); ImGui::SameLine();
    ImGui::TextColored(kColIn, "· εισπράχθηκαν %s", Eur(t.collected).c_str()); ImGui::SameLine();
    ImGui::TextColored(kColOwed, "· οφείλονται %s", Eur(MoneySub(t.dueAll, t.paidAll)).c_str());
    ImGui::SameLine(); ImGui::TextDisabled("  (κλικ στον τίτλο στήλης: ταξινόμηση · σύρσιμο: μετακίνηση)");
    float h = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    m.g.Numbers({ {BC_DUE, LN_MONEY, true}, {BC_PAID, LN_MONEY, false}, {BC_LEFT, LN_MONEY, false} });
    if (m.g.Begin((Mode == 4 ? "bills_clients" : "bills_contracts"), "bilcltab", cols, BC_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
        auto P = [&](int c) { return m.g.Pos(c); };
        for (auto& p : pg.rows) {
            ImGui::PushID(p.id); m.g.Row();
            bool fut = p.status == "future";
            double left = MoneySub(p.amount_due, p.amount_paid);
            ImGui::TableSetColumnIndex(P(BC_DATE)); CellText(DateGr(p.year, p.month, p.day).c_str());
            ImGui::TableSetColumnIndex(P(BC_LOGGED)); ImGui::TextDisabled("%s", ShowDate(p.created_at).c_str());
            ImGui::TableSetColumnIndex(P(BC_WHO)); if (LinkCell(g_app.userName(p.user_id))) OpenUserProfile(p.user_id);
            ImGui::TableSetColumnIndex(P(BC_WHAT)); CellText(ChargeLabel(p).c_str());
            if (!p.notes.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", p.notes.c_str());
            ImGui::TableSetColumnIndex(P(BC_DUE)); CellText(Eur(p.amount_due).c_str());
            ImGui::TableSetColumnIndex(P(BC_PAID)); if (p.amount_paid > 0.005) ImGui::TextColored(kColIn, "%s", Eur(p.amount_paid).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(BC_LEFT)); if (left > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(left).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(BC_STATE)); PayBadge(p.amount_due, p.amount_paid, fut);
            ImGui::TableSetColumnIndex(P(BC_ACT));
            if (left > 0.005) { if (ImGui::SmallButton("Είσπραξη")) OpenRecordPaymentFor(p); if (ImGui::IsItemHovered()) ImGui::SetTooltip((kReceipts ? "Καταχώριση πληρωμής (όλο ή μέρος) με απόδειξη" : "Καταχώριση πληρωμής (όλο ή μέρος)")); ImGui::SameLine(); }
            if (noReceipt) { if (ImGui::SmallButton("Απόδειξη")) g_lateRcCharge = p.id; if (ImGui::IsItemHovered()) ImGui::SetTooltip("Απόδειξη τώρα για όσα πληρώθηκαν χωρίς απόδειξη"); ImGui::SameLine(); }
            if (ImGui::SmallButton("Προβολή")) OpenPaymentView(p.id);
            ImGui::PopID();
        }
        m.g.End();
    }
    DrawPager(m.g.pager, "bilclpg");
    DrawLateDocPopups();
}

static void DrawBillsBuildings() {
    static int building = -1; static Pager pager; static bool openOnly = false;
    ImGui::TextDisabled("Μία χρέωση στην πολυκατοικία (κοινόχρηστο), μοιρασμένη σε έναν λογαριασμό ανά ένοικο. Κάθε ένοικος πληρώνει και παίρνει απόδειξη χωριστά.");
    bool ch = false;
    ImGui::AlignTextToFramePadding(); CellText("Πολυκατοικία:"); ImGui::SameLine();
    ch |= PickBuilding("bilbd", building, 300, "Όλες");
    ImGui::SameLine(); ch |= ImGui::Checkbox("Μόνο όσες δεν εισπράχθηκαν όλες", &openOnly);
    ImGui::SameLine(); if (ImGui::Button("+ Χρέωση πολυκατοικίας")) OpenJointCharge(building > 0 ? building : -1);
    ImGui::SameLine(); if (ImGui::Button("Διαχείριση Κοινοχρήστων")) OpenGenericJointCharge(building > 0 ? building : -1);
    if (ch) pager.Reset();
    struct Row { JointOp op; double cost = 0; };
    static Cached<std::vector<Row>> pc;
    const auto& rows = pc.get(std::to_string(building) + "|" + std::to_string(openOnly), [&] {
        std::vector<Row> v; int bid = building > 0 ? building : -1;
        for (auto& o : g_app.conn->getJointOps(bid, 0, 1000000)) if (!openOnly || ToCents(o.paid) < ToCents(o.total)) v.push_back({o, g_app.conn->getJointOpCost(o.id)});
        return v; });
    static const ListColDef cols[9] = { LC("Ημ/νία"), LC("Πολυκατοικία"), LC("Τι χρεώθηκε"), LC("Σύνολο"), LC("Από ενοίκους"), LC("Μένουν"), LC("Κόστος μας"), LC("Κατάσταση"), LCA };
    static ListView g;
    static const char* kSt[3] = { "Εξοφλήθηκε", "Μερικώς", "Απλήρωτη" };
    auto stOf = [](const Row& r) { return ToCents(r.op.paid) >= ToCents(r.op.total) && ToCents(r.op.total) > 0 ? 0 : (ToCents(r.op.paid) > 0 ? 1 : 2); };
    auto text = [&](const Row& r, int c) -> std::string {
        switch (c) { case 0: return ShowDate(r.op.op_date); case 1: return r.op.building_address.empty() ? "(επιλεγμένα διαμερίσματα)" : r.op.building_address; case 2: return r.op.label; case 3: return Eur(r.op.total);
                     case 4: return Eur(r.op.paid); case 5: return Eur(MoneySub(r.op.total, r.op.paid)); case 6: return Eur(r.cost); case 7: return kSt[stOf(r)]; default: return ""; } };
    auto cell = [&](const Row& r, int c) {
        const JointOp& o = r.op; double left = MoneySub(o.total, o.paid);
        switch (c) {
            case 0: CellText(DateGr(o.op_date).c_str()); break;
            case 1: CellText(o.building_address.empty() ? "(επιλεγμένα διαμερίσματα)" : o.building_address.c_str()); break;
            case 2: CellText(o.label.c_str()); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%d διαμερίσματα χρεώθηκαν%s", o.included, o.excluded ? (", " + std::to_string(o.excluded) + " εξαιρέθηκαν").c_str() : ""); break;
            case 3: CellText(Eur(o.total).c_str()); break;
            case 4: if (o.paid > 0.005) ImGui::TextColored(kColIn, "%s", Eur(o.paid).c_str()); else ImGui::TextDisabled("—"); break;
            case 5: if (left > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(left).c_str()); else ImGui::TextDisabled("—"); break;
            case 6: if (r.cost > 0.005) ImGui::TextColored(kColOut, "%s", Eur(r.cost).c_str()); else ImGui::TextDisabled("—"); break;
            case 7: PayBadge(o.total, o.paid); break;
            default: ImGui::TextDisabled("Άνοιγμα ►"); if (ImGui::IsItemHovered()) ImGui::SetTooltip("Τι χρεώθηκε κάθε ένοικος, τι πλήρωσε, είσπραξη ανά ένοικο"); } };
    auto text_num_bilbdtab = [&](const Row& r, int c) -> double {
        switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return std::nan(""); case 3: return (double)(r.op.total);
                     case 4: return (double)(r.op.paid); case 5: return (double)(MoneySub(r.op.total, r.op.paid)); case 6: return (double)(r.cost); case 7: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
    g.Numbers({ {3, LN_MONEY, true}, {4, LN_MONEY, false}, {5, LN_MONEY, false}, {6, LN_MONEY, false} });
    DrawMiniListN("bilbdtab", g, cols, 9, rows, text, cell, [](const Row& r) { OpenJointView(r.op.id); }, text_num_bilbdtab);
}

static void DrawBillsResidents() {
    ImGui::TextDisabled((kReceipts ? "Κάθε ένοικος με τα μερίδια κοινοχρήστων που χρωστάει. Κλικ στο όνομα: τα μερίδια · «Είσπραξη»: πληρωμή (όλο ή μέρος) με απόδειξη." : "Κάθε ένοικος με τα μερίδια κοινοχρήστων που χρωστάει. Κλικ στο όνομα: τα μερίδια · «Είσπραξη»: πληρωμή (όλο ή μέρος)."));
    DrawHomeOwings("bilrs", true, std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2.6f));
}

void DrawBillsPartners() {
    static std::string from, to; static int partner = 0; static bool owedOnly = false, noDoc = false;
    enum { BP_DATE, BP_PARTNER, BP_WHAT, BP_FOR, BP_COST, BP_PAID, BP_OWE, BP_STATE, BP_ACT, BP_COUNT };
    static const ListColDef cols[BP_COUNT] = {
        { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },       { "Συνεργάτης", ImGuiTableColumnFlags_WidthFixed, 180.0f, true },
        { "Τι", ImGuiTableColumnFlags_WidthFixed, 200.0f, true },           { "Για (πελάτη / πολυκατοικία)", ImGuiTableColumnFlags_WidthFixed, 230.0f, true },
        { "Κόστος", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },        { "Πληρώσαμε", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Χρωστάμε", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },      { "Κατάσταση", ImGuiTableColumnFlags_WidthFixed, 110.0f, false },
        { "", ImGuiTableColumnFlags_WidthFixed, 150.0f, false } };
    static ListModel<DataConn::PartnerJob> m;
    m.Init(BP_COUNT, {{BP_DATE, false}}, 20);
    if (LedgerJump() == 2) { from.clear(); to.clear(); partner = 0; owedOnly = true; m.g.pager.Reset(); }        // from the home page: everything we still owe
    Pager& pager = m.g.pager;
    ImGui::TextDisabled("Τα κόστη μας: τι χρωστάμε σε κάθε συνεργάτη για κάθε δουλειά. Ένα πακέτο μπορεί να έχει κόστη σε διαφορετικούς συνεργάτες.");
    bool ch = DrawDateRange("bilout", from, to);
    static Cached<std::vector<DataConn::PartnerStat>> ps;
    const auto& parts = ps.get("", [] { return g_app.conn->partnerStats("", ""); });
    std::string cur = "Όλοι οι συνεργάτες";
    for (auto& s : parts) if (s.partner_id == partner && partner != 0) cur = s.name;
    ImGui::SetNextItemWidth(240);
    if (ImGui::BeginCombo("##partner", cur.c_str())) {
        if (ImGui::Selectable("Όλοι οι συνεργάτες", partner == 0)) { partner = 0; ch = true; }
        for (auto& s : parts) { ImGui::PushID(s.partner_id); if (ImGui::Selectable(s.name.c_str(), partner == s.partner_id)) { partner = s.partner_id; ch = true; } ImGui::PopID(); }
        ImGui::EndCombo();
    }
    ImGui::SameLine(); ch |= ImGui::Checkbox("Μόνο όσα χρωστάμε", &owedOnly);
    if (!kReceipts) noDoc = false;
    else { ImGui::SameLine(); if (ImGui::Checkbox("Χωρίς παραστατικό", &noDoc)) { ch = true; if (noDoc) owedOnly = false; } }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Μόνο όσα πληρώσαμε (όλο ή μέρος) χωρίς τιμολόγιο ή απόδειξη του συνεργάτη: «Παραστατικό» για να το καταχωρίσετε");
    if (ch) pager.Reset();
    std::string key = from + "|" + to + "|" + std::to_string(partner) + "|" + std::to_string(owedOnly) + std::to_string(noDoc);
    m.g.DrawClearFilters();
    const auto& pg = m.LoadT(key,
        [&](const SortSpec& s, int off, int lim) {
            return g_app.conn->partnerJobs(partner, from, to, MapSort(s, {{BP_DATE, 0}, {BP_PARTNER, 1}, {BP_WHAT, 2}, {BP_FOR, 3}, {BP_COST, 4}, {BP_PAID, 5}, {BP_OWE, 6}}),
                                           off, lim, 1, owedOnly, noDoc); },
        [&] { return g_app.conn->countPartnerJobs(partner, from, to, 1, owedOnly, noDoc); },
        [](const DataConn::PartnerJob& j, int c) -> std::string { switch (c) { case BP_DATE: return DateGr(j.date); case BP_PARTNER: return j.partner; case BP_WHAT: return j.service; case BP_FOR: return j.jointLabel.empty() ? j.client : j.jointLabel; case BP_COST: return Eur(j.amount); case BP_PAID: return Eur(j.paid); case BP_OWE: return Eur(j.balance); default: return ""; } }, BP_COUNT);
    ImGui::Text("%d κόστη", pg.count); ImGui::SameLine();
    ImGui::TextColored(kColWeOwe, "· χρωστάμε συνολικά %s", Eur(g_app.conn->cashNow().owedOut).c_str());
    ImGui::SameLine(); ImGui::TextDisabled("  (κλικ στον τίτλο στήλης: ταξινόμηση · σύρσιμο: μετακίνηση)");
    float h = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    m.g.Numbers({ {BP_COST, LN_MONEY, true}, {BP_PAID, LN_MONEY, false}, {BP_OWE, LN_MONEY, false} });
    m.numOf = [](const DataConn::PartnerJob& j, int c) -> double { return c == BP_COST ? j.amount : c == BP_PAID ? j.paid : c == BP_OWE ? j.balance : std::nan(""); };
    m.dbTotals = [=] { const auto v = g_app.conn->sumPartnerJobs(partner, from, to, 1, owedOnly, noDoc); return v.size() < 3 ? std::vector<double>{} : ListDbSums({ {BP_COST, v[0]}, {BP_PAID, v[1]}, {BP_OWE, v[2]} }); };
    if (m.g.Begin("bills_partners", "bilouttab", cols, BP_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
        auto P = [&](int c) { return m.g.Pos(c); };
        for (auto& j : pg.rows) {
            ImGui::PushID(j.charge_id); m.g.Row();
            ImGui::TableSetColumnIndex(P(BP_DATE)); CellText(DateGr(j.date).c_str());
            ImGui::TableSetColumnIndex(P(BP_PARTNER)); if (j.partner_id > 0) { if (LinkCell(j.partner)) OpenPartnerProfile(j.partner_id); } else ImGui::TextDisabled("χωρίς συνεργάτη");
            ImGui::TableSetColumnIndex(P(BP_WHAT)); CellText(j.service.c_str());
            ImGui::TableSetColumnIndex(P(BP_FOR)); CellText((j.jointLabel.empty() ? j.client : j.jointLabel).c_str());
            ImGui::TableSetColumnIndex(P(BP_COST)); CellText(Eur(j.amount).c_str());
            ImGui::TableSetColumnIndex(P(BP_PAID)); if (j.paid > 0.005) ImGui::TextColored(kColOut, "%s", Eur(j.paid).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(BP_OWE)); if (j.balance > 0.005) ImGui::TextColored(kColWeOwe, "%s", Eur(j.balance).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(BP_STATE)); PayBadge(j.amount, j.paid);
            ImGui::TableSetColumnIndex(P(BP_ACT));
            if (j.balance > 0.005) { if (ImGui::SmallButton("Πληρωμή")) OpenPayOut(j); if (ImGui::IsItemHovered()) ImGui::SetTooltip("Πληρώνουμε όλο ή μέρος"); ImGui::SameLine(); }
            if (noDoc) { if (ImGui::SmallButton("Παραστατικό")) g_lateDocCharge = j.charge_id; if (ImGui::IsItemHovered()) ImGui::SetTooltip("Το τιμολόγιο ή την απόδειξη του συνεργάτη για όσα του πληρώσαμε"); ImGui::SameLine(); }
            if (ImGui::SmallButton("Προβολή")) OpenPaymentView(j.charge_id);
            ImGui::PopID();
        }
        m.g.End();
    }
    DrawPager(m.g.pager, "biloutpg");
    DrawLateDocPopups();
}

static void DrawBillsManaged() {
    ImGui::TextDisabled("Κοινόχρηστα που έχουμε χρεώσει στις πολυκατοικίες που διαχειριζόμαστε. «Άνοιγμα» δείχνει την κατανομή στους ενοίκους, τις πληρωμές και τα έξοδα κάθε ενέργειας.");
    ImGui::TextColored(kColOwed, "«Χρωστούν ένοικοι»:");
    ImGui::SameLine(); ImGui::TextDisabled("ό,τι δεν έχουν πληρώσει ακόμα οι ένοικοι από το μερίδιό τους. Μετράει ακόμα κι αν το κόστος το πλήρωσε ήδη το αποθεματικό:\n"
                                           "τότε το χρωστούν στο αποθεματικό, και ό,τι εισπραχθεί γυρίζει σε αυτό. Ο συνεργάτης έχει πληρωθεί.");
    DrawJointOpsTable(-1, "bills_managed");
}

void DrawBillsScreen() {
    ImGui::SetWindowFontScale(1.2f); CellText("Χρεώσεις"); ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(); ImGui::TextDisabled((kReceipts ? "  χρεώσαμε → οφείλεται → εισπράττουμε (όλο ή μέρος, κάθε φορά με απόδειξη) → εξοφλείται" : "  χρεώσαμε → οφείλεται → εισπράττουμε (όλο ή μέρος) → εξοφλείται"));
    if (ImGui::BeginTabBar("billtabs")) {
        if (ImGui::BeginTabItem("Πελάτες", nullptr, LedgerJump() == 1 ? ImGuiTabItemFlags_SetSelected : 0)) { DrawBillsClients<4>(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Συμβάσεις")) { DrawBillsClients<7>(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Διαχείριση")) { DrawBillsManaged(); ImGui::EndTabItem(); }
        if (kWeOwePartners && ImGui::BeginTabItem("Συνεργάτες (κόστη μας)", nullptr, LedgerJump() == 2 ? ImGuiTabItemFlags_SetSelected : 0)) { DrawBillsPartners(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Συνεργάτες πολυκατοικιών")) { DrawBuildingPartnersLedger("bplc", 0); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
}