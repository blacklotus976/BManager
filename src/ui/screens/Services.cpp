// Υπηρεσίες and Πακέτα Υπηρεσιών: lists, forms, the service / package cards.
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
static double sb_cost = 0.0;                    // what the service costs us by default (€), 0 = not set
static bool sb_splitOn = false; static float sb_splitPct = 60.0f, sb_splitVat = 24.0f;   // suggested split for «χωρίς κόστος τώρα → Εκκαθάριση»
// "Χρήση υπάρχουσας υπηρεσίας" -- per the client ("we won't have a million oil
// services for a million users, but one oil, and opening it will say to which
// users is applied distinctly"), creating a brand-new services row should not
// be the only/default path: joining an existing one (just adding a
// service_users row for this owner) is offered at least as prominently.
static bool sb_joinExisting = false;
static int sb_existingServiceId = -1;
// Package (master-service) creation mode -- see sb_pkgSelected below.
static bool sb_isPackage = false;
// When true (set by a profile drill-in), the owner radio list is hidden -- the
// owner is already fixed by the context that opened the dialog.
static bool sb_lockOwner = false;
static TextBuf sb_pkgLabel;
static std::vector<char> sb_pkgSelected; // parallel to g_app.services
static TextBuf sb_pkgNewServiceLabel;
static double sb_pkgNewServicePrice = 0.0;

static std::vector<DataConn::ServiceItem> sb_items;   // store items this service uses (per charge)
static int sb_itemsFor = -2;

void ResetServiceDialogFields() {
    sb_items.clear(); sb_itemsFor = -1;
    sb_label.set(""); sb_notes.set(""); sb_code.set(""); sb_price = 0.0; sb_cost = 0.0; sb_splitOn = false; sb_splitPct = 60.0f; sb_splitVat = 24.0f;
    sb_joinExisting = false; sb_existingServiceId = g_app.services.empty() ? -1 : g_app.services[0].id;
    sb_isPackage = false; sb_lockOwner = false;
    sb_pkgLabel.set(""); sb_pkgNewServiceLabel.set("");
    sb_pkgSelected.assign(g_app.services.size(), 0);
}

// Package (master-service) content of the Add Service dialog: a label input,
// a checkbox-list multi-select of EXISTING services (same UX shape as
// DrawJointDialog's roster picker), plus an inline "+ Νέα Υπηρεσία" to create
// a brand-new component service on the spot if the one they want doesn't
// exist yet (mirrors DrawJointDialog's inline "+ Νέος" user creation).
static void DrawPackageServiceForm() {
    ImGui::InputText("Ετικέτα πακέτου", sb_pkgLabel.data, sizeof(sb_pkgLabel.data));
    ImGui::Separator();
    ImGui::Text("Επιλογή υπηρεσιών που περιλαμβάνει το πακέτο:");
    if (sb_pkgSelected.size() != g_app.services.size()) sb_pkgSelected.assign(g_app.services.size(), 0);
    ImGui::BeginChild("pkgsvcpick", ImVec2(0, 140), true);
    for (size_t i = 0; i < g_app.services.size(); i++) {
        bool v = sb_pkgSelected[i] != 0;
        if (ImGui::Checkbox(g_app.services[i].label.c_str(), &v)) sb_pkgSelected[i] = v ? 1 : 0;
    }
    ImGui::EndChild();

    ImGui::TextDisabled("Δεν βρίσκετε την υπηρεσία; Δημιουργήστε μία νέα:");
    ImGui::SetNextItemWidth(220);
    ImGui::InputTextWithHint("##pkgnewsvc", "Νέα υπηρεσία (π.χ. Πετρέλαιο)", sb_pkgNewServiceLabel.data, sizeof(sb_pkgNewServiceLabel.data));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90);
    InputMoney("€##pkgnewprice", &sb_pkgNewServicePrice);
    ImGui::SameLine();
    if (ImGui::Button("+ Νέα Υπηρεσία") && sb_pkgNewServicePrice >= 0.0) {
        std::string lbl = sb_pkgNewServiceLabel.str();
        if (!lbl.empty()) {
            Service ns; ns.label = lbl; ns.suggested_price = sb_pkgNewServicePrice;
            // A brand-new catalog service still needs at least one owner to exist
            // (service_users has no "ownerless" concept) -- default to the first
            // user; owners can be adjusted afterward like any other service.
            int newId = g_app.conn->addServiceGetId(-1, ns);   // shown in the package's list right away; the package itself is confirmed on save
            g_app.reloadServices();
            sb_pkgSelected.assign(g_app.services.size(), 0);
            if (newId >= 0) {
                for (size_t i = 0; i < g_app.services.size(); i++)
                    if (g_app.services[i].id == newId) sb_pkgSelected[i] = 1;
            }
            sb_pkgNewServiceLabel.set(""); sb_pkgNewServicePrice = 0.0;
        }
    }
}

