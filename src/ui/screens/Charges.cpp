// Charging and collecting: the charge dialogs (service, package, client), installments, resolve, «Νέα είσπραξη», paying a partner.
#include "Ui.h"
#include "Settle.h"
const char* const kReceiptMethodCodes[] = { "cash", "collector", "bank", "ebanking", "card", "iris", "other" };
const char* const kReceiptMethodNames[] = { "Μετρητά", "Εισπράκτορας", "Κατάθεση σε τράπεζα", "e-banking", "Κάρτα", "IRIS", "Άλλο" };
std::string ReceiptMethodName(const std::string& code) {
    for (int i = 0; i < IM_ARRAYSIZE(kReceiptMethodCodes); i++) if (code == kReceiptMethodCodes[i]) return kReceiptMethodNames[i];
    return code;
}

// Draws the section; returns false while something typed is invalid (Save stays blocked).
bool DrawReceiptForm(const char* id, ReceiptForm& f, double total, int payments, bool perPayment) {
    if (!kReceipts) { f.issue = false; return true; }        // BM_RECEIPTS off
    ImGui::PushID(id);
    ImGui::Spacing();
    // for now no receipt unless asked: the section is closed and the receipt off until it is opened and ticked
    if (ImGui::IsWindowAppearing()) ImGui::SetNextItemOpen(f.issue);          // each time the window opens: closed, unless a receipt is already asked
    if (!ImGui::CollapsingHeader(f.issue ? "Απόδειξη είσπραξης: θα εκδοθεί###rcsec" : "Απόδειξη είσπραξης: όχι (κλικ για έκδοση)###rcsec")) { ImGui::PopID(); return true; }
    ImGui::Checkbox("Έκδοση απόδειξης", &f.issue);
    bool ok = true;
    if (f.issue) {
        static Cached<int> next;
        int n = next.get("A", [] { return g_app.conn->nextReceiptNumber("A"); });
        ImGui::SameLine();
        ImGui::TextDisabled("θα εκδοθεί Α-%06d · %s%s", n, Eur(total).c_str(),
                            payments > 1 ? (perPayment ? ("  (" + std::to_string(payments) + " πληρωμές, κάθε μία με δική της απόδειξη)").c_str() : ("  (" + std::to_string(payments) + " πληρωμές, μία απόδειξη)").c_str()) : "");
        if (ToCents(total) <= 0) { ImGui::TextColored(kInvalidMoneyCol, "Η απόδειξη χρειάζεται πληρωμένο ποσό μεγαλύτερο από 0."); ok = false; }
        ImGui::TextUnformatted("Ημερομηνία απόδειξης:"); ImGui::SameLine();
        DatePicker("rdate", f.date, ImVec2(0, 1));
        if (f.date.size() != 10) {
            ImGui::SameLine(); if (ImGui::SmallButton("Σήμερα")) f.date = CurrentDateString();
            ImGui::SameLine(); ImGui::TextColored(kInvalidMoneyCol, "ορίστε την ημερομηνία"); ok = false;
        }
        ImGui::SetNextItemWidth(220);
        ImGui::Combo("Τρόπος πληρωμής", &f.method, kReceiptMethodNames, IM_ARRAYSIZE(kReceiptMethodNames));
        bool electronic = f.method >= 2 && f.method <= 5;
        ImGui::SetNextItemWidth(220);
        UiInputTextWithHint("Αρ. χειρόγραφης απόδειξης", "αν κόψατε από μπλοκ", f.paper.data, sizeof(f.paper.data));
        if (electronic) {
            ImGui::SetNextItemWidth(220);
            UiInputTextWithHint("Αναφορά συναλλαγής", "αρ. συναλλαγής", f.bank.data, sizeof(f.bank.data));
        }
        ImGui::SetNextItemWidth(220);
        UiInputTextWithHint("Κωδικός RF", "αυτόματο αν μείνει κενό", f.rf.data, sizeof(f.rf.data));
        if (!f.rf.str().empty() && !IsValidRfCode(f.rf.str())) {
            ImGui::SameLine(); ImGui::TextColored(kInvalidMoneyCol, "μη έγκυρος κωδικός RF");
            ok = false;
        }
    } else {
        ImGui::TextDisabled("Χωρίς απόδειξη τώρα. Μπορεί να εκδοθεί αργότερα από την πληρωμή.");
    }
    ImGui::PopID();
    return ok;
}

Receipt ReceiptFromForm(const ReceiptForm& f, int userId) {
    Receipt r;
    r.user_id = userId;
    r.method = kReceiptMethodCodes[f.method];
    r.paper_ref = f.paper.str();
    r.bank_ref = (f.method >= 2 && f.method <= 5) ? f.bank.str() : "";
    r.rf_code = f.rf.str();
    r.issue_date = f.date;
    return r;
}

// One line for confirm dialogs.
static std::string ReceiptSummary(const ReceiptForm& f) {
    if (!f.issue) return "όχι";
    char num[24]; std::snprintf(num, sizeof(num), "Α-%06d", g_app.conn->nextReceiptNumber("A"));
    std::string s = std::string(num) + " · " + kReceiptMethodNames[f.method];
    if (!f.paper.str().empty()) s += " · χειρόγρ. " + f.paper.str();
    if (!f.bank.str().empty() && f.method >= 2 && f.method <= 5) s += " · αναφ. " + f.bank.str();
    return s;
}
static bool g_showPaymentDialog = false;
static bool g_paymentDialogWasOpen = false;
static bool g_paymentDialogIsEdit = false;
static int g_paymentDialogId = -1;
// ---------------------------------------------------------------------------
// Receipt details asked when money comes in. Until the client's real receipt book / invoicing provider is
// known, a receipt is: the app's own sequential number (series A), how the money came in, and the references
// that prove it (number of a handwritten receipt, bank transaction reference, RF code). All optional except
// the method; the number is assigned automatically and can never repeat.
// ---------------------------------------------------------------------------
static ReceiptForm pb_receipt, rb_receipt, pc_receipt;

// ---------------------------------------------------------------------------
// INSTALLMENTS (δόσεις): split a charge into N payments every month/week. Shared by the service and package dialogs.
// ---------------------------------------------------------------------------
struct PlanForm { bool on = false; int count = 3; int every = 0; bool firstNow = true; int mode = 0; };   // every 0 month, 1 week; mode 0 end, 1 each

std::string AddPeriodIso(const std::string& date, int k, int every) {
    int y = 0, m = 0, d = 0;
    if (std::sscanf(date.c_str(), "%d-%d-%d", &y, &m, &d) != 3) return date;
    if (every == 0) {                                     // months, clamped to the month's length (31/01 -> 28/02)
        int mm = m - 1 + k; y += mm / 12; m = mm % 12 + 1;
        static const int len[] = {31,28,31,30,31,30,31,31,30,31,30,31};
        int ml = len[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 1 : 0);
        d = std::min(d, ml);
    } else {                                              // weeks
        std::tm tm{}; tm.tm_year = y - 1900; tm.tm_mon = m - 1; tm.tm_mday = d + 7 * k; tm.tm_hour = 12;
        std::mktime(&tm); y = tm.tm_year + 1900; m = tm.tm_mon + 1; d = tm.tm_mday;
    }
    char b[16]; std::snprintf(b, sizeof(b), "%04d-%02d-%02d", y, m, d); return b;
}

// Per installment amounts of a total (cents exact, the leftover cents go to the first installments).
static std::vector<long long> PlanAmounts(double total, int n) { return SplitCents(ToCents(total), std::vector<double>(n, 1.0)); }

// Draws the section. Returns false while invalid.
static bool DrawPlanForm(const char* id, PlanForm& f, double total, const std::string& start) {
    f.on = false; return true;      // scheduled payments now come only from Συμβάσεις; the plans already made keep working
    ImGui::PushID(id);
    ImGui::Spacing();
    ImGui::Checkbox("Πληρωμή σε δόσεις", &f.on);
    ImGui::SameLine(); ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Το ποσό μοιράζεται σε ισόποσες δόσεις, ανά μήνα ή εβδομάδα.\n"
                                                  "Οι επόμενες δόσεις γράφονται ως μελλοντικές πληρωμές και εμφανίζονται στις υπενθυμίσεις.\n"
                                                  "Όταν πληρώνεται μια δόση (Επίλυση ή Νέα είσπραξη) γίνεται κανονική πληρωμή.");
    bool ok = true;
    if (f.on) {
        ImGui::Indent();
        ImGui::SetNextItemWidth(110); ImGui::InputInt("δόσεις", &f.count);
        f.count = std::max(2, std::min(f.count, 120));
        ImGui::SameLine(); ImGui::RadioButton("ανά μήνα", &f.every, 0);
        ImGui::SameLine(); ImGui::RadioButton("ανά εβδομάδα", &f.every, 1);
        ImGui::Checkbox("Η 1η δόση πληρώνεται τώρα", &f.firstNow);
        if (kReceipts) {
        ImGui::TextDisabled("Απόδειξη:"); ImGui::SameLine();
        ImGui::RadioButton("μία, όταν εξοφληθεί η τελευταία δόση", &f.mode, 0); ImGui::SameLine();
        ImGui::RadioButton("σε κάθε δόση", &f.mode, 1);
        }
        auto parts = PlanAmounts(total, f.count);
        if (ToCents(total) < f.count) { ImGui::TextColored(kInvalidMoneyCol, "Το ποσό είναι πολύ μικρό για τόσες δόσεις."); ok = false; }
        {   // the installments, on the list module
            std::vector<int> idx; for (int k = 0; k < f.count; k++) idx.push_back(k);
            static const ListColDef cols[] = { LC("Δόση"), LC("Ημερομηνία"), LC("Ποσό") };
            static ListView g;
            auto text = [&](const int& k, int c) -> std::string {
                if (c == 0) return std::to_string(k + 1) + "/" + std::to_string(f.count);
                if (c == 1) return AddPeriodIso(start, k, f.every);
                return Eur(FromCents(parts[k])) + (k == 0 && f.firstNow ? "  (πληρώνεται τώρα)" : ""); };
            DrawMiniList("installment_plan", g, cols, 3, idx, text, [&](const int& k, int c) { CellText(text(k, c).c_str()); }, [](const int&) {});
        }
        ImGui::Unindent();
    }
    ImGui::PopID();
    return ok;
}

// The charges of a plan: every item (service, total) split over the installments; installment k is due on its date.
static std::vector<Payment> BuildPlanLines(int user, const std::vector<std::pair<int, double>>& items, const PlanForm& f,
                                           const std::string& start, const std::string& note, int aptId) {
    std::vector<Payment> lines;
    std::vector<std::vector<long long>> parts;
    for (auto& it : items) parts.push_back(PlanAmounts(it.second, f.count));
    for (int k = 0; k < f.count; k++) {
        std::string date = AddPeriodIso(start, k, f.every);
        bool paidNow = k == 0 && f.firstNow;
        for (size_t i = 0; i < items.size(); i++) {
            if (parts[i][k] <= 0) continue;
            Payment p;
            p.user_id = user; p.service_id = items[i].first; p.apartment_id = aptId;
            std::sscanf(date.c_str(), "%d-%d-%d", &p.year, &p.month, &p.day);
            p.amount_due = FromCents(parts[i][k]);
            p.amount_paid = paidNow ? p.amount_due : 0.0;
            p.balance = MoneySub(p.amount_due, p.amount_paid);
            p.status = paidNow ? "paid" : "future";
            p.resolution_date = paidNow ? "" : date;
            p.direction = "in";
            p.notes = "Δόση " + std::to_string(k + 1) + "/" + std::to_string(f.count) + (note.empty() ? "" : " · " + note);
            lines.push_back(p);
        }
    }
    return lines;
}

// Receipt part of a plan: "each" + paid now -> the normal receipt form for the 1st installment; "end" -> only the method.
static bool DrawPlanReceipt(const char* id, const PlanForm& f, ReceiptForm& rf, double firstAmount) {
    if (!kReceipts) { rf.issue = false; return true; }       // BM_RECEIPTS off
    if (!f.firstNow) { ImGui::TextDisabled("Καμία είσπραξη τώρα· η απόδειξη %s.", f.mode == 0 ? "εκδίδεται με την τελευταία δόση" : "εκδίδεται σε κάθε δόση"); return true; }
    if (f.mode == 1) return DrawReceiptForm(id, rf, firstAmount, 1);
    ImGui::PushID(id);
    SectionTitle("Είσπραξη 1ης δόσης");
    ImGui::SetNextItemWidth(220);
    ImGui::Combo("Τρόπος πληρωμής", &rf.method, kReceiptMethodNames, IM_ARRAYSIZE(kReceiptMethodNames));
    ImGui::TextDisabled("Η απόδειξη (μία για όλο το ποσό) εκδίδεται αυτόματα όταν πληρωθεί η τελευταία δόση.");
    ImGui::PopID();
    return true;
}


static int pb_userId = -1, pb_serviceId = -1;
// Apartment the payment is FOR. -1 = automatic: the apartment the client lived in on the payment date
// (residency history). Picked by hand e.g. for arrears of a previous apartment paid after moving.
static int pb_aptId = -1, pb_aptUser = -1;
static int pb_direction = 0; // 0 = in (collect from client), 1 = out (manager paid on client's behalf)
// Simplified status model: a payment is either "future" (scheduled, has a resolution_date,
// doesn't count in any total) or resolved (status="paid", counts fully). No more
// pending/overdue as user-selectable states -- old rows with those statuses still display
// fine (anything != "future" is treated as resolved for coloring/counting).
static bool pb_isFuture = false;
// When true (set by a profile drill-in), the "Χρήστης" combo is hidden -- the
// owner is already fixed by the context that opened the dialog.
static bool pb_lockUser = false;
// Same idea for the service: opening the payment dialog from a service's own
// "Χρέωση" button (or the Service Detail window) already fixes which service
// the payment is for, so the dialog shows it as text instead of a combo --
// the user cannot accidentally bill a different service from here.
static bool pb_lockService = false;
static TextBuf pb_due, pb_paid, pb_notes;
static std::string pb_dateStr;   // "YYYY-MM-DD" for the payment's own date
// Resolution date is picked via the calendar popup (DatePickerButton), never
// typed by hand -- a plain std::string, not a TextBuf, since there's no free
// text entry for it anymore.
static std::string pb_resolutionDate;
static PlanForm pb_plan;
static int pb_docType = 0, pb_docMethod = 0; static TextBuf pb_docNo; static std::string pb_docDate;      // the partner's document for the cost paid now: 0 none, 1 Τιμολόγιο, 2 Απόδειξη
static TextBuf pb_costPaid; static bool pb_costPaidManual = false;                             // how much of our cost we already paid (the rest we owe)
static std::string PartnerName(int id) { return id > 0 ? g_app.conn->getPartner(id).name : std::string("-"); }
static bool pb_full = false, g_openProducts = false;           // the quick row (default) or every step (the ⚙ button)
static int pb_dueFor = -2;             // the service the quick row filled its amounts for
// A partner: a button; its list has a search box (every attribute counts), the 5 used last when empty, and «— κανένας».
#if 0   // (the first version: 5 recent / 30 results, no pages)
static bool PartnerSearchComboOld(const char* id, int& pid, float width) {
    bool ch = false;
    ImGui::PushID(id);
    const std::string cur = pid > 0 ? PartnerName(pid) : std::string("— κανένας");
    if (ImGui::Button((cur + "  …").c_str(), ImVec2(width, 0))) { ImGui::OpenPopup("##pscp"); }
    if (ImGui::BeginPopup("##pscp")) {
        static char q[96] = "";
        if (ImGui::IsWindowAppearing()) { q[0] = 0; ImGui::SetKeyboardFocusHere(); }
        ImGui::SetNextItemWidth(std::max(width, 280.0f)); UiInputTextWithHint("##psq", "αναζήτηση: όνομα, ειδικότητα, τηλέφωνο, ΑΦΜ, email…", q, sizeof q);
        if (ImGui::Selectable("— κανένας", pid <= 0)) { pid = -1; ch = true; ImGui::CloseCurrentPopup(); }
        static Cached<std::vector<std::pair<int, std::string>>> rc;
        const std::string qs = q;
        const auto& res = rc.get(qs, [&] { return g_app.conn->findPartners(qs, qs.empty() ? 5 : 30); });
        ImGui::TextDisabled(qs.empty() ? "Πρόσφατοι" : res.empty() ? "Κανένας δεν ταιριάζει" : "Αποτελέσματα");
        for (auto& [i, n] : res) { ImGui::PushID(i); if (ImGui::Selectable(n.c_str(), i == pid)) { pid = i; ch = true; ImGui::CloseCurrentPopup(); } ImGui::PopID(); }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return ch;
}
#endif
// the partner of a charge: a button; its list is searched (every attribute of the partners) and paged, never all of them at once
static bool PartnerSearchCombo(const char* id, int& pid, float width) {
    bool ch = false;
    ImGui::PushID(id);
    const std::string cur = pid > 0 ? PartnerName(pid) : std::string("— κανένας");
    if (ImGui::Button((cur + "  …").c_str(), ImVec2(width, 0))) { ImGui::OpenPopup("##pscp"); }
    if (ImGui::BeginPopup("##pscp")) {
        static char q[96] = ""; static int page = 0; static std::string lastQ;
        constexpr int kPer = 8;
        if (ImGui::IsWindowAppearing()) { q[0] = 0; page = 0; ImGui::SetKeyboardFocusHere(); }
        ImGui::SetNextItemWidth(380); UiInputTextWithHint("##psq", "αναζήτηση συνεργάτη: όνομα, ειδικότητα, τηλέφωνο, ΑΦΜ, email, IBAN…", q, sizeof q);
        const std::string qs = q; if (qs != lastQ) { page = 0; lastQ = qs; }
        static Cached<int> cc; const int total = cc.get(qs, [&] { return g_app.conn->countPartnerHits(qs); });
        const int pages = std::max(1, (total + kPer - 1) / kPer); if (page >= pages) page = pages - 1;
        static Cached<std::vector<DataConn::PartnerHit>> rc;
        const auto& res = rc.get(qs + "|" + std::to_string(page), [&] { return g_app.conn->pagePartnerHits(qs, page * kPer, kPer); });
        if (ImGui::Selectable("— κανένας (χωρίς συνεργάτη)", pid <= 0)) { pid = -1; ch = true; ImGui::CloseCurrentPopup(); }
        ImGui::Separator();
        ImGui::TextDisabled("%s", qs.empty() ? "Οι πιο πρόσφατοι πρώτα" : total == 0 ? "Κανένας δεν ταιριάζει" : (std::to_string(total) + " ταιριάζουν").c_str());
        ImGui::BeginChild("##psl", ImVec2(380, ImGui::GetTextLineHeightWithSpacing() * 2.1f * (float)std::max<size_t>(1, res.size())));
        for (auto& h : res) {
            ImGui::PushID(h.id);
            std::string sub; for (const std::string* x : { &h.trade, &h.phone, &h.afm, &h.email }) if (!x->empty()) sub += (sub.empty() ? "" : " · ") + *x;
            if (ImGui::Selectable(("##h" + std::to_string(h.id)).c_str(), h.id == pid, 0, ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 2.0f))) { pid = h.id; ch = true; ImGui::CloseCurrentPopup(); }
            ImGui::SameLine(8); ImGui::BeginGroup(); CellText(h.name.c_str()); if (!sub.empty()) ImGui::TextDisabled("%s", ShowDate(sub).c_str()); ImGui::EndGroup();
            ImGui::PopID();
        }
        ImGui::EndChild();
        PageArrows(page, pages);
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return ch;
}
static int pb_chargePartner = -1, pb_chargePartnerFor = -2;    // the partner the charge names (a tag only), and for which service it was filled
static TextBuf pb_cost; static int pb_costSvc = -2; static int pb_partner = -1;           // what this charge costs us (a paid-out line, settled at once)
std::string FormatPct(double v) {        // 60 -> "60", 12.5 -> "12,5"
    char b[32]; std::snprintf(b, sizeof b, "%.2f", v);
    std::string t = b; while (!t.empty() && t.back() == '0') t.pop_back(); if (!t.empty() && t.back() == '.') t.pop_back();
    for (auto& c : t) if (c == '.') c = ',';
    return t;
}
// «Χωρίς κόστος τώρα → Εκκαθάριση»: the job is tied to a partner with a split; nothing is owed to him until an Εκκαθάριση
// (partner card → Εκκαθάριση δουλειών). 0 = the cost as before, 1 = tied for a later Εκκαθάριση
static int pb_costMode = 0, pb_setPartner = -1; static TextBuf pb_setPct, pb_setVat;
static std::vector<SettleCostForm> pb_setCosts;
const char* const kDedStageNames[3] = { "πριν τον ΦΠΑ", "πριν τη μοιρασιά", "μετά τη μοιρασιά (από το δικό μας)" };
const char* const kDedStageCodes[3] = { "before_vat", "before_split", "after_split" };
static int pb_offerId = -1; static double pb_offerList = 0.0;     // claimed offer and the price before it
static int pb_step = 0, pb_autoOpened = 0; static bool pb_okSec[8] = { true, true, true, true, true, true, true, true }; static bool pb_paidManual = false;   // the six steps of a new charge

static std::vector<DataConn::ServiceItem> pb_items;   // store items used by this charge (suggested from the service)
static int pb_itemsFor = -1;
void OpenAddPayment() {
    pb_items.clear(); pb_itemsFor = -1;
    g_showPaymentDialog = true; g_paymentDialogIsEdit = false;
    pb_userId = -1; pb_serviceId = -1;          // chosen with the search pickers
    pb_plan = PlanForm{}; pb_offerId = -1; pb_offerList = 0.0;
    pb_dateStr = CurrentDateString();
    pb_due.set("0"); pb_paid.set("0"); pb_notes.set(""); pb_resolutionDate.clear();
    pb_direction = 0; pb_isFuture = false; pb_lockUser = false; pb_lockService = false;
    pb_aptId = -1; pb_aptUser = -1;
    pb_receipt = ReceiptForm{};
    pb_chargePartner = -1; pb_chargePartnerFor = -2;
    pb_cost.set(""); pb_costSvc = -2; pb_partner = -1; pb_costPaid.set(""); pb_costPaidManual = false; pb_docType = 0; pb_docMethod = 0; pb_docNo.set(""); pb_docDate = CurrentDateString();
    pb_costMode = 0; pb_setPartner = -1; pb_setPct.set(""); pb_setVat.set("24"); pb_setCosts.clear();
    pb_step = 0; pb_autoOpened = 0; for (auto& o : pb_okSec) o = true; pb_paidManual = false;
}

// The «χωρίς κόστος τώρα» part of a charge: the partner, his %, the ΦΠΑ, cost lines (who bears each), and a preview of the
// Εκκαθάριση numbers. false while something is missing or wrong.
// The deductions (κρατήσεις) of a job: reason, amount, where it applies. Sums them per place; false while one is incomplete.
void DrawAttention() {
    const float s = ImGui::GetTextLineHeight(); ImDrawList* dl = ImGui::GetWindowDrawList(); const ImVec2 p = ImGui::GetCursorScreenPos(); const float x = p.x + s * 0.5f;
    const ImU32 ink = IM_COL32(40, 30, 0, 255);
    dl->AddTriangleFilled(ImVec2(x, p.y + s * 0.05f), ImVec2(p.x + s, p.y + s * 0.95f), ImVec2(p.x, p.y + s * 0.95f), IM_COL32(245, 190, 60, 255));
    dl->AddLine(ImVec2(x, p.y + s * 0.35f), ImVec2(x, p.y + s * 0.65f), ink, std::max(1.5f, s * 0.11f));
    dl->AddCircleFilled(ImVec2(x, p.y + s * 0.81f), std::max(1.0f, s * 0.07f), ink);
    ImGui::Dummy(ImVec2(s, s));
}
std::vector<DataConn::SettleCost> SettleCostsFromForm(const std::vector<SettleCostForm>& costs) {
    std::vector<DataConn::SettleCost> out;
    for (auto& c : costs) { DataConn::SettleCost x; x.reason = c.reason.str(); ParseMoney(c.amount.str(), x.amount); x.stage = kDedStageCodes[c.bearer]; x.item_id = c.item; out.push_back(x); }
    return out;
}
bool DrawDeductionsList(std::vector<SettleCostForm>& costs, double& dv, double& ds, double& da, const std::vector<DataConn::SettleOffer>& offers) {
    bool ok = true; dv = ds = da = 0;
    for (size_t i = 0; i < costs.size(); i++) {
        ImGui::PushID((int)i);
        ImGui::SetNextItemWidth(220); UiInputTextWithHint("##cr", "Αιτία (π.χ. προϊόντα)", costs[i].reason.data, sizeof(costs[i].reason.data));
        ImGui::SameLine(); ImGui::SetNextItemWidth(90); UiInputNumberWithHint("##ca", "Ποσό", costs[i].amount.data, sizeof(costs[i].amount.data));
        ImGui::SameLine(); ImGui::SetNextItemWidth(250); ImGui::Combo("##cb", &costs[i].bearer, kDedStageNames, 3);
        ImGui::SameLine(); bool gone = ImGui::SmallButton("×");
        double a = 0;
        if (!MoneyFieldHint(costs[i].amount) || !ParseMoney(costs[i].amount.str(), a) || ToCents(a) <= 0) ok = false;
        else (costs[i].bearer == 0 ? dv : costs[i].bearer == 2 ? da : ds) += a;
        if (costs[i].reason.str().find_first_not_of(" ") == std::string::npos) ok = false;
        ImGui::PopID();
        if (gone) { costs.erase(costs.begin() + i); break; }
    }
    if (ImGui::SmallButton("+ Κράτηση")) { costs.push_back({}); costs.back().bearer = 1; }
    if (!offers.empty()) {
        const size_t left = DataConn::settleOffersLeft(offers, SettleCostsFromForm(costs)).size();
        ImGui::SameLine(); if (left) { DrawAttention(); ImGui::SameLine(); }
        ImGui::SetNextItemWidth(330);
        if (ImGui::BeginCombo("##offers", left ? ("Προϊόντα που χρησιμοποιήθηκαν (" + std::to_string(left) + ")").c_str() : "Προϊόντα που χρησιμοποιήθηκαν")) {
            for (auto& o : offers) {
                bool in = false; for (auto& c : costs) in = in || c.item == o.item_id;
                ImGui::PushID(o.item_id);
                if (ImGui::Selectable(o.label.c_str(), in, in ? ImGuiSelectableFlags_Disabled : 0)) { SettleCostForm f; f.reason.set(o.label); f.item = o.item_id; costs.push_back(f); ok = false; }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
    }
    return ok;
}
bool DrawSettleTermsForm(const char* id, int& partner, TextBuf& pct, TextBuf& vat, std::vector<SettleCostForm>& costs, double gross, const std::vector<DataConn::SettleOffer>& offers) {
    ImGui::PushID(id);
    bool ok = true;
    ImGui::AlignTextToFramePadding(); CellText("Συνεργάτης:"); ImGui::SameLine(); PickPartner("setpart", partner, 300);
    if (partner <= 0) { ok = false; ImGui::TextColored(kColOut, "Επιλέξτε τον συνεργάτη που κάνει τη δουλειά."); }
    ImGui::SetNextItemWidth(90); UiInputNumber("% συνεργάτη##setpct", pct.data, sizeof(pct.data), ImGuiInputTextFlags_CharsDecimal);
    ImGui::SameLine(); ImGui::SetNextItemWidth(70); UiInputNumber("ΦΠΑ %##setvat", vat.data, sizeof(vat.data), ImGuiInputTextFlags_CharsDecimal);
    double p = -1, v = -1;
    { std::string a = pct.str(), b = vat.str(); for (auto& c : a) if (c == ',') c = '.'; for (auto& c : b) if (c == ',') c = '.';
      if (!a.empty()) p = std::atof(a.c_str()); if (!b.empty()) v = std::atof(b.c_str()); }
    if (p < 0 || p > 100 || pct.str().empty()) { ok = false; ImGui::TextColored(kColOut, "Το ποσοστό του συνεργάτη: από 0 έως 100."); }
    if (v < 0 || v > 100 || vat.str().empty()) { ok = false; ImGui::TextColored(kColOut, "Ο ΦΠΑ: από 0 έως 100."); }
    ImGui::TextDisabled("Κρατήσεις για την εκκαθάριση (προϊόντα, υπάλληλοι, έξοδα...) και πού εφαρμόζεται η καθεμία:");
    double dv = 0, ds = 0, da = 0;
    ok = DrawDeductionsList(costs, dv, ds, da, offers) && ok;
    if (ok && gross > 0.005) {      // what the Εκκαθάριση will say for this job (when the client has paid it all)
        SettleNumbers n = ComputeSettle(gross, p, v, dv, ds, da);
        ImGui::TextColored(kColMuted, "Στην εκκαθάριση: καθαρό %s · ΦΠΑ %s · συνεργάτης %s + ΦΠΑ %s = %s · εμείς %s",
            Eur(FromCents(n.net)).c_str(), Eur(FromCents(n.vat)).c_str(), Eur(FromCents(n.partnerShare)).c_str(), Eur(FromCents(n.partnerVat)).c_str(),
            Eur(FromCents(n.payable)).c_str(), Eur(FromCents(n.ourProfit)).c_str());
        ImGui::TextDisabled("Τίποτα δεν οφείλεται στον συνεργάτη μέχρι την εκκαθάριση (καρτέλα συνεργάτη → Εκκαθάριση δουλειών).");
    }
    ImGui::PopID();
    return ok;
}
DataConn::SettleTerms SettleTermsFromForm(int chargeId, int partner, const TextBuf& pct, const TextBuf& vat, const std::vector<SettleCostForm>& costs) {
    DataConn::SettleTerms t; t.charge_id = chargeId; t.partner_id = partner;
    std::string a = pct.str(), b = vat.str(); for (auto& c : a) if (c == ',') c = '.'; for (auto& c : b) if (c == ',') c = '.';
    t.partner_pct = std::atof(a.c_str()); t.vat_rate = std::atof(b.c_str());
    t.costs = SettleCostsFromForm(costs);
    return t;
}
void SettleFormFromTerms(const DataConn::SettleTerms& t, int& partner, TextBuf& pct, TextBuf& vat, std::vector<SettleCostForm>& costs) {
    partner = t.partner_id; pct.set(FormatPct(t.partner_pct)); vat.set(FormatPct(t.vat_rate)); costs.clear();
    for (auto& c : t.costs) { SettleCostForm f; f.reason.set(c.reason); f.amount.set(FormatMoney(c.amount)); f.bearer = c.stage == "before_vat" ? 0 : c.stage == "after_split" ? 2 : 1; f.item = c.item_id; costs.push_back(f); }
}


// "Πατησίων 205 – Α1" for an apartment id ("" if unknown). Small query; used by dialogs only.
static std::string ApartmentName(int aptId) {
    if (aptId <= 0) return "";
    std::vector<std::string> c; std::vector<std::vector<std::string>> rows; std::string err;
    g_app.conn->executeRawQuery("SELECT b.address || ' – ' || a.label FROM apartments a JOIN buildings b ON b.id = a.building_id WHERE a.id = "
                                + std::to_string(aptId), c, rows, err);
    return rows.empty() || rows[0].empty() ? "#" + std::to_string(aptId) : rows[0][0];
}

// Apartment the client lived in on `date` (YYYY-MM-DD) -- same rule the DB uses for new payments.
static int ApartmentOnDate(int userId, const std::string& date) {
    int y = 0, m = 0, d = 0;
    if (userId <= 0 || std::sscanf(date.c_str(), "%d-%d-%d", &y, &m, &d) != 3) return -1;
    return g_app.conn->getApartmentOnDate(userId, y, m, d);
}

// Picker for pb_aptId: "automatic" + every apartment the client has lived in (with dates) + their current one.
static void DrawPaymentApartmentPicker() {
    if (pb_aptUser != pb_userId) { pb_aptId = -1; pb_aptUser = pb_userId; }   // other client -> back to automatic
    int autoApt = ApartmentOnDate(pb_userId, pb_dateStr);
    std::string autoLabel = "Αυτόματα: " + (autoApt > 0 ? ApartmentName(autoApt) : std::string("χωρίς διαμέρισμα"));
    std::string preview = pb_aptId > 0 ? ApartmentName(pb_aptId) : autoLabel;
    if (ImGui::BeginCombo("Διαμέρισμα", preview.c_str())) {
        if (ImGui::Selectable(autoLabel.c_str(), pb_aptId <= 0)) pb_aptId = -1;
        std::set<int> shown;
        auto res = g_app.conn->getUserResidencies(pb_userId);
        for (auto it = res.rbegin(); it != res.rend(); ++it) {
            if (!shown.insert(it->apartment_id).second) continue;
            std::string l = ApartmentName(it->apartment_id) + "   (" + DateGr(it->from_date) + " → " + (it->to_date.empty() ? "σήμερα" : DateGr(it->to_date)) + ")";
            if (ImGui::Selectable(l.c_str(), pb_aptId == it->apartment_id)) pb_aptId = it->apartment_id;
        }
        int cur = g_app.conn->getUserById(pb_userId).apartment_id;
        if (cur > 0 && shown.insert(cur).second && ImGui::Selectable(ApartmentName(cur).c_str(), pb_aptId == cur)) pb_aptId = cur;
        if (pb_aptId > 0 && shown.insert(pb_aptId).second) ImGui::Selectable(ApartmentName(pb_aptId).c_str(), true);
        ImGui::EndCombo();
    }
    ImGui::SameLine(); ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Για ποιο διαμέρισμα είναι η πληρωμή. Αυτόματα = όπου έμενε ο πελάτης\n"
                                                  "την ημερομηνία πληρωμής. Επιλέξτε χειροκίνητα π.χ. για παλιές οφειλές\n"
                                                  "προηγούμενου διαμερίσματος που εξοφλούνται μετά τη μετακόμιση.");
}

// The quick charge's table: under who / what / partner / products, the details the office chose to see (the «▼» of each heading).
// Only a view; the choice is kept in ui_prefs.ini. Bits follow the order of the labels: add new ones at the end.
static int g_qcCols[4] = { 0, 0, 0, 0 };
int* QuickChargeCols() { return g_qcCols; }
using QcAttrs = std::vector<std::pair<const char*, std::string>>;
static QcAttrs QcClientAttrs(int id) {
    const User u = id > 0 ? g_app.conn->getUserById(id) : User{};
    return { {"Τύπος", KindLabel(u.kind)}, {"Τηλέφωνο", u.phone}, {"Email", u.email}, {"ΑΦΜ", u.afm}, {"ΚΩΔ", u.code}, {"ΕΙΔ.ΚΩΔ", u.special_code}, {"Διεύθυνση", u.address}, {"Περιοχή", u.area},
             {"Τ.Κ.", u.postal_code}, {"Διαμέρισμα", u.apartment}, {"Διαχειριστής", u.manager_name}, {"Επιπλέον", ExtraText(u.extra_json)} };
}
static QcAttrs QcServiceAttrs(const Service& s) {
    std::string items; for (auto& it : g_app.conn->getServiceItems(s.id)) items += (items.empty() ? "" : ", ") + it.name + " ×" + QtyStr(it.qty);
    const int sp = g_app.conn->getServicePartner(s.id);
    return { {"ΚΩΔ", s.code}, {"Τιμή καταλόγου", ToCents(s.suggested_price) > 0 ? Eur(s.suggested_price) : std::string()}, {"Σημειώσεις", s.extra_notes},
             {"Συνεργάτης της", sp > 0 ? PartnerName(sp) : std::string()}, {"Προϊόντα της", items} };
}
static QcAttrs QcPartnerAttrs(int id) {
    const Partner p = id > 0 ? g_app.conn->getPartner(id) : Partner{};
    return { {"Ειδικότητα", p.trade}, {"Τηλέφωνο", p.phone}, {"Email", p.email}, {"ΑΦΜ", p.afm}, {"IBAN", p.iban}, {"Σημειώσεις", p.notes}, {"Επιπλέον", ExtraText(p.extra_json)} };
}
static QcAttrs QcItemAttrs(int id) {
    const DataConn::StoreItem i = id > 0 ? g_app.conn->getStoreItem(id) : DataConn::StoreItem{};
    return { {"Κωδικός", i.code}, {"Απόθεμα", id > 0 ? QtyStr(i.stock) : std::string()}, {"Κόστος τεμαχίου", ToCents(i.suggested_cost) > 0 ? Eur(i.suggested_cost) : std::string()},
             {"Προμηθευτής", i.partners}, {"Σημειώσεις", i.notes} };
}
// the chosen ones, a line each: «Τηλέφωνο: 210…»
static void QcShowAttrs(int mask, const QcAttrs& a) {
    for (size_t k = 0; k < a.size(); k++) if (mask & (1 << k)) { ImGui::TextDisabled("%s:", a[k].first); ImGui::SameLine(0, 5); if (a[k].second.empty()) ImGui::TextDisabled("—"); else ImGui::TextWrapped("%s", a[k].second.c_str()); }
}
// a heading with its «▼»: the list of details to tick
static void QcHeader(int col, const char* title, int which, const QcAttrs& names) {
    ImGui::TableSetColumnIndex(col); ImGui::PushID(col);
    ImGui::AlignTextToFramePadding(); CellText(title);
    if (which >= 0) {
        ImGui::SameLine(); if (ImGui::SmallButton("▼")) ImGui::OpenPopup("qcattrs");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ποια στοιχεία να φαίνονται από κάτω");
        if (ImGui::BeginPopup("qcattrs")) {
            ImGui::TextDisabled("Να φαίνονται:");
            for (size_t k = 0; k < names.size(); k++) { bool on = (g_qcCols[which] >> k) & 1; if (ImGui::Checkbox(names[k].first, &on)) g_qcCols[which] ^= 1 << k; }
            ImGui::EndPopup();
        }
    }
    ImGui::PopID();
}

void DrawPaymentDialog() {
    if (g_showPaymentDialog && !g_paymentDialogWasOpen) {
        ImGui::OpenPopup("Στοιχεία Πληρωμής");
    }
    g_paymentDialogWasOpen = g_showPaymentDialog;
    if (!g_showPaymentDialog) return;
    ImGui::SetNextWindowSize(ImVec2(560, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal("Στοιχεία Πληρωμής", g_showPaymentDialog, ImGuiWindowFlags_None, []() {
        std::vector<FieldDiff> d; if (!g_paymentDialogIsEdit) return d;
        Payment o = g_app.conn->getPaymentById(g_paymentDialogId);
        char od[16]; std::snprintf(od, sizeof(od), "%04d-%02d-%02d", o.year, o.month, o.day);
        DiffAdd(d, "Ημερομηνία", od, pb_dateStr);
        if (o.user_id != pb_userId) d.push_back({"Πελάτης", g_app.userName(o.user_id), g_app.userName(pb_userId)});
        if (o.service_id != pb_serviceId) d.push_back({"Υπηρεσία", g_app.serviceLabel(o.service_id), g_app.serviceLabel(pb_serviceId)});
        { int na = pb_aptId > 0 ? pb_aptId : ApartmentOnDate(pb_userId, pb_dateStr);
          if (na != o.apartment_id) d.push_back({"Διαμέρισμα", ApartmentName(o.apartment_id), ApartmentName(na)}); }
        double nd = 0.0, np = 0.0; ParseMoney(pb_due.str(), nd); ParseMoney(pb_paid.str(), np);
        char a[32], b[32];
        if (std::fabs(o.amount_due - nd) > 0.004) { std::snprintf(a, sizeof(a), "%.2f", o.amount_due); std::snprintf(b, sizeof(b), "%.2f", nd); d.push_back({"Οφειλή", a, b}); }
        if (!pb_isFuture && std::fabs(o.amount_paid - np) > 0.004) { std::snprintf(a, sizeof(a), "%.2f", o.amount_paid); std::snprintf(b, sizeof(b), "%.2f", np); d.push_back({"Πληρωμένο", a, b}); }
        if ((o.status == "future") != pb_isFuture) d.push_back({"Κατάσταση", o.status == "future" ? "μελλοντική" : "εξοφλημένη", pb_isFuture ? "μελλοντική" : "εξοφλημένη"});
        DiffAdd(d, "Τύπος", o.direction == "out" ? "Πληρωμή" : "Είσπραξη", pb_direction == 1 ? "Πληρωμή" : "Είσπραξη");
        DiffAdd(d, "Σημειώσεις", o.notes, pb_notes.str());
        if (pb_isFuture) DiffAdd(d, "Ημ/νία επίλυσης", o.resolution_date, pb_resolutionDate);
        return d; })) {
        // A new charge is six steps, each a section that starts closed: who (only when the client is not fixed), which service
        // (only when the service is not fixed), how much, how much he pays, our cost (partner, now or at an Εκκαθάριση) and the
        // store products. Filling one opens the next; the ones before stay open. Editing a charge shows every section open.
        const bool isNew = !g_paymentDialogIsEdit;
        if (!isNew) pb_step = 99;
        else pb_direction = 0;      // we do not pay on behalf of clients any more: our payments are costs to partners
        if (!isNew && pb_direction == 1) ImGui::TextColored(kColOut, "Πληρωμή προς συνεργάτη (κόστος)");
        const bool costAllowed = false && isNew && pb_direction == 0;     // (our cost: out of the screen for now; services have no cost, the partner is settled later)
        std::vector<int> secs;
        if (!pb_lockUser) secs.push_back(1);
        if (!pb_lockService) secs.push_back(2);
        const bool offerStep = false && isNew && pb_direction == 0;     // (offers: out of the screen for now; kept in the code and the database)
        secs.push_back(3); if (offerStep) secs.push_back(7); secs.push_back(4);
        if (costAllowed) secs.push_back(5);
        // (6. products: no step any more; a settings button below the steps)
        auto posOf = [&](int k) { for (int i = 0; i < (int)secs.size(); i++) if (secs[i] == k) return i; return 99; };
        auto next = [&](int k) { if (posOf(k) == pb_step) pb_step++; };
        auto section = [&](int k, const char* title, const std::string& summary) -> bool {
            const bool reached = posOf(k) <= pb_step;
            ImGui::PushID(k);
            if (reached && !(pb_autoOpened & (1 << k))) { ImGui::SetNextItemOpen(true, ImGuiCond_Always); pb_autoOpened |= 1 << k; }
            else if (!reached) ImGui::SetNextItemOpen(false, ImGuiCond_Always);
            const std::string label = std::string(title) + (summary.empty() ? "" : "      " + summary) + "###sec";
            ImGui::BeginDisabled(!reached);
            const bool open = ImGui::CollapsingHeader(label.c_str());
            ImGui::EndDisabled();
            ImGui::PopID();
            return open && reached;
        };
        auto nextButton = [&](int k, bool ready) {
            if (posOf(k) != pb_step || posOf(k) + 1 >= (int)secs.size()) return;
            ImGui::BeginDisabled(!ready);
            ImGui::PushID(k); if (ImGui::SmallButton("Επόμενο →")) next(k); ImGui::PopID();
            ImGui::EndDisabled();
        };
        double dueNow = 0.0; const bool dueOk = ParseMoney(pb_due.str(), dueNow) && ToCents(dueNow) >= 0;
        double pbPaidNow = 0.0; ParseMoney(pb_paid.str(), pbPaidNow);
        const bool askReceipt = isNew && !pb_isFuture && pb_direction == 0 && !pb_plan.on && ToCents(pbPaidNow) > 0;

        // The quick row: once who and what are known, one line (who, what, how much, how much now, partner, products); ⚙ for the rest
        if (ImGui::IsWindowAppearing()) { pb_full = false; pb_dueFor = -2; }
        const bool quick = isNew && !pb_full && pb_userId > 0 && pb_serviceId > 0 && !pb_isFuture && !pb_plan.on;
        if (quick) {
            const Service sv = g_app.conn->getServiceById(pb_serviceId);
            if (pb_dueFor != pb_serviceId) { pb_dueFor = pb_serviceId; if (pb_due.str().empty()) { pb_due.set(SuggestedMoney(sv.suggested_price)); pb_paid.set(pb_due.str()); } }
            if (pb_itemsFor != pb_serviceId) { pb_items = g_app.conn->getServiceItems(pb_serviceId); pb_itemsFor = pb_serviceId; }
            if (pb_chargePartnerFor != pb_serviceId) { pb_chargePartnerFor = pb_serviceId; pb_chargePartner = g_app.conn->getServicePartner(pb_serviceId); }
            ImGui::SetWindowSize(ImVec2(std::max(ImGui::GetWindowWidth(), 1080.0f), 0));
            ImGui::TextDisabled("Γρήγορη χρέωση · %s", ShowDate(pb_dateStr).c_str());
            ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - 150);
            if (ImGui::Button("Ρυθμίσεις…", ImVec2(150, 0))) ImGui::OpenPopup("##pbset");
            if (ImGui::BeginPopup("##pbset")) {
                char pl[64]; std::snprintf(pl, sizeof pl, "Προϊόντα αποθήκης (%d)…", (int)pb_items.size());
                if (ImGui::MenuItem(pl)) g_openProducts = true;
                if (ImGui::MenuItem("Χωρίς προϊόντα αυτή τη φορά", nullptr, false, !pb_items.empty())) pb_items.clear();
                ImGui::Separator();
                if (ImGui::MenuItem("Πλήρης φόρμα (ημερομηνία, δόσεις, σημειώσεις)")) { pb_full = true; pb_step = 99; }
                ImGui::EndPopup();
            }
            const double sug = sv.suggested_price;
            if (ImGui::BeginTable("pbquick", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Ποιος", 0, 1.3f); ImGui::TableSetupColumn("Τι", 0, 1.2f); ImGui::TableSetupColumn("Χρεώνουμε", 0, 0.9f);
                ImGui::TableSetupColumn("Πληρώνει τώρα", 0, 0.9f); ImGui::TableSetupColumn("Συνεργάτης", 0, 1.3f); ImGui::TableSetupColumn("Προϊόντα", 0, 1.0f);
                static Cached<QcAttrs> aWho, aWhat, aPartner, aNone; static std::map<int, Cached<QcAttrs>> aItem;
                const QcAttrs& who = aWho.get(std::to_string(pb_userId), [] { return QcClientAttrs(pb_userId); });
                const QcAttrs& what = aWhat.get(std::to_string(pb_serviceId), [&] { return QcServiceAttrs(sv); });
                const QcAttrs& partnerA = aPartner.get(std::to_string(pb_chargePartner), [] { return QcPartnerAttrs(pb_chargePartner); });
                const QcAttrs& itemNames = aNone.get("", [] { return QcItemAttrs(-1); });
                ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
                QcHeader(0, "Ποιος", 0, who); QcHeader(1, "Τι", 1, what); QcHeader(2, "Χρεώνουμε", -1, {}); QcHeader(3, "Πληρώνει τώρα", -1, {});
                QcHeader(4, "Συνεργάτης", 2, partnerA); QcHeader(5, "Προϊόντα", 3, itemNames);
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); CellText(g_app.userName(pb_userId).c_str()); QcShowAttrs(g_qcCols[0], who);
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); CellText(g_app.serviceLabel(pb_serviceId).c_str()); QcShowAttrs(g_qcCols[1], what);
                ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1);
                if (UiInputNumberWithHint("##qdue", "ποσό", pb_due.data, sizeof pb_due.data) && !pb_paidManual) pb_paid.set(pb_due.str());
                if (sug > 0.005) ImGui::TextDisabled("προτ. %s", Eur(sug).c_str());
                ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1);
                if (UiInputNumberWithHint("##qpaid", "ποσό", pb_paid.data, sizeof pb_paid.data)) pb_paidManual = true;
                { double d = 0, pd = 0; ParseMoney(pb_due.str(), d); ParseMoney(pb_paid.str(), pd);
                  if (ToCents(pd) < ToCents(d)) ImGui::TextColored(kColOwed, "χρωστά %s", Eur(MoneySub(d, pd)).c_str()); else ImGui::TextDisabled("εξοφλεί"); }
                ImGui::TableNextColumn();
                PartnerSearchCombo("qpart", pb_chargePartner, ImGui::GetContentRegionAvail().x);
                { const int sp = g_app.conn->getServicePartner(pb_serviceId);
                  if (sp > 0 && sp == pb_chargePartner) ImGui::TextDisabled("ο προτεινόμενος"); else if (sp > 0) ImGui::TextDisabled("προτ. %s", PartnerName(sp).c_str()); }
                if (pb_chargePartner > 0) QcShowAttrs(g_qcCols[2], partnerA);
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding();
                for (auto& it : pb_items) { ImGui::Text("−%s %s", QtyStr(it.qty).c_str(), it.name.c_str());
                    if (g_qcCols[3]) QcShowAttrs(g_qcCols[3], aItem[it.item_id].get("", [&] { return QcItemAttrs(it.item_id); })); }
                if (ImGui::SmallButton(pb_items.empty() ? "+ Προϊόν" : "Αλλαγή")) g_openProducts = true;
                ImGui::EndTable();
            }
            double d = 0, pd = 0;
            const bool okD = ParseMoney(pb_due.str(), d) && ToCents(d) >= 0, okP = ParseMoney(pb_paid.str(), pd) && ToCents(pd) >= 0 && ToCents(pd) <= ToCents(d);
            if (okD && !okP) ImGui::TextColored(kColOut, "Το «Πληρώνει τώρα» δεν μπορεί να ξεπερνά το «Χρεώνουμε».");
            pb_okSec[3] = okD; pb_okSec[4] = okP; pb_step = 99;
            if (askReceipt) pb_okSec[4] = DrawReceiptForm("pbrecq", pb_receipt, pbPaidNow, 1) && pb_okSec[4];
        }
        if (!quick) {
        // 1. who
        if (!pb_lockUser && section(1, "1. Ποιον χρεώνουμε", pb_userId > 0 ? g_app.userName(pb_userId) : std::string())) {
            if (PickClient("pbcli", pb_userId, 330) && pb_userId > 0) next(1);
            nextButton(1, pb_userId > 0);
        }
        if (pb_lockUser) { CellText("Πελάτης:"); ImGui::SameLine(110); CellText(g_app.userName(pb_userId).c_str()); }
        // 2. which service
        if (!pb_lockService && section(2, "2. Ποια υπηρεσία", pb_serviceId > 0 ? g_app.serviceLabel(pb_serviceId) : std::string())) {
            if (PickService("pbsvc", pb_serviceId, 330) && pb_serviceId > 0) {
                if (isNew) { Service s = g_app.conn->getServiceById(pb_serviceId);          // a new charge starts at the catalog price
                             pb_due.set(SuggestedMoney(s.suggested_price)); pb_paid.set(SuggestedMoney(s.suggested_price)); }
                next(2);
            }
            nextButton(2, pb_serviceId > 0);
        }
        if (pb_lockService) { CellText("Υπηρεσία:"); ImGui::SameLine(110); CellText(g_app.serviceLabel(pb_serviceId).c_str()); }
        // 3. how much
        if (section(3, "3. Πόσο χρεώνουμε", dueOk && pb_userId > 0 && pb_serviceId > 0 ? Eur(dueNow) + " · " + ShowDate(pb_dateStr) : std::string())) {
            CellText("Ημερομηνία:");
            DatePicker("paydate", pb_dateStr, ImVec2(0, 1));
            UiInputNumber("Οφειλόμενο ποσό", pb_due.data, sizeof(pb_due.data));
            const bool edited = ImGui::IsItemDeactivatedAfterEdit();
            pb_okSec[3] = MoneyFieldHint(pb_due);
            if (edited && pb_okSec[3]) { if (!pb_paidManual) pb_paid.set(pb_due.str()); next(3); }
            nextButton(3, pb_okSec[3] && pb_userId > 0 && pb_serviceId > 0);
        }
        // 4. the offer
        if (offerStep) {
            static Cached<std::vector<Offer>> oc;
            const auto& offers = oc.get(std::to_string(pb_userId) + "|" + std::to_string(pb_serviceId) + "|" + pb_dateStr,
                                        [&] { return pb_userId > 0 && pb_serviceId > 0 ? g_app.conn->findOffers(pb_userId, pb_serviceId, -1, pb_dateStr) : std::vector<Offer>{}; });
            const bool none = pb_userId > 0 && pb_serviceId > 0 && offers.empty();
            if (none && posOf(7) == pb_step) next(7);          // nothing to choose: the step stays in sight, faded, and is passed
            if (none) { ImGui::BeginDisabled(); ImGui::SetNextItemOpen(false, ImGuiCond_Always); ImGui::CollapsingHeader("4. Προσφορά      καμία διαθέσιμη###secoffer"); ImGui::EndDisabled();
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Καμία προσφορά για αυτόν τον πελάτη και αυτή την υπηρεσία σήμερα: η χρέωση γίνεται στην κανονική τιμή."); }
            else {
                double cur = 0.0; ParseMoney(pb_due.str(), cur);
                const std::string sum = posOf(7) < pb_step ? (pb_offerId > 0 ? "εφαρμόστηκε · " + Eur(cur) : std::string("χωρίς προσφορά")) : std::string();
                if (section(7, "4. Προσφορά", sum)) {
                    double list = pb_offerId > 0 ? pb_offerList : cur;
                    DrawOfferClaim("pboffer", pb_userId, pb_serviceId, -1, pb_dateStr, list, pb_offerId,
                        [&](double d) { pb_offerList = list; pb_due.set(FormatMoney(MoneySub(list, d))); if (!pb_isFuture) pb_paid.set(FormatMoney(MoneySub(list, d))); },
                        [&]() { pb_due.set(FormatMoney(pb_offerList)); if (!pb_isFuture) pb_paid.set(FormatMoney(pb_offerList)); });
                    if (pb_offerId > 0) ImGui::TextColored(kColIn, "Τιμή καταλόγου %s → με την προσφορά %s", Eur(pb_offerList).c_str(), Eur(cur).c_str());
                    if (posOf(7) == pb_step) {
                        ImGui::PushID("ofnext");
                        if (ImGui::SmallButton(pb_offerId > 0 ? "Επόμενο →" : "Χωρίς προσφορά →")) next(7);
                        ImGui::PopID();
                    }
                }
            }
        }
        // 5. how much he pays
        {   std::string sum;
            if (pb_plan.on) sum = std::to_string(pb_plan.count) + " δόσεις";
            else if (pb_isFuture) sum = "μελλοντική";
            else if (dueOk) sum = ToCents(pbPaidNow) >= ToCents(dueNow) ? "εξοφλεί " + Eur(pbPaidNow) : "πληρώνει " + Eur(pbPaidNow) + " · οφείλει " + Eur(MoneySub(dueNow, pbPaidNow));
            if (section(4, offerStep ? "5. Πόσο πληρώνει τώρα" : "4. Πόσο πληρώνει τώρα", posOf(4) < pb_step ? sum : std::string())) {
                bool ok4 = true;
                const bool planAllowed = isNew && pb_direction == 0;
                if (!planAllowed) pb_plan.on = false;
                if (planAllowed) ok4 = DrawPlanForm("pbplan", pb_plan, dueNow, pb_dateStr) && ok4;
                if (pb_plan.on) pb_isFuture = false;
                if (!pb_plan.on && !isNew && pb_isFuture) ImGui::Checkbox("Μελλοντική πληρωμή", &pb_isFuture);   // new scheduled bills: only Συμβάσεις
                bool edited = false;
                if (pb_isFuture) {
                    ImGui::TextDisabled("Δεν έχει πληρωθεί ακόμα -- δεν προσμετράται σε κανένα σύνολο μέχρι να επιλυθεί.");
                    CellText("Ημ/νία επίλυσης:");
                    DatePicker("resdate", pb_resolutionDate, ImVec2(0, 1), /*futureOnly=*/true);
                    ImGui::TextDisabled("Πότε αναμένεται αυτή η μελλοντική πληρωμή να γίνει πραγματική.");
                } else if (!pb_plan.on) {
                    if (UiInputNumber("Πληρωμένο ποσό", pb_paid.data, sizeof(pb_paid.data))) pb_paidManual = true;
                    edited = ImGui::IsItemDeactivatedAfterEdit();
                    ok4 = MoneyFieldHint(pb_paid) && ok4;
                    double pd = 0.0;
                    if (ParseMoney(pb_paid.str(), pd) && dueOk && ToCents(pd) > ToCents(dueNow)) { ok4 = false; ImGui::TextColored(kColOut, "Το πληρωμένο ποσό δεν μπορεί να ξεπερνά το οφειλόμενο."); }
                    else if (dueOk && ToCents(pd) < ToCents(dueNow)) ImGui::TextColored(kColOwed, "Οφειλές: %s", Eur(MoneySub(dueNow, pd)).c_str());
                }
                UiInputTextMultiline("Σημειώσεις/Σχόλιο", pb_notes.data, sizeof(pb_notes.data), ImVec2(0, 60));
                // Receipt: asked for money coming in now; future payments get theirs when resolved
                if (pb_plan.on) {
                    ok4 = DrawPlanReceipt("pbplanrec", pb_plan, pb_receipt, FromCents(PlanAmounts(dueNow, pb_plan.count)[0])) && ok4;
                } else if (askReceipt) {
                    ok4 = DrawReceiptForm("pbrec", pb_receipt, pbPaidNow, 1) && ok4;
                } else if (kReceipts && isNew && !pb_isFuture && pb_direction == 0) {
                    ImGui::Spacing(); ImGui::TextDisabled("Δεν πληρώθηκε τίποτα τώρα: η απόδειξη κόβεται όταν πληρώσει (Είσπραξη).");
                } else if (kReceipts && !isNew) {
                    int rid = g_app.conn->getReceiptIdForPayment(g_paymentDialogId);
                    Receipt rc = rid > 0 ? g_app.conn->getReceiptById(rid) : Receipt{};
                    ImGui::Spacing();
                    if (rc.id > 0) ImGui::TextColored(rc.status == "issued" ? ImVec4(0.55f, 0.80f, 0.55f, 1) : ImVec4(0.6f, 0.6f, 0.6f, 1),
                                                      "Απόδειξη %s-%06d · %s · %s%s", SeriesLabel(rc.series).c_str(), rc.number, ReceiptMethodName(rc.method).c_str(),
                                                      ShowDate(rc.issue_date).c_str(), rc.status == "void" ? " · ΑΚΥΡΩΜΕΝΗ" : "  (τα ποσά είναι κλειδωμένα)");
                    if (rc.id > 0) { ImGui::SameLine(); if (ImGui::SmallButton("Άνοιγμα")) OpenReceiptView(rc.id); }
                    else ImGui::TextDisabled("Χωρίς απόδειξη.");
                }
                pb_okSec[4] = ok4;
                if (edited && ok4) next(4);
                nextButton(4, ok4);
            }
        }
        }   // (the steps: when the quick row is not shown)
        // 5. our cost: to which partner, paid now or at an Εκκαθάριση
        if (costAllowed) {
            if (pb_costSvc != pb_serviceId) {
                pb_costSvc = pb_serviceId;
                double c = pb_serviceId > 0 ? g_app.conn->getServiceCost(pb_serviceId) : 0.0;
                pb_cost.set(c > 0.005 ? FormatMoney(c) : "");
                double sp = -1, sv = 24;      // the service's suggested split for «χωρίς κόστος τώρα»
                if (pb_serviceId > 0 && g_app.conn->getServiceSplit(pb_serviceId, sp, sv)) { pb_setPct.set(FormatPct(sp)); pb_setVat.set(FormatPct(sv)); }
            }
            double cst0 = 0.0; ParseMoney(pb_cost.str(), cst0);
            std::string sum = pb_costMode == 1 ? "Εκκαθάριση με " + PartnerName(pb_setPartner)
                            : cst0 > 0.005 ? Eur(cst0) + (pb_partner > 0 ? " · " + PartnerName(pb_partner) : std::string()) : std::string("χωρίς κόστος");
            if (section(5, offerStep ? "6. Το κόστος μας" : "5. Το κόστος μας", posOf(5) < pb_step ? sum : std::string())) {
                bool ok5 = true;
                ImGui::RadioButton("Κόστος τώρα##cm0", &pb_costMode, 0); ImGui::SameLine();
                ImGui::BeginDisabled(pb_plan.on);
                ImGui::RadioButton("Χωρίς κόστος τώρα → Εκκαθάριση με συνεργάτη##cm1", &pb_costMode, 1);
                ImGui::EndDisabled();
                if (pb_plan.on) { if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Για χρέωση σε δόσεις: σε επόμενη έκδοση."); pb_costMode = 0; }
                if (pb_costMode == 1) {
                    ok5 = DrawSettleTermsForm("pbset", pb_setPartner, pb_setPct, pb_setVat, pb_setCosts, dueNow) && ok5;
                } else {
                    UiInputNumber("Κόστος για εμάς", pb_cost.data, sizeof(pb_cost.data));
                    double cst = 0.0;
                    bool costBlank = pb_cost.str().find_first_not_of(" ") == std::string::npos;
                    if (!costBlank) ok5 = MoneyFieldHint(pb_cost) && ok5;
                    if (!costBlank) ParseMoney(pb_cost.str(), cst);
                    ImGui::SameLine(); ImGui::TextDisabled("(προτεινόμενο· αλλάζει)");
                    if (cst > 0.005) {
                        ImGui::AlignTextToFramePadding(); CellText("Σε ποιον συνεργάτη:"); ImGui::SameLine(); { bool none = false; PickPartner("pbpart", pb_partner, 300, &none); if (none) pb_cost.set(""); }
                        if (!pb_costPaidManual) pb_costPaid.set(FormatMoney(cst));
                        ImGui::AlignTextToFramePadding(); CellText("Πώς εξοφλείται:");
                        ImGui::SameLine(); if (ImGui::RadioButton("Τώρα, όλο##cpall", !pb_costPaidManual)) { pb_costPaidManual = false; }
                        ImGui::SameLine(); if (ImGui::RadioButton("Μέρος τώρα / αργότερα##cplater", pb_costPaidManual)) { if (!pb_costPaidManual) pb_costPaid.set("0"); pb_costPaidManual = true; }
                        if (pb_costPaidManual) UiInputNumber("Πληρωμές από το κόστος τώρα", pb_costPaid.data, sizeof(pb_costPaid.data));
                        double cp = 0.0; bool cpOk = MoneyFieldHint(pb_costPaid) && ParseMoney(pb_costPaid.str(), cp) && ToCents(cp) <= ToCents(cst);
                        if (!cpOk) { ok5 = false; ImGui::TextColored(kColOut, "Το πληρωμένο κόστος δεν μπορεί να ξεπερνά το κόστος."); }
                        else if (ToCents(cp) < ToCents(cst)) ImGui::TextColored(kColWeOwe, "Οφείλουμε αργότερα: %s", Eur(MoneySub(cst, cp)).c_str());
                        ImGui::TextColored(dueNow - cst >= 0 ? kColIn : kColOut, "Κέρδος από τη χρέωση: %s", Eur(MoneySub(dueNow, cst)).c_str());
                        if (kReceipts && !pb_plan.on && cpOk && ToCents(cp) > 0) {      // what the partner gave us for it: registered together with the payment
                            static const char* kDoc[3] = { "Χωρίς παραστατικό", "Τιμολόγιο", "Απόδειξη" };
                            ImGui::SetNextItemWidth(220); ImGui::Combo("Παραστατικό συνεργάτη", &pb_docType, kDoc, 3);
                            if (pb_docType > 0) {
                                ImGui::SetNextItemWidth(200); UiInputTextWithHint("##pbdocno", "Αριθμός παραστατικού", pb_docNo.data, sizeof(pb_docNo.data));
                                ImGui::SameLine(); ImGui::AlignTextToFramePadding(); CellText("Ημ/νία:"); ImGui::SameLine(); DatePicker("pbdocdate", pb_docDate, ImVec2(0, 1));
                                ImGui::SetNextItemWidth(200); ImGui::Combo("Τρόπος πληρωμής", &pb_docMethod, kReceiptMethodNames, IM_ARRAYSIZE(kReceiptMethodNames));
                                if (pb_docNo.str().find_first_not_of(" ") == std::string::npos) { ok5 = false; ImGui::TextColored(kColOut, "Δώστε τον αριθμό του παραστατικού (ή επιλέξτε «Χωρίς παραστατικό»)."); }
                            }
                        } else pb_docType = 0;
                    }
                }
                pb_okSec[5] = ok5;
                nextButton(5, ok5);
            }
        }
        // 6. the store products this job used (old step, unused: the button below)
        if (false && isNew && section(6, offerStep ? "7. Προϊόντα (αν χρησιμοποιήθηκαν)" : "6. Προϊόντα (αν χρησιμοποιήθηκαν)", posOf(6) <= pb_step && !pb_items.empty() ? std::to_string(pb_items.size()) + " προϊόντα" : std::string())) {
            if (pb_serviceId > 0) {
                if (pb_itemsFor != pb_serviceId) { pb_items = g_app.conn->getServiceItems(pb_serviceId); pb_itemsFor = pb_serviceId; }
                DrawItemQtyList(pb_items, true);
                { DataConn::ServiceItem add; if (PickStoreItem("chargeitem", add)) { bool has = false; for (auto& x : pb_items) has |= x.item_id == add.item_id; if (!has) pb_items.push_back(add); } }
                ImGui::TextDisabled("Δεν προστίθενται στην τιμή: βγαίνουν μόνο από το απόθεμα.");
            } else ImGui::TextDisabled("Διαλέξτε πρώτα υπηρεσία.");
        }
        if (isNew && pb_serviceId > 0 && pb_itemsFor != pb_serviceId) { pb_items = g_app.conn->getServiceItems(pb_serviceId); pb_itemsFor = pb_serviceId; }
        bool amountsOk = pb_userId > 0 && pb_serviceId > 0 && pb_okSec[3] && pb_okSec[4] && (!costAllowed || pb_okSec[5]);
        const int lastNeeded = (int)secs.size() - 1;
        if (isNew && pb_serviceId > 0) {      // the service's partner, and its products: what will come out of the store by default
            if (pb_chargePartnerFor != pb_serviceId) { pb_chargePartnerFor = pb_serviceId; pb_chargePartner = g_app.conn->getServicePartner(pb_serviceId); }   // starts from the service's suggested one
            if (!quick) {
            ImGui::Spacing(); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Συνεργάτης"); ImGui::SameLine();
            PartnerSearchCombo("pbchargepartner", pb_chargePartner, 280);
            // (the old picker)  { bool none = false; PickPartner("pbchargepartner", pb_chargePartner, 280, &none); if (none) pb_chargePartner = -1; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ποιος έκανε τη δουλειά. Μόνο σημείωση: δεν του χρωστάμε τίποτα από τη χρέωση.");
            ImGui::Spacing();
            char pl[64]; std::snprintf(pl, sizeof pl, "Ρυθμίσεις προϊόντων (%d)…", (int)pb_items.size());
            if (ImGui::Button(pl)) ImGui::OpenPopup("Προϊόντα χρέωσης");
            for (auto& x : pb_items) { ImGui::SameLine(); ImGui::TextDisabled("−%s %s", QtyStr(x.qty).c_str(), x.name.c_str()); }
            }
            if (g_openProducts) { g_openProducts = false; ImGui::OpenPopup("Προϊόντα χρέωσης"); }
            if (BeginModalFit("Προϊόντα χρέωσης", nullptr, ImGuiWindowFlags_None)) {
                ImGui::TextDisabled("Από προεπιλογή αφαιρούνται αυτά από την αποθήκη. Αλλάξτε ποσότητες ή προσθέστε άλλα· δεν αλλάζουν την τιμή.");
                DrawItemQtyList(pb_items, true);
                if (!pb_items.empty() && ImGui::SmallButton("Χωρίς προϊόντα")) pb_items.clear();
                { DataConn::ServiceItem add; if (PickStoreItem("chargeitem2", add)) { bool has = false; for (auto& x : pb_items) has |= x.item_id == add.item_id; if (!has) pb_items.push_back(add); } }
                if (ImGui::Button("OK", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }
        const bool allReached = pb_step >= lastNeeded;
        if (isNew && !allReached) { ImGui::Spacing(); ImGui::TextDisabled("Συμπληρώστε τα βήματα με τη σειρά: το επόμενο ανοίγει όταν ολοκληρωθεί το προηγούμενο."); }
        amountsOk = amountsOk && allReached;
        std::vector<std::string> shortOf;                 // not enough in the store: said, never refused
        if (isNew && pb_serviceId > 0 && pb_direction == 0) { std::map<int, double> need; for (auto& x : pb_items) need[x.item_id] += x.qty; shortOf = StockShort(need); }
        for (auto& w : shortOf) ImGui::TextColored(kColOwed, "%s", w.c_str());
        ImGui::Spacing();
        ImGui::BeginDisabled(!amountsOk);
        if (FormButton("Αποθήκευση", ImVec2(150, 0)) && amountsOk) {
            const std::vector<DataConn::ServiceItem> used = (g_paymentDialogIsEdit || pb_direction != 0) ? std::vector<DataConn::ServiceItem>{} : pb_items;
            const std::string useDate = pb_dateStr;
            Payment np;
            np.user_id = pb_userId; np.service_id = pb_serviceId;
                        int iy = 0, im = 0, id = 0;
            std::sscanf(pb_dateStr.c_str(), "%d-%d-%d", &iy, &im, &id);
            np.year = iy; np.month = im; np.day = id;
            if (pb_isFuture) {
                ParseMoney(pb_due.str(), np.amount_due); np.amount_paid = 0.0;
                np.balance = np.amount_due;
                np.status = "future";
                np.direction = pb_direction == 1 ? "out" : "in";
            } else {
                ParseMoney(pb_due.str(), np.amount_due); ParseMoney(pb_paid.str(), np.amount_paid);
                np.balance = MoneySub(np.amount_due, np.amount_paid);
                np.status = "paid"; // resolved immediately -- same status value the Resolve flow uses
                np.direction = pb_direction == 1 ? "out" : "in";
            }
            np.notes = pb_notes.str();
            if (!g_paymentDialogIsEdit) np.partner_id = pb_chargePartner;          // the partner it names (a tag)
            if (pb_offerId > 0 && !g_paymentDialogIsEdit) { np.offer_id = pb_offerId; np.list_price = pb_offerList; }
            np.resolution_date = np.status == "future" ? pb_resolutionDate : "";
            np.apartment_id = g_paymentDialogIsEdit ? -1 : 0;      // a charge to a client has nothing to do with an apartment (0 = none); only joint shares carry one
            double costAmt = 0.0;
            const bool settleLater = costAllowed && pb_costMode == 1;
            if (costAllowed && !settleLater && pb_cost.str().find_first_not_of(" ") != std::string::npos) ParseMoney(pb_cost.str(), costAmt);
            const DataConn::SettleTerms terms = settleLater ? SettleTermsFromForm(-1, pb_setPartner, pb_setPct, pb_setVat, pb_setCosts) : DataConn::SettleTerms{};
            Payment co = np;     // our cost: a paid-out line of the same client and service
            double costPaidAmt = costAmt; if (costAmt > 0.005 && pb_costPaid.str().find_first_not_of(" ") != std::string::npos) ParseMoney(pb_costPaid.str(), costPaidAmt);
            co.direction = "out"; co.amount_due = costAmt; co.amount_paid = costPaidAmt; co.balance = MoneySub(costAmt, costPaidAmt); co.status = ToCents(costPaidAmt) >= ToCents(costAmt) ? "paid" : "pending";
            co.offer_id = -1; co.list_price = 0.0; co.resolution_date.clear(); co.notes = "Κόστος: " + g_app.serviceLabel(np.service_id);
            co.partner_id = pb_partner;
            // with a document: the cost line is created open, and the payment is registered WITH the document right after
            const bool withDoc = !g_paymentDialogIsEdit && !pb_plan.on && pb_docType > 0 && costAmt > 0.005 && costPaidAmt > 0.005;
            if (withDoc) { co.amount_paid = 0.0; co.balance = costAmt; co.status = "pending"; }
            const std::string docType = pb_docType == 1 ? "invoice" : "receipt", docNo = pb_docNo.str(), docDate = pb_docDate, docMethod = kReceiptMethodCodes[pb_docMethod];
            if (g_paymentDialogIsEdit) {
                Payment old = g_app.conn->getPaymentById(g_paymentDialogId);
                np.resolved_at = old.resolved_at; // editing via the normal dialog never touches resolved_at
                std::vector<FieldDiff> diffs = {
                    {"Ποσό οφειλής", FormatMoney(old.amount_due), FormatMoney(np.amount_due)},
                    {"Πληρωμένο", FormatMoney(old.amount_paid), FormatMoney(np.amount_paid)},
                    {"Κατάσταση", old.status, np.status},
                };
                int id = g_paymentDialogId;
                RequestConfirm("Επεξεργασία πληρωμής", diffs, [id, np]() { g_app.conn->editPayment(id, np); });
            } else if (pb_plan.on) {
                PlanForm pf = pb_plan;
                std::string label = g_app.serviceLabel(np.service_id);
                auto lines = BuildPlanLines(np.user_id, {{np.service_id, np.amount_due}}, pf, pb_dateStr, np.notes, np.apartment_id);
                if (np.offer_id > 0 && !lines.empty()) {   // the discount is recorded once, on the 1st installment
                    lines[0].offer_id = np.offer_id; lines[0].list_price = lines[0].amount_due + MoneySub(np.list_price, np.amount_due);
                }
                Receipt rc = ReceiptFromForm(pb_receipt, np.user_id);
                bool withReceipt = pf.firstNow && (pf.mode == 0 || pb_receipt.issue);
                std::vector<FieldDiff> diffs = { {"Πελάτης", "-", g_app.userName(np.user_id)}, {"Υπηρεσία", "-", label},
                    {"Δόσεις", "-", std::to_string(pf.count) + (pf.every == 0 ? " μηνιαίες" : " εβδομαδιαίες") + " · " + Eur(np.amount_due)},
                    {"Απόδειξη", "-", pf.mode == 0 ? "μία, με την τελευταία δόση" : "σε κάθε δόση"} };
                if (costAmt > 0.005) diffs.push_back({"Κόστος για εμάς", "-", Eur(costAmt) + " (πληρωμές " + Eur(costPaidAmt) + ")"});
                for (auto& w : shortOf) diffs.push_back({"Προσοχή", "-", w});
                RequestConfirm("Χρέωση σε δόσεις", diffs, [lines, label, pf, rc, withReceipt, co, costAmt, used, useDate]() {
                    const int plan = g_app.conn->addInstallmentPlan(lines, label, pf.count, pf.every == 0 ? "month" : "week",
                                                   pf.mode == 0 ? "end" : "each", withReceipt ? &rc : nullptr);
                    if (plan > 0 && !used.empty()) g_app.conn->logStoreUse(g_app.conn->planFirstCharge(plan), used, useDate);      // its products, on its first instalment
                    if (costAmt > 0.005) g_app.conn->addPaymentsWithReceipt({co}, "", nullptr);
                });
            } else {
                std::vector<FieldDiff> diffs = { {"Χρήστης", "-", g_app.userName(np.user_id)}, {"Ποσό", "-", FormatMoney(np.amount_due)} };
                bool withReceipt = askReceipt && pb_receipt.issue;
                Receipt rc = ReceiptFromForm(pb_receipt, np.user_id);
                if (askReceipt) diffs.push_back({"Απόδειξη", "-", ReceiptSummary(pb_receipt)});
                if (costAmt > 0.005) diffs.push_back({"Κόστος για εμάς", "-", Eur(costAmt) + " (πληρωμές " + Eur(costPaidAmt) + ")"});
                diffs.push_back({"Εισπράξεις ήδη", "-", Eur(np.amount_paid) + " · οφειλές " + Eur(np.balance)});
                if (withDoc) diffs.push_back({"Παραστατικό συνεργάτη", "-", std::string(docType == "invoice" ? "Τιμολόγιο " : "Απόδειξη ") + docNo});
                if (settleLater) diffs.push_back({"Κόστος", "-", "χωρίς κόστος τώρα · εκκαθάριση με " + PartnerName(terms.partner_id) + " (" + FormatPct(terms.partner_pct) + "%, ΦΠΑ " + FormatPct(terms.vat_rate) + "%)"});
                for (auto& w : shortOf) diffs.push_back({"Προσοχή", "-", w});
                // charge + our cost + receipt in one transaction: all saved or none
                RequestConfirm("Νέα πληρωμή", diffs, [np, withReceipt, rc, co, costAmt, withDoc, costPaidAmt, docType, docNo, docDate, docMethod, used, useDate, settleLater, terms]() {
                    std::vector<Payment> lines = { np };
                    if (costAmt > 0.005) lines.push_back(co);
                    int first = g_app.conn->addPaymentsWithReceipt(lines, np.notes.empty() ? g_app.serviceLabel(np.service_id) : np.notes, withReceipt ? &rc : nullptr);
                    if (first > 0 && settleLater) { DataConn::SettleTerms t = terms; t.charge_id = first; g_app.conn->setSettleTerms(t); }
                    if (first > 0 && !used.empty()) g_app.conn->logStoreUse(first, used, useDate);
                    if (first > 0 && withDoc) {      // the cost line is the one right after the charge
                        if (g_app.conn->getPaymentById(first + 1).direction == "out") g_app.conn->payOutWithDoc(first + 1, costPaidAmt, docDate, docMethod, docType, docNo, docDate, "");
                    }
                });
            }
            g_showPaymentDialog = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_showPaymentDialog = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------------------
// PACKAGE CHARGE: "charging a package" is only a shortcut that expands into
// ordinary, standalone payments -- ONE per component service, for ONE client,
// amount = that service's suggested price. Nothing links the resulting rows to the
// package afterwards (a note records the package name); each is a normal
// per-client, per-service payment. Components the client doesn't have yet are linked
// to the client's roster (buying a service never makes it a shared/joint service).
// The dialog has a checkbox per component so only the ticked ones are charged.
// ---------------------------------------------------------------------------
static bool g_showPkgChargeDialog = false, g_pkgChargeWasOpen = false;
static int pc_userId = -1, pc_pkgId = -1, pc_direction = 0, pc_checkedFor = -2;
static bool pc_isFuture = false;
static std::string pc_dateStr, pc_resolutionDate;
static std::vector<char> pc_checked;   // one checkbox per component of the selected package
static int pc_partner = -1;           // the business partner all this package's costs were paid to
static std::vector<TextBuf> pc_cost;   // what each component costs us (starts at the service's own cost)
static std::vector<TextBuf> pc_price;  // what each component is charged for (starts at the service's price)
static std::vector<std::vector<int>> pc_units;   // per service: the package's partner of each copy
static std::vector<char> pc_settle; static std::vector<double> pc_spct, pc_svat;   // per service: «Εκκαθάριση αργότερα» (from the package) with his % and the ΦΠΑ
static std::vector<int> pc_cpart; static std::vector<TextBuf> pc_cpaid; static std::vector<char> pc_cpaidManual;   // per service: the partner we pay its cost to, and how much of it is paid now
static TextBuf pc_paidNow, pc_costPaid; static bool pc_paidManual = false, pc_costPaidManual = false;   // what the client already paid / what we already paid of our cost
static bool pc_lockUser = false, pc_lockPkg = true;
static int pc_offerId = -1; static double pc_offerDisc = 0.0;
static PlanForm pc_plan;

void OpenContractForPackage(int pkgId);
void OpenPackageCharge(int pkgId) {
    OpenContractForPackage(pkgId); return;      // packages are never charged any more: a contract is made for them
    g_showPkgChargeDialog = true;
    pc_userId = -1; pc_lockUser = false; pc_lockPkg = pkgId > 0; pc_plan = PlanForm{}; pc_offerId = -1; pc_offerDisc = 0.0;
    pc_pkgId = pkgId; pc_checkedFor = -2; pc_partner = -1; pc_paidManual = pc_costPaidManual = false;
    pc_dateStr = CurrentDateString(); pc_resolutionDate.clear();
    pc_receipt = ReceiptForm{};
    pc_direction = 0; pc_isFuture = false;
}

// Charge a single catalog service to a client (opens the normal payment dialog with
// the service and its suggested price pre-filled). Used from the Υπηρεσίες tab.
void OpenChargeService(int serviceId) {
    OpenAddPayment();
    pb_serviceId = serviceId;
    pb_lockService = true;   // opened from this specific service -- locked
    Service s = g_app.conn->getServiceById(serviceId);
    pb_due.set(SuggestedMoney(s.suggested_price));
    pb_paid.set(SuggestedMoney(s.suggested_price));
}

void DrawPackageChargeDialog() {
    if (g_showPkgChargeDialog && !g_pkgChargeWasOpen) ImGui::OpenPopup("Χρέωση Πακέτου");
    g_pkgChargeWasOpen = g_showPkgChargeDialog;
    if (!g_showPkgChargeDialog) return;
    ImGui::SetNextWindowSize(ImVec2(540, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal("Χρέωση Πακέτου", g_showPkgChargeDialog, ImGuiWindowFlags_None)) {
        // The package is fixed by whichever "Χρέωση πακέτου" button opened this
        // dialog -- shown as locked text, not a combo, so only the component
        // services below are selectable. There is no way to bill a different
        // package from here without closing and clicking another package's
        // button, which keeps the action unambiguous.
        std::string pkgName = "(άγνωστο πακέτο)";
        if (pc_pkgId > 0) pkgName = g_app.conn->getPackageLabel(pc_pkgId);
        CellText("Πακέτο:"); ImGui::SameLine(110);
        if (pc_lockPkg) CellText(pkgName.c_str());
        else PickPackage("pcpkg", pc_pkgId, 360);
        CellText("Πελάτης:"); ImGui::SameLine(110);
        if (pc_lockUser) CellText(g_app.userName(pc_userId).c_str());
        else PickClient("pccli", pc_userId, 360);
        CellText("Ημερομηνία:");
        DatePicker("pkgdate", pc_dateStr, ImVec2(0, 1));
        pc_direction = 0;       // we do not pay on behalf of clients any more
        if (pc_isFuture) {
            CellText("Ημ/νία επίλυσης:");
            DatePicker("pkgres", pc_resolutionDate, ImVec2(0, 1), /*futureOnly=*/true);
            if (pc_resolutionDate.empty()) ImGui::TextColored(kColOwed, "Διαλέξτε ημερομηνία επίλυσης (από σήμερα και μετά) για να συνεχίσετε.");
        }

        // Components, each with a checkbox: tick exactly the services to charge.
        // Shared (joint) services start unticked: their price is a building total.
        auto comps = g_app.conn->getMasterServiceComponents(pc_pkgId);
        std::set<int> jointIds;
        for (auto& j : g_app.jointServices) jointIds.insert(j.service.id);
        if (pc_checkedFor != pc_pkgId || pc_checked.size() != comps.size()) {
            pc_checked.assign(comps.size(), 0);
            for (size_t i = 0; i < comps.size(); i++)
                pc_checked[i] = !jointIds.count(comps[i].id) ? 1 : 0;       // a service without a suggested price is ticked too: its price is typed here
            pc_cost.assign(comps.size(), TextBuf{}); pc_price.assign(comps.size(), TextBuf{});
            pc_cpart.assign(comps.size(), -1); pc_cpaid.assign(comps.size(), TextBuf{}); pc_cpaidManual.assign(comps.size(), 0);
            {   // the package says who does each copy: the first one fills the partner; different ones split the cost per copy
                auto pp = g_app.conn->getPackagePartners(pc_pkgId);
                pc_units.assign(comps.size(), {});
                for (size_t i = 0; i < comps.size(); i++) { auto it = pp.find(comps[i].id); if (it == pp.end()) continue;
                    pc_units[i] = it->second; pc_units[i].resize(std::max(1, comps[i].qty), -1);
                    for (int x : pc_units[i]) if (x > 0) { pc_cpart[i] = x; break; } }
                for (size_t i = 0; i < comps.size(); i++) if (pc_cpart[i] <= 0) pc_cpart[i] = g_app.conn->getServicePartner(comps[i].id);   // the service's suggested partner
            }
            for (size_t i = 0; i < comps.size(); i++) pc_price[i].set(comps[i].suggested_price > 0.005 ? FormatMoney(comps[i].suggested_price) : std::string());
            for (size_t i = 0; i < comps.size(); i++) {
                double c = g_app.conn->getServiceCost(comps[i].id) * comps[i].qty;
                pc_cost[i].set(c > 0.005 ? FormatMoney(c) : "");
            }
            {   // the package remembers how each partner gets paid: its cost and whether it is paid now, or an Εκκαθάριση later
                auto po = g_app.conn->getPackagePayouts(pc_pkgId);
                pc_settle.assign(comps.size(), 0); pc_spct.assign(comps.size(), 0.0); pc_svat.assign(comps.size(), 24.0);
                for (size_t i = 0; i < comps.size(); i++) { auto it = po.find(comps[i].id); if (it == po.end()) continue;
                    if (it->second.mode == "settle") { pc_settle[i] = 1; pc_spct[i] = std::max(0.0, it->second.pct); pc_svat[i] = it->second.vat; pc_cost[i].set(""); }
                    else { if (it->second.cost >= 0) pc_cost[i].set(it->second.cost > 0.005 ? FormatMoney(it->second.cost) : std::string());
                           if (!it->second.payNow) { pc_cpaid[i].set("0"); pc_cpaidManual[i] = 1; } } }
            }
            pc_checkedFor = pc_pkgId;
        }
        ImGui::Separator();
        SectionTitle("1. Τι χρεώνουμε (μία πληρωμή για κάθε υπηρεσία του πακέτου)");
        ImGui::TextDisabled("Επιλέξτε ποιες υπηρεσίες χρεώνονται, με τιμή και κόστος για εμάς (προτεινόμενα· αλλάζουν):");
        std::vector<Service> charge;
        std::vector<double> chargeCost, chargePrice, chargeCostPaid; std::vector<int> chargePartner; std::vector<std::vector<int>> chargeUnits; std::vector<DataConn::SettleTerms> chargeSettle;
        double total = 0.0, costTotal = 0.0;
        bool costsOk = true, pricesOk = true, costPaidOk = true; double costPaidTotal = 0.0;
        for (size_t i = 0; i < comps.size(); i++) {
            auto& s = comps[i];
            bool on = pc_checked[i] != 0;
            ImGui::PushID((int)i);
            std::string lbl = s.label + (jointIds.count(s.id) ? "  (κοινόχρηστη)" : "");
            if (ImGui::Checkbox(lbl.c_str(), &on)) pc_checked[i] = on ? 1 : 0;
            double cst = 0.0, prc = s.suggested_price;
            if (pc_checked[i]) {
                ImGui::SameLine(300); ImGui::SetNextItemWidth(90);
                UiInputNumberWithHint("##pcprice", "τιμή", pc_price[i].data, sizeof(pc_price[i].data));
                if (!ParseMoney(pc_price[i].str(), prc) || prc < 0) { pricesOk = false; prc = 0.0; }
            }
            const bool settleRow = pc_checked[i] && i < pc_settle.size() && pc_settle[i] && !pc_plan.on;
            if (settleRow) {
                ImGui::SameLine(0, 10);
                ImGui::TextColored(ImVec4(0.75f, 0.65f, 1.0f, 1), "Εκκαθάριση αργότερα με %s · %.1f%% · ΦΠΑ %.0f%%", pc_cpart[i] > 0 ? PartnerName(pc_cpart[i]).c_str() : "—", pc_spct[i], pc_svat[i]);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Από το πακέτο: χωρίς κόστος τώρα· του χρωστάμε όταν πληρώσει ο πελάτης, με την εκκαθάριση.");
                ImGui::SameLine(); if (ImGui::SmallButton("κόστος τώρα")) { pc_settle[i] = 0; double c = g_app.conn->getServiceCost(s.id) * s.qty; pc_cost[i].set(c > 0.005 ? FormatMoney(c) : ""); }
            } else if (false && pc_checked[i] && pc_direction == 0) {      // (our cost: out of the screen for now)
                ImGui::SameLine(0, 10); ImGui::SetNextItemWidth(90);
                UiInputNumberWithHint("##pccost", "κόστος", pc_cost[i].data, sizeof(pc_cost[i].data));
                if (pc_cost[i].str().find_first_not_of(" ") != std::string::npos && !ParseMoney(pc_cost[i].str(), cst)) { costsOk = false; cst = 0.0; }
            }
            if (!kWeOwePartners && pc_checked[i]) {     // the partner this line names (a tag only: we owe him nothing from the charge)
                ImGui::Indent(24); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("Συνεργάτης"); ImGui::SameLine();
                { bool none = false; PickPartner("pcrowtag", pc_cpart[i], 260, &none); if (none) pc_cpart[i] = -1; }
                ImGui::Unindent(24);
            }
            double cpd = 0.0;
            if (pc_checked[i] && cst > 0.005) {       // our cost of this service: which partner, how much paid now (the rest we owe)
                if (!pc_cpaidManual[i]) pc_cpaid[i].set(FormatMoney(cst));
                ImGui::Indent(24);
                ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("κόστος %s προς", Eur(cst).c_str()); ImGui::SameLine();
                std::set<int> who; if (i < pc_units.size()) for (int x : pc_units[i]) if (x > 0) who.insert(x);
                if (who.size() > 1) {      // different partners per copy: the cost is split evenly between the copies
                    std::string names; for (int k = 0; k < (int)pc_units[i].size(); k++) names += (k ? " · " : "") + std::to_string(k + 1) + ": " + (pc_units[i][k] > 0 ? g_app.conn->getPartner(pc_units[i][k]).name : std::string("—"));
                    CellText(names.c_str());
                } else { bool none = false; PickPartner("pcrowpart", pc_cpart[i], 260, &none); if (none) pc_cost[i].set(""); }
                ImGui::SameLine(0, 10); ImGui::SetNextItemWidth(90);
                if (UiInputTextWithHint("##pccpaid", "πληρωμή τώρα", pc_cpaid[i].data, sizeof(pc_cpaid[i].data))) pc_cpaidManual[i] = 1;
                if (!ParseMoney(pc_cpaid[i].str(), cpd) || ToCents(cpd) < 0 || ToCents(cpd) > ToCents(cst)) { costPaidOk = false; cpd = 0.0; }
                else if (ToCents(cpd) < ToCents(cst)) { ImGui::SameLine(); ImGui::TextColored(kColWeOwe, "οφειλή %s", Eur(MoneySub(cst, cpd)).c_str()); }
                ImGui::Unindent(24);
            }
            ImGui::PopID();
            if (pc_checked[i]) chargeSettle.push_back(settleRow && pc_cpart[i] > 0 ? DataConn::SettleTerms{ -1, pc_cpart[i], pc_spct[i], pc_svat[i], {} } : DataConn::SettleTerms{});
            if (pc_checked[i]) { charge.push_back(s); chargeCost.push_back(cst); chargePrice.push_back(prc); chargeCostPaid.push_back(cpd); chargePartner.push_back(pc_cpart[i]); chargeUnits.push_back(i < pc_units.size() ? pc_units[i] : std::vector<int>{}); total += prc; costTotal += cst; costPaidTotal += cpd; }
        }
        if (ImGui::SmallButton("Όλες")) std::fill(pc_checked.begin(), pc_checked.end(), 1);
        ImGui::SameLine();
        if (ImGui::SmallButton("Καμία")) std::fill(pc_checked.begin(), pc_checked.end(), 0);
        ImGui::Text("Σύνολο: %s σε %d πληρωμές", Eur(total).c_str(), (int)charge.size());
        if (costTotal > 0.005) { ImGui::SameLine(); ImGui::TextColored(total - costTotal >= 0 ? kColIn : kColOut, "· κόστος μας %s · κέρδος %s", Eur(costTotal).c_str(), Eur(MoneySub(total, costTotal)).c_str()); }
        if (!costsOk) ImGui::TextColored(kColOut, "Κάποιο κόστος δεν είναι έγκυρο ποσό.");
        if (!pricesOk) ImGui::TextColored(kColOut, "Κάποια τιμή δεν είναι έγκυρο ποσό.");
        if (!costPaidOk) ImGui::TextColored(kColOut, "Κάποια πληρωμή κόστους δεν είναι έγκυρο ποσό (0 έως το κόστος).");
        else if (costTotal > 0.005) ImGui::TextColored(kColWeOwe, "Κόστος %s · πληρωμές %s · οφειλόμενα %s", Eur(costTotal).c_str(), Eur(costPaidTotal).c_str(), Eur(MoneySub(costTotal, costPaidTotal)).c_str());
        ImGui::Spacing();
        bool ok = costPaidOk && costsOk && pricesOk && pc_userId > 0 && pc_pkgId > 0 && !charge.empty() && (!pc_isFuture || !pc_resolutionDate.empty());
        // offers for this package (or all services): the discount is spread over the ticked services by price
        if (false && pc_direction == 0) {      // (offers: out of the screen for now)
            double listTotal = total;
            DrawOfferClaim("pcoffer", pc_userId, -1, pc_pkgId, pc_dateStr, listTotal, pc_offerId,
                           [&](double d) { pc_offerDisc = d; }, [&]() { pc_offerDisc = 0.0; });
            if (pc_offerId > 0) {
                Offer tmp; for (auto& o : g_app.conn->findOffers(pc_userId, -1, pc_pkgId, pc_dateStr)) if (o.id == pc_offerId) tmp = o;
                pc_offerDisc = OfferDiscount(tmp, listTotal);       // follows the ticked services
                ImGui::TextColored(kColIn, "Σύνολο %s - έκπτωση %s = %s", Eur(listTotal).c_str(), Eur(pc_offerDisc).c_str(), Eur(MoneySub(listTotal, pc_offerDisc)).c_str());
                total = MoneySub(listTotal, pc_offerDisc);
            }
        } else pc_offerId = -1;
        double paidNow = total; bool paidOk = true;       // what the client already paid of the total (0 = he owes all of it)
        if (!pc_isFuture && !pc_plan.on) {
            SectionTitle("2. Πώς πληρώνει ο πελάτης");
            if (!pc_paidManual) pc_paidNow.set(FormatMoney(total));
            if (UiInputText("Εισπράξεις ήδη (από το σύνολο)", pc_paidNow.data, sizeof(pc_paidNow.data))) pc_paidManual = true;
            paidOk = MoneyFieldHint(pc_paidNow) && ParseMoney(pc_paidNow.str(), paidNow) && ToCents(paidNow) >= 0 && ToCents(paidNow) <= ToCents(total);
            if (!paidOk) { ImGui::TextColored(kColOut, "Το ποσό που πλήρωσε δεν μπορεί να ξεπερνά το σύνολο."); paidNow = 0; ok = false; }
            else ImGui::TextColored(ToCents(paidNow) < ToCents(total) ? kColOwed : kColIn, ToCents(paidNow) < ToCents(total) ? "Οφειλές: %s" : "Εξοφλημένο", Eur(MoneySub(total, paidNow)).c_str());
        }
        if (pc_direction == 0) ok = DrawPlanForm("pcplan", pc_plan, total, pc_dateStr) && ok; else pc_plan.on = false;
        if (pc_plan.on) pc_isFuture = false;
        const bool askReceipt = !pc_isFuture && pc_direction == 0 && !pc_plan.on && ToCents(paidNow) > 0;   // money collected now -> one receipt for it
        if (pc_plan.on) ok = DrawPlanReceipt("pcplanrec", pc_plan, pc_receipt, FromCents(PlanAmounts(total, pc_plan.count)[0])) && ok;
        else if (askReceipt) ok = DrawReceiptForm("pcrec", pc_receipt, paidNow, (int)charge.size(), true) && ok;
        ImGui::BeginDisabled(!ok);
        if (ImGui::Button("Χρέωση", ImVec2(150, 0))) {
            int iy = 0, im = 0, id = 0;
            std::sscanf(pc_dateStr.c_str(), "%d-%d-%d", &iy, &im, &id);
            int uid = pc_userId; bool fut = pc_isFuture; std::string dir = pc_direction == 1 ? "out" : "in";
            std::string res = pc_resolutionDate, note = "Πακέτο: " + pkgName;
            bool withReceipt = askReceipt && pc_receipt.issue;
            Receipt rc = ReceiptFromForm(pc_receipt, uid);
            std::vector<FieldDiff> cdiffs = { {"Πελάτης", "-", g_app.userName(uid)}, {"Πακέτο", "-", pkgName},
                                              {"Πληρωμές", "-", std::to_string(charge.size()) + " / " + Eur(total)} };
            if (askReceipt) cdiffs.push_back({"Απόδειξη", "-", ReceiptSummary(pc_receipt)});
            std::vector<Payment> costLines;      // our cost, one paid-out line per charged service; what we paid fills the lines in order, the rest we owe
            for (size_t k = 0; k < charge.size(); k++) {
                if (chargeCost[k] <= 0.005) continue;
                Payment c; c.user_id = uid; c.service_id = charge[k].id; c.year = iy; c.month = im; c.day = id;
                long long cp = std::min(ToCents(chargeCostPaid[k]), ToCents(chargeCost[k]));
                c.direction = "out"; c.notes = "Κόστος: " + pkgName;
                std::set<int> who; for (int x : chargeUnits[k]) if (x > 0) who.insert(x);
                if (who.size() > 1) {      // one cost line per copy, to its partner; what we paid fills them in order
                    auto parts = SplitCents(ToCents(chargeCost[k]), std::vector<double>(chargeUnits[k].size(), 1.0));
                    for (size_t u = 0; u < parts.size(); u++) {
                        Payment cu = c; const long long pu = std::min(cp, parts[u]); cp -= pu;
                        cu.amount_due = FromCents(parts[u]); cu.amount_paid = FromCents(pu); cu.balance = FromCents(parts[u] - pu); cu.status = pu == parts[u] ? "paid" : "pending";
                        cu.partner_id = chargeUnits[k][u]; cu.notes = "Κόστος: " + pkgName + " (" + std::to_string(u + 1) + "η φορά)";
                        if (parts[u] > 0) costLines.push_back(cu);
                    }
                    continue;
                }
                c.amount_due = chargeCost[k]; c.amount_paid = FromCents(cp); c.balance = MoneySub(chargeCost[k], c.amount_paid); c.status = cp == ToCents(chargeCost[k]) ? "paid" : "pending";
                c.partner_id = chargePartner[k];
                costLines.push_back(c);
            }
            if (!costLines.empty()) cdiffs.push_back({"Κόστος για εμάς", "-", Eur(costTotal) + " (πληρωμές " + Eur(costPaidTotal) + ")"});
            if (!fut) cdiffs.push_back({"Εισπράξεις ήδη", "-", Eur(paidNow) + " · οφειλές " + Eur(MoneySub(total, paidNow))});
            // per-service discount (cents exact): the offer's discount spread by catalog price
            std::vector<double> discOf(charge.size(), 0.0);
            int offerId = pc_offerId;
            if (offerId > 0 && ToCents(pc_offerDisc) > 0) {
                std::vector<double> w = chargePrice;
                auto parts = SplitCents(ToCents(pc_offerDisc), w);
                for (size_t k = 0; k < charge.size(); k++) discOf[k] = FromCents(parts[k]);
                cdiffs.push_back({"Προσφορά", "-", "-" + Eur(pc_offerDisc)});
            }
            if (pc_plan.on) {
                PlanForm pf = pc_plan;
                std::vector<std::pair<int, double>> items;
                for (size_t k = 0; k < charge.size(); k++) items.push_back({charge[k].id, MoneySub(chargePrice[k], discOf[k])});
                auto lines = BuildPlanLines(uid, items, pf, pc_dateStr, note, -1);
                if (offerId > 0 && ToCents(pc_offerDisc) > 0 && !lines.empty()) {
                    lines[0].offer_id = offerId; lines[0].list_price = lines[0].amount_due + pc_offerDisc;
                }
                bool withPlanReceipt = pf.firstNow && (pf.mode == 0 || pc_receipt.issue);
                cdiffs.push_back({"Δόσεις", "-", std::to_string(pf.count) + (pf.every == 0 ? " μηνιαίες" : " εβδομαδιαίες")});
                cdiffs.push_back({"Απόδειξη", "-", pf.mode == 0 ? "μία, με την τελευταία δόση" : "σε κάθε δόση"});
                RequestConfirm("Χρέωση πακέτου σε δόσεις", cdiffs, [=]() {
                    g_app.conn->addInstallmentPlan(lines, pkgName, pf.count, pf.every == 0 ? "month" : "week",
                                                   pf.mode == 0 ? "end" : "each", withPlanReceipt ? &rc : nullptr);
                    if (!costLines.empty()) g_app.conn->addPaymentsWithReceipt(costLines, "Κόστος: " + pkgName, nullptr);
                    g_app.reloadAll();
                });
                g_showPkgChargeDialog = false;
                ImGui::CloseCurrentPopup();
            } else
            RequestConfirm("Χρέωση πακέτου", cdiffs,
                [=]() {
                    // one action -> one batch: all-or-nothing, and these payments may share one receipt
                    std::vector<Payment> batch;
                    long long payLeft = ToCents(paidNow);       // what the client paid fills the lines in order
                    for (size_t k = 0; k < charge.size(); k++) {
                        const Service& s = charge[k];
                        Payment p;
                        p.user_id = uid; p.service_id = s.id;
                        p.year = iy; p.month = im; p.day = id;
                        p.amount_due = MoneySub(chargePrice[k], discOf[k]);
                        if (offerId > 0 && ToCents(discOf[k]) > 0) { p.offer_id = offerId; p.list_price = chargePrice[k]; }
                        long long pk = fut ? 0 : std::min(payLeft, ToCents(p.amount_due)); payLeft -= pk;
                        p.amount_paid = FromCents(pk);
                        p.balance = MoneySub(p.amount_due, p.amount_paid);
                        p.status = fut ? "future" : (pk == ToCents(p.amount_due) ? "paid" : "pending");
                        p.direction = dir;
                        p.resolution_date = fut ? res : "";
                        p.notes = note;
                        if (k < chargePartner.size()) p.partner_id = chargePartner[k];      // the partner it names (a tag)
                        batch.push_back(p);
                    }
                    // one batch, and (if asked) its single receipt, in one transaction -- our cost lines included
                    for (auto& c : costLines) batch.push_back(c);
                    const int first = g_app.conn->addPaymentsWithReceipt(batch, note, withReceipt ? &rc : nullptr, true);      // a receipt for each service's payment
                    if (first > 0) for (size_t k = 0; k < charge.size() && k < chargeSettle.size(); k++) {    // «Εκκαθάριση αργότερα» lines: their partner and split
                        if (chargeSettle[k].partner_id <= 0) continue;
                        const Payment made = g_app.conn->getPaymentById(first + (int)k);
                        if (made.id <= 0 || made.service_id != charge[k].id) continue;
                        DataConn::SettleTerms t = chargeSettle[k]; t.charge_id = made.id; g_app.conn->setSettleTerms(t);
                    }
                    g_app.reloadAll();
                });
            g_showPkgChargeDialog = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_showPkgChargeDialog = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}


// ---------------------------------------------------------------------------
// CHARGE A CLIENT (from their profile): pick a service or a package with the search pickers; the matching dialog
// opens with the client fixed. Joint charges are not here -- they go to apartments (Κοινόχρηστα / Πολυκατοικίες).
// ---------------------------------------------------------------------------
static bool g_showClientCharge = false, g_clientChargeWasOpen = false;
static int g_ccUser = -1, g_ccKind = 0, g_ccService = -1, g_ccPkg = -1;
static int g_ccOpenNext = 0;                      // 1 service dialog, 2 package dialog (opened next frame)

void OpenClientCharge(int userId) {
    g_showClientCharge = true; g_ccUser = userId; g_ccService = -1; g_ccPkg = -1;
}

void DrawClientChargeDialog() {
    if (g_ccOpenNext == 1) {
        OpenAddPayment(); pb_userId = g_ccUser; pb_lockUser = true;
        if (g_ccService > 0) {            // a service already given (from a service's own button): fixed
            pb_serviceId = g_ccService; pb_lockService = true;
            Service s = g_app.conn->getServiceById(g_ccService);
            pb_due.set(SuggestedMoney(s.suggested_price)); pb_paid.set(SuggestedMoney(s.suggested_price));
        }                                 // else the charge's step «2. Ποια υπηρεσία» picks it
        g_ccOpenNext = 0;
    } else if (g_ccOpenNext == 2) {
        OpenPackageCharge(g_ccPkg); pc_userId = g_ccUser; pc_lockUser = true;
        g_ccOpenNext = 0;
    }
    const char* title = "Χρέωση πελάτη###clientcharge";
    if (g_showClientCharge && !g_clientChargeWasOpen) ImGui::OpenPopup(title);
    g_clientChargeWasOpen = g_showClientCharge;
    if (!g_showClientCharge) return;
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal(title, g_showClientCharge, ImGuiWindowFlags_None)) {
        ImGui::Text("Πελάτης: %s", g_app.userName(g_ccUser).c_str());
        ImGui::Spacing();
        g_ccKind = 0;      // packages are never charged: they are contracts (Συμβάσεις)
        ImGui::TextDisabled("Χρέωση υπηρεσίας. Τα πακέτα δεν χρεώνονται: γίνονται σύμβαση (Συμβάσεις → Νέα σύμβαση).");
        ImGui::Spacing();
        bool chosen = false;
        if (g_ccKind == 0) { g_ccService = -1; ImGui::TextDisabled("Η υπηρεσία επιλέγεται στο επόμενο παράθυρο."); }
        else chosen = PickPackage("ccpkg", g_ccPkg, 460);
        ImGui::TextDisabled("Τα κοινόχρηστα χρεώνονται σε διαμερίσματα: Κοινόχρηστα ή Πολυκατοικίες → «Χρέωση κοινοχρήστου».");
        ImGui::Spacing();
        bool ready = g_ccKind == 0 ? true : g_ccPkg > 0;
        ImGui::BeginDisabled(!ready);
        if (ImGui::Button("Συνέχεια", ImVec2(150, 0)) || (chosen && ready)) {
            g_ccOpenNext = g_ccKind == 0 ? 1 : 2;
            g_showClientCharge = false; ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_showClientCharge = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------------------
// RESOLVE DIALOG: small, dedicated popup for turning a status='future' payment
// into a real one. Confirms/adjusts the final amount_paid; resolving always
// lands on status="paid" (the single "resolved" state in the simplified model --
// there's no more pending/overdue choice). Sets resolved_at to now and
// explicitly leaves year/month/day (the initiation date) untouched.
// ---------------------------------------------------------------------------
static bool g_showResolveDialog = false;
static bool g_resolveDialogWasOpen = false;
static int g_resolveDialogId = -1;
static TextBuf rb_paid;

// «Επίλυση» of a scheduled bill is a payment like any other: the Είσπραξη / Πληρωμή dialog, where any part of what
// is left can be entered; the bill closes when it is filled.
void OpenResolvePayment(const Payment& p) { OpenRecordPaymentFor(p); }

void DrawResolveDialog() {
    if (g_showResolveDialog && !g_resolveDialogWasOpen) {
        ImGui::OpenPopup("Επίλυση Μελλοντικής Πληρωμής");
    }
    g_resolveDialogWasOpen = g_showResolveDialog;
    if (!g_showResolveDialog) return;
    ImGui::SetNextWindowSize(ImVec2(380, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal("Επίλυση Μελλοντικής Πληρωμής", g_showResolveDialog, ImGuiWindowFlags_None)) {
        Payment p = g_app.conn->getPaymentById(g_resolveDialogId);
        ImGui::Text("%s / %s", g_app.userName(p.user_id).c_str(), ChargeLabel(p).c_str());
        ImGui::TextDisabled("Αρχική ημερομηνία: %s (δεν αλλάζει)", DateGr(p.year, p.month, p.day).c_str());
        if (!p.resolution_date.empty()) ImGui::TextDisabled("Ημ/νία επίλυσης: %s", ShowDate(p.resolution_date).c_str());
        ImGui::Separator();
        UiInputNumber("Τελικό πληρωμένο ποσό", rb_paid.data, sizeof(rb_paid.data));
        bool paidOk = MoneyFieldHint(rb_paid);
        // an installment of a "one receipt at the end" plan: no receipt now, the plan issues it when complete
        static Cached<DataConn::PaymentPlan> planC;
        const DataConn::PaymentPlan& plan = planC.get(std::to_string(p.batch_id), [&] { return g_app.conn->getPlanForBatch(p.batch_id); });
        if (plan.id > 0) ImGui::TextColored(ImVec4(0.55f, 0.80f, 0.95f, 1), "Δόση προγράμματος «%s»: %d/%d εξοφλημένες", plan.label.c_str(),
                                            plan.paidInstallments, plan.installments);
        const bool askReceipt = p.direction == "in" && !(plan.id > 0 && plan.receipt_mode == "end");
        if (kReceipts && plan.id > 0 && plan.receipt_mode == "end") ImGui::TextDisabled("Η απόδειξη εκδίδεται αυτόματα μόλις εξοφληθεί η τελευταία δόση.");
        if (askReceipt) { double v = 0.0; ParseMoney(rb_paid.str(), v); paidOk = DrawReceiptForm("rbrec", rb_receipt, v, 1) && paidOk; }
        ImGui::Spacing();
        if (ImGui::Button("Επίλυση", ImVec2(150, 0)) && paidOk) {
            Payment np = p; // preserve year/month/day and everything else not explicitly changed
            ParseMoney(rb_paid.str(), np.amount_paid);
            np.balance = MoneySub(np.amount_due, np.amount_paid);
            np.status = "paid";
            np.resolved_at = CurrentTimestampString();
            int id = g_resolveDialogId;
            std::vector<FieldDiff> diffs = {
                {"Κατάσταση", p.status, np.status},
                {"Πληρωμένο", FormatMoney(p.amount_paid), FormatMoney(np.amount_paid)},
                {"Επιλύθηκε στις", "-", np.resolved_at},
            };
            bool withReceipt = askReceipt && rb_receipt.issue;
            Receipt rc = ReceiptFromForm(rb_receipt, np.user_id);
            if (askReceipt) diffs.push_back({"Απόδειξη", "-", ReceiptSummary(rb_receipt)});
            RequestConfirm("Επίλυση μελλοντικής πληρωμής", diffs, [id, np, withReceipt, rc]() {
                if (withReceipt) g_app.conn->editPaymentWithReceipt(id, np, rc);   // both or neither
                else g_app.conn->editPayment(id, np);
            });
            g_showResolveDialog = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_showResolveDialog = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

// Opens the payment dialog to change an existing charge (from the payment's own window).
void StartEditPayment(const Payment& p) {
    g_paymentDialogIsEdit = true; g_paymentDialogId = p.id;
    pb_userId = p.user_id; pb_serviceId = p.service_id; pb_aptId = p.apartment_id; pb_aptUser = p.user_id;
    char db[16];
    std::snprintf(db, sizeof(db), "%04d-%02d-%02d", p.year, p.month, p.day);
    pb_dateStr = db;
    pb_due.set(FormatMoney(p.amount_due)); pb_paid.set(FormatMoney(p.amount_paid));
    pb_isFuture = (p.status == "future"); pb_notes.set(p.notes); pb_resolutionDate = p.resolution_date;
    pb_direction = p.direction == "out" ? 1 : 0;
    pb_lockService = false;   // editing an existing payment -- service is editable
    pb_autoOpened = 0; for (auto& o : pb_okSec) o = true;
    g_showPaymentDialog = true;
}

// ---------------- Νέα είσπραξη: money against a client's open bills ----------------
static bool g_showRecordPay = false, g_recordPayWasOpen = false;
static int g_rpUser = -1;
static std::string g_rpDate;
static TextBuf g_rpNotes;
// What is owed is shown and never changes here; how much is paid is written by the user, up to what is owed. One bill: one
// amount. Several: an amount for each, or the total, which goes to the oldest first; the two always agree.
static std::set<int> g_rpExtra;              // scheduled bills shown in the dialog besides the open ones
static std::set<int> g_rpOnly;               // «Είσπραξη» on one bill / installment: the dialog pays just these (empty = every open bill)
static ReceiptForm g_rpReceipt;
static bool g_rpFuture = false;              // show the not-yet-due installments too (they can be paid early)
static std::string g_rpError;                // the payment could not be saved: why (shown in its own window)
static bool g_rpPick = false;                // opened for a client in general: nothing is paid until written (else all of it, to start with)
static std::map<int, double> g_rpPay;        // bill -> how much of it is paid now (none written yet: see g_rpPick)
// «Είσπραξη» of an apartment (or of the whole building as one): the apartment pays back, not a person. No client to pick; the
// bills are the apartment's shares, whoever was living there when they were charged (each payment goes on its charge's record).
static std::string g_rpFixed;                // the payer shown instead of the client picker ("" = the normal dialog)
static std::vector<int> g_rpUsers;           // the records whose bills are offered
static int g_rpApt = -1;                     // only bills of this apartment (-1: any)

void OpenRecordPayment(int userId) {
    g_showRecordPay = true; g_rpUser = userId; g_rpDate = CurrentDateString();
    g_rpNotes.set(""); g_rpReceipt = ReceiptForm{}; g_rpExtra.clear(); g_rpOnly.clear();
    g_rpFuture = false; g_rpPay.clear(); g_rpPick = true;
    g_rpFixed.clear(); g_rpUsers.clear(); g_rpApt = -1;
}
void OpenRecordPaymentApartment(int buildingId, int apartmentId) {
    std::vector<int> users; std::string label;
    if (apartmentId > 0) {
        for (auto& s : g_app.conn->pageShares(-1, apartmentId, "", "", true, {{0, false}}, 0, 100000))
            if (s.user_id > 0 && std::find(users.begin(), users.end(), s.user_id) == users.end()) users.push_back(s.user_id);
        for (auto& a : g_app.conn->getApartmentsForBuilding(buildingId)) if (a.id == apartmentId) label = "Διαμέρισμα " + a.label;
    } else { const int u = g_app.conn->buildingClientId(buildingId); if (u > 0) users.push_back(u); label = "Όλη η πολυκατοικία"; }
    OpenRecordPayment(users.empty() ? -1 : users.front());
    g_rpFixed = label.empty() ? std::string("Διαμέρισμα") : label; g_rpUsers = users; g_rpApt = apartmentId;
    g_rpPick = false;                                             // everything it owes
}
// some bills of one person kept under more than one record: all in the same payment window
void OpenRecordPaymentBills(const std::map<int, std::set<int>>& byUser, const std::string& payer) {
    if (byUser.empty()) return;
    OpenRecordPayment(byUser.begin()->first); g_rpFixed = payer; g_rpPick = false;
    for (auto& [u, ids] : byUser) { g_rpUsers.push_back(u); g_rpOnly.insert(ids.begin(), ids.end()); }
}

void DrawRecordPaymentDialog() {
    if (!g_rpError.empty()) {
        ImGui::OpenPopup("Η είσπραξη δεν καταχωρίστηκε");
        if (BeginModalFit("Η είσπραξη δεν καταχωρίστηκε", nullptr, ImGuiWindowFlags_None)) {
            ImGui::TextColored(kColOut, "Δεν αποθηκεύτηκε τίποτα:"); ImGui::TextUnformatted(g_rpError.c_str());
            if (ImGui::Button("OK", ImVec2(120, 0))) { g_rpError.clear(); ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        }
    }
    if (g_showRecordPay && !g_recordPayWasOpen) ImGui::OpenPopup("Νέα είσπραξη");
    g_recordPayWasOpen = g_showRecordPay;
    if (!g_showRecordPay) return;
    ImGui::SetNextWindowSize(ImVec2(760, 0), ImGuiCond_Appearing);
    if (!BeginGuardedModal("Νέα είσπραξη", g_showRecordPay, ImGuiWindowFlags_None)) return;

    if (!g_rpFixed.empty()) {
        CellText("Πληρώνει:"); ImGui::SameLine(); ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "%s", g_rpFixed.c_str());
        if (g_rpOnly.empty()) ImGui::SameLine(); if (g_rpOnly.empty()) ImGui::TextDisabled(g_rpApt > 0 ? "· οι οφειλές του διαμερίσματος, όποιος κι αν έμενε τότε" : "· ό,τι χρεώθηκε στην πολυκατοικία ως σύνολο");
    } else if (g_rpOnly.empty()) {
        const int was = g_rpUser;
        DrawUserFilterPicker("Πελάτης:", g_rpUser, 260);
        if (g_rpUser <= 0) { ImGui::SameLine(); ImGui::TextDisabled("επιλέξτε πελάτη"); }
        if (was != g_rpUser) { g_rpExtra.clear(); g_rpPay.clear(); g_rpPick = true; }       // another client: his own bills
    } else { CellText("Πελάτης:"); ImGui::SameLine(); ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1), "%s", g_app.userName(g_rpUser).c_str()); }
    ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία:"); ImGui::SameLine(); DatePicker("rpdate", g_rpDate, ImVec2(0, 1));

    static Cached<std::vector<Payment>> openCache;
    std::string ock = std::to_string(g_rpUser) + "|" + std::to_string(g_rpApt) + "|" + g_rpFixed; for (int u : g_rpUsers) ock += "," + std::to_string(u);
    const auto& openOnly = openCache.get(ock, [] {
        if (g_rpFixed.empty()) return g_rpUser > 0 ? g_app.conn->getOpenCharges(g_rpUser) : std::vector<Payment>{};
        std::vector<Payment> v;
        for (int u : g_rpUsers) for (auto& c : g_app.conn->getOpenCharges(u)) if (g_rpApt <= 0 || c.apartment_id == g_rpApt) v.push_back(c);
        std::stable_sort(v.begin(), v.end(), [](const Payment& a, const Payment& b) { return std::tie(a.year, a.month, a.day) < std::tie(b.year, b.month, b.day); });
        return v; });
    std::vector<Payment> open;                           // what he owes us (never our own cost lines); not-yet-due installments only when asked
    int nFuture = 0;
    for (auto& c : openOnly) {
        if (c.direction != "in" || ToCents(c.balance) <= 0) continue;
        if (c.status == "future") { nFuture++; if (!g_rpFuture && !g_rpExtra.count(c.id) && !g_rpOnly.count(c.id)) continue; }
        open.push_back(c);
    }
    for (int id : g_rpExtra) {
        bool have = false; for (auto& c : open) if (c.id == id) have = true;
        Payment c = g_app.conn->getPaymentById(id);
        if (!have && c.id > 0 && c.user_id == g_rpUser) { c.balance = MoneySub(c.amount_due, c.amount_paid); open.insert(open.begin(), c); }
    }
    if (!g_rpOnly.empty()) { std::vector<Payment> only; for (auto& c : open) if (g_rpOnly.count(c.id)) only.push_back(c); open = only; }
    std::stable_sort(open.begin(), open.end(), [](const Payment& a, const Payment& b) { return std::tie(a.year, a.month, a.day) < std::tie(b.year, b.month, b.day); });
    for (auto& c : open) {                               // a bill seen for the first time: all of it, or nothing when the user is to choose
        auto [it, fresh] = g_rpPay.emplace(c.id, 0.0);
        if (fresh && (!g_rpPick || open.size() == 1)) it->second = c.balance;
        it->second = std::clamp(it->second, 0.0, c.balance);
    }
    // what each one is for: a building's month by its month, its other charges by their own words
    struct Why { std::string label; int bill = -1, building = -1; std::string ym; };
    static Cached<std::map<int, Why>> whyCache;
    const auto& why = whyCache.get(ock, [] {
        std::map<int, Why> m; std::vector<int> us = g_rpUsers; if (us.empty() && g_rpUser > 0) us.push_back(g_rpUser);
        if (!us.empty()) for (auto& a : g_app.conn->apartmentCharges(us)) if (a.charge_id > 0) m[a.charge_id] = { a.kind == "monthly" ? "Κοινόχρηστα " + ShowDate(a.ym) : a.label, a.bill_id, a.building_id, a.ym };
        return m; });
    auto reason = [&](const Payment& c) { auto it = why.find(c.id); return (it != why.end() && !it->second.label.empty() ? it->second.label : ChargeLabel(c)) + (c.status == "future" ? "  (μελλοντική δόση)" : ""); };
    long long all = 0; for (auto& c : open) all += ToCents(c.balance);
    // the reason is a link: this window closes and the card of what is owed opens (the building's month, the contract, the charge)
    int goTo = -1;
    auto reasonLink = [&](const Payment& c) {
        if (LinkCell(reason(c))) goTo = c.id;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Άνοιγμα της καρτέλας του"); };

    ImGui::Spacing();
    if (g_rpPick && nFuture > 0 && g_rpOnly.empty()) {
        ImGui::Checkbox("και οι μελλοντικές δόσεις", &g_rpFuture);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%d δόσεις που δεν οφείλονται ακόμα: μπορούν να πληρωθούν νωρίτερα", nFuture);
    }
    if (open.empty()) ImGui::TextDisabled(g_rpUser <= 0 ? "Επιλέξτε πελάτη." : !g_rpOnly.empty() || !g_rpFixed.empty() ? "Τίποτα ανοιχτό από αυτά." : "Ο πελάτης δεν χρωστάει τίποτα.");
    else if (open.size() == 1) { CellText("Για:"); ImGui::SameLine(110); reasonLink(open[0]); ImGui::SameLine(); ImGui::TextDisabled("· %s", DateGr(open[0].year, open[0].month, open[0].day).c_str()); }
    else {
        ImGui::TextDisabled("Γράψτε πόσα πληρώνει για το καθένα, ή το σύνολο πιο κάτω. Κλικ στη γραμμή: όλο ή τίποτα · στην αιτία: η καρτέλα της.");
        static const ListColDef cols[] = { LC("Αιτία"), LC("Ημ/νία"), LC("Οφείλει"), LC("Πληρώνει τώρα") };
        static ListView g;
        auto text = [&](const Payment& c, int k) -> std::string {
            switch (k) { case 0: return reason(c); case 1: return DateGr(c.year, c.month, c.day); case 2: return Eur(c.balance); case 3: return Eur(g_rpPay[c.id]); }
            return std::string(); };
        auto cell = [&](const Payment& c, int k) {
            ImGui::PushID(c.id);
            double& v = g_rpPay[c.id];
            if (k == 0) { if (ToCents(v) > 0) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(60, 130, 215, 60)); TickMark(ToCents(v) > 0); ImGui::SameLine(); reasonLink(c); }
            else if (k == 2) ImGui::TextColored(kColOwed, "%s", Eur(c.balance).c_str());
            else if (k == 3) { ImGui::SetNextItemWidth(120); InputMoney("##pay", &v); v = std::clamp(v, 0.0, c.balance); }
            else CellText(text(c, k).c_str());
            ImGui::PopID(); };
        DrawMiniList("payment_owed_paid", g, cols, 4, open, text, cell, [](const Payment& c) { double& v = g_rpPay[c.id]; v = ToCents(v) > 0 ? 0.0 : c.balance; });
    }
    if (goTo > 0) {
        for (auto& c : open) if (c.id == goTo) {
            auto it = why.find(c.id);
            if (it != why.end() && it->second.bill > 0) OpenBillWindowById(it->second.bill, it->second.building, it->second.ym);
            else if (c.contract_id > 0) OpenContractView(c.contract_id); else if (c.joint_op_id > 0) OpenJointView(c.joint_op_id); else OpenPaymentView(c.id);
        }
        g_showRecordPay = false; ImGui::CloseCurrentPopup(); ImGui::EndPopup(); return;
    }
    long long sum = 0; for (auto& c : open) sum += ToCents(g_rpPay[c.id]);
    if (!open.empty()) {
        ImGui::Spacing();
        CellText(open.size() == 1 ? "Οφείλει:" : "Οφείλει σύνολο:"); ImGui::SameLine(150); ImGui::TextColored(kColOwed, "%s", Eur(FromCents(all)).c_str());
        ImGui::AlignTextToFramePadding(); CellText("Πληρώνει τώρα:"); ImGui::SameLine(150); ImGui::SetNextItemWidth(140);
        double total = FromCents(sum); bool over = false;
        if (InputMoney("€##total", &total)) {            // the total written: the oldest bills first
            long long left = std::max(0LL, ToCents(total)); over = left > all; sum = 0;
            for (auto& c : open) { const long long t = std::min(left, ToCents(c.balance)); g_rpPay[c.id] = FromCents(t); left -= t; sum += t; }
        }
        ImGui::SameLine(); if (sum < all) { if (ImGui::SmallButton("Όλο")) { for (auto& c : open) g_rpPay[c.id] = c.balance; sum = all; } ImGui::SameLine(); }
        if (over) ImGui::TextColored(kColOwed, "μέχρι %s", Eur(FromCents(all)).c_str());
        else if (sum < all) ImGui::TextColored(kColOwed, "θα χρωστάει ακόμα %s", Eur(FromCents(all - sum)).c_str());
        else ImGui::TextColored(kColIn, "εξοφλείται");
    }
    const double amount = FromCents(sum); const long long stillOwed = all - sum;
    bool ok = sum > 0 && g_rpUser > 0;
    UiInputTextMultiline("Σημειώσεις", g_rpNotes.data, sizeof(g_rpNotes.data), ImVec2(0, 40));
    {   // money that only pays installments of "one receipt at the end" plans: the plan issues that receipt
        bool allEndPlan = true, any = false;
        for (auto& c : open) {
            if (ToCents(g_rpPay[c.id]) <= 0) continue;
            any = true;
            auto pl = g_app.conn->getPlanForBatch(c.batch_id);
            if (!(pl.id > 0 && pl.receipt_mode == "end")) allEndPlan = false;
        }
        static bool lastEnd = false;
        bool endOnly = any && allEndPlan;
        if (endOnly && !lastEnd) g_rpReceipt.issue = false;
        lastEnd = endOnly;
        if (kReceipts && endOnly) ImGui::TextColored(ImVec4(0.55f, 0.80f, 0.95f, 1), "Δόσεις προγράμματος με μία απόδειξη στο τέλος: η απόδειξη εκδίδεται αυτόματα με την τελευταία δόση.");
    }
    {   // the receipt's date is the day of the payment, unless another one is picked for it
        static std::string lastPayDate;
        if (ImGui::IsWindowAppearing() || g_rpReceipt.date.empty() || g_rpReceipt.date == lastPayDate) g_rpReceipt.date = g_rpDate;
        lastPayDate = g_rpDate;
    }
    ok = DrawReceiptForm("rprec", g_rpReceipt, amount, 1) && ok;

    ImGui::BeginDisabled(!ok);
    if (FormButton("Καταχώριση", ImVec2(150, 0))) {
        MoneyPayment m;
        m.user_id = g_rpUser; m.pay_date = g_rpDate; m.amount = amount; m.direction = "in"; m.notes = g_rpNotes.str();
        m.method = kReceiptMethodCodes[g_rpReceipt.method];
        std::vector<Allocation> allocs;
        for (auto& c : open) if (ToCents(g_rpPay[c.id]) > 0) allocs.push_back({-1, c.id, g_rpPay[c.id]});
        bool withReceipt = g_rpReceipt.issue;
        Receipt rc = ReceiptFromForm(g_rpReceipt, g_rpUser);
        if (!g_rpFixed.empty()) {        // an apartment: one payment per record its bills are on (usually one)
            std::map<int, std::vector<Allocation>> by; std::map<int, int> userOf; for (auto& c : open) userOf[c.id] = c.user_id;
            for (auto& a : allocs) by[userOf.count(a.charge_id) ? userOf[a.charge_id] : g_rpUser].push_back(a);
            std::vector<FieldDiff> d = { {"Πληρώνει", "-", g_rpFixed}, {"Ποσό", "-", Eur(amount)}, {"Οφειλές που πληρώνονται", "-", std::to_string(allocs.size())},
                                         {"Μένει να χρωστάει", "-", Eur(FromCents(stillOwed))}, {"Απόδειξη", "-", ReceiptSummary(g_rpReceipt)} };
            RequestConfirm("Νέα είσπραξη", d, [m, by, withReceipt, rc]() {
                for (auto& [uid, al] : by) {
                    MoneyPayment x = m; x.user_id = uid; long long t = 0; for (auto& a : al) t += ToCents(a.amount); x.amount = FromCents(t);
                    Receipt r = rc; r.user_id = uid;
                    if (g_app.conn->recordPayment(x, al, withReceipt ? &r : nullptr) <= 0) { g_rpError = g_app.conn->takeLastError(); if (g_rpError.empty()) g_rpError = "Άγνωστο σφάλμα της βάσης."; return; }
                }
            });
            g_showRecordPay = false; ImGui::CloseCurrentPopup();
        } else {
        std::vector<FieldDiff> d = { {"Πελάτης", "-", g_app.userName(g_rpUser)}, {"Ποσό", "-", Eur(amount)},
                                     {"Χρεώσεις που πληρώνονται", "-", std::to_string(allocs.size())},
                                     {"Μένει να χρωστάει", "-", Eur(FromCents(stillOwed))}, {"Απόδειξη", "-", ReceiptSummary(g_rpReceipt)} };
        RequestConfirm("Νέα είσπραξη", d, [m, allocs, withReceipt, rc]() {
            if (g_app.conn->recordPayment(m, allocs, withReceipt ? &rc : nullptr) <= 0) {
                g_rpError = g_app.conn->takeLastError(); if (g_rpError.empty()) g_rpError = "Άγνωστο σφάλμα της βάσης.";
            }
        });
        g_showRecordPay = false;
        ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (FormCancel("Άκυρο", ImVec2(150, 0))) { g_showRecordPay = false; ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

// Paying (all or part of) what we owe on a cost line to a partner.
static int g_poCharge = -1; static double g_poBalance = 0.0; static std::string g_poTitle, g_poDate; static TextBuf g_poAmount; static bool g_poOpenNext = false; static std::string g_poError;
void OpenPayOut(const DataConn::PartnerJob& j) {
    g_poCharge = j.charge_id; g_poBalance = j.balance; g_poTitle = j.partner + " · " + j.service; g_poDate = CurrentDateString();
    g_poAmount.set(FormatMoney(j.balance)); g_poOpenNext = true; g_poError.clear();
}
void DrawPayOutDialog() {
    if (g_poOpenNext) { ImGui::OpenPopup("Πληρωμή προς συνεργάτη"); g_poOpenNext = false; }
    if (g_poCharge < 0) return;
    ImGui::SetNextWindowSize(ImVec2(480, 0), ImGuiCond_Appearing);
    if (BeginModalFit("Πληρωμή προς συνεργάτη", nullptr, ImGuiWindowFlags_None)) {
        CellText(g_poTitle.c_str());
        ImGui::TextColored(kColWeOwe, "Οφειλούμενο: %s", Eur(g_poBalance).c_str());
        ImGui::Spacing();
        ImGui::SetNextItemWidth(160); UiInputNumber("Ποσό που πληρώνουμε (€)", g_poAmount.data, sizeof(g_poAmount.data));
        double amt = 0.0; bool ok = MoneyFieldHint(g_poAmount) && ParseMoney(g_poAmount.str(), amt) && ToCents(amt) > 0 && ToCents(amt) <= ToCents(g_poBalance);
        if (!ok) ImGui::TextColored(kColOut, "Ποσό από 0,01 έως το οφειλούμενο.");
        else if (ToCents(amt) < ToCents(g_poBalance)) ImGui::TextColored(kColWeOwe, "Θα μείνει οφειλούμενο: %s", Eur(MoneySub(g_poBalance, amt)).c_str());
        ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία πληρωμής:"); ImGui::SameLine(); DatePicker("podate", g_poDate, ImVec2(0, 1));
        static int poMethod = 0, poDoc = 2; static TextBuf poNumber, poNotes; static std::string poDocDate;
        if (ImGui::IsWindowAppearing()) poDoc = 2;            // for now: no document unless asked
        ImGui::SetNextItemWidth(220); ImGui::Combo("Τρόπος πληρωμής", &poMethod, kReceiptMethodNames, IM_ARRAYSIZE(kReceiptMethodNames));
        if (ImGui::IsWindowAppearing()) ImGui::SetNextItemOpen(false);
        if (!kReceipts) poDoc = 2;                                            // BM_RECEIPTS off: no document
        else if (ImGui::CollapsingHeader(poDoc == 2 ? "Παραστατικό συνεργάτη: χωρίς (κλικ για τιμολόγιο ή απόδειξη)###podocsec" : "Παραστατικό συνεργάτη###podocsec")) {
            ImGui::RadioButton("Τιμολόγιο", &poDoc, 0); ImGui::SameLine(); ImGui::RadioButton("Απόδειξη", &poDoc, 1); ImGui::SameLine(); ImGui::RadioButton("Χωρίς", &poDoc, 2);
        }
        if (poDoc != 2) {
            ImGui::SetNextItemWidth(220); UiInputTextWithHint("Αριθμός", poDoc == 0 ? "αρ. τιμολογίου" : "αρ. απόδειξης", poNumber.data, sizeof(poNumber.data));
            {   // the document's date starts at the payment's day (his invoice is usually that day); another can be picked
                static std::string lastPay;
                if (ImGui::IsWindowAppearing() || poDocDate.empty() || poDocDate == lastPay) poDocDate = g_poDate;
                lastPay = g_poDate;
            }
            ImGui::AlignTextToFramePadding(); CellText("Ημερομηνία παραστατικού:"); ImGui::SameLine(); DatePicker("podocdate", poDocDate, ImVec2(0, 1));
            if (poDocDate.size() != 10) { ImGui::SameLine(); ImGui::TextColored(kColOut, "ορίστε την"); ok = false; }
            ImGui::SetNextItemWidth(320); UiInputTextWithHint("Σημείωση", "προαιρετικά", poNotes.data, sizeof(poNotes.data));
        }
        if (!g_poError.empty()) ImGui::TextColored(kColOut, "%s", g_poError.c_str());
        ImGui::Spacing();
        ImGui::BeginDisabled(!ok);
        if (ImGui::Button("Πληρωμή", ImVec2(150, 0))) {
            if (g_app.conn->payOutWithDoc(g_poCharge, amt, g_poDate, kReceiptMethodCodes[poMethod], poDoc == 0 ? "invoice" : poDoc == 1 ? "receipt" : "", poNumber.str(), poDocDate, poNotes.str())) { g_app.reloadAll(); g_poCharge = -1; poNumber.set(""); poNotes.set(""); poDocDate.clear(); ImGui::CloseCurrentPopup(); }
            else g_poError = g_app.conn->takeLastError();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_poCharge = -1; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}
// «Νέα είσπραξη» for some of a client's charges: only they, each for what is left on it, future ones too
void OpenRecordPaymentFor(int userId, const std::map<int, double>& left, const std::set<int>& future) {
    OpenRecordPayment(userId);
    g_rpPick = false;
    for (auto& [cid, amt] : left) g_rpOnly.insert(cid);
    for (int cid : future) g_rpExtra.insert(cid);
    if (g_rpOnly.empty()) g_rpOnly.insert(-1);
}
// a new charge of one service for one owner (the service fixed)
void OpenAddPaymentFor(int userId, int serviceId) { OpenAddPayment(); pb_serviceId = serviceId; pb_lockService = true; pb_userId = userId; }
// the client-charge dialog with its choices made: a service (or a package), then straight to its form
void OpenClientChargeWith(int userId, int serviceId, int pkgId) { g_ccUser = userId; g_ccService = serviceId; g_ccPkg = pkgId; g_ccOpenNext = serviceId > 0 ? 1 : 2; }

// «Είσπραξη» for part of what a client owes: only the open bills that pass keep() (e.g. his services but not his contract), all filled in
void OpenRecordPaymentWhere(int userId, const std::function<bool(const Payment&)>& keep, bool tickAll) {
    OpenRecordPayment(userId);
    for (auto& c : g_app.conn->getOpenCharges(userId)) {
        if (c.direction != "in" || c.status == "future" || ToCents(c.balance) <= 0 || !keep(c)) continue;
        g_rpOnly.insert(c.id);
    }
    if (g_rpOnly.empty()) g_rpOnly.insert(-1);                 // nothing of that kind is open: the dialog says so instead of offering everything
    g_rpPick = !tickAll && g_rpOnly.size() > 1;                // several, opened from a list of clients: he writes what each one gets
}
