#include <sstream>
// Υπηρεσίες and Πακέτα Υπηρεσιών: lists, forms, the service / package cards.
#include "Validate.h"
#include "Ui.h"
static std::vector<int> g_detailServiceIds;
static std::vector<int> g_pkgViewIds;                // package viewers (windows) that are open
void OpenPackageView(int id) { if (std::find(g_pkgViewIds.begin(), g_pkgViewIds.end(), id) == g_pkgViewIds.end()) g_pkgViewIds.push_back(id); }
void OpenServiceDetail(int id) {
    if (id < 0) return;
    if (std::find(g_detailServiceIds.begin(), g_detailServiceIds.end(), id) == g_detailServiceIds.end())
        g_detailServiceIds.push_back(id);
}


// ---------------------------------------------------------------------------
// SERVICES SCREEN (single-owner services; joint services live on their own tab)
// ---------------------------------------------------------------------------
bool g_showServiceDialog = false;
static bool g_serviceDialogWasOpen = false;
bool g_serviceDialogIsEdit = false;
int g_prefillOwnerUserId = -1;
static int g_serviceDialogId = -1;
static TextBuf sb_label, sb_notes, sb_code;
static double sb_price = 0.0, jb_price = 0.0;   // suggested price (€)
static bool sb_settled = false;                 // «εκκαθαρισμένη» (for the Εκκαθάριση logic later)
static double sb_cost = 0.0;                    // what the service costs us by default (€), 0 = not set
static bool sb_splitOn = false; static float sb_splitPct = 60.0f, sb_splitVat = 24.0f;   // suggested split for «χωρίς κόστος τώρα → Εκκαθάριση»
// "Χρήση υπάρχουσας υπηρεσίας" -- per the client ("we won't have a million oil
// services for a million users, but one oil, and opening it will say to which
// users is applied distinctly"), creating a brand-new services row should not
// be the only/default path: joining an existing one (just adding a
// service_users row for this owner) is offered at least as prominently.
static bool sb_joinExisting = false;
static int sb_existingServiceId = -1;
// When true (set by a profile drill-in), the owner radio list is hidden -- the
// owner is already fixed by the context that opened the dialog.
static bool sb_lockOwner = false;

static std::vector<DataConn::ServiceItem> sb_items;   // store items this service uses (per charge)
static int sb_itemsFor = -2;

void ResetServiceDialogFields() {
    sb_items.clear(); sb_itemsFor = -1;
    sb_label.set(""); sb_notes.set(""); sb_code.set(""); sb_price = 0.0; sb_cost = 0.0; sb_settled = false; sb_splitOn = false; sb_splitPct = 60.0f; sb_splitVat = 24.0f;
    sb_joinExisting = false; sb_existingServiceId = g_app.services.empty() ? -1 : g_app.services[0].id;
    sb_lockOwner = false;
}

static std::string PartnerLabel(int id) { return id > 0 ? g_app.conn->getPartner(id).name : std::string("—"); }

// a suggested price as the start of a money field: empty when the service has none (the amount is then typed)
std::string SuggestedMoney(double v) { return v > 0.005 ? FormatMoney(v) : std::string(); }

