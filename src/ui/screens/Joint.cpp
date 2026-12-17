// Κοινόχρηστα: joint services, charging a building, a joint charge's window and lists.
#include "Ui.h"
// ---- catalog dialog (new / edit joint service) ----
static bool g_showJointSvc = false, g_jointSvcWasOpen = false;
static int g_jointSvcId = -1;                 // -1 = new
static TextBuf js_label, js_notes;
static bool js_active = true;

static void OpenJointServiceDialog(const JointService* j) {
    g_showJointSvc = true;
    g_jointSvcId = j ? j->id : -1;
    js_label.set(j ? j->service.label : ""); js_notes.set(j ? j->service.extra_notes : "");
    js_active = j ? j->active : true;
}

static void DrawJointServiceDialog() {
    const char* title = "Κοινόχρηστη υπηρεσία###jointsvc";
    if (g_showJointSvc && !g_jointSvcWasOpen) ImGui::OpenPopup(title);
    g_jointSvcWasOpen = g_showJointSvc;
    if (!g_showJointSvc) return;
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal(title, g_showJointSvc, ImGuiWindowFlags_None)) {
        UiInputText("Όνομα", js_label.data, sizeof(js_label.data));
        UiInputTextMultiline("Σημειώσεις", js_notes.data, sizeof(js_notes.data), ImVec2(0, 50));
        ImGui::PushTextWrapPos(480); ImGui::TextDisabled("Μια συντόμευση για κάτι που χρεώνετε συχνά στις πολυκατοικίες. Τα ποσά και τα μερίδια τα ορίζετε κάθε φορά που χρεώνετε."); ImGui::PopTextWrapPos();
        ImGui::Spacing();
        ImGui::BeginDisabled(js_label.str().empty());
        if (FormButton("Αποθήκευση", ImVec2(150, 0))) {
            Service s; s.label = js_label.str(); s.extra_notes = js_notes.str();
            std::string kind = "equal";
            int id = g_jointSvcId; bool active = true;   // joint services stay in the catalog for good
            RequestConfirm(id < 0 ? "Νέα κοινόχρηστη υπηρεσία" : "Αλλαγή κοινόχρηστης υπηρεσίας",
                           { {"Όνομα", "-", s.label} }, [id, s, kind, active]() {
                if (id < 0) g_app.conn->addJointService(s, kind);
                else g_app.conn->editJointService(id, s, kind, active);
                g_app.reloadServices(); g_app.reloadGen++;
            });
            g_showJointSvc = false; ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_showJointSvc = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

// ---- charge dialog ----
struct JointChargeState {
    bool show = false, wasOpen = false;
    int sourceType = 0;                       // 0 joint service, 1 package, 2 service
    int sourceId = -1;
    int buildingId = -1;
    int kind = 0;
    std::string date;
    TextBuf label, note, svcFilter;
    JointDraft d;
    bool manual = false;                      // the person typed a share: stop re-proposing
    long long proposedFor = -1;               // hash of the inputs the current proposal was made for
    int loadedBuilding = -1;
    bool confirming = false;                  // second step: summary + final button
    double cost = 0.0;                        // what it costs us
    double costPaid = 0.0; bool costPaidManual = false;   // how much of it we already paid (the rest we owe)
    int partner = -1;                         // the business partner the cost was paid to
    long long costFor = -1;                   // the source the cost was last defaulted for
    std::vector<Service> comps; std::vector<double> compCost, compPaid; std::vector<int> compPartner; std::vector<char> compPaidManual;    // a package: what each of its services costs us (the sum is the cost)
    ReceiptForm rec;                          // the receipt(s) for what the residents pay now: one per paying resident
    bool sourceFixed = false;                 // opened from a service / package / joint shortcut: what is charged is already known
};
static JointChargeState g_jc;
void OpenJointCharge(int buildingId, int sourceType, int sourceId) {
    g_jc = JointChargeState{};
    g_jc.show = true; g_jc.buildingId = buildingId; g_jc.sourceType = sourceType; g_jc.sourceId = sourceId;
    g_jc.date = CurrentDateString();
}

void OpenJointChargeFor(int sourceType, int sourceId, const std::string& label) {
    OpenJointCharge(-1, sourceType, sourceId); g_jc.label.set(label); g_jc.sourceFixed = sourceId > 0;
}

// «Διαχείριση Κοινοχρήστων»: one generic entry for any building need we have no service for. It lives in the joint
// catalog, so it never shows among the services; the charge gets its own description, total, cost and shares.
static const char* kGenericJointLabel = "Εξωτερική εργασία / έξοδο";
int GenericJointServiceId() {
    static int sid = -1;
    if (sid > 0) return sid;
    for (auto& j : g_app.conn->getJointCatalog(true)) if (j.service.label == kGenericJointLabel) { sid = j.service.id; return sid; }
    Service s; s.label = kGenericJointLabel;
    s.extra_notes = "Γενική χρέωση πολυκατοικίας: ό,τι δεν καλύπτεται από υπηρεσία. Γράψτε τι είναι στην περιγραφή.";
    int jid = g_app.conn->addJointService(s, "equal");
    if (jid > 0) sid = g_app.conn->getJointServiceById(jid).service.id;
    return sid;
}
void OpenGenericJointCharge(int buildingId) {
    int sid = GenericJointServiceId();
    if (sid <= 0) return;
    OpenJointChargeFor(2, sid, kGenericJointLabel);
    g_jc.buildingId = buildingId;
}

// Every apartment of the building, one row per current resident; vacant apartments are excluded rows.
static void JointLoadRows() {
    g_jc.d.rows.clear();
    g_jc.loadedBuilding = g_jc.buildingId;
    g_jc.manual = false; g_jc.proposedFor = -1;
    if (g_jc.buildingId <= 0) return;
    auto residents = g_app.conn->getBuildingResidents(g_jc.buildingId);   // only this building's people, never every client
    for (auto& a : g_app.conn->getApartmentsForBuilding(g_jc.buildingId)) {
        bool any = false;
        for (auto& u : residents) {
            if (u.apartment_id != a.id) continue;
            JointRow r; r.apartment_id = a.id; r.user_id = u.id; r.apt_label = a.label; r.user_name = u.full_name;
            g_jc.d.rows.push_back(r);
            any = true;
        }
        if (!any) {
            JointRow r; r.apartment_id = a.id; r.apt_label = a.label; r.included = false;
            std::snprintf(r.reason, sizeof(r.reason), "%s", "Κενό διαμέρισμα");
            g_jc.d.rows.push_back(r);
        }
    }
}

// What the charge splits: one line, or a package's components (the total spread by their catalog prices).
static std::vector<JointLine> JointLines(std::string* sourceLabel) {
    std::vector<JointLine> lines;
    long long total = ToCents(g_jc.d.total);
    if (g_jc.sourceType == 1) {
        auto comps = g_app.conn->getMasterServiceComponents(g_jc.sourceId);
        std::vector<double> w; for (auto& c : comps) w.push_back(c.suggested_price);
        auto parts = SplitCents(total, w);
        for (size_t i = 0; i < comps.size(); i++) {
            JointLine ln; ln.service_id = comps[i].id; ln.total = FromCents(parts[i]);
            if (g_jc.compCost.size() == comps.size()) { ln.cost = std::max(0.0, g_jc.compCost[i]); ln.partner = g_jc.compPartner[i]; ln.costPaid = std::min(std::max(0.0, g_jc.compPaid[i]), ln.cost); }      // costs per service
            lines.push_back(ln);
        }
        if (sourceLabel) *sourceLabel = g_app.conn->getPackageLabel(g_jc.sourceId);
    } else if (g_jc.sourceType == 0) {
        JointService j = g_app.conn->getJointServiceById(g_jc.sourceId);
        if (j.id > 0) {
            lines.push_back({j.service.id, g_jc.d.total});
            if (sourceLabel) *sourceLabel = j.service.label;
        }
    } else {
        lines.push_back({g_jc.sourceId, g_jc.d.total});
        if (sourceLabel) *sourceLabel = g_app.serviceLabel(g_jc.sourceId);
    }
    return lines;
}

// What it costs us by default: the service's own cost, or the sum over a package's services.
static double JointDefaultCost() {
    if (g_jc.sourceId <= 0) return 0.0;
    if (g_jc.sourceType == 1) {
        double c = 0.0;
        for (auto& s : g_app.conn->getMasterServiceComponents(g_jc.sourceId)) c = FromCents(ToCents(c) + ToCents(g_app.conn->getServiceCost(s.id)) * s.qty);
        return c;
    }
    return g_app.conn->getServiceCost(g_jc.sourceId);
}

void DrawJointChargeDialog() {
    const char* title = "Χρέωση πολυκατοικίας###jointcharge";
    if (g_jc.show && !g_jc.wasOpen) ImGui::OpenPopup(title);
    g_jc.wasOpen = g_jc.show;
    if (!g_jc.show) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(std::min(1000.0f, vp->WorkSize.x * 0.95f), vp->WorkSize.y * 0.92f), ImGuiCond_Appearing);
    if (!BeginGuardedModal(title, g_jc.show, 0)) return;
    if (g_jc.sourceType == 0) g_jc.sourceType = 2;          // the old joint-service catalog is gone: plain services and packages

    // 1. what
    if (g_jc.sourceFixed) {       // we know what is charged: no question
        ImGui::TextColored(ImVec4(0.70f,0.85f,1.0f,1.0f), "Χρεώνεται: %s", g_jc.sourceType == 1 ? ("πακέτο «" + g_app.conn->getPackageLabel(g_jc.sourceId) + "»").c_str() : ("υπηρεσία «" + g_app.serviceLabel(g_jc.sourceId) + "»").c_str());
    } else {
    SectionTitle("Τι χρεώνεται");
    for (int k = 0; k < 2; k++) {
        int i = k == 0 ? 2 : 1;
        if (k) ImGui::SameLine();
        if (ImGui::RadioButton(i == 2 ? "Υπηρεσία" : "Πακέτο υπηρεσιών", g_jc.sourceType == i)) { g_jc.sourceType = i; g_jc.sourceId = -1; }
    }
    if (g_jc.sourceType == 1) {
        if (PickPackage("jcpkg", g_jc.sourceId, 420)) g_jc.label.set(g_app.conn->getPackageLabel(g_jc.sourceId));
    } else {
        if (PickService("jcsvc", g_jc.sourceId, 420)) g_jc.label.set(g_app.serviceLabel(g_jc.sourceId));
    }
    }

    // 2. where
    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.70f,0.85f,1.0f,1.0f), "%s", g_jc.sourceFixed ? "Σε ποια πολυκατοικία" : "2. Σε ποια πολυκατοικία");
    ImGui::AlignTextToFramePadding(); CellText("Πολυκατοικία:"); ImGui::SameLine();
    PickBuilding("jcbld", g_jc.buildingId, 420);
    if (g_jc.buildingId > 0) {
        static Cached<bool> mc;
        bool managed = mc.get(std::to_string(g_jc.buildingId), [] { return g_app.conn->isBuildingManaged(g_jc.buildingId); });
        if (!managed) {
            ImGui::TextColored(kColOwed, "Η πολυκατοικία δεν είναι σε Διαχείριση. Κοινόχρηστα γίνονται μόνο σε όσες διαχειριζόμαστε.");
            ImGui::SameLine(); if (ImGui::SmallButton("Ανάληψη διαχείρισης")) g_app.conn->setBuildingManaged(g_jc.buildingId, true);
        }
    }

    // 3. amounts
    ImGui::Spacing();
    SectionTitle("Τι χρεώνουμε");
    long long srcKey = (long long)g_jc.sourceType * 1000003LL + g_jc.sourceId;
    if (g_jc.costFor != srcKey) { g_jc.costFor = srcKey; g_jc.cost = JointDefaultCost(); g_jc.costPaidManual = false;
        g_jc.comps.clear(); g_jc.compCost.clear(); g_jc.compPaid.clear(); g_jc.compPartner.clear(); g_jc.compPaidManual.clear();
        if (g_jc.sourceType == 1 && g_jc.sourceId > 0) { g_jc.comps = g_app.conn->getMasterServiceComponents(g_jc.sourceId); for (auto& s : g_jc.comps) { g_jc.compCost.push_back(g_app.conn->getServiceCost(s.id) * s.qty); g_jc.compPaid.push_back(g_jc.compCost.back()); g_jc.compPartner.push_back(-1); g_jc.compPaidManual.push_back(0); } } }
    ImGui::SetNextItemWidth(160); InputMoney("Σύνολο που χρεώνουμε (€)", &g_jc.d.total);
    SectionTitle("Τι μας κοστίζει και πώς πληρώνουμε τον συνεργάτη");
    if (g_jc.comps.empty()) { ImGui::SetNextItemWidth(160); InputMoney("Κόστος για εμάς (€)", &g_jc.cost); }
    else {      // a package: the cost of each of its services, summed
        ImGui::TextDisabled("Κόστος για εμάς ανά υπηρεσία του πακέτου (προτεινόμενο· αλλάζει):");
        double sumc = 0.0, sump = 0.0;
        for (size_t i = 0; i < g_jc.comps.size(); i++) {
            ImGui::PushID((int)i); ImGui::SetNextItemWidth(110); InputMoney("##ccost", &g_jc.compCost[i]); ImGui::SameLine(); CellText(g_jc.comps[i].label.c_str());
            double cc = std::max(0.0, g_jc.compCost[i]);
            if (!g_jc.compPaidManual[i]) g_jc.compPaid[i] = cc;
            ImGui::Indent(24);
            ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("κόστος προς"); ImGui::SameLine(); { bool none = false; PickPartner("jcrowpart", g_jc.compPartner[i], 260, &none); if (none) { g_jc.compCost[i] = 0; g_jc.compPaid[i] = 0; } }
            ImGui::SameLine(0, 10); ImGui::SetNextItemWidth(110); if (InputMoney("##cpaid", &g_jc.compPaid[i])) g_jc.compPaidManual[i] = 1;
            g_jc.compPaid[i] = std::min(std::max(0.0, g_jc.compPaid[i]), cc);
            ImGui::SameLine(); ImGui::TextDisabled("πληρωμή τώρα"); if (ToCents(cc) > ToCents(g_jc.compPaid[i])) { ImGui::SameLine(); ImGui::TextColored(kColWeOwe, "οφειλή %s", Eur(MoneySub(cc, g_jc.compPaid[i])).c_str()); }
            ImGui::Unindent(24);
            sumc = FromCents(ToCents(sumc) + ToCents(cc)); sump = FromCents(ToCents(sump) + ToCents(g_jc.compPaid[i]));
            ImGui::PopID();
        }
        g_jc.costPaid = sump; g_jc.costPaidManual = true;        g_jc.cost = sumc; ImGui::Text("Σύνολο κόστους: %s", Eur(sumc).c_str());
    }
    ImGui::SameLine(); ImGui::TextDisabled("(προτεινόμενο· αλλάζει)");
    if (g_jc.comps.empty()) {
    if (!g_jc.costPaidManual) g_jc.costPaid = g_jc.cost;                         // by default we paid it all
    g_jc.costPaid = std::min(std::max(0.0, g_jc.costPaid), std::max(0.0, g_jc.cost));
    ImGui::SetNextItemWidth(160); if (InputMoney("Πληρωμές από το κόστος (€)", &g_jc.costPaid)) g_jc.costPaidManual = true;
    }
    { double we = MoneySub(std::max(0.0, g_jc.cost), g_jc.costPaid); ImGui::SameLine(); if (we > 0.005) ImGui::TextColored(kColWeOwe, "Οφειλόμενα: %s", Eur(we).c_str()); else ImGui::TextDisabled("καμία οφειλή"); }
    if (g_jc.comps.empty()) { ImGui::AlignTextToFramePadding(); CellText("Το κόστος πληρώθηκε σε:"); ImGui::SameLine(); { bool none = false; PickPartner("jcpart", g_jc.partner, 300, &none); if (none) { g_jc.cost = 0; g_jc.costPaid = 0; } } }
    if (g_jc.cost > 0.005 && g_jc.d.total > 0.005)
        ImGui::TextColored(g_jc.d.total - g_jc.cost >= 0 ? kColIn : kColOut, "Κέρδος: %s", Eur(MoneySub(g_jc.d.total, g_jc.cost)).c_str());
    ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία:"); ImGui::SameLine(); DatePicker("jcdate", g_jc.date, ImVec2(0, 1));
    ImGui::SameLine(); ImGui::SetNextItemWidth(320); UiInputText("Περιγραφή", g_jc.label.data, sizeof(g_jc.label.data));
    ImGui::SetNextItemWidth(560); UiInputText("Σημείωση", g_jc.note.data, sizeof(g_jc.note.data));
    if (g_jc.loadedBuilding != g_jc.buildingId) JointLoadRows();

    // no automatic split: the shares are typed by hand; an excluded apartment keeps 0
    for (auto& r : g_jc.d.rows) if (!r.included) r.amount = 0;

    // 4. shares: each apartment's amount, free; they must add up to the total
    int nInc = 0; long long sum = 0;
    for (auto& r : g_jc.d.rows) if (r.included) { nInc++; sum += ToCents(r.amount); }
    ImGui::Spacing();
    SectionTitle(("Πώς πληρώνουν οι ένοικοι · μερίδια (" + std::to_string(nInc) + " χρεώνονται)").c_str());
    ImGui::TextDisabled("Βάλτε το ποσό κάθε διαμερίσματος (ξεκλειδώστε το «Χρέωση» για να εξαιρέσετε κάποιο)· το σύνολο των μεριδίων πρέπει να ισούται με το σύνολο της χρέωσης.");
    { long long left = ToCents(g_jc.d.total) - sum; ImGui::TextColored(left == 0 ? kColIn : kColOwed, left == 0 ? "Συμπληρώθηκε" : "Υπόλοιπο: %s", Eur(FromCents(left)).c_str()); }
    {   // the residents' shares, on the list module
        std::vector<int> idx; for (int i = 0; i < (int)g_jc.d.rows.size(); i++) idx.push_back(i);
        static const ListColDef cols[] = { LC("Χρέωση"), LC("Διαμέρισμα"), LC("Ένοικος"), LC("Μερίδιο (€) / αιτία εξαίρεσης"), LC("Εισπράξεις ήδη (€)") };
        static ListView g;
        auto text = [](const int& i, int c) -> std::string {
            const auto& r = g_jc.d.rows[i];
            switch (c) { case 0: return r.included ? "1" : "0"; case 1: return r.apt_label; case 2: return r.user_id > 0 ? r.user_name : std::string();
                         case 3: return r.included ? Eur(r.amount) : r.reason[0] ? std::string(r.reason) : std::string("–"); case 4: return r.included ? Eur(r.paid) : std::string("–"); }   // inputs: never empty, or the list hides the column
            return std::string(); };
        auto cell = [](const int& i, int c) {
            auto& r = g_jc.d.rows[i];
            ImGui::PushID(i);
            switch (c) {
            case 0: ImGui::BeginDisabled(r.user_id <= 0); ImGui::Checkbox("##inc", &r.included); ImGui::EndDisabled(); break;
            case 1: CellText(r.apt_label.c_str()); break;
            case 2: if (r.user_id > 0) CellText(r.user_name.c_str()); else ImGui::TextDisabled("— κενό —"); break;
            case 3: ImGui::SetNextItemWidth(220);
                    if (r.included) { if (InputMoney("##amt", &r.amount)) g_jc.manual = true; }
                    else UiInputTextWithHint("##why", "Γιατί εξαιρείται (υποχρεωτικό)", r.reason, sizeof(r.reason));
                    break;
            case 4: ImGui::SetNextItemWidth(140);
                    if (r.included) {
                        if (InputMoney("##paid", &r.paid)) r.paid = std::min(std::max(0.0, r.paid), r.amount);
                        if (ToCents(r.paid) > ToCents(r.amount)) r.paid = r.amount;
                    } else { r.paid = 0; ImGui::TextDisabled("—"); }
                    break;
            }
            ImGui::PopID(); };
        g.pager.pageSize = std::max(g.pager.pageSize, 30);
        DrawMiniList("joint_charge_shares", g, cols, 5, idx, text, cell, [](const int&) {});
    }

    long long paidSum = 0; int nPayers = 0; for (auto& r : g_jc.d.rows) if (r.included) { paidSum += ToCents(r.paid); if (ToCents(r.paid) > 0) nPayers++; }
    bool recOk = true;
    if (paidSum > 0) recOk = DrawReceiptForm("jcrec", g_jc.rec, FromCents(paidSum), nPayers, true);      // each paying resident gets his own receipt, tied to his payment
    // checks + save
    long long diff = ToCents(g_jc.d.total) - sum;
    bool reasonsOk = true;
    for (auto& r : g_jc.d.rows) if (!r.included && std::string(r.reason).find_first_not_of(" \t") == std::string::npos) reasonsOk = false;
    std::string problem;
    if (g_jc.sourceId <= 0) problem = "Επιλέξτε τι χρεώνεται.";
    else if (g_jc.buildingId <= 0) problem = "Επιλέξτε πολυκατοικία.";
    else if (ToCents(g_jc.d.total) <= 0) problem = "Δώστε το ποσό.";
    else if (nInc == 0) problem = "Κανένας ένοικος δεν χρεώνεται.";
    else if (diff != 0) problem = "Τα μερίδια αθροίζουν " + Eur(FromCents(sum)) + " — " +
                                  (diff > 0 ? "λείπουν " : "περισσεύουν ") + Eur(FromCents(std::llabs(diff))) + ".";
    else if (!reasonsOk) problem = "Κάθε εξαίρεση χρειάζεται αιτία.";
    else if (g_jc.cost < 0) problem = "Το κόστος δεν μπορεί να είναι αρνητικό.";
    else if (!recOk) problem = "Συμπληρώστε σωστά την απόδειξη.";
    else for (auto& r : g_jc.d.rows)
        if (r.included && ToCents(r.amount) <= 0) {
            problem = "Μερίδιο 0 € για " + r.apt_label + " (" + r.user_name + "): δώστε ποσό, ή εξαιρέστε το.";
            break;
        }
    if (problem.empty() && g_jc.label.str().empty()) problem = "Δώστε περιγραφή.";
    CellText("Χρεώνουμε"); ImGui::SameLine(); ImGui::Text("%s", Eur(g_jc.d.total).c_str());
    ImGui::SameLine(0, 18); CellText("εισπράξεις"); ImGui::SameLine(); ImGui::TextColored(kColIn, "%s", Eur(FromCents(paidSum)).c_str());
    ImGui::SameLine(0, 18); CellText("οφειλές"); ImGui::SameLine(); ImGui::TextColored(kColOwed, "%s", Eur(FromCents(ToCents(g_jc.d.total) - paidSum)).c_str());
    ImGui::SameLine(0, 18); CellText("κόστος"); ImGui::SameLine(); ImGui::TextColored(kColOut, "%s", Eur(g_jc.cost).c_str());
    ImGui::SameLine(0, 18); CellText("πληρωμές"); ImGui::SameLine(); ImGui::TextColored(kColOut, "%s", Eur(g_jc.costPaid).c_str());
    ImGui::SameLine(0, 18); CellText("οφειλόμενα"); ImGui::SameLine(); ImGui::TextColored(kColWeOwe, "%s", Eur(MoneySub(std::max(0.0, g_jc.cost), g_jc.costPaid)).c_str());
    if (problem.empty() && g_jc.buildingId > 0 && !g_app.conn->isBuildingManaged(g_jc.buildingId))
        problem = "Η πολυκατοικία δεν είναι σε Διαχείριση (πατήστε «Ανάληψη διαχείρισης» πιο πάνω).";
    if (problem.empty()) ImGui::TextColored(kColIn, "Σύνολο %s σε %d ενοίκους — κάθε ένοικος παίρνει τη δική του χρέωση.", Eur(g_jc.d.total).c_str(), nInc);
    else ImGui::TextColored(kInvalidMoneyCol, "%s", problem.c_str());

    if (!problem.empty()) g_jc.confirming = false;
    if (!g_jc.confirming) {
        ImGui::BeginDisabled(!problem.empty());
        if (ImGui::Button("Χρέωση...", ImVec2(150, 0))) g_jc.confirming = true;
        ImGui::EndDisabled();
    } else {
        int nExc = 0; for (auto& r : g_jc.d.rows) if (!r.included) nExc++;
        ImGui::TextColored(ImVec4(1.0f,0.8f,0.3f,1), "Επιβεβαίωση: %d χρεώσεις, %d εξαιρέσεις%s. Η κατανομή δεν αλλάζει μετά την αποθήκευση.", nInc, nExc,
                           g_jc.cost > 0.005 ? (", κόστος " + Eur(g_jc.cost) + " (πληρωμές " + Eur(g_jc.costPaid) + ")").c_str() : "");
        if (FormButton("Επιβεβαίωση χρέωσης", ImVec2(190, 0))) {
            std::string srcLabel;
            auto lines = JointLines(&srcLabel);
            JointOp op;
            op.building_id = g_jc.buildingId;
            op.source_type = g_jc.sourceType == 1 ? "package" : "service";
            op.source_id = g_jc.sourceId; op.kind = "equal"; op.label = g_jc.label.str();
            op.total = g_jc.d.total; op.op_date = g_jc.date; op.params_json = "{}"; op.note = g_jc.note.str();
            std::vector<JointShare> shares;
            for (auto& r : g_jc.d.rows) {
                JointShare sh; sh.apartment_id = r.apartment_id; sh.user_id = r.user_id; sh.amount = r.amount;
                sh.included = r.included; sh.exclude_reason = r.reason; sh.paid = r.included ? r.paid : 0.0;
                shares.push_back(sh);
            }
            int opId = [&] { Receipt rcp = ReceiptFromForm(g_jc.rec, 0); bool wr = paidSum > 0 && g_jc.rec.issue; return g_app.conn->chargeJoint(op, lines, shares, std::max(0.0, g_jc.cost), g_jc.partner, g_jc.costPaid, wr ? &rcp : nullptr); }();
            g_jc.confirming = false;
            if (opId > 0) { g_jc.show = false; g_app.reloadGen++; OpenJointView(opId); }
        }
        ImGui::SameLine();
        if (ImGui::Button("Πίσω", ImVec2(120, 0))) g_jc.confirming = false;
    }
    ImGui::SameLine();
    if (FormCancel("Κλείσιμο", ImVec2(150, 0))) { g_jc.show = false; ImGui::CloseCurrentPopup(); }
    if (!g_jc.show) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// ---- one operation: who was charged, who was excluded and why ----
