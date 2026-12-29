// Buildings and apartments: totals, apartment timelines, a building's details and charges.
#include "Validate.h"
#include "Ui.h"

// this file's own functions, used above where they are defined
static void AddMoney4(Money4& m, const Money4& t);
static void AddMoney4(Money4& m, const DataConn::MoneyTotals& t) {   // in cents: totals stay exact
    m.collected = FromCents(ToCents(m.collected) + ToCents(t.collected)); m.paidOut = FromCents(ToCents(m.paidOut) + ToCents(t.paidOut));
    m.owedIn = FromCents(ToCents(m.owedIn) + ToCents(t.owedIn));           m.owedOut = FromCents(ToCents(m.owedOut) + ToCents(t.owedOut));
}
static void AddMoney4(Money4& m, const Money4& t) {
    m.collected = FromCents(ToCents(m.collected) + ToCents(t.collected)); m.paidOut = FromCents(ToCents(m.paidOut) + ToCents(t.paidOut));
    m.owedIn = FromCents(ToCents(m.owedIn) + ToCents(t.owedIn));           m.owedOut = FromCents(ToCents(m.owedOut) + ToCents(t.owedOut));
}

static bool g_showVacantApts = true;    // every apartment, vacant ones say so

// Resolved money per (apartment, client) -- one GROUP BY, cached until the data changes. Key "apt|user".
static const std::unordered_map<std::string, DataConn::MoneyTotals>& TotalsByAptUser() {
    static Cached<std::unordered_map<std::string, DataConn::MoneyTotals>> cache;
    return cache.get("", [] {
        std::unordered_map<std::string, DataConn::MoneyTotals> m;
        DataConn::PaymentFilter f; f.status = 1; f.joint = 1;   // a building is about its joint charges only (κοινόχρηστα), never a client's own services
        for (auto& g : g_app.conn->paymentTotalsBy(DataConn::PayGroup::ApartmentUser, f)) m[g.key] = g.t;
        return m;
    });
}

static std::vector<BuildingAgg> ComputeBuildings();
// Recomputed only when the data or the vacant-apartments toggle changes (was: every frame, with a DB
// query per building and a scan of every client and every payment per apartment).
const std::vector<BuildingAgg>& BuildBuildings() {
    static Cached<std::vector<BuildingAgg>> cache;
    return cache.get(g_showVacantApts ? "v" : "", ComputeBuildings);
}

static std::vector<BuildingAgg> ComputeBuildings() {
    std::unordered_map<int, std::vector<int>> residentsOf;              // apartment -> indices into g_app.users
    for (size_t i = 0; i < g_app.users.size(); i++)
        if (g_app.users[i].apartment_id > 0) residentsOf[g_app.users[i].apartment_id].push_back((int)i);
    const auto& byAptUser = TotalsByAptUser();
    std::unordered_map<int, std::vector<std::pair<int, const DataConn::MoneyTotals*>>> byApt;   // apt -> (user, totals)
    for (auto& [k, v] : byAptUser) {
        size_t bar = k.find('|');
        byApt[std::atoi(k.c_str())].push_back({std::atoi(k.c_str() + bar + 1), &v});
    }
    std::vector<BuildingAgg> out;
    for (auto& b : g_app.conn->getBuildings()) {
        BuildingAgg agg;
        agg.b = b;
        agg.displayName = b.address.empty() ? "(χωρίς διεύθυνση)" : b.address;
        if (!b.area.empty())        agg.displayName += " · " + b.area;
        if (!b.postal_code.empty()) agg.displayName += " · Τ.Κ. " + b.postal_code;
        for (auto& a : g_app.conn->getApartmentsForBuilding(b.id)) {
            agg.totalApts++;   // count EVERY apartment -- vacant AND hidden ones too
            AptAgg aa; aa.apt = a;
            if (auto it = residentsOf.find(a.id); it != residentsOf.end()) aa.userIndices = it->second;
            aa.residentMoney.assign(aa.userIndices.size(), Money4{});
            Money4 whole;
            if (auto it = byApt.find(a.id); it != byApt.end()) {
                for (auto& [uid, tot] : it->second) {
                    AddMoney4(whole, *tot);
                    bool current = false;
                    for (size_t r = 0; r < aa.userIndices.size(); r++)
                        if (g_app.users[aa.userIndices[r]].id == uid) { AddMoney4(aa.residentMoney[r], *tot); current = true; }
                    if (!current) { AddMoney4(aa.former, *tot); if (uid > 0) aa.formerUserIds.push_back(uid); }
                }
            }
            aa.collected = whole.collected; aa.paidOut = whole.paidOut; aa.owedIn = whole.owedIn; aa.owedOut = whole.owedOut;
            bool hasMoney = !aa.formerUserIds.empty() || ToCents(whole.collected) || ToCents(whole.paidOut) || ToCents(whole.owedIn) || ToCents(whole.owedOut);
            // the building totals always include every apartment; the list hides empty vacant ones unless asked
            agg.collected = FromCents(ToCents(agg.collected) + ToCents(aa.collected)); agg.paidOut = FromCents(ToCents(agg.paidOut) + ToCents(aa.paidOut));
            agg.owedIn = FromCents(ToCents(agg.owedIn) + ToCents(aa.owedIn));          agg.owedOut = FromCents(ToCents(agg.owedOut) + ToCents(aa.owedOut));
            if (!aa.userIndices.empty()) agg.active++;
            agg.residents += (int)aa.userIndices.size();
            if (aa.userIndices.empty() && !g_showVacantApts && !hasMoney) continue;
            agg.apts.push_back(std::move(aa));
        }
        out.push_back(std::move(agg));
    }
    std::sort(out.begin(), out.end(), [](const BuildingAgg& a, const BuildingAgg& b) {
        return a.displayName < b.displayName;
    });
    return out;
}

// Building / apartment dialogs (drawn once per frame from DrawBuildingsScreen).
static bool g_showBldgDialog = false, g_bldgDialogWasOpen = false, g_bldgDialogIsEdit = false;
static int  g_bldgDialogId = -1;
static TextBuf bd_addr, bd_area, bd_postal, bd_afm;
static bool g_showAptDialog = false, g_aptDialogWasOpen = false, g_aptDialogIsEdit = false;
static int g_aptDialogId = -1, g_aptDialogBuilding = -1;
static TextBuf ad_label;
// a NEW apartment can take its residents in the same window (each saved as a stay from its «Από» date)
struct AptNewResident { TextBuf name, phone, email; std::string from; };
static std::vector<AptNewResident> ad_residents;
static std::string g_aptSaveErr;                 // a resident that could not be added (shown under the apartments)

// Jump to the Διαμερίσματα tab with a given apartment / building open (set from other tabs).
static int g_aptGotoId = -1;
static int g_aptGotoBuilding = -1;
// Διαχείριση opens on that apartment (search, links): it takes the request once
void GoToApartment(int aptId) { g_aptGotoId = aptId; GoToPage(PAGE_JOINT); }
bool TakeApartmentGoto(int& aptId, int& buildingId) { aptId = g_aptGotoId; buildingId = g_aptGotoBuilding; g_aptGotoId = g_aptGotoBuilding = -1; return aptId > 0 || buildingId > 0; }
const std::string& AptSaveError() { return g_aptSaveErr; }
void ClearAptSaveError() { g_aptSaveErr.clear(); }


// the building's details from its management page (address, area, ΤΚ, ΑΦΜ; never its type). The end of managing is in there.
void OpenBuildingEdit(int bid) {
    const Building b = g_app.conn->getBuildingById(bid); if (b.id <= 0) return;
    g_showBldgDialog = true; g_bldgDialogIsEdit = true; g_bldgDialogId = bid;
    bd_addr.set(b.address); bd_area.set(b.area); bd_postal.set(b.postal_code); bd_afm.set(b.afm);
}
void DrawBuildingDialogs() {
    if (g_showBldgDialog && !g_bldgDialogWasOpen) ImGui::OpenPopup("Στοιχεία Πολυκατοικίας");
    g_bldgDialogWasOpen = g_showBldgDialog;
    if (g_showBldgDialog) {
        ImGui::SetNextWindowSize(ImVec2(420, 0), ImGuiCond_Appearing);
        if (BeginGuardedModal("Στοιχεία Πολυκατοικίας", g_showBldgDialog, ImGuiWindowFlags_None, []() {
            std::vector<FieldDiff> d; if (!g_bldgDialogIsEdit) return d;
            Building o = g_app.conn->getBuildingById(g_bldgDialogId);
            DiffAdd(d, "Διεύθυνση", o.address, bd_addr.str()); DiffAdd(d, "Περιοχή", o.area, bd_area.str());
            DiffAdd(d, "Τ.Κ.", o.postal_code, bd_postal.str()); DiffAdd(d, "ΑΦΜ", o.afm, bd_afm.str());
            return d; })) {
            // what is wrong shows in red under the field, and Save waits until it is right
            const ImVec4 red(0.9f, 0.3f, 0.3f, 1); std::string formErr;
            auto err = [&](const std::string& e) { if (!e.empty()) { ImGui::TextColored(red, "%s", e.c_str()); if (formErr.empty()) formErr = e; } };
            UiInputText("Διεύθυνση", bd_addr.data, sizeof(bd_addr.data));
            err(VTrim(bd_addr.str()).empty() ? "Η διεύθυνση είναι υποχρεωτική." : "");
            UiInputText("Περιοχή", bd_area.data, sizeof(bd_area.data));
            UiInputNumber("Τ.Κ.", bd_postal.data, sizeof(bd_postal.data));
            err(CheckTk(bd_postal.str()));
            UiInputNumber("ΑΦΜ πολυκατοικίας", bd_afm.data, sizeof(bd_afm.data));
            err(CheckAfm(bd_afm.str()));
            ImGui::Spacing();
            ImGui::BeginDisabled(!formErr.empty());
            const bool save = FormButton("Αποθήκευση", ImVec2(150, 0));
            ImGui::EndDisabled();
            if (save) {
                Building nb; nb.address = bd_addr.str(); nb.area = bd_area.str();
                nb.postal_code = bd_postal.str(); nb.afm = bd_afm.str();
                if (g_bldgDialogIsEdit) {
                    Building old = g_app.conn->getBuildingById(g_bldgDialogId);
                    std::vector<FieldDiff> diffs = {
                        {"Διεύθυνση", old.address, nb.address}, {"Περιοχή", old.area, nb.area},
                        {"Τ.Κ.", old.postal_code, nb.postal_code}, {"ΑΦΜ", old.afm, nb.afm} };
                    int id = g_bldgDialogId;
                    RequestConfirm("Επεξεργασία πολυκατοικίας", diffs, [id, nb]() {
                        g_app.conn->editBuilding(id, nb); g_app.reloadUsers(); });
                } else {
                    RequestConfirm("Νέα πολυκατοικία", { {"Διεύθυνση", "-", nb.address} }, [nb]() {
                        g_app.conn->addBuilding(nb); g_app.reloadUsers(); });
                }
                g_showBldgDialog = false; ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_showBldgDialog = false; ImGui::CloseCurrentPopup(); }
            if (g_bldgDialogIsEdit && g_bldgDialogId > 0 && g_app.conn->isBuildingManaged(g_bldgDialogId)) {      // under management: its end is here
                ImGui::Spacing(); ImGui::Separator();
                const int id = g_bldgDialogId; const std::string name = bd_addr.str();
                if (ImGui::Button("Τέλος διαχείρισης", ImVec2(170, 0)))
                    RequestConfirm("Τέλος διαχείρισης πολυκατοικίας", { {"Πολυκατοικία", name, "εκτός διαχείρισης"} }, [id]() { g_app.conn->setBuildingManaged(id, false); });
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Βγαίνει από τη Διαχείριση. Το αποθεματικό και οι πληρωμές μένουν στα βιβλία.");
            }
            if (g_bldgDialogIsEdit && g_bldgDialogId > 0) {
                const int id = g_bldgDialogId;
                DeleteButtonBottomRight("Διαγραφή πολυκατοικίας", "Πολυκατοικία", bd_addr.str(), [id]() -> std::string {
                    if (g_app.conn->isBuildingManaged(id))
                        return "Η πολυκατοικία είναι υπό διαχείριση. Τερματίστε πρώτα τη διαχείριση (Διαχείριση → η πολυκατοικία → «Τέλος διαχείρισης») και μετά διαγράψτε.";
                    return ""; }, [id]() -> std::string {
                    if (!g_app.conn->removeBuilding(id)) return g_app.conn->takeLastError();
                    g_app.reloadUsers(); return ""; }, [] { g_showBldgDialog = false; });
            }
            ImGui::EndPopup();
        }
    }

    if (g_showAptDialog && !g_aptDialogWasOpen) ImGui::OpenPopup("Διαμέρισμα");
    g_aptDialogWasOpen = g_showAptDialog;
    if (g_showAptDialog) {
        ImGui::SetNextWindowSize(ImVec2(360, 0), ImGuiCond_Appearing);
        if (BeginGuardedModal("Διαμέρισμα", g_showAptDialog, ImGuiWindowFlags_None, []() {
            std::vector<FieldDiff> d; if (!g_aptDialogIsEdit) return d;
            std::string old;
            for (auto& b : g_app.conn->getBuildings())
                for (auto& a : g_app.conn->getApartmentsForBuilding(b.id)) if (a.id == g_aptDialogId) old = a.label;
            DiffAdd(d, "Ετικέτα", old, ad_label.str());
            return d; })) {
            if (ImGui::IsWindowAppearing()) { ad_residents.clear(); if (!g_aptDialogIsEdit) { ad_residents.emplace_back(); ad_residents.back().from = CurrentDateString(); } }
            const ImVec4 red(0.9f, 0.3f, 0.3f, 1); std::string formErr;
            UiInputText("Ετικέτα (π.χ. Α1, 2ος)", ad_label.data, sizeof(ad_label.data));
            if (VTrim(ad_label.str()).empty()) { formErr = "Η ετικέτα είναι υποχρεωτική."; ImGui::TextColored(red, "%s", formErr.c_str()); }
            if (!g_aptDialogIsEdit) {          // its residents right away (optional: an empty line is skipped)
                SectionTitle("Ένοικοι (προαιρετικά · μπαίνουν μαζί με το διαμέρισμα)");
                for (size_t i = 0; i < ad_residents.size(); ) {
                    auto& r = ad_residents[i];
                    ImGui::PushID((int)i);
                    ImGui::SetNextItemWidth(210); UiInputTextWithHint("##arname", "ονοματεπώνυμο", r.name.data, sizeof(r.name.data)); ImGui::SameLine();
                    ImGui::SetNextItemWidth(120); UiInputNumberWithHint("##arphone", "τηλέφωνο", r.phone.data, sizeof(r.phone.data)); ImGui::SameLine();
                    ImGui::SetNextItemWidth(190); UiInputTextWithHint("##aremail", "email", r.email.data, sizeof(r.email.data)); ImGui::SameLine();
                    ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("από"); ImGui::SameLine(); DatePicker("arfrom", r.from, ImVec2(0, 1)); ImGui::SameLine();
                    const bool gone = ImGui::SmallButton("x");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Αφαίρεση της γραμμής");
                    {   // the same rules as the residents' first row: a phone or email needs a name, and must look right
                        std::string e = CheckPhone(r.phone.str()); if (e.empty()) e = CheckEmail(r.email.str());
                        if (e.empty() && VTrim(r.name.str()).empty() && (!VTrim(r.phone.str()).empty() || !VTrim(r.email.str()).empty())) e = "Ο ένοικος θέλει ονοματεπώνυμο.";
                        if (!e.empty()) { ImGui::TextColored(red, "%s", e.c_str()); if (formErr.empty()) formErr = e; }
                    }
                    ImGui::PopID();
                    if (gone) ad_residents.erase(ad_residents.begin() + (long)i); else i++;
                }
                if (ImGui::SmallButton("+ Άλλος ένοικος")) { ad_residents.emplace_back(); ad_residents.back().from = CurrentDateString(); }
            }
            ImGui::Spacing();
            ImGui::BeginDisabled(!formErr.empty());
            const bool save = FormButton("Αποθήκευση", ImVec2(150, 0));
            ImGui::EndDisabled();
            if (save) {
                std::string label = ad_label.str();
                int id = g_aptDialogId, bid = g_aptDialogBuilding;
                if (g_aptDialogIsEdit)
                    RequestConfirm("Επεξεργασία διαμερίσματος", { {"Ετικέτα", "-", label} }, [id, label]() {
                        g_app.conn->editApartment(id, label); g_app.reloadUsers(); });
                else {
                    std::vector<DataConn::Resident> rs; std::vector<FieldDiff> diffs = { {"Ετικέτα", "-", label} };
                    for (auto& r : ad_residents) {
                        if (r.name.str().find_first_not_of(" 	") == std::string::npos) continue;
                        DataConn::Resident x; x.full_name = r.name.str(); x.phone = r.phone.str(); x.email = r.email.str(); x.start_date = r.from.empty() ? CurrentDateString() : r.from;
                        diffs.push_back({ "Ένοικος", "-", x.full_name + " · από " + ShowDate(x.start_date) }); rs.push_back(x);
                    }
                    RequestConfirm("Νέο διαμέρισμα", diffs, [bid, label, rs]() {
                        const int aptId = g_app.conn->addApartment(bid, label);
                        g_aptSaveErr.clear();
                        if (aptId > 0) for (auto x : rs) { x.apartment_id = aptId; if (g_app.conn->addResident(x) <= 0) g_aptSaveErr = x.full_name + ": " + g_app.conn->takeLastError(); }
                        g_app.reloadUsers(); });
                }
                g_showAptDialog = false; ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_showAptDialog = false; ImGui::CloseCurrentPopup(); }
            if (g_aptDialogIsEdit && g_aptDialogId > 0) {
                const int id = g_aptDialogId;
                DeleteButtonBottomRight("Διαγραφή διαμερίσματος", "Διαμέρισμα", ad_label.str(), nullptr, [id]() -> std::string {
                    if (!g_app.conn->removeApartment(id)) return g_app.conn->takeLastError();
                    g_app.reloadUsers(); return ""; }, [] { g_showAptDialog = false; });
            }
            ImGui::EndPopup();
        }
    }
}


static std::string AptDateLabel(const std::string& ymd);

// One apartment's residency timeline, oldest first: every stay plus the empty periods between them,
// ending with today (a current resident, or "κενό" since the last one left).
struct StaySeg { int user_id = -1; std::string from, to; bool current = false; };
static std::vector<StaySeg> AptTimeline(int aptId) {
    auto rs = g_app.conn->getResidencies(aptId);
    std::sort(rs.begin(), rs.end(), [](const Residency& x, const Residency& y) { return x.from_date < y.from_date; });
    std::vector<StaySeg> out; std::string reach;            // latest end reached so far ("~" = still open)
    for (auto& r : rs) {
        if (!reach.empty() && reach != "~" && r.from_date > reach) out.push_back({ -1, reach, r.from_date, false });
        out.push_back({ r.user_id, r.from_date, r.to_date, r.to_date.empty() });
        std::string end = r.to_date.empty() ? "~" : r.to_date;
        if (reach.empty() || end == "~" || (reach != "~" && end > reach)) reach = end;
    }
    if (!reach.empty() && reach != "~") out.push_back({ -1, reach, "", true });
    if (out.empty()) out.push_back({ -1, "", "", true });
    return out;
}

// how long a stay lasted (to today when it goes on)
static std::string StayLength(const StaySeg& s) {
    if (s.from.empty()) return "";
    auto days = [](const std::string& d) { int y = 0, m = 0, dd = 0; std::sscanf(d.c_str(), "%d-%d-%d", &y, &m, &dd); return y * 365 + m * 30 + dd; };
    std::string to = s.to;
    if (to.empty()) { std::time_t t = std::time(nullptr); char tb[16]; std::strftime(tb, sizeof(tb), "%Y-%m-%d", std::localtime(&t)); to = tb; }
    const int n = std::max(0, days(to) - days(s.from));
    char b[48];
    if (n >= 365) std::snprintf(b, sizeof b, "%d έτ. %d μήν.", n / 365, (n % 365) / 30);
    else if (n >= 30) std::snprintf(b, sizeof b, "%d μήνες", n / 30);
    else std::snprintf(b, sizeof b, "%d ημέρες", n);
    return b;
}
// who lived in an apartment and when (a list on the module: sort, filters, Excel); a name opens that resident's ledger
static void DrawAptTimeline(int aptId, const char* id, float maxH = 0.0f) {
    (void)maxH;
    struct TS { Cached<std::vector<StaySeg>> tl; ListView lv; int lastApt = -1; };
    static std::map<std::string, TS> st; TS& T = st[id];
    if (T.lastApt != aptId) { T.lastApt = aptId; T.lv.pager.Reset(); }
    const auto& segs = T.tl.get(std::to_string(aptId), [&] { return AptTimeline(aptId); });
    static const ListColDef cols[4] = { LC("Κάτοικος"), LC("Από"), LC("Έως"), LC("Διάρκεια") };
    auto text = [](const StaySeg& s, int c) -> std::string {
        switch (c) {
            case 0: return s.user_id > 0 ? g_app.userName(s.user_id) : std::string(s.current ? "Κανένας κάτοικος αυτή τη στιγμή" : "— κενό —");
            case 1: return s.from.empty() ? std::string() : AptDateLabel(s.from);
            case 2: return s.current ? std::string("σήμερα") : AptDateLabel(s.to);
            default: return StayLength(s);
        } };
    DrawMiniList((std::string(id) + "_t").c_str(), T.lv, cols, 4, segs, text,
        [&](const StaySeg& s, int c) {
            if (c == 0) {
                if (s.user_id > 0) { ImGui::PushStyleColor(ImGuiCol_Text, kColLink); CellText(g_app.userName(s.user_id).c_str()); ImGui::PopStyleColor(); }
                else ImGui::TextDisabled("%s", text(s, 0).c_str());
            } else if (c == 1) CellText(s.from.empty() ? "—" : text(s, 1).c_str());
            else if (c == 2) { if (s.current) ImGui::TextColored(kColIn, "σήμερα"); else CellText(text(s, 2).c_str()); }
            else ImGui::TextDisabled("%s", text(s, 3).c_str()); },
        [](const StaySeg& s) { if (s.user_id > 0) OpenResidentLedger(s.user_id); });
}

static int g_bldSelApt = -1;
void SelectBuildingApartment(int aptId) { g_bldSelApt = aptId; }

// What is still owed in a building: its joint charges that are not fully paid (the history is on the Κοινόχρηστα page).
static const std::vector<JointOp>& BuildingOpenJoints(int buildingId) {
    static std::map<int, Cached<std::vector<JointOp>>> caches;
    return caches[buildingId].get("", [&] { return g_app.conn->pageJointOps(buildingId, "", {{0, false}}, 0, 500, /*onlyOpen=*/true); });
}
static void DrawBuildingOpenJoints(int buildingId) {
    std::vector<JointOp> ops = BuildingOpenJoints(buildingId);
    if (ops.empty()) { ImGui::TextColored(kColIn, "Δεν εκκρεμεί κανένα κοινόχρηστο σε αυτή την πολυκατοικία."); return; }
    double owed = 0; for (auto& o : ops) owed = FromCents(ToCents(owed) + ToCents(o.total) - ToCents(std::min(o.paid, o.total)));
    ImGui::TextColored(kColOwed, "Εκκρεμούν %s σε %d κοινόχρηστα", Eur(owed).c_str(), (int)ops.size());
    ImGui::SameLine(); ImGui::TextDisabled("· το ιστορικό όλων των χρεώσεων είναι στη σελίδα «Κοινόχρηστα»");
    {
        static const ListColDef cols[7] = { LC("Ημ/νία"), LC("Κοινόχρηστο"), LC("Σύνολο"), LC("Εισπράξεις"), LC("Οφειλές"), LC("Συμπληρώθηκε"), LCA };
        static std::map<int, ListView> gs; ListView& g = gs[buildingId];
        auto paidOf = [](const JointOp& o) { return std::min(o.paid, o.total); };
        auto text = [&](const JointOp& o, int c) -> std::string {
            switch (c) { case 0: return ShowDate(o.op_date); case 1: return o.label; case 2: return Eur(o.total); case 3: return Eur(paidOf(o)); case 4: return Eur(MoneySub(o.total, paidOf(o)));
                         case 5: { char b[24]; std::snprintf(b, sizeof(b), "%.0f%%", o.total > 0.005 ? paidOf(o) / o.total * 100.0 : 100.0); return b; } default: return ""; } };
        auto cell = [&](const JointOp& o, int c) {
            const double paid = paidOf(o), pct = o.total > 0.005 ? paid / o.total * 100.0 : 100.0;
            switch (c) {
                case 0: CellText(DateGr(o.op_date).c_str()); break;
                case 1: CellText(o.label.c_str()); break;
                case 2: CellText(Eur(o.total).c_str()); break;
                case 3: ImGui::TextColored(kColIn, "%s", Eur(paid).c_str()); break;
                case 4: ImGui::TextColored(kColOwed, "%s", Eur(MoneySub(o.total, paid)).c_str()); break;
                case 5: { char bf[24]; std::snprintf(bf, sizeof(bf), "%.0f%%", pct);
                          ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.85f, 0.60f, 0.25f, 1)); ImGui::ProgressBar((float)(pct / 100.0), ImVec2(-1, 0), bf); ImGui::PopStyleColor(); break; }
                default: ImGui::TextDisabled("Άνοιγμα ►"); break;
            } };
        auto text_num_bldopenjoint = [&](const JointOp& o, int c) -> double {
            switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return (double)(o.total); case 3: return (double)(paidOf(o)); case 4: return (double)(MoneySub(o.total, paidOf(o)));
                         case 5: { char b[24]; std::snprintf(b, sizeof(b), "%.0f%%", o.total > 0.005 ? paidOf(o) / o.total * 100.0 : 100.0); return std::nan(""); } default: return std::nan(""); }  return std::nan(""); };
        g.Numbers({ {2, LN_MONEY, true}, {3, LN_MONEY, false}, {4, LN_MONEY, false} });
        DrawMiniListN("bldopenjoint", g, cols, 7, ops, text, cell, [](const JointOp& o) { OpenJointView(o.id); }, text_num_bldopenjoint);
    }
}

static void DrawBuildingApartments(const BuildingAgg& b) {
    static bool history = false; static char q[96] = ""; static Pager pager; static int lastB = -1;
    if (lastB != b.b.id) { lastB = b.b.id; pager.Reset(); g_bldSelApt = -1; }
    if (ImGui::Checkbox("Εμφάνιση προηγούμενων ενοίκων", &history)) pager.Reset();
    ImGui::SameLine(); ImGui::SetNextItemWidth(260);
    if (UiInputTextWithHint("##bapq", "Αναζήτηση διαμερίσματος ή ενοίκου...", q, sizeof(q))) pager.Reset();

    struct Row { const AptAgg* a; StaySeg s; bool first; };
    static Cached<std::vector<Row>> cache;
    const std::vector<Row>& rows = cache.get(std::to_string(b.b.id) + (history ? "h" : "") + "|" + q, [&] {
        std::vector<Row> out;
        for (auto& a : b.apts) {
            std::vector<StaySeg> segs;
            if (history) segs = AptTimeline(a.apt.id);
            else {
                for (int ui : a.userIndices) segs.push_back({ g_app.users[ui].id, "", "", true });
                if (segs.empty()) segs.push_back({ -1, "", "", true });
            }
            if (q[0]) {
                bool hit = SubstrCI(a.apt.label, q);
                for (auto& sg : segs) if (sg.user_id > 0 && SubstrCI(g_app.userName(sg.user_id), q)) hit = true;
                if (!hit) continue;
            }
            for (size_t i = 0; i < segs.size(); i++) out.push_back({ &a, segs[i], i == 0 });
        }
        return out;
    });
    pager.total = (int)rows.size();
    if (pager.offset >= pager.total) pager.Reset();

    const float avail = ImGui::GetContentRegionAvail().y;
    const bool showDetail = g_bldSelApt > 0;
    float tableH = (showDetail ? avail * 0.50f : avail) - ImGui::GetFrameHeightWithSpacing() * 1.6f;
    int ncol = history ? 5 : 3;
    {   static ListView ag; static int agB = -1; if (agB != b.b.id) { agB = b.b.id; ag = ListView{}; }
        static const ListColDef cols[] = { LC("Διαμέρισμα"), LC("Κάτοικος"), LC("Από"), LC("Έως"), LCA };
        auto text = [&](const Row& r, int c) -> std::string { switch (c) {
            case 0: return r.a->apt.label;
            case 1: return r.s.user_id > 0 ? g_app.userName(r.s.user_id) : std::string(r.s.current ? "Κανένας κάτοικος αυτή τη στιγμή" : "— κενό —");
            case 2: return history ? (r.s.from.empty() ? std::string("—") : AptDateLabel(r.s.from)) : std::string();
            case 3: return history ? (r.s.current ? std::string("σήμερα") : AptDateLabel(r.s.to)) : std::string();
            default: return ""; } };
        ImGui::BeginChild("##bldaptsc", ImVec2(0, std::max(140.0f, tableH) + ImGui::GetFrameHeightWithSpacing() * 1.4f));
        DrawMiniList("building_apartments", ag, cols, 5, rows, text,
            [&](const Row& r, int c) {
                if (c == 0) { if (g_bldSelApt == r.a->apt.id) ImGui::TextColored(kColIn, "%s", ShowDate(r.a->apt.label).c_str()); else ImGui::TextColored(kColLink, "%s", ShowDate(r.a->apt.label).c_str()); }
                else if (c == 1) {
                    if (r.s.user_id > 0) { ImGui::PushStyleColor(ImGuiCol_Text, r.s.current ? kColLink : kColMuted);
                        if (ImGui::Selectable(g_app.userName(r.s.user_id).c_str())) OpenResidentLedger(r.s.user_id); ImGui::PopStyleColor(); }
                    else ImGui::TextDisabled("%s", text(r, 1).c_str()); }
                else if (c == 3 && r.s.current) ImGui::TextColored(kColIn, "σήμερα");
                else if (c == 4) {
            if (r.first) {
                if (ImGui::SmallButton("Μετονομασία")) {
                    g_showAptDialog = true; g_aptDialogIsEdit = true; g_aptDialogId = r.a->apt.id;
                    g_aptDialogBuilding = b.b.id; ad_label.set(r.a->apt.label);
                }
            }
                }
                else CellText(text(r, c).c_str()); },
            [](const Row& r) { g_bldSelApt = g_bldSelApt == r.a->apt.id ? -1 : r.a->apt.id; });
        ImGui::EndChild();
    }

    // ---- residency history of the clicked apartment ----
    if (!showDetail) return;
    const AptAgg* sel = nullptr;
    for (auto& a : b.apts) if (a.apt.id == g_bldSelApt) sel = &a;
    if (!sel) { g_bldSelApt = -1; return; }
    SectionTitle(("Ιστορικό διαμονής — " + sel->apt.label).c_str());
    ImGui::TextDisabled("Εισπράχθηκαν %s  ·  Οφείλονται %s", Eur(sel->collected).c_str(), Eur(sel->owedIn).c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("Κλείσιμο")) { g_bldSelApt = -1; return; }
    DrawAptTimeline(sel->apt.id, "bldtl");
}

// The selected building: its money, its apartments (with current residents) and its joint charges.
// The client row of a building (every building has one), -1 if missing.
int BuildingClientId(int buildingId) {
    for (auto& u : g_app.users) if (u.kind == "building" && u.client_building_id == buildingId) return u.id;
    return -1;
}

// The building as a client: its own bills (services and packages charged to the building), paged and sortable from
// the database, with what was paid and what is still owed. Its phone/email are the διαχειριστής's.
static void DrawBuildingClientCharges(int buildingId) {
    int uid = BuildingClientId(buildingId);
    if (uid <= 0) { ImGui::TextDisabled("Η πολυκατοικία δεν έχει καρτέλα πελάτη."); return; }
    User u = g_app.conn->getUserById(uid);
    ImGui::TextDisabled("Διαχειριστής:"); ImGui::SameLine();
    CellText((u.phone.empty() ? std::string("χωρίς τηλέφωνο") : u.phone).c_str()); ImGui::SameLine();
    ImGui::TextDisabled("·"); ImGui::SameLine(); CellText((u.email.empty() ? std::string("χωρίς email") : u.email).c_str());
    ImGui::SameLine(); if (ImGui::SmallButton("Στοιχεία πελάτη…")) OpenEditUser(u);
    if (ImGui::Button("+ Χρέωση")) OpenQuickCharge(uid, -1, -1);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Υπηρεσία ή πακέτο στην πολυκατοικία, όπως σε κάθε πελάτη");
    ImGui::SameLine(); if (ImGui::Button("Είσπραξη")) OpenRecordPayment(uid);
    DataConn::PaymentFilter f; f.userId = uid; f.direction = "in";
    static Cached<DataConn::MoneyTotals> tc;
    const DataConn::MoneyTotals& t = tc.get(std::to_string(uid), [&] { return g_app.conn->paymentTotals(f); });
    if (ImGui::BeginTable("bldcl", 3, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        double owes = MoneySub(t.dueAll, t.paidAll);
        ImGui::TableNextColumn(); StatTile("Χρεώθηκε", Eur(t.dueAll), ImVec4(0.95f, 0.75f, 0.45f, 1), (std::to_string(t.count) + " χρεώσεις").c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 80));
        ImGui::TableNextColumn(); StatTile("Πλήρωσε", Eur(t.paidAll), kColIn, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 80));
        ImGui::TableNextColumn(); StatTile("Οφείλει", Eur(owes), owes > 0.005 ? kColOwed : kColMuted, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 80));
        ImGui::EndTable();
    }
    enum { BB_DATE, BB_WHAT, BB_DUE, BB_PAID, BB_LEFT, BB_STATE, BB_ACT, BB_COUNT };
    static const ListColDef cols[BB_COUNT] = {
        { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },      { "Τι χρεώθηκε", ImGuiTableColumnFlags_WidthFixed, 280.0f, true },
        { "Ποσό", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },         { "Πλήρωσε", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },
        { "Μένουν", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },       { "Κατάσταση", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },
        { "", ImGuiTableColumnFlags_WidthFixed, 150.0f, false } };
    static std::map<int, ListModel<Payment>> models;
    ListModel<Payment>& m = models[uid];
    m.Init(BB_COUNT, {{BB_DATE, false}}, 15);
    m.g.DrawClearFilters();
    const auto& pg = m.LoadT(std::to_string(uid),
        [&](const SortSpec& s, int off, int lim) {
            DataConn::PaymentFilter q = f;
            q.sort = MapSort(s, {{BB_DATE, 0}, {BB_WHAT, 2}, {BB_DUE, 3}, {BB_PAID, 4}, {BB_LEFT, 5}, {BB_STATE, 6}});
            return g_app.conn->findPayments(q, DataConn::PayOrder::DateDesc, off, lim); },
        [&] { return (int)t.count; },
        [](const Payment& p, int c) -> std::string { const double left = MoneySub(p.amount_due, p.amount_paid); switch (c) { case BB_DATE: return DateGr(p.year, p.month, p.day); case BB_WHAT: return ChargeLabel(p); case BB_DUE: return Eur(p.amount_due); case BB_PAID: return Eur(p.amount_paid); case BB_LEFT: return Eur(left); case BB_STATE: return p.status == "future" ? "Προγραμματισμένη" : left <= 0.005 ? "Εξοφλήθηκε" : p.amount_paid > 0.005 ? "Μερικώς" : "Απλήρωτη"; default: return ""; } }, BB_COUNT);
    if (pg.count == 0) { ImGui::TextDisabled("Καμία χρέωση στην πολυκατοικία ακόμα. «+ Χρέωση» για υπηρεσία ή πακέτο."); return; }
    float h = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    m.g.Numbers({ {BB_DUE, LN_MONEY, true}, {BB_PAID, LN_MONEY, false}, {BB_LEFT, LN_MONEY, false} });
    m.numOf = [](const Payment& p, int c) -> double { return c == BB_DUE ? p.amount_due : c == BB_PAID ? p.amount_paid : c == BB_LEFT ? p.amount_due - p.amount_paid : std::nan(""); };
    m.dbTotals = [=] { const auto t = g_app.conn->paymentTotals(f); return ListDbSums({ {BB_DUE, t.dueAll}, {BB_PAID, t.paidAll}, {BB_LEFT, t.dueAll - t.paidAll} }); };
    if (m.g.Begin("building_client_charges", "bldclbills", cols, BB_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
        auto P = [&](int c) { return m.g.Pos(c); };
        for (auto& p : pg.rows) {
            double left = MoneySub(p.amount_due, p.amount_paid);
            bool fut = p.status == "future";
            ImGui::PushID(p.id); m.g.Row();
            ImGui::TableSetColumnIndex(P(BB_DATE)); CellText(DateGr(p.year, p.month, p.day).c_str());
            ImGui::TableSetColumnIndex(P(BB_WHAT)); CellText(ChargeLabel(p).c_str());
            ImGui::TableSetColumnIndex(P(BB_DUE)); CellText(Eur(p.amount_due).c_str());
            ImGui::TableSetColumnIndex(P(BB_PAID)); if (p.amount_paid > 0.005) ImGui::TextColored(kColIn, "%s", Eur(p.amount_paid).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(BB_LEFT)); if (left > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(left).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(BB_STATE));
            if (fut) ImGui::TextColored(kColSched, "Προγραμματισμένη");
            else if (left <= 0.005) ImGui::TextColored(kColIn, "Εξοφλήθηκε"); else if (p.amount_paid > 0.005) ImGui::TextColored(kColOwed, "Μερικώς"); else ImGui::TextColored(kColOut, "Απλήρωτη");
            ImGui::TableSetColumnIndex(P(BB_ACT));
            if (left > 0.005) { if (ImGui::SmallButton("Είσπραξη")) OpenResolvePayment(p); ImGui::SameLine(); }
            if (ImGui::SmallButton("Προβολή")) OpenPaymentView(p.id);
            ImGui::PopID();
        }
        m.g.End();
    }
    DrawPager(m.g.pager, "bldclpg");
}

// Διαχείριση: every joint charge of the building (we act as its διαχειριστής), whole amounts, one page at a time.
static void DrawBuildingCharges(int buildingId) {
    static Pager pager; static int lastB = -1;
    if (lastB != buildingId) { lastB = buildingId; pager.Reset(); pager.pageSize = 15; }
    struct Tot { double charged = 0, collected = 0, cost = 0; int n = 0; };
    static Cached<Tot> tc;
    const Tot& t = tc.get(std::to_string(buildingId), [&] {
        Tot r;
        for (auto& o : g_app.conn->getJointOps(buildingId, 0, 1000000)) {
            r.n++; r.charged = FromCents(ToCents(r.charged) + ToCents(o.total));
            r.collected = FromCents(ToCents(r.collected) + ToCents(std::min(o.paid, o.total)));
            r.cost = FromCents(ToCents(r.cost) + ToCents(g_app.conn->getJointOpCost(o.id)));
        }
        return r; });
    pager.total = t.n;
    if (ImGui::BeginTable("bldsum", 4, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        double left = MoneySub(t.charged, t.collected), profit = MoneySub(t.charged, t.cost);
        ImGui::TableNextColumn(); StatTile("Χρεώθηκε η πολυκατοικία", Eur(t.charged), ImVec4(0.95f, 0.75f, 0.45f, 1), (std::to_string(t.n) + " χρεώσεις").c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 84));
        ImGui::TableNextColumn(); StatTile("Εισπράχθηκαν από ενοίκους", Eur(t.collected), kColIn, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 84));
        ImGui::TableNextColumn(); StatTile("Μένουν να εισπραχθούν", Eur(left), left > 0.005 ? kColOwed : kColMuted, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 84));
        ImGui::TableNextColumn(); StatTile("Κόστος μας · διαφορά", Eur(t.cost), kColOut, ("διαφορά " + Eur(profit)).c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 84));
        ImGui::EndTable();
    }
    if (t.n == 0) { ImGui::TextDisabled("Καμία χρέωση σε αυτή την πολυκατοικία ακόμα."); return; }
    struct Row { JointOp op; double cost = 0; };
    static std::map<int, Cached<std::vector<Row>>> pcs;
    const auto& rows = pcs[buildingId].get("", [&] {
        std::vector<Row> v;
        for (auto& o : g_app.conn->getJointOps(buildingId, 0, 1000000)) v.push_back({o, g_app.conn->getJointOpCost(o.id)});
        return v; });
    static const ListColDef cols[8] = { LC("Ημ/νία"), LC("Τι χρεώθηκε"), LC("Σύνολο"), LC("Εισπράξεις"), LC("Μένουν"), LC("Κόστος μας"), LC("Κατάσταση"), LCA };
    static std::map<int, ListView> gs; ListView& g = gs[buildingId];
    auto paidOf = [](const Row& r) { return std::min(r.op.paid, r.op.total); };
    auto statusOf = [&](const Row& r) -> int { return ToCents(paidOf(r)) >= ToCents(r.op.total) ? 0 : (paidOf(r) > 0.005 ? 1 : 2); };
    static const char* kSt[3] = { "Εξοφλήθηκε", "Μερικώς", "Απλήρωτο" };
    auto text = [&](const Row& r, int c) -> std::string {
        switch (c) { case 0: return ShowDate(r.op.op_date); case 1: return r.op.label; case 2: return Eur(r.op.total); case 3: return Eur(paidOf(r)); case 4: return Eur(MoneySub(r.op.total, paidOf(r)));
                     case 5: return Eur(r.cost); case 6: return kSt[statusOf(r)]; default: return ""; } };
    auto cell = [&](const Row& r, int c) {
        const double paid = paidOf(r), left = MoneySub(r.op.total, paid);
        switch (c) {
            case 0: CellText(DateGr(r.op.op_date).c_str()); break;
            case 1: CellText(r.op.label.c_str()); if (!r.op.note.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ShowDate(r.op.note).c_str()); break;
            case 2: CellText(Eur(r.op.total).c_str()); break;
            case 3: if (paid > 0.005) ImGui::TextColored(kColIn, "%s", Eur(paid).c_str()); else ImGui::TextDisabled("—"); break;
            case 4: if (left > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(left).c_str()); else ImGui::TextDisabled("—"); break;
            case 5: if (r.cost > 0.005) ImGui::TextColored(kColOut, "%s", Eur(r.cost).c_str()); else ImGui::TextDisabled("—"); break;
            case 6: { int s = statusOf(r); ImGui::TextColored(s == 0 ? kColIn : s == 1 ? kColOwed : kColOut, "%s", kSt[s]); break; }
            default: ImGui::TextDisabled("Άνοιγμα ►"); if (ImGui::IsItemHovered()) ImGui::SetTooltip("Τι χρεώθηκε κάθε διαμέρισμα και τι πλήρωσε"); } };
    auto text_num_bldcharges = [&](const Row& r, int c) -> double {
        switch (c) { case 0: return std::nan(""); case 1: return std::nan(""); case 2: return (double)(r.op.total); case 3: return (double)(paidOf(r)); case 4: return (double)(MoneySub(r.op.total, paidOf(r)));
                     case 5: return (double)(r.cost); case 6: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
    g.Numbers({ {2, LN_MONEY, true}, {3, LN_MONEY, false}, {4, LN_MONEY, false}, {5, LN_MONEY, false} });
    DrawMiniListN("bldcharges", g, cols, 8, rows, text, cell, [](const Row& r) { OpenJointView(r.op.id); }, text_num_bldcharges);
}

static void DrawBuildingDetail(const BuildingAgg& b) {

    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.92f,0.95f,1.0f,1.0f));
    ImGui::SetWindowFontScale(1.15f);
    CellText(b.displayName.c_str());
    ImGui::SetWindowFontScale(1.0f);
    ImGui::PopStyleColor();

    ImGui::TextDisabled("ΑΦΜ: %s  ·  %d ενεργά διαμερίσματα  ·  %d κάτοικοι",
                        b.b.afm.empty() ? "—" : b.b.afm.c_str(), b.active, b.residents);
    if (ImGui::Button("Επεξεργασία πολυκατοικίας")) {
        g_showBldgDialog = true; g_bldgDialogIsEdit = true; g_bldgDialogId = b.b.id;
        bd_addr.set(b.b.address); bd_area.set(b.b.area); bd_postal.set(b.b.postal_code); bd_afm.set(b.b.afm);
    }
    ImGui::SameLine();
    if (ImGui::Button("+ Διαμέρισμα")) {
        g_showAptDialog = true; g_aptDialogIsEdit = false; g_aptDialogId = -1;
        g_aptDialogBuilding = b.b.id; ad_label.set("");
    }
    ImGui::SameLine();
    if (ImGui::Button("Χρέωση κοινοχρήστου")) OpenJointCharge(b.b.id);
    ImGui::SameLine();
    if (ImGui::Button("Διαχείριση Κοινοχρήστων")) OpenGenericJointCharge(b.b.id);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Γενική χρέωση της πολυκατοικίας για ό,τι δεν είναι υπηρεσία");
    ImGui::Spacing();

    // ---- Logistics: 4 stat tiles (same visual language as profile/dashboard) ----
    char buf[64];
    std::string finHead = "Οικονομικά κοινοχρήστων  ·  οφείλονται " + Eur(b.owedIn) + "###bldgfin";
    if (ImGui::CollapsingHeader(finHead.c_str()) && ImGui::BeginTable("bldgstats", 4, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableNextRow();
        struct Tile { const char* label; double v; ImVec4 col; };
        Tile tiles[4] = {
            {"Εισπράχθηκαν", b.collected, kColIn},
            {"Πληρώθηκαν", b.paidOut, kColOut},
            {"Οφείλονται να εισπραχθούν", b.owedIn, kColOwed},
            {"Οφείλονται να πληρωθούν", b.owedOut, kColWeOwe} };
        for (int i = 0; i < 4; i++) {
            ImGui::TableNextColumn(); ImGui::PushID(i);
            float w = ImGui::GetContentRegionAvail().x;
            std::snprintf(buf, sizeof(buf), "%s", Eur(tiles[i].v).c_str());
            StatTile(tiles[i].label, buf, tiles[i].col, nullptr, ImVec2(w, 88));
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::Spacing();
    int nJoint = (int)BuildingOpenJoints(b.b.id).size();
    if (!ImGui::BeginTabBar("bldgtabs")) return;
    if (ImGui::BeginTabItem("Χρεώσεις (ως πελάτης)")) {
        DrawBuildingClientCharges(b.b.id);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Διαχείριση")) {
        ImGui::TextDisabled("Όταν είμαστε διαχειριστές της πολυκατοικίας: κοινόχρηστα μοιρασμένα στα διαμερίσματα, πληρωμές ενοίκων, έξοδα του κτιρίου.");
        DrawBuildingCharges(b.b.id);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Διαμερίσματα & Κάτοικοι")) {

        DrawBuildingApartments(b);
    ImGui::EndTabItem();
    }
    std::string jointTab = "Εκκρεμή κοινόχρηστα (" + std::to_string(nJoint) + ")###bldgjointtab";
    if (ImGui::BeginTabItem(jointTab.c_str())) {
        DrawBuildingOpenJoints(b.b.id);
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();

}


// ---------------------------------------------------------------------------
// APARTMENTS TAB ("Διαμερίσματα") -- the history of one apartment, whoever lived in it.
// The database keeps a residency history (who lived there, from/to) and every payment
// remembers the apartment it was made from (decided by the residency valid on the payment's
// date), so moving a client never re-attributes old money. Movements are summed per
// minute / day / week / month / year. Totals are always computed over EVERYTHING; only the
// long lists of rows are paged. Left: all buildings (with ΑΦΜ) that open into their apartments.
// ---------------------------------------------------------------------------
static int g_aptSelId = -1;
static int g_aptPeriod = 3;                 // 0 minute, 1 day, 2 week, 3 month, 4 year
static bool g_aptGroup = true;              // split the movements by the client who lived there
static TextBuf apt_search;
static std::set<int> g_aptOpenB;            // buildings expanded in the left list

static std::string AptDateLabel(const std::string& ymd) {            // 2026-03-07 -> 07.03.2026
    if (ymd.size() < 10) return ymd;
    return ymd.substr(8, 2) + "." + ymd.substr(5, 2) + "." + ymd.substr(0, 4);
}

static int g_aptSelBld = -1;      // a building (not an apartment) is selected: show the building's own detail

void DrawApartmentsScreen() {
    if (ImGui::Button("+ Νέα πολυκατοικία")) {
        g_showBldgDialog = true; g_bldgDialogIsEdit = false; g_bldgDialogId = -1;
        bd_addr.set(""); bd_area.set(""); bd_postal.set(""); bd_afm.set("");
    }
    ImGui::SameLine(); ImGui::TextDisabled("Άνοιγμα πολυκατοικίας: διαμερίσματα, τωρινοί κάτοικοι και κοινόχρηστα. Κλικ σε διαμέρισμα: το ιστορικό του.");
    DrawBuildingDialogs();
    // ---- jump requested from another tab (Πολυκατοικίες / Αναζήτηση) ----
    if (g_aptGotoId > 0) {
        g_aptSelId = g_aptGotoId; g_aptGotoId = -1; g_aptSelBld = -1;
        for (auto& b : g_app.conn->getBuildings())
            for (auto& a : g_app.conn->getApartmentsForBuilding(b.id)) if (a.id == g_aptSelId) g_aptOpenB.insert(b.id);
    }
    if (g_aptGotoBuilding > 0) { g_aptOpenB.insert(g_aptGotoBuilding); g_aptSelBld = g_aptGotoBuilding; g_aptSelId = -1; g_aptGotoBuilding = -1; }

    // ---- every apartment with what happened there (per-apartment totals from one GROUP BY; cached) ----
    struct AptEntry { Apartment a; std::string current; int moves = 0; double in = 0, out = 0; };
    struct BldEntry { Building b; std::vector<AptEntry> apts; int moves = 0; double total = 0; };
    static Cached<std::vector<BldEntry>> bldsCache;
    const std::vector<BldEntry>& blds = bldsCache.get("", [] {
        std::unordered_map<int, DataConn::MoneyTotals> byApt;
        DataConn::PaymentFilter f; f.status = 1;
        for (auto& g : g_app.conn->paymentTotalsBy(DataConn::PayGroup::Apartment, f)) byApt[std::atoi(g.key.c_str())] = g.t;
        std::unordered_map<int, std::string> currentOf;
        for (auto& u : g_app.users) if (u.apartment_id > 0) currentOf[u.apartment_id] += (currentOf[u.apartment_id].empty() ? "" : ", ") + u.full_name;
        std::vector<BldEntry> out;
        for (auto& b : g_app.conn->getBuildings()) {
            BldEntry be; be.b = b;
            for (auto& a : g_app.conn->getApartmentsForBuilding(b.id)) {
                AptEntry e; e.a = a;
                if (auto c = currentOf.find(a.id); c != currentOf.end()) e.current = c->second;
                if (auto t = byApt.find(a.id); t != byApt.end()) { e.moves = (int)t->second.count; e.in = t->second.collected; e.out = t->second.paidOut; }
                be.moves += e.moves; be.total += e.in + e.out;
                be.apts.push_back(std::move(e));
            }
            out.push_back(std::move(be));
        }
        std::sort(out.begin(), out.end(), [](const BldEntry& x, const BldEntry& y) { return x.b.address < y.b.address; });
        return out;
    });
    bool selOk = false; int allApts = 0;
    for (auto& b : blds) for (auto& a : b.apts) { allApts++; if (a.a.id == g_aptSelId) selOk = true; }
    if (!selOk && g_aptSelBld <= 0) { g_aptSelId = -1; for (auto& b : blds) if (!b.apts.empty() && g_aptSelId < 0) { g_aptSelId = b.apts[0].a.id; g_aptOpenB.insert(b.b.id); } }
    if (blds.empty()) { ImGui::TextDisabled("Δεν υπάρχουν διαμερίσματα — προσθέστε πολυκατοικίες και διαμερίσματα από την καρτέλα «Πολυκατοικίες»."); return; }

    float totalW = ImGui::GetContentRegionAvail().x;
    float leftW = std::max(320.0f, totalW * 0.30f);

    // ================================================================ LEFT: buildings -> apartments
    ImGui::BeginChild("aptlist", ImVec2(leftW, -1), true);
    ImGui::SetNextItemWidth(-1);
    UiInputTextWithHint("##aptsearch", "Αναζήτηση: διεύθυνση, περιοχή, Τ.Κ., ΑΦΜ, διαμέρισμα ή κάτοικος...", apt_search.data, sizeof(apt_search.data));
    const std::string q = apt_search.str();
    ImGui::TextDisabled("%d πολυκατοικίες · %d διαμερίσματα (και τα κενά)", (int)blds.size(), allApts);
    ImGui::Separator();
    int shownB = 0;
    for (auto& be : blds) {
        const Building& b = be.b;
        const bool bMatch = SubstrCI(b.address + " " + b.area + " " + b.postal_code + " " + b.afm, q);
        std::vector<const AptEntry*> aptShow;
        for (auto& e : be.apts) {
            std::string hay = e.a.label + " " + e.current;
            for (auto& r : g_app.conn->getResidencies(e.a.id)) hay += " " + g_app.userName(r.user_id);
            if (q.empty() || bMatch || SubstrCI(hay, q)) aptShow.push_back(&e);
        }
        if (!q.empty() && !bMatch && aptShow.empty()) continue;
        shownB++;
        const bool open = !q.empty() ? true : g_aptOpenB.count(b.id) > 0;
        ImGui::PushID(b.id);
        char head[480];
        std::snprintf(head, sizeof(head), "%s\n%s · Τ.Κ. %s · ΑΦΜ %s\n%d διαμερίσματα",
                      b.address.c_str(), b.area.c_str(), b.postal_code.c_str(), b.afm.empty() ? "—" : b.afm.c_str(), (int)be.apts.size());
        // the arrow opens / closes the apartments; the building itself opens its summary on the right
        if (ImGui::Button(open ? "▼" : "►", ImVec2(28, 58))) { if (g_aptOpenB.count(b.id)) g_aptOpenB.erase(b.id); else g_aptOpenB.insert(b.id); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(open ? "Κλείσιμο διαμερισμάτων" : "Άνοιγμα διαμερισμάτων");
        ImGui::SameLine(0, 4);
        bool selB = g_aptSelBld == b.id && g_aptSelId <= 0;
        ImGui::PushStyleColor(ImGuiCol_Header, selB ? ImVec4(0.22f, 0.36f, 0.52f, 0.95f) : ImVec4(0.16f, 0.24f, 0.33f, 0.80f));
        if (ImGui::Selectable(head, true, 0, ImVec2(0, 58))) { g_aptSelBld = b.id; g_aptSelId = -1; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Σύνοψη πολυκατοικίας: οι χρεώσεις της σαν πελάτης");
        ImGui::PopStyleColor();
        if (open) {
            ImGui::Indent(14.0f);
            for (auto* e : aptShow) {
                ImGui::PushID(e->a.id);
                char line[360];
                std::snprintf(line, sizeof(line), "%s\n   %s", e->a.label.c_str(),
                              e->current.empty() ? "κανένας κάτοικος αυτή τη στιγμή" : e->current.c_str());
                if (ImGui::Selectable(line, e->a.id == g_aptSelId, 0, ImVec2(0, 42))) { g_aptSelId = e->a.id; g_aptSelBld = -1; }
                ImGui::PopID();
            }
            ImGui::Unindent(14.0f);
        }
        ImGui::PopID();
        ImGui::Spacing();
    }
    if (shownB == 0) ImGui::TextDisabled("Κανένα αποτέλεσμα.");
    ImGui::EndChild();
    ImGui::SameLine();

    // ================================================================ RIGHT: history of the selected apartment
    const AptEntry* sel = nullptr; const Building* selB = nullptr;
    for (auto& b : blds) for (auto& a : b.apts) if (a.a.id == g_aptSelId) { sel = &a; selB = &b.b; }
    ImGui::BeginChild("aptdetail", ImVec2(0, -1), false);
    if (sel && selB) {
        ImGui::SetWindowFontScale(1.2f);
        ImGui::TextColored(ImVec4(0.92f, 0.95f, 1.0f, 1.0f), "%s — διαμέρισμα %s", selB->address.c_str(), ShowDate(sel->a.label).c_str());
        ImGui::SetWindowFontScale(1.0f);
        ImGui::TextDisabled("%s · Τ.Κ. %s · ΑΦΜ %s", selB->area.c_str(), selB->postal_code.c_str(), selB->afm.empty() ? "—" : selB->afm.c_str());
        ImGui::Spacing();

        // 1. who lives here now
        SectionTitle("Ποιος μένει εδώ");
        {
            bool any = false;
            for (auto& r : g_app.conn->getResidencies(sel->a.id)) if (r.to_date.empty()) {
                any = true; ImGui::PushID(r.user_id);
                ImGui::PushStyleColor(ImGuiCol_Text, kColLink);
                if (ImGui::Selectable(g_app.userName(r.user_id).c_str(), false, 0, ImVec2(ImGui::CalcTextSize(g_app.userName(r.user_id).c_str()).x, 0)))
                    OpenUserProfile(r.user_id);
                ImGui::PopStyleColor();
                ImGui::SameLine(); ImGui::TextDisabled("από %s", AptDateLabel(r.from_date).c_str());
                ImGui::PopID();
            }
            if (!any) {
                ImGui::TextDisabled("Κανένας κάτοικος αυτή τη στιγμή - το διαμέρισμα είναι κενό.");
                static Cached<int> openN;
                int n = openN.get(std::to_string(sel->a.id), [&] { return g_app.conn->countShares(-1, sel->a.id, "", "", true); });
                if (n > 0) ImGui::TextColored(kColOwed, "Οι %d εκκρεμότητες παρακάτω είναι πρώην ενοίκων (χρεώθηκαν όσο έμεναν εδώ) και τις οφείλουν εκείνοι.", n);
            }
        }
        // 2. everyone who lived here, with the empty periods (the only collapsible part)
        if (ImGui::CollapsingHeader("Ιστορικό κατοίκων")) DrawAptTimeline(sel->a.id, "apttl", 300.0f);
        ImGui::Spacing();

        // 3. the apartment's joint charges: its share of each, paid or not (only this apartment, nothing else of the client)
        {
            static std::map<int, ListModel<JointShare>> openM, histM;
            const std::string sa = std::to_string(sel->a.id);
            SectionTitle("Τρέχοντα κοινόχρηστα (εκκρεμή από τον ένοικο ή από εμάς)");
            DrawSharesTable(("aptopen" + sa).c_str(), openM[sel->a.id], -1, sel->a.id, "", "", true, 190.0f);
            SectionTitle("Ιστορικό κοινοχρήστων του διαμερίσματος");
            DrawSharesTable(("apthist" + sa).c_str(), histM[sel->a.id], -1, sel->a.id, "", "", false, 290.0f);
        }
    } else if (g_aptSelBld > 0) {
        bool found = false;
        for (auto& x : BuildBuildings()) if (x.b.id == g_aptSelBld) { DrawBuildingDetail(x); found = true; }
        if (!found) g_aptSelBld = -1;
    }
    ImGui::EndChild();
}
// the apartment form: a new one in a building (aptId -1) or renaming one
void OpenAptDialog(int buildingId, int aptId, const std::string& label) {
    g_showAptDialog = true; g_aptDialogIsEdit = aptId > 0; g_aptDialogId = aptId; g_aptDialogBuilding = buildingId; ad_label.set(label);
}
// ui_prefs.ini
int AptPeriodPref() { return g_aptPeriod; }
bool AptGroupPref() { return g_aptGroup; }
void SetAptPrefs(int period, bool group) { g_aptPeriod = period; g_aptGroup = group; }
