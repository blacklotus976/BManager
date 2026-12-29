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
        ImGui::BeginChild("##items", ImVec2(380, ImGui::GetTextLineHeightWithSpacing() * 2.1f * (float)std::max<size_t>(1, res.size())));
        for (auto& it : res) {
            ImGui::PushID(it.id);
            char sub[160]; std::snprintf(sub, sizeof sub, "%s%sαπόθεμα %.2f%s", it.code.c_str(), it.code.empty() ? "" : " · ", it.stock, it.low() ? " (χαμηλό)" : "");
            if (ImGui::Selectable("##it", false, 0, ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 2.0f))) { out.item_id = it.id; out.name = it.name; out.code = it.code; out.qty = 1.0; out.unit_cost = it.suggested_cost; picked = true; ImGui::CloseCurrentPopup(); }
            ImGui::SameLine(8); ImGui::BeginGroup(); CellText(it.name.c_str()); ImGui::TextDisabled("%s", sub); ImGui::EndGroup();
            ImGui::PopID();
        }
        ImGui::EndChild();
        PageArrows(page, pages);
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
// what a use would leave below zero, a line for each product (it is allowed: only said). have = what this already holds of it
std::vector<std::string> StockShort(const std::map<int, double>& need, const std::map<int, double>& have) {
    static std::map<int, Cached<DataConn::StoreItem>> c; std::vector<std::string> out;
    for (auto& [id, q] : need) {
        const auto& it = c[id].get("", [id = id] { return g_app.conn->getStoreItem(id); });
        const auto h = have.find(id); const double there = it.stock + (h == have.end() ? 0.0 : h->second);
        if (q > there + 1e-9) out.push_back("Δεν φτάνει το «" + it.name + "»: απόθεμα " + QtyStr(there) + ", χρειάζονται " + QtyStr(q) + " (θα πάει στο " + QtyStr(there - q) + ")");
    }
    return out;
}
static int g_storeCardId = -1;          // the item card window, -1 = closed
static bool g_storeNew = false;         // the form of a new product
static int g_storeBuyId = -1;           // purchase popup for this item
void OpenStoreCard(int id) { g_storeCardId = id; GoToPage(PAGE_STORAGE); }

namespace {
struct StoreForm {                       // a product's own fields: the same for a new one and in its card
    TextBuf name, code, notes; double cost = 0, minStock = 0; int partner = -1; DataConn::StoreItem was; std::string err; long long ver = -1;
    void load(const DataConn::StoreItem& it) {
        was = it; name.set(it.name); code.set(it.code); notes.set(it.notes); cost = it.suggested_cost; minStock = it.min_stock;
        partner = it.partner_ids.empty() ? -1 : it.partner_ids.front(); err.clear(); ver = g_app.conn->dataVersion(); }
    bool changed() const {
        return VTrim(name.str()) != was.name || VTrim(code.str()) != was.code || notes.str() != was.notes || ToCents(cost) != ToCents(was.suggested_cost) ||
               std::fabs(minStock - was.min_stock) > 1e-9 || partner != (was.partner_ids.empty() ? -1 : was.partner_ids.front()); }
    void fields() {
        ImGui::SetNextItemWidth(360); UiInputText("Προϊόν", name.data, sizeof(name.data));
        ImGui::SetNextItemWidth(160); UiInputText("ΚΩΔ", code.data, sizeof(code.data));
        ImGui::SetNextItemWidth(160); if (ImGui::InputDouble("Τιμή ανά τεμάχιο (€)", &cost, 0, 0, "%.2f")) cost = std::max(0.0, RoundMoney(cost));
        ImGui::SetNextItemWidth(160); if (ImGui::InputDouble("Όριο", &minStock, 0, 0, "%.2f")) minStock = std::max(0.0, minStock);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Κάτω από αυτό το απόθεμα, το προϊόν εμφανίζεται στην αρχική σελίδα.");
        if (PickPartner("storepartner", partner, 300.0f) && partner <= 0) partner = -1;
        ImGui::SameLine(); CellText("Προμηθευτής");
        ImGui::SetNextItemWidth(360); UiInputText("Σημειώσεις", notes.data, sizeof(notes.data));
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str()); }
    DataConn::StoreItem item() const {
        DataConn::StoreItem it; it.id = was.id; it.name = VTrim(name.str()); it.code = VTrim(code.str()); it.notes = notes.str(); it.suggested_cost = cost; it.min_stock = minStock;
        if (partner > 0) it.partner_ids = { partner }; return it; }
};
std::map<int, StoreForm> g_storeForms;   // the open card's fields, by product
}

