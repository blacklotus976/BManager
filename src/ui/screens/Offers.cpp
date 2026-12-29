// Προσφορές: offers, the payer ranking.
#include "Ui.h"
std::string OfferValueText(const Offer& o) {
    if (o.kind == "percent") { char b[24]; std::snprintf(b, sizeof(b), "-%g%%", o.value); return b; }
    return "-" + Eur(o.value);
}
std::string OfferTargetText(const Offer& o) {
    if (o.target_type == "service") return "Υπηρεσία: " + g_app.serviceLabel(o.target_id);
    if (o.target_type == "package") {
        static std::map<int, std::string> names;
        if (!names.count(o.target_id)) names[o.target_id] = g_app.conn->getPackageLabel(o.target_id);
        return "Πακέτο: " + names[o.target_id];
    }
    return "Όλες οι υπηρεσίες";
}
// "Ενεργή · λήγει σε 5 ημέρες" / "Ξεκινά σε 3 ημέρες" / "Έληξε" / "Ακυρώθηκε"
std::string OfferStateText(const Offer& o, ImVec4& col) {
    std::string today = CurrentDateString();
    if (o.status == "cancelled") { col = kColMuted; return "Ακυρώθηκε"; }
    if (o.valid_to < today) { col = kColMuted; return "Έληξε (" + DateGr(o.valid_from) + " - " + DateGr(o.valid_to) + ")"; }
    if (o.valid_from > today) { col = kColSched; return "Ξεκινά σε " + std::to_string(DaysBetween(today, o.valid_from)) + " ημ."; }
    int left = DaysBetween(today, o.valid_to);
    col = left <= 3 ? kColOwed : kColIn;
    return left == 0 ? "Ενεργή · λήγει σήμερα" : "Ενεργή · λήγει σε " + std::to_string(left) + (left == 1 ? " ημέρα" : " ημέρες");
}

static bool g_showOffer = false, g_offerWasOpen = false;
static Offer g_of;
static TextBuf of_name, of_note; static double of_value = 10.0; static int of_kind = 0, of_who = 0, of_target = 0;
static int of_user = -1, of_svc = -1, of_pkg = -1;
static std::string of_from, of_to;

static void OpenOfferDialog(const Offer* o) {
    g_showOffer = true;
    g_of = o ? *o : Offer{};
    of_name.set(g_of.name); of_note.set(g_of.note);
    of_kind = g_of.kind == "fixed" ? 1 : 0; of_value = o ? g_of.value : 10.0;
    of_who = g_of.user_id > 0 ? 1 : 0; of_user = g_of.user_id;
    of_target = g_of.target_type == "service" ? 1 : g_of.target_type == "package" ? 2 : 0;
    of_svc = of_target == 1 ? g_of.target_id : -1; of_pkg = of_target == 2 ? g_of.target_id : -1;
    of_from = o ? g_of.valid_from : CurrentDateString();
    of_to = o ? g_of.valid_to : AddPeriodIso(CurrentDateString(), 1, 0);
}