static int g_jointViewId = -1;
void OpenJointView(int id) { g_jointViewId = id; }

void DrawJointViewWindow() {
    if (g_jointViewId < 0) return;
    static Cached<std::pair<JointOp, std::vector<JointShare>>> cache;
    const auto& data = cache.get(std::to_string(g_jointViewId), [] {
        return std::make_pair(g_app.conn->getJointOpById(g_jointViewId), g_app.conn->getJointShares(g_jointViewId)); });
    const JointOp& o = data.first;
    bool open = true;
    ImGui::SetNextWindowSize(ImVec2(1000, 560), ImGuiCond_Appearing);
    std::string title = "Κοινόχρηστο: " + o.label + "###jointview";
    if (ImGui::Begin(title.c_str(), &open)) {
        ImGui::TextColored(ImVec4(1.0f,0.8f,0.3f,1), "%s", o.label.c_str());
        ImGui::Text("%s  ·  %s", o.building_address.c_str(), ShowDate(o.op_date).c_str());
        ImGui::Text("Σύνολο %s  ·  εισπράχθηκαν %s  ·  υπόλοιπο %s", Eur(o.total).c_str(), Eur(o.paid).c_str(),
                    Eur(MoneySub(o.total, o.paid)).c_str());
        ImGui::TextDisabled("Καταχωρήθηκε %s  ·  %d χρεώθηκαν, %d εξαιρέθηκαν", ShowDate(o.created_at).c_str(), o.included, o.excluded);
        { double cost = g_app.conn->getJointOpCost(o.id);
          if (cost > 0.005) ImGui::TextColored(MoneySub(o.total, cost) >= 0 ? kColIn : kColOut, "Κόστος μας %s (πληρωμένο)  ·  κέρδος %s", Eur(cost).c_str(), Eur(MoneySub(o.total, cost)).c_str()); }
        if (!o.note.empty()) ImGui::TextWrapped("Σημείωση: %s", o.note.c_str());
        ImGui::Separator();
        {   static ListView jg; static int jgId = -1; if (jgId != o.id) { jgId = o.id; jg = ListView{}; }
            static const ListColDef cols[] = { LC("Διαμέρισμα"), LC("Ένοικος"), LC("Μερίδιο"), LC("Πληρωμένο"), LC("Κατάσταση"), LCA };
            auto text = [](const auto& sh, int c) -> std::string { switch (c) {
                case 0: return sh.apartment_label; case 1: return sh.user_id > 0 ? sh.user_name : std::string("— κενό —");
                case 2: return sh.included ? Eur(sh.amount) : std::string(); case 3: return sh.included ? Eur(sh.paid) : std::string();
                case 4: return sh.included ? (ToCents(sh.paid) >= ToCents(sh.amount) ? std::string("Εξοφλήθηκε") : std::string("Χρεώθηκε")) : "Εξαιρέθηκε: " + sh.exclude_reason;
                default: return ""; } };
            auto text_num_joint_shares = [&](const auto& sh, int c) -> double { switch (c) {
                case 0: return std::nan(""); case 1: return std::nan("");
                case 2: return (sh.included) ? ((double)(sh.amount)) : (std::nan("")); case 3: return (sh.included) ? ((double)(sh.paid)) : (std::nan(""));
                case 4: return std::nan("");
                default: return std::nan(""); }  return std::nan(""); };
            jg.Numbers({ {2, LN_MONEY, true}, {3, LN_MONEY, false} });
            DrawMiniListN("joint_shares", jg, cols, 6, data.second, text,
                [&](const auto& sh, int c) {
                    const bool done = ToCents(sh.paid) >= ToCents(sh.amount);
                    if (c == 4) { if (!sh.included) ImGui::TextColored(ImVec4(0.75f, 0.60f, 0.95f, 1), "%s", text(sh, 4).c_str()); else ImGui::TextColored(done ? kColIn : kColOwed, "%s", text(sh, 4).c_str()); }
                    else if (c == 5) { if (sh.included) { if (ImGui::SmallButton("Καρτέλα")) OpenResidentLedger(sh.user_id);
                                                          if (!done) { ImGui::SameLine(); if (ImGui::SmallButton("Είσπραξη")) OpenRecordPayment(sh.user_id); } } }
                    else { const std::string t = text(sh, c); if (t.empty() || t == "— κενό —") ImGui::TextDisabled("%s", t.empty() ? "—" : t.c_str()); else CellText(t.c_str()); } },
                [](const auto&) {}, text_num_joint_shares);
        }
    }
    ImGui::End();
    if (!open) g_jointViewId = -1;
}