static void DrawStoreItemForm() {
    static StoreForm f; static bool shown = false;
    if (!g_storeNew) { shown = false; return; }
    if (!shown) { shown = true; f.load(DataConn::StoreItem{}); ImGui::OpenPopup("Νέο προϊόν"); }
    bool open = true;
    if (BeginModalFit("Νέο προϊόν", &open, ImGuiWindowFlags_None)) {
        f.fields();
        ImGui::Spacing();
        ImGui::BeginDisabled(VTrim(f.name.str()).empty());
        if (FormButton("Αποθήκευση", ImVec2(150, 0))) {
            if (g_app.conn->saveStoreItem(f.item()) > 0) { g_storeNew = false; ImGui::CloseCurrentPopup(); } else f.err = g_app.conn->takeLastError(); }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) { g_storeNew = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    if (!open) g_storeNew = false;
}

// More of a product: how many, what they cost (0 too) and from whom (nobody too)
void DrawStorePurchase() {
    static int loadedFor = -1; static double qty = 1.0, unit = 0.0, total = 0.0; static bool byTotal = false;
    static int partner = -1; static TextBuf notes; static std::string date, err; static DataConn::StoreItem it;
    if (g_storeBuyId <= 0) { loadedFor = -1; return; }
    if (loadedFor != g_storeBuyId) {
        loadedFor = g_storeBuyId; it = g_app.conn->getStoreItem(g_storeBuyId);
        qty = 1.0; unit = total = it.suggested_cost; byTotal = false; partner = it.partner_ids.empty() ? -1 : it.partner_ids.front();
        notes.set(""); date = CurrentDateString(); err.clear();
        ImGui::OpenPopup("Προσθήκη αποθέματος");
    }
    bool open = true;
    if (BeginModalFit("Προσθήκη αποθέματος", &open, ImGuiWindowFlags_None)) {
        ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.35f, 1), "%s", it.name.c_str()); ImGui::SameLine();
        ImGui::TextDisabled("απόθεμα %s → %s", QtyStr(it.stock).c_str(), QtyStr(it.stock + qty).c_str());
        ImGui::Spacing();
        ImGui::SetNextItemWidth(160); if (ImGui::InputDouble("Τεμάχια", &qty, 1.0, 10.0, "%.2f")) qty = std::max(0.0, std::round(qty * 100.0) / 100.0);
        if (byTotal) { if (qty > 0) unit = RoundMoney(total / qty); } else total = RoundMoney(qty * unit);
        ImGui::SetNextItemWidth(160); if (ImGui::InputDouble("Τιμή ανά τεμάχιο (€)", &unit, 0, 0, "%.2f")) { unit = std::max(0.0, RoundMoney(unit)); byTotal = false; }
        ImGui::SetNextItemWidth(160); if (ImGui::InputDouble("ή συνολικό έξοδο (€)", &total, 0, 0, "%.2f")) { total = std::max(0.0, RoundMoney(total)); byTotal = true; }
        ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία"); ImGui::SameLine(); DatePicker("storebuydate", date, ImVec2(0, 1));
        if (PickPartner("storebuypartner", partner, 300.0f) && partner <= 0) partner = -1;
        ImGui::SetNextItemWidth(360); UiInputTextWithHint("##sbnotes", "σημειώσεις", notes.data, sizeof(notes.data));
        if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
        ImGui::Spacing();
        ImGui::BeginDisabled(qty <= 0.0 || date.size() != 10);
        if (FormButton("Καταχώριση", ImVec2(160, 0))) {
            if (g_app.conn->addStorePurchase(it.id, qty, unit, total, partner, date, notes.str(), true, "cash", "", "", "") > 0) { g_storeBuyId = -1; ImGui::CloseCurrentPopup(); }
            else err = g_app.conn->takeLastError();
        }
        ImGui::EndDisabled();
        ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) { g_storeBuyId = -1; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    if (!open) g_storeBuyId = -1;
}
// A product's card: how many are left, its fields to change in place, and its movements (what used it, what filled it up)
static void DrawStoreCard() {
    if (g_storeCardId <= 0) return;
    struct CardData { DataConn::StoreItem it; std::vector<DataConn::StoreMove> moves; };
    static Cached<CardData> cc; const int id = g_storeCardId;
    const CardData& d = cc.get(std::to_string(id), [id] { CardData r; r.it = g_app.conn->getStoreItem(id); if (r.it.id > 0) r.moves = g_app.conn->getStoreMoves(id, 1000000); return r; });
    const auto& it = d.it;
    if (it.id <= 0) { g_storeCardId = -1; return; }
    auto found = g_storeForms.find(id); if (found == g_storeForms.end()) { found = g_storeForms.emplace(id, StoreForm{}).first; found->second.load(it); }
    StoreForm& f = found->second;
    if (f.ver != g_app.conn->dataVersion() && !f.changed()) { const std::string e = f.err; f.load(it); f.err = e; }      // changed elsewhere, nothing written here
    bool open = true;
    ImGui::SetNextWindowSize(ImVec2(860, 700), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(("Καρτέλα προϊόντος: " + it.name + "###storecard").c_str(), &open)) {
        ImGui::SetWindowFontScale(1.4f);
        ImGui::TextColored(it.stock < 0 ? kColOut : it.low() ? kColOwed : kColIn, "Απόθεμα: %s", QtyStr(it.stock).c_str()); ImGui::SetWindowFontScale(1.0f);
        if (it.low()) { ImGui::SameLine(); ImGui::TextColored(it.stock < 0 ? kColOut : kColOwed, it.stock < 0 ? "αρνητικό" : "κάτω από το όριο"); }
        if (it.active) { ImGui::SameLine(0, 24); if (ImGui::Button("+ Προσθήκη αποθέματος")) g_storeBuyId = id; }
        else { ImGui::SameLine(); ImGui::TextColored(kColOut, "(παλιό προϊόν)"); ImGui::SameLine(); if (ImGui::Button("Επαναφορά")) g_app.conn->restoreStoreItem(id); }
        ImGui::Separator();
        ImGui::BeginDisabled(!it.active);
        f.fields();
        const bool ch = f.changed();
        ImGui::BeginDisabled(!ch || VTrim(f.name.str()).empty());
        if (ImGui::Button("Αποθήκευση", ImVec2(150, 0))) {
            f.err.clear(); const DataConn::StoreItem n = f.item(); std::vector<FieldDiff> df;
            auto pn = [](int p) { return p > 0 ? g_app.conn->getPartner(p).name : std::string("—"); };
            DiffAdd(df, "Προϊόν", f.was.name, n.name); DiffAdd(df, "ΚΩΔ", f.was.code, n.code); DiffAdd(df, "Τιμή ανά τεμάχιο", Eur(f.was.suggested_cost), Eur(n.suggested_cost));
            DiffAdd(df, "Όριο", QtyStr(f.was.min_stock), QtyStr(n.min_stock)); DiffAdd(df, "Προμηθευτής", pn(f.was.partner_ids.empty() ? -1 : f.was.partner_ids.front()), pn(f.partner)); DiffAdd(df, "Σημειώσεις", f.was.notes, n.notes);
            RequestConfirm("Αλλαγή προϊόντος", df, [id, n] { if (g_app.conn->saveStoreItem(n) > 0) g_storeForms.erase(id); else g_storeForms[id].err = g_app.conn->takeLastError(); });
        }
        ImGui::EndDisabled();
        if (ch) { ImGui::SameLine(); if (ImGui::Button("Άκυρο", ImVec2(120, 0))) f.load(it); }
        ImGui::EndDisabled();
        ImGui::Spacing(); SectionTitle("Κινήσεις");
        ImGui::BeginChild("##moves", ImVec2(0, std::max(140.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.5f)));
        if (d.moves.empty()) ImGui::TextDisabled("Καμία κίνηση ακόμα.");
        else {
            using M = DataConn::StoreMove; static std::map<int, ListView> grids; ListView& g = grids[id];
            static const ListColDef cols[] = { LC("Ημ/νία"), LC("Κίνηση"), LC("Πελάτης / Συνεργάτης"), LC("Ποσότητα"), LC("Έξοδο") };
            auto text = [](const M& m, int c) -> std::string { const bool use = m.kind == "use"; switch (c) {
                case 0: return DateGr(m.date);
                case 1: return !use ? "Προσθήκη" + (m.notes.empty() ? std::string() : " · " + m.notes) : (m.service.empty() ? std::string("Χρέωση") : m.service) + (m.contract_id > 0 ? " · σύμβαση " + m.contract : std::string());
                case 2: return use ? m.client : m.partner; case 3: return (use ? "−" : "+") + QtyStr(m.qty); default: return !use && ToCents(m.total) > 0 ? Eur(-m.total) : std::string(); } };
            g.Numbers({ {3, LN_QTY, false} });
            DrawMiniListN("store_moves", g, cols, 5, d.moves, text, [&](const M& m, int c) {
                const std::string t = text(m, c);
                if (t.empty()) ImGui::TextDisabled("—"); else if (c == 3) ImGui::TextColored(m.kind == "use" ? kColOut : kColIn, "%s", t.c_str()); else CellText(t.c_str()); },
                [](const M& m) { if (m.contract_id > 0) OpenContractView(m.contract_id); else if (m.charge_id > 0) OpenPaymentView(m.charge_id); },
                [](const M& m, int c) -> double { return c == 3 ? (m.kind == "use" ? -m.qty : m.qty) : std::nan(""); });
        }
        ImGui::EndChild();
        ImGui::Dummy(ImVec2(1, ImGui::GetFrameHeight()));
        if (it.active) DeleteButtonBottomRight("Διαγραφή προϊόντος", "Προϊόν", it.name, nullptr, [id]() -> std::string {
            if (!g_app.conn->removeStoreItem(id)) return g_app.conn->takeLastError(); return ""; }, [] { g_storeCardId = -1; });
    }
    ImGui::End();
    if (!open) g_storeCardId = -1;
    if (g_storeCardId != id) g_storeForms.erase(id);
}

