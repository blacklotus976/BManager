// Πελάτες: the clients list, the client form, a client's card (Καρτέλα πελάτη) and its panels.
#include "Validate.h"
#include "Ui.h"

// ---------------------------------------------------------------------------
// USERS SCREEN
// ---------------------------------------------------------------------------
static bool g_showUserDialog = false;
static std::vector<int> g_profileUserIds;

static bool g_userDialogWasOpen = false;   // ← new
static bool g_userDialogIsEdit = false;
static int g_userDialogId = -1;
static TextBuf ub_name, ub_phone, ub_special, ub_email, ub_afm;
static int g_userDialogApt = -1;           // chosen apartment id (-1 = none)
static int g_userDialogKind = 0;           // 0 person, 1 business, 2 building (fixed: comes with its building)

// --- Πελάτες page: search-field scope, name-letter filter, view toggle, sort ---
static int g_userSearchField = 0;   // index into kUserSearchFields
static const char* kUserSearchFields[] = { "Όλα", "Ονοματεπώνυμο", "Ειδικός Κωδικός", "Τηλέφωνο", "Διεύθυνση" };
static std::set<std::string> g_usersNameLetters;   // active letter filter (empty = all)
static bool g_usersShowResidence = true;            // Στοιχεία κατοικίας: address / ΤΚ / area / apartment

static const char* kUserSortFields[] = { "ΚΩΔ", "ΔΙΕΥΘΥΝΣΗ", "ΟΝΟΜΑ", "ΤΗΛ", "ΠΕΡΙΟΧΗ", "ΤΚ", "ΕΙΔ.ΚΩΔ" };
static const int kUserSortToCol[] = { 11, 1, 3, 4, 5, 6, 7 };   // menu entry -> table column

std::string ExtraToJson(const ExtraList& v) {
    auto esc = [](const std::string& t) { std::string o; for (char ch : t) { if (ch == '"' || ch == '\\') o += '\\'; if (ch == '\n') { o += "\\n"; continue; } o += ch; } return o; };
    std::string o;
    for (auto& [k, x] : v) if (!k.empty()) o += (o.empty() ? "\"" : ",\"") + esc(k) + "\":\"" + esc(x) + "\"";
    return o.empty() ? std::string() : "{" + o + "}";
}
ExtraList ExtraFromJson(const std::string& j) {
    ExtraList out; std::vector<std::string> strs; std::string cur; bool in = false;
    for (size_t i = 0; i < j.size(); i++) {
        char ch = j[i];
        if (!in) { if (ch == '"') { in = true; cur.clear(); } continue; }
        if (ch == '\\' && i + 1 < j.size()) { char n = j[++i]; cur += n == 'n' ? '\n' : n; continue; }
        if (ch == '"') { in = false; strs.push_back(cur); continue; }
        cur += ch;
    }
    for (size_t i = 0; i + 1 < strs.size(); i += 2) out.push_back({strs[i], strs[i + 1]});
    return out;
}
std::string ExtraText(const std::string& j) {
    std::string o; for (auto& [k, x] : ExtraFromJson(j)) o += (o.empty() ? "" : " · ") + k + ": " + x;
    return o;
}
static TextBuf ub_code, ub_manager, ub_addr, ub_area, ub_tk;
static std::vector<ExtraRow> ub_extra;
static void LoadExtraRows(const std::string& j) {
    ub_extra.clear();
    for (auto& [k, x] : ExtraFromJson(j)) { ub_extra.emplace_back(); ub_extra.back().k.set(k); ub_extra.back().v.set(x); }
}
static std::string ExtraRowsJson() { ExtraList l; for (auto& r : ub_extra) if (!r.k.str().empty() && !r.v.str().empty()) l.push_back({r.k.str(), r.v.str()}); return ExtraToJson(l); }      // empty rows are not saved

void OpenAddUser() {
    g_showUserDialog = true; g_userDialogIsEdit = false; g_userDialogId = -1;
    ub_name.set(""); ub_phone.set(""); ub_special.set(""); ub_email.set(""); ub_afm.set(""); g_userDialogApt = -1; g_userDialogKind = 2;    // a building first
    ub_code.set(""); ub_manager.set(""); ub_addr.set(""); ub_area.set(""); ub_tk.set(""); ub_extra.clear();
}
void OpenEditUser(const User& u) {
    g_showUserDialog = true; g_userDialogIsEdit = true; g_userDialogId = u.id;
    ub_name.set(u.full_name); ub_phone.set(u.phone); ub_special.set(u.special_code); ub_email.set(u.email); ub_afm.set(u.afm);
    g_userDialogApt = u.apartment_id;
    g_userDialogKind = u.kind == "building" ? 2 : (u.kind == "business" ? 1 : 0);
    ub_code.set(u.code); ub_manager.set(u.manager_name); LoadExtraRows(u.extra_json);
    ub_addr.set(u.address); ub_area.set(u.area); ub_tk.set(u.postal_code);
}

static std::string AptDisplay(int aptId) {
    for (auto& b : g_app.conn->getBuildings())
        for (auto& a : g_app.conn->getApartmentsForBuilding(b.id))
            if (a.id == aptId) return b.address + " — " + a.label;
    return "";
}

// Every apartment id that is currently linked to some client. Used to keep
// the residence picker honest: a client can only be pointed at an EMPTY unit
// (or their own current one while editing) -- never at someone else's.
static std::set<int> OccupiedApartmentIds() {
    std::set<int> occ;
    for (auto& u : g_app.users) if (u.apartment_id >= 0) occ.insert(u.apartment_id);
    return occ;
}