void DrawServiceDialog() {
    if (g_showServiceDialog && !g_serviceDialogWasOpen) {
        ImGui::OpenPopup("Στοιχεία Υπηρεσίας");
    }
    g_serviceDialogWasOpen = g_showServiceDialog;
    if (!g_showServiceDialog) { sb_itemsFor = -2; return; }
    ImGui::SetNextWindowSize(ImVec2(460, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal("Στοιχεία Υπηρεσίας", g_showServiceDialog, ImGuiWindowFlags_None, []() {
        std::vector<FieldDiff> d; if (!g_serviceDialogIsEdit) return d;
        Service o = g_app.conn->getServiceById(g_serviceDialogId);
        DiffAdd(d, "Ετικέτα", o.label, sb_label.str()); DiffAdd(d, "ΚΩΔ", o.code, sb_code.str()); DiffAdd(d, "Σημειώσεις", o.extra_notes, sb_notes.str());
        if (std::fabs(o.suggested_price - sb_price) > 0.004) {
            char a[32], b[32]; std::snprintf(a, sizeof(a), "%s", Eur(o.suggested_price).c_str()); std::snprintf(b, sizeof(b), "%s", Eur(sb_price).c_str());
            d.push_back({"Τιμή", a, b});
        }
        // (cost: out of the screen for now)
        return d; })) {
        // A service is an independent catalog entry: only its own attributes here.
        // the same rules as the list's first row: a name, not one already used; a code used once
        std::string labelErr = VTrim(sb_label.str()).empty() ? "Υποχρεωτικό." : CheckLength(sb_label.str(), 120), codeErr = CheckLength(sb_code.str(), 30);
        for (auto& x : g_app.services) if (!g_serviceDialogIsEdit || x.id != g_serviceDialogId) {
            if (labelErr.empty() && FoldGreek(x.label) == FoldGreek(VTrim(sb_label.str()))) labelErr = "Υπάρχει ήδη υπηρεσία «" + x.label + "».";
            if (codeErr.empty() && !x.code.empty() && FoldGreek(x.code) == FoldGreek(VTrim(sb_code.str()))) codeErr = "Ο κωδικός υπάρχει ήδη: «" + x.label + "».";
        }
        const ImVec4 red(0.9f, 0.3f, 0.3f, 1);
        UiInputText("Ετικέτα", sb_label.data, sizeof(sb_label.data));
        if (!labelErr.empty()) ImGui::TextColored(red, "%s", labelErr.c_str());
        UiInputTextWithHint("ΚΩΔ", "ο δικός σας κωδικός (προαιρετικά)", sb_code.data, sizeof(sb_code.data));
        if (!codeErr.empty()) ImGui::TextColored(red, "%s", codeErr.c_str());
        UiInputTextMultiline("Σημειώσεις", sb_notes.data, sizeof(sb_notes.data), ImVec2(0, 60));
        if (g_serviceDialogIsEdit) ImGui::TextDisabled("ID (της βάσης): %d", g_serviceDialogId);
        InputMoney("Προτεινόμενη τιμή (€)", &sb_price);
        // services have no cost any more: a suggested price, and the partner who does them (what he gets is settled later)
        static int sb_partner = -1, sb_partnerFor = -2;
        if (ImGui::IsWindowAppearing() || sb_partnerFor != (g_serviceDialogIsEdit ? g_serviceDialogId : -1)) {
            sb_partnerFor = g_serviceDialogIsEdit ? g_serviceDialogId : -1; sb_partner = g_serviceDialogIsEdit ? g_app.conn->getServicePartner(g_serviceDialogId) : -1; }
        ImGui::AlignTextToFramePadding(); CellText("Συνεργάτης:"); ImGui::SameLine(); { bool none = false; PickPartner("svpartner", sb_partner, 300, &none); if (none) sb_partner = -1; }
        ImGui::Checkbox("Εκκαθαρισμένη υπηρεσία", &sb_settled);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Υπηρεσία που ο συνεργάτης παίρνει το μερίδιό του με εκκαθάριση (θα χρησιμοποιηθεί αργότερα).");
        ImGui::TextDisabled("Προαιρετικά: η τιμή είναι πρόταση· κάθε χρέωση ξεκινά με αυτή και αλλάζει. Μια χρέωση μπορεί να ορίσει άλλον συνεργάτη.");
        sb_cost = 0.0;
        if (false) {   // (cost and the suggested split are out of the screen for now; kept in the code and the database)
        InputMoney("Κόστος για εμάς (€)", &sb_cost);
        ImGui::Checkbox("Προτεινόμενη μοιρασιά με συνεργάτη (εκκαθάριση)", &sb_splitOn);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Για χρεώσεις «χωρίς κόστος τώρα»: το ποσοστό του συνεργάτη και ο ΦΠΑ που προτείνονται (αλλάζουν σε κάθε χρέωση).");
        if (sb_splitOn) {
            ImGui::SetNextItemWidth(120); ImGui::InputFloat("% συνεργάτη##svsplit", &sb_splitPct, 0, 0, "%.2f");
            ImGui::SameLine(); ImGui::SetNextItemWidth(100); ImGui::InputFloat("ΦΠΑ %##svvat", &sb_splitVat, 0, 0, "%.2f");
            sb_splitPct = std::clamp(sb_splitPct, 0.0f, 100.0f); sb_splitVat = std::clamp(sb_splitVat, 0.0f, 100.0f);
        }
        }
        if (g_serviceDialogIsEdit && sb_itemsFor != g_serviceDialogId) { sb_items = g_app.conn->getServiceItems(g_serviceDialogId); sb_itemsFor = g_serviceDialogId; }
        ImGui::SeparatorText("Προϊόντα αποθήκης που χρησιμοποιεί");
        ImGui::TextDisabled("Ποσότητα ανά χρέωση. Προτείνεται όταν χρεώνεται η υπηρεσία· δεν αλλάζει την τιμή της.");
        DrawItemQtyList(sb_items, true);
        { DataConn::ServiceItem add; if (PickStoreItem("svcitem", add)) { bool has = false; for (auto& x : sb_items) has |= x.item_id == add.item_id; if (!has) sb_items.push_back(add); } }
        ImGui::Spacing();
        const bool badPrice = sb_price < 0.0 || sb_cost < 0.0;
        if (badPrice) ImGui::TextColored(ImVec4(1,0.5f,0.3f,1), "Τιμή και κόστος δεν γίνονται αρνητικά.");
        ImGui::BeginDisabled(badPrice || !labelErr.empty() || !codeErr.empty());
        if (FormButton("Αποθήκευση", ImVec2(150, 0))) {
            if (g_serviceDialogIsEdit) {
                Service ns; ns.label = sb_label.str(); ns.code = sb_code.str(); ns.extra_notes = sb_notes.str(); ns.suggested_price = sb_price;
                Service old = g_app.conn->getServiceById(g_serviceDialogId); ns.cost_price = old.cost_price;
                std::vector<FieldDiff> diffs = { {"Ετικέτα", old.label, ns.label}, {"ΚΩΔ", old.code, ns.code}, {"Τιμή", Eur(old.suggested_price), Eur(ns.suggested_price)},
                                                 {"Συνεργάτης", PartnerLabel(g_app.conn->getServicePartner(g_serviceDialogId)), PartnerLabel(sb_partner)} };
                diffs.push_back({"Εκκαθαρισμένη", old.settled ? "Ναι" : "Όχι", sb_settled ? "Ναι" : "Όχι"});
                int id = g_serviceDialogId; auto items = sb_items; const int part = sb_partner; const bool settled = sb_settled;
                const double sp = sb_splitOn ? sb_splitPct : -1.0, sv = sb_splitVat;
                RequestConfirm("Επεξεργασία υπηρεσίας", diffs, [id, ns, items, sp, sv, part, settled]() {
                    g_app.conn->editService(id, ns); g_app.conn->setServicePartner(id, part); g_app.conn->setServiceSettled(id, settled);
                    g_app.conn->setServiceItems(id, items);
                    g_app.conn->setServiceSplit(id, sp, sv);
                    g_app.reloadServices();
                });
            } else {
                Service ns; ns.label = sb_label.str(); ns.code = sb_code.str(); ns.extra_notes = sb_notes.str(); ns.suggested_price = sb_price; ns.cost_price = sb_cost;
                std::vector<FieldDiff> diffs = { {"Ετικέτα", "-", ns.label}, {"ΚΩΔ", "-", ns.code}, {"Τιμή", "-", Eur(ns.suggested_price)}, {"Συνεργάτης", "-", PartnerLabel(sb_partner)} };
                auto items = sb_items; const int part = sb_partner; const bool settled = sb_settled;
                const double sp = sb_splitOn ? sb_splitPct : -1.0, sv = sb_splitVat;
                RequestConfirm("Νέα υπηρεσία", diffs, [ns, items, sp, sv, part, settled]() {
                    int nid = g_app.conn->addServiceGetId(-1, ns);   // services are independent: no owner
                    if (nid > 0 && part > 0) g_app.conn->setServicePartner(nid, part);
                    if (nid > 0 && settled) g_app.conn->setServiceSettled(nid, true);
                    if (nid > 0 && !items.empty()) g_app.conn->setServiceItems(nid, items);
                    if (nid > 0 && sp >= 0) g_app.conn->setServiceSplit(nid, sp, sv);
                    g_app.reloadServices();
                    g_app.reloadJoint();
                });
            }
            g_showServiceDialog = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_showServiceDialog = false; ImGui::CloseCurrentPopup(); }
        if (g_serviceDialogIsEdit && g_serviceDialogId > 0) {
            const int sid = g_serviceDialogId;
            DeleteButtonBottomRight("Διαγραφή υπηρεσίας", "Υπηρεσία", sb_label.str(), nullptr, [sid]() -> std::string {
                if (!g_app.conn->removeService(sid)) return g_app.conn->takeLastError();
                g_detailServiceIds.erase(std::remove(g_detailServiceIds.begin(), g_detailServiceIds.end(), sid), g_detailServiceIds.end());
                g_app.reloadServices(); g_app.reloadJoint(); return ""; }, [] { g_showServiceDialog = false; });
        }
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------------------
// Table ("list") views for Υπηρεσίες and Πληρωμές. Columns are user-reorderable
// (drag a header) and resizable; ImGui remembers the order in imgui.ini.
// ---------------------------------------------------------------------------


static const ListColDef kServiceListCols[9] = {
    { "ID",         ImGuiTableColumnFlags_WidthFixed,   110.0f, true  },
    { "ΥΠΗΡΕΣΙΑ",   ImGuiTableColumnFlags_WidthStretch, 2.4f,   true  },
    { "ΤΙΜΗ",       ImGuiTableColumnFlags_WidthFixed,   130.0f, true  },
    { "ΣΗΜΕΙΩΣΕΙΣ", ImGuiTableColumnFlags_WidthStretch, 3.0f,   true  },
    { kWeOwePartners ? "ΚΟΣΤΟΣ" : "ΠΡΟΤΕΙΝΟΜΕΝΟΣ ΣΥΝΕΡΓΑΤΗΣ", ImGuiTableColumnFlags_WidthFixed, kWeOwePartners ? 130.0f : 220.0f, true },   // (cost: out of the screen for now)
    { "ΗΜ/ΝΙΑ ΕΙΣΑΓΩΓΗΣ", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },     // when the service was entered
    { "ΕΝΕΡΓΕΙΕΣ",  ImGuiTableColumnFlags_WidthFixed,   420.0f, false },
    { "ΚΩΔ",        ImGuiTableColumnFlags_WidthFixed,   100.0f, true  },     // the office's own code (the ID is the database's)
    { "ΠΡΟΪΟΝΤΑ",   ImGuiTableColumnFlags_WidthStretch, 2.2f,   false },     // the store products it uses today (a long list slides in its cell)
};
// the services list: the order of its columns, its sort (by name), its page, its column filters
static ListView ServicesListInit() { ListView v; v.order = { 0, 7, 1, 2, 4, 8, 3, 5, 6 }; v.sort.keys = { { 1, true } }; v.offCols = { 0 }; return v; }      // (the database's id: not on screen)
static ListView g_servicesList = ServicesListInit();
ListView& ServicesList() { return g_servicesList; }
static const char* const kServiceSortNames[] = { "ID", "ΥΠΗΡΕΣΙΑ", "ΤΙΜΗ", "ΣΗΜΕΙΩΣΕΙΣ" };
static const int kServiceSortCols[] = { 0, 1, 2, 3 };

void DrawServicesScreen() {
    // Toolbar: + Νέο / Ανανέωση on the left; Κάρτες-Λίστα right-aligned on the
    // same row. Uses GetItemRectMax to find the actual right edge of Ανανέωση,
    // then SameLine(targetX) to re-enter the row with the toggle's left edge
    // at contentRight - toggleW. Falls back to a new line if there's no room.
    if (ImGui::Button("+ Νέα Υπηρεσία")) {
        g_serviceDialogIsEdit = false;
        ResetServiceDialogFields();
        g_showServiceDialog = true;
    }
    static std::string svcQuery;      // searching is per column now
    ImGui::Separator();

    static ListModel<Service> svcM;
    // --- Query one page from SQL. Joint services are excluded at SQL level. ---
    static Cached<std::pair<std::vector<Service>, int>> svcCache;
    std::string skey = svcQuery + "|" + std::to_string(g_servicesList.pager.offset) + "|" + std::to_string(g_servicesList.pager.pageSize) + "|";
    for (auto& k : g_servicesList.sort.keys) skey += std::to_string(k.first) + (k.second ? "a" : "d");
    const auto& svcPage = svcCache.get(skey, [&] {
        return std::make_pair(g_app.conn->pageServices(svcQuery, g_servicesList.pager.offset, g_servicesList.pager.pageSize, g_servicesList.sort.keys),
                              g_app.conn->countServices(svcQuery)); });
    std::vector<Service> page = svcPage.first;
    g_servicesList.pager.total = svcPage.second;
    // the products each service of this page uses today
    static Cached<std::map<int, std::string>> itemsC;
    const auto& itemsOf = itemsC.get(skey, [&] { std::map<int, std::string> m;
        for (auto& sv : page) { std::string t;
            for (auto& x : g_app.conn->getServiceItems(sv.id)) t += (t.empty() ? "" : ", ") + x.name + (std::abs(x.qty - 1.0) > 1e-9 ? " ×" + QtyStr(x.qty) : std::string());
            m[sv.id] = t; }
        return m; });
    svcM.Override(g_servicesList, g_servicesList.sort.keys, svcQuery, [&](const SortSpec& ss, int off, int lim) { return g_app.conn->pageServices(svcQuery, off, lim, ss); },
        [](const Service& v, int c) -> std::string { switch (c) { case 0: return std::to_string(v.id); case 1: return v.label; case 2: return v.suggested_price > 0.005 ? Eur(v.suggested_price) : std::string(); case 3: return v.extra_notes;
                                                             case 4: return v.cost_price > 0.005 ? Eur(v.cost_price) : std::string(); case 5: return ShowDate(v.created_at.substr(0, 10)); case 7: return v.code; default: return ""; } }, 9, page, g_servicesList.pager.total);
    if (page.empty()) ImGui::TextDisabled(svcQuery.empty() ? "Καμία υπηρεσία ακόμα." : "Καμία υπηρεσία με αυτή την αναζήτηση.");

    // Joint-service id set is still needed so the TABLE view (which draws its
    // own headers) can be told which services to skip -- but with paging, the
    // SQL already filtered them out; the set is passed empty.
    std::set<int> jointIds;

    float pagerH = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y * 3.0f;
    ImGui::BeginChild("svccards", ImVec2(0, -pagerH), false);
    {   // only the list (no cards view)
        // The table-drawing function iterates g_app.services internally. It has
        // been left as-is for compatibility; with the pager in play, we instead
        // render the page here directly via a tiny inline table.
        if (kWeOwePartners) { g_servicesList.Numbers({ {2, LN_MONEY, 1}, {4, LN_MONEY, -1} }); g_servicesList.RowParts({ "Κέρδος" }); }     // price − cost
        else g_servicesList.Numbers({ {2, LN_MONEY, 1} });
        svcM.numOf = [](const Service& v, int c) -> double { return c == 2 ? v.suggested_price : (c == 4 && kWeOwePartners) ? v.cost_price : std::nan(""); };
        if (g_servicesList.Begin("services", "servicestable", kServiceListCols, 9,
                ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                ImGuiTableFlags_Resizable | ImGuiTableFlags_Hideable)) {
            auto P = [&](int logical) { return g_servicesList.Pos(logical); };
            // the empty first row: a new service written straight into the list (name, price, cost, notes, code)
            {   using F = ListView::AddField; std::vector<F> f(5);
                f[0].col = 1; f[0].required = ListView::Always();
                f[0].check = [](const std::string& t) { for (auto& x : g_app.services) if (FoldGreek(x.label) == FoldGreek(VTrim(t))) return "Υπάρχει ήδη υπηρεσία «" + x.label + "»."; return CheckLength(t, 120); }; f[0].how = "Το όνομα της υπηρεσίας (μοναδικό), π.χ. Καθαρισμός κλιμακοστασίου.";
                f[1].col = 2; f[1].hint = "τιμή, π.χ. 50"; f[1].check = CheckMoneyNonNeg;
                if (kWeOwePartners) { f[2].col = 4; f[2].hint = "κόστος"; f[2].check = CheckMoneyNonNeg; }
                else {   // the suggested partner: a search box, asking the database only for the names that match
                    f[2].col = 4; f[2].how = "Ο συνεργάτης που την κάνει συνήθως (προαιρετικά). Κάθε χρέωση μπορεί να ορίσει άλλον.";
                    f[2].search = [](const std::string& q) { std::vector<std::string> v; for (auto& [id, n] : g_app.conn->findPartners(q, 30)) v.push_back(n); return v; };
                    f[2].searchCount = [](const std::string& q) { return g_app.conn->countPartnerHits(q); };
                    f[2].searchPage = [](const std::string& q, int off, int lim) {
                        std::vector<std::pair<std::string, std::string>> v;
                        for (auto& h : g_app.conn->pagePartnerHits(q, off, lim)) {
                            std::string d = h.trade; for (const std::string* x : { &h.phone, &h.afm, &h.email }) if (!x->empty()) d += (d.empty() ? "" : " · ") + *x;
                            v.push_back({ h.name, d });
                        }
                        return v; };
                }
                f[3].col = 3; f[3].check = [](const std::string& t) { return CheckLength(t, 500); }; f[3].how = "Σημειώσεις (προαιρετικά).";
                f[4].col = 7; f[4].check = [](const std::string& t) { for (auto& x : g_app.services) if (!x.code.empty() && FoldGreek(x.code) == FoldGreek(VTrim(t))) return "Ο κωδικός υπάρχει ήδη: «" + x.label + "»."; return CheckLength(t, 30); }; f[4].how = "Ο δικός σας κωδικός (μοναδικός, προαιρετικά).";
                g_servicesList.AddRow(f, [](const ListView::AddVals& v, std::string& err) {
                    auto get = [&](int c) { auto it = v.find(c); return it == v.end() ? std::string() : it->second; };
                    Service ns; ns.label = get(1); ns.extra_notes = get(3); ns.code = get(7);
                    if (!get(2).empty()) ParseMoney(get(2), ns.suggested_price);
                    if (kWeOwePartners && !get(4).empty()) ParseMoney(get(4), ns.cost_price);
                    const int nid = g_app.conn->addServiceGetId(-1, ns);
                    if (nid <= 0) { err = g_app.conn->takeLastError(); if (err.empty()) err = "Η υπηρεσία δεν αποθηκεύτηκε."; return false; }
                    if (!kWeOwePartners && !get(4).empty()) for (auto& [pid, n] : g_app.conn->findPartners(get(4), 30)) if (n == get(4)) { g_app.conn->setServicePartner(nid, pid); break; }
                    g_app.reloadServices(); g_app.reloadJoint();
                    return true; });
            }
            for (auto& s : page) {
                ImGui::PushID(s.id);
                g_servicesList.Row();
                g_servicesList.FirstShown(); if (RowClick("##row")) OpenServiceDetail(s.id);
                ImGui::TableSetColumnIndex(P(1)); CellText(s.label.c_str()); UI_NOTE(s.label.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
                ImGui::TableSetColumnIndex(P(2)); if (s.suggested_price > 0.005) ImGui::Text("%s", Eur(s.suggested_price).c_str()); else ImGui::TextDisabled("—");
                ImGui::TableSetColumnIndex(P(4));
                if (kWeOwePartners) { if (s.cost_price > 0.005) CellText(Eur(s.cost_price).c_str()); else ImGui::TextDisabled("—"); }
                else if (s.partner_id > 0) { if (LinkCell(s.partner_name)) OpenPartnerProfile(s.partner_id); }
                else ImGui::TextDisabled("—");
                ImGui::TableSetColumnIndex(P(3)); CellText((s.extra_notes).c_str());
                ImGui::TableSetColumnIndex(P(5)); CellText(ShowDate(s.created_at.substr(0, 10)).c_str());
                ImGui::TableSetColumnIndex(P(7)); CellText(s.code.c_str());
                ImGui::TableSetColumnIndex(P(8)); { auto f = itemsOf.find(s.id); if (f == itemsOf.end() || f->second.empty()) ImGui::TextDisabled("—"); else CellText(f->second.c_str()); }
                ImGui::TableSetColumnIndex(P(6));
                if (ImGui::SmallButton("Χρέωση")) OpenQuickCharge(-1, 0, s.id);
                ImGui::PopID();
            }
            g_servicesList.End();
        }
        ImGui::EndChild();
    }

    DrawPager(g_servicesList.pager, "servicespager");
}



void DrawMasterServicesScreen() {
    if (ImGui::Button("+ Νέο πακέτο")) OpenPackageView(0);
    ImGui::Separator();

    // ---------------- LEFT: every package, searched / sorted / paged in SQL ----------------
    {
    enum { PC_NAME, PC_N, PC_PARTS, PC_TOTAL, PC_COST, PC_CREATED, PC_ACT, PC_CODE, PC_SPECIAL, PC_COUNT };
    static const ListColDef kPkgCols[PC_COUNT] = {
        { "Πακέτο", ImGuiTableColumnFlags_WidthFixed, 220.0f, true }, { "Υπηρεσίες", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Τι περιλαμβάνει (τιμή ανά υπηρεσία)", ImGuiTableColumnFlags_WidthStretch, 1.0f, false },
        { "Σύνολο τιμής", ImGuiTableColumnFlags_WidthFixed, 120.0f, true }, { "Σύνολο κόστους", ImGuiTableColumnFlags_WidthFixed, 150.0f, true },
        { "Ημ/νία Εισαγωγής", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },
        { "", ImGuiTableColumnFlags_WidthFixed, 390.0f, false },
        { "ΚΩΔ", ImGuiTableColumnFlags_WidthFixed, 110.0f, true }, { "ΕΙΔ.ΚΩΔ", ImGuiTableColumnFlags_WidthFixed, 110.0f, true } };
    static ListView g; static char q[128] = "";
    if (g.order.empty()) { g.order = { PC_CODE, PC_SPECIAL, PC_NAME, PC_N, PC_PARTS, PC_TOTAL, PC_COST, PC_CREATED, PC_ACT }; g.sort.keys = { { PC_NAME, true } }; }
    
    SortSpec pkgSort = MapSort(g.sort.keys, {{PC_NAME, 0}, {PC_N, 1}, {PC_TOTAL, 2}, {PC_COST, 3}, {PC_CREATED, 4}, {PC_CODE, 5}, {PC_SPECIAL, 6}});
    struct Pg { std::vector<DataConn::PackageRow> rows; int count = 0; };
    static Cached<Pg> cache;
    const Pg& pg = cache.get(std::string(q) + "|" + SortKeyStr(pkgSort) + "|" + std::to_string(g.pager.offset) + "|" +
                             std::to_string(g.pager.pageSize), [&] {
        Pg p; p.count = g_app.conn->countPackages(q); p.rows = g_app.conn->pagePackages(q, pkgSort, g.pager.offset, g.pager.pageSize); return p; });
    g.pager.total = pg.count;
    static ListModel<DataConn::PackageRow> pkM; std::vector<DataConn::PackageRow> pkRows = pg.rows;
    g.DrawClearFilters();
    pkM.Override(g, pkgSort, q, [&](const SortSpec& ss, int off, int lim) { return g_app.conn->pagePackages(q, ss, off, lim); },
        [](const DataConn::PackageRow& r, int c) -> std::string { switch (c) { case PC_NAME: return r.pkg.label; case PC_CODE: return r.pkg.code; case PC_SPECIAL: return r.pkg.special_code; case PC_N: return std::to_string(r.components); case PC_PARTS: return r.parts; case PC_TOTAL: return Eur(r.total); case PC_COST: return Eur(r.totalCost); case PC_CREATED: return ShowDate(r.pkg.created_at.substr(0, 10)); default: return ""; } }, PC_COUNT, pkRows, g.pager.total);
    ImGui::TextDisabled("%d πακέτα", pg.count);
    float h = ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f;
    g.Numbers({ {PC_TOTAL, LN_MONEY, 1}, {PC_COST, LN_MONEY, -1} }); g.RowParts({ "Κέρδος" });
    pkM.numOf = [](const DataConn::PackageRow& r, int c) -> double { return c == PC_TOTAL ? r.total : c == PC_COST ? r.totalCost : std::nan(""); };
    pkM.dbTotals = [=] { const auto v = g_app.conn->sumPackages(q); return v.size() < 3 ? std::vector<double>{} : ListDbSums({ {PC_TOTAL, v[1]}, {PC_COST, v[2]} }); };
    g.freezeCols = 1;
    if (g.Begin("packages", "pkgsgrid", kPkgCols, PC_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                          ImGuiTableFlags_Resizable, ImVec2(0, std::max(160.0f, h)))) {
        auto P = [&](int c) { return g.Pos(c); };
        for (auto& r : pkRows) {
            ImGui::PushID(r.pkg.id); g.Row();
            ImGui::TableSetColumnIndex(P(PC_NAME));
            { const int here = ImGui::TableGetColumnIndex(); ImGui::TableSetColumnIndex(0); if (RowClick("##row")) OpenPackageView(r.pkg.id); ImGui::TableSetColumnIndex(here); }
            CellText(r.pkg.label.c_str()); UI_NOTE(r.pkg.label.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            ImGui::TableSetColumnIndex(P(PC_CODE)); CellText(r.pkg.code.c_str());
            ImGui::TableSetColumnIndex(P(PC_SPECIAL)); CellText(r.pkg.special_code.c_str());
            ImGui::TableSetColumnIndex(P(PC_N)); ImGui::Text("%d", r.components);
            ImGui::TableSetColumnIndex(P(PC_PARTS));
            CellText((r.parts).c_str());
            if (ImGui::IsItemHovered() && !r.parts.empty()) {
                ImGui::BeginTooltip(); CellText(r.pkg.label.c_str()); ImGui::Separator();
                size_t p0 = 0; std::string s = r.parts;
                while (p0 < s.size()) { size_t p1 = s.find("), ", p0); std::string part = s.substr(p0, p1 == std::string::npos ? std::string::npos : p1 + 1 - p0);
                                        ImGui::BulletText("%s", part.c_str()); if (p1 == std::string::npos) break; p0 = p1 + 3; }
                ImGui::EndTooltip();
            }
            ImGui::TableSetColumnIndex(P(PC_TOTAL)); ImGui::TextColored(kColIn, "%s", Eur(r.total).c_str());
            ImGui::TableSetColumnIndex(P(PC_COST)); if (r.totalCost > 0.005) ImGui::TextColored(kColOut, "%s", Eur(r.totalCost).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(PC_CREATED)); CellText(ShowDate(r.pkg.created_at.substr(0, 10)).c_str());
            ImGui::TableSetColumnIndex(P(PC_ACT));
            if (ImGui::SmallButton("Νέα σύμβαση")) OpenContractForPackage(r.pkg.id);
            ImGui::PopID();
        }
        g.End();
    }
    DrawPager(g.pager, "pkgspg");
    }


}


// Service Detail: a service is an independent catalog entry -- it is NOT tied to any
// client. The window shows the service's own logistics (money in/out, owed, scheduled),
// then an analysis built purely from its payments: which clients paid/owe for it and
// every payment on it.
// ---------------------------------------------------------------------------------------------------------
// The viewer shared by a service and a package. It keeps two worlds apart:
//   1. charges to single clients (per client, and under a client the charges with what he paid and what it cost us)
//   2. joint charges (per building; open one to see its residents)
// plus who we paid for it. `svc` = the service, or the services of the package.
// ---------------------------------------------------------------------------------------------------------
struct EntityState {
    std::string from, to; int selClient = -1, selOp = -1;
    ListModel<DataConn::EntityClientRow> clients; ListModel<DataConn::ClientChargeRow> charges; ListModel<JointOp> ops;
};
static std::map<std::string, EntityState> g_entityState;
enum { EV_NAME, EV_N, EV_SVCS, EV_DUE, EV_PAID, EV_OWED, EV_COST, EV_PROFIT, EV_COUNT };
static const ListColDef kEntityClientCols[EV_COUNT] = {
    { "Πελάτης", ImGuiTableColumnFlags_WidthFixed, 230.0f, true },    { "Χρεώσεις", ImGuiTableColumnFlags_WidthFixed, 90.0f, true },
    { "Υπηρεσίες", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },  { "Χρεώθηκε", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },
    { "Εισπράξεις", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },    { "Οφειλές", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },
    { "Κόστος", ImGuiTableColumnFlags_WidthFixed, 110.0f, true },     { "Κέρδος", ImGuiTableColumnFlags_WidthFixed, 110.0f, true } };
enum { EJ_BLD, EJ_LABEL, EJ_DATE, EJ_TOTAL, EJ_PCT, EJ_COST, EJ_COUNT };
static const ListColDef kEntityOpCols[EJ_COUNT] = {
    { "Πολυκατοικία", ImGuiTableColumnFlags_WidthFixed, 200.0f, true }, { "Κοινόχρηστο", ImGuiTableColumnFlags_WidthFixed, 240.0f, true },
    { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },       { "Σύνολο", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
    { "Συμπληρώθηκε", ImGuiTableColumnFlags_WidthFixed, 170.0f, true }, { "Κόστος", ImGuiTableColumnFlags_WidthFixed, 100.0f, false } };

static void DrawFigureLine(const char* title, const DataConn::HomeFigures& f) {
    ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1.0f), "%s", title);
    ImGui::SameLine(); ImGui::TextDisabled(" χρεώθηκαν"); ImGui::SameLine(); ImGui::Text("%s", Eur(f.charged).c_str());
    ImGui::SameLine(); ImGui::TextDisabled("· εισπράχθηκαν"); ImGui::SameLine(); ImGui::TextColored(kColIn, "%s", Eur(f.collected).c_str());
    ImGui::SameLine(); ImGui::TextDisabled("· οφείλονται"); ImGui::SameLine(); ImGui::TextColored(f.owed > 0.005 ? kColOwed : kColMuted, "%s", Eur(f.owed).c_str());
    ImGui::SameLine(); ImGui::TextDisabled("· κόστος"); ImGui::SameLine(); ImGui::TextColored(kColOut, "%s", Eur(f.cost).c_str());
    ImGui::SameLine(); ImGui::TextDisabled("· κέρδος"); ImGui::SameLine(); ImGui::TextColored(f.profit() >= 0 ? kColIn : kColOut, "%s", Eur(f.profit()).c_str());
}

static void DrawEntityViewer(const std::string& key, const std::vector<int>& svc) {
    EntityState& S = g_entityState[key];
    S.clients.Init(EV_COUNT, {{EV_DUE, false}}, 10); S.charges.Init(CC_COUNT, {{CC_DATE, false}}, 10); S.ops.Init(EJ_COUNT, {{EJ_DATE, false}}, 10);
    ImGui::PushID(key.c_str());
    if (DrawDateRange("er", S.from, S.to)) { S.clients.g.pager.Reset(); S.charges.g.pager.Reset(); S.ops.g.pager.Reset(); S.selClient = -1; S.selOp = -1; }
    const std::string dk = key + "|" + S.from + "|" + S.to;
    {   // the service seen from the other side: what it gave us and cost us, and how often it was applied, month by month
        static std::map<std::string, Cached<std::vector<DataConn::ClientChargeRow>>> gc;
        const auto& rows = gc[key].get(dk, [&] { return g_app.conn->pageClientCharges(0, S.from, S.to, SortSpec{}, 0, 100000, svc); });
        ImGui::Spacing(); ImGui::TextDisabled("Στο διάστημα: %d εφαρμογές", (int)rows.size());
        DrawLineGraphs(("egr" + key).c_str(), rows, S.from, S.to);
    }

    // ---- 1. single clients
    {
        static std::map<std::string, Cached<DataConn::HomeFigures>> fc;
        const auto& f = fc[key].get(dk, [&] { return g_app.conn->entityFigures(svc, false, S.from, S.to); });
        ImGui::Spacing(); SectionTitle("Χρεώσεις σε μεμονωμένους πελάτες");
        DrawFigureLine("Μεμονωμένες:", f);
        S.clients.g.DrawClearFilters();
        const auto& pg = S.clients.LoadT(dk, [&](const SortSpec& s, int off, int lim) {
                return g_app.conn->entityClients(svc, S.from, S.to, MapSort(s, {{EV_NAME, 0}, {EV_N, 1}, {EV_SVCS, 2}, {EV_DUE, 3}, {EV_PAID, 4}, {EV_OWED, 5}, {EV_COST, 6}, {EV_PROFIT, 7}}), off, lim); },
            [&] { return g_app.conn->countEntityClients(svc, S.from, S.to); },
        [](const DataConn::EntityClientRow& r, int c) -> std::string { switch (c) { case EV_NAME: return r.name; case EV_N: return std::to_string(r.charges); case EV_SVCS: return std::to_string(r.services); case EV_DUE: return Eur(r.due); case EV_PAID: return Eur(r.paid); case EV_OWED: return Eur(r.balance); case EV_COST: return Eur(r.cost); case EV_PROFIT: return Eur(r.profit()); default: return ""; } }, EV_COUNT);
        if (pg.count == 0) ImGui::TextDisabled("Καμία χρέωση σε μεμονωμένους πελάτες σε αυτό το διάστημα.");
        else {
            S.clients.g.Numbers({ {EV_DUE, LN_MONEY, 0}, {EV_PAID, LN_MONEY, 1}, {EV_OWED, LN_MONEY, 2}, {EV_COST, LN_MONEY, -1}, {EV_PROFIT, LN_MONEY, 0} }); S.clients.g.RowParts({ "Καθαρό", "Οφείλουν" });
            S.clients.numOf = [](const DataConn::EntityClientRow& r, int c) -> double { return c == EV_DUE ? r.due : c == EV_PAID ? r.paid : c == EV_OWED ? r.balance : c == EV_COST ? r.cost : c == EV_PROFIT ? r.profit() : std::nan(""); };
            S.clients.dbTotals = [svc, fr = S.from, to = S.to] { const auto v = g_app.conn->sumEntityClients(svc, fr, to); return v.size() < 6 ? std::vector<double>{} :
                    ListDbSums({ {EV_DUE, v[1]}, {EV_PAID, v[2]}, {EV_OWED, v[3]}, {EV_COST, v[4]}, {EV_PROFIT, v[5]} }); };
            if (S.clients.g.Begin("entity_clients", "entclients", kEntityClientCols, EV_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, std::min(360.0f, ListView::HeightFor(S.clients.g.pager.total + (S.clients.g.SumRowShown() ? 1 : 0)))))) {
                auto P = [&](int c) { return S.clients.g.Pos(c); };
                for (auto& r : pg.rows) {
                    ImGui::PushID(r.user_id); S.clients.g.Row();
                    ImGui::TableSetColumnIndex(P(EV_NAME));
                    if (ImGui::Selectable(r.name.c_str(), S.selClient == r.user_id, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) { S.selClient = S.selClient == r.user_id ? -1 : r.user_id; S.charges.g.pager.Reset(); }
                    ImGui::TableSetColumnIndex(P(EV_N)); ImGui::Text("%d", r.charges);
                    ImGui::TableSetColumnIndex(P(EV_SVCS)); ImGui::Text("%d", r.services);
                    ImGui::TableSetColumnIndex(P(EV_DUE)); CellText(Eur(r.due).c_str());
                    ImGui::TableSetColumnIndex(P(EV_PAID)); ImGui::TextColored(kColIn, "%s", Eur(r.paid).c_str());
                    ImGui::TableSetColumnIndex(P(EV_OWED)); if (r.balance > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(r.balance).c_str()); else ImGui::TextDisabled("—");
                    ImGui::TableSetColumnIndex(P(EV_COST)); if (r.cost > 0.005) ImGui::TextColored(kColOut, "%s", Eur(r.cost).c_str()); else ImGui::TextDisabled("—");
                    ImGui::TableSetColumnIndex(P(EV_PROFIT)); ImGui::TextColored(r.profit() >= 0 ? kColIn : kColOut, "%s", Eur(r.profit()).c_str());
                    ImGui::PopID();
                }
                S.clients.g.End();
            }
            DrawPager(S.clients.g.pager, "entclpg");
            ImGui::TextDisabled("Κλικ σε πελάτη: οι χρεώσεις του με αυτό, και οι πληρωμές που έγιναν.");
        }
        if (S.selClient > 0) {
            ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1.0f), "Χρεώσεις του: %s", g_app.userName(S.selClient).c_str());
            ImGui::SameLine(); if (ImGui::SmallButton("Καρτέλα πελάτη")) OpenUserProfile(S.selClient);
            S.charges.g.DrawClearFilters();
            const auto& cg = S.charges.LoadT(dk + "|" + std::to_string(S.selClient), [&](const SortSpec& s, int off, int lim) {
                    return g_app.conn->pageClientCharges(S.selClient, S.from, S.to, MapSort(s, {{CC_DATE, 0}, {CC_SVC, 1}, {CC_DUE, 2}, {CC_PAID, 3}, {CC_OWED, 4}, {CC_COST, 5}, {CC_COSTPAID, 6}, {CC_PROFIT, 7}}), off, lim, svc); },
                [&] { return g_app.conn->countClientCharges(S.selClient, S.from, S.to, svc); },
        [](const DataConn::ClientChargeRow& r, int c) -> std::string { switch (c) { case CC_DATE: return DateGr(r.date); case CC_SVC: return r.service; case CC_DUE: return Eur(r.due); case CC_PAID: return Eur(r.paid); case CC_OWED: return Eur(r.balance); case CC_COST: return Eur(r.cost); case CC_COSTPAID: return Eur(r.costPaid); case CC_PROFIT: return Eur(r.profit()); default: return ""; } }, CC_COUNT);
            S.charges.g.Numbers({ {CC_DUE, LN_MONEY, 0}, {CC_PAID, LN_MONEY, 1}, {CC_OWED, LN_MONEY, 2}, {CC_COST, LN_MONEY, -1}, {CC_COSTPAID, LN_MONEY, 0}, {CC_PROFIT, LN_MONEY, 0} }); S.charges.g.RowParts({ "Καθαρό", "Οφείλουν" });
            S.charges.numOf = [](const DataConn::ClientChargeRow& r, int c) -> double { return c == CC_DUE ? r.due : c == CC_PAID ? r.paid : c == CC_OWED ? r.balance : c == CC_COST ? r.cost : c == CC_COSTPAID ? r.costPaid : c == CC_PROFIT ? r.profit() : std::nan(""); };
            S.charges.dbTotals = [svc, cl = S.selClient, fr = S.from, to = S.to] { const auto v = g_app.conn->sumClientCharges(cl, fr, to, svc); return v.size() < 6 ? std::vector<double>{} :
                    ListDbSums({ {CC_DUE, v[0]}, {CC_PAID, v[1]}, {CC_OWED, v[2]}, {CC_COST, v[3]}, {CC_COSTPAID, v[4]}, {CC_PROFIT, v[5]} }); };
            if (S.charges.g.Begin("entity_charges", "entcharges", kClientChargeCols, CC_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, std::min(340.0f, ListView::HeightFor(S.charges.g.pager.total + (S.charges.g.SumRowShown() ? 1 : 0)))))) {
                auto P = [&](int c) { return S.charges.g.Pos(c); };
                for (auto& r : cg.rows) {
                    ImGui::PushID(r.charge_id); S.charges.g.Row();
                    ImGui::TableSetColumnIndex(P(CC_DATE));
                    if (ImGui::Selectable(DateGr(r.date).c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) OpenPaymentView(r.charge_id);
                    ImGui::TableSetColumnIndex(P(CC_SVC)); CellText(r.service.c_str());
                    ImGui::TableSetColumnIndex(P(CC_DUE)); CellText(Eur(r.due).c_str());
                    ImGui::TableSetColumnIndex(P(CC_PAID)); ImGui::TextColored(kColIn, "%s", Eur(r.paid).c_str());
                    ImGui::TableSetColumnIndex(P(CC_OWED)); if (r.balance > 0.005) { ImGui::TextColored(kColOwed, "%s", Eur(r.balance).c_str()); } else ImGui::TextDisabled("%s", Eur(0.0).c_str());
                    ImGui::TableSetColumnIndex(P(CC_COST)); if (r.cost > 0.005) ImGui::TextColored(kColOut, "%s", Eur(r.cost).c_str()); else ImGui::TextDisabled("%s", Eur(0.0).c_str());
                    ImGui::TableSetColumnIndex(P(CC_COSTPAID)); if (r.cost > 0.005) ImGui::TextColored(kColOut, "%s", Eur(r.costPaid).c_str()); else ImGui::TextDisabled("%s", Eur(0.0).c_str());
                    ImGui::TableSetColumnIndex(P(CC_PROFIT)); ImGui::TextColored(r.profit() >= 0 ? kColIn : kColOut, "%s", Eur(r.profit()).c_str());
                    ImGui::PopID();
                }
                S.charges.g.End();
            }
            DrawPager(S.charges.g.pager, "entchpg");
        }
    }

    // ---- 2. joint charges: per building, residents when one is opened
    {
        static std::map<std::string, Cached<DataConn::HomeFigures>> fc;
        const auto& f = fc[key].get(dk, [&] { return g_app.conn->entityFigures(svc, true, S.from, S.to); });
        ImGui::Spacing(); SectionTitle("Ως κοινόχρηστο (ανά πολυκατοικία)");
        DrawFigureLine("Κοινόχρηστα:", f);
        S.ops.g.DrawClearFilters();
        const auto& og = S.ops.LoadT(dk, [&](const SortSpec& s, int off, int lim) {
                return g_app.conn->pageJointOps(0, "", MapSort(s, {{EJ_BLD, 1}, {EJ_LABEL, 2}, {EJ_DATE, 0}, {EJ_TOTAL, 4}, {EJ_PCT, 7}}), off, lim, false, svc, S.from, S.to); },
            [&] { return g_app.conn->countJointOps(0, "", nullptr, nullptr, false, svc, S.from, S.to); },
        [](const JointOp& o, int c) -> std::string { switch (c) { case EJ_BLD: return o.building_address; case EJ_LABEL: return o.label; case EJ_DATE: return DateGr(o.op_date); case EJ_TOTAL: return Eur(o.total); case EJ_PCT: return ListNum(o.total > 0.005 ? std::min(100.0, o.paid / o.total * 100.0) : 100.0) + "%"; default: return ""; } }, EJ_COUNT);
        if (og.count == 0) ImGui::TextDisabled("Δεν έχει χρεωθεί ως κοινόχρηστο σε αυτό το διάστημα.");
        else {
            S.ops.g.Numbers({ {EJ_TOTAL, LN_MONEY, true} });
            S.ops.numOf = [](const JointOp& o, int c) -> double { return c == EJ_TOTAL ? o.total : std::nan(""); };
            S.ops.dbTotals = [svc, fr = S.from, to = S.to] { double tot = 0; g_app.conn->countJointOps(0, "", &tot, nullptr, false, svc, fr, to); return ListDbSums({ {EJ_TOTAL, tot} }); };
            if (S.ops.g.Begin("entity_ops", "entops", kEntityOpCols, EJ_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, std::min(320.0f, ListView::HeightFor(S.ops.g.pager.total + (S.ops.g.SumRowShown() ? 1 : 0)))))) {
                auto P = [&](int c) { return S.ops.g.Pos(c); };
                for (auto& o : og.rows) {
                    ImGui::PushID(o.id); S.ops.g.Row();
                    ImGui::TableSetColumnIndex(P(EJ_BLD));
                    if (ImGui::Selectable(o.building_address.empty() ? "—" : o.building_address.c_str(), S.selOp == o.id, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) S.selOp = S.selOp == o.id ? -1 : o.id;
                    ImGui::TableSetColumnIndex(P(EJ_LABEL)); CellText(o.label.c_str());
                    ImGui::TableSetColumnIndex(P(EJ_DATE)); CellText(DateGr(o.op_date).c_str());
                    ImGui::TableSetColumnIndex(P(EJ_TOTAL)); CellText(Eur(o.total).c_str());
                    ImGui::TableSetColumnIndex(P(EJ_PCT));
                    { double pct = o.total > 0.005 ? std::min(100.0, o.paid / o.total * 100.0) : 100.0; char b[32]; std::snprintf(b, sizeof(b), "%.0f%%", pct);
                      ImGui::PushStyleColor(ImGuiCol_PlotHistogram, pct >= 99.995 ? ImVec4(0.30f, 0.70f, 0.45f, 1) : ImVec4(0.85f, 0.60f, 0.25f, 1));
                      ImGui::ProgressBar((float)(pct / 100.0), ImVec2(-1, 0), b); ImGui::PopStyleColor(); }
                    ImGui::TableSetColumnIndex(P(EJ_COST));
                    { static std::map<int, Cached<double>> cc; double cst = cc[o.id].get("", [&] { return g_app.conn->getJointOpCost(o.id); });
                      if (cst > 0.005) ImGui::TextColored(kColOut, "%s", Eur(cst).c_str()); else ImGui::TextDisabled("—"); }
                    ImGui::PopID();
                }
                S.ops.g.End();
            }
            DrawPager(S.ops.g.pager, "entoppg");
            ImGui::TextDisabled("Κλικ σε κοινόχρηστο: οι ένοικοι και οι πληρωμές τους.");
            if (S.selOp > 0) {
                static std::map<int, Cached<std::pair<JointOp, std::vector<JointShare>>>> sc;
                const auto& d = sc[S.selOp].get("", [&] { return std::make_pair(g_app.conn->getJointOpById(S.selOp), g_app.conn->getJointShares(S.selOp)); });
                ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1.0f), "%s · %s", ShowDate(d.first.label).c_str(), d.first.building_address.c_str());
                ImGui::SameLine(); if (ImGui::SmallButton("Άνοιγμα κοινοχρήστου")) OpenJointView(S.selOp);
                {
                    static const ListColDef cols[5] = { LC("Διαμέρισμα"), LC("Ένοικος"), LC("Μερίδιο"), LC("Εισπράξεις"), LC("Οφειλές") };
                    static std::map<int, ListView> gs; ListView& g = gs[S.selOp];
                    std::vector<JointShare> shares; for (auto& s : d.second) if (s.included) shares.push_back(s);
                    auto leftOf = [](const JointShare& s) { return MoneySub(s.amount, std::min(s.paid, s.amount)); };
                    auto text = [&](const JointShare& s, int c) -> std::string {
                        switch (c) { case 0: return s.apartment_label; case 1: return s.user_name; case 2: return Eur(s.amount); case 3: return Eur(std::min(s.paid, s.amount)); default: return Eur(leftOf(s)); } };
                    auto cell = [&](const JointShare& s, int c) {
                        switch (c) {
                            case 0: CellText(s.apartment_label.c_str()); break;
                            case 1: CellText(s.user_name.c_str()); break;
                            case 2: CellText(Eur(s.amount).c_str()); break;
                            case 3: ImGui::TextColored(kColIn, "%s", Eur(std::min(s.paid, s.amount)).c_str()); break;
                            default: if (leftOf(s) > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(leftOf(s)).c_str()); else ImGui::TextDisabled("—"); } };
                    auto text_num_entshares = [&](const JointShare& s, int c) -> double {
                        switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return (double)(s.amount); case 3: return (double)(std::min(s.paid, s.amount)); default: return std::nan(""); }  return std::nan(""); };
                    g.Numbers({ {2, LN_MONEY, true}, {3, LN_MONEY, false} });
                    DrawMiniListN("entshares", g, cols, 5, shares, text, cell, [](const JointShare& s) { if (s.user_id > 0) OpenUserProfile(s.user_id); }, text_num_entshares);
                }
            }
        }
    }

    // ---- 3. who we paid for it
    {
        static std::map<std::string, Cached<std::vector<DataConn::PartnerStat>>> pc;
        const auto& ps = pc[key].get(dk, [&] { return g_app.conn->entityPartners(svc, S.from, S.to); });
        if (kWeOwePartners) { ImGui::Spacing(); SectionTitle("Κόστος: σε ποιους πληρώσαμε"); }
        if (!kWeOwePartners) {}
        else if (ps.empty()) ImGui::TextDisabled("Δεν υπάρχει καταχωρημένο κόστος.");
        else {
            static ListView g; static const ListColDef cols[5] = { LC("Συνεργάτης"), LC("Δουλειές"), LC("Κόστος"), LC("Πληρώθηκε"), LC("Οφείλεται") };
            auto text = [](const DataConn::PartnerStat& x, int c) -> std::string { switch (c) { case 0: return x.name; case 1: return std::to_string(x.jobs); case 2: return Eur(x.cost); case 3: return Eur(x.paid); default: return Eur(x.owedNow); } };
            auto text_num_entpartners = [&](const DataConn::PartnerStat& x, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return (double)(x.jobs); case 2: return (double)(x.cost); case 3: return (double)(x.paid); default: return std::nan(""); }  return std::nan(""); };
            g.Numbers({ {1, LN_INT, false}, {2, LN_MONEY, true}, {3, LN_MONEY, false} });
            DrawMiniListN("entpartners", g, cols, 5, ps, text, [&](const DataConn::PartnerStat& x, int c) {
                if (c == 0) { if (LinkCell(x.name)) OpenPartnerProfile(x.partner_id); } else if (c == 3) ImGui::TextColored(kColOut, "%s", Eur(x.paid).c_str());
                else if (c == 4) { if (x.owedNow > 0.005) ImGui::TextColored(kColWeOwe, "%s", Eur(x.owedNow).c_str()); else ImGui::TextDisabled("—"); }
                else CellText(text(x, c).c_str()); }, [](const DataConn::PartnerStat&) {}, text_num_entpartners);
        }
    }
    ImGui::PopID();
}

