// Συμβάσεις: contracts, a new contract, a contract's window.
#include "Ui.h"
#include "Validate.h"
static std::vector<int> g_contractViewIds;           // contracts open in their own windows
void OpenContractView(int id) { if (std::find(g_contractViewIds.begin(), g_contractViewIds.end(), id) == g_contractViewIds.end()) g_contractViewIds.push_back(id); }

// =====================================================================================================
// ΣΥΜΒΑΣΕΙΣ -- a client's fixed yearly price for a service or package, paid in installments. The list of contracts, a new
// one, and one window per contract showing how its year is going: paid, owed, still to come, and collecting or paying early.
// =====================================================================================================
void CollectInstallments(int userId, const std::vector<DataConn::ContractInstallment>& parts) {
    std::map<int, double> left; std::set<int> future;
    for (auto& in : parts) for (int cid : in.charges) {
        Payment ch = g_app.conn->getPaymentById(cid);
        const double l = MoneySub(ch.amount_due, ch.amount_paid);
        if (ToCents(l) <= 0) continue;
        left[cid] = l;
        if (ch.status == "future") future.insert(cid);
    }
    OpenRecordPaymentFor(userId, left, future);
}

void DrawContractViewWindows() {
    std::vector<int> ids = g_contractViewIds;
    for (size_t w = 0; w < ids.size(); w++) {
        const int id = ids[w];
        struct V { DataConn::Contract c; std::vector<DataConn::ContractItem> items; std::vector<DataConn::ContractInstallment> inst; std::vector<Receipt> rc; };
        static std::map<int, Cached<V>> cache;
        const V& v = cache[id].get("", [&] { V x; x.c = g_app.conn->getContract(id); x.items = g_app.conn->getContractItems(id); x.inst = g_app.conn->getContractInstallments(id); x.rc = g_app.conn->getContractReceipts(id); return x; });
        bool open = true;
        ImGui::SetNextWindowSize(ImVec2(760, 620), ImGuiCond_FirstUseEver);
        std::string title = "Καρτέλα σύμβασης: " + v.c.label + " · " + v.c.user_name + "###contract_" + std::to_string(id);
        ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse);
        if (ImGui::SmallButton("Κλείσιμο")) open = false;
        ImGui::SameLine();
        if (LinkCell(v.c.user_name)) OpenUserProfile(v.c.user_id);
        ImGui::SameLine(); ImGui::TextDisabled("%s – %s · %d δόσεις · %s", DateGr(v.c.start_date).c_str(), DateGr(v.c.end_date).c_str(), v.c.installments, v.c.cancelled ? (v.c.open ? "ακυρωμένη, εκκρεμεί οφειλή" : "ακυρωμένη, ολοκληρώθηκε") : v.c.open ? "σε ισχύ" : "παλιά: ολοκληρώθηκε και εξοφλήθηκε");
        ImGui::TextDisabled("Ημ/νία Εισαγωγής: %s · ενεργή έως %s", ShowDate(v.c.created_at).c_str(), DateGr(v.c.end_date).c_str());
        if (v.c.cancelled) ImGui::TextColored(kColOut, "Ακυρώθηκε: πληρώθηκαν %s, %s", Eur(v.c.collected).c_str(), ToCents(v.c.owedNow) > 0 ? ("οφείλονται " + Eur(v.c.owedNow)).c_str() : "δεν οφείλεται τίποτα.");
        else if (v.c.open) {
            ImGui::SameLine(); if (ImGui::SmallButton("Ακύρωση σύμβασης…")) ImGui::OpenPopup("Ακύρωση σύμβασης");
            if (BeginModalFit("Ακύρωση σύμβασης", nullptr, ImGuiWindowFlags_None)) {
                static TextBuf why; static std::string err;
                if (ImGui::IsWindowAppearing()) { why.set(""); err.clear(); }
                ImGui::TextWrapped("Οι απλήρωτες μελλοντικές δόσεις αφαιρούνται. Ό,τι έχει ήδη περάσει η ημερομηνία του μένει οφειλή.");
                UiInputText("Αιτία", why.data, sizeof(why.data));
                if (!err.empty()) ImGui::TextColored(kColOut, "%s", err.c_str());
                ImGui::BeginDisabled(why.str().empty());
                if (ImGui::Button("Ακύρωση σύμβασης", ImVec2(180, 0))) { if (g_app.conn->cancelContract(id, why.str())) ImGui::CloseCurrentPopup(); else err = g_app.conn->takeLastError(); }
                ImGui::EndDisabled();
                ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(100, 0))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }
        if (!v.c.notes.empty()) ImGui::TextWrapped("%s", v.c.notes.c_str());
        if (ImGui::BeginTable("cttiles", 4, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextRow();
            auto tile = [](const char* t, double x, ImVec4 col) { ImGui::TableNextColumn(); StatTile(t, Eur(x), col, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 76)); };
            tile("Τιμή σύμβασης", v.c.total, ImVec4(0.55f, 0.80f, 1.0f, 1)); tile("Πληρώθηκαν", v.c.collected, kColIn); tile("Οφείλονται τώρα", v.c.owedNow, kColOwed); tile("Μελλοντικές", v.c.scheduled, kColSched);
            ImGui::EndTable();
        }
        if (ToCents(v.c.cost) > 0) ImGui::TextDisabled("Κόστος για εμάς %s · κέρδος %s", Eur(v.c.cost).c_str(), Eur(MoneySub(v.c.total, v.c.cost)).c_str());
        std::string svc; for (auto& i : v.items) svc += (svc.empty() ? "" : ", ") + i.label + " " + Eur(i.amount);
        ImGui::TextWrapped("Περιλαμβάνει: %s", svc.c_str());
        ImGui::Separator();
        std::vector<DataConn::ContractInstallment> due;
        for (auto& in : v.inst) if (!in.future && ToCents(in.balance) > 0) due.push_back(in);
        ImGui::BeginDisabled(due.empty());
        if (ImGui::Button("Είσπραξη όλων των οφειλών")) CollectInstallments(v.c.user_id, due);
        ImGui::EndDisabled();
        {
            static std::map<int, ListView> gs; static const ListColDef cols[6] = { LC("Ημ/νία"), LC("Δόση"), LC("Πληρώθηκε"), LC("Μένει"), LC("Κατάσταση"), LCA };
            auto state = [](const DataConn::ContractInstallment& in) -> std::string { return ToCents(in.balance) <= 0 ? "Εξοφλήθηκε" : in.future ? "Μελλοντική" : ToCents(in.paid) > 0 ? "Μερικώς · οφείλεται" : "Οφείλεται"; };
            auto text = [state](const DataConn::ContractInstallment& in, int c) -> std::string { switch (c) { case 0: return ShowDate(in.date); case 1: return Eur(in.due); case 2: return Eur(in.paid); case 3: return Eur(in.balance); case 4: return state(in); default: return ""; } };
            const int uid0 = v.c.user_id;
            auto text_num_ctinst = [state](const DataConn::ContractInstallment& in, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return (double)(in.due); case 2: return (double)(in.paid); case 3: return (double)(in.balance); case 4: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
            gs[id].Numbers({ {1, LN_MONEY, true}, {2, LN_MONEY, false}, {3, LN_MONEY, false} });
            DrawMiniListN("ctinst", gs[id], cols, 6, v.inst, text, [&](const DataConn::ContractInstallment& in, int c) {
                const bool settled = ToCents(in.balance) <= 0;
                if (c == 0) CellText(DateGr(in.date).c_str());
                else if (c == 1) CellText(Eur(in.due).c_str());
                else if (c == 2) { if (ToCents(in.paid) > 0) ImGui::TextColored(kColIn, "%s", Eur(in.paid).c_str()); else ImGui::TextDisabled("—"); }
                else if (c == 3) { if (!settled) CellText(Eur(in.balance).c_str()); else ImGui::TextDisabled("—"); }
                else if (c == 4) ImGui::TextColored(settled ? kColIn : in.future ? kColSched : kColOwed, "%s", state(in).c_str());
                else if (!settled && ImGui::SmallButton(in.future ? "Επίλυση νωρίς" : "Είσπραξη")) CollectInstallments(uid0, {in}); }, [](const DataConn::ContractInstallment&) {}, text_num_ctinst);
        }
        if (kReceipts) SectionTitle(("Αποδείξεις (" + std::to_string(v.rc.size()) + ")").c_str());
        if (kReceipts && v.rc.empty()) ImGui::TextDisabled("Καμία απόδειξη ακόμα.");
        if (kReceipts) for (auto& r : v.rc) {
            ImGui::PushID(r.id);
            if (LinkCell(ReceiptNo(r))) OpenReceiptView(r.id);
            ImGui::SameLine(); ImGui::TextDisabled("%s · %s · καταχωρήθηκε %s%s", DateGr(r.issue_date).c_str(), Eur(r.total).c_str(), r.created_at.c_str(), r.status == "void" ? " · ΑΚΥΡΩΜΕΝΗ" : "");
            ImGui::PopID();
        }
        ImGui::End();
        if (!open) g_contractViewIds.erase(std::remove(g_contractViewIds.begin(), g_contractViewIds.end(), id), g_contractViewIds.end());
    }
}

