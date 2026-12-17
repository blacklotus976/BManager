// Αποθήκη: store items, purchases, an item's card.
#include "Validate.h"
#include "Ui.h"
// a store item picked from a searchable popup; returns true when one was chosen
#if 0   // (the first version: the first 40 only, no pages)
bool PickStoreItemOld(const char* id, DataConn::ServiceItem& out) {
    bool picked = false;
    ImGui::PushID(id);
    if (ImGui::Button("+ Προϊόν αποθήκης")) ImGui::OpenPopup("pickitem");
    if (ImGui::BeginPopup("pickitem")) {
        static char q[96] = "";
        if (ImGui::IsWindowAppearing()) { q[0] = 0; ImGui::SetKeyboardFocusHere(); }
        ImGui::SetNextItemWidth(320); UiInputTextWithHint("##q", "προϊόν, ΚΩΔ, προμηθευτής…", q, sizeof q);
        ImGui::BeginChild("##items", ImVec2(320, 220));
        for (auto& it : g_app.conn->pageStoreItems(q, 0, 40)) {
            ImGui::PushID(it.id);
            std::string lb = it.name + (it.code.empty() ? "" : "  ·  " + it.code);
            if (ImGui::Selectable(lb.c_str())) { out.item_id = it.id; out.name = it.name; out.code = it.code; out.qty = 1.0; out.unit_cost = it.suggested_cost; picked = true; ImGui::CloseCurrentPopup(); }
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return picked;
}

#endif
// a store item for a list: searched by the item's own details (name, code, notes, supplier) and paged, never all at once
bool PickStoreItem(const char* id, DataConn::ServiceItem& out) {
    bool picked = false;
    ImGui::PushID(id);
    if (ImGui::Button("+ Προϊόν αποθήκης")) ImGui::OpenPopup("pickitem");
    if (ImGui::BeginPopup("pickitem")) {
        static char q[96] = ""; static int page = 0; static std::string lastQ;
        constexpr int kPer = 8;
        if (ImGui::IsWindowAppearing()) { q[0] = 0; page = 0; ImGui::SetKeyboardFocusHere(); }
        ImGui::SetNextItemWidth(380); UiInputTextWithHint("##q", "αναζήτηση προϊόντος: όνομα, ΚΩΔ, σημειώσεις, προμηθευτής…", q, sizeof q);
        const std::string qs = q; if (qs != lastQ) { page = 0; lastQ = qs; }
        static Cached<int> cc; const int total = cc.get(qs, [&] { return g_app.conn->countStoreItems(qs); });
        const int pages = std::max(1, (total + kPer - 1) / kPer); if (page >= pages) page = pages - 1;
        static Cached<std::vector<DataConn::StoreItem>> rc;
        const auto& res = rc.get(qs + "|" + std::to_string(page), [&] { return g_app.conn->pageStoreItems(qs, page * kPer, kPer); });
        ImGui::TextDisabled("%s", total == 0 ? "Κανένα δεν ταιριάζει" : (std::to_string(total) + " προϊόντα").c_str());
        ImGui::BeginChild("##items", ImVec2(380, ImGui::GetTextLineHeightWithSpacing() * 2.1f * kPer));
        for (auto& it : res) {
            ImGui::PushID(it.id);
            char sub[160]; std::snprintf(sub, sizeof sub, "%s%sαπόθεμα %.2f%s", it.code.c_str(), it.code.empty() ? "" : " · ", it.stock, it.low() ? " (χαμηλό)" : "");
            if (ImGui::Selectable("##it", false, 0, ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 2.0f))) { out.item_id = it.id; out.name = it.name; out.code = it.code; out.qty = 1.0; out.unit_cost = it.suggested_cost; picked = true; ImGui::CloseCurrentPopup(); }
            ImGui::SameLine(8); ImGui::BeginGroup(); CellText(it.name.c_str()); ImGui::TextDisabled("%s", sub); ImGui::EndGroup();
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::BeginDisabled(page <= 0); if (ImGui::ArrowButton("##iprev", ImGuiDir_Left)) page--; ImGui::EndDisabled();
        ImGui::SameLine(); ImGui::Text("Σελίδα %d / %d", page + 1, pages);
        ImGui::SameLine(); ImGui::BeginDisabled(page + 1 >= pages); if (ImGui::ArrowButton("##inext", ImGuiDir_Right)) page++; ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return picked;
}

// editable quantities for a list of items (used by the service form and the charge dialog)
void DrawItemQtyList(std::vector<DataConn::ServiceItem>& items, bool removable) {
    int drop = -1;
    for (size_t i = 0; i < items.size(); i++) {
        ImGui::PushID((int)i);
        ImGui::SetNextItemWidth(110); ImGui::InputDouble("##qty", &items[i].qty, 0, 0, "%.2f");
        if (items[i].qty < 0) items[i].qty = 0;
        ImGui::SameLine(); ImGui::AlignTextToFramePadding(); CellText((items[i].name + (items[i].code.empty() ? "" : "  (" + items[i].code + ")")).c_str());
        if (items[i].unit_cost > 0.005) { ImGui::SameLine(); ImGui::TextDisabled("· %s / τεμ. = %s (ενδεικτικά, δεν χρεώνεται)", Eur(items[i].unit_cost).c_str(), Eur(RoundMoney(items[i].unit_cost * items[i].qty)).c_str()); }
        if (removable) { ImGui::SameLine(); if (ImGui::SmallButton("x")) drop = (int)i; }
        ImGui::PopID();
    }
    if (drop >= 0) items.erase(items.begin() + drop);
}
static int g_storeCardId = -1;          // the item card window, -1 = closed
static int g_storeEditId = -2;          // item form: -2 closed, -1 new, >0 edit
static int g_storeBuyId = -1;           // purchase popup for this item
void OpenStoreCard(int id) { g_storeCardId = id; GoToPage(PAGE_STORAGE); }
static bool g_storeDirty = false;       // something saved: the list reads again

static void DrawStoreItemForm() {
    static int loadedFor = -3; static TextBuf name, code, notes; static double cost = 0.0, minStock = 0.0; static std::vector<int> partners; 
    static std::string err;
    if (g_storeEditId == -2) { loadedFor = -3; return; }
    if (loadedFor != g_storeEditId) {
        loadedFor = g_storeEditId; err.clear();
        DataConn::StoreItem it = g_storeEditId > 0 ? g_app.conn->getStoreItem(g_storeEditId) : DataConn::StoreItem{};
        name.set(it.name); code.set(it.code); notes.set(it.notes); cost = it.suggested_cost; minStock = it.min_stock; partners = it.partner_ids;
        if (partners.size() > 1) partners.resize(1);      // one supplier at most
        ImGui::OpenPopup("Προϊόν αποθήκης");
    }
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
    bool open = true;
    if (BeginModalFit("Προϊόν αποθήκης", &open, ImGuiWindowFlags_None)) {
        UiInputText("Προϊόν", name.data, sizeof(name.data));
        UiInputTextWithHint("ΚΩΔ", "κωδικός (προαιρετικά)", code.data, sizeof(code.data));
        InputMoney("Προτεινόμενο κόστος ανά τεμάχιο (€)", &cost);
        ImGui::SetNextItemWidth(120);
        ImGui::InputDouble("Όριο ειδοποίησης (τεμάχια)", &minStock, 0.0, 0.0, "%.2f");
        if (minStock < 0) minStock = 0;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Όταν το απόθεμα πέσει κάτω από αυτό, η αρχική σελίδα το δείχνει στην καρτέλα «Αποθήκη».\n0 = καμία ειδοποίηση.");
        ImGui::SameLine(); ImGui::TextDisabled(minStock > 0 ? "ειδοποίηση κάτω από %s" : "χωρίς ειδοποίηση", QtyStr(minStock).c_str());
        UiInputTextMultiline("Σημειώσεις", notes.data, sizeof(notes.data), ImVec2(0, 50));
        ImGui::Spacing(); ImGui::TextDisabled("Προμηθευτής: κανένας ή ένας συνεργάτης (από αυτόν αγοράζουμε, χωρίς κέρδος για εμάς)");
        {   int sup = partners.empty() ? -1 : partners.front();
            if (PickPartner("storepartner", sup, 300.0f)) partners = sup > 0 ? std::vector<int>{ sup } : std::vector<int>{};
            if (!partners.empty()) { ImGui::SameLine(); if (ImGui::SmallButton("χωρίς προμηθευτή")) partners.clear(); } }
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", err.c_str());
        ImGui::Spacing();
        ImGui::BeginDisabled(name.str().find_first_not_of(" ") == std::string::npos);
        if (FormButton("Αποθήκευση", ImVec2(150, 0))) {
            DataConn::StoreItem it; it.id = g_storeEditId; it.name = name.str(); it.code = code.str(); it.notes = notes.str(); it.suggested_cost = cost; it.min_stock = minStock; it.partner_ids = partners;
            if (g_app.conn->saveStoreItem(it) > 0) { g_storeDirty = true; g_storeEditId = -2; ImGui::CloseCurrentPopup(); }
            else err = g_app.conn->takeLastError();
        }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_storeEditId = -2; ImGui::CloseCurrentPopup(); }
        if (g_storeEditId > 0) {
            const int id = g_storeEditId;
            DeleteButtonBottomRight("Διαγραφή προϊόντος", "Προϊόν", name.str(), nullptr, [id]() -> std::string {
                if (!g_app.conn->removeStoreItem(id)) return g_app.conn->takeLastError();
                g_storeDirty = true; return ""; }, [] { g_storeEditId = -2; });
        }
        ImGui::EndPopup();
    }
    if (!open) g_storeEditId = -2;
}

void DrawStorePurchase() {
    static int loadedFor = -1; static double qty = 1.0, unit = 0.0, total = 0.0; static bool totalManual = false;
    static int partner = -1; static bool paidNow = false; static int docType = 0, method = 0; static TextBuf docNo, notes;
    static std::string date, docDate, err; static DataConn::StoreItem it;
    if (g_storeBuyId <= 0) { loadedFor = -1; return; }
    if (loadedFor != g_storeBuyId) {
        loadedFor = g_storeBuyId; it = g_app.conn->getStoreItem(g_storeBuyId);
        qty = 1.0; unit = it.suggested_cost; total = unit; totalManual = false;
        partner = it.partner_ids.empty() ? -1 : it.partner_ids.front(); paidNow = false; docType = 0; method = 0;
        docNo.set(""); notes.set(""); date = CurrentDateString(); docDate = date; err.clear();
        ImGui::OpenPopup("Προσθήκη αποθέματος");
    }
    ImGui::SetNextWindowSize(ImVec2(560, 0), ImGuiCond_Appearing);
    bool open = true;
    if (BeginModalFit("Προσθήκη αποθέματος", &open, ImGuiWindowFlags_None)) {
        ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.35f, 1), "%s", it.name.c_str());
        if (!it.code.empty()) { ImGui::SameLine(); ImGui::TextDisabled("ΚΩΔ %s", it.code.c_str()); }
        ImGui::TextDisabled("Απόθεμα τώρα: %s", QtyStr(it.stock).c_str());
        ImGui::Separator();
        ImGui::SetNextItemWidth(140);
        if (ImGui::InputDouble("Πόσα τεμάχια;", &qty, 1.0, 10.0, "%.2f")) { if (qty < 0) qty = 0; }
        InputMoney("Τιμή ανά τεμάχιο (€)", &unit);
        if (!totalManual) total = RoundMoney(qty * unit);
        if (InputMoney("Σύνολο (€) = τιμή × τεμάχια, αλλάζει", &total)) totalManual = true;
        if (totalManual) { ImGui::SameLine(); if (ImGui::SmallButton("από τον υπολογισμό")) totalManual = false; }
        ImGui::TextColored(kColOut, "Κόστος για εμάς: %s", Eur(-total).c_str());
        ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία:"); ImGui::SameLine(); DatePicker("storebuydate", date, ImVec2(0, 1));
        ImGui::Spacing(); ImGui::TextDisabled("Προμηθευτής: το ποσό είναι σκέτο κόστος προς αυτόν (χωρίς κέρδος για εμάς): το πληρώνουμε τώρα ή του το χρωστάμε.");
        PickPartner("storebuypartner", partner, 320.0f);
        if (partner > 0) {
            ImGui::Checkbox("Το πληρώνουμε τώρα", &paidNow);
            if (paidNow) {
                static const char* kDoc[3] = { "Χωρίς παραστατικό", "Τιμολόγιο", "Απόδειξη" };
                ImGui::SetNextItemWidth(220); ImGui::Combo("Παραστατικό συνεργάτη", &docType, kDoc, 3);
                ImGui::SetNextItemWidth(220); ImGui::Combo("Τρόπος πληρωμής", &method, kReceiptMethodNames, IM_ARRAYSIZE(kReceiptMethodNames));
                if (docType > 0) {
                    ImGui::SetNextItemWidth(200); UiInputTextWithHint("##sbdocno", "Αριθμός παραστατικού", docNo.data, sizeof(docNo.data));
                    ImGui::SameLine(); ImGui::AlignTextToFramePadding(); CellText("Ημ/νία:"); ImGui::SameLine(); DatePicker("storebuydocdate", docDate, ImVec2(0, 1));
                }
            } else ImGui::TextColored(kColOwed, "Μένει οφειλή μας προς τον συνεργάτη: %s, μέχρι να πληρωθεί.", Eur(total).c_str());
        }
        UiInputTextWithHint("##sbnotes", "σημειώσεις (προαιρετικά)", notes.data, sizeof(notes.data));
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", err.c_str());
        ImGui::Spacing();
        ImGui::BeginDisabled(qty <= 0.0 || date.size() != 10);
        if (FormButton("Καταχώριση", ImVec2(160, 0))) {
            const std::string dt = docType == 1 ? "invoice" : docType == 2 ? "receipt" : "";
            if (g_app.conn->addStorePurchase(it.id, qty, unit, total, partner, date, notes.str(), partner > 0 && paidNow, kReceiptMethodCodes[method],
                                             partner > 0 && paidNow ? dt : std::string(), docNo.str(), docDate) > 0) { g_storeDirty = true; g_storeBuyId = -1; ImGui::CloseCurrentPopup(); }
            else err = g_app.conn->takeLastError();
        }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_storeBuyId = -1; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    if (!open) g_storeBuyId = -1;
}
// A product's card: its figures, then what it went into (services) and where it came from (suppliers). Today's ties
// first, as one table or one table per service / supplier; then the old ties, one table each. Tables come one at a
// time: «Δείξε περισσότερα» adds the next.
static void DrawStoreCard() {
    if (g_storeCardId <= 0) return;
    struct CardData { DataConn::StoreItem it; std::vector<DataConn::StoreMove> moves; std::vector<DataConn::StoreMonth> months;
                      std::vector<DataConn::StoreLink> svcs, parts; };
    static Cached<CardData> cc;
    const CardData& d = cc.get(std::to_string(g_storeCardId), [] { CardData r; r.it = g_app.conn->getStoreItem(g_storeCardId);
        if (r.it.id > 0) { r.moves = g_app.conn->getStoreMoves(r.it.id, 1000000); r.months = g_app.conn->storeMonths(r.it.id);
                           r.svcs = g_app.conn->storeItemLinks(r.it.id, true); r.parts = g_app.conn->storeItemLinks(r.it.id, false); }
        return r; });
    const auto& it = d.it;
    if (it.id <= 0) { g_storeCardId = -1; return; }
    // what is shown, per card: one table or one per service / supplier; how many tables are loaded in each list
    static int forId = -1; static bool svcSplit = false, partSplit = false; static int nSvcCur = 1, nSvcOld = 1, nPartCur = 1, nPartOld = 1;
    if (forId != it.id) { forId = it.id; svcSplit = partSplit = false; nSvcCur = nSvcOld = nPartCur = nPartOld = 1; }
    bool open = true;
    ImGui::SetNextWindowSize(ImVec2(860, 700), ImGuiCond_FirstUseEver);
    std::string title = "Καρτέλα προϊόντος: " + it.name + "###storecard";
    if (ImGui::Begin(title.c_str(), &open)) {
        const ImVec4 head(0.85f, 0.90f, 1.0f, 1), gold(0.95f, 0.80f, 0.35f, 1);
        ImGui::SetWindowFontScale(1.25f); ImGui::TextColored(gold, "%s", it.name.c_str()); ImGui::SetWindowFontScale(1.0f);
        if (!it.code.empty()) { ImGui::SameLine(); ImGui::TextDisabled("ΚΩΔ %s", it.code.c_str()); }
        if (!it.active) {
            ImGui::SameLine(); ImGui::TextColored(kColOut, "(παλιό προϊόν: διαγραμμένο)");
            ImGui::SameLine(); if (ImGui::SmallButton("Επαναφορά")) { if (g_app.conn->restoreStoreItem(it.id)) g_storeDirty = true; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Το προϊόν ξαναμπαίνει στα τρέχοντα, με όλο το ιστορικό του");
        }
        // ---- one table of moves (uses or purchases)
        auto movesTable = [&](const char* id, bool uses, auto&& keep, bool showWho) {
            std::vector<const DataConn::StoreMove*> rows;
            for (auto& m : d.moves) if ((m.kind == "use") == uses && keep(m)) rows.push_back(&m);
            if (rows.empty()) { ImGui::TextDisabled(uses ? "Καμία χρήση." : "Καμία αγορά."); return; }
            const float h = std::min(220.0f, ImGui::GetFrameHeight() * 1.15f * (float)(rows.size() + 1) + 8.0f);
            const int nc = uses ? (showWho ? 4 : 3) : (showWho ? 5 : 4);
            static std::map<std::string, ListView> grids;
            ListView& gs = grids[std::string(id) + "|" + std::to_string(it.id)];
            static const ListColDef useCols[] = { LC("Ημ/νία"), LC("Υπηρεσία"), LC("Πελάτης"), LC("Ποσότητα"), LC("Ανά τεμάχιο"), LC("Σύνολο") };
            static const ListColDef buyCols[] = { LC("Ημ/νία"), LC("Προμηθευτής"), LC("Πελάτης"), LC("Ποσότητα"), LC("Ανά τεμάχιο"), LC("Σύνολο") };
            using SM = const DataConn::StoreMove*;
            auto text = [uses, showWho](const SM& m, int c) -> std::string { switch (c) {
                case 0: return DateGr(m->date); case 1: return showWho ? (uses ? m->service : m->partner) : std::string();
                case 2: return uses && m->user_id > 0 ? m->client : std::string(); case 3: return QtyStr(m->qty);
                case 4: return !uses && m->unit_cost > 0.005 ? Eur(m->unit_cost) : std::string(); case 5: return uses ? std::string() : Eur(-m->total); default: return ""; } };
            gs.pager.pageSize = std::max(gs.pager.pageSize, 8);
            DrawMiniList(uses ? "store_uses" : "store_buys", gs, uses ? useCols : buyCols, 6, rows, text,
                [&](const SM& m, int c) {
                    if (c == 2 && m->user_id > 0) { if (LinkCell(m->client)) OpenUserProfile(m->user_id); }
                    else if (c == 5) CostCell(m->total);
                    else { const std::string t = text(m, c); if (t.empty()) ImGui::TextDisabled("—"); else CellText(t.c_str()); } },
                [](const SM&) {});
            double sumQ = 0, sumM = 0; for (auto* m : rows) { sumQ += m->qty; sumM += m->total; }
            ImGui::TextDisabled(uses ? "%d χρήσεις · %s τεμάχια" : "%d αγορές · %s τεμάχια", (int)rows.size(), QtyStr(sumQ).c_str());
            if (!uses) { ImGui::SameLine(); ImGui::TextColored(kColOut, "%s", Eur(-sumM).c_str()); }
        };
        // ---- one list of ties (services or suppliers): today's, then the old ones; tables one at a time
        auto tiesSection = [&](const char* heading, bool uses, const std::vector<DataConn::StoreLink>& links, bool& split, int& nCur, int& nOld) {
            ImGui::Spacing(); SectionTitle(heading); ImGui::PushID(heading);
            std::vector<const DataConn::StoreLink*> cur, old;
            for (auto& l : links) (l.current ? cur : old).push_back(&l);
            const bool orphans = std::any_of(d.moves.begin(), d.moves.end(), [&](const DataConn::StoreMove& m) { return (m.kind == "use") == uses && (uses ? m.service_id : m.partner_id) <= 0; });
            if (links.empty() && !orphans) { ImGui::TextDisabled(uses ? "Καμία υπηρεσία δεν το χρησιμοποιεί ακόμα (ορίζεται στην υπηρεσία)." : "Κανένας προμηθευτής ακόμα."); ImGui::PopID(); return; }
            // two states: today's ties together in one table, or one table each
            const ImVec4 on(0.26f, 0.48f, 0.78f, 1), offc = ImGui::GetStyleColorVec4(ImGuiCol_Button);
            for (int k = 0; k < 2; k++) {
                ImGui::PushStyleColor(ImGuiCol_Button, (k == 1) == split ? on : offc);
                if (ImGui::SmallButton(k == 0 ? (uses ? "Ένας πίνακας για όλες τις τρέχουσες υπηρεσίες" : "Ένας πίνακας για όλους τους τρέχοντες προμηθευτές")
                                              : (uses ? "Ένας πίνακας ανά υπηρεσία" : "Ένας πίνακας ανά προμηθευτή"))) { split = k == 1; nCur = 1; }
                ImGui::PopStyleColor(); if (k == 0) ImGui::SameLine();
            }
            auto header = [&](const DataConn::StoreLink& l) {
                if (uses) { if (LinkCell(l.name)) OpenServiceDetail(l.id); } else { if (LinkCell(l.name)) OpenPartnerProfile(l.id); }
                ImGui::SameLine();
                std::string t = l.current ? (uses ? "σήμερα: " + QtyStr(l.qtyPerUse) + " ανά χρέωση · " : std::string("τρέχων προμηθευτής · ")) : std::string("παλιά σύνδεση · ");
                t += std::to_string(l.moves) + (uses ? " χρήσεις · " : " αγορές · ") + QtyStr(l.qty) + " τεμάχια";
                if (!uses && l.money > 0.005) t += " · " + Eur(-l.money);
                if (!l.last.empty()) t += " · τελευταία " + DateGr(l.last);
                ImGui::TextDisabled("%s", t.c_str()); };
            if (cur.empty()) ImGui::TextDisabled(uses ? "Καμία υπηρεσία δεν το χρησιμοποιεί σήμερα." : "Κανένας τρέχων προμηθευτής.");
            else if (!split) {
                std::set<int> ids; std::string names; for (auto* l : cur) { ids.insert(l->id); names += (names.empty() ? "" : ", ") + l->name; }
                ImGui::TextDisabled("%s", names.c_str());
                movesTable("##all", uses, [&](const DataConn::StoreMove& m) { return ids.count(uses ? m.service_id : m.partner_id) > 0; }, true);
            } else {
                const int n = std::min(nCur, (int)cur.size());
                for (int i = 0; i < n; i++) {
                    ImGui::PushID(cur[i]->id); header(*cur[i]);
                    movesTable("##one", uses, [&](const DataConn::StoreMove& m) { return (uses ? m.service_id : m.partner_id) == cur[i]->id; }, false);
                    ImGui::PopID(); ImGui::Spacing();
                }
                if (n < (int)cur.size()) { if (ImGui::Button(("Δείξε περισσότερα (" + std::to_string(cur.size() - n) + " ακόμα)##cur").c_str())) nCur++; }
            }
            // the old ties: one table each, one more at a time (moves with no service / supplier at the end)
            const int nOldAll = (int)old.size() + (orphans ? 1 : 0);
            if (nOldAll > 0) {
                ImGui::Spacing();
                ImGui::TextColored(head, uses ? "Παλιές υπηρεσίες (%d)" : "Παλιοί προμηθευτές (%d)", nOldAll);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip(uses ? "Υπηρεσίες που το χρησιμοποίησαν στο παρελθόν αλλά δεν είναι πια συνδεδεμένες" : "Προμηθευτές από τους οποίους αγοράστηκε στο παρελθόν");
                const int n = std::min(nOld, nOldAll);
                for (int i = 0; i < n; i++) {
                    if (i < (int)old.size()) {
                        ImGui::PushID(old[i]->id); header(*old[i]);
                        movesTable("##old", uses, [&](const DataConn::StoreMove& m) { return (uses ? m.service_id : m.partner_id) == old[i]->id; }, false);
                        ImGui::PopID();
                    } else {
                        ImGui::TextDisabled(uses ? "Χωρίς υπηρεσία" : "Χωρίς προμηθευτή");
                        movesTable("##none", uses, [&](const DataConn::StoreMove& m) { return (uses ? m.service_id : m.partner_id) <= 0; }, false);
                    }
                    ImGui::Spacing();
                }
                if (n < nOldAll) { if (ImGui::Button(("Δείξε περισσότερα (" + std::to_string(nOldAll - n) + " ακόμα)##old").c_str())) nOld++; }
            }
            ImGui::PopID(); };
        // ---- the card in tabs, like the clients, services and partners
        auto supName = it.partner_ids.empty() ? std::string("—") : g_app.conn->getPartner(it.partner_ids.front()).name;
        if (ImGui::BeginTabBar("##storetabs")) {
            if (ImGui::BeginTabItem("Επισκόπηση")) {
                ImGui::BeginChild("cardbody", ImVec2(0, 0), ImGuiChildFlags_None);
                DrawDetailsBox("storedet", "Στοιχεία προϊόντος", {
                    { "Προϊόν", it.name }, { "ΚΩΔ", it.code }, { "Προμηθευτής", supName },
                    { "Προτεινόμενη τιμή / τεμάχιο", it.suggested_cost > 0.005 ? Eur(it.suggested_cost) : std::string() },
                    { "Όριο ειδοποίησης", it.min_stock > 0 ? QtyStr(it.min_stock) + " τεμάχια" : std::string("χωρίς") },
                    { "Σημειώσεις", it.notes } }, it.active ? std::function<void()>([id = it.id] { g_storeEditId = id; }) : std::function<void()>());
                ImGui::Spacing();
        // ---- the figures
        double usesN = 0; int nUse = 0, nIn = 0; for (auto& m : d.moves) { if (m.kind == "use") { nUse++; usesN += m.qty; } else nIn++; }
        const double avg = it.bought > 0 ? it.spent / it.bought : 0.0;
        if (ImGui::BeginTable("##figs", 4, ImGuiTableFlags_SizingStretchSame)) {
            auto tile = [&](const char* label, const std::string& v, ImVec4 col, const std::string& sub) {
                ImGui::TableNextColumn(); ImGui::TextDisabled("%s", label);
                ImGui::SetWindowFontScale(1.2f); ImGui::TextColored(col, "%s", v.c_str()); ImGui::SetWindowFontScale(1.0f);
                if (!sub.empty()) ImGui::TextDisabled("%s", sub.c_str()); };
            ImGui::TableNextRow();
            tile("Απόθεμα", QtyStr(it.stock), it.stock < 0 ? kColOut : it.low() ? kColOwed : ImVec4(0.6f, 0.9f, 0.6f, 1),
                 it.min_stock > 0 ? (std::string(it.low() ? "κάτω από το όριο " : "όριο ") + QtyStr(it.min_stock)) : std::string("χωρίς όριο ειδοποίησης"));
            tile("Αγοράστηκαν", QtyStr(it.bought), ImVec4(0.85f, 0.88f, 0.95f, 1), std::to_string(nIn) + (nIn == 1 ? " αγορά" : " αγορές"));
            tile("Χρησιμοποιήθηκαν", QtyStr(it.used), ImVec4(0.95f, 0.7f, 0.4f, 1), std::to_string(nUse) + (nUse == 1 ? " χρέωση" : " χρεώσεις"));
            tile("Κόστος αγορών", Eur(-it.spent), kColOut, avg > 0 ? "μέσο κόστος " + Eur(avg) + " / τεμάχιο" : std::string());
            ImGui::EndTable();
        }
                ImGui::TextDisabled("Τελευταία κίνηση: %s", it.last_move.empty() ? "—" : DateGr(it.last_move).c_str());
                if (it.active) {
                    ImGui::Spacing();
                    if (FormButton("+ Προσθήκη αποθέματος", ImVec2(240, 0))) g_storeBuyId = it.id;
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Πόσα τεμάχια, τιμή ανά τεμάχιο, σύνολο (αλλάζει): σκέτο κόστος προς τον προμηθευτή, πληρωμένο ή οφειλή");
                }
                ImGui::Spacing();
        {   int curN = 0, uses = 0; for (auto& l : d.svcs) if (l.current) curN++; for (auto& m : d.moves) if (m.kind == "use") uses++;
            ImGui::TextDisabled("Συνδέεται τώρα με:"); ImGui::SameLine();
            if (curN == 0) ImGui::TextDisabled("καμία υπηρεσία");
            bool first = true;
            for (auto& l : d.svcs) if (l.current) {
                if (!first) { ImGui::SameLine(0, 0); ImGui::TextDisabled(","); } ImGui::SameLine(); first = false;
                ImGui::PushID(l.id); if (LinkCell(l.name + (std::abs(l.qtyPerUse - 1.0) > 1e-9 ? " ×" + QtyStr(l.qtyPerUse) : std::string()))) OpenServiceDetail(l.id); ImGui::PopID();
            }
            ImGui::SameLine(0, 16);
            ImGui::TextColored(ImVec4(0.95f, 0.7f, 0.4f, 1), "· εφαρμόστηκε σε %d %s", uses, uses == 1 ? "χρέωση" : "χρεώσεις");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Όλες οι χρεώσεις που το χρησιμοποίησαν, από οποιαδήποτε υπηρεσία (και παλιές συνδέσεις)"); }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Αγορές")) {
                ImGui::BeginChild("cardbody", ImVec2(0, 0), ImGuiChildFlags_None);
                if (it.active && ImGui::Button("+ Προσθήκη αποθέματος##t")) g_storeBuyId = it.id;
                tiesSection("Προμηθευτές", false, d.parts, partSplit, nPartCur, nPartOld);
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Χρήσεις")) {
                ImGui::BeginChild("cardbody", ImVec2(0, 0), ImGuiChildFlags_None);
                ImGui::TextDisabled("Ποιες υπηρεσίες το χρησιμοποιούν ορίζεται στην υπηρεσία (μέρος της υπηρεσίας).");
                tiesSection("Υπηρεσίες που το χρησιμοποιούν", true, d.svcs, svcSplit, nSvcCur, nSvcOld);
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Στατιστικά")) {
                ImGui::BeginChild("cardbody", ImVec2(0, 0), ImGuiChildFlags_None);
                SectionTitle("Ανά μήνα");
        {
            static std::map<int, ListView> mg;
            static const ListColDef cols[] = { LC("Μήνας"), LC("Αγορές"), LC("Χρήση"), LC("Κόστος αγορών") };
            auto text = [](const auto& m, int c) -> std::string { switch (c) { case 0: return m.month.substr(5, 2) + "/" + m.month.substr(0, 4);
                case 1: return QtyStr(m.bought); case 2: return QtyStr(m.used); default: return Eur(m.spent); } };
            auto text_num_store_months = [&](const auto& m, int c) -> double { switch (c) { case 0: return std::nan("");
                case 1: return (double)(m.bought); case 2: return (double)(m.used); default: return std::nan(""); }  return std::nan(""); };
            mg[it.id].Numbers({ {1, LN_QTY, false}, {2, LN_QTY, false} });
            if (!d.months.empty()) DrawMiniListN("store_months", mg[it.id], cols, 4, d.months, text,
                [&](const auto& m, int c) { if (c == 3) CostCell(m.spent); else CellText(text(m, c).c_str()); }, [](const auto&) {}, text_num_store_months);
            if (d.months.empty()) ImGui::TextDisabled("Καμία κίνηση ακόμα.");
        }

                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
    if (!open) g_storeCardId = -1;
}

void DrawStorageScreen() {
    enum { ST_NAME, ST_CODE, ST_SUPP, ST_SUGG, ST_BOUGHT, ST_USED, ST_STOCK, ST_SPENT, ST_LAST, ST_ACT, ST_SVC, ST_COUNT };
    static const ListColDef cols[ST_COUNT] = {
        { "ΠΡΟΪΟΝ", ImGuiTableColumnFlags_WidthStretch, 2.5f, true },        { "ΚΩΔ", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "ΠΡΟΜΗΘΕΥΤΗΣ", ImGuiTableColumnFlags_WidthStretch, 2.0f, true },   { "ΠΡΟΤ. ΚΟΣΤΟΣ", ImGuiTableColumnFlags_WidthFixed, 115.0f, true },
        { "ΑΓΟΡΕΣ", ImGuiTableColumnFlags_WidthFixed, 85.0f, true },          { "ΧΡΗΣΗ", ImGuiTableColumnFlags_WidthFixed, 85.0f, true },
        { "ΑΠΟΘΕΜΑ", ImGuiTableColumnFlags_WidthFixed, 90.0f, true },         { "ΚΟΣΤΟΣ ΑΓΟΡΩΝ", ImGuiTableColumnFlags_WidthFixed, 125.0f, true },
        { "ΤΕΛ. ΚΙΝΗΣΗ", ImGuiTableColumnFlags_WidthFixed, 105.0f, true },     { "ΕΝΕΡΓΕΙΕΣ", ImGuiTableColumnFlags_WidthFixed, 240.0f, false },
        { "ΥΠΗΡΕΣΙΕΣ", ImGuiTableColumnFlags_WidthStretch, 2.0f, true } };
    using SI = DataConn::StoreItem;
    auto textOf = [](const SI& v, int c) -> std::string { switch (c) {
        case ST_NAME: return v.name; case ST_CODE: return v.code; case ST_SUPP: return v.partners; case ST_SVC: return v.services;
        case ST_SUGG: return v.suggested_cost > 0.005 ? Eur(v.suggested_cost) : std::string();
        case ST_BOUGHT: return QtyStr(v.bought); case ST_USED: return QtyStr(v.used); case ST_STOCK: return QtyStr(v.stock);
        case ST_SPENT: return v.spent > 0.005 ? Eur(-v.spent) : std::string(); case ST_LAST: return v.last_move.empty() ? std::string() : DateGr(v.last_move);
        default: return ""; } };
    static ListModel<SI> m;
    m.Init(ST_COUNT, {{ST_NAME, true}}, 50);
    { static bool once = false; if (!once) { once = true; m.g.order = { ST_NAME, ST_CODE, ST_SUPP, ST_SVC, ST_SUGG, ST_BOUGHT, ST_USED, ST_STOCK, ST_SPENT, ST_LAST, ST_ACT }; } }
    // two lists: today's products (with 0 in stock too), and the old ones that were deleted
    static bool showOld = false;
    {   static Cached<int> oldN; const int nOld = oldN.get("", [] { return g_app.conn->countStoreItems("", false, true); });
        const ImVec4 on(0.26f, 0.48f, 0.78f, 1), offc = ImGui::GetStyleColorVec4(ImGuiCol_Button);
        ImGui::PushStyleColor(ImGuiCol_Button, !showOld ? on : offc); if (ImGui::Button("Τρέχοντα προϊόντα")) showOld = false; ImGui::PopStyleColor();
        ImGui::SameLine(0, 0);
        ImGui::PushStyleColor(ImGuiCol_Button, showOld ? on : offc); if (ImGui::Button(("Παλιά προϊόντα (" + std::to_string(nOld) + ")###oldprod").c_str())) showOld = true; ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Όσα διαγράφηκαν: μένουν με όλο το ιστορικό τους και μπορούν να επανέλθουν"); }
    if (showOld) {
        ImGui::SameLine(); ImGui::TextDisabled("· κλικ σε γραμμή: η καρτέλα του προϊόντος");
        static Pager op; op.pageSize = 50;
        struct OldPg { std::vector<SI> rows; int count = 0; };
        static Cached<OldPg> oc;
        const OldPg& o = oc.get(std::to_string(g_app.conn->dataVersion()), [&] { OldPg r; r.count = g_app.conn->countStoreItems("", false, true); r.rows = g_app.conn->pageStoreItems("", 0, 1000000, false, true); return r; });
        op.total = o.count;
        ImGui::Separator();
        float ph = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y * 3.0f;
        if (o.rows.empty()) ImGui::TextDisabled("Κανένα παλιό προϊόν.");
        else {
            static ListView og;
            static const ListColDef cols[] = { LC("ΠΡΟΪΟΝ"), LC("ΚΩΔ"), LC("ΑΓΟΡΕΣ"), LC("ΧΡΗΣΗ"), LC("ΑΠΟΘΕΜΑ"), LCA };
            auto text = [](const DataConn::StoreItem& it, int c) -> std::string { switch (c) { case 0: return it.name; case 1: return it.code; case 2: return QtyStr(it.bought);
                case 3: return QtyStr(it.used); case 4: return QtyStr(it.stock); default: return ""; } };
            auto text_num_store_old = [&](const DataConn::StoreItem& it, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return (double)(it.bought);
                case 3: return (double)(it.used); case 4: return (double)(it.stock); default: return std::nan(""); }  return std::nan(""); };
            og.Numbers({ {2, LN_QTY, false}, {3, LN_QTY, false}, {4, LN_QTY, false} });
            DrawMiniListN("store_old", og, cols, 6, o.rows, text,
                [&](const DataConn::StoreItem& it, int c) {
                    if (c == 0) { ImGui::TextDisabled("%s", it.name.c_str()); UI_NOTE(it.name.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax()); }
                    else if (c == 5) { if (ImGui::SmallButton("Επαναφορά")) { if (g_app.conn->restoreStoreItem(it.id)) g_storeDirty = true; } }
                    else CellText(text(it, c).c_str()); },
                [](const DataConn::StoreItem& it) { g_storeCardId = it.id; }, text_num_store_old);
        }
        DrawStoreItemForm(); DrawStorePurchase(); DrawStoreCard();
        return;
    }
    ImGui::SameLine(0, 20);
    if (ImGui::Button("+ Νέο προϊόν")) g_storeEditId = -1;
    ImGui::SameLine(); m.g.DrawClearFilters();
    // the store is small: read it whole, sort it by the list's keys, hand out the page
    auto fetch = [](const SortSpec& keys, int off, int lim) {
        auto all = g_app.conn->pageStoreItems("", 0, 1000000);
        auto num = [](const SI& v, int c) -> double { switch (c) { case ST_SUGG: return v.suggested_cost; case ST_BOUGHT: return v.bought; case ST_USED: return v.used;
                                                                  case ST_STOCK: return v.stock; case ST_SPENT: return -v.spent; default: return 0.0; } };
        std::stable_sort(all.begin(), all.end(), [&](const SI& x, const SI& y) {
            for (auto& [c, asc] : keys) {
                int r = 0;
                if (c == ST_SUGG || c == ST_BOUGHT || c == ST_USED || c == ST_STOCK || c == ST_SPENT) { double a = num(x, c), b = num(y, c); r = a < b ? -1 : a > b ? 1 : 0; }
                else {
                    const std::string a = c == ST_CODE ? x.code : c == ST_SUPP ? x.partners : c == ST_SVC ? FoldGreek(x.services) : c == ST_LAST ? x.last_move : FoldGreek(x.name);
                    const std::string b = c == ST_CODE ? y.code : c == ST_SUPP ? y.partners : c == ST_SVC ? FoldGreek(y.services) : c == ST_LAST ? y.last_move : FoldGreek(y.name);
                    r = a < b ? -1 : a > b ? 1 : 0;
                }
                if (r) return asc ? r < 0 : r > 0;
            }
            return false; });
        std::vector<SI> page;
        for (int i = off; i < (int)all.size() && i < off + lim; i++) page.push_back(all[i]);
        return page; };
    const auto& pg = m.LoadT("store", fetch, [] { return g_app.conn->countStoreItems(""); }, textOf, ST_COUNT);
    ImGui::Separator();
    float pagerH = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y * 3.0f;
    m.g.Numbers({ {ST_BOUGHT, LN_QTY, false}, {ST_USED, LN_QTY, false}, {ST_STOCK, LN_QTY, false}, {ST_SPENT, LN_MONEY, false} });
    m.numOf = [](const SI& v, int c) -> double { return c == ST_BOUGHT ? v.bought : c == ST_USED ? v.used : c == ST_STOCK ? v.stock : c == ST_SPENT ? v.spent : std::nan(""); };
    m.dbTotals = [] { const auto v = g_app.conn->sumStoreItems("", false, false); return v.size() < 4 ? std::vector<double>{} : ListDbSums({ {ST_BOUGHT, v[0]}, {ST_USED, v[1]}, {ST_STOCK, v[2]}, {ST_SPENT, v[3]} }); };
    if (m.g.Begin("store", "storetable", cols, ST_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                                                  ImGuiTableFlags_Resizable | ImGuiTableFlags_Hideable, ImVec2(0, -pagerH))) {
        auto P = [&](int c) { return m.g.Pos(c); };
        {   // the empty first row: a new product written straight into the list, its supplier picked from the partners (or none)
            static long long ver = -1; static std::vector<Partner> parts; static std::vector<std::string> names;
            if (ver != (long long)g_app.conn->dataVersion()) { ver = (long long)g_app.conn->dataVersion(); parts = g_app.conn->pagePartners("", true, SortSpec{}, 0, 1000000);
                names = { "— κανένας —" }; for (auto& pp : parts) names.push_back(pp.name); }
            using F = ListView::AddField; std::vector<F> f(4);
            f[0].col = ST_NAME; f[0].required = ListView::Always(); f[0].how = "Το όνομα του προϊόντος (μοναδικό).";
            f[0].check = [](const std::string& t) {
                for (auto& x : g_app.conn->pageStoreItems("", 0, 1000000)) if (FoldGreek(x.name) == FoldGreek(VTrim(t))) return std::string("Υπάρχει ήδη προϊόν «") + x.name + "».";
                return CheckLength(t, 120); };
            f[1].col = ST_CODE; f[1].check = [](const std::string& t) { return CheckLength(t, 40); };
            f[2].col = ST_SUPP; f[2].choices = names; f[2].def = names.front();
            f[3].col = ST_SUGG; f[3].check = CheckMoneyNonNeg; f[3].number = true; f[3].hint = "τιμή / τεμάχιο";
            m.g.AddRow(f, [](const ListView::AddVals& v, std::string& err) {
                auto get = [&](int c) { auto i = v.find(c); return i == v.end() ? std::string() : i->second; };
                DataConn::StoreItem it; it.name = VTrim(get(ST_NAME)); it.code = VTrim(get(ST_CODE));
                std::string c = get(ST_SUGG); std::string n; for (char ch : c) if (ch == ',') n += '.'; else if ((ch >= '0' && ch <= '9') || ch == '.') n += ch;
                it.suggested_cost = n.empty() ? 0.0 : std::atof(n.c_str());
                const std::string sup = get(ST_SUPP);
                for (auto& pp : parts) if (pp.name == sup) { it.partner_ids = { pp.id }; break; }
                if (g_app.conn->saveStoreItem(it) <= 0) { err = g_app.conn->takeLastError(); if (err.empty()) err = "Το προϊόν δεν αποθηκεύτηκε."; return false; }
                g_storeDirty = true; return true; });
        }
        for (auto& it : pg.rows) {
            ImGui::PushID(it.id);
            m.g.Row();
            ImGui::TableSetColumnIndex(0); if (RowClick("##row")) g_storeCardId = it.id;
            ImGui::TableSetColumnIndex(P(ST_NAME)); CellText(it.name.c_str()); UI_NOTE(it.name.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            ImGui::TableSetColumnIndex(P(ST_CODE)); CellText(it.code.c_str());
            ImGui::TableSetColumnIndex(P(ST_SUPP)); if (it.partners.empty()) ImGui::TextDisabled("—"); else CellText(it.partners.c_str());
            ImGui::TableSetColumnIndex(P(ST_SVC)); if (it.services.empty()) ImGui::TextDisabled("—"); else CellText(it.services.c_str());
            ImGui::TableSetColumnIndex(P(ST_SUGG)); if (it.suggested_cost > 0.005) CellText(Eur(it.suggested_cost).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(ST_BOUGHT)); CellText(QtyStr(it.bought).c_str());
            ImGui::TableSetColumnIndex(P(ST_USED)); CellText(QtyStr(it.used).c_str());
            ImGui::TableSetColumnIndex(P(ST_STOCK));
            if (it.stock < 0) ImGui::TextColored(kColOut, "%s", QtyStr(it.stock).c_str());
            else if (it.low()) ImGui::TextColored(kColOwed, "%s  (χαμηλό)", QtyStr(it.stock).c_str());
            else CellText(QtyStr(it.stock).c_str());
            if (it.min_stock > 0 && ImGui::IsItemHovered()) ImGui::SetTooltip("Όριο ειδοποίησης: %s", QtyStr(it.min_stock).c_str());
            ImGui::TableSetColumnIndex(P(ST_SPENT)); CostCell(it.spent);
            ImGui::TableSetColumnIndex(P(ST_LAST)); if (it.last_move.empty()) ImGui::TextDisabled("—"); else CellText(DateGr(it.last_move).c_str());
            ImGui::TableSetColumnIndex(P(ST_ACT));
            if (ImGui::SmallButton("+ Απόθεμα")) g_storeBuyId = it.id;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Προσθήκη αποθέματος: τεμάχια, τιμή, σύνολο · κόστος προς τον προμηθευτή (πληρωμένο ή οφειλή)");
            ImGui::SameLine(); if (ImGui::SmallButton("Επεξεργασία")) g_storeEditId = it.id;
            ImGui::PopID();
        }
        m.g.End();
    }
    if (pg.rows.empty()) ImGui::TextDisabled(pg.count == 0 ? "Κανένα προϊόν ακόμα: «+ Νέο προϊόν»." : "Κανένα προϊόν με αυτή την αναζήτηση.");
    DrawPager(m.g.pager, "storepager");
    DrawStoreItemForm();
    DrawStorePurchase();
    DrawStoreCard();
}
// «Αγορά» of a store item from anywhere (the purchase form over the page)
void OpenStoreBuy(int id) { g_storeBuyId = id; }
