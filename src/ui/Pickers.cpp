// Search pickers (client / service / package / partner / building), the date range, the dashboard filter pickers.
#include "Ui.h"
// Business partner (Συνεργάτης) a cost was paid to. A short list, so a plain combo. -1 = nobody in particular.
// noCost: when given, the list also offers "no cost" and tells the caller it was chosen (the cost is then cleared there).
bool PickPartner(const char* id, int& partnerId, float width, bool* noCost) {
    static std::map<std::string, PickerState> states;
    PickerState& ps = states[id];
    static Cached<Partner> curC;
    ImGui::PushID(id);
    std::string cur = "#-1 Κόστος χωρίς όνομα συνεργάτη";
    if (partnerId > 0) {
        const Partner& cp = curC.get(std::to_string(partnerId), [&] { return g_app.conn->getPartner(partnerId); });
        if (cp.id == partnerId) cur = cp.name + (cp.trade.empty() ? "" : "  ·  " + cp.trade);
    }
    if (ImGui::Button((cur + "  ▼").c_str(), ImVec2(width, 0))) { ps = PickerState{}; ImGui::OpenPopup("pickpartner"); }
    bool picked = PickerPopup("pickpartner", ps, "Αναζήτηση συνεργάτη (όνομα, ειδικότητα, τηλέφωνο)…", [&](const std::string& q, int off, bool& done) {
        static Cached<std::pair<std::vector<Partner>, int>> cache;
        const auto& res = cache.get(q + "#" + std::to_string(off), [&] {
            return std::make_pair(g_app.conn->pagePartners(q, true, {}, off, kPickPage), g_app.conn->countPartners(q, true)); });
        if (off == 0 && q.empty() && noCost && ImGui::Selectable("#0 Χωρίς κόστος: δεν χρειάζεται συνεργάτης")) { *noCost = true; partnerId = -1; done = true; }
        if (off == 0 && q.empty() && ImGui::Selectable("#-1 Κόστος χωρίς όνομα συνεργάτη", partnerId <= 0)) { partnerId = -1; done = true; }
        for (auto& pr : res.first) {
            ImGui::PushID(pr.id);
            std::string lb = pr.name + (pr.trade.empty() ? "" : "  ·  " + pr.trade);
            if (ImGui::Selectable(lb.c_str(), pr.id == partnerId)) { partnerId = pr.id; done = true; }
            ImGui::PopID();
        }
        if (res.first.empty()) ImGui::TextDisabled("Κανένας συνεργάτης.");
        return res.second;
    });
    ImGui::PopID();
    return picked;
}
// Client: searches name, phone, code and address. Returns true when a client was chosen.
bool PickClient(const char* id, int& userId, float width) {
    static std::map<std::string, PickerState> states;
    PickerState& ps = states[id];
    ImGui::PushID(id);
    std::string cur = userId > 0 ? g_app.userName(userId) : "Επιλέξτε πελάτη…";
    if (ImGui::Button((cur + "  ▼").c_str(), ImVec2(width, 0))) { ps = PickerState{}; ImGui::OpenPopup("pickcli"); }
    bool picked = PickerPopup("pickcli", ps, "Αναζήτηση: όνομα, τηλέφωνο, κωδικός, διεύθυνση…", [&](const std::string& q, int off, bool& done) {
        static Cached<std::pair<std::vector<User>, int>> cache;
        const auto& res = cache.get(q + "#" + std::to_string(off), [&] {
            return std::make_pair(g_app.conn->pageUsers(q, 0, {}, off, kPickPage), g_app.conn->countUsers(q, 0, {})); });
        if (ImGui::BeginTable("cli", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
            ImGui::TableSetupColumn("Πελάτης", ImGuiTableColumnFlags_WidthStretch, 2.0f);
            ImGui::TableSetupColumn("Τηλέφωνο", ImGuiTableColumnFlags_WidthFixed, 110);
            ImGui::TableSetupColumn("Διεύθυνση", ImGuiTableColumnFlags_WidthStretch, 1.8f);
            for (auto& u : res.first) {
                ImGui::PushID(u.id); ImGui::TableNextRow(); ImGui::TableNextColumn();
                if (ImGui::Selectable(u.full_name.c_str(), u.id == userId, ImGuiSelectableFlags_SpanAllColumns)) { userId = u.id; done = true; }
                ImGui::TableNextColumn(); ImGui::TextDisabled("%s", u.phone.c_str());
                ImGui::TableNextColumn(); ImGui::TextDisabled("%s", u.address.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (res.first.empty()) ImGui::TextDisabled("Κανένας πελάτης.");
        return res.second;
    });
    ImGui::PopID();
    return picked;
}

// Service (catalog services only; joint ones are charged to buildings from Κοινόχρηστα).
bool PickService(const char* id, int& serviceId, float width) {
    static std::map<std::string, PickerState> states;
    PickerState& ps = states[id];
    ImGui::PushID(id);
    std::string cur = serviceId > 0 ? g_app.serviceLabel(serviceId) : "Επιλέξτε υπηρεσία…";
    if (ImGui::Button((cur + "  ▼").c_str(), ImVec2(width, 0))) { ps = PickerState{}; ImGui::OpenPopup("picksvc"); }
    bool picked = PickerPopup("picksvc", ps, "Αναζήτηση υπηρεσίας…", [&](const std::string& q, int off, bool& done) {
        static Cached<std::pair<std::vector<Service>, int>> cache;
        const auto& res = cache.get(q + "#" + std::to_string(off), [&] {
            return std::make_pair(g_app.conn->pageServices(q, off, kPickPage), g_app.conn->countServices(q)); });
        if (ImGui::BeginTable("svc", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
            ImGui::TableSetupColumn("Υπηρεσία", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Τιμή", ImGuiTableColumnFlags_WidthFixed, 80);
            for (auto& s : res.first) {
                ImGui::PushID(s.id); ImGui::TableNextRow(); ImGui::TableNextColumn();
                if (ImGui::Selectable(s.label.c_str(), s.id == serviceId, ImGuiSelectableFlags_SpanAllColumns)) { serviceId = s.id; done = true; }
                if (!s.extra_notes.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", s.extra_notes.c_str());
                ImGui::TableNextColumn(); ImGui::TextDisabled("%s", Eur(s.suggested_price).c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (res.first.empty()) ImGui::TextDisabled("Καμία υπηρεσία.");
        return res.second;
    });
    ImGui::PopID();
    return picked;
}

// Package: name or any of its services; shows how many services and the total price. allLabel: an extra first row
// ("Όλα") that sets -1, for filters.
bool PickPackage(const char* id, int& pkgId, float width, const char* allLabel) {
    static std::map<std::string, PickerState> states;
    PickerState& ps = states[id];
    ImGui::PushID(id);
    static std::map<int, std::string> names;
    if (pkgId > 0 && !names.count(pkgId)) names[pkgId] = g_app.conn->getPackageLabel(pkgId);
    std::string cur = pkgId > 0 ? names[pkgId] : (allLabel ? allLabel : "Επιλέξτε πακέτο…");
    if (ImGui::Button((cur + "  ▼").c_str(), ImVec2(width, 0))) { ps = PickerState{}; ImGui::OpenPopup("pickpkg"); }
    bool picked = PickerPopup("pickpkg", ps, "Αναζήτηση πακέτου ή υπηρεσίας του…", [&](const std::string& q, int off, bool& done) {
        if (allLabel && off == 0 && ImGui::Selectable(allLabel, pkgId <= 0)) { pkgId = -1; done = true; }
        static Cached<std::pair<std::vector<DataConn::PackageRow>, int>> cache;
        const auto& res = cache.get(q + "#" + std::to_string(off), [&] {
            return std::make_pair(g_app.conn->pagePackages(q, {{0, true}}, off, kPickPage), g_app.conn->countPackages(q)); });
        if (ImGui::BeginTable("pkg", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
            ImGui::TableSetupColumn("Πακέτο", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Υπηρεσίες", ImGuiTableColumnFlags_WidthFixed, 80);
            ImGui::TableSetupColumn("Σύνολο", ImGuiTableColumnFlags_WidthFixed, 90);
            for (auto& r : res.first) {
                ImGui::PushID(r.pkg.id); ImGui::TableNextRow(); ImGui::TableNextColumn();
                if (ImGui::Selectable(r.pkg.label.c_str(), r.pkg.id == pkgId, ImGuiSelectableFlags_SpanAllColumns)) {
                    pkgId = r.pkg.id; names[pkgId] = r.pkg.label; done = true; }
                if (ImGui::IsItemHovered() && !r.parts.empty()) ImGui::SetTooltip("%s", r.parts.c_str());
                ImGui::TableNextColumn(); ImGui::TextDisabled("%d", r.components);
                ImGui::TableNextColumn(); ImGui::TextDisabled("%s", Eur(r.total).c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (res.first.empty()) ImGui::TextDisabled("Κανένα πακέτο.");
        return res.second;
    });
    ImGui::PopID();
    return picked;
}

// Building: address, area, ΤΚ, ΑΦΜ.
bool PickBuilding(const char* id, int& buildingId, float width, const char* allLabel) {
    static std::map<std::string, PickerState> states;
    PickerState& ps = states[id];
    ImGui::PushID(id);
    static std::map<int, std::string> names;
    if (buildingId > 0 && !names.count(buildingId)) names[buildingId] = g_app.conn->getBuildingById(buildingId).address;
    std::string cur = buildingId > 0 ? names[buildingId] : (allLabel ? allLabel : "Επιλέξτε πολυκατοικία…");
    if (ImGui::Button((cur + "  ▼").c_str(), ImVec2(width, 0))) { ps = PickerState{}; ImGui::OpenPopup("pickbld"); }
    bool picked = PickerPopup("pickbld", ps, "Αναζήτηση: διεύθυνση, περιοχή, Τ.Κ., ΑΦΜ…", [&](const std::string& q, int off, bool& done) {
        if (allLabel && off == 0 && ImGui::Selectable(allLabel, buildingId <= 0)) { buildingId = -1; done = true; }
        static Cached<std::pair<std::vector<Building>, int>> cache;
        const auto& res = cache.get(q + "#" + std::to_string(off), [&] {
            return std::make_pair(g_app.conn->pageBuildings(q, off, kPickPage), g_app.conn->countBuildings(q)); });
        if (ImGui::BeginTable("bld", 3, ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
            ImGui::TableSetupColumn("Διεύθυνση", ImGuiTableColumnFlags_WidthStretch, 2.0f);
            ImGui::TableSetupColumn("Περιοχή", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("Τ.Κ.", ImGuiTableColumnFlags_WidthFixed, 70);
            for (auto& b : res.first) {
                ImGui::PushID(b.id); ImGui::TableNextRow(); ImGui::TableNextColumn();
                if (ImGui::Selectable(b.address.c_str(), b.id == buildingId, ImGuiSelectableFlags_SpanAllColumns)) {
                    buildingId = b.id; names[b.id] = b.address; done = true; }
                ImGui::TableNextColumn(); ImGui::TextDisabled("%s", b.area.c_str());
                ImGui::TableNextColumn(); ImGui::TextDisabled("%s", b.postal_code.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (res.first.empty()) ImGui::TextDisabled("Καμία πολυκατοικία.");
        return res.second;
    });
    ImGui::PopID();
    return picked;
}
// A date-range filter: mode dropdown (free / all / this month / this week / this year) + free pickers.
// The mode is remembered per-`id`, so each screen keeps its own last choice.
bool DrawDateRange(const char* id, std::string& from, std::string& to, bool emptyMeansAll) {
    bool ch = false;
    ImGui::PushID(id);
    static std::map<std::string, int> modePerId;    // 0 free, 1 all, 2 this month, 3 this week, 4 this year
    const bool first = modePerId.find(id) == modePerId.end();
    int& mode = modePerId[id];
    auto apply = [&](int m) {
        int y = 0, mo = 0, d = 0; std::sscanf(CurrentDateString().c_str(), "%d-%d-%d", &y, &mo, &d);
        const long long t0 = DaysFromCivil(y, mo, d);
        if (m == 1) { from.clear(); to.clear(); }
        else if (m == 2) { char b[16]; std::snprintf(b, sizeof b, "%04d-%02d-01", y, mo); from = b; to = IsoFromDays(DaysFromCivil(mo == 12 ? y + 1 : y, mo == 12 ? 1 : mo + 1, 1) - 1); }
        else if (m == 3) { long long mon = t0 - (((t0 % 7) + 7 + 3) % 7); from = IsoFromDays(mon); to = IsoFromDays(mon + 6); }
        else if (m == 4) { from = std::to_string(y) + "-01-01"; to = std::to_string(y) + "-12-31"; }
    };
    if (first) { if (from.empty() && to.empty()) { if (emptyMeansAll) mode = 1; else { mode = 2; apply(2); ch = true; } } else mode = 0; }      // this month to start with (or all, where the screen starts with everything); dates given by the screen stay free
    if (mode < 0 || mode > 4) mode = 2;
    if (!first && mode >= 1) {          // the dates were set by the screen itself (e.g. a jump from the home page): the box says what they are
        const std::string f0 = from, t0 = to; apply(mode);
        if (from != f0 || to != t0) { from = f0; to = t0; mode = (from.empty() && to.empty()) ? 1 : 0; }
    }
    const char* modeLabels[] = { "Αυτή η εβδομάδα", "Αυτός ο μήνας", "Φέτος", "Όλες οι ημερομηνίες", "Ελεύθερη επιλογή" };      // shown in this order
    static const int kShownMode[5] = { 3, 2, 4, 1, 0 };
    int shown = 0; for (int i = 0; i < 5; i++) if (kShownMode[i] == mode) shown = i;
    ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Περίοδος:"); ImGui::SameLine();
    ImGui::SetNextItemWidth(190);
    { const ImVec2 cp = ImGui::GetCursorScreenPos(); UI_NOTE("##qmode", cp, ImVec2(cp.x + 190, cp.y + ImGui::GetFrameHeight())); }
    if (ImGui::Combo("##qmode", &shown, modeLabels, 5)) { mode = kShownMode[shown]; ch = true; apply(mode); }
    ImGui::SameLine();
    if (mode == 0) {      // the pickers only exist in free choice
        ImGui::AlignTextToFramePadding(); CellText("Από:"); ImGui::SameLine();
        if (DatePicker("from", from, ImVec2(0, 1))) ch = true;
        ImGui::SameLine(); CellText("Έως:"); ImGui::SameLine();
        if (DatePicker("to", to, ImVec2(0, 1))) ch = true;
    } else { ImGui::AlignTextToFramePadding(); if (from.empty()) ImGui::TextDisabled("όλες οι ημερομηνίες"); else ImGui::TextDisabled("%s – %s", DateGr(from).c_str(), DateGr(to).c_str()); }
    ImGui::PopID();
    return ch;
}

// --- Phone-book-style picker state ------------------------------------------
// Each picker owns its own search text, letter filter, sort direction, and page
// offset. Only one page of rows is fetched from the DB per frame while the
// popup is open (kXxxPickerPageSize), so the pickers stay cheap even when the
// users/services tables are huge -- the full tables are never loaded just to
// render the filter row.
static char g_userPickerSearch[128] = "";
// Multi-select letter filter: click a letter to add it to the active set,
// click it again to remove it. "Όλοι" clears the whole set (no letter filter).
// Empty set = no filtering. Non-empty set = names starting with ANY of them.
static std::set<std::string> g_userPickerLetters;
static bool g_userPickerReverse = false;    // false = Α→Ω, true = Ω→Α
static int g_userPickerOffset = 0;
static const int kUserPickerPageSize = 20;

static char g_servicePickerSearch[128] = "";
static int g_servicePickerOffset = 0;
static const int kServicePickerPageSize = 20;

// Phone-book user picker: label on left with colon, then a button showing the
// current selection, which opens a dictionary-style popup with a Greek-letter
// strip (jump to first letter), a name search, an A→Z / Z→A toggle, and paged
// rows. Selecting a row sets `selectedUserId` and closes the popup.
void DrawUserFilterPicker(const char* label, int& selectedUserId, float width) {
    CellText(label);
    ImGui::SameLine();

    std::string preview = (selectedUserId < 0) ? "Όλοι" : g_app.userName(selectedUserId);
    ImGui::PushID(label);
    ImGui::SetNextItemWidth(width);
    if (ImGui::Button((preview + " ▼").c_str(), ImVec2(width, 0))) {
        g_userPickerOffset = 0;
        ImGui::OpenPopup("##userpicker");
    }

    ImGui::SetNextWindowSize(ImVec2(420, 0), ImGuiCond_Appearing);
    if (ImGui::BeginPopup("##userpicker")) {
        ImGui::TextDisabled("Επιλογή ιδιοκτήτη");
        ImGui::Separator();

                // Greek-letter strip: Όλοι + Α..Ω, wraps every 13 buttons.
        // Letters are TOGGLES: click to activate (adds to the filter set),
        // click again to deactivate (removes it). Multiple letters can be
        // active at once -- names starting with ANY active letter match.
        // "Όλοι" is active (and clicking it) when the set is empty.
        static const char* kLetters[] = {
            "Α","Β","Γ","Δ","Ε","Ζ","Η","Θ","Ι","Κ","Λ","Μ",
            "Ν","Ξ","Ο","Π","Ρ","Σ","Τ","Υ","Φ","Χ","Ψ","Ω"
        };
        const int kTotal = 1 + IM_ARRAYSIZE(kLetters);
        const int kPerRow = 13;
        for (int i = 0; i < kTotal; i++) {
            if (i > 0 && (i % kPerRow) != 0) ImGui::SameLine();
            if (i == 0) {
                bool active = g_userPickerLetters.empty();
                if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f,0.55f,0.75f,1.0f));
                if (ImGui::SmallButton("Όλοι")) { g_userPickerLetters.clear(); g_userPickerOffset = 0; }
                if (active) ImGui::PopStyleColor();
            } else {
                const char* L = kLetters[i - 1];
                bool active = (g_userPickerLetters.count(L) > 0);
                if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f,0.55f,0.75f,1.0f));
                ImGui::PushID(i);
                if (ImGui::SmallButton(L)) {
                    // Toggle: if it's already active, remove it; otherwise add it.
                    if (active) g_userPickerLetters.erase(L);
                    else        g_userPickerLetters.insert(L);
                    g_userPickerOffset = 0;
                }
                ImGui::PopID();
                if (active) ImGui::PopStyleColor();
            }
        }

        ImGui::Separator();

        // Search + sort toggle
        ImGui::SetNextItemWidth(280);
        if (ImGui::InputTextWithHint("##userpickersearch", "Αναζήτηση ονόματος...",
                                     g_userPickerSearch, sizeof(g_userPickerSearch))) {
            g_userPickerOffset = 0;
        }
        ImGui::SameLine();
        if (ImGui::Button(g_userPickerReverse ? "Ω → Α" : "Α → Ω")) {
            g_userPickerReverse = !g_userPickerReverse;
            g_userPickerOffset = 0;
        }

        ImGui::Separator();

        // Fetch this page + count in one shot per frame while popup is open.
                // Fetch this page + count in one shot per frame while popup is open.
        // The letter set is copied into a vector just before the call (that's
        // what the SQL builder expects); empty vector = no letter filtering.
        std::vector<std::string> lettersVec(g_userPickerLetters.begin(),
                                            g_userPickerLetters.end());
        std::vector<User> rows = g_app.conn->pickerUsers(
            lettersVec, g_userPickerSearch,
            g_userPickerOffset, kUserPickerPageSize, g_userPickerReverse);
        int total = g_app.conn->pickerUsersCount(lettersVec, g_userPickerSearch);

        ImGui::BeginChild("##userpickerlist", ImVec2(400, 320), true);
        if (rows.empty()) {
            ImGui::TextDisabled("Καμία εγγραφή.");
        }
        std::string lastInitial;
        for (auto& u : rows) {
            // Section header whenever the first byte(s) of the name change.
            std::string initial;
            if (!u.full_name.empty()) {
                unsigned char c = (unsigned char)u.full_name[0];
                if (c < 0x80) initial = std::string(1, (char)c);
                else if ((c & 0xE0) == 0xC0 && u.full_name.size() >= 2) initial = u.full_name.substr(0, 2);
                else if ((c & 0xF0) == 0xE0 && u.full_name.size() >= 3) initial = u.full_name.substr(0, 3);
                else initial = std::string(1, (char)c);
            }
            if (initial != lastInitial) {
                ImGui::Spacing();
                ImGui::TextDisabled("— %s —", initial.c_str());
                lastInitial = initial;
            }
            ImGui::PushID(u.id);
            if (ImGui::Selectable(u.full_name.c_str(), u.id == selectedUserId)) {
                selectedUserId = u.id;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
        }
        ImGui::EndChild();

        ImGui::Separator();
        int showingEnd = std::min(g_userPickerOffset + (int)rows.size(), total);
        ImGui::TextDisabled("Εμφάνιση %d-%d από %d",
                            rows.empty() ? 0 : g_userPickerOffset + 1, showingEnd, total);
        ImGui::SameLine();
        if (g_userPickerOffset > 0) {
            if (ImGui::SmallButton("← Προηγ.")) g_userPickerOffset = std::max(0, g_userPickerOffset - kUserPickerPageSize);
        } else { ImGui::BeginDisabled(); ImGui::SmallButton("← Προηγ."); ImGui::EndDisabled(); }
        ImGui::SameLine();
        if (showingEnd < total) {
            if (ImGui::SmallButton("Επόμενα →")) g_userPickerOffset += kUserPickerPageSize;
        } else { ImGui::BeginDisabled(); ImGui::SmallButton("Επόμενα →"); ImGui::EndDisabled(); }
        ImGui::SameLine();
        if (ImGui::SmallButton("Καθαρισμός")) {
            selectedUserId = -1;
            g_userPickerSearch[0] = 0;
            g_userPickerLetters.clear();
            g_userPickerReverse = false;
            g_userPickerOffset = 0;
        }

        ImGui::EndPopup();
    }
    ImGui::PopID();
}

// Service picker: label on left, button showing current selection, popup with
// a name search and paged rows (no letter strip -- the user asked for a simple
// searchable dropdown here).
void DrawServiceFilterPicker(const char* label, int& selectedServiceId, float width) {
    CellText(label);
    ImGui::SameLine();

    std::string preview = (selectedServiceId < 0) ? "Όλες" : g_app.serviceLabel(selectedServiceId);
    ImGui::PushID(label);
    ImGui::SetNextItemWidth(width);
    if (ImGui::Button((preview + " ▼").c_str(), ImVec2(width, 0))) {
        g_servicePickerOffset = 0;
        ImGui::OpenPopup("##servicepicker");
    }

    ImGui::SetNextWindowSize(ImVec2(420, 0), ImGuiCond_Appearing);
    if (ImGui::BeginPopup("##servicepicker")) {
        ImGui::TextDisabled("Επιλογή υπηρεσίας");
        ImGui::Separator();

        ImGui::SetNextItemWidth(280);
        if (ImGui::InputTextWithHint("##servicepickersearch", "Αναζήτηση υπηρεσίας...",
                                     g_servicePickerSearch, sizeof(g_servicePickerSearch))) {
            g_servicePickerOffset = 0;
        }

        ImGui::Separator();

        std::vector<Service> rows = g_app.conn->pickerServices(
            g_servicePickerSearch, g_servicePickerOffset, kServicePickerPageSize);
        int total = g_app.conn->pickerServicesCount(g_servicePickerSearch);

        ImGui::BeginChild("##servicepickerlist", ImVec2(400, 320), true);
        if (rows.empty()) ImGui::TextDisabled("Καμία εγγραφή.");
        for (auto& s : rows) {
            ImGui::PushID(s.id);
            if (ImGui::Selectable(s.label.c_str(), s.id == selectedServiceId)) {
                selectedServiceId = s.id;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
        }
        ImGui::EndChild();

        ImGui::Separator();
        int showingEnd = std::min(g_servicePickerOffset + (int)rows.size(), total);
        ImGui::TextDisabled("Εμφάνιση %d-%d από %d",
                            rows.empty() ? 0 : g_servicePickerOffset + 1, showingEnd, total);
        ImGui::SameLine();
        if (g_servicePickerOffset > 0) {
            if (ImGui::SmallButton("← Προηγ.")) g_servicePickerOffset = std::max(0, g_servicePickerOffset - kServicePickerPageSize);
        } else { ImGui::BeginDisabled(); ImGui::SmallButton("← Προηγ."); ImGui::EndDisabled(); }
        ImGui::SameLine();
        if (showingEnd < total) {
            if (ImGui::SmallButton("Επόμενα →")) g_servicePickerOffset += kServicePickerPageSize;
        } else { ImGui::BeginDisabled(); ImGui::SmallButton("Επόμενα →"); ImGui::EndDisabled(); }
        ImGui::SameLine();
        if (ImGui::SmallButton("Καθαρισμός")) {
            selectedServiceId = -1;
            g_servicePickerSearch[0] = 0;
            g_servicePickerOffset = 0;
        }

        ImGui::EndPopup();
    }
    ImGui::PopID();
}