static void DrawContractsList() {
    static int state = 1; static char text[128] = "";
    enum { CT_WHO, CT_LABEL, CT_START, CT_END, CT_TOTAL, CT_COLL, CT_OWED, CT_SCHED, CT_NEXT, CT_ACT, CT_CREATED, CT_COUNT };
    static const ListColDef cols[CT_COUNT] = {
        { "Πελάτης", ImGuiTableColumnFlags_WidthFixed, 220.0f, true },     { "Σύμβαση", ImGuiTableColumnFlags_WidthFixed, 240.0f, true },
        { "Έναρξη", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },       { "Ενεργή έως", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Τιμή σύμβασης", ImGuiTableColumnFlags_WidthFixed, 100.0f, true }, { "Πληρώθηκαν", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Οφείλονται", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },  { "Μελλοντικές", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Επόμενη δόση", ImGuiTableColumnFlags_WidthFixed, 110.0f, true }, { "", ImGuiTableColumnFlags_WidthFixed, 80.0f, false },
        { "Ημ/νία Εισαγωγής", ImGuiTableColumnFlags_WidthFixed, 150.0f, true } };
    static ListModel<DataConn::Contract> m;
    m.Init(CT_COUNT, {{CT_START, false}}, 20);
    { static bool once = false; if (!once) { once = true; m.g.order = { CT_WHO, CT_LABEL, CT_CREATED, CT_START, CT_END, CT_TOTAL, CT_COLL, CT_OWED, CT_SCHED, CT_NEXT, CT_ACT }; } }
    bool ch = false;
    ImGui::SetNextItemWidth(120); ch |= ImGui::Combo("##ctstate", &state, "Όλες\0Τρέχουσες\0Παλιές\0");
    ImGui::SameLine(); 
    if (ch) m.g.pager.Reset();
    const std::string key = std::to_string(state) + "|" + text;
    static Cached<DataConn::ContractTotals> tc;
    const auto& t = tc.get(key, [&] { return g_app.conn->contractTotals(0, state, text); });
    ImGui::Text("%d συμβάσεις · ", t.count); ImGui::SameLine(0, 0);
    ImGui::TextColored(ImVec4(0.55f, 0.80f, 1.0f, 1), "αξία %s", Eur(t.total).c_str()); ImGui::SameLine();
    ImGui::TextColored(kColIn, "· πληρώθηκαν %s", Eur(t.collected).c_str()); ImGui::SameLine();
    ImGui::TextColored(kColOwed, "· οφείλονται %s", Eur(t.owedNow).c_str()); ImGui::SameLine();
    ImGui::TextColored(kColSched, "· μελλοντικές %s", Eur(t.scheduled).c_str());
    auto ctFetch = [&](const SortSpec& s, int off, int lim) { return g_app.conn->pageContracts(0, state, text, MapSort(s, {{CT_WHO, 0}, {CT_LABEL, 1}, {CT_START, 2}, {CT_END, 3}, {CT_TOTAL, 4}, {CT_COLL, 5}, {CT_OWED, 6}, {CT_SCHED, 7}, {CT_NEXT, 8}}), off, lim); };
    auto ctText = [](const DataConn::Contract& r, int c) -> std::string {
        switch (c) { case CT_CREATED: return ShowDate(r.created_at); case CT_WHO: return r.user_name; case CT_LABEL: return r.label; case CT_START: return DateGr(r.start_date); case CT_END: return DateGr(r.end_date); case CT_TOTAL: return Eur(r.total);
                     case CT_COLL: return Eur(r.collected); case CT_OWED: return Eur(r.owedNow); case CT_SCHED: return Eur(r.scheduled); case CT_NEXT: return r.next_date.empty() ? std::string() : DateGr(r.next_date); default: return ""; } };
    m.g.DrawClearFilters();
    const auto& pg = m.LoadF(key, ctFetch, [&] { return t.count; }, ctText, CT_COUNT);
    auto ctNum = [](const auto& r, int c) -> double { return c == CT_TOTAL ? r.total : c == CT_COLL ? r.collected : c == CT_OWED ? r.owedNow : c == CT_SCHED ? r.scheduled : std::nan(""); };
    m.SetData(key, ctFetch, ctText, CT_COUNT);
    m.numOf = ctNum;
    m.dbTotals = [tot = t.total, coll = t.collected, owed = t.owedNow, sched = t.scheduled] {      // the database's sums of the same query (contractTotals)
        return ListDbSums({ {CT_TOTAL, tot}, {CT_COLL, coll}, {CT_OWED, owed}, {CT_SCHED, sched} }); };
    float h = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    m.g.Numbers({ {CT_TOTAL, LN_MONEY, true}, {CT_COLL, LN_MONEY, false}, {CT_OWED, LN_MONEY, false}, {CT_SCHED, LN_MONEY, false} });
    if (m.g.Begin("contracts", "cttable", cols, CT_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
        auto P = [&](int col) { return m.g.Pos(col); };
        for (auto& r : pg.rows) {
            ImGui::PushID(r.id); m.g.Row();
            ImGui::TableSetColumnIndex(0); if (RowClick("##row")) OpenContractView(r.id);
            ImGui::TableSetColumnIndex(P(CT_WHO)); if (LinkCell(r.user_name)) OpenUserProfile(r.user_id);
            ImGui::TableSetColumnIndex(P(CT_LABEL));
            if (LinkCell(r.label)) { if (r.source_type == "service") OpenServiceDetail(r.source_id); else OpenPackageView(r.source_id); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(r.source_type == "service" ? "Η υπηρεσία" : "Το πακέτο");
            if (r.cancelled) { ImGui::SameLine(); ImGui::TextDisabled(ToCents(r.owedNow) > 0 ? "(ακυρωμένη, οφείλει)" : "(ακυρωμένη, ολοκληρώθηκε)"); }
            ImGui::TableSetColumnIndex(P(CT_CREATED)); ImGui::TextDisabled("%s", ShowDate(r.created_at).c_str());
            ImGui::TableSetColumnIndex(P(CT_START)); CellText(DateGr(r.start_date).c_str());
            ImGui::TableSetColumnIndex(P(CT_END)); CellText(DateGr(r.end_date).c_str());
            ImGui::TableSetColumnIndex(P(CT_TOTAL)); CellText(Eur(r.total).c_str());
            ImGui::TableSetColumnIndex(P(CT_COLL)); ImGui::TextColored(kColIn, "%s", Eur(r.collected).c_str());
            ImGui::TableSetColumnIndex(P(CT_OWED)); if (ToCents(r.owedNow) > 0) ImGui::TextColored(kColOwed, "%s", Eur(r.owedNow).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(CT_SCHED)); if (ToCents(r.scheduled) > 0) ImGui::TextColored(kColSched, "%s", Eur(r.scheduled).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(CT_NEXT)); if (!r.next_date.empty()) CellText(DateGr(r.next_date).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(CT_ACT)); if (ImGui::SmallButton("Άνοιγμα")) OpenContractView(r.id);
            ImGui::PopID();
        }
        m.g.End();
    }
    DrawPager(m.g.pager, "ctpg");
}

static void DrawNewContract() {
    static int client = -1, kind = 0, pkg = -1, svc = -1, lastKind = -1, lastSrc = -2, partner = -1, months = 12, nPay = 12; static bool ownDates = false; static std::vector<std::string> dates;
    static std::string start = CurrentDateString(), msg;
    static TextBuf notes;
    struct Row { int id; std::string label; TextBuf price, cost; };
    static std::vector<Row> rows;
    ImGui::TextDisabled("Σταθερή τιμή για όλη τη διάρκεια, σε δόσεις. Οι επόμενες δόσεις μένουν μελλοντικές και οφείλονται μόλις περάσει η ημερομηνία τους.");
    {   // the contracts made so far, without their client: one click fills in the same services, prices and installments
        static Cached<std::vector<DataConn::Contract>> tpl;
        const auto& t = tpl.get("", [] { return g_app.conn->contractTemplates(12); });
        if (!t.empty()) {
            ImGui::TextDisabled("Προηγούμενες συμβάσεις:");
            for (auto& x : t) {
                const std::string lbl = x.label + " · " + Eur(x.total) + " · " + std::to_string(x.installments) + " δόσεις";
                if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize(lbl.c_str()).x + 40) ImGui::SameLine();
                ImGui::PushID(x.id);
                if (ImGui::SmallButton(lbl.c_str())) {
                    kind = x.source_type == "service" ? 1 : 0; (kind == 0 ? pkg : svc) = x.source_id; lastKind = kind; lastSrc = x.source_id;
                    partner = x.partner_id; months = x.months; nPay = x.installments; ownDates = false;
                    rows.clear();
                    for (auto& it : g_app.conn->getContractItems(x.id)) { Row r; r.id = it.service_id; r.label = it.label; r.price.set(FormatMoney(it.amount)); r.cost.set(FormatMoney(it.cost)); rows.push_back(r); }
                }
                ImGui::PopID();
            }
            ImGui::Separator();
        }
    }
    ImGui::AlignTextToFramePadding(); CellText("Πελάτης:"); ImGui::SameLine(110); PickClient("ctcli", client, 360);
    ImGui::AlignTextToFramePadding(); CellText("Για:"); ImGui::SameLine(110);
    ImGui::RadioButton("Πακέτο", &kind, 0); ImGui::SameLine(); ImGui::RadioButton("Υπηρεσία", &kind, 1); ImGui::SameLine();
    if (kind == 0) PickPackage("ctpkg", pkg, 320); else PickService("ctsvc", svc, 320);
    if (kind == 0) {   // a contract starts from a package: one that does not exist yet is made right here
        static PkgDraft pd;
        ImGui::SameLine();
        if (ImGui::Button("+ Νέο πακέτο")) { pd.reset(); ImGui::OpenPopup("Νέο πακέτο##ct"); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Φτιάξτε το πακέτο εδώ: όνομα, υπηρεσίες, πόσες φορές η καθεμία. Μπαίνει αμέσως στη σύμβαση.");
        if (BeginModalFit("Νέο πακέτο##ct", nullptr, ImGuiWindowFlags_None)) {
            DrawPkgDraft(pd, "ctpk");
            const std::string name = VTrim(pd.label.str());
            if (name.empty()) ImGui::TextColored(kColOwed, "Γράψτε ένα όνομα.");
            else if (pd.qty.empty()) ImGui::TextColored(kColOwed, "Διαλέξτε τουλάχιστον μία υπηρεσία.");
            if (!pd.err.empty()) ImGui::TextColored(kColOut, "%s", pd.err.c_str());
            ImGui::BeginDisabled(name.empty() || pd.qty.empty());
            if (ImGui::Button("Δημιουργία και χρήση στη σύμβαση", ImVec2(280, 0))) {
                const int mid = SavePkgDraft(pd);
                if (mid > 0) { pkg = mid; lastSrc = -1; ImGui::CloseCurrentPopup(); }
            }
            ImGui::EndDisabled();
            ImGui::SameLine(); if (ImGui::Button("Ακύρωση", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    if (kind == 0) {
        static Cached<std::vector<std::pair<int, std::string>>> top;
        const auto& t = top.get("", [] { return g_app.conn->topContractPackages(6); });
        if (!t.empty()) { ImGui::TextDisabled("Συχνά πακέτα:"); for (auto& [id, label] : t) { ImGui::SameLine(); ImGui::PushID(id); if (ImGui::SmallButton(label.c_str())) pkg = id; ImGui::PopID(); } }
    }
    const int src = kind == 0 ? pkg : svc;
    if (kind != lastKind || src != lastSrc) {                  // the services are copied here; prices can be changed for this contract
        lastKind = kind; lastSrc = src; rows.clear();
        std::vector<Service> list;
        if (kind == 0 && pkg > 0) list = g_app.conn->getMasterServiceComponents(pkg);
        if (kind == 1 && svc > 0) list.push_back(g_app.conn->getServiceById(svc));
        for (auto& x : list) { Row r; r.id = x.id; r.label = x.label; r.price.set(FormatMoney(x.suggested_price)); r.cost.set(FormatMoney(g_app.conn->getServiceCost(x.id) * x.qty)); rows.push_back(r); }
    }
    ImGui::AlignTextToFramePadding(); CellText("Έναρξη:"); ImGui::SameLine(110); DatePicker("ctstart", start, ImVec2(0, 1));
    ImGui::AlignTextToFramePadding(); CellText("Διάρκεια:"); ImGui::SameLine(110); ImGui::SetNextItemWidth(120); if (ImGui::InputInt("μήνες##ctmonths", &months)) months = std::max(1, std::min(months, 600));
    ImGui::AlignTextToFramePadding(); CellText("Πληρωμές:"); ImGui::SameLine(110); ImGui::SetNextItemWidth(120); if (ImGui::InputInt("δόσεις##ctpay", &nPay)) nPay = std::max(1, std::min(nPay, 600));
    ImGui::SameLine(); ImGui::Checkbox("Δικές μου ημερομηνίες", &ownDates);
    {   // evenly over the duration by default; with own dates every payment gets its own day
        const auto even = g_app.conn->contractDefaultDates(start, months, nPay);
        static std::string lastPlan; const std::string plan = start + "|" + std::to_string(months) + "|" + std::to_string(nPay);
        if (!ownDates || plan != lastPlan) dates = even;
        lastPlan = plan;
        if (ownDates) {
            ImGui::BeginChild("##ctdates", ImVec2(0, std::min(220.0f, 34.0f * (float)nPay + 8.0f)), ImGuiChildFlags_Border);
            for (int i = 0; i < nPay; i++) { ImGui::PushID(i); ImGui::AlignTextToFramePadding(); ImGui::Text("Δόση %d:", i + 1); ImGui::SameLine(90); DatePicker("ctd", dates[i], ImVec2(0, 1)); ImGui::PopID(); }
            ImGui::EndChild();
        } else if (!dates.empty()) ImGui::TextDisabled("Δόσεις: %s, %s%s έως %s", DateGr(dates.front()).c_str(), dates.size() > 1 ? DateGr(dates[1]).c_str() : "", dates.size() > 2 ? ", ..." : "", DateGr(dates.back()).c_str());
    }
    long long total = 0, cost = 0; bool ok = true;
    if (rows.empty()) ImGui::TextDisabled("Διαλέξτε πακέτο ή υπηρεσία.");
    else if (ImGui::BeginTable("ctnewrows", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Υπηρεσία", ImGuiTableColumnFlags_WidthStretch); ImGui::TableSetupColumn("Τιμή σύμβασης", ImGuiTableColumnFlags_WidthFixed, 120); ImGui::TableSetupColumn("Κόστος μας", ImGuiTableColumnFlags_WidthFixed, 130);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < rows.size(); i++) {
            ImGui::PushID((int)i); ImGui::TableNextRow();
            ImGui::TableNextColumn(); CellText(rows[i].label.c_str());
            double p = 0, q = 0;
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1); UiInputNumber("##p", rows[i].price.data, sizeof(rows[i].price.data));
            if (!ParseMoney(rows[i].price.str(), p) || ToCents(p) < 0) ok = false;
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1); UiInputNumber("##c", rows[i].cost.data, sizeof(rows[i].cost.data));
            if (!rows[i].cost.str().empty() && (!ParseMoney(rows[i].cost.str(), q) || ToCents(q) < 0)) ok = false;
            total += ToCents(p); cost += ToCents(q);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (cost > 0) { ImGui::AlignTextToFramePadding(); CellText("Συνεργάτης:"); ImGui::SameLine(110); { bool none = false; PickPartner("ctpart", partner, 300, &none); if (none) for (auto& r : rows) r.cost.set(""); } }
    const int n = nPay;
    if (total > 0) ImGui::TextColored(kColIn, "Σύνολο %s · %d δόσεις των περίπου %s%s", Eur(FromCents(total)).c_str(), n, Eur(FromCents(total / n)).c_str(),
                                      cost > 0 ? (" · κέρδος " + Eur(FromCents(total - cost))).c_str() : "");
    if (!ok) ImGui::TextColored(kColOut, "Κάποιο ποσό δεν είναι έγκυρο.");
    UiInputText("Σημειώσεις", notes.data, sizeof(notes.data));
    if (!msg.empty()) ImGui::TextColored(kColOut, "%s", msg.c_str());
    ImGui::BeginDisabled(!ok || client <= 0 || total <= 0 || start.empty());
    if (FormButton("Δημιουργία σύμβασης", ImVec2(200, 0))) {
        DataConn::Contract c; c.user_id = client; c.source_type = kind == 0 ? "package" : "service"; c.source_id = src; c.start_date = start; c.installments = n; c.months = months; if (ownDates) c.dates = dates; c.notes = notes.str(); c.partner_id = partner;
        std::vector<DataConn::ContractItem> items;
        for (auto& r : rows) { DataConn::ContractItem it; it.service_id = r.id; it.label = r.label; ParseMoney(r.price.str(), it.amount); if (!r.cost.str().empty()) ParseMoney(r.cost.str(), it.cost); items.push_back(it); }
        if (kind == 0) for (auto& mp : g_app.conn->getMasterServices()) if (mp.id == pkg) c.label = mp.label;
        std::vector<FieldDiff> d = { {"Πελάτης", "-", g_app.userName(client)}, {"Σύμβαση", "-", c.label.empty() ? items.front().label : c.label}, {"Έναρξη", "-", DateGr(start)},
                                     {"Τιμή σύμβασης", "-", Eur(FromCents(total))}, {"Διάρκεια", "-", std::to_string(months) + " μήνες"}, {"Δόσεις", "-", std::to_string(n)} };
        RequestConfirm("Νέα σύμβαση", d, [c, items]() {
            int id = g_app.conn->addContract(c, items);
            if (id > 0) { OpenContractView(id); msg.clear(); rows.clear(); lastSrc = -2; pkg = svc = -1; notes.set(""); g_app.reloadAll(); }
            else msg = g_app.conn->takeLastError();
        });
    }
    ImGui::EndDisabled();
}

void DrawContractsScreen() {
    ImGui::SetWindowFontScale(1.2f); CellText("Συμβάσεις"); ImGui::SetWindowFontScale(1.0f);
    if (ImGui::BeginTabBar("contracttabs")) {
        if (ImGui::BeginTabItem("Τρέχουσες συμβάσεις")) { DrawContractsList(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Νέα σύμβαση")) { DrawNewContract(); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
}