void DrawStorageScreen() {
    enum { ST_NAME, ST_CODE, ST_SUPP, ST_SUGG, ST_BOUGHT, ST_USED, ST_STOCK, ST_SPENT, ST_LAST, ST_ACT, ST_SVC, ST_COUNT };
    static const ListColDef cols[ST_COUNT] = {
        { "ΠΡΟΪΟΝ", ImGuiTableColumnFlags_WidthStretch, 2.5f, true },        { "ΚΩΔ", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "ΠΡΟΜΗΘΕΥΤΗΣ", ImGuiTableColumnFlags_WidthStretch, 2.0f, true },   { "ΠΡΟΤ. ΚΟΣΤΟΣ", ImGuiTableColumnFlags_WidthFixed, 115.0f, true },
        { "ΑΓΟΡΕΣ", ImGuiTableColumnFlags_WidthFixed, 85.0f, true },          { "ΧΡΗΣΗ", ImGuiTableColumnFlags_WidthFixed, 85.0f, true },
        { "ΑΠΟΘΕΜΑ", ImGuiTableColumnFlags_WidthFixed, 90.0f, true },         { "ΚΟΣΤΟΣ ΑΓΟΡΩΝ", ImGuiTableColumnFlags_WidthFixed, 125.0f, true },
        { "ΤΕΛ. ΚΙΝΗΣΗ", ImGuiTableColumnFlags_WidthFixed, 105.0f, true },     { "ΕΝΕΡΓΕΙΕΣ", ImGuiTableColumnFlags_WidthFixed, 120.0f, false },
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
                    if (c == 0) { ImGui::TextDisabled("%s", ShowDate(it.name).c_str()); UI_NOTE(it.name.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax()); }
                    else if (c == 5) { if (ImGui::SmallButton("Επαναφορά")) { g_app.conn->restoreStoreItem(it.id); } }
                    else CellText(text(it, c).c_str()); },
                [](const DataConn::StoreItem& it) { g_storeCardId = it.id; }, text_num_store_old);
        }
        DrawStoreItemForm(); DrawStorePurchase(); DrawStoreCard();
        return;
    }
    ImGui::SameLine(0, 20);
    if (ImGui::Button("+ Νέο προϊόν")) g_storeNew = true;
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
                return true; });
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