static void DrawUserDialog() {
    if (g_showUserDialog && !g_userDialogWasOpen) {
        ImGui::OpenPopup("Στοιχεία Πελάτη");
    }
    g_userDialogWasOpen = g_showUserDialog;
    if (!g_showUserDialog) return;
    ImGui::SetNextWindowSize(ImVec2(460, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal("Στοιχεία Πελάτη", g_showUserDialog, ImGuiWindowFlags_None, []() {
        std::vector<FieldDiff> d; if (!g_userDialogIsEdit) return d;
        User o = g_app.conn->getUserById(g_userDialogId);
        DiffAdd(d, "Όνομα", o.full_name, ub_name.str()); DiffAdd(d, "Τηλέφωνο", o.phone, ub_phone.str());
        DiffAdd(d, "Κωδικός", o.code, ub_code.str()); DiffAdd(d, "Ειδ. Κωδικός", o.special_code, ub_special.str());
        DiffAdd(d, "Διαχειριστής", o.manager_name, ub_manager.str()); DiffAdd(d, "Επιπλέον", ExtraText(o.extra_json), ExtraText(ExtraRowsJson()));
        DiffAdd(d, "Email", o.email, ub_email.str()); DiffAdd(d, "ΑΦΜ", o.afm, ub_afm.str());
        DiffAdd(d, "Διεύθυνση", o.address, ub_addr.str()); DiffAdd(d, "Περιοχή", o.area, ub_area.str()); DiffAdd(d, "Τ.Κ.", o.postal_code, ub_tk.str());
        if (o.apartment_id != g_userDialogApt)
            d.push_back({"Κατοικία", o.apartment_id >= 0 ? AptDisplay(o.apartment_id) : "-", g_userDialogApt >= 0 ? AptDisplay(g_userDialogApt) : "-"});
        return d; })) {
        // Every kind has the same fields (fill in whatever is known); the kind only says what the client is.
        const bool isBuilding = g_userDialogKind == 2;
        ImGui::AlignTextToFramePadding(); CellText("Τύπος:"); ImGui::SameLine();
        const bool wasBuilding = g_userDialogIsEdit && g_app.conn->getUserById(g_userDialogId).kind == "building";
        if (wasBuilding) { ImGui::TextColored(KindColor("building"), "Πολυκατοικία"); ImGui::SameLine(); ImGui::TextDisabled("(μια πολυκατοικία μένει πολυκατοικία)"); }
        else {
            ImGui::RadioButton("Πολυκατοικία", &g_userDialogKind, 2); ImGui::SameLine();       // a building client comes with its building (made when saved)
            ImGui::RadioButton("Επιχείρηση", &g_userDialogKind, 1); ImGui::SameLine(); ImGui::RadioButton("Ιδιώτης", &g_userDialogKind, 0);
        }
        // the same rules as the list's first row: what is wrong shows in red beside the field, and Save waits until it is right
        std::string formErr;
        auto field = [&formErr](const char* label, const char* id, TextBuf& b, const char* hint = "", const std::string& err = "") {
            ImGui::AlignTextToFramePadding(); CellText(label); ImGui::SameLine(170);
            ImGui::SetNextItemWidth(300);
            const bool digits = !strcmp(id, "##utk") || !strcmp(id, "##uafm") || !strcmp(id, "##uphone");   // digits only: no Aa / EN-ΕΛ marks
            if (digits) UiInputNumberWithHint(id, hint, b.data, sizeof(b.data)); else UiInputTextWithHint(id, hint, b.data, sizeof(b.data));
            if (!err.empty()) { ImGui::SameLine(); ImGui::TextColored(ImVec4(0.9f, 0.3f, 0.3f, 1), "%s", err.c_str()); if (formErr.empty()) formErr = err; }
        };
        const int selfId = g_userDialogIsEdit ? g_userDialogId : -1;
        std::string nameErr = VTrim(ub_name.str()).empty() && !isBuilding ? "Υποχρεωτικό." : "";
        std::string addrErr = isBuilding && VTrim(ub_addr.str()).empty() ? "Η πολυκατοικία θέλει διεύθυνση." : "";
        std::string afmErr = CheckAfm(ub_afm.str()), codeErr;
        for (auto& u : g_app.users) if (u.id != selfId) {
            if (afmErr.empty() && !u.afm.empty() && !VDigits(ub_afm.str()).empty() && VDigits(u.afm) == VDigits(ub_afm.str())) afmErr = "Υπάρχει ήδη: «" + u.full_name + "».";
            if (codeErr.empty() && !u.code.empty() && VTrim(u.code) == VTrim(ub_code.str())) codeErr = "Υπάρχει ήδη: «" + u.full_name + "».";
        }
        field("Όνομα / Επωνυμία", "##uname", ub_name, "ονοματεπώνυμο, επωνυμία ή ονομασία", nameErr);
        field("Διεύθυνση", "##uaddr", ub_addr, "", addrErr);
        field("Περιοχή", "##uarea", ub_area);
        field("Τ.Κ.", "##utk", ub_tk, "", CheckTk(ub_tk.str()));
        field("ΑΦΜ", "##uafm", ub_afm, "", afmErr);
        field("Κωδικός", "##ucode", ub_code, "", codeErr);
        field("Ειδικός Κωδικός", "##uspecial", ub_special);
        field("Τηλέφωνο", "##uphone", ub_phone, "", CheckPhone(ub_phone.str()));
        field("Email", "##uemail", ub_email, "", CheckEmail(ub_email.str()));
        field("Υπεύθυνος / Διαχειριστής", "##umanager", ub_manager, "προαιρετικά");
        // the client's own extra details: a small dictionary, name -> value, as many as wanted
        ImGui::Spacing();
        SectionTitle("Επιπλέον στοιχεία (όνομα → τιμή)");
        for (size_t i = 0; i < ub_extra.size(); ) {
            ImGui::PushID((int)i);
            ImGui::SetNextItemWidth(160); UiInputTextWithHint("##xk", "όνομα (π.χ. ΔΟΥ)", ub_extra[i].k.data, sizeof(ub_extra[i].k.data)); ImGui::SameLine();
            ImGui::SetNextItemWidth(250); UiInputTextWithHint("##xv", "τιμή", ub_extra[i].v.data, sizeof(ub_extra[i].v.data)); ImGui::SameLine();
            bool gone = ImGui::SmallButton("x");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Αφαίρεση του στοιχείου");
            ImGui::PopID();
            if (gone) ub_extra.erase(ub_extra.begin() + i); else i++;
        }
        if (ub_extra.empty()) ImGui::TextDisabled("Κανένα· «+ Προσθήκη στοιχείου» για ό,τι άλλο θέλετε να κρατήσετε (μένουν μόνο όσα έχουν όνομα και τιμή).");
        if (ImGui::SmallButton("+ Προσθήκη στοιχείου")) ub_extra.emplace_back();
        ImGui::Spacing();
        ImGui::BeginDisabled(!formErr.empty());
        const bool save = FormButton("Αποθήκευση", ImVec2(150, 0));
        ImGui::EndDisabled();
        if (!formErr.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Διορθώστε πρώτα: %s", formErr.c_str());
        if (save) {
            User nu;
            nu.full_name = ub_name.str(); nu.phone = ub_phone.str();
            nu.special_code = ub_special.str(); nu.code = ub_code.str();
            nu.manager_name = ub_manager.str();
            nu.address = ub_addr.str(); nu.area = ub_area.str(); nu.postal_code = ub_tk.str();
            nu.extra_json = ExtraRowsJson();
            nu.apartment_id = -1;
            nu.email = ub_email.str(); nu.afm = ub_afm.str();
            nu.kind = isBuilding ? "building" : (g_userDialogKind == 1 ? "business" : "person");
            if (g_userDialogIsEdit) {
                User old = g_app.conn->getUserById(g_userDialogId);
                std::vector<FieldDiff> diffs = {
                    {"Τύπος", KindLabel(old.kind), KindLabel(nu.kind)},
                    {"Όνομα", old.full_name, nu.full_name}, {"Τηλέφωνο", old.phone, nu.phone},
                    {"Email", old.email, nu.email}, {"ΑΦΜ", old.afm, nu.afm},
                    {"Κωδικός", old.code, nu.code}, {"Ειδ. Κωδικός", old.special_code, nu.special_code},
                    {"Διεύθυνση", old.address, nu.address}, {"Περιοχή", old.area, nu.area}, {"Τ.Κ.", old.postal_code, nu.postal_code},
                    {"Διαχειριστής", old.manager_name, nu.manager_name}, {"Επιπλέον", ExtraText(old.extra_json), ExtraText(nu.extra_json)},
                    {"Κατοικία", old.apartment_id >= 0 ? AptDisplay(old.apartment_id) : "-",
                                 nu.apartment_id >= 0 ? AptDisplay(nu.apartment_id) : "-"},
                };
                int id = g_userDialogId;
                if (old.kind != "building" && nu.kind == "building") diffs.push_back({ "Πολυκατοικία", "-", "νέα, στη διεύθυνση «" + (nu.address.empty() ? nu.full_name : nu.address) + "» (οι χρεώσεις του πελάτη μένουν)" });
                RequestConfirm("Επεξεργασία πελάτη", diffs, [id, nu]() {
                    g_app.conn->editUser(id, nu);
                    g_app.reloadAll();
                });
            } else {
                std::vector<FieldDiff> diffs = { {"Τύπος", "-", KindLabel(nu.kind)}, {"Όνομα", "-", nu.full_name}, {"Διεύθυνση", "-", nu.address},
                                                 {"Περιοχή", "-", nu.area}, {"Τ.Κ.", "-", nu.postal_code}, {"Τηλέφωνο", "-", nu.phone},
                                                 {"Email", "-", nu.email}, {"ΑΦΜ", "-", nu.afm}, {"Κωδικός", "-", nu.code}, {"Ειδ. Κωδικός", "-", nu.special_code},
                                                 {"Διαχειριστής", "-", nu.manager_name}, {"Επιπλέον", "-", ExtraText(nu.extra_json)} };
                RequestConfirm("Νέος πελάτης", diffs, [nu]() {
                    g_app.conn->addUser(nu);
                    g_app.reloadUsers();
                });
            }
            g_showUserDialog = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_showUserDialog = false; ImGui::CloseCurrentPopup(); }
        if (g_userDialogIsEdit && g_app.conn->userDeletedAt(g_userDialogId).empty()) {
            const int id = g_userDialogId; const User du = g_app.conn->getUserById(id);
            DeleteButtonBottomRight("Διαγραφή πελάτη", "Πελάτης", du.full_name, [du]() -> std::string {
                if (du.client_building_id > 0 && g_app.conn->isBuildingManaged(du.client_building_id))
                    return "Η πολυκατοικία είναι υπό διαχείριση. Τερματίστε πρώτα τη διαχείριση (Διαχείριση → η πολυκατοικία → «Τέλος διαχείρισης») και μετά διαγράψτε.";
                return ""; }, [id]() -> std::string {
                if (!g_app.conn->removeUser(id)) return g_app.conn->takeLastError();
                g_app.reloadUsers();
                g_profileUserIds.erase(std::remove(g_profileUserIds.begin(), g_profileUserIds.end(), id), g_profileUserIds.end());
                return ""; }, [] { g_showUserDialog = false; });
        }
        ImGui::EndPopup();
    }
}

// Drill-down navigation state (bare minimum: User profile -> Service detail ->
// Payment viewer, a dead end with nowhere further to go). Defined here, ahead
// of the screens that trigger them, so those screens can just set the ids
// directly; the actual window-drawing functions are defined further down
// (after the payment dialog they reuse) and invoked once per frame from the
// main loop regardless of which tab is active.
// Multi-window state: any number of each type can be open at once.
// Opening the same ID twice is a no-op (push-if-absent), so clicking
// the same row twice doesn't spawn a duplicate window. Closing a window
// (X button) removes its entry, leaving the others untouched.
void OpenUserProfile(int id) {
    if (id < 0) return;
    if (g_app.userIsResident(id)) { OpenResidentCard(id); return; }
    if (std::find(g_profileUserIds.begin(), g_profileUserIds.end(), id) == g_profileUserIds.end())
        g_profileUserIds.push_back(id);
}
static char g_userSearch[128] = "";


struct UserColDef {
    const char*           name;
    ImGuiTableColumnFlags width_flag;   // WidthFixed or WidthStretch
    float                 value;        // pixels if fixed, weight if stretch
    bool                  pinned;       // NoResize | NoReorder (ID, ACTIONS)
    bool                  residence;    // hidden when g_usersShowResidence is off
};

static const UserColDef kUserColDefs[UCOL_COUNT] = {
    { "ΚΩΔ",       ImGuiTableColumnFlags_WidthFixed,   110.0f, true,  false },
    { "ΔΙΕΥΘΥΝΣΗ", ImGuiTableColumnFlags_WidthStretch, 2.0f,   false, true  },
    { "ΔΙΑΜΕΡ.",   ImGuiTableColumnFlags_WidthStretch, 1.5f,   false, true  },
    { "ΟΝΟΜΑ",     ImGuiTableColumnFlags_WidthStretch, 2.0f,   false, false },
    { "ΤΗΛ",       ImGuiTableColumnFlags_WidthStretch, 1.3f,   false, false },
    { "ΠΕΡΙΟΧΗ",   ImGuiTableColumnFlags_WidthStretch, 1.6f,   false, true  },
    { "ΤΚ",        ImGuiTableColumnFlags_WidthStretch, 1.0f,   false, true  },
    { "ΕΙΔ.ΚΩΔ",   ImGuiTableColumnFlags_WidthStretch, 1.3f,   false, false },
    { "ΤΥΠΟΣ",     ImGuiTableColumnFlags_WidthStretch, 1.2f,   false, false },
    { "EMAIL",     ImGuiTableColumnFlags_WidthStretch, 1.8f,   false, false },
    { "ΑΦΜ",       ImGuiTableColumnFlags_WidthStretch, 1.1f,   false, false },
    { "ΚΩΔ",       ImGuiTableColumnFlags_WidthFixed,   110.0f, false, false },
    { "ΕΠΙΠΛΕΟΝ",  ImGuiTableColumnFlags_WidthStretch, 2.4f,   false, false },
    { "ΔΙΑΧΕΙΡΙΣΤΗΣ", ImGuiTableColumnFlags_WidthStretch, 1.8f, false, false },
    { "ΗΜ/ΝΙΑ ΕΙΣΑΓΩΓΗΣ", ImGuiTableColumnFlags_WidthFixed, 130.0f, false, false },
};
// Header definitions for the arrow headers (name, width, has <>^v) and the user's column order.
static const ListColDef kUserListCols[UCOL_COUNT] = {
    { "DB ID",     ImGuiTableColumnFlags_WidthFixed,   110.0f, true  },
    { "ΔΙΕΥΘΥΝΣΗ", ImGuiTableColumnFlags_WidthStretch, 2.0f,   true  },
    { "ΔΙΑΜΕΡ.",   ImGuiTableColumnFlags_WidthStretch, 1.5f,   true  },
    { "ΟΝΟΜΑ",     ImGuiTableColumnFlags_WidthStretch, 2.0f,   true  },
    { "ΤΗΛ",       ImGuiTableColumnFlags_WidthStretch, 1.3f,   true  },
    { "ΠΕΡΙΟΧΗ",   ImGuiTableColumnFlags_WidthStretch, 1.6f,   true  },
    { "ΤΚ",        ImGuiTableColumnFlags_WidthStretch, 1.0f,   true  },
    { "ΕΙΔ.ΚΩΔ",   ImGuiTableColumnFlags_WidthStretch, 1.3f,   true  },
    { "ΤΥΠΟΣ",     ImGuiTableColumnFlags_WidthStretch, 1.2f,   true  },
    { "EMAIL",     ImGuiTableColumnFlags_WidthStretch, 1.8f,   true  },
    { "ΑΦΜ",       ImGuiTableColumnFlags_WidthStretch, 1.1f,   true  },
    { "ΚΩΔ",       ImGuiTableColumnFlags_WidthFixed,   110.0f, true  },
    { "ΕΠΙΠΛΕΟΝ",  ImGuiTableColumnFlags_WidthStretch, 2.4f,   true  },
    { "ΔΙΑΧΕΙΡΙΣΤΗΣ", ImGuiTableColumnFlags_WidthStretch, 1.8f, true },
    { "ΗΜ/ΝΙΑ ΕΙΣΑΓΩΓΗΣ", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },      // when the client was entered
};
// the clients list: the order of its columns, its sort (by name), its page, the filters of its column headers (applied in SQL)
static ListView UsersListInit() { ListView v; v.order = { 0, 11, 8, 3, 7, 4, 9, 13, 12, 1, 2, 5, 6, 10, 14 }; v.sort.keys = { { 3, true } }; v.freezeCols = 1; return v; }
static ListView g_usersList = UsersListInit();
ListView& UsersList() { return g_usersList; }
static bool g_usersKindPerson = true, g_usersKindBuilding = true, g_usersKindBusiness = true;   // which kinds the list shows

static void DrawUsersTable(const std::vector<User>& rows) {
    // Fixed canonical setup order (never changed by user drag state). ImGui's
    // own per-column DisplayOrder tracking handles the visual reordering; because
    // the setup order never changes, that display order is preserved across
    // frames AND across Reorderable on/off toggles. Toggling Reorderable only
    // affects whether ImGui accepts drag input -- it never touches stored order,
    // which is why "turn reorder off" keeps whatever arrangement you made.
    // Reorderable is ALWAYS on so ImGui never throws away the user's current
    // column arrangement. Whether the user can actually drag headers is
    // controlled per-column via NoReorder (set on every column while the
    // Αναδιάταξη Κολονών toggle is OFF): NoReorder blocks the drag but leaves
    // each column's stored DisplayOrder intact, so the layout the user built
    // stays exactly where they left it when they lock the columns again.
    if (!g_usersList.Begin("clients", "userstable", kUserListCols, UCOL_COUNT,
            ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
            ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable |
            ImGuiTableFlags_Hideable)) return;
    // Στοιχεία κατοικίας: hide/show the residence columns (display index = position).
    for (int d = 0; d < UCOL_COUNT; ++d)
        if (kUserColDefs[g_usersList.order[d]].residence) ImGui::TableSetColumnEnabled(d, g_usersShowResidence);
    auto P = [&](int logical) { return g_usersList.Pos(logical); };
    // the empty first row: a new private client written straight into the list (a building comes with its building: «+ Νέος Πελάτης»)
    // the empty first row: a new client written straight into the list. The type is a choice; a building needs its address
    // (the building is made from it, as «+ Νέος Πελάτης» does); every typed value is checked as the dialogs check it.
    {   using F = ListView::AddField;
        static const char* kKinds[3] = { "Ιδιώτης", "Επιχείρηση", "Πολυκατοικία" };
        auto isBuilding = [](const ListView::AddVals& v) { auto it = v.find(UCOL_KIND); return it != v.end() && it->second == kKinds[2]; };
        auto uniqueAfm = [](const std::string& t) { std::string e = CheckAfm(t); if (!e.empty()) return e;
            for (auto& u : g_app.users) if (!u.afm.empty() && FoldGreek(VTrim(u.afm)) == FoldGreek(VTrim(t))) return "Ο ΑΦΜ υπάρχει ήδη: «" + u.full_name + "».";
            return std::string(); };
        auto uniqueCode = [](const std::string& t) { for (auto& u : g_app.users) if (!u.code.empty() && FoldGreek(u.code) == FoldGreek(t)) return "Ο κωδικός υπάρχει ήδη: «" + u.full_name + "».";
            return CheckLength(t, 30); };
        std::vector<F> fields(12);
        fields[0].col = UCOL_KIND; fields[0].choices = { kKinds[0], kKinds[1], kKinds[2] }; fields[0].required = ListView::Always(); fields[0].how = "Τι είναι ο πελάτης: Ιδιώτης, Επιχείρηση ή Πολυκατοικία.";
        fields[1].col = UCOL_NAME; fields[1].required = [isBuilding](const ListView::AddVals& v) { return !isBuilding(v); };
        fields[1].check = [](const std::string& t) { return CheckLength(t, 120); }; fields[1].how = "Ονοματεπώνυμο ή επωνυμία (ως 120 χαρακτήρες). Υποχρεωτικό, εκτός από πολυκατοικία.";
        fields[2].col = UCOL_PHONE; fields[2].check = CheckPhone;
        fields[3].col = UCOL_ADDR; fields[3].required = isBuilding; fields[3].check = [](const std::string& t) { return CheckLength(t, 160); }; fields[3].how = "Οδός και αριθμός, π.χ. Παπαδιαμάντη 12. Υποχρεωτικό για πολυκατοικία.";
        fields[4].col = UCOL_AREA; fields[4].check = [](const std::string& t) { return CheckLength(t, 80); }; fields[4].how = "Περιοχή, π.χ. Κυψέλη.";
        fields[5].col = UCOL_TK; fields[5].check = CheckTk;
        fields[6].col = UCOL_EMAIL; fields[6].check = CheckEmail;
        fields[7].col = UCOL_AFM; fields[7].check = uniqueAfm; fields[7].how = "ΑΦΜ";
        fields[8].col = UCOL_CODE; fields[8].check = uniqueCode; fields[8].how = "Ο δικός σας κωδικός (μοναδικός).";
        fields[9].col = UCOL_SPECIAL; fields[9].check = [](const std::string& t) { return CheckLength(t, 30); }; fields[9].how = "Ειδικός κωδικός (ως 30 χαρακτήρες).";
        fields[10].col = UCOL_MANAGER; fields[10].check = [](const std::string& t) { return CheckLength(t, 120); }; fields[10].how = "Υπεύθυνος ή διαχειριστής (προαιρετικά).";
        fields[11].col = UCOL_EXTRA; fields[11].extra = true;
        g_usersList.AddRow(fields, [](const ListView::AddVals& v, std::string& err) {
            auto get = [&](int c) { auto it = v.find(c); return it == v.end() ? std::string() : it->second; };
            const std::string kind = get(UCOL_KIND);
            User nu; nu.kind = kind == kKinds[2] ? "building" : kind == kKinds[1] ? "business" : "person"; nu.apartment_id = -1;
            nu.full_name = get(UCOL_NAME); nu.phone = get(UCOL_PHONE); nu.address = get(UCOL_ADDR); nu.area = get(UCOL_AREA); nu.postal_code = get(UCOL_TK);
            nu.email = get(UCOL_EMAIL); nu.afm = get(UCOL_AFM); nu.extra_json = get(UCOL_EXTRA); nu.code = get(UCOL_CODE); nu.special_code = get(UCOL_SPECIAL); nu.manager_name = get(UCOL_MANAGER);
            if (nu.kind == "building" && nu.full_name.empty()) nu.full_name = nu.address;
            if (!g_app.conn->addUser(nu)) { err = g_app.conn->takeLastError(); if (err.empty()) err = "Ο πελάτης δεν αποθηκεύτηκε."; return false; }
            g_app.reloadUsers();
            return true; });
    }

    // Highlight scope: "Όλα" = every column; specific scope = only that one column.
    auto hl = [&](int scope) -> std::string {
        if (g_userSearchField == 0) return std::string(g_userSearch);
        if (g_userSearchField == scope) return std::string(g_userSearch);
        return std::string();
    };

    for (auto& u : rows) {
        ImGui::PushID(u.id);
        g_usersList.Row();
        float colW = 0.0f;

        // TableSetColumnIndex() returns false for a disabled (hidden) column and
        // closes the previous cell -- so writing a cell is just: if it returns
        // true, draw; if false, skip. No separate visibility lookup needed.
        ImGuiID rowId = 0;
        if (ImGui::TableSetColumnIndex(P(UCOL_ID))) { char idb[16]; std::snprintf(idb, sizeof(idb), "%d", u.id); rowId = RowSelectable(idb); }
        // a client's row only ever opens his profile; the address / apartment lead to that building with the apartment opened; the name opens the profile
        // a building without a name of its own is called by its address (its name column stays empty)
        const bool place = u.kind == "building" && u.full_name == u.address;
        if (ImGui::TableSetColumnIndex(P(UCOL_ADDR)))    { colW = ImGui::GetContentRegionAvail().x; TextHighlighted(u.address, hl(4)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_APT)))     { colW = ImGui::GetContentRegionAvail().x; CellText(u.apartment.c_str()); }
        if (ImGui::TableSetColumnIndex(P(UCOL_NAME)))    { colW = ImGui::GetContentRegionAvail().x;
            if (place) ImGui::TextDisabled("—"); else TextHighlighted(u.full_name, hl(1)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_PHONE)))   { colW = ImGui::GetContentRegionAvail().x; TextHighlighted(TruncToWidth(u.phone,        colW), hl(3)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_AREA)))    { colW = ImGui::GetContentRegionAvail().x; TextHighlighted(TruncToWidth(u.area,         colW), hl(0)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_TK)))      { colW = ImGui::GetContentRegionAvail().x; TextHighlighted(TruncToWidth(u.postal_code,  colW), hl(0)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_SPECIAL))) { colW = ImGui::GetContentRegionAvail().x; TextHighlighted(u.special_code, hl(2)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_KIND)))    ImGui::TextColored(KindColor(u.kind), "%s", KindLabel(u.kind));
        if (ImGui::TableSetColumnIndex(P(UCOL_EMAIL)))   { colW = ImGui::GetContentRegionAvail().x; TextHighlighted(u.email, hl(0)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_AFM)))     { colW = ImGui::GetContentRegionAvail().x; TextHighlighted(u.afm, hl(0)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_CODE)))    { colW = ImGui::GetContentRegionAvail().x; TextHighlighted(u.code, hl(2)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_EXTRA)))   { colW = ImGui::GetContentRegionAvail().x; TextHighlighted(ExtraText(u.extra_json), hl(0)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_MANAGER))) { colW = ImGui::GetContentRegionAvail().x; TextHighlighted(u.manager_name, hl(0)); }
        if (ImGui::TableSetColumnIndex(P(UCOL_CREATED))) CellText(ShowDate(u.created_at.substr(0, 10)).c_str());

        if (rowId != 0 && ImGui::IsMouseClicked(0) && ImGui::GetCurrentContext()->HoveredId == rowId) OpenUserProfile(u.id);      // anywhere on the row
        ImGui::PopID();
    }
    g_usersList.End();
}