void DrawServiceDetailWindow() {
    std::vector<int> ids = g_detailServiceIds;
    for (size_t i = 0; i < ids.size(); ++i) {
        int sid = ids[i];
        Service s = g_app.conn->getServiceById(sid);
        bool open = true;
        ImGuiIO& io = ImGui::GetIO();
        float cascade = (float)i * 26.0f;
        std::string title = "Καρτέλα υπηρεσίας: " + s.label + "###service_" + std::to_string(sid);
        ImGui::SetNextWindowSize(ImVec2(900, 700), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 940.0f - cascade, 70.0f + cascade), ImGuiCond_FirstUseEver);
        ImGui::Begin(title.c_str(), &open);
        if (ImGui::Button("Χρέωση")) { OpenQuickCharge(-1, 0, s.id); open = false; }     // the card makes way for Χρέωση
        DrawAnalysis("s" + std::to_string(sid), 0, {sid}, false, 0, [&] {
            DrawDetailsBox("sdet", "Στοιχεία υπηρεσίας", {
                { "Υπηρεσία", s.label }, { "ΚΩΔ", s.code },
                { "Προτεινόμενη τιμή", s.suggested_price > 0.005 ? Eur(s.suggested_price) : std::string() }, kWeOwePartners ? std::pair<std::string, std::string>{ "Κόστος για εμάς", s.cost_price > 0.005 ? Eur(s.cost_price) : std::string() }
                                 : std::pair<std::string, std::string>{ "Προτεινόμενος συνεργάτης", s.partner_name },
                { "Εκκαθαρισμένη", s.settled ? "Ναι" : "Όχι" },
                { "DB ID", std::to_string(s.id) }, { "Ημ/νία Εισαγωγής", ShowDate(s.created_at) },
                { "Σημειώσεις", s.extra_notes } }, [&] {
                g_serviceDialogIsEdit = true; g_serviceDialogId = s.id;
                sb_label.set(s.label); sb_code.set(s.code); sb_notes.set(s.extra_notes); sb_price = s.suggested_price; sb_cost = s.cost_price; sb_settled = s.settled;
                { double sp = -1, sv = 24; sb_splitOn = g_app.conn->getServiceSplit(s.id, sp, sv); sb_splitPct = sb_splitOn ? (float)sp : 60.0f; sb_splitVat = (float)sv; }
                g_showServiceDialog = true; });
            ImGui::Spacing();
            // the store products this service uses today (only today's: what it used before is on each product's card)
            static std::map<int, Cached<std::vector<DataConn::StoreItem>>> pc;
            const auto& prods = pc[sid].get(std::to_string(sid), [sid] { std::vector<DataConn::StoreItem> v;
                for (auto& x : g_app.conn->getServiceItems(sid)) { DataConn::StoreItem it = g_app.conn->getStoreItem(x.item_id); it.suggested_cost = x.qty; v.push_back(it); }   // (suggested_cost holds the qty per charge here)
                return v; });
            ImGui::TextDisabled("Προϊόντα αποθήκης:");
            if (prods.empty()) { ImGui::SameLine(); ImGui::TextDisabled("κανένα"); }
            for (auto& p : prods) {
                ImGui::SameLine(); ImGui::PushID(p.id);
                if (LinkCell(p.name + (std::abs(p.suggested_cost - 1.0) > 1e-9 ? " ×" + QtyStr(p.suggested_cost) : std::string()))) OpenStoreCard(p.id);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s ανά χρέωση · απόθεμα %s%s", QtyStr(p.suggested_cost).c_str(), QtyStr(p.stock).c_str(), p.low() ? " (χαμηλό)" : "");
                ImGui::PopID();
            }
            {   // the packages it is part of
                std::string in; for (auto& ms : g_app.conn->getMasterServices()) for (auto& c : g_app.conn->getMasterServiceComponents(ms.id)) if (c.id == sid) in += (in.empty() ? "" : ", ") + ms.label + (c.qty > 1 ? " (×" + std::to_string(c.qty) + ")" : std::string());
                ImGui::TextDisabled("Σε πακέτα:"); ImGui::SameLine(); if (in.empty()) ImGui::TextDisabled("κανένα"); else ImGui::TextWrapped("%s", in.c_str());
            }
        });
        ImGui::End();
        if (!open) g_detailServiceIds.erase(std::remove(g_detailServiceIds.begin(), g_detailServiceIds.end(), sid), g_detailServiceIds.end());
    }
}

