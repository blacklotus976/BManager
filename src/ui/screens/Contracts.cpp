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

static int SumServiceId() { static int id = 0; if (id == 0) id = g_app.conn->ensureContractSumService(); return id; }

// A final-sum contract: tell it what it was for. One service, a package, or several services (a package is made of them). The money
// never changes: its total and what was collected are shared by price to each service, and each service's card counts its share.
static void DrawAssignServices(int cid, const DataConn::Contract& c, const std::vector<DataConn::ContractItem>& split) {
    struct St { int mode = 0, svc = -1, pkg = -1, add = -1; std::vector<std::pair<int, double>> many; TextBuf name; std::string err; };
    static std::map<int, St> sts; St& st = sts[cid];
    if (ImGui::IsWindowAppearing()) { st = St{}; st.name.set("Σύμβαση: " + c.label); for (auto& x : split) st.many.push_back({x.service_id, x.amount}); if (!split.empty()) st.mode = 2; }
    ImGui::TextWrapped("Τα χρήματα δεν αλλάζουν: το σύνολο %s και όσα πληρώθηκαν (%s) μοιράζονται στις υπηρεσίες ανάλογα με την τιμή τους, και φαίνονται στην καρτέλα της καθεμίας.",
                       Eur(c.total).c_str(), Eur(c.collected).c_str());
    ImGui::RadioButton("Μία υπηρεσία", &st.mode, 0); ImGui::SameLine(); ImGui::RadioButton("Πακέτο", &st.mode, 1); ImGui::SameLine(); ImGui::RadioButton("Πολλές υπηρεσίες (γίνεται πακέτο)", &st.mode, 2);
    std::vector<std::pair<int, double>> w;
    auto priceOf = [](int sid) { for (auto& x : g_app.services) if (x.id == sid) return x.suggested_price; return 0.0; };
    if (st.mode == 0) { PickService("asvc", st.svc, 340); if (st.svc > 0) w.push_back({st.svc, 1.0}); }
    else if (st.mode == 1) { PickPackage("apkg", st.pkg, 340); if (st.pkg > 0) for (auto& x : g_app.conn->getMasterServiceComponents(st.pkg)) w.push_back({x.id, x.suggested_price * std::max(1, x.qty)}); }
    else {
        PickService("aadd", st.add, 300); ImGui::SameLine();
        ImGui::BeginDisabled(st.add <= 0);
        if (ImGui::Button("+ Προσθήκη")) { bool have = false; for (auto& m : st.many) if (m.first == st.add) have = true; if (!have) st.many.push_back({st.add, priceOf(st.add)}); st.add = -1; }
        ImGui::EndDisabled();
        int drop = -1;
        for (size_t k = 0; k < st.many.size(); k++) {
            ImGui::PushID((int)k); std::string lbl; for (auto& x : g_app.services) if (x.id == st.many[k].first) lbl = x.label;
            if (lbl.empty()) lbl = g_app.conn->getServiceById(st.many[k].first).label;
            ImGui::AlignTextToFramePadding(); CellText(lbl.c_str()); ImGui::SameLine(320); ImGui::SetNextItemWidth(110); InputMoney("βάρος (τιμή)##w", &st.many[k].second);
            st.many[k].second = std::max(0.0, st.many[k].second);
            ImGui::SameLine(); if (ImGui::SmallButton("×")) drop = (int)k;
            ImGui::PopID();
        }
        if (drop >= 0) st.many.erase(st.many.begin() + drop);
        w = st.many;
        if (w.size() > 1) { ImGui::SetNextItemWidth(340); UiInputText("Όνομα νέου πακέτου", st.name.data, sizeof(st.name.data)); }
    }
    if (!w.empty()) {   // the preview: each one's share of the total and of what came in
        double ws = 0; for (auto& [sid, x] : w) ws += x;
        SectionTitle("Κατανομή");
        for (auto& [sid, x] : w) {
            const double f = ws > 0 ? x / ws : 1.0 / w.size();
            std::string lbl = g_app.conn->getServiceById(sid).label;
            ImGui::Text("%s: %s του συνόλου · πληρώθηκαν %s", lbl.c_str(), Eur(FromCents((long long)std::llround(ToCents(c.total) * f))).c_str(), Eur(FromCents((long long)std::llround(ToCents(c.collected) * f))).c_str());
        }
    }
    if (!st.err.empty()) ImGui::TextColored(kColOut, "%s", st.err.c_str());
    ImGui::BeginDisabled(w.empty());
    if (FormButton("Αποθήκευση", ImVec2(150, 0))) {
        if (g_app.conn->assignContractServices(cid, w, st.mode == 1 ? st.pkg : -1, VTrim(st.name.str()))) { g_app.reloadAll(); ImGui::CloseCurrentPopup(); }
        else st.err = g_app.conn->takeLastError();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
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
        bool sumOnly = false; for (auto& i : v.items) if (i.service_id == SumServiceId()) sumOnly = true;
        if (sumOnly) {
            static std::map<int, Cached<std::vector<DataConn::ContractItem>>> spc;
            const auto& split = spc[id].get(std::to_string((int)(ImGui::GetTime() / 2.0)), [&] { return g_app.conn->getContractSplit(id); });
            if (split.empty()) ImGui::TextColored(kColOwed, "Για: — (τελικό ποσό, χωρίς υπηρεσία ή πακέτο ακόμα)");
            else {
                std::string svc; for (auto& i : split) svc += (svc.empty() ? "" : ", ") + i.label + " " + Eur(i.amount);
                ImGui::TextWrapped("Τελικό ποσό, μοιρασμένο σε: %s%s", svc.c_str(), v.c.source_type == "package" ? (" (πακέτο: " + g_app.conn->getPackageLabel(v.c.source_id) + ")").c_str() : "");
            }
            ImGui::SameLine(); if (ImGui::SmallButton(split.empty() ? "Ορισμός υπηρεσιών…" : "Αλλαγή υπηρεσιών…")) ImGui::OpenPopup("Υπηρεσίες σύμβασης");
            ImGui::SetNextWindowSize(ImVec2(720, 0), ImGuiCond_Appearing);
            if (BeginModalFit("Υπηρεσίες σύμβασης", nullptr, ImGuiWindowFlags_None)) { DrawAssignServices(id, v.c, split); ImGui::EndPopup(); }
        } else {
        std::string svc; for (auto& i : v.items) svc += (svc.empty() ? "" : ", ") + i.label + " " + Eur(i.amount);
        ImGui::TextWrapped("Περιλαμβάνει: %s", svc.c_str());
        }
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
            if (r.source_type == "service" && r.source_id == SumServiceId()) {      // a final sum: no service or package (yet)
                ImGui::TextDisabled("—"); ImGui::SameLine(); if (LinkCell(r.label)) OpenContractView(r.id);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Τελικό ποσό, χωρίς υπηρεσία ή πακέτο. Ανοίξτε τη σύμβαση για να ορίσετε τι περιλαμβάνει.");
            } else {
            if (LinkCell(r.label)) { if (r.source_type == "service") OpenServiceDetail(r.source_id); else OpenPackageView(r.source_id); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(r.source_type == "service" ? "Η υπηρεσία" : "Το πακέτο");
            }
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
                    for (auto& it : g_app.conn->getContractItems(x.id)) if (it.service_id == SumServiceId()) { kind = 2; lastKind = 2; lastSrc = SumServiceId(); }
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
    ImGui::RadioButton("Πακέτο", &kind, 0); ImGui::SameLine(); ImGui::RadioButton("Υπηρεσία", &kind, 1); ImGui::SameLine(); ImGui::RadioButton("Τελικό ποσό", &kind, 2); ImGui::SameLine();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Μόνο ένα συνολικό ποσό, σε δόσεις. Τι περιλαμβάνει ορίζεται αργότερα από την καρτέλα της σύμβασης.");
    static TextBuf sumLabel;
    if (kind == 0) PickPackage("ctpkg", pkg, 320); else if (kind == 1) PickService("ctsvc", svc, 320);
    else { ImGui::SetNextItemWidth(320); UiInputTextWithHint("##ctsumlabel", "περιγραφή, π.χ. Ετήσια συντήρηση", sumLabel.data, sizeof(sumLabel.data)); }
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
    const int src = kind == 0 ? pkg : kind == 1 ? svc : SumServiceId();
    if (kind != lastKind || src != lastSrc) {                  // the services are copied here; prices can be changed for this contract
        lastKind = kind; lastSrc = src; rows.clear();
        if (kind == 2) { Row r; r.id = SumServiceId(); r.label = "— (τελικό ποσό)"; rows.push_back(r); }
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
    else if (kind == 2) {
        ImGui::AlignTextToFramePadding(); CellText("Τελικό ποσό:"); ImGui::SameLine(110); ImGui::SetNextItemWidth(140); UiInputNumber("€##ctsum", rows[0].price.data, sizeof(rows[0].price.data));
        double p = 0; if (!rows[0].price.str().empty() && (!ParseMoney(rows[0].price.str(), p) || ToCents(p) < 0)) ok = false; total += ToCents(p);
    }
    else {
        // the contract's lines, on the list module; the check and the sums go over every line, not only the page
        std::vector<int> idx; for (int i = 0; i < (int)rows.size(); i++) idx.push_back(i);
        static const ListColDef cols[] = { LC("Υπηρεσία"), LC("Τιμή σύμβασης"), LC("Κόστος μας") };
        static ListView g;
        auto text = [&](const int& i, int c) -> std::string { // an input column is never empty (the list hides columns nobody filled in)
            const std::string v = c == 0 ? rows[i].label : c == 1 ? rows[i].price.str() : rows[i].cost.str(); return v.empty() ? std::string("–") : v; };
        auto cell = [&](const int& i, int c) {
            ImGui::PushID(i);
            if (c == 0) CellText(rows[i].label.c_str());
            else if (c == 1) { ImGui::SetNextItemWidth(115); UiInputNumber("##p", rows[i].price.data, sizeof(rows[i].price.data)); }
            else { ImGui::SetNextItemWidth(115); UiInputNumber("##c", rows[i].cost.data, sizeof(rows[i].cost.data)); }
            ImGui::PopID(); };
        DrawMiniList("contract_new_lines", g, cols, 3, idx, text, cell, [](const int&) {});
        for (auto& r : rows) {
            double p = 0, q = 0;
            if (!ParseMoney(r.price.str(), p) || ToCents(p) < 0) ok = false;
            if (!r.cost.str().empty() && (!ParseMoney(r.cost.str(), q) || ToCents(q) < 0)) ok = false;
            total += ToCents(p); cost += ToCents(q);
        }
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
        DataConn::Contract c; c.user_id = client; c.source_type = kind == 0 ? "package" : "service"; c.source_id = src;
        if (kind == 2) c.label = VTrim(sumLabel.str()).empty() ? std::string("Σύμβαση") : VTrim(sumLabel.str()); c.start_date = start; c.installments = n; c.months = months; if (ownDates) c.dates = dates; c.notes = notes.str(); c.partner_id = partner;
        std::vector<DataConn::ContractItem> items;
        for (auto& r : rows) { DataConn::ContractItem it; it.service_id = r.id; it.label = r.label; ParseMoney(r.price.str(), it.amount); if (!r.cost.str().empty()) ParseMoney(r.cost.str(), it.cost); items.push_back(it); }
        if (kind == 0) for (auto& mp : g_app.conn->getMasterServices()) if (mp.id == pkg) c.label = mp.label;
        std::vector<FieldDiff> d = { {"Πελάτης", "-", g_app.userName(client)}, {"Σύμβαση", "-", c.label.empty() ? items.front().label : c.label}, {"Έναρξη", "-", DateGr(start)},
                                     {"Τιμή σύμβασης", "-", Eur(FromCents(total))}, {"Διάρκεια", "-", std::to_string(months) + " μήνες"}, {"Δόσεις", "-", std::to_string(n)} };
        RequestConfirm("Νέα σύμβαση", d, [c, items]() {
            int id = g_app.conn->addContract(c, items);
            if (id > 0) { OpenContractView(id); msg.clear(); rows.clear(); lastSrc = -2; pkg = svc = -1; notes.set(""); sumLabel.set(""); g_app.reloadAll(); }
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