void DrawOfferDialog() {
    const char* title = "Προσφορά###offerdlg";
    if (g_showOffer && !g_offerWasOpen) ImGui::OpenPopup(title);
    g_offerWasOpen = g_showOffer;
    if (!g_showOffer) return;
    ImGui::SetNextWindowSize(ImVec2(620, 0), ImGuiCond_Appearing);
    if (!BeginGuardedModal(title, g_showOffer, ImGuiWindowFlags_None)) return;
    ImGui::TextColored(kColLink, "%s", g_of.id > 0 ? "Επεξεργασία προσφοράς" : "Νέα προσφορά");
    ImGui::SetNextItemWidth(420); UiInputTextWithHint("Όνομα", "π.χ. Φθινοπωρινή έκπτωση απεντόμωσης", of_name.data, sizeof(of_name.data));
    ImGui::AlignTextToFramePadding(); CellText("Έκπτωση:"); ImGui::SameLine();
    ImGui::RadioButton("Ποσοστό %", &of_kind, 0); ImGui::SameLine(); ImGui::RadioButton("Ποσό €", &of_kind, 1); ImGui::SameLine();
    ImGui::SetNextItemWidth(120);
    if (of_kind == 0) { ImGui::InputDouble("##ofv", &of_value, 0, 0, "%.0f %%"); of_value = std::max(0.0, std::min(of_value, 100.0)); }
    else InputMoney("##ofm", &of_value);
    ImGui::AlignTextToFramePadding(); CellText("Για:"); ImGui::SameLine();
    ImGui::RadioButton("Όλους τους πελάτες", &of_who, 0); ImGui::SameLine(); ImGui::RadioButton("Συγκεκριμένο πελάτη", &of_who, 1);
    if (of_who == 1) { ImGui::SameLine(); PickClient("ofcli", of_user, 220); }
    ImGui::AlignTextToFramePadding(); CellText("Σε:"); ImGui::SameLine();
    ImGui::RadioButton("Όλες τις υπηρεσίες", &of_target, 0); ImGui::SameLine();
    ImGui::RadioButton("Μία υπηρεσία", &of_target, 1); ImGui::SameLine(); ImGui::RadioButton("Ένα πακέτο", &of_target, 2);
    if (of_target == 1) PickService("ofsvc", of_svc, 420);
    if (of_target == 2) PickPackage("ofpkg", of_pkg, 420);
    ImGui::AlignTextToFramePadding(); CellText("Ισχύει από:"); ImGui::SameLine(); DatePicker("offrom", of_from, ImVec2(0, 1));
    ImGui::SameLine(); CellText("έως:"); ImGui::SameLine(); DatePicker("ofto", of_to, ImVec2(0, 1));
    if (!of_from.empty() && !of_to.empty() && of_to >= of_from)
        ImGui::TextDisabled("Διάρκεια %d ημέρες · λήγει αυτόματα στις %s", DaysBetween(of_from, of_to) + 1, DateGr(of_to).c_str());
    ImGui::SetNextItemWidth(420); UiInputTextWithHint("Σημείωση", "προαιρετικά", of_note.data, sizeof(of_note.data));
    std::string problem;
    if (of_name.str().find_first_not_of(" ") == std::string::npos) problem = "Δώστε όνομα.";
    else if (of_value <= 0) problem = "Δώστε την έκπτωση.";
    else if (of_who == 1 && of_user <= 0) problem = "Επιλέξτε πελάτη.";
    else if ((of_target == 1 && of_svc <= 0) || (of_target == 2 && of_pkg <= 0)) problem = "Επιλέξτε υπηρεσία / πακέτο.";
    else if (of_from.empty() || of_to.empty() || of_to < of_from) problem = "Ελέγξτε τις ημερομηνίες.";
    if (!problem.empty()) ImGui::TextColored(kInvalidMoneyCol, "%s", problem.c_str());
    ImGui::Spacing();
    ImGui::BeginDisabled(!problem.empty());
    if (FormButton("Αποθήκευση...", ImVec2(160, 0))) {
        Offer o = g_of;
        o.name = of_name.str(); o.note = of_note.str(); o.kind = of_kind == 0 ? "percent" : "fixed"; o.value = of_value;
        o.user_id = of_who == 1 ? of_user : -1;
        o.target_type = of_target == 1 ? "service" : of_target == 2 ? "package" : "all";
        o.target_id = of_target == 1 ? of_svc : of_target == 2 ? of_pkg : -1;
        o.valid_from = of_from; o.valid_to = of_to;
        std::vector<FieldDiff> d = { {"Όνομα", g_of.id > 0 ? g_of.name : "-", o.name},
            {"Έκπτωση", g_of.id > 0 ? OfferValueText(g_of) : "-", OfferValueText(o)},
            {"Για", g_of.id > 0 ? (g_of.user_id > 0 ? g_app.userName(g_of.user_id) : "Όλους") : "-", o.user_id > 0 ? g_app.userName(o.user_id) : "Όλους"},
            {"Σε", g_of.id > 0 ? OfferTargetText(g_of) : "-", OfferTargetText(o)},
            {"Ισχύς", g_of.id > 0 ? DateGr(g_of.valid_from) + " – " + DateGr(g_of.valid_to) : "-", DateGr(o.valid_from) + " – " + DateGr(o.valid_to)} };
        RequestConfirm(g_of.id > 0 ? "Αλλαγή προσφοράς (ό,τι χρεώθηκε ήδη δεν αλλάζει)" : "Νέα προσφορά", d, [o]() { g_app.conn->saveOffer(o); });
        g_showOffer = false; ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (FormCancel("Κλείσιμο", ImVec2(120, 0))) { g_showOffer = false; ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

static void DrawOffersListTab() {
    if (ImGui::Button("+ Νέα προσφορά")) OpenOfferDialog(nullptr);
    ImGui::SameLine();
    static int show = 0;
    ImGui::RadioButton("Ενεργές & επόμενες", &show, 0); ImGui::SameLine(); ImGui::RadioButton("Όλες", &show, 1); ImGui::SameLine(); ImGui::RadioButton("Έληξαν", &show, 2);
    ImGui::TextDisabled("Οι προσφορές δεν αλλάζουν τιμές: όταν χρεώνετε, η εφαρμογή προτείνει όποια ταιριάζει και επιλέγετε «Εφαρμογή» ή την αγνοείτε.");
    ImGui::Separator();
    static Cached<std::vector<Offer>> cache;
    const auto& all = cache.get("", [] { return g_app.conn->getOffers(); });
    std::string today = CurrentDateString();
    enum { OC_NAME, OC_VAL, OC_WHO, OC_TARGET, OC_FROM, OC_TO, OC_STATE, OC_USES, OC_GIVEN, OC_CREATED, OC_ACT, OC_COUNT };
    static const ListColDef cols[OC_COUNT] = {
        { "Προσφορά", ImGuiTableColumnFlags_WidthFixed, 230.0f, true }, { "Έκπτωση", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Για", ImGuiTableColumnFlags_WidthFixed, 190.0f, true },      { "Σε", ImGuiTableColumnFlags_WidthFixed, 230.0f, true },
        { "Από", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },      { "Έως", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Κατάσταση", ImGuiTableColumnFlags_WidthFixed, 240.0f, true },{ "Χρήσεις", ImGuiTableColumnFlags_WidthFixed, 90.0f, true },
        { "Έκπτωση που δόθηκε", ImGuiTableColumnFlags_WidthFixed, 160.0f, true }, { "Ημ/νία Εισαγωγής", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },
        { "", ImGuiTableColumnFlags_WidthFixed, 200.0f, false },
    };
    static ListView g;
    if (g.order.empty()) { for (int i = 0; i < OC_COUNT; i++) g.order.push_back(i); g.sort.keys = { { OC_TO, true } }; }
    std::vector<const Offer*> rows;
    for (auto& o : all) {
        bool live = o.status == "active" && o.valid_to >= today;
        if (show == 1 || (show == 0 && live) || (show == 2 && !live)) rows.push_back(&o);
    }
    auto ofText = [](const Offer& o, int c) -> std::string { ImVec4 col; switch (c) { case OC_NAME: return o.name; case OC_VAL: return OfferValueText(o); case OC_WHO: return o.user_id > 0 ? g_app.userName(o.user_id) : "Όλοι οι πελάτες"; case OC_TARGET: return OfferTargetText(o); case OC_FROM: return DateGr(o.valid_from); case OC_TO: return DateGr(o.valid_to); case OC_STATE: return OfferStateText(o, col); case OC_USES: return std::to_string(o.uses); case OC_GIVEN: return Eur(o.given); case OC_CREATED: return ShowDate(o.created_at.substr(0, 10)); default: return ""; } };
    g.DrawClearFilters();
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Offer* o) { return !ListRowMatches(*o, g, ofText, OC_COUNT); }), rows.end());
    auto ofNum = [](const auto& o, int c) -> double { return c == OC_GIVEN ? o.given : c == OC_USES ? (double)o.uses : std::nan(""); };
    g.BindShown(rows, all, ofText, OC_COUNT, ofNum);      // the numbers of the rows shown (live / old / all), in their order
    GridSort(rows, g.sort, [](int c, const Offer& a, const Offer& b) {
        switch (c) {
            case OC_NAME: return CmpText(a.name, b.name);   case OC_VAL: return Cmp3(a.value, b.value);
            case OC_WHO: return Cmp3(a.user_id, b.user_id); case OC_TARGET: return CmpText(a.target_type, b.target_type);
            case OC_FROM: return Cmp3(a.valid_from, b.valid_from); case OC_TO: return Cmp3(a.valid_to, b.valid_to);
            case OC_STATE: return Cmp3(a.status, b.status);  case OC_USES: return Cmp3(a.uses, b.uses);
            case OC_GIVEN: return Cmp3(ToCents(a.given), ToCents(b.given)); case OC_CREATED: return Cmp3(a.created_at, b.created_at); default: return 0;
        }
    });
    if (rows.empty()) { ImGui::TextDisabled(show == 0 ? "Καμία ενεργή προσφορά. «+ Νέα προσφορά» για να δημιουργήσετε μία." : "Καμία προσφορά."); }
    g.pager.total = (int)rows.size();
    if (g.pager.offset >= g.pager.total) g.pager.Reset();
    static int cancelId = -1; static TextBuf cancelWhy;
    float h = ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f;
    g.Numbers({ {OC_GIVEN, LN_MONEY, true}, {OC_USES, LN_INT, false} });
    g.freezeCols = 1;
    if (!rows.empty() && g.Begin("offers", "offers", cols, OC_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                                           ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, std::max(160.0f, h)))) {
        auto P = [&](int c) { return g.Pos(c); };
        for (int i = g.pager.offset; i < g.pager.ShowingTo(); i++) {
            const Offer& o = *rows[i];
            ImGui::PushID(o.id); g.Row();
            ImGui::TableSetColumnIndex(P(OC_NAME)); CellText(o.name.c_str());
            if (!o.note.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ShowDate(o.note).c_str());
            ImGui::TableSetColumnIndex(P(OC_VAL)); ImGui::TextColored(kColOwed, "%s", OfferValueText(o).c_str());
            ImGui::TableSetColumnIndex(P(OC_WHO)); CellText(o.user_id > 0 ? g_app.userName(o.user_id).c_str() : "Όλοι οι πελάτες");
            ImGui::TableSetColumnIndex(P(OC_TARGET)); CellText(OfferTargetText(o).c_str());
            ImGui::TableSetColumnIndex(P(OC_FROM)); CellText(DateGr(o.valid_from).c_str());
            ImGui::TableSetColumnIndex(P(OC_TO)); CellText(DateGr(o.valid_to).c_str());
            ImGui::TableSetColumnIndex(P(OC_STATE)); { ImVec4 c; std::string s = OfferStateText(o, c); ImGui::TextColored(c, "%s", ShowDate(s).c_str());
                if (o.status == "cancelled" && ImGui::IsItemHovered()) ImGui::SetTooltip("Αιτία: %s", o.cancel_reason.c_str()); }
            ImGui::TableSetColumnIndex(P(OC_USES)); ImGui::Text("%d", o.uses);
            ImGui::TableSetColumnIndex(P(OC_GIVEN)); CellText(Eur(o.given).c_str());
            ImGui::TableSetColumnIndex(P(OC_CREATED)); CellText(ShowDate(o.created_at.substr(0, 10)).c_str());
            ImGui::TableSetColumnIndex(P(OC_ACT));
            bool editable = o.status == "active";
            ImGui::BeginDisabled(!editable);
            if (ImGui::SmallButton("Επεξεργασία")) OpenOfferDialog(&o);
            ImGui::SameLine();
            if (ImGui::SmallButton("Ακύρωση")) { cancelId = o.id; cancelWhy.set(""); ImGui::OpenPopup("Ακύρωση προσφοράς"); }
            ImGui::EndDisabled();
            if (BeginModalFit("Ακύρωση προσφοράς", nullptr, ImGuiWindowFlags_None)) {
                ImGui::Text("Ακύρωση: %s", ShowDate(o.name).c_str());
                ImGui::TextDisabled("Ό,τι χρεώθηκε ήδη με την έκπτωση μένει όπως είναι. Η προσφορά δεν θα προτείνεται πλέον.");
                ImGui::SetNextItemWidth(380); UiInputTextWithHint("##why", "Αιτία (υποχρεωτικό)", cancelWhy.data, sizeof(cancelWhy.data));
                bool ok = cancelWhy.str().find_first_not_of(" ") != std::string::npos;
                ImGui::BeginDisabled(!ok);
                if (ImGui::Button("Ακύρωση προσφοράς", ImVec2(180, 0))) { g_app.conn->cancelOffer(cancelId, cancelWhy.str()); ImGui::CloseCurrentPopup(); }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Πίσω", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        g.End();
        DrawPager(g.pager, "offerspg");
    }
}

// The ranking of clients as payers (Προσφορές; and one client's own row in his profile). Three blocks of four columns:
//   Υπηρεσίες   = only the single services charged to the client (income = charged minus what it cost us)
//   Κοινόχρηστα = only his parts of joint charges (income = what he was charged)
//   Σύνολο      = both, computed again from the raw charges and payments (never an average of the two blocks)
// Per block: income, days (amount-weighted, fully paid charges), the speed index, what he owes now.
// Speed index 0-100: every payment counts with its OWN amount and delay (weight 2^(-days/30): paid at once = 1, after a month 1/2,
// after two months 1/4...); what is still unpaid counts as if paid 30 days from today. index = 100 * sum(amount*weight) / sum(amount).
void DrawQuality(const char* id, QualityView& v, int onlyUser, float height) {
    enum { QC_NAME, QC_CAT, S_INC, S_PSC, S_DAYS, S_IDX, S_WORTH, S_OWE, J_INC, J_DAYS, J_IDX, J_OWE, T_INC, T_DAYS, T_IDX, T_OWE, QC_ACT, QC_COUNT };
    // compact: short names (the group is the prefix: Πελ = as a client, Πολ = building, Σύν = all together), widths scaled to the page
    static ListColDef cols[QC_COUNT] = {
        { "Πελάτης", ImGuiTableColumnFlags_WidthFixed, 190.0f, true },
        { "Κατηγορία", ImGuiTableColumnFlags_WidthFixed, 170.0f, true },
        { "Πελ·Κέρδος", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },   { "Πελ·Βαθμός κέρδους", ImGuiTableColumnFlags_WidthFixed, 120.0f, true },
        { "Πελ·Μέρες", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Πελ·Βαθμός πληρωμής", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },
        { "Πελ·Αξίζει", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },   { "Πελ·Οφείλει", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Πολ·Χρέωση", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },   { "Πολ·Μέρες", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Πολ·Βαθμός", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },   { "Πολ·Οφείλει", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Σύν·Έσοδα", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },    { "Σύν·Μέρες", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Σύν·Βαθμός", ImGuiTableColumnFlags_WidthFixed, 130.0f, true },   { "Σύν·Οφείλει", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "", ImGuiTableColumnFlags_WidthFixed, 70.0f, false } };
    {   // scale the widths of the visible columns to the room there is
        float want = 0; bool blk[QC_COUNT];
        for (int c = 0; c < QC_COUNT; c++) { blk[c] = c < S_INC || c == QC_ACT || (c <= S_OWE ? v.blkS : (c <= J_OWE ? v.blkJ : v.blkT)); if (blk[c]) want += cols[c].w; }
        static float base[QC_COUNT]; static bool init = false;
        if (!init) { for (int c = 0; c < QC_COUNT; c++) base[c] = cols[c].w; init = true; }
        float sc = std::max(0.4f, (ImGui::GetContentRegionAvail().x - 24.0f) / std::max(1.0f, want));
        for (int c = 0; c < QC_COUNT; c++) cols[c].w = base[c] * sc;
    }
    ListView& g = v.g;
    if (g.order.empty()) { for (int i = 0; i < QC_COUNT; i++) g.order.push_back(i); g.sort.keys = { { S_WORTH, false } }; g.pager.pageSize = 20; }
    ImGui::PushID(id);
    if (onlyUser == 0) {
        ImGui::SetNextItemWidth(260);
        if (UiInputTextWithHint("##qq", "Αναζήτηση πελάτη...", v.q, sizeof(v.q))) g.pager.Reset();
        ImGui::SameLine();
    }
    // by default only the three scores of the clients; everything else on request
    ImGui::Checkbox("Περισσότερες στήλες", &v.more);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(onlyUser > 0 ? "Κέρδος σε €, μέρες πληρωμής, οφειλές" : "Κέρδος σε €, μέρες πληρωμής, οφειλές, και τα ίδια για τα κοινόχρηστα");
    if (onlyUser > 0) { v.blkS = true; v.blkJ = false; }      // a client's card: only his own services; the building's money is on its management tab
    else if (v.more) {
        ImGui::SameLine(); ImGui::AlignTextToFramePadding(); CellText("  Ομάδες:"); ImGui::SameLine();
        ImGui::Checkbox("Μεμονωμένες υπηρεσίες", &v.blkS); ImGui::SameLine();
        ImGui::Checkbox("Κοινόχρηστα", &v.blkJ);
    } else { v.blkS = true; v.blkJ = false; }
    v.blkT = v.blkS && v.blkJ;       // both ticked = the combined block too
    if (DrawDateRange("qdates", v.from, v.to)) g.pager.Reset();
    if (!v.blkS && !v.blkJ) { ImGui::TextDisabled("Επιλέξτε τουλάχιστον μία ομάδα στηλών για να δείτε τη βαθμολογία."); ImGui::PopID(); return; }

    struct Blk { double inc = 0, days = 0, owe = 0, idx = -1, psc = -1, worth = -1; bool any = false, hasDays = false; };
    struct Row { int uid; std::string name; Blk s, j, t; };
    static std::map<std::string, Cached<std::vector<DataConn::QualityRow>>> caches;
    const auto& all = caches[id].get(std::to_string(onlyUser) + "|" + v.from + "|" + v.to, [&] { return g_app.conn->clientQuality(onlyUser, v.from, v.to); });
    // what an average client brings us (own services: charged - our cost), over EVERY client, so one client's score
    // is relative to all of them even inside his own profile
    // Same basis as the ranking table: 100 for the most profitable client of the range, proportional for the others.
    static std::map<std::string, Cached<double>> maxCaches;
    const double maxProfit = maxCaches[id].get(v.from + "|" + v.to, [&] {
        auto every = onlyUser ? g_app.conn->clientQuality(0, v.from, v.to) : all;
        double m = 0;
        for (auto& r : every) if (r.chargesClient > 0) m = std::max(m, MoneySub(r.income, r.cost));
        return m; });
    std::vector<Row> built;
    std::string fq = FoldGreek(v.q);
    for (auto& r : all) {
        if (!fq.empty() && FoldGreek(r.name).find(fq) == std::string::npos) continue;
        Row w; w.uid = r.user_id; w.name = r.name;
        w.s.any = r.chargesClient > 0; w.s.inc = MoneySub(r.income, r.cost); w.s.owe = r.openClient; w.s.idx = DataConn::QualityRow::OnTime(r.onTimeClient, r.dueClient);
        if (r.paidAmtClient > 0.005) { w.s.hasDays = true; w.s.days = r.daysClient / r.paidAmtClient; }
        if (w.s.any) {
            // profit score 0-100: 100 * (1 - 2^(-profit / average profit)). No profit = 0, an average client = 50,
            // twice the average = 75, three times = 87.5 ... (the same halving curve as the payment score)
            w.s.psc = (w.s.inc <= 0 || maxProfit <= 0.005) ? 0.0 : std::max(0.0, 100.0 * w.s.inc / maxProfit);
            // worth it: both together (geometric mean), so a big client who never pays, or a fast payer who brings
            // nothing, both score low
            w.s.worth = w.s.idx < 0 ? w.s.psc : std::sqrt(w.s.psc * w.s.idx);
        }
        w.j.any = r.chargesJoint > 0; w.j.inc = r.incomeJoint; w.j.owe = r.openJoint; w.j.idx = DataConn::QualityRow::OnTime(r.onTimeJoint, r.dueJoint);
        if (r.paidAmtJoint > 0.005) { w.j.hasDays = true; w.j.days = r.daysJoint / r.paidAmtJoint; }
        w.t.any = w.s.any || w.j.any; w.t.inc = FromCents(ToCents(w.s.inc) + ToCents(w.j.inc)); w.t.owe = FromCents(ToCents(w.s.owe) + ToCents(w.j.owe));
        w.t.idx = DataConn::QualityRow::OnTime(r.onTimeClient + r.onTimeJoint, r.dueClient + r.dueJoint);
        double pa = r.paidAmtClient + r.paidAmtJoint;
        if (pa > 0.005) { w.t.hasDays = true; w.t.days = (r.daysClient + r.daysJoint) / pa; }
        if (w.t.any) built.push_back(w);
    }
    std::vector<const Row*> rows;
    for (auto& w : built) rows.push_back(&w);
    auto incOf = [](const Blk& b) { return b.any ? ToCents(b.inc) : (long long)INT64_MIN / 2; };
    auto daysCmp = [](const Blk& a, const Blk& b) { return a.hasDays != b.hasDays ? (a.hasDays ? -1 : 1) : Cmp3(a.days, b.days); };
    auto idxCmp = [](const Blk& a, const Blk& b) { return Cmp3(a.idx, b.idx); };           // "nothing to rate" (-1) sorts lowest
    auto qcText = [](const Row& r, int c) -> std::string {
        auto days = [](const Blk& b) { return b.any && b.hasDays ? ListNum(b.days) : std::string(); };
        auto idx = [](const Blk& b) { return b.any ? ListNum(b.idx) : std::string(); };
        auto eur = [](const Blk& b, double v) { return b.any ? Eur(v) : std::string(); };
        switch (c) { case QC_NAME: return r.name; case QC_CAT: return r.s.any ? ClientCategoryText(r.s.inc < -0.005, r.s.idx, r.s.owe) : std::string(); case S_INC: return eur(r.s, r.s.inc); case S_PSC: return r.s.any ? ListNum(r.s.psc) : std::string(); case S_DAYS: return days(r.s); case S_IDX: return idx(r.s); case S_WORTH: return r.s.any ? ListNum(r.s.worth) : std::string(); case S_OWE: return eur(r.s, r.s.owe);
                     case J_INC: return eur(r.j, r.j.inc); case J_DAYS: return days(r.j); case J_IDX: return idx(r.j); case J_OWE: return eur(r.j, r.j.owe);
                     case T_INC: return eur(r.t, r.t.inc); case T_DAYS: return days(r.t); case T_IDX: return idx(r.t); case T_OWE: return eur(r.t, r.t.owe); default: return ""; } };
    if (onlyUser == 0) { g.DrawClearFilters(); rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row* r) { return !ListRowMatches(*r, g, qcText, QC_COUNT); }), rows.end()); }
    auto qcNum = [](const Row& r, int c) -> double {
        auto inc = [](const Blk& b) { return b.any ? b.inc : std::nan(""); };
        switch (c) { case S_INC: return inc(r.s); case S_OWE: return r.s.any ? r.s.owe : std::nan(""); case J_INC: return inc(r.j); case J_OWE: return r.j.any ? r.j.owe : std::nan("");
                     case T_INC: return inc(r.t); case T_OWE: return r.t.any ? r.t.owe : std::nan(""); default: return std::nan(""); } };
    g.Numbers({ {S_INC, LN_MONEY, false}, {S_OWE, LN_MONEY, false}, {J_INC, LN_MONEY, false}, {J_OWE, LN_MONEY, false}, {T_INC, LN_MONEY, false}, {T_OWE, LN_MONEY, false} });
    g.BindShown(rows, built, qcText, QC_COUNT, qcNum);
    GridSort(rows, g.sort, [&](int c, const Row& a, const Row& b) {
        switch (c) {
            case QC_NAME: return CmpText(a.name, b.name);
            case QC_CAT: return CmpText(a.s.any ? ClientCategoryText(a.s.inc < -0.005, a.s.idx, a.s.owe) : std::string(), b.s.any ? ClientCategoryText(b.s.inc < -0.005, b.s.idx, b.s.owe) : std::string());
            case S_PSC: return Cmp3(a.s.psc, b.s.psc); case S_WORTH: return Cmp3(a.s.worth, b.s.worth);
            case S_INC: return Cmp3(incOf(a.s), incOf(b.s)); case S_DAYS: return daysCmp(a.s, b.s); case S_IDX: return idxCmp(a.s, b.s); case S_OWE: return Cmp3(ToCents(a.s.owe), ToCents(b.s.owe));
            case J_INC: return Cmp3(incOf(a.j), incOf(b.j)); case J_DAYS: return daysCmp(a.j, b.j); case J_IDX: return idxCmp(a.j, b.j); case J_OWE: return Cmp3(ToCents(a.j.owe), ToCents(b.j.owe));
            case T_INC: return Cmp3(incOf(a.t), incOf(b.t)); case T_DAYS: return daysCmp(a.t, b.t); case T_IDX: return idxCmp(a.t, b.t); case T_OWE: return Cmp3(ToCents(a.t.owe), ToCents(b.t.owe));
            default: return 0;
        }
    });
    g.pager.total = (int)rows.size(); if (g.pager.offset >= g.pager.total) g.pager.Reset();
    if (onlyUser == 0) { ImGui::SameLine(); ImGui::TextDisabled("%d πελάτες", g.pager.total); }
    if (rows.empty()) { ImGui::TextDisabled(onlyUser ? "Δεν υπάρχουν χρεώσεις σε αυτό το διάστημα." : "Δεν υπάρχουν δεδομένα ακόμα."); ImGui::PopID(); return; }
    float h = height > 0 ? height : std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    g.freezeCols = onlyUser ? 0 : 1;
    if (g.Begin(onlyUser ? "payer_ranking_one" : "payer_ranking", "payerq", cols, QC_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | (onlyUser ? 0 : ImGuiTableFlags_ScrollY) | ImGuiTableFlags_Hideable |
                                              ImGuiTableFlags_Resizable, onlyUser ? ImVec2(0, 0) : ImVec2(0, h))) {
        
        if (onlyUser) ImGui::TableSetColumnEnabled(g.Pos(QC_NAME), false);      // one client: his name is the window
        ImGui::TableSetColumnEnabled(g.Pos(QC_ACT), false);                      // no buttons in the ranking
        ImGui::TableSetColumnEnabled(g.Pos(QC_CAT), v.blkS);
        for (int c = S_INC; c <= S_OWE; c++) ImGui::TableSetColumnEnabled(g.Pos(c), v.blkS && (v.more || c == S_PSC || c == S_IDX || c == S_WORTH));
        for (int c = J_INC; c <= J_OWE; c++) ImGui::TableSetColumnEnabled(g.Pos(c), v.blkJ);
        for (int c = T_INC; c <= T_OWE; c++) ImGui::TableSetColumnEnabled(g.Pos(c), v.blkT);
        auto P = [&](int c) { return g.Pos(c); };
        auto inc = [&](int col, const Blk& b) { ImGui::TableSetColumnIndex(P(col)); if (b.any) ImGui::TextColored(b.inc >= 0 ? kColIn : kColOut, "%s", Eur(b.inc).c_str()); else ImGui::TextDisabled("—"); };
        auto days = [&](int col, const Blk& b) {
            ImGui::TableSetColumnIndex(P(col));
            if (!b.any || !b.hasDays) ImGui::TextDisabled("—");
            else if (b.days < 1.0) ImGui::TextColored(kColIn, "0");
            else ImGui::TextColored(b.days <= 7 ? kColIn : (b.days <= 30 ? kColOwed : kColOut), "%.0f", b.days);
        };
        auto idx = [&](int col, const Blk& b) {
            ImGui::TableSetColumnIndex(P(col));
            if (!b.any || b.idx < 0) { ImGui::TextDisabled("—"); return; }
            ImGui::TextColored(b.idx >= 75 ? kColIn : (b.idx >= 35 ? kColOwed : kColOut), "%.0f", b.idx);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(
                "Βαθμός πληρωμής (0-100):\n"
                "  Ευρώ που πληρώθηκαν σε ≤ 30 μέρες από τη χρέωση: μετράνε στο 100%%.\n"
                "  Ευρώ που πληρώθηκαν μετά από 30 μέρες: μετράνε στο 0%%.\n"
                "  Απλήρωτα που χρωστιούνται > 30 μέρες: μετράνε στο 0%%.\n"
                "  Απλήρωτα έως 30 μέρες: δεν μετράνε (δεν έχουν αργήσει).\n"
                "  Βαθμός = 100 × (στην ώρα) / (πληρωμένα + καθυστερούμενα).\n"
                "  Παράδειγμα: χρεώσεις 100 € · 50 € στην ώρα + 50 € απλήρωτα 60 μέρες → 100 × 50 / 100 = 50.");
        };
        auto score = [&](int col, const Blk& b, double val, const char* tip) {
            ImGui::TableSetColumnIndex(P(col));
            if (!b.any || val < 0) { ImGui::TextDisabled("—"); return; }
            ImGui::TextColored(val >= 75 ? kColIn : (val >= 35 ? kColOwed : kColOut), "%.0f", val);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        };
        auto owe = [&](int col, const Blk& b) { ImGui::TableSetColumnIndex(P(col)); if (b.owe > 0.005) ImGui::TextColored(kColOwed, "%s", Eur(b.owe).c_str()); else ImGui::TextDisabled("—"); };
        int from = onlyUser ? 0 : g.pager.offset, to = onlyUser ? (int)rows.size() : g.pager.ShowingTo();
        for (int i = from; i < to; i++) {
            const Row& r = *rows[i];
            ImGui::PushID(r.uid); g.Row();
                        ImGui::TableSetColumnIndex(P(QC_NAME)); if (LinkCell(r.name)) OpenUserProfile(r.uid);
                        ImGui::TableSetColumnIndex(P(QC_CAT)); if (r.s.any) ClientCategoryCell(r.s.inc < -0.005, r.s.idx, r.s.owe); else ImGui::TextDisabled("—");
            inc(S_INC, r.s);
            score(S_PSC, r.s, r.s.psc, ("Βαθμός κέρδους (0-100) = 100 × κέρδος / μεγαλύτερο κέρδος πελάτη στο διάστημα\n"
                                        "κέρδος = ό,τι του χρεώσαμε - το κόστος μας. Το μεγαλύτερο τώρα: " + Eur(maxProfit) + "\n"
                                        "Ο πιο κερδοφόρος πελάτης = 100 · μισό κέρδος = 50 · ζημιά = 0\n"
                                        "Ο πελάτης αυτός: κέρδος " + Eur(r.s.inc) + " -> " + std::to_string((int)std::lround(r.s.psc))).c_str());
            days(S_DAYS, r.s); idx(S_IDX, r.s);
            score(S_WORTH, r.s, r.s.worth, ("Αξίζει (0-100) = ρίζα(βαθμός κέρδους x βαθμός πληρωμής)  (γεωμετρικός μέσος)\n"
                                            "Παράδειγμα: 80 και 100 -> ρίζα(8000) = 89 (όχι 90 όπως ο απλός μέσος όρος).\n"
                                            "Ο γεωμετρικός μέσος τιμωρεί το αδύνατο σημείο: 100 και 0 -> 0, όχι 50.\n"
                                            "Άρα υψηλό μόνο αν φέρνει κέρδος ΚΑΙ πληρώνει γρήγορα.\n"
                                            "Ο πελάτης αυτός: ρίζα(" + std::to_string((int)std::lround(r.s.psc)) + " x " +
                                            (r.s.idx < 0 ? std::string("-") : std::to_string((int)std::lround(r.s.idx))) + ") = " +
                                            std::to_string((int)std::lround(r.s.worth))).c_str());
            owe(S_OWE, r.s);
            inc(J_INC, r.j); days(J_DAYS, r.j); idx(J_IDX, r.j); owe(J_OWE, r.j);
            inc(T_INC, r.t); days(T_DAYS, r.t); idx(T_IDX, r.t); owe(T_OWE, r.t);
            ImGui::TableSetColumnIndex(P(QC_ACT)); /* removed: click the name to open the profile */
            ImGui::PopID();
        }
        g.End();
    }
    ImGui::SetWindowFontScale(1.0f);
    
    if (onlyUser == 0) DrawPager(g.pager, "payerqpg");
    ImGui::PopID();
}

static void DrawOffersListTab();
void DrawOffersScreen() { DrawOffersListTab(); }
// the detailed ranking of the clients as payers (Αξιολόγηση → Πελάτες → Αναλυτικά)
void DrawClientRanking() {
    { ImVec2 e = SectionTitle("Αξιολόγηση πελατών (ποιοι πληρώνουν καλά)"); ImVec2 keep = ImGui::GetCursorScreenPos(); ImGui::SetCursorScreenPos(e);
    if (ImGui::SmallButton("i##rankinfo")) ImGui::OpenPopup("rankinfo");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Πώς υπολογίζεται η βαθμολογία");
    ImGui::SetCursorScreenPos(keep); }
    ImGui::SetNextWindowSize(ImVec2(640, 0), ImGuiCond_Appearing);
    if (ImGui::BeginPopup("rankinfo")) {
        ImGui::PushTextWrapPos(610);
        const ImVec4 hd(0.35f, 0.80f, 1.0f, 1.0f);
        ImGui::TextColored(hd, "Τι δείχνει ο βαθμός");
        ImGui::TextWrapped("Ένας αριθμός 0-100 για το πόσο γρήγορα (και πόσο πλήρως) πληρώνει ένας πελάτης. 100 = πληρώνει πάντα αμέσως. Όσο πιο χαμηλά, τόσο πιο αργά ή πιο λίγο πληρώνει. Χρησιμεύει για να συγκρίνετε πελάτες μεταξύ τους και να δείτε ποιοι θέλουν παρακολούθηση.");
        ImGui::Spacing(); ImGui::TextColored(hd, "Πώς υπολογίζεται");
        ImGui::TextWrapped("Κάθε χρέωση και κάθε πληρωμή της μετράει ξεχωριστά. Για κάθε πληρωμή βρίσκουμε πόσες μέρες πέρασαν από την ημερομηνία της χρέωσης και της δίνουμε ένα βάρος:");
        CellText("      βάρος = 2 ^ ( - μέρες / 30 )");
        CellText("      βαθμός = 100 × Σ ( ποσό × βάρος ) / Σ ( ποσό )");
        ImGui::TextWrapped("Δηλαδή ο βαθμός είναι ο μέσος όρος των βαρών, με βάση το ποσό: ένα μεγάλο ποσό που πληρώθηκε αργά ρίχνει τον βαθμό περισσότερο από ένα μικρό.");
        ImGui::Spacing(); ImGui::TextColored(hd, "Τα βάρη");
        CellText("      αυθημερόν = 1,00   ·   σε 15 μέρες = 0,71   ·   σε 30 = 0,50");
        CellText("      σε 60 = 0,25   ·   σε 90 = 0,125   ·   σε 180 = 0,016");
        ImGui::Spacing(); ImGui::TextColored(hd, "Ό,τι δεν έχει πληρωθεί ακόμα");
        ImGui::TextWrapped("Το απλήρωτο ποσό μετράει σαν να πληρωνόταν 30 μέρες από σήμερα. Άρα μια παλιά απλήρωτη χρέωση (π.χ. 100 μέρες) έχει ήδη πολύ μικρό βάρος και ρίχνει τον βαθμό. Μια χρέωση του χθες δεν τον πειράζει σχεδόν καθόλου.");
        ImGui::Spacing(); ImGui::TextColored(hd, "Παραδείγματα");
        ImGui::TextWrapped("• Πληρώνει 100 € αυθημερόν: βαθμός 100.");
        ImGui::TextWrapped("• Πληρώνει 100 € σε 30 μέρες: βαθμός 50.");
        ImGui::TextWrapped("• 100 € αυθημερόν + 100 € σε 60 μέρες: (100×1 + 100×0,25) / 200 = 62,5.");
        ImGui::TextWrapped("• 100 € αυθημερόν και 300 € ακόμα απλήρωτα εδώ και 90 μέρες: (100×1 + 300×0,0625) / 400 = περίπου 29.");
        ImGui::Spacing(); ImGui::TextColored(hd, "Γιατί έτσι και από πού προέρχεται");
        ImGui::TextWrapped("Δεν είναι πρότυπο πιστοληπτικής αξιολόγησης ούτε κάτι που βρήκαμε έτοιμο: είναι ο δικός μας απλός κανόνας για αυτή την εφαρμογή. Βασίζεται σε δύο γνωστές ιδέες: (1) τον «μέσο χρόνο είσπραξης» που χρησιμοποιεί η λογιστική των απαιτήσεων, και (2) τη σταδιακή εκθετική μείωση με «χρόνο ημιζωής», όπως στη βαθμολόγηση πρόσφατης συμπεριφοράς.");
        ImGui::TextWrapped("• Γιατί 30 μέρες: οι χρεώσεις είναι κυρίως μηνιαίες, άρα ένας μήνας καθυστέρηση «κοστίζει» το μισό βάρος.");
        ImGui::TextWrapped("• Γιατί με βάση το ποσό: ένα μεγάλο χρέος είναι πιο σημαντικό από ένα μικρό.");
        ImGui::TextWrapped("• Γιατί εκθετικά και όχι γραμμικά: οι πρώτες μέρες καθυστέρησης δεν τιμωρούνται σκληρά, αλλά οι πολύ μεγάλες καθυστερήσεις πέφτουν γρήγορα προς το 0 χωρίς όριο.");
        ImGui::TextWrapped("• Οι αριθμοί (30 μέρες, ο ρόλος του απλήρωτου) είναι επιλογή μας και αλλάζουν εύκολα στον κώδικα αν θέλετε πιο αυστηρή ή πιο επιεική βαθμολογία. Να τον διαβάζετε ως σχετική σειρά κατάταξης, όχι ως επίσημη αξιολόγηση.");
        ImGui::Spacing(); ImGui::TextColored(hd, "Οι στήλες");
        ImGui::TextWrapped("Πελ = ως πελάτης (μεμονωμένες υπηρεσίες) · Πολ = ως ένοικος (κοινόχρηστα) · Σύν = και τα δύο (υπολογισμένο ξανά από όλες τις χρεώσεις, όχι μέσος όρος των δύο βαθμών).");
        ImGui::TextWrapped("«Μέρες» = οι μέσες μέρες που περνούν μέχρι να εξοφληθεί πλήρως μια χρέωση (με βάση το ποσό, μόνο για όσες εξοφλήθηκαν). «Κέρδος» = όσα χρεώσαμε μείον το κόστος μας.");
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    static QualityView offerQuality;
    DrawQuality("offerq", offerQuality, 0, 420);
}

// The «Διαθέσιμες προσφορές» box used by the charge dialogs. Returns true while an offer is applied (offerId set).
// listTotal = the price before any discount. onApply(discount) is called when the person clicks «Εφαρμογή».
static int g_presetOffer = -1;
void PresetOfferClaim(int offerId) { g_presetOffer = offerId; }
bool DrawOfferClaim(const char* id, int userId, int serviceId, int packageId, const std::string& date, double listTotal,
                           int& offerId, const std::function<void(double)>& onApply, const std::function<void()>& onRemove) {
    if (userId <= 0 || (serviceId <= 0 && packageId <= 0) || ToCents(listTotal) <= 0) { offerId = -1; return false; }
    static Cached<std::vector<Offer>> cache;
    std::string key = std::string(id) + "|" + std::to_string(userId) + "|" + std::to_string(serviceId) + "|" + std::to_string(packageId) + "|" + date;
    const auto& offers = cache.get(key, [&] { return g_app.conn->findOffers(userId, serviceId, packageId, date); });
    if (offers.empty()) { offerId = -1; g_presetOffer = -1; return false; }
    if (g_presetOffer > 0) {          // chosen before the form opened: applied now, once
        for (auto& o : offers) if (o.id == g_presetOffer && offerId != o.id) { offerId = o.id; onApply(OfferDiscount(o, listTotal)); }
        g_presetOffer = -1;
    }
    ImGui::PushID(id);
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.25f, 0.20f, 0.08f, 0.45f));
    ImGui::BeginChild("offerbox", ImVec2(0, 0), ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(kColOwed, "%% Διαθέσιμες προσφορές (%d)", (int)offers.size());
    bool applied = false;
    for (auto& o : offers) {
        ImGui::PushID(o.id);
        double d = OfferDiscount(o, listTotal);
        ImVec4 c; std::string st = OfferStateText(o, c);
        bool on = offerId == o.id;
        if (on) {
            applied = true;
            if (ImGui::SmallButton("Αφαίρεση")) { offerId = -1; onRemove(); }
            ImGui::SameLine(); ImGui::TextColored(kColIn, "εφαρμόστηκε ·");
        } else if (ImGui::SmallButton("Εφαρμογή")) { offerId = o.id; onApply(d); applied = true; }
        ImGui::SameLine();
        ImGui::Text("%s  %s  (%s)", ShowDate(o.name).c_str(), OfferValueText(o).c_str(), Eur(-d).c_str());
        ImGui::TextColored(c, "    %s%s", st.c_str(), o.user_id > 0 ? " · προσωπική προσφορά" : "");
        ImGui::PopID();
    }
    if (!applied) { ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 480); ImGui::TextDisabled("Χωρίς «Εφαρμογή» η χρέωση γίνεται στην κανονική τιμή."); ImGui::PopTextWrapPos(); }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopID();
    return applied;
}