// ---- a package's card: the package itself, edited right there and saved once. 0 = a new one, made with the same form
namespace {
struct PkgForm {
    TextBuf name, code, special; std::vector<CtLine> lines; std::string was, wasServices, wasProducts, err; std::string oName, oCode, oSpecial; double oTotal = 0; long long ver = -1; bool active = true;
    std::string key() const {                       // all of it, to tell whether something changed
        std::string k = VTrim(name.str()) + "\x1f" + VTrim(code.str()) + "\x1f" + VTrim(special.str());
        for (auto& l : lines) { k += "\x1f" + std::to_string(l.sid) + ":" + std::to_string(l.qty) + ":" + std::to_string(l.cents()); for (int t = 0; t < l.qty; t++) k += "," + std::to_string(t < (int)l.part.size() && l.part[t] > 0 ? l.part[t] : -1);
            if (l.itemsSet) { k += "|p"; for (auto& x : l.items) k += "," + std::to_string(x.item_id) + ":" + (x.total >= 0 ? "=" + QtyStr(x.total) : QtyStr(x.each)); } }
        return k; }
    std::string services() const { std::string t; for (auto& l : lines) t += (t.empty() ? "" : ", ") + (l.sid > 0 ? g_app.serviceLabel(l.sid) : std::string("—")) + (l.qty > 1 ? " ×" + std::to_string(l.qty) : "") + " " + Eur(FromCents(l.cents())); return t; }
    double total() const { long long c = 0; for (auto& l : lines) c += l.cents(); return FromCents(c); }
    void load(int id) {
        *this = PkgForm{}; ver = g_app.conn->dataVersion(); active = id == 0;
        if (id > 0) { name.set(g_app.conn->getPackageLabel(id)); for (auto& m : g_app.conn->getMasterServices()) if (m.id == id) { active = true; code.set(m.code); special.set(m.special_code); } }
        lines = id > 0 ? CtOfPackage(id) : std::vector<CtLine>(1);
        was = key(); wasServices = id > 0 ? services() : "-"; wasProducts = CtProducts(lines); oName = id > 0 ? name.str() : "-"; oCode = code.str(); oSpecial = special.str(); oTotal = total();
    }
};
std::map<int, PkgForm> g_pkgForms;
}
static void ClosePackageView(int id) { g_pkgViewIds.erase(std::remove(g_pkgViewIds.begin(), g_pkgViewIds.end(), id), g_pkgViewIds.end()); }
static void DrawPackageForm(int id) {
    auto found = g_pkgForms.find(id); if (found == g_pkgForms.end()) { found = g_pkgForms.emplace(id, PkgForm{}).first; found->second.load(id); }
    PkgForm& f = found->second; const bool changed = f.key() != f.was;
    if (!changed && f.ver != g_app.conn->dataVersion()) { const std::string e = f.err; f.load(id); f.err = e; }       // changed elsewhere, nothing written here
    if (!f.active) ImGui::TextColored(kColOwed, "Το πακέτο έχει αποσυρθεί.");
    ImGui::BeginDisabled(!f.active);
    ImGui::SetNextItemWidth(420); UiInputText("Όνομα πακέτου", f.name.data, sizeof(f.name.data));
    ImGui::SetNextItemWidth(160); UiInputText("ΚΩΔ", f.code.data, sizeof(f.code.data)); ImGui::SameLine();
    ImGui::SetNextItemWidth(160); UiInputText("Ειδικός κωδικός", f.special.data, sizeof(f.special.data));
    ImGui::Spacing(); ImGui::TextDisabled("Προτεινόμενα για κάθε νέα σύμβαση, όπου αλλάζουν ελεύθερα:");
    long long sum = 0; bool ok = CtEditLines("pkglines", f.lines, sum);
    ImGui::TextColored(kColLink, "Σύνολο: %s", Eur(FromCents(sum)).c_str());
    if (VTrim(f.name.str()).empty()) ok = false;
    if (!f.err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(f.err).c_str());
    ImGui::Spacing();
    ImGui::BeginDisabled(!ok || !changed);
    if (FormButton(id > 0 ? "Αποθήκευση" : "Δημιουργία πακέτου", ImVec2(id > 0 ? 150.0f : 200.0f, 0))) {
        f.err.clear(); std::vector<FieldDiff> d; const std::string n = VTrim(f.name.str()), c = VTrim(f.code.str()), sc = VTrim(f.special.str());
        DiffAdd(d, "Όνομα", f.oName, n); DiffAdd(d, "ΚΩΔ", f.oCode, c); DiffAdd(d, "Ειδικός κωδικός", f.oSpecial, sc); DiffAdd(d, "Υπηρεσίες", f.wasServices, f.services()); DiffAdd(d, "Σύνολο", Eur(f.oTotal), Eur(f.total()));
        DiffAdd(d, "Προϊόντα", f.wasProducts, CtProducts(f.lines));
        if (d.empty()) d.push_back({ "Συνεργάτες / προϊόντα", "όπως ήταν", "άλλαξαν" });
        RequestConfirm(id > 0 ? "Αλλαγή πακέτου" : "Νέο πακέτο", d, [id, n, c, sc, lines = CtOut(f.lines)] {
            const int made = id > 0 ? (g_app.conn->savePackage(id, n, c, sc, lines) ? id : -1) : g_app.conn->createPackage(n, c, sc, lines);
            if (made <= 0) { g_pkgForms[id].err = g_app.conn->takeLastError(); return; }
            g_pkgForms.erase(id); g_app.reloadServices();
            if (id == 0) { ClosePackageView(0); OpenPackageView(made); }
        });
    }
    ImGui::EndDisabled();
    if (changed && id > 0) { ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) f.load(id); }
    if (id == 0) { ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) { g_pkgForms.erase(0); ClosePackageView(0); ImGui::EndDisabled(); return; } }
    if (id > 0 && f.active) DeleteButtonBottomRight("Απόσυρση πακέτου", "Πακέτο", f.oName, nullptr, [id]() -> std::string {
        if (!g_app.conn->removeMasterService(id)) return g_app.conn->takeLastError();
        g_pkgForms.erase(id); ClosePackageView(id); g_app.reloadServices(); return ""; }, [] {});
    ImGui::EndDisabled();
}
void DrawPackageViewWindow() {
    std::vector<int> ids = g_pkgViewIds;
    for (size_t i = 0; i < ids.size(); ++i) {
        int pid = ids[i];
        std::string label = g_app.conn->getPackageLabel(pid);
        bool open = true;
        ImGuiIO& io = ImGui::GetIO();
        float cascade = (float)i * 26.0f;
        ImGui::SetNextWindowSize(ImVec2(1020, 560), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(std::max(0.0f, io.DisplaySize.x - 1060.0f - cascade), 60.0f + cascade), ImGuiCond_FirstUseEver);
        ImGui::Begin(((pid > 0 ? "Καρτέλα πακέτου: " + label : std::string("Νέο πακέτο")) + "###package_" + std::to_string(pid)).c_str(), &open);
        if (pid == 0) { DrawPackageForm(0); ImGui::End(); if (!open) ClosePackageView(0); continue; }
        // packages are made for contracts now: the card is the package itself and the contracts made with it (its statistics
        // are out for now: each contract has its own quantities and prices)
        if (ImGui::Button("Νέα σύμβαση με αυτό")) { OpenContractForPackage(pid); open = false; }
        if (ImGui::BeginTabBar("pkgtabs")) {
            if (ImGui::BeginTabItem("Επισκόπηση")) {
                DrawPackageForm(pid);
                ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Ενέργειες")) {
                static std::map<int, Cached<std::vector<DataConn::Contract>>> cc;
                const auto& cs = cc[pid].get(std::to_string((long long)g_app.conn->dataVersion()), [&] {
                    std::vector<DataConn::Contract> v;
                    for (auto& k : g_app.conn->pageContracts(0, 0, "", {}, 0, 1000000)) if (k.source_type == "package" && k.source_id == pid) v.push_back(k);
                    return v; });
                ImGui::TextDisabled("Οι συμβάσεις που έγιναν με αυτό το πακέτο. Κλικ: η καρτέλα της σύμβασης.");
                if (cs.empty()) ImGui::TextDisabled("Καμία σύμβαση ακόμα.");
                else {
                    using K = DataConn::Contract; static std::map<int, ListView> kgs; ListView& kg = kgs[pid];
                    static const ListColDef kc[] = { LC("Πελάτης"), LC("Σύμβαση"), LC("Έναρξη"), LC("Τιμή"), LC("Πληρώθηκαν"), LC("Οφείλονται") };
                    auto kt = [](const K& k, int c) -> std::string { switch (c) { case 0: return k.user_name; case 1: return k.label; case 2: return DateGr(k.start_date); case 3: return Eur(k.total); case 4: return Eur(k.collected); default: return ToCents(k.owedNow) > 0 ? Eur(k.owedNow) : std::string("—"); } };
                    kg.Numbers({ {3, LN_MONEY, 0}, {4, LN_MONEY, 1}, {5, LN_MONEY, 2} }); kg.RowParts({ "Πληρώθηκαν", "Οφείλονται" });
                    DrawMiniListN("package_contracts", kg, kc, 6, cs, kt, [&](const K& k, int c) {
                        if (c < 2) { if (LinkCell(kt(k, c))) OpenContractView(k.id); }
                        else if (c == 4) ImGui::TextColored(kColIn, "%s", Eur(k.collected).c_str());
                        else if (c == 5) { if (ToCents(k.owedNow) > 0) ImGui::TextColored(kColOwed, "%s", Eur(k.owedNow).c_str()); else ImGui::TextDisabled("—"); }
                        else CellText(kt(k, c).c_str()); }, [](const K& k) { OpenContractView(k.id); },
                        [](const K& k, int c) -> double { return c == 3 ? k.total : c == 4 ? k.collected : c == 5 ? k.owedNow : std::nan(""); });
                }
                ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        ImGui::End();
        if (!open) ClosePackageView(pid);
    }
}