// a suggested price as the start of a money field: empty when the service has none (the amount is then typed)
std::string SuggestedMoney(double v) { return v > 0.005 ? FormatMoney(v) : std::string(); }

void DrawServiceDialog() {
    if (g_showServiceDialog && !g_serviceDialogWasOpen) {
        ImGui::OpenPopup("Στοιχεία Υπηρεσίας");
    }
    g_serviceDialogWasOpen = g_showServiceDialog;
    if (!g_showServiceDialog) { sb_itemsFor = -2; return; }
    ImGui::SetNextWindowSize(ImVec2(460, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal("Στοιχεία Υπηρεσίας", g_showServiceDialog, ImGuiWindowFlags_AlwaysAutoResize, []() {
        std::vector<FieldDiff> d; if (!g_serviceDialogIsEdit) return d;
        Service o = g_app.conn->getServiceById(g_serviceDialogId);
        DiffAdd(d, "Ετικέτα", o.label, sb_label.str()); DiffAdd(d, "ΚΩΔ", o.code, sb_code.str()); DiffAdd(d, "Σημειώσεις", o.extra_notes, sb_notes.str());
        if (std::fabs(o.suggested_price - sb_price) > 0.004) {
            char a[32], b[32]; std::snprintf(a, sizeof(a), "%s", Eur(o.suggested_price).c_str()); std::snprintf(b, sizeof(b), "%s", Eur(sb_price).c_str());
            d.push_back({"Τιμή", a, b});
        }
        if (std::fabs(o.cost_price - sb_cost) > 0.004) d.push_back({"Κόστος", Eur(o.cost_price), Eur(sb_cost)});
        return d; })) {
        if (!g_serviceDialogIsEdit) {
            ImGui::Checkbox("Πακέτο (πολλαπλές υπηρεσίες)", &sb_isPackage);
            ImGui::Separator();
        }
        if (sb_isPackage && !g_serviceDialogIsEdit) {
            DrawPackageServiceForm();
            ImGui::Spacing();
            int selCount = 0; for (char c : sb_pkgSelected) if (c) selCount++;
            if (selCount == 0) ImGui::TextColored(ImVec4(1,0.5f,0.3f,1), "Επιλέξτε τουλάχιστον 1 υπηρεσία.");
            ImGui::BeginDisabled(selCount == 0 || sb_pkgLabel.str().empty());
            if (ImGui::Button("Δημιουργία Πακέτου", ImVec2(180, 0))) {
                std::string label = sb_pkgLabel.str();
                std::vector<int> serviceIds;
                for (size_t i = 0; i < sb_pkgSelected.size(); i++) if (sb_pkgSelected[i]) serviceIds.push_back(g_app.services[i].id);
                RequestConfirm("Νέο πακέτο υπηρεσιών", { {"Ετικέτα", "-", label}, {"Υπηρεσίες", "-", std::to_string(serviceIds.size())} },
                    [label, serviceIds]() {
                        int mid = g_app.conn->addMasterService(label);
                        if (mid >= 0) for (int sid : serviceIds) g_app.conn->addMasterServiceComponent(mid, sid);
                        g_app.reloadServices();
                        g_app.reloadJoint();
                    });
                g_showServiceDialog = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Ακύρωση", ImVec2(150, 0))) { g_showServiceDialog = false; ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
            return;
        }

        // A service is an independent catalog entry: only its own attributes here.
        ImGui::InputText("Ετικέτα", sb_label.data, sizeof(sb_label.data));
        ImGui::InputTextWithHint("ΚΩΔ", "ο δικός σας κωδικός (προαιρετικά)", sb_code.data, sizeof(sb_code.data));
        ImGui::InputTextMultiline("Σημειώσεις", sb_notes.data, sizeof(sb_notes.data), ImVec2(0, 60));
        if (g_serviceDialogIsEdit) ImGui::TextDisabled("ID (της βάσης): %d", g_serviceDialogId);
        InputMoney("Προτεινόμενη τιμή (€)", &sb_price);
        InputMoney("Κόστος για εμάς (€)", &sb_cost);
        ImGui::TextDisabled("Προαιρετικά: τιμή και κόστος είναι μόνο προτάσεις· κάθε χρέωση ξεκινά με αυτά και αλλάζουν.");
        ImGui::Checkbox("Προτεινόμενη μοιρασιά με συνεργάτη (εκκαθάριση)", &sb_splitOn);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Για χρεώσεις «χωρίς κόστος τώρα»: το ποσοστό του συνεργάτη και ο ΦΠΑ που προτείνονται (αλλάζουν σε κάθε χρέωση).");
        if (sb_splitOn) {
            ImGui::SetNextItemWidth(120); ImGui::InputFloat("% συνεργάτη##svsplit", &sb_splitPct, 0, 0, "%.2f");
            ImGui::SameLine(); ImGui::SetNextItemWidth(100); ImGui::InputFloat("ΦΠΑ %##svvat", &sb_splitVat, 0, 0, "%.2f");
            sb_splitPct = std::clamp(sb_splitPct, 0.0f, 100.0f); sb_splitVat = std::clamp(sb_splitVat, 0.0f, 100.0f);
        }
        if (g_serviceDialogIsEdit && sb_itemsFor != g_serviceDialogId) { sb_items = g_app.conn->getServiceItems(g_serviceDialogId); sb_itemsFor = g_serviceDialogId; }
        ImGui::SeparatorText("Προϊόντα αποθήκης που χρησιμοποιεί");
        ImGui::TextDisabled("Ποσότητα ανά χρέωση. Προτείνεται όταν χρεώνεται η υπηρεσία· δεν αλλάζει την τιμή της.");
        DrawItemQtyList(sb_items, true);
        { DataConn::ServiceItem add; if (PickStoreItem("svcitem", add)) { bool has = false; for (auto& x : sb_items) has |= x.item_id == add.item_id; if (!has) sb_items.push_back(add); } }
        ImGui::Spacing();
        const bool badPrice = sb_price < 0.0 || sb_cost < 0.0;
        if (badPrice) ImGui::TextColored(ImVec4(1,0.5f,0.3f,1), "Τιμή και κόστος δεν γίνονται αρνητικά.");
        ImGui::BeginDisabled(badPrice || sb_label.str().empty());
        if (ImGui::Button("Αποθήκευση", ImVec2(150, 0))) {
            if (g_serviceDialogIsEdit) {
                Service ns; ns.label = sb_label.str(); ns.code = sb_code.str(); ns.extra_notes = sb_notes.str(); ns.suggested_price = sb_price; ns.cost_price = sb_cost;
                Service old = g_app.conn->getServiceById(g_serviceDialogId);
                std::vector<FieldDiff> diffs = { {"Ετικέτα", old.label, ns.label}, {"ΚΩΔ", old.code, ns.code}, {"Τιμή", Eur(old.suggested_price), Eur(ns.suggested_price)}, {"Κόστος", Eur(old.cost_price), Eur(ns.cost_price)} };
                int id = g_serviceDialogId; auto items = sb_items;
                const double sp = sb_splitOn ? sb_splitPct : -1.0, sv = sb_splitVat;
                RequestConfirm("Επεξεργασία υπηρεσίας", diffs, [id, ns, items, sp, sv]() {
                    g_app.conn->editService(id, ns);
                    g_app.conn->setServiceItems(id, items);
                    g_app.conn->setServiceSplit(id, sp, sv);
                    g_app.reloadServices();
                });
            } else {
                Service ns; ns.label = sb_label.str(); ns.code = sb_code.str(); ns.extra_notes = sb_notes.str(); ns.suggested_price = sb_price; ns.cost_price = sb_cost;
                std::vector<FieldDiff> diffs = { {"Ετικέτα", "-", ns.label}, {"ΚΩΔ", "-", ns.code}, {"Τιμή", "-", Eur(ns.suggested_price)}, {"Κόστος", "-", Eur(ns.cost_price)} };
                auto items = sb_items;
                const double sp = sb_splitOn ? sb_splitPct : -1.0, sv = sb_splitVat;
                RequestConfirm("Νέα υπηρεσία", diffs, [ns, items, sp, sv]() {
                    int nid = g_app.conn->addServiceGetId(-1, ns);   // services are independent: no owner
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
        if (ImGui::Button("Ακύρωση", ImVec2(150, 0))) { g_showServiceDialog = false; ImGui::CloseCurrentPopup(); }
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
    { "ΚΟΣΤΟΣ",     ImGuiTableColumnFlags_WidthFixed,   130.0f, true  },
    { "ΗΜ/ΝΙΑ ΕΙΣΑΓΩΓΗΣ", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },     // when the service was entered
    { "ΕΝΕΡΓΕΙΕΣ",  ImGuiTableColumnFlags_WidthFixed,   420.0f, false },
    { "ΚΩΔ",        ImGuiTableColumnFlags_WidthFixed,   100.0f, true  },     // the office's own code (the ID is the database's)
    { "ΠΡΟΪΟΝΤΑ",   ImGuiTableColumnFlags_WidthStretch, 2.2f,   false },     // the store products it uses today (a long list slides in its cell)
};
// the services list: the order of its columns, its sort (by name), its page, its column filters
static ListView ServicesListInit() { ListView v; v.order = { 0, 7, 1, 2, 4, 8, 3, 5, 6 }; v.sort.keys = { { 1, true } }; return v; }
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
        g_servicesList.Numbers({ {2, LN_MONEY, 1}, {4, LN_MONEY, -1} }); g_servicesList.RowParts({ "Κέρδος" });     // price − cost
        svcM.numOf = [](const Service& v, int c) -> double { return c == 2 ? v.suggested_price : c == 4 ? v.cost_price : std::nan(""); };
        if (g_servicesList.Begin("services", "servicestable", kServiceListCols, 9,
                ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                ImGuiTableFlags_Resizable | ImGuiTableFlags_Hideable)) {
            auto P = [&](int logical) { return g_servicesList.Pos(logical); };
            for (auto& s : page) {
                ImGui::PushID(s.id);
                g_servicesList.Row();
                ImGui::TableSetColumnIndex(0); if (RowClick("##row")) OpenServiceDetail(s.id);
                ImGui::TableSetColumnIndex(P(0)); ImGui::Text("%d", s.id);
                ImGui::TableSetColumnIndex(P(1)); CellText(s.label.c_str()); UI_NOTE(s.label.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
                ImGui::TableSetColumnIndex(P(2)); if (s.suggested_price > 0.005) ImGui::Text("%s", Eur(s.suggested_price).c_str()); else ImGui::TextDisabled("—");
                ImGui::TableSetColumnIndex(P(4)); if (s.cost_price > 0.005) CellText(Eur(s.cost_price).c_str()); else ImGui::TextDisabled("—");
                ImGui::TableSetColumnIndex(P(3)); CellText((s.extra_notes).c_str());
                ImGui::TableSetColumnIndex(P(5)); CellText(ShowDate(s.created_at.substr(0, 10)).c_str());
                ImGui::TableSetColumnIndex(P(7)); CellText(s.code.c_str());
                ImGui::TableSetColumnIndex(P(8)); { auto f = itemsOf.find(s.id); if (f == itemsOf.end() || f->second.empty()) ImGui::TextDisabled("—"); else CellText(f->second.c_str()); }
                ImGui::TableSetColumnIndex(P(6));
                if (ImGui::SmallButton("Χρέωση")) OpenChargeService(s.id);
                ImGui::PopID();
            }
            g_servicesList.End();
        }
        ImGui::EndChild();
    }

    DrawPager(g_servicesList.pager, "servicespager");
}


static int g_selectedPackageId = -1;

// Two panes. LEFT: every package with its components and prices (click to select).
// RIGHT: for the selected package, which clients bought the WHOLE package, then the
// clients that bought only PARTS of it, most parts first. "Bought" = the client has
// at least one payment on that component service.
// Package editor: rename, add or take out services. Nothing is deleted: a removed service is kept as
// "removed" in the package's history, and charges already made keep their own lines and batch label.
static int g_pkgEditId = -1;
static void DrawPackageEditor() {
    if (g_pkgEditId <= 0) return;
    static int loaded = -1; static TextBuf name; static int addSvc = -1;
    if (loaded != g_pkgEditId) { loaded = g_pkgEditId; name.set(g_app.conn->getPackageLabel(g_pkgEditId)); addSvc = -1; }
    bool open = true;
    ImGui::SetNextWindowSize(ImVec2(560, 460), ImGuiCond_FirstUseEver);
    ImGui::Begin("Επεξεργασία πακέτου###pkgedit", &open, ImGuiWindowFlags_NoCollapse);
    ImGui::TextDisabled("Οι αλλαγές ισχύουν για τις επόμενες χρεώσεις. Όσα χρεώθηκαν ήδη μένουν όπως ήταν.");
    ImGui::SetNextItemWidth(360); ImGui::InputText("Όνομα", name.data, sizeof(name.data));
    ImGui::SameLine();
    if (ImGui::Button("Αποθήκευση ονόματος") && !name.str().empty()) {
        int id = g_pkgEditId; std::string nm = name.str(), old = g_app.conn->getPackageLabel(id);
        RequestConfirm("Μετονομασία πακέτου", { {"Όνομα", old, nm} }, [id, nm]() { g_app.conn->renameMasterService(id, nm); g_app.reloadServices(); });
    }
    SectionTitle("Υπηρεσίες του πακέτου");
    auto comps = g_app.conn->getMasterServiceComponents(g_pkgEditId);
    {   static ListView pg2; static int pgId = -1; if (pgId != g_pkgEditId) { pgId = g_pkgEditId; pg2 = ListView{}; }
        static const ListColDef cols[] = { LC("Υπηρεσία"), LC("Τιμή"), LCA };
        auto text = [](const auto& c, int k) -> std::string { return k == 0 ? c.label : k == 1 ? Eur(c.suggested_price) : std::string(); };
        pg2.Numbers({ {1, LN_MONEY, true} });
        DrawMiniListN("package_services", pg2, cols, 3, comps, text,
            [&](const auto& c, int k) {
                if (k != 2) { CellText(text(c, k).c_str()); return; }
                if (ImGui::SmallButton("Αφαίρεση")) {
                    int pid = g_pkgEditId, sid = c.id; std::string lbl = c.label;
                    RequestConfirm("Αφαίρεση υπηρεσίας από το πακέτο", { {"Υπηρεσία", lbl, "(αφαιρείται, μένει στο ιστορικό)"} },
                                   [pid, sid]() { g_app.conn->removeMasterServiceComponent(pid, sid); g_app.reloadServices(); });
                } },
            [](const auto&) {}, [](const auto& c, int k) -> double { return k == 1 ? c.suggested_price : std::nan(""); });
    }
    ImGui::TextDisabled("Προσθήκη:"); ImGui::SameLine();
    PickService("pkgaddsvc", addSvc, 300.0f);
    ImGui::SameLine();
    if (ImGui::Button("+ Προσθήκη") && addSvc > 0) {
        g_app.conn->addMasterServiceComponent(g_pkgEditId, addSvc); g_app.reloadServices(); addSvc = -1;
    }
    ImGui::End();
    if (!open) { g_pkgEditId = -1; loaded = -1; }
}

void DrawMasterServicesScreen() {
    if (ImGui::Button("+ Νέο Πακέτο")) {
        g_serviceDialogIsEdit = false;
        ResetServiceDialogFields();
        sb_isPackage = true;
        g_showServiceDialog = true;
    }
    ImGui::Separator();

    // ---------------- LEFT: every package, searched / sorted / paged in SQL ----------------
    DrawPackageEditor();
    {
    enum { PC_NAME, PC_N, PC_PARTS, PC_TOTAL, PC_COST, PC_CREATED, PC_ACT, PC_COUNT };
    static const ListColDef kPkgCols[PC_COUNT] = {
        { "Πακέτο", ImGuiTableColumnFlags_WidthFixed, 220.0f, true }, { "Υπηρεσίες", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Τι περιλαμβάνει (τιμή ανά υπηρεσία)", ImGuiTableColumnFlags_WidthStretch, 1.0f, false },
        { "Σύνολο τιμής", ImGuiTableColumnFlags_WidthFixed, 120.0f, true }, { "Σύνολο κόστους", ImGuiTableColumnFlags_WidthFixed, 150.0f, true },
        { "Ημ/νία Εισαγωγής", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },
        { "", ImGuiTableColumnFlags_WidthFixed, 390.0f, false } };
    static ListView g; static char q[128] = "";
    if (g.order.empty()) { for (int i = 0; i < PC_COUNT; i++) g.order.push_back(i); g.sort.keys = { { PC_NAME, true } }; }
    
    SortSpec pkgSort = MapSort(g.sort.keys, {{PC_NAME, 0}, {PC_N, 1}, {PC_TOTAL, 2}, {PC_COST, 3}, {PC_CREATED, 4}});
    struct Pg { std::vector<DataConn::PackageRow> rows; int count = 0; };
    static Cached<Pg> cache;
    const Pg& pg = cache.get(std::string(q) + "|" + SortKeyStr(pkgSort) + "|" + std::to_string(g.pager.offset) + "|" +
                             std::to_string(g.pager.pageSize), [&] {
        Pg p; p.count = g_app.conn->countPackages(q); p.rows = g_app.conn->pagePackages(q, pkgSort, g.pager.offset, g.pager.pageSize); return p; });
    g.pager.total = pg.count;
    static ListModel<DataConn::PackageRow> pkM; std::vector<DataConn::PackageRow> pkRows = pg.rows;
    g.DrawClearFilters();
    pkM.Override(g, pkgSort, q, [&](const SortSpec& ss, int off, int lim) { return g_app.conn->pagePackages(q, ss, off, lim); },
        [](const DataConn::PackageRow& r, int c) -> std::string { switch (c) { case PC_NAME: return r.pkg.label; case PC_N: return std::to_string(r.components); case PC_PARTS: return r.parts; case PC_TOTAL: return Eur(r.total); case PC_COST: return Eur(r.totalCost); case PC_CREATED: return ShowDate(r.pkg.created_at.substr(0, 10)); default: return ""; } }, PC_COUNT, pkRows, g.pager.total);
    ImGui::TextDisabled("%d πακέτα", pg.count);
    if (g_selectedPackageId <= 0 && !pg.rows.empty()) g_selectedPackageId = pg.rows[0].pkg.id;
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
            bool sel = r.pkg.id == g_selectedPackageId;
            ImGui::TableSetColumnIndex(P(PC_NAME));
            (void)sel;
            { const int here = ImGui::TableGetColumnIndex(); ImGui::TableSetColumnIndex(0); if (RowClick("##row")) OpenPackageView(r.pkg.id); ImGui::TableSetColumnIndex(here); }
            CellText(r.pkg.label.c_str()); UI_NOTE(r.pkg.label.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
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
            if (ImGui::SmallButton("Χρέωση")) OpenPackageCharge(r.pkg.id);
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
            if (S.clients.g.Begin("entity_clients", "entclients", kEntityClientCols, EV_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, std::min(300.0f, 66.0f + 26.0f * (float)pg.rows.size())))) {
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
            if (S.charges.g.Begin("entity_charges", "entcharges", kClientChargeCols, CC_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, std::min(280.0f, 66.0f + 26.0f * (float)cg.rows.size())))) {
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
            if (S.ops.g.Begin("entity_ops", "entops", kEntityOpCols, EJ_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, std::min(260.0f, 66.0f + 26.0f * (float)og.rows.size())))) {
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
                ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1.0f), "%s · %s", d.first.label.c_str(), d.first.building_address.c_str());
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
        ImGui::Spacing(); SectionTitle("Κόστος: σε ποιους πληρώσαμε");
        if (ps.empty()) ImGui::TextDisabled("Δεν υπάρχει καταχωρημένο κόστος.");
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
        ImGui::TextDisabled("ID %d%s ·", s.id, s.code.empty() ? "" : ("  ·  ΚΩΔ " + s.code).c_str()); ImGui::SameLine();
        if (s.suggested_price > 0.005) ImGui::TextColored(kColIn, "Τιμή: %s", Eur(s.suggested_price).c_str()); else ImGui::TextDisabled("Τιμή: —");
        ImGui::SameLine(); if (s.cost_price > 0.005) ImGui::Text("· Κόστος: %s", Eur(s.cost_price).c_str()); else ImGui::TextDisabled("· Κόστος: —");
        {   const float bw = ImGui::CalcTextSize("Ρυθμίσεις").x + ImGui::GetStyle().FramePadding.x * 2.0f;
            ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - bw));
            if (ImGui::Button("Ρυθμίσεις")) {
                g_serviceDialogIsEdit = true; g_serviceDialogId = s.id;
                sb_label.set(s.label); sb_code.set(s.code); sb_notes.set(s.extra_notes); sb_price = s.suggested_price; sb_cost = s.cost_price;
                { double sp = -1, sv = 24; sb_splitOn = g_app.conn->getServiceSplit(s.id, sp, sv); sb_splitPct = sb_splitOn ? (float)sp : 60.0f; sb_splitVat = (float)sv; }
                g_showServiceDialog = true;
            } }
        if (!s.extra_notes.empty()) ImGui::TextWrapped("%s", s.extra_notes.c_str());
        if (!s.created_at.empty()) ImGui::TextDisabled("Ημ/νία Εισαγωγής: %s", ShowDate(s.created_at).c_str());
        if (ImGui::SmallButton("Χρέωση")) OpenChargeService(s.id);
        {   // the store products this service uses today (only today's: what it used before is on each product's card)
            static std::map<int, Cached<std::vector<DataConn::StoreItem>>> pc;
            const auto& prods = pc[sid].get(std::to_string(sid), [sid] { std::vector<DataConn::StoreItem> v;
                for (auto& x : g_app.conn->getServiceItems(sid)) { DataConn::StoreItem it = g_app.conn->getStoreItem(x.item_id); it.suggested_cost = x.qty; v.push_back(it); }   // (suggested_cost holds the qty per charge here)
                return v; });
            ImGui::SameLine(0, 20); ImGui::TextDisabled("Προϊόντα αποθήκης:");
            if (prods.empty()) { ImGui::SameLine(); ImGui::TextDisabled("κανένα"); }
            for (auto& p : prods) {
                ImGui::SameLine(); ImGui::PushID(p.id);
                if (LinkCell(p.name + (std::abs(p.suggested_cost - 1.0) > 1e-9 ? " ×" + QtyStr(p.suggested_cost) : std::string()))) OpenStoreCard(p.id);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s ανά χρέωση · απόθεμα %s%s", QtyStr(p.suggested_cost).c_str(), QtyStr(p.stock).c_str(), p.low() ? " (χαμηλό)" : "");
                ImGui::PopID();
            }
        }
        CardContractsSwitch("s" + std::to_string(sid));
        DrawAnalysis("s" + std::to_string(sid), 0, {sid}, false);

        // the very end: deleting the service
        ImGui::Spacing(); ImGui::Separator();
        ImGui::TextDisabled("Η διαγραφή κρύβει την υπηρεσία από τις λίστες· τίποτα δεν χάνεται από τη βάση. Βρίσκεται στις Ρυθμίσεις ► Αρχείο διαγραφών (με δυνατότητα επαναφοράς).");
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.18f, 0.18f, 1.0f));
        if (ImGui::Button("Διαγραφή υπηρεσίας")) {
            std::string label = s.label;
            RequestConfirm("Διαγραφή υπηρεσίας", { {"Ετικέτα", label, "(διαγραφή)"} }, [sid]() {
                if (g_app.conn->removeService(sid)) { g_detailServiceIds.erase(std::remove(g_detailServiceIds.begin(), g_detailServiceIds.end(), sid), g_detailServiceIds.end()); }
                g_app.reloadServices(); g_app.reloadJoint();
            });
        }
        ImGui::PopStyleColor();
        ImGui::End();
        if (!open) g_detailServiceIds.erase(std::remove(g_detailServiceIds.begin(), g_detailServiceIds.end(), sid), g_detailServiceIds.end());
    }
}

// Package viewer: like the service's, over all the services of the package; what it includes, edit on top, delete at the end.
void DrawPackageViewWindow() {
    std::vector<int> ids = g_pkgViewIds;
    for (size_t i = 0; i < ids.size(); ++i) {
        int pid = ids[i];
        std::string label = g_app.conn->getPackageLabel(pid);
        auto comps = g_app.conn->getMasterServiceComponents(pid);
        std::vector<int> svc; double price = 0, cost = 0;
        for (auto& c : comps) { svc.push_back(c.id); price += c.suggested_price; cost += g_app.conn->getServiceCost(c.id); }
        bool open = true;
        ImGuiIO& io = ImGui::GetIO();
        float cascade = (float)i * 26.0f;
        ImGui::SetNextWindowSize(ImVec2(900, 720), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 940.0f - cascade, 60.0f + cascade), ImGuiCond_FirstUseEver);
        ImGui::Begin(("Καρτέλα πακέτου: " + label + "###package_" + std::to_string(pid)).c_str(), &open);
        ImGui::TextColored(kColIn, "Σύνολο τιμής: %s", Eur(price).c_str());
        ImGui::SameLine(); ImGui::TextColored(kColOut, "· Σύνολο κόστους: %s", Eur(cost).c_str());
        ImGui::SameLine(); ImGui::TextColored(price - cost >= 0 ? kColIn : kColOut, "· Κέρδος: %s", Eur(MoneySub(price, cost)).c_str());
        if (ImGui::SmallButton("Χρέωση")) OpenPackageCharge(pid);
        ImGui::SameLine(); if (ImGui::SmallButton("Επεξεργασία")) g_pkgEditId = pid;
        CardContractsSwitch("p" + std::to_string(pid));
        if (ImGui::CollapsingHeader("Τι περιλαμβάνει")) {
            {
                static const ListColDef cols[3] = { LC("Υπηρεσία"), LC("Τιμή"), LC("Κόστος") };
                static std::map<int, ListView> gs; ListView& g = gs[pid];
                auto text = [](const Service& c, int k) -> std::string { double cs = g_app.conn->getServiceCost(c.id); return k == 0 ? c.label : k == 1 ? Eur(c.suggested_price) : (cs > 0.005 ? Eur(cs) : std::string("—")); };
                auto cell = [](const Service& c, int k) {
                    if (k == 0) CellText(c.label.c_str());
                    else if (k == 1) CellText(Eur(c.suggested_price).c_str());
                    else { double cs = g_app.conn->getServiceCost(c.id); if (cs > 0.005) CellText(Eur(cs).c_str()); else ImGui::TextDisabled("—"); } };
                g.Numbers({ {1, LN_MONEY, 1}, {2, LN_MONEY, -1} }); g.RowParts({ "Κέρδος" });
                DrawMiniListN("pkgcomp", g, cols, 3, comps, text, cell, [](const Service& c) { OpenServiceDetail(c.id); },
                    [](const Service& c, int k) -> double { if (k == 1) return c.suggested_price; if (k == 2) { const double cs = g_app.conn->getServiceCost(c.id); return cs > 0.005 ? cs : std::nan(""); } return std::nan(""); });
            }
        }
        DrawAnalysis("p" + std::to_string(pid), 0, svc, false, pid);

        ImGui::Spacing(); ImGui::Separator();
        ImGui::TextDisabled("Η απόσυρση κρύβει το πακέτο από τις λίστες. Οι χρεώσεις του και το ιστορικό του μένουν.");
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.18f, 0.18f, 1.0f));
        if (ImGui::Button("Απόσυρση πακέτου")) {
            RequestConfirm("Απόσυρση πακέτου (κρύβεται· οι χρεώσεις του και το ιστορικό του μένουν)", { {"Πακέτο", label, "(απόσυρση)"} }, [pid]() {
                g_app.conn->removeMasterService(pid); g_app.reloadServices();
                g_pkgViewIds.erase(std::remove(g_pkgViewIds.begin(), g_pkgViewIds.end(), pid), g_pkgViewIds.end());
            });
        }
        ImGui::PopStyleColor();
        ImGui::End();
        if (!open) g_pkgViewIds.erase(std::remove(g_pkgViewIds.begin(), g_pkgViewIds.end(), pid), g_pkgViewIds.end());
    }
}