// ---- list of operations (Joint Services tab: all buildings; Buildings tab: one building) ----
// Spreadsheet view: every column sortable (▲ ▼) and movable (drag its name), paged. «Ποσοστό ολοκλήρωσης» = collected / total, so sorting it
// ascending shows the joint charges with the most still owed first.
enum { JC_DATE, JC_BLD, JC_LABEL, JC_KIND, JC_TOTAL, JC_PAID, JC_LEFT, JC_PCT, JC_INC, JC_EXC, JC_ACT, JC_COUNT };
static const ListColDef kJointCols[JC_COUNT] = {
    { "Ημ/νία",              ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
    { "Πολυκατοικία",        ImGuiTableColumnFlags_WidthFixed, 170.0f, true },
    { "Περιγραφή",           ImGuiTableColumnFlags_WidthFixed, 280.0f, true },
    { "Κόστος",          ImGuiTableColumnFlags_WidthFixed, 110.0f, true },
    { "Σύνολο",              ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
    { "Εισπράχθηκαν",        ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultHide, 110.0f, true },
    { "Χρωστούν ένοικοι",    ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultHide, 130.0f, true },
    { "Ποσοστό Ολοκλήρωσης", ImGuiTableColumnFlags_WidthFixed, 170.0f, true },
    { "Χρεώθηκαν",           ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultHide, 100.0f, true },
    { "Εξαιρέθηκαν",         ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultHide, 110.0f, true },
    { "",                    ImGuiTableColumnFlags_WidthFixed,  80.0f, false },
};
static double JointPct(const JointOp& o) { return o.total > 0.005 ? std::min(100.0, o.paid / o.total * 100.0) : 100.0; }

void DrawJointOpsTable(int buildingId, const char* id) {
    struct St { ListView g; char q[128] = ""; };
    static std::map<std::string, St> states;
    St& S = states[id];
    ListView& g = S.g;
    if (g.order.empty()) { for (int i = 0; i < JC_COUNT; i++) g.order.push_back(i); g.sort.keys = { { JC_DATE, false } }; }
    
    // every sort key goes to SQL (paging needs the ORDER BY in the query)
    std::string key = std::to_string(buildingId) + "|" + S.q + "|" + SortKeyStr(g.sort.keys) + "|" +
                      std::to_string(g.pager.offset) + "|" + std::to_string(g.pager.pageSize);
    struct Pg { std::vector<JointOp> rows; int count = 0; double total = 0, paid = 0; std::map<int, double> cost; };
    static std::map<std::string, Cached<Pg>> caches;
    const Pg& pg = caches[id].get(key, [&] {
        Pg p; std::string q = S.q;
        p.count = g_app.conn->countJointOps(buildingId, q, &p.total, &p.paid);
        p.rows = g_app.conn->pageJointOps(buildingId, q, g.sort.keys, g.pager.offset, g.pager.pageSize);
        for (auto& o : p.rows) p.cost[o.id] = g_app.conn->getJointOpCost(o.id);
        return p;
    });
    ImGui::TextDisabled("%d χρεώσεις · χρωστούν ακόμα οι ένοικοι %s (από τα μερίδιά τους· όπου πλήρωσε το αποθεματικό, το χρωστούν σε αυτό)", pg.count, Eur(MoneySub(pg.total, pg.paid)).c_str());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Σύνολο %s · εισπράχθηκαν %s · ολοκλήρωση %.1f%%\nΔεξί κλικ στις επικεφαλίδες: εμφάνιση περισσότερων στηλών.",
        Eur(pg.total).c_str(), Eur(pg.paid).c_str(), pg.total > 0.005 ? pg.paid / pg.total * 100.0 : 100.0);
    g.pager.total = pg.count;
    static std::map<std::string, ListModel<JointOp>> joM; ListModel<JointOp>& jm = joM[id];
    std::vector<JointOp> joRows = pg.rows;
    { const std::string qs = S.q; g.DrawClearFilters();
      jm.Override(g, g.sort.keys, std::to_string(buildingId) + "|" + qs, [=](const SortSpec& ss, int off, int lim) { return g_app.conn->pageJointOps(buildingId, qs, ss, off, lim); },
        [](const JointOp& o, int c) -> std::string { switch (c) { case JC_DATE: return DateGr(o.op_date); case JC_BLD: return o.building_address; case JC_LABEL: return o.label; case JC_TOTAL: return Eur(o.total); case JC_PAID: return Eur(std::min(o.paid, o.total)); case JC_LEFT: return Eur(MoneySub(o.total, std::min(o.paid, o.total))); case JC_PCT: return ListNum(JointPct(o)) + "%"; case JC_INC: return std::to_string(o.included); case JC_EXC: return std::to_string(o.excluded); default: return ""; } }, JC_COUNT, joRows, g.pager.total); }
    if (pg.count == 0) { ImGui::TextDisabled(S.q[0] ? "Καμία χρέωση με αυτή την αναζήτηση." : "Δεν έχουν γίνει κοινόχρηστες χρεώσεις ακόμα."); return; }
    const bool all = buildingId <= 0;
    float h = ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f;
    g.Numbers({ {JC_TOTAL, LN_MONEY, true}, {JC_PAID, LN_MONEY, false}, {JC_LEFT, LN_MONEY, false} });
    jm.numOf = [](const JointOp& o, int c) -> double { const double pd = std::min(o.paid, o.total);
            return c == JC_TOTAL ? o.total : c == JC_PAID ? pd : c == JC_LEFT ? o.total - pd : std::nan(""); };
    jm.dbTotals = [tot = pg.total, pd = pg.paid] { return ListDbSums({ {JC_TOTAL, tot}, {JC_PAID, pd}, {JC_LEFT, tot - pd} }); };      // the page query's own totals
    if (g.Begin(std::string("joint_ops.") + id, id, kJointCols, JC_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                                        ImGuiTableFlags_Resizable | ImGuiTableFlags_Hideable, ImVec2(0, std::max(160.0f, h)))) {
        if (!all) ImGui::TableSetColumnEnabled(g.Pos(JC_BLD), false);
        auto P = [&](int c) { return g.Pos(c); };
        for (const JointOp& o : joRows) {
            ImGui::PushID(o.id); g.Row();
            ImGui::TableSetColumnIndex(P(JC_DATE)); CellText(DateGr(o.op_date).c_str());
            ImGui::TableSetColumnIndex(P(JC_BLD)); CellText(o.building_address.c_str());
            ImGui::TableSetColumnIndex(P(JC_LABEL)); CellText(o.label.c_str());
            ImGui::TableSetColumnIndex(P(JC_KIND)); { double cs = pg.cost.count(o.id) ? pg.cost.at(o.id) : 0.0; if (cs > 0.005) ImGui::TextColored(kColOut, "%s", Eur(cs).c_str()); else ImGui::TextDisabled("—"); }
            ImGui::TableSetColumnIndex(P(JC_TOTAL)); CellText(Eur(o.total).c_str());
            ImGui::TableSetColumnIndex(P(JC_PAID)); ImGui::TextColored(kColIn, "%s", Eur(std::min(o.paid, o.total)).c_str());
            double left = MoneySub(o.total, std::min(o.paid, o.total));
            ImGui::TableSetColumnIndex(P(JC_LEFT)); ImGui::TextColored(left > 0.005 ? kColOwed : kColMuted, "%s", Eur(left).c_str());
            if (left > 0.005 && ImGui::IsItemHovered()) ImGui::SetTooltip("Οι ένοικοι χρωστούν ακόμα %s από τα μερίδιά τους.\nΑν το κόστος το πλήρωσε το αποθεματικό, το χρωστούν σε αυτό: ό,τι εισπραχθεί επιστρέφει εκεί.\n«Άνοιγμα»: ποιος χρωστάει τι.", Eur(left).c_str());
            ImGui::TableSetColumnIndex(P(JC_PCT));
            { double pct = JointPct(o); char b[32]; std::snprintf(b, sizeof(b), "%.1f%%", pct);
              ImGui::PushStyleColor(ImGuiCol_PlotHistogram, pct >= 99.995 ? ImVec4(0.30f,0.70f,0.45f,1) : ImVec4(0.85f,0.60f,0.25f,1));
              ImGui::ProgressBar((float)(pct / 100.0), ImVec2(-1, 0), b); ImGui::PopStyleColor(); }
            ImGui::TableSetColumnIndex(P(JC_INC)); ImGui::Text("%d", o.included);
            ImGui::TableSetColumnIndex(P(JC_EXC));
            if (o.excluded) ImGui::TextColored(ImVec4(0.75f,0.60f,0.95f,1), "%d", o.excluded); else ImGui::TextDisabled("0");
            ImGui::TableSetColumnIndex(P(JC_ACT)); if (ImGui::SmallButton("Άνοιγμα")) OpenJointView(o.id);
            ImGui::PopID();
        }
        g.End();
    }
    DrawPager(g.pager, (std::string(id) + "_pg").c_str());
}

static void DrawJointServicesScreen() {
    if (ImGui::Button("+ Νέα συνηθισμένη χρέωση")) OpenJointServiceDialog(nullptr);
    ImGui::SameLine(); if (ImGui::Button("Χρέωση πολυκατοικίας")) OpenJointCharge(-1);
    ImGui::TextDisabled("Πάνω: οι συνηθισμένες χρεώσεις σας, για γρήγορη χρέωση. Κάτω: το ιστορικό όλων των κοινοχρήστων με την πορεία εξόφλησης.");
    enum { JK_NAME, JK_NOTES, JK_CREATED, JK_ACT, JK_COUNT };
    static const ListColDef kCatCols[JK_COUNT] = {
        { "Συνηθισμένη χρέωση", ImGuiTableColumnFlags_WidthFixed, 360.0f, true }, { "Σημειώσεις", ImGuiTableColumnFlags_WidthFixed, 460.0f, true },
        { "Ημ/νία Εισαγωγής", ImGuiTableColumnFlags_WidthFixed, 130.0f, true }, { "", ImGuiTableColumnFlags_WidthFixed, 280.0f, false } };
    static ListView g; static char q[128] = "";
    Pager& pager = g.pager;
    if (g.order.empty()) { for (int i = 0; i < JK_COUNT; i++) g.order.push_back(i); g.sort.keys = { { JK_NAME, true } }; }
    
    struct Pg { std::vector<JointService> rows; int count = 0; };
    static Cached<Pg> cache;
    const Pg& pg = cache.get(std::string(q) + "|" + SortKeyStr(g.sort.keys) + "|" + std::to_string(pager.offset) + "|" + std::to_string(pager.pageSize), [&] {
        Pg r; r.count = g_app.conn->countJointCatalog(q); r.rows = g_app.conn->pageJointCatalog(q, pager.offset, pager.pageSize, g.sort.keys); return r; });
    pager.total = pg.count;
    static ListModel<JointService> jcM; std::vector<JointService> jcRows = pg.rows;
    g.DrawClearFilters();
    jcM.Override(g, g.sort.keys, q, [&](const SortSpec& ss, int off, int lim) { return g_app.conn->pageJointCatalog(q, off, lim, ss); },
        [](const JointService& j, int c) -> std::string { return c == JK_NAME ? j.service.label : c == JK_NOTES ? j.service.extra_notes : c == JK_CREATED ? ShowDate(j.service.created_at.substr(0, 10)) : std::string(); }, JK_COUNT, jcRows, pager.total);
    ImGui::TextDisabled("%d συνηθισμένες χρεώσεις", pg.count);
    if (pg.count == 0) ImGui::TextDisabled("Δεν έχετε ορίσει συντομεύσεις ακόμα. Πατήστε «+ Νέα συνηθισμένη χρέωση».");
    float h = std::min(ImGui::GetContentRegionAvail().y * 0.34f, 60.0f + 28.0f * (float)pg.rows.size());
    if (pg.count > 0 && g.Begin("joint_services", "jointcat", kCatCols, JK_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                                          ImGuiTableFlags_Resizable, ImVec2(0, std::max(160.0f, h)))) {
        auto P = [&](int c) { return g.Pos(c); };
        for (auto& j : jcRows) {
            ImGui::PushID(j.id); g.Row();
            ImGui::TableSetColumnIndex(P(JK_NAME)); CellText(j.service.label.c_str());
            ImGui::TableSetColumnIndex(P(JK_NOTES)); ImGui::TextDisabled("%s", j.service.extra_notes.c_str());
            ImGui::TableSetColumnIndex(P(JK_CREATED)); CellText(ShowDate(j.service.created_at.substr(0, 10)).c_str());
            ImGui::TableSetColumnIndex(P(JK_ACT));
            if (ImGui::SmallButton("Χρέωση")) OpenJointChargeFor(2, j.service.id, j.service.label);
            ImGui::SameLine(); if (ImGui::SmallButton("Επεξεργασία")) OpenJointServiceDialog(&j);
            ImGui::SameLine(); if (ImGui::SmallButton("Ιστορικό")) OpenServiceDetail(j.service.id);
            ImGui::PopID();
        }
        g.End();
    }
    if (pg.count > 0) DrawPager(pager, "jointcatpg");
    SectionTitle("Ιστορικό κοινοχρήστων (όλες οι πολυκατοικίες)");
    DrawJointOpsTable(-1, "jointops_all");
    DrawJointServiceDialog();
}