void DrawUsersScreen() {
    ImGuiStyle& style = ImGui::GetStyle();

    // Fit-aware SameLine: only stay on the current row if the next widget
    // actually fits. When the window narrows, controls wrap naturally to the
    // next line instead of pushing off-screen (this is the fix for the
    // toolbar pushing the view-toggle / actions column out of view).
    auto Fits = [&](float nextW) {
        return ImGui::GetContentRegionAvail().x >= nextW + style.ItemSpacing.x;
    };
    auto SoftSameLine = [&](float nextW) { if (Fits(nextW)) ImGui::SameLine(); };

    (void)SoftSameLine;
    // searching, letters and kinds are done per column now (the column's ▲ ▼ and filter); the residence columns are always there
    g_userSearch[0] = 0; g_usersNameLetters.clear(); g_userSearchField = 0; g_usersShowResidence = true;
    g_usersKindPerson = g_usersKindBuilding = g_usersKindBusiness = true;
    if (ImGui::Button("+ Νέος Πελάτης")) OpenAddUser();
    if (g_usersList.cf.any()) { ImGui::SameLine(); if (ImGui::SmallButton("Καθαρισμός φίλτρων στηλών")) { g_usersList.cf = {}; g_usersList.pager.Reset(); } }
    static bool usersPast = false;
    {   // the former clients, on the right
        const float w = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize("Πρώην πελάτες").x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - w));
        ImGui::Checkbox("Πρώην πελάτες", &usersPast);
    }
    ImGui::Separator();

    // --- Detect filter changes -> reset pager to page 1 ---
    // Any of: text search, scope, letter set. Comparing against the previous
    // frame's snapshot is cheap and catches every transition.
    static int lastScope = -1;
    static std::string lastSearch;
    static std::set<std::string> lastLetters;
    static int lastKinds = 7;
    const int kinds = (g_usersKindPerson ? 1 : 0) | (g_usersKindBuilding ? 2 : 0) | (g_usersKindBusiness ? 4 : 0) | (usersPast ? 8 : 0);
    if (lastScope != g_userSearchField || lastSearch != g_userSearch ||
        lastLetters != g_usersNameLetters || lastKinds != kinds) {
        g_usersList.pager.Reset();
        lastScope = g_userSearchField;
        lastSearch = g_userSearch;
        lastLetters = g_usersNameLetters;
        lastKinds = kinds;
    }

    // --- Query ONE page from SQL. No full-table load. ---
    std::vector<std::string> lettersVec(g_usersNameLetters.begin(), g_usersNameLetters.end());
    std::vector<User> page = g_app.conn->pageUsers(
        g_userSearch, g_userSearchField, lettersVec,
        g_usersList.pager.offset, g_usersList.pager.pageSize, g_usersList.sort.keys, kinds, &g_usersList.cf);
    g_usersList.pager.total = g_app.conn->countUsers(g_userSearch, g_userSearchField, lettersVec, kinds, &g_usersList.cf);
    if (g_usersList.pager.total > 0 && g_usersList.pager.offset >= g_usersList.pager.total) g_usersList.pager.Reset();
    // what the list module reads: every client as shown (with or without the column filters) and a column's values (SQL)
    g_usersList.data.texts = [&](bool filtered) {
        std::vector<std::vector<std::string>> out; const DataConn::ColFilters none;
        for (auto& u : g_app.conn->pageUsers(filtered ? std::string(g_userSearch) : std::string(), g_userSearchField, filtered ? lettersVec : std::vector<std::string>{}, 0, 1000000, g_usersList.sort.keys, kinds, filtered ? &g_usersList.cf : &none)) {
            const bool place = u.kind == "building" && u.full_name == u.address;
            out.push_back({ std::to_string(u.id), u.address, u.apartment, place ? std::string() : u.full_name, u.phone, u.area, u.postal_code,
                            u.special_code, KindLabel(u.kind), u.email, u.afm, u.code, ExtraText(u.extra_json), u.manager_name, ShowDate(u.created_at.substr(0, 10)) });
        }
        return out; };
    g_usersList.data.values = [&](int col, const std::string& q) { return g_app.conn->distinctUserValues(col, q, g_userSearch, g_userSearchField, lettersVec, kinds, &g_usersList.cf, 300); };

    // --- Render: the list (only the current page), pager below. ---
    // Reserve a row at the bottom for the pager; the list fills the rest.
    float pagerH = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y * 3.0f;
    ImGui::BeginChild("usertablewrap", ImVec2(0, -pagerH), false);
    DrawUsersTable(page);
    ImGui::EndChild();
    DrawPager(g_usersList.pager, "userspager");

    DrawUserDialog();
}

static std::map<int, int> g_profileHoveredSvc; // uid -> currently-shown service id


static std::map<int, ProfileState> g_profileState;
ProfileState& ProfileStateOf(int key) { return g_profileState[key]; }

std::string PayFilterKey(const DataConn::PaymentFilter& f) {
    return f.fromDate + "|" + f.toDate + "|" + std::to_string(f.userId) + "|" + std::to_string(f.serviceId) + "|" + std::to_string(f.owed) +
           "|" + std::to_string(f.joint) + "|" + std::to_string(f.jointOpId);
}


// Shares of joint charges as a model list: a client's (byApt = false) or an apartment's (byApt = true). onlyOpen = what is still
// owed by the resident or by us; completed ones are left out (they are in the history list).
enum { SH_DATE, SH_OP, SH_WHO, SH_TOTAL, SH_SHARE, SH_PAID, SH_OWED, SH_WEOWE, SH_ACT, SH_COUNT };
static const ListColDef kShareColsClient[SH_COUNT] = {
    { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },        { "Κοινόχρηστο", ImGuiTableColumnFlags_WidthFixed, 230.0f, true },
    { "Πολυκατοικία - διαμέρισμα", ImGuiTableColumnFlags_WidthFixed, 230.0f, false }, { "Σύνολο κτιρίου", ImGuiTableColumnFlags_WidthFixed, 120.0f, true },
    { "Μερίδιο", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },       { "Πληρωμένο", ImGuiTableColumnFlags_WidthFixed, 150.0f, true },
    { "Οφειλές", ImGuiTableColumnFlags_WidthFixed, 160.0f, true },       { "Οφειλόμενα", ImGuiTableColumnFlags_WidthFixed, 110.0f, false },       { "", ImGuiTableColumnFlags_WidthFixed, 80.0f, false } };
static const ListColDef kShareColsApt[SH_COUNT] = {
    { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },        { "Κοινόχρηστο", ImGuiTableColumnFlags_WidthFixed, 230.0f, true },
    { "Ένοικος τότε", ImGuiTableColumnFlags_WidthFixed, 200.0f, true },  { "Σύνολο κτιρίου", ImGuiTableColumnFlags_WidthFixed, 120.0f, true },
    { "Μερίδιο", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },       { "Πληρωμένο", ImGuiTableColumnFlags_WidthFixed, 150.0f, true },
    { "Οφειλές", ImGuiTableColumnFlags_WidthFixed, 160.0f, true },       { "Οφειλόμενα", ImGuiTableColumnFlags_WidthFixed, 110.0f, false },       { "", ImGuiTableColumnFlags_WidthFixed, 80.0f, false } };
void DrawSharesTable(const char* id, ListModel<JointShare>& m, int userId, int aptId, const std::string& from, const std::string& to, bool onlyOpen, float height) {
    const bool byApt = aptId > 0;
    const ListColDef* cols = byApt ? kShareColsApt : kShareColsClient;
    m.Init(SH_COUNT, SortSpec{{SH_DATE, false}}, 10);
    m.g.DrawClearFilters();
    const auto& pg = m.LoadT(std::string(onlyOpen ? "o" : "h") + "|" + std::to_string(userId) + "|" + std::to_string(aptId) + "|" + from + "|" + to,
        [&](const SortSpec& s, int off, int lim) {
            return g_app.conn->pageShares(userId, aptId, from, to, onlyOpen, MapSort(s, {{SH_DATE, 0}, {SH_OP, 1}, {SH_WHO, 2}, {SH_TOTAL, 3}, {SH_SHARE, 4}, {SH_PAID, 5}, {SH_OWED, 6}}), off, lim); },
        [&] { return g_app.conn->countShares(userId, aptId, from, to, onlyOpen); },
        [byApt](const JointShare& s, int c) -> std::string { switch (c) { case SH_DATE: return DateGr(s.op_date); case SH_OP: return s.op_label; case SH_WHO: return byApt ? s.user_name : s.building_address + ", " + s.apartment_label; case SH_TOTAL: return Eur(s.op_total); case SH_SHARE: return Eur(s.amount); case SH_PAID: return Eur(std::min(s.paid, s.amount)); case SH_OWED: return Eur(MoneySub(s.amount, std::min(s.paid, s.amount))); case SH_WEOWE: return Eur(s.op_cost_owed); default: return ""; } }, SH_COUNT);
    if (pg.count == 0) { ImGui::TextDisabled(onlyOpen ? "Δεν εκκρεμεί τίποτα." : "Κανένα κοινόχρηστο."); return; }
    m.g.Numbers({ {SH_SHARE, LN_MONEY, true}, {SH_PAID, LN_MONEY, false}, {SH_OWED, LN_MONEY, false} });
    m.numOf = [](const JointShare& x, int c) -> double { const double pd = std::min(x.paid, x.amount);
            return c == SH_SHARE ? x.amount : c == SH_PAID ? pd : c == SH_OWED ? x.amount - pd : std::nan(""); };
    m.dbTotals = [=] { const auto v = g_app.conn->sumShares(userId, aptId, from, to, onlyOpen); return v.size() < 3 ? std::vector<double>{} : ListDbSums({ {SH_SHARE, v[0]}, {SH_PAID, v[1]}, {SH_OWED, v[2]} }); };
    if (m.g.Begin(std::string("shares.") + id, id, cols, SH_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, height))) {
        auto P = [&](int c) { return m.g.Pos(c); };
        for (auto& s : pg.rows) {
            double owed = MoneySub(s.amount, std::min(s.paid, s.amount));
            ImGui::PushID(s.id); m.g.Row();
            ImGui::TableSetColumnIndex(P(SH_DATE)); CellText(DateGr(s.op_date).c_str());
            ImGui::TableSetColumnIndex(P(SH_OP)); CellText(s.op_label.c_str());
            ImGui::TableSetColumnIndex(P(SH_WHO));
            if (byApt) {
                if (s.user_id <= 0) ImGui::TextDisabled("— κενό —");
                else {
                    // the resident AT THE CHARGE: say so when he no longer lives here (the debt stays his)
                    static std::map<int, Cached<std::set<int>>> nowC;
                    const auto& now = nowC[aptId].get("", [&] { std::set<int> r; for (auto& x : g_app.conn->getResidencies(aptId)) if (x.to_date.empty()) r.insert(x.user_id); return r; });
                    bool past = now.count(s.user_id) == 0;
                    if (LinkCell(s.user_name + (past ? "  (πρώην ένοικος)" : ""))) OpenUserProfile(s.user_id);
                    if (past && ImGui::IsItemHovered()) ImGui::SetTooltip("Έμενε εδώ όταν χρεώθηκε το κοινόχρηστο και δεν μένει πια.\nΤο μερίδιο το οφείλει εκείνος/εκείνη.");
                }
            }
            else ImGui::Text("%s, %s", s.building_address.c_str(), s.apartment_label.c_str());
            ImGui::TableSetColumnIndex(P(SH_TOTAL)); ImGui::TextDisabled("%s", Eur(s.op_total).c_str());
            ImGui::TableSetColumnIndex(P(SH_SHARE)); CellText(Eur(s.amount).c_str());
            ImGui::TableSetColumnIndex(P(SH_PAID));
            { float fr = s.amount > 0.005 ? (float)std::min(1.0, s.paid / s.amount) : 1.0f; char b[40]; std::snprintf(b, sizeof(b), "%s (%.0f%%)", Eur(std::min(s.paid, s.amount)).c_str(), fr * 100.0f);
              ImGui::PushStyleColor(ImGuiCol_PlotHistogram, fr >= 0.9999f ? ImVec4(0.30f, 0.70f, 0.45f, 1) : ImVec4(0.85f, 0.60f, 0.25f, 1));
              ImGui::ProgressBar(fr, ImVec2(-1, 0), b); ImGui::PopStyleColor(); }
            ImGui::TableSetColumnIndex(P(SH_OWED));
            if (owed > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(owed).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(SH_WEOWE));
            if (s.op_cost_owed > 0.005) ImGui::TextColored(kColWeOwe, "%s", Eur(s.op_cost_owed).c_str()); else ImGui::TextDisabled("%s", Eur(0.0).c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Το κόστος αυτού του κοινοχρήστου που παραμένει οφειλή σε συνεργάτες");
            ImGui::TableSetColumnIndex(P(SH_ACT)); if (ImGui::SmallButton("Άνοιγμα")) OpenJointView(s.op_id);
            ImGui::PopID();
        }
        m.g.End();
    }
    DrawPager(m.g.pager, (std::string(id) + "_pg").c_str());
}


// =====================================================================================================
// ΧΡΗΣΗ ΑΝΑ ΠΕΡΙΟΔΟ -- in a client's, a service's or a package's window: that row (or column) of the cube across time. For a client:
// what he took (services, packages or contracts) in each period; for a service or package: who took it and when. Money or quantity,
// with the sums row and column (the same numbers as the cube's tables), and an Excel export of both.
// modeIds: the cube views offered, each with the id the focus has in it (a package's contracts use 1000000 + its id).
// =====================================================================================================
struct UsageState { std::string from, to; int unit = 2, pick = 0; bool money = true; };
static const char* kUsageModeName[] = { "Υπηρεσίες", "Πακέτα", "Συμβάσεις" };
static const char* kUsageUnits[] = { "Ημέρα", "Εβδομάδα", "Μήνας", "Τρίμηνο", "Έτος" };
static void DrawUsageStats(const char* id, int focusAx, const std::vector<std::pair<int, int>>& modeIds, const std::string& who) {
    static std::map<std::string, UsageState> states; UsageState& st = states[id];
    if (st.from.empty()) { st.to = CurrentDateString(); const int y = std::atoi(st.to.substr(0, 4).c_str()) - 1, m = std::atoi(st.to.substr(5, 2).c_str());
        char b[16]; std::snprintf(b, sizeof b, "%04d-%02d-01", m == 12 ? y + 1 : y, m == 12 ? 1 : m + 1); st.from = b; }      // the last 12 months
    st.pick = std::clamp(st.pick, 0, (int)modeIds.size() - 1);
    const int mode = modeIds[st.pick].first, fid = modeIds[st.pick].second;
    ImGui::PushID(id);
    DrawDateRange("usrange", st.from, st.to);
    if (st.from.empty()) { st.from = g_app.conn->firstChargeDate(); if (st.from.empty()) st.from = CurrentDateString(); }      // «όλες οι ημερομηνίες»: from the first charge
    if (st.to.empty()) st.to = CurrentDateString();
    if (st.from > st.to) std::swap(st.from, st.to);
    ImGui::SameLine(); ImGui::SetNextItemWidth(110); ImGui::Combo("##usunit", &st.unit, kUsageUnits, IM_ARRAYSIZE(kUsageUnits));
    // the next group on this line if it fits, else on a line of its own (a narrow window)
    const float rightEdge = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    auto radiosW = [](std::initializer_list<const char*> names) { float w = 0; for (const char* n : names) w += ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(n).x + ImGui::GetStyle().ItemSpacing.x; return w; };
    auto nextGroup = [&](float w, float gap) { if (ImGui::GetItemRectMax().x + gap + w <= rightEdge) ImGui::SameLine(0, gap); };
    if (modeIds.size() > 1) {
        float w = 0; for (auto& mi : modeIds) w += radiosW({ kUsageModeName[mi.first] });
        nextGroup(w, ImGui::GetStyle().ItemSpacing.x);
        for (int k = 0; k < (int)modeIds.size(); k++) { if (k) ImGui::SameLine(); if (ImGui::RadioButton(kUsageModeName[modeIds[k].first], st.pick == k)) st.pick = k; }
    }
    nextGroup(radiosW({ "Χρήματα", "Ποσότητα" }), 18); if (ImGui::RadioButton("Χρήματα", st.money)) st.money = true; ImGui::SameLine(); if (ImGui::RadioButton("Ποσότητα", !st.money)) st.money = false;
    static std::map<std::string, Cached<DataConn::CubeData>> dc;
    const DataConn::CubeData& data = dc[id].get(st.from + "|" + st.to + "|" + std::to_string(st.unit) + "|" + std::to_string(mode),
                                                [&] { return g_app.conn->historyCube(st.from, st.to, st.unit, mode); });
    // the other axis: a client's items, or an item's clients
    std::map<int, int> rowOf; std::vector<int> rowIds;
    const int nb = (int)data.buckets.size();
    std::vector<std::vector<double>> m; std::vector<std::vector<long long>> q;
    for (auto& c : data.cells) {
        if ((focusAx == 0 ? c.user_id : c.service_id) != fid || c.t < 0 || c.t >= nb) continue;
        const int other = focusAx == 0 ? c.service_id : c.user_id;
        auto it = rowOf.find(other);
        if (it == rowOf.end()) { it = rowOf.emplace(other, (int)rowIds.size()).first; rowIds.push_back(other); m.emplace_back(nb, 0.0); q.emplace_back(nb, 0); }
        m[it->second][c.t] += c.money; q[it->second][c.t] += c.qty;
    }
    std::map<int, std::string> names;
    for (auto& k : (focusAx == 0 ? data.services : data.users)) names[k.id] = k.name;
    const int R = (int)rowIds.size();
    std::vector<double> rsm(R, 0.0), csm(nb, 0.0); std::vector<long long> rsq(R, 0), csq(nb, 0); double allM = 0; long long allQ = 0;
    for (int r = 0; r < R; r++) for (int t = 0; t < nb; t++) { m[r][t] = RoundMoney(m[r][t]); rsm[r] += m[r][t]; csm[t] += m[r][t]; rsq[r] += q[r][t]; csq[t] += q[r][t]; allM += m[r][t]; allQ += q[r][t]; }
    for (auto& v : rsm) v = RoundMoney(v); for (auto& v : csm) v = RoundMoney(v); allM = RoundMoney(allM);
    std::vector<int> order(R); for (int r = 0; r < R; r++) order[r] = r;
    std::stable_sort(order.begin(), order.end(), [&](int x, int y) { return st.money ? rsm[x] > rsm[y] : rsq[x] > rsq[y]; });
    const char* otherName = focusAx == 0 ? kUsageModeName[mode] : "Πελάτες";
    {   // tiles
        int best = -1; for (int t = 0; t < nb; t++) if (best < 0 || (st.money ? csm[t] > csm[best] : csq[t] > csq[best])) best = t;
        if (ImGui::BeginTable("ustiles", 4, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); StatTile("Χρήματα στο διάστημα", Eur(allM), kColIn, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 92));
            ImGui::TableNextColumn(); StatTile(mode == 1 ? "Πακέτα" : mode == 2 ? "Συμβάσεις (ανά βήμα)" : "Χρεώσεις", std::to_string(allQ), ImVec4(0.55f, 0.75f, 1.0f, 1), nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 92));
            ImGui::TableNextColumn(); StatTile(otherName, std::to_string(R), ImVec4(0.75f, 0.65f, 1.0f, 1), nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 92));
            ImGui::TableNextColumn(); StatTile("Καλύτερο βήμα", best >= 0 && (st.money ? csm[best] > 0 : csq[best] > 0) ? data.buckets[best] : std::string("—"), ImVec4(0.95f, 0.75f, 0.45f, 1),
                                               best >= 0 && csm[best] > 0 ? Eur(csm[best]).c_str() : nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 92));
            ImGui::EndTable();
        }
    }
    auto exportBoth = [&]() {
        auto sheet = [&](bool money) {
            xlsx::Sheet sh; sh.name = money ? "Χρήματα" : "Ποσότητα"; sh.freezeRows = 1; sh.freezeCols = 1;
            std::vector<xlsx::Cell> h = { xlsx::T(std::string(otherName) + " \\ " + kUsageUnits[st.unit], xlsx::Header) };
            for (auto& b : data.buckets) h.push_back(xlsx::T(b, xlsx::Header));
            h.push_back(xlsx::T("Σύνολο", xlsx::Header)); sh.rows.push_back(h);
            for (int r : order) {
                std::vector<xlsx::Cell> row = { xlsx::T(names.count(rowIds[r]) ? names[rowIds[r]] : "#" + std::to_string(rowIds[r])) };
                for (int t = 0; t < nb; t++) row.push_back(money ? xlsx::N(m[r][t], xlsx::Money) : xlsx::N((double)q[r][t], xlsx::Int));
                row.push_back(money ? xlsx::N(rsm[r], xlsx::SumMoney) : xlsx::N((double)rsq[r], xlsx::SumInt));
                sh.rows.push_back(row);
            }
            std::vector<xlsx::Cell> sum = { xlsx::T("Σύνολο", xlsx::SumLabel) };
            for (int t = 0; t < nb; t++) sum.push_back(money ? xlsx::N(csm[t], xlsx::SumMoney) : xlsx::N((double)csq[t], xlsx::SumInt));
            sum.push_back(money ? xlsx::N(allM, xlsx::SumMoney) : xlsx::N((double)allQ, xlsx::SumInt));
            sh.rows.push_back(sum);
            return sh; };
        const std::string title = who + " - χρήση ανά " + std::string(kUsageUnits[st.unit]).substr(0) + " (" + kUsageModeName[mode] + ")";
        SaveWorkbook(who + " - " + kUsageModeName[mode], { sheet(true), sheet(false), ExportInfoSheet(title, { { "Διάστημα", DateGr(st.from) + " – " + DateGr(st.to) },
            { "Βήμα χρόνου", kUsageUnits[st.unit] }, { "Γραμμές", std::to_string(R) + " " + otherName }, { "Σύνολο", Eur(allM) + " · " + std::to_string(allQ) } }) });
    };
    if (R == 0) { ImGui::TextDisabled("Τίποτα σε αυτό το διάστημα (%s).", kUsageModeName[mode]); ImGui::PopID(); return; }
    {   const float bw = ImGui::CalcTextSize("Excel").x + ImGui::GetFrameHeight() * 0.82f + 14;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - bw));
        if (ExcelButton("##usexcel", "Εξαγωγή σε Excel: χρήματα και ποσότητα, με τα σύνολα γραμμών και στηλών")) exportBoth(); }
    // heat by rank among the non-zero cells (the cube's colours)
    std::vector<double> nz; for (int r = 0; r < R; r++) for (int t = 0; t < nb; t++) { const double v = st.money ? m[r][t] : (double)q[r][t]; if (v != 0) nz.push_back(v); }
    std::sort(nz.begin(), nz.end());
    auto heat = [&](double v) -> ImU32 { if (v == 0 || nz.empty()) return 0; const size_t lo = std::lower_bound(nz.begin(), nz.end(), v) - nz.begin(), le = std::upper_bound(nz.begin(), nz.end(), v) - nz.begin();
        const unsigned c = DataConn::Heat(nz.size() == 1 ? 0.5 : ((double)lo + (double)le - 1.0) / (2.0 * (double)(nz.size() - 1))); return (c & 0x00ffffffu) | (110u << 24); };
    // the grid on the list module: a row per client / service / package, a column per time step, the totals last
    std::vector<std::string> colNames = { otherName }; for (int t = 0; t < nb; t++) colNames.push_back(data.buckets[t]); colNames.push_back("Σύνολο");
    static std::map<std::string, std::vector<std::string>> keep; static std::map<std::string, std::vector<ListColDef>> defs;
    auto& kn = keep[id]; auto& kd = defs[id];
    if (kn != colNames) { kn = colNames; kd.clear(); for (auto& n : kn) kd.push_back({ n.c_str(), ImGuiTableColumnFlags_WidthFixed, 0.0f, true }); }
    std::vector<int> rowsIdx(order.begin(), order.end()); rowsIdx.push_back(-1);           // -1: the totals row
    auto val = [&](int r, int t) -> double {
        if (r < 0) return t < nb ? (st.money ? csm[t] : (double)csq[t]) : (st.money ? allM : (double)allQ);
        return t < nb ? (st.money ? m[r][t] : (double)q[r][t]) : (st.money ? rsm[r] : (double)rsq[r]); };
    auto nameOf = [&](int r) { return r < 0 ? std::string("Σύνολο") : names.count(rowIds[r]) ? names[rowIds[r]] : "#" + std::to_string(rowIds[r]); };
    auto numText = [&](double v) { return st.money ? (v != 0 ? Eur(v) : std::string()) : (v != 0 ? std::to_string((long long)v) : std::string()); };
    auto text = [&](const int& r, int c) -> std::string { return c == 0 ? nameOf(r) : numText(val(r, c - 1)); };
    auto cell = [&](const int& r, int c) {
        const bool total = r < 0;
        if (total) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(255, 225, 150, 28));
        if (c == 0) {
            const std::string nm = nameOf(r);
            if (total) ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.6f, 1), "Σύνολο");
            else if (focusAx == 1) { if (LinkCell(nm)) OpenUserProfile(rowIds[r]); }                  // a client: his window
            else if (mode == 0) { if (LinkCell(nm)) OpenServiceDetail(rowIds[r]); }               // a service: its window
            else if (mode == 1 && rowIds[r] > 0) { if (LinkCell(nm)) OpenPackageView(rowIds[r]); } // a package: its window
            else CellText(nm.c_str());
            return;
        }
        const double v = val(r, c - 1); const bool sum = total || c == nb + 1;
        if (!sum) if (const ImU32 hc = heat(v)) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, hc);
        const std::string t = numText(v);
        if (t.empty()) { ImGui::TextDisabled(sum ? "–" : ""); return; }
        const float w = ImGui::CalcTextSize(t.c_str()).x; ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - w));
        if (sum) ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.6f, 1), "%s", t.c_str()); else ImGui::TextUnformatted(t.c_str());
    };
    static std::map<std::string, ListView> views; ListView& g = views[id]; g.rememberOrder = false;
    g.pager.pageSize = std::max(g.pager.pageSize, 40);
    DrawMiniList((std::string(id) + "_usage").c_str(), g, kd.data(), (int)kd.size(), rowsIdx, text, cell, [](const int&) {});
    ImGui::PopID();
}

// Line graphs of a set of service lines over the chosen period (per day when it is short, per month when it is long): what was charged and
// collected, what is owed, what it cost us and what of that we still owe, and how often. Hover: the exact values of that day / month.
void DrawLineGraphs(const char* id, const std::vector<DataConn::ClientChargeRow>& rows, const std::string& from, const std::string& to, bool partner) {
    if (rows.empty()) { ImGui::TextDisabled("Καμία κίνηση στο διάστημα."); return; }
    auto parse = [](const std::string& d, int& y, int& m, int& dd) { y = 0; m = 1; dd = 1; std::sscanf(d.c_str(), "%d-%d-%d", &y, &m, &dd); };
    std::string lo = from, hi = to;
    if (lo.empty() || hi.empty()) { std::string mn = rows[0].date, mxd = rows[0].date; for (auto& r : rows) { mn = std::min(mn, r.date); mxd = std::max(mxd, r.date); } if (lo.empty()) lo = mn; if (hi.empty()) hi = mxd; }
    int ly, lm, ld, hy, hm, hd; parse(lo, ly, lm, ld); parse(hi, hy, hm, hd);
    const long long d0 = DaysFromCivil(ly, lm, ld), d1 = DaysFromCivil(hy, hm, hd);
    static std::map<std::string, int> stepOf; int& step = stepOf[id];       // 0 automatic, 1 day, 2 week, 3 month, 4 quarter, 5 year
    static const char* kSteps[] = { "Αυτόματα", "Ημέρα", "Εβδομάδα", "Μήνας", "Τρίμηνο", "Έτος" };
    int unit = step != 0 ? step : (d1 - d0 <= 92 ? 1 : 3);
    if (unit == 1 && d1 - d0 > 1500) unit = 2;                              // never thousands of points
    const bool daily = unit == 1;
    const int months = (hy * 12 + hm) - (ly * 12 + lm);
    const int n = unit == 1 ? (int)std::max(1LL, d1 - d0 + 1) : unit == 2 ? (int)std::max(1LL, (d1 - d0) / 7 + 1)
                : unit == 3 ? std::max(1, months + 1) : unit == 4 ? std::max(1, ((hy * 12 + hm - 1) / 3) - ((ly * 12 + lm - 1) / 3) + 1) : std::max(1, hy - ly + 1);
    std::vector<std::array<double, 6>> b((size_t)n, std::array<double, 6>{});       // due, paid, owed, cost, cost owed, count
    for (auto& r : rows) {
        int y, m, d; parse(r.date, y, m, d);
        const long long dd = DaysFromCivil(y, m, d) - d0;
        const int i = unit == 1 ? (int)dd : unit == 2 ? (dd < 0 ? -1 : (int)(dd / 7)) : unit == 3 ? (y * 12 + m) - (ly * 12 + lm)
                    : unit == 4 ? ((y * 12 + m - 1) / 3) - ((ly * 12 + lm - 1) / 3) : y - ly;
        if (i < 0 || i >= n) continue;
        auto& e = b[(size_t)i]; e[0] += r.due; e[1] += r.paid; e[2] += r.balance; e[3] += r.cost; e[4] += r.cost - r.costPaid; e[5] += 1;
    }
    auto label = [&](int i) -> std::string {
        if (daily) return DateGr(IsoFromDays(d0 + i));
        if (unit == 2) return "εβδ. " + DateGr(IsoFromDays(d0 + 7LL * i));
        char s[24];
        if (unit == 4) { const int q = (ly * 12 + lm - 1) / 3 + i; std::snprintf(s, sizeof s, "Τ%d/%d", q % 4 + 1, q / 4); return s; }
        if (unit == 5) { std::snprintf(s, sizeof s, "%d", ly + i); return s; }
        const int mm = ly * 12 + (lm - 1) + i; std::snprintf(s, sizeof s, "%02d.%d", mm % 12 + 1, mm / 12); return s; };
    struct Ser { int k; ImVec4 col; const char* name; };
    struct G { const char* title; std::vector<Ser> s; bool money; };
    std::vector<G> gs;
    if (partner) {      // a partner: what he charged us, what we paid, what we still owe, how many jobs
        gs = { { "Μας χρέωσε / Πληρώσαμε", { { 0, ImVec4(0.55f, 0.80f, 1.0f, 1), "Μας χρέωσε" }, { 1, kColOut, "Πληρώσαμε" } }, true },
               { "Οφείλουμε", { { 2, kColWeOwe, "Οφείλουμε" } }, true },
               { "Συχνότητα (δουλειές)", { { 5, ImVec4(0.75f, 0.60f, 1.0f, 1), "Δουλειές" } }, false } };
    } else {
        gs = { { "Χρεώθηκε / Εισπράχθηκε", { { 0, ImVec4(0.55f, 0.80f, 1.0f, 1), "Χρεώθηκε" }, { 1, kColIn, "Εισπράχθηκε" } }, true },
               { "Οφειλές", { { 2, kColOwed, "Οφειλές" } }, true },
               { "Συχνότητα (γραμμές)", { { 5, ImVec4(0.75f, 0.60f, 1.0f, 1), "Γραμμές" } }, false } };
        if (kWeOwePartners) gs.insert(gs.begin() + 2, G{ "Κόστος / Οφείλουμε", { { 3, kColOut, "Κόστος" }, { 4, kColWeOwe, "Οφείλουμε" } }, true });   // (out of the screen for now)
    }
    ImGui::PushID(id);
    ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Βήμα γραφημάτων:"); ImGui::SameLine(); ImGui::SetNextItemWidth(130);
    { const ImVec2 cp = ImGui::GetCursorScreenPos(); UI_NOTE("##gstep", cp, ImVec2(cp.x + 130, cp.y + ImGui::GetFrameHeight())); }
    ImGui::Combo("##gstep", &step, kSteps, IM_ARRAYSIZE(kSteps));
    if (step == 0) { ImGui::SameLine(); ImGui::TextDisabled("(%s)", kSteps[unit]); }
    if (ImGui::BeginTable("gr", (int)gs.size(), ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        for (int k = 0; k < (int)gs.size(); k++) {
            ImGui::TableNextColumn(); ImGui::PushID(k);
            ImGui::TextDisabled("%s", gs[k].title);
            const ImVec2 p = ImGui::GetCursorScreenPos(); const float w = std::max(80.0f, ImGui::GetContentRegionAvail().x - 6.0f), h = 118.0f, padL = 4, padB = 4, padT = 8;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(24, 29, 38, 255), 4.0f);
            double mx = 0; for (auto& e : b) for (auto& s : gs[k].s) mx = std::max(mx, std::max(0.0, e[(size_t)s.k]));
            const double realMax = mx; if (mx <= 0) mx = 1;
            for (int gl = 0; gl <= 3; gl++) { const float y = p.y + padT + (h - padT - padB) * (1.0f - gl / 3.0f); dl->AddLine(ImVec2(p.x + padL, y), ImVec2(p.x + w - 4, y), IM_COL32(255, 255, 255, gl == 0 ? 40 : 16)); }
            auto X = [&](int i) { return p.x + padL + 4 + (n == 1 ? (w - padL - 12) * 0.5f : (w - padL - 12) * (float)i / (float)(n - 1)); };
            auto Y = [&](double v) { return p.y + padT + (h - padT - padB) * (1.0f - (float)(std::max(0.0, v) / mx)); };
            for (auto& s : gs[k].s) {
                const ImU32 c = ImGui::GetColorU32(s.col), cf = ImGui::GetColorU32(ImVec4(s.col.x, s.col.y, s.col.z, 0.14f));
                std::vector<ImVec2> pts; for (int i = 0; i < n; i++) pts.push_back(ImVec2(X(i), Y(b[(size_t)i][(size_t)s.k])));
                const float base = p.y + h - padB;
                if (gs[k].s.size() == 1) for (int i = 0; i + 1 < n; i++) dl->AddQuadFilled(pts[(size_t)i], pts[(size_t)i + 1], ImVec2(pts[(size_t)i + 1].x, base), ImVec2(pts[(size_t)i].x, base), cf);
                if (n >= 2) dl->AddPolyline(pts.data(), n, c, ImDrawFlags_None, 2.0f);
                if (n <= 45) for (auto& q : pts) dl->AddCircleFilled(q, 2.6f, c);
                if (n == 1) dl->AddCircleFilled(pts[0], 4.0f, c);
            }
            ImGui::InvisibleButton("##g", ImVec2(w, h));
            if (ImGui::IsItemHovered()) {
                const int i = std::clamp((int)std::lround((ImGui::GetIO().MousePos.x - (p.x + padL + 4)) / std::max(1.0f, (w - padL - 12) / (float)std::max(1, n - 1))), 0, n - 1);
                dl->AddLine(ImVec2(X(i), p.y + padT), ImVec2(X(i), p.y + h - padB), IM_COL32(255, 255, 255, 90));
                ImGui::BeginTooltip(); ImGui::TextUnformatted(label(i).c_str());
                for (auto& s : gs[k].s) { const double v = b[(size_t)i][(size_t)s.k]; ImGui::TextColored(s.col, "%s: %s", s.name, gs[k].money ? Eur(v).c_str() : std::to_string((int)v).c_str()); }
                ImGui::EndTooltip();
            }
            ImGui::TextDisabled("%s – %s · max %s", label(0).c_str(), label(n - 1).c_str(), gs[k].money ? Eur(realMax).c_str() : std::to_string((int)realMax).c_str());
            for (auto& s : gs[k].s) if (gs[k].s.size() > 1) { ImGui::TextColored(s.col, "■ %s", s.name); ImGui::SameLine(); }
            ImGui::NewLine();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::PopID();
}

// The profit of a period split by the state of its money, both sides at once: what is owed TO us (collected or not) × what WE owe
// for it (the cost paid or not). Each charge falls in one of the four boxes: fully collected or not (a part still owed counts as not),
// its cost fully paid or not (a charge without a cost has nothing to pay, so it counts as paid). Clicking a box shows its charges below.
static int ProfitSplitBox(const DataConn::ClientChargeRow& r) {
    const bool collected = ToCents(r.balance) <= 0, paid = ToCents(r.cost) - ToCents(r.costPaid) <= 0;
    return (collected ? 0 : 2) + (paid ? 0 : 1);
}
static void DrawProfitSplit(const std::vector<DataConn::ClientChargeRow>& rows, int* filterPtr) {
    // four rectangles, like the money tiles: the profit of each state; on a card a click shows that state's charges in the list
    int noFilter = -1; int& filter = filterPtr ? *filterPtr : noFilter;
    struct Box { int n = 0; long long due = 0, in = 0, cost = 0, out = 0; } bx[4];
    for (auto& r : rows) { Box& b = bx[ProfitSplitBox(r)]; b.n++; b.due += ToCents(r.due); b.in += ToCents(r.paid); b.cost += ToCents(r.cost); b.out += ToCents(r.costPaid); }
    // short names (a card's tile is narrow); the tooltip says exactly what is in each
    static const char* const kName[4] = { "Καθαρό κέρδος", "Χρωστάμε το κόστος", "Περιμένουμε είσπραξη", "Όλα ανοιχτά" };
    static const char* const kTip[4] = { "Εισπράχθηκαν και το κόστος τους πληρώθηκε (ή δεν έχουν κόστος): το κέρδος είναι πια δικό μας.",
                                         "Εισπράχθηκαν, αλλά χρωστάμε ακόμα το κόστος τους στον συνεργάτη.",
                                         "Δεν εισπράχθηκαν (όλο ή ένα μέρος), ενώ το κόστος τους πληρώθηκε (ή δεν έχουν κόστος).",
                                         "Δεν εισπράχθηκαν και χρωστάμε ακόμα το κόστος τους." };
    const ImVec4 kAcc[4] = { kColIn, kColWeOwe, kColOwed, kColMuted };
    if (ImGui::BeginTable("##psplit", 4, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        for (int k = 0; k < 4; k++) {
            ImGui::TableNextColumn(); ImGui::PushID(k);
            const Box& b = bx[k]; const long long profit = b.due - b.cost;
            const std::string sub = b.n == 0 ? std::string("καμία χρέωση") : std::to_string(b.n) + (b.n == 1 ? " χρέωση" : " χρεώσεις") + (filter == k ? "  ◄ στη λίστα" : "");
            { const ImVec2 tp = ImGui::GetCursorScreenPos(); const char* nid[4] = { "##psplit0", "##psplit1", "##psplit2", "##psplit3" };
              UI_NOTE(nid[k], tp, ImVec2(tp.x + ImGui::GetContentRegionAvail().x, tp.y + 96)); (void)nid; }      // the tests find the tiles by these
            StatTile(kName[k], Eur(FromCents(profit)), b.n ? kAcc[k] : kColMuted, sub.c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 96));
            if (ImGui::IsItemHovered()) {
                if (filterPtr) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("%s\nΚέρδος = χρεώσαμε %s − κόστος %s\nΕισπράξαμε %s · πληρώσαμε %s · στο ταμείο τώρα %s%s", kTip[k], Eur(FromCents(b.due)).c_str(), Eur(FromCents(b.cost)).c_str(),
                                  Eur(FromCents(b.in)).c_str(), Eur(FromCents(b.out)).c_str(), Eur(FromCents(b.in - b.out)).c_str(),
                                  filterPtr ? (filter == k ? "\nΚλικ: όλες οι χρεώσεις στη λίστα" : "\nΚλικ: μόνο αυτές στη λίστα") : "");
            }
            if (filterPtr && ImGui::IsItemClicked(0)) filter = filter == k ? -1 : k;
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

// What is owed NOW on a client's or a service's card, whatever the period below: every open bill (all dates), each with «Είσπραξη»;
// a client's card also collects all of them at once. Not-yet-due installments are left out (they are not owed yet).
struct OpenOwingRow { int charge_id = -1; std::string date, client, label; double due = 0, balance = 0; std::string from, fromName, partner; };
static std::map<std::string, bool> g_cardWithContracts;          // a service's / package's card: also its contracts (off to start with)
static bool& CardWithContracts(const std::string& id) { return g_cardWithContracts.emplace(id, false).first->second; }
// the «with contracts» switch, at the top right of a service's or package's card
void CardContractsSwitch(const std::string& id, bool sameLine) {
    bool& on = CardWithContracts(id);
    const char* lbl = "Μαζί οι συμβάσεις";
    const float w = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(lbl).x;
    if (sameLine) ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 12, ImGui::GetWindowContentRegionMax().x - w));
    ImGui::Checkbox((std::string(lbl) + "##wc" + id).c_str(), &on);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(on ? "Μετράνε και οι δόσεις των συμβάσεων που την περιλαμβάνουν (κλικ: χωρίς συμβάσεις)"
                                                     : "Χωρίς τις συμβάσεις: μόνο οι χρεώσεις της (κλικ: να μετρήσουν και οι συμβάσεις που την περιλαμβάνουν)");
}
static void DrawCardOpenOwings(const std::string& id, int userId, const std::vector<int>& svc, bool forClient, int pkgId = 0) {
    static std::map<std::string, Cached<std::vector<OpenOwingRow>>> cache;
    const bool withC = !forClient;
    const auto& rows = cache[id].get(withC ? "c" : "", [&] {
        std::vector<OpenOwingRow> v;
        if (forClient) {
            std::map<int, std::pair<std::string, std::string>> from;      // charge -> service / part of a package / part of a contract
            std::map<int, std::string> part;                               // charge -> the partner it names
            for (auto& r : g_app.conn->pageClientCharges(userId, "", "", SortSpec{}, 0, 1000000)) { from[r.charge_id] = { r.from, r.fromName }; part[r.charge_id] = r.partner; }
            for (auto& c : g_app.conn->getOpenCharges(userId)) {
                if (c.direction != "in" || c.status == "future" || ToCents(c.balance) <= 0) continue;
                if (c.joint_op_id > 0 || !from.count(c.id)) continue;    // the building's management money is on its management tab, not the client's card
                char d[16]; std::snprintf(d, sizeof(d), "%04d-%02d-%02d", c.year, c.month, c.day);
                auto f = from.find(c.id);
                v.push_back({ c.id, d, std::string(), ChargeLabel(c), c.amount_due, c.balance, f == from.end() ? std::string("Κοινόχρηστο") : f->second.first, f == from.end() ? std::string() : f->second.second, part[c.id] });
            }
            std::sort(v.begin(), v.end(), [](const OpenOwingRow& a, const OpenOwingRow& b) { return a.date < b.date; });
        } else {
            for (auto& r : g_app.conn->entityCharges(pkgId > 0 ? 0 : (svc.empty() ? 0 : svc[0]), pkgId, "", "", withC)) {
                if (r.status == "future" || ToCents(r.balance) <= 0) continue;
                v.push_back({ r.charge_id, r.date, r.client, r.service, r.due, r.balance, r.from, r.fromName, r.partner });
            }
            std::sort(v.begin(), v.end(), [](const OpenOwingRow& a, const OpenOwingRow& b) { return a.date < b.date; });
        }
        return v; });
    long long tot = 0; std::set<std::string> who; for (auto& r : rows) { tot += ToCents(r.balance); who.insert(r.client); }
    const std::string head = rows.empty() ? std::string("Ανοιχτές οφειλές: καμία###openow")
        : "Ανοιχτές οφειλές (όλες οι ημερομηνίες): " + std::to_string(rows.size()) + (rows.size() == 1 ? " χρέωση · " : " χρεώσεις · ") + Eur(FromCents(tot)) +
          (forClient ? std::string() : " · " + std::to_string(who.size()) + (who.size() == 1 ? " πελάτης" : " πελάτες")) + "###openow";
    ImGui::TextColored(rows.empty() ? kColIn : kColOwed, "%s", head.substr(0, head.find("###")).c_str());
    if (rows.empty()) return;
    if (forClient) {
        ImGui::TextDisabled("«Είσπραξη» σε μία γραμμή· το ποσό αλλάζει (μέρος της οφειλής), μοιράζεται από τις παλαιότερες");
    } else ImGui::TextDisabled((kReceipts ? "«Είσπραξη» σε μία γραμμή: η πληρωμή του πελάτη (όλο ή μέρος), με απόδειξη" : "«Είσπραξη» σε μία γραμμή: η πληρωμή του πελάτη (όλο ή μέρος)"));
    enum { OO_DATE, OO_CLIENT, OO_LABEL, OO_FROM, OO_FROMNAME, OO_PARTNER, OO_DUE, OO_LEFT, OO_ACT, OO_N };
    static const ListColDef cols[OO_N] = { LC("Ημ/νία"), LC("Πελάτης"), LC("Υπηρεσία"), LC("Από"), LC("Πακέτο / σύμβαση"), LC("Συνεργάτης"), LC("Χρεώθηκε"), LC("Υπόλοιπο"), LCA };
    static std::map<std::string, ListView> grids;
    auto text = [](const OpenOwingRow& r, int c) -> std::string {
        switch (c) { case OO_DATE: return DateGr(r.date); case OO_CLIENT: return r.client; case OO_LABEL: return r.label; case OO_FROM: return r.from; case OO_FROMNAME: return r.fromName; case OO_PARTNER: return r.partner; case OO_DUE: return Eur(r.due); case OO_LEFT: return Eur(r.balance); default: return ""; } };
    auto text_num_openowings = [&](const OpenOwingRow& r, int c) -> double {
        switch (c) { case OO_DATE: return std::nan(""); case OO_CLIENT: return std::nan(""); case OO_LABEL: case OO_FROM: case OO_FROMNAME: case OO_PARTNER: return std::nan(""); case OO_DUE: return (double)(r.due); case OO_LEFT: return (double)(r.balance); default: return std::nan(""); }  return std::nan(""); };
    grids[id].Numbers({ {OO_DUE, LN_MONEY, true}, {OO_LEFT, LN_MONEY, false} });
    DrawMiniListN("openowings", grids[id], cols, OO_N, rows, text, [&](const OpenOwingRow& r, int c) {
        if (c == OO_ACT) {
            if (ImGui::SmallButton("Είσπραξη")) { Payment p = g_app.conn->getPaymentById(r.charge_id); if (p.id > 0) OpenRecordPaymentFor(p); }
            ImGui::SameLine(); if (ImGui::SmallButton("Προβολή")) OpenPaymentView(r.charge_id);
        } else if (c == OO_LEFT) ImGui::TextColored(kColOwed, "%s", text(r, c).c_str());
        else if (c == OO_FROM) ImGui::TextColored(r.from == "Μέρος πακέτου" ? ImVec4(0.75f, 0.65f, 1.0f, 1) : r.from == "Μέρος σύμβασης" ? kColSched : ImGui::GetStyleColorVec4(ImGuiCol_Text), "%s", r.from.c_str());
        else if ((c == OO_FROMNAME && r.fromName.empty()) || (c == OO_PARTNER && r.partner.empty())) ImGui::TextDisabled("—");
        else if (c == OO_CLIENT) { if (LinkCell(r.client)) { Payment p = g_app.conn->getPaymentById(r.charge_id); if (p.user_id > 0) OpenUserProfile(p.user_id); } }
        else CellText(text(r, c).c_str()); }, [](const OpenOwingRow& r) { OpenPaymentView(r.charge_id); }, text_num_openowings);
    ImGui::Spacing();
}

// One profile page (a client's or a service's): ONE date range on top (this month to start with), the sums of that period, the graphs of
// that period, then the analytical list of everything that was charged in it. Nothing else.
void DrawDetailsBox(const char* id, const char* title, const std::vector<std::pair<std::string, std::string>>& rows, const std::function<void()>& onEdit) {
    ImGui::PushID(id);
    ImGui::BeginChild("details", ImVec2(0, 0), ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(ImVec4(0.70f, 0.85f, 1.0f, 1.0f), "%s", title);
    if (onEdit) {
        const char* lbl = "Επεξεργασία";
        const float x = ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize(lbl).x - ImGui::GetStyle().FramePadding.x * 2.0f;
        if (x > ImGui::GetCursorPosX()) ImGui::SameLine(x);
        if (ImGui::Button(lbl)) onEdit();
    }
    ImGui::Separator();
    if (ImGui::BeginTable("grid", 2, ImGuiTableFlags_SizingStretchSame)) {
        size_t shown = 0;
        for (size_t i = 0; i < rows.size(); i++) {
            if (rows[i].first.empty()) continue;            // an empty pair: a field out of the screen for now
            if (shown++ % 2 == 0) ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s:", rows[i].first.c_str()); ImGui::SameLine();
            if (rows[i].second.empty()) ImGui::TextDisabled("—"); else ImGui::TextWrapped("%s", rows[i].second.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
    ImGui::PopID();
}

void DrawAnalysis(const std::string& id, int userId, const std::vector<int>& svc, bool forClient, int pkgId, const std::function<void()>& overview) {
    static std::map<std::string, std::pair<std::string, std::string>> range; auto& rg = range[id];
    static std::map<std::string, ListView> grids;
    ImGui::PushID(id.c_str());
    const bool withC = !forClient;           // a service's or package's contracts are always in: the «Από» column tells them apart
    struct Data { std::vector<DataConn::ClientChargeRow> rows; int contracts = 0, packages = 0; };
    static std::map<std::string, Cached<Data>> cache;
    const Data& d = cache[id].get(rg.first + "|" + rg.second + (withC ? "|c" : ""), [&] {
        Data x;
        if (forClient) x.rows = g_app.conn->pageClientCharges(userId, rg.first, rg.second, SortSpec{}, 0, 100000, svc);
        else x.rows = g_app.conn->entityCharges(pkgId > 0 ? 0 : (svc.empty() ? 0 : svc[0]), pkgId, rg.first, rg.second, withC);
        if (forClient && userId > 0) {
            for (auto& c : g_app.conn->pageContracts(userId, 0, "", SortSpec{}, 0, 100000)) if ((rg.first.empty() || c.start_date >= rg.first) && (rg.second.empty() || c.start_date <= rg.second)) x.contracts++;
            auto cube = g_app.conn->historyCube(rg.first.empty() ? "2000-01-01" : rg.first, rg.second.empty() ? "2099-12-31" : rg.second, 4, 1);
            for (auto& c : cube.cells) if (c.user_id == userId) x.packages += c.qty;
        }
        return x; });
    static std::map<std::string, int> splitFilter; int& sf = splitFilter.emplace(id, -1).first->second;
    int tab = 0;
    if (ImGui::BeginTabBar("cardtabs")) {
        if (ImGui::BeginTabItem("Επισκόπηση")) { tab = 1; ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Χρέη")) { tab = 2; ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Κινήσεις")) { tab = 3; ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Στατιστικά")) { tab = 4; ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
    ImGui::BeginChild("cardbody");      // the tabs stay put; only what is under them scrolls
    if (tab == 1) { if (overview) overview(); ImGui::EndChild(); ImGui::PopID(); return; }
    if (tab == 2) { if (forClient ? userId > 0 : (!svc.empty() || pkgId > 0)) DrawCardOpenOwings(id, userId, svc, forClient, pkgId); ImGui::EndChild(); ImGui::PopID(); return; }
    DrawDateRange(("an" + id).c_str(), rg.first, rg.second);
    if (tab == 4) {
    long long due = 0, paid = 0, owed = 0, cost = 0, costPaid = 0; std::set<std::string> clients;
    for (auto& r : d.rows) { due += ToCents(r.due); paid += ToCents(r.paid); owed += ToCents(r.balance); cost += ToCents(r.cost); costPaid += ToCents(r.costPaid); clients.insert(r.client); }
    ImGui::Spacing();
    const int nTiles = kWeOwePartners ? 7 : 3;      // (cost, paid, owed, profit: out of the screen for now)
    if (ImGui::BeginTable("antiles", nTiles, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableNextRow();
        struct Tl { const char* l; long long v; ImVec4 c; };
        const Tl tl[7] = { { "Χρεώθηκε", due, ImVec4(0.55f, 0.80f, 1.0f, 1) }, { forClient ? "Πλήρωσε" : "Εισπράχθηκε", paid, kColIn }, { forClient ? "Χρωστάει" : "Οφειλές", owed, kColOwed },
                           { "Μας κόστισε", cost, kColOut }, { "Πληρώσαμε", costPaid, kColOut }, { "Οφείλουμε", cost - costPaid, kColWeOwe }, { "Κέρδος", due - cost, due - cost >= 0 ? kColIn : kColOut } };
        for (int k = 0; k < nTiles; k++) { ImGui::TableNextColumn(); ImGui::PushID(k); StatTile(tl[k].l, Eur(FromCents(tl[k].v)), tl[k].c, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 70)); ImGui::PopID(); }
        ImGui::EndTable();
    }
    if (forClient) ImGui::TextDisabled("Στο διάστημα: %d υπηρεσίες · %d συμβόλαια · %d πακέτα", (int)d.rows.size(), d.contracts, d.packages);
    else ImGui::TextDisabled("Στο διάστημα: %d εφαρμογές · %d πελάτες", (int)d.rows.size(), (int)clients.size());
    if (kWeOwePartners) DrawProfitSplit(d.rows, &sf);      // (the profit split by cost paid / owed: out of the screen for now)
    else sf = -1;
    if (pkgId > 0) {          // the income of the package by each of its services
        struct BySvc { std::string name; int n = 0; long long due = 0, paid = 0, left = 0, cost = 0, costPaid = 0; };
        std::map<std::string, BySvc> m;
        for (auto& r : d.rows) { BySvc& b = m[r.service]; b.name = r.service; b.n++; b.due += ToCents(r.due); b.paid += ToCents(r.paid); b.left += ToCents(r.balance); b.cost += ToCents(r.cost); b.costPaid += ToCents(r.costPaid); }
        std::vector<BySvc> v; for (auto& [k, b] : m) v.push_back(b);
        std::sort(v.begin(), v.end(), [](const BySvc& a, const BySvc& b) { return a.due > b.due; });
        ImGui::Spacing(); SectionTitle("Έσοδα ανά υπηρεσία του πακέτου");
        if (v.empty()) ImGui::TextDisabled("Καμία χρέωση του πακέτου στο διάστημα.");
        else {
            enum { PSV_SVC, PSV_N, PSV_DUE, PSV_PAID, PSV_LEFT, PSV_COST, PSV_PROFIT, PSV_SHARE, PSV_COUNT };
            static const ListColDef cols[PSV_COUNT] = { LC("Υπηρεσία"), LC("Χρεώσεις"), LC("Χρεώθηκε"), LC("Εισπράχθηκε"), LC("Οφειλές"), LC("Κόστος"), LC("Κέρδος"), LC("Μερίδιο εσόδων") };
            long long all = 0; for (auto& b : v) all += b.due;
            auto text = [all](const BySvc& b, int c) -> std::string {
                switch (c) { case PSV_SVC: return b.name; case PSV_N: return std::to_string(b.n); case PSV_DUE: return Eur(FromCents(b.due)); case PSV_PAID: return Eur(FromCents(b.paid));
                             case PSV_LEFT: return Eur(FromCents(b.left)); case PSV_COST: return kWeOwePartners ? Eur(FromCents(b.cost)) : std::string(); case PSV_PROFIT: return kWeOwePartners ? Eur(FromCents(b.due - b.cost)) : std::string();
                             default: { char t[16]; std::snprintf(t, sizeof t, "%.0f%%", all > 0 ? 100.0 * (double)b.due / (double)all : 0.0); return t; } } };
            static std::map<std::string, ListView> bg;
            auto text_num_pkgbysvc = [all](const BySvc& b, int c) -> double {
                switch (c) { case PSV_SVC: return std::nan(""); case PSV_N: return (double)(b.n); case PSV_DUE: return (double)(FromCents(b.due)); case PSV_PAID: return (double)(FromCents(b.paid));
                             case PSV_LEFT: return (double)(FromCents(b.left)); case PSV_COST: return (double)(FromCents(b.cost)); case PSV_PROFIT: return (double)(FromCents(b.due - b.cost));
                             default: { char t[16]; std::snprintf(t, sizeof t, "%.0f%%", all > 0 ? 100.0 * (double)b.due / (double)all : 0.0); return std::nan(""); } }  return std::nan(""); };
            bg[id].Numbers({ {PSV_N, LN_INT, 0}, {PSV_DUE, LN_MONEY, 0}, {PSV_PAID, LN_MONEY, 1}, {PSV_LEFT, LN_MONEY, 2}, {PSV_COST, LN_MONEY, -1}, {PSV_PROFIT, LN_MONEY, 0} }); bg[id].RowParts({ "Καθαρό", "Οφείλουν" });
            DrawMiniListN("pkgbysvc", bg[id], cols, PSV_COUNT, v, text, [&](const BySvc& b, int c) {
                if (c == PSV_PAID) ImGui::TextColored(kColIn, "%s", text(b, c).c_str());
                else if (c == PSV_LEFT) { if (b.left > 0) ImGui::TextColored(kColOwed, "%s", text(b, c).c_str()); else ImGui::TextDisabled("—"); }
                else if (c == PSV_PROFIT && kWeOwePartners) ImGui::TextColored(b.due - b.cost >= 0 ? kColIn : kColOut, "%s", text(b, c).c_str());
                else CellText(text(b, c).c_str()); }, [](const BySvc&) {}, text_num_pkgbysvc);
        }
    }
    ImGui::Spacing();
    DrawLineGraphs("lg", d.rows, rg.first, rg.second);
    ImGui::EndChild(); ImGui::PopID(); return;
    }
    // ---- «Κινήσεις»: one list; «Από» says whether a line was a service on its own, part of a package or part of a contract
    static const ListColDef cols0[10] = { LC("Ημ/νία"), LC("Πελάτης"), LC("Υπηρεσία"), LC("Χρεώθηκε"), LC("Εισπράξεις"), LC("Οφειλές"), LC("Κόστος"), LC("Πληρώθηκε σε συνεργάτη"), LC("Οφείλουμε"), LC("Συνεργάτης") };
    (void)cols0;
    static const ListColDef cols[12] = { LC("Ημ/νία"), LC("Πελάτης"), LC("Υπηρεσία"), LC("Από"), LC("Πακέτο / σύμβαση"), LC("Χρεώθηκε"), LC("Εισπράξεις"), LC("Οφειλές"),
                                         LC("Κόστος"), LC("Πληρώθηκε σε συνεργάτη"), LC("Οφείλουμε σε συνεργάτη"), LC("Συνεργάτης") };
    auto old = [](int c) { return c < 3 ? c : c - 2; };          // the columns after «Από» and «Πακέτο / σύμβαση» are the old ones
    auto text0 = [forClient](const DataConn::ClientChargeRow& r, int c) -> std::string {
        switch (c) { case 0: return DateGr(r.date); case 1: return forClient ? std::string() : r.client; /* a client's own list needs no client column (an empty column is hidden) */ case 2: return r.service + (r.offerName.empty() ? "" : " [" + r.offerName + "]") + (r.contract ? "  [Σύμβαση]" : ""); case 3: return Eur(r.due); case 4: return Eur(r.paid);
                     case 5: return Eur(r.balance); case 6: case 7: case 8: if (!kWeOwePartners) return std::string();   // (our cost, paid and owed to the partner: out of the screen for now; an empty column is hidden)
                             return c == 6 ? Eur(r.cost) : c == 7 ? Eur(r.costPaid) : Eur(FromCents(ToCents(r.cost) - ToCents(r.costPaid))); default: return r.partner; } };
    auto text = [&](const DataConn::ClientChargeRow& r, int c) -> std::string { return c == 3 ? r.from : c == 4 ? r.fromName : text0(r, old(c)); };
    auto cell = [&](const DataConn::ClientChargeRow& r, int c0) {
        const std::string s = text(r, c0);
        if (c0 == 3) { ImGui::TextColored(r.from == "Υπηρεσία" ? ImGui::GetStyleColorVec4(ImGuiCol_Text) : r.from == "Μέρος πακέτου" ? ImVec4(0.75f, 0.65f, 1.0f, 1) : kColSched, "%s", s.c_str()); return; }
        if (c0 == 4) { if (s.empty()) ImGui::TextDisabled("—"); else CellText(s.c_str()); return; }
        const int c = old(c0);
        switch (c) {
            case 4: ImGui::TextColored(kColIn, "%s", s.c_str()); break;
            case 5: if (r.balance > 0.005) ImGui::TextColored(kColOwed, "%s", s.c_str()); else ImGui::TextDisabled("%s", s.c_str()); break;
            case 6: case 7: if (r.cost > 0.005) ImGui::TextColored(kColOut, "%s", s.c_str()); else ImGui::TextDisabled("%s", s.c_str()); break;
            case 8: if (ToCents(r.cost) - ToCents(r.costPaid) > 0) ImGui::TextColored(kColWeOwe, "%s", s.c_str()); else ImGui::TextDisabled("%s", s.c_str()); break;
            default: CellText(s.c_str()); } };
    static std::vector<DataConn::ClientChargeRow> boxRows;            // the charges of the chosen box (rebuilt each frame: a period's rows)
    if (sf >= 0) { boxRows.clear(); for (auto& r : d.rows) if (ProfitSplitBox(r) == sf) boxRows.push_back(r); }
    if (sf >= 0) { ImGui::TextColored(kColLink, "Μόνο οι χρεώσεις ενός κουτιού (%d).", (int)boxRows.size()); ImGui::SameLine(); if (ImGui::SmallButton("Όλες##sfall")) sf = -1; ImGui::SameLine(); }
    ImGui::TextDisabled(kReceipts ? "Κλικ σε γραμμή: ανοίγει η χρέωση με τις πληρωμές και τις αποδείξεις της." : "Κλικ σε γραμμή: ανοίγει η χρέωση με τις πληρωμές της.");
    auto text_num_analytic0 = [forClient](const DataConn::ClientChargeRow& r, int c) -> double {
        switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); /* a client's own list needs no client column (an empty column is hidden) */ case 2: return std::nan(""); case 3: return (double)(r.due); case 4: return (double)(r.paid);
                     case 5: return (double)(r.balance); case 6: return kWeOwePartners ? (double)(r.cost) : std::nan(""); case 7: return kWeOwePartners ? (double)(r.costPaid) : std::nan(""); case 8: return kWeOwePartners ? (double)(FromCents(ToCents(r.cost) - ToCents(r.costPaid))) : std::nan(""); default: return std::nan(""); }  return std::nan(""); };
    auto text_num_analytic = [&](const DataConn::ClientChargeRow& r, int c) -> double { return (c == 3 || c == 4) ? std::nan("") : text_num_analytic0(r, old(c)); };
    if (kWeOwePartners) { grids[id].Numbers({ {5, LN_MONEY, 0}, {6, LN_MONEY, 1}, {7, LN_MONEY, 2}, {8, LN_MONEY, -1}, {9, LN_MONEY, 0}, {10, LN_MONEY, 0} }); grids[id].RowParts({ "Καθαρό", "Οφείλουν" }); }
    else { grids[id].Numbers({ {5, LN_MONEY, 0}, {6, LN_MONEY, 1}, {7, LN_MONEY, 2} }); }   // (our cost, paid, owed to the partner: out of the screen for now)
    DrawMiniListN("analytic", grids[id], cols, 12, sf >= 0 ? boxRows : d.rows, text, cell, [](const DataConn::ClientChargeRow& r) { OpenPaymentView(r.charge_id); }, text_num_analytic);
    ImGui::EndChild();
    ImGui::PopID();
}


static std::set<int> g_profSettings;      // clients whose settings window (attributes, files) is open
void DrawUserProfileWindow() {
    std::vector<int> ids = g_profileUserIds;
    for (size_t i = 0; i < ids.size(); ++i) {
        int uid = ids[i];
        User u = g_app.conn->getUserById(uid);
        bool closeThis = false;

        ImGuiIO& io = ImGui::GetIO();
        float cascade = (float)i * 26.0f;

        // React-style: default size is proportional to the display, capped at
        // a comfortable max so it doesn't dominate a 4K screen. Min size is
        // enforced so the user can't shrink it into an unusable sliver.
        float defW = std::min(940.0f, io.DisplaySize.x * 0.85f);
        float defH = std::min(660.0f, io.DisplaySize.y * 0.85f);
        defW = std::max(defW, 500.0f);
        defH = std::max(defH, 400.0f);

        std::string title = "Καρτέλα πελάτη: " + u.full_name + "###profile_" + std::to_string(uid);
        ImGui::SetNextWindowSize(ImVec2(defW, defH), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(ImVec2(500, 400), ImVec2(FLT_MAX, FLT_MAX));
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - defW - 60.0f - cascade, 60.0f + cascade),
                                ImGuiCond_FirstUseEver);
        bool winOpen = true;
        ImGui::Begin(title.c_str(), &winOpen, ImGuiWindowFlags_NoCollapse);      // closed with the x of the title bar
        if (!winOpen) closeThis = true;
        if (ImGui::Button("+ Χρέωση υπηρεσίας / πακέτου")) { OpenQuickCharge(u.id, -1, -1); closeThis = true; }     // the card makes way for Χρέωση

        {   const auto ex = ExtraFromJson(u.extra_json);
            auto pick = [&](const char* k, const std::string& own) { if (!own.empty()) return own; for (auto& [xk, xv] : ex) if (xk == k) return xv; return std::string("—"); };
            ImGui::TextDisabled("%s · Διεύθυνση: %s · Περιοχή: %s · Τ.Κ.: %s", u.phone.empty() ? "—" : u.phone.c_str(), pick("Διεύθυνση", u.address).c_str(), pick("Περιοχή", u.area).c_str(), pick("Τ.Κ.", u.postal_code).c_str()); }
        DrawAnalysis("c" + std::to_string(uid), uid, {}, true, 0, [&] {      // Επισκόπηση: his details, his contracts, his score, delete
        // --- Attributes box: auto-height so every field is visible at once,
        //     no scrollbar ever. The whole block sizes itself to its content.
        ImGui::BeginChild("userattrs", ImVec2(0, 0),
            ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY);
        {
            ImGui::TextColored(ImVec4(0.70f,0.85f,1.0f,1.0f), "Στοιχεία Πελάτη");
            {
                const char* editLbl = "Επεξεργασία";
                float editW = ImGui::CalcTextSize(editLbl).x + ImGui::GetStyle().FramePadding.x * 2.0f;
                float tX = ImGui::GetWindowContentRegionMax().x - editW;
                if (tX > ImGui::GetCursorPosX()) ImGui::SameLine(tX);
                if (ImGui::Button(editLbl)) OpenEditUser(u);
            }
            ImGui::Separator();
            if (ImGui::BeginTable("attrsgrid", 2, ImGuiTableFlags_SizingStretchSame)) {
                auto Row = [](const char* k1, const std::string& v1,
                              const char* k2, const std::string& v2) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%s:", k1); ImGui::SameLine();
                    CellText(v1.empty() ? "—" : v1.c_str());
                    ImGui::TableNextColumn();
                    if (k2 && k2[0]) {
                        ImGui::TextDisabled("%s:", k2); ImGui::SameLine();
                        CellText(v2.empty() ? "—" : v2.c_str());
                    }
                };
                Row("Κωδικός",         u.code,          "Ειδικός Κωδικός", u.special_code);
                Row("Τύπος",           KindLabel(u.kind), "DB ID",         std::to_string(u.id));
                Row("Τηλέφωνο",        u.phone,         "Email",           u.email);
                Row("ΑΦΜ",             u.afm,           "Περιοχή",         u.area);
                Row("Διεύθυνση",       u.address,       "Τ.Κ.",            u.postal_code);
                if (u.kind == "building") Row("Διαχειριστής", u.manager_name, "", "");
                Row("Ημ/νία Εισαγωγής", ShowDate(u.created_at), "",              "");
                for (auto& [xk, xv] : ExtraFromJson(u.extra_json)) Row(xk.c_str(), xv, "", "");
                ImGui::EndTable();
            }
        }
        ImGui::EndChild();


        // 2. attached files
        if (ImGui::CollapsingHeader("Συνημμένα πελάτη (συμβόλαια, ταυτότητα, φωτογραφίες)")) DrawAttachmentsPanel("client", u.id);

        // 3. his active contracts
        {   static std::map<int, Cached<std::vector<DataConn::Contract>>> cc;
            const auto& cs = cc[uid].get("", [uid] { std::vector<DataConn::Contract> v;
                for (auto& c : g_app.conn->pageContracts(uid, 0, "", SortSpec{}, 0, 100000)) if (c.open && !c.cancelled) v.push_back(c);
                return v; });
            ImGui::Spacing(); SectionTitle("Ενεργές συμβάσεις");
            if (cs.empty()) ImGui::TextDisabled("Καμία.");
            for (auto& c : cs) {
                ImGui::PushID(c.id);
                if (LinkCell(c.label)) OpenContractView(c.id);
                ImGui::SameLine(); ImGui::TextDisabled("%s – %s · %s · εισπράχθηκαν %s", DateGr(c.start_date).c_str(), DateGr(c.end_date).c_str(), Eur(c.total).c_str(), Eur(c.collected).c_str());
                if (ToCents(c.owedNow) > 0) { ImGui::SameLine(); ImGui::TextColored(kColOwed, "· οφείλονται %s", Eur(c.owedNow).c_str()); }
                ImGui::PopID();
            }
        }
        // 4. his score (Αξιολόγηση)
        {   static std::map<int, QualityView> qv;
            ImGui::Spacing(); SectionTitle("Αξιολόγηση");
            DrawProfileVerdicts(uid);
            DrawQuality(("q" + std::to_string(uid)).c_str(), qv[uid], uid, 0);
        }

            {   std::string gone = g_app.conn->userDeletedAt(uid);
                if (!gone.empty()) { ImGui::Spacing(); ImGui::TextColored(kColMuted, "Πρώην από %s. Το ιστορικό και ό,τι χρωστάει μένουν όπως ήταν.", gone.c_str()); } }
        });
        ImGui::End();

        if (closeThis) {
            g_profileUserIds.erase(
                std::remove(g_profileUserIds.begin(), g_profileUserIds.end(), uid),
                g_profileUserIds.end());
            g_profileHoveredSvc.erase(uid);
        }
    }
}
// a new client of one kind (0 person, 1 building, 2 business)
void OpenAddUserKind(int kind) { OpenAddUser(); g_userDialogKind = kind; }
bool UsersShowResidencePref() { return g_usersShowResidence; }
void SetUsersShowResidencePref(bool on) { g_usersShowResidence = on; }
