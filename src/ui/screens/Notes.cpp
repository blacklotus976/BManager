// Σημειώσεις: notes and their dialog.
#include "Ui.h"
// ---------------------------------------------------------------------------
// NOTES (on the home page, under the calendar) - standalone sticky-notes scratchpad, not tied
// to users/services/payments. Skips the RequestConfirm step (used elsewhere
// for business data) since this is a lightweight personal scratchpad -- a
// confirm-diff popup would be overkill for jotting down a note.
// ---------------------------------------------------------------------------
static bool g_showNoteDialog = false;
static bool g_noteDialogWasOpen = false;
static bool g_noteDialogIsEdit = false;
static int g_noteDialogId = -1;
static char nb_title[128] = "";
static char nb_content[2048] = "";
static bool nb_remind = false; static std::string nb_remindOn;      // the reminder: a day in the calendar
static std::string NoteRemind() { return nb_remind ? nb_remindOn : std::string(); }

void OpenAddNote() {
    g_showNoteDialog = true; g_noteDialogIsEdit = false; g_noteDialogId = -1;
    nb_title[0] = 0; nb_content[0] = 0; nb_remind = false; nb_remindOn = CurrentDateString();
}
static void OpenAddReminder(const std::string& day) { OpenAddNote(); nb_remind = true; nb_remindOn = day; }
void OpenEditNote(const Note& n) {
    g_showNoteDialog = true; g_noteDialogIsEdit = true; g_noteDialogId = n.id;
    std::snprintf(nb_title, sizeof(nb_title), "%s", n.title.c_str());
    std::snprintf(nb_content, sizeof(nb_content), "%s", n.content.c_str());
    nb_remind = !n.remind_on.empty(); nb_remindOn = nb_remind ? n.remind_on : CurrentDateString();
}

void DrawNoteDialog() {
    if (g_showNoteDialog && !g_noteDialogWasOpen) {
        ImGui::OpenPopup("Σημείωση");
    }
    g_noteDialogWasOpen = g_showNoteDialog;
    if (!g_showNoteDialog) return;
    ImGui::SetNextWindowSize(ImVec2(420, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal("Σημείωση", g_showNoteDialog, ImGuiWindowFlags_None, []() {
        std::vector<FieldDiff> d; if (!g_noteDialogIsEdit) return d;
        for (auto& n : g_app.notes) if (n.id == g_noteDialogId) {
            DiffAdd(d, "Τίτλος", n.title, nb_title); DiffAdd(d, "Περιεχόμενο", n.content, nb_content);
            DiffAdd(d, "Υπενθύμιση", n.remind_on.empty() ? "-" : DateGr(n.remind_on), NoteRemind().empty() ? "-" : DateGr(NoteRemind()));
        }
        return d; })) {
        UiInputText("Τίτλος", nb_title, sizeof(nb_title));
        UiInputTextMultiline("Περιεχόμενο", nb_content, sizeof(nb_content), ImVec2(0, 150));
        ImGui::Checkbox("Υπενθύμιση στο ημερολόγιο", &nb_remind);
        if (nb_remind) { ImGui::SameLine(); DatePicker("noteremind", nb_remindOn, ImVec2(0, 1)); }
        ImGui::Spacing();
        if (FormButton("Αποθήκευση", ImVec2(150, 0))) {
            Note n; n.title = nb_title; n.content = nb_content; n.remind_on = NoteRemind();
            bool isEdit = g_noteDialogIsEdit; int nid = g_noteDialogId;
            RequestConfirm(isEdit ? "Αλλαγή σημείωσης" : "Νέα σημείωση", { {"Τίτλος", "-", n.title}, {"Υπενθύμιση", "-", n.remind_on.empty() ? "όχι" : DateGr(n.remind_on)} }, [isEdit, nid, n]() {
                if (isEdit) g_app.conn->editNote(nid, n); else g_app.conn->addNote(n);
                g_app.reloadNotes();
            });
            g_showNoteDialog = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (FormCancel("Ακύρωση", ImVec2(150, 0))) { g_showNoteDialog = false; ImGui::CloseCurrentPopup(); }
        if (g_noteDialogIsEdit && g_noteDialogId > 0) {
            const int id = g_noteDialogId; std::string t; for (auto& n : g_app.notes) if (n.id == id) t = n.title;
            DeleteButtonBottomRight("Διαγραφή σημείωσης", "Σημείωση", t.empty() ? "(χωρίς τίτλο)" : t, nullptr, [id]() -> std::string {
                if (!g_app.conn->removeNote(id)) return g_app.conn->takeLastError();
                g_app.reloadNotes(); return ""; }, [] { g_showNoteDialog = false; });
        }
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------------------
// THE CALENDAR (on the home page, under the figures). Until today: what we collected (from whom, how much, why) and what was charged (to whom,
// how much, why). From today on: the contracts (with whom, how much is to be paid). And the notes' reminders, by their title.
// It always fits its pane: the month on the left, at its right the chosen day, whose list scrolls by itself (and the day under the mouse, over it).
// ---------------------------------------------------------------------------
static void OpenWho(int userId) { if (g_app.conn->getUserById(userId).resident) OpenResident(userId); else OpenUserProfile(userId); }
void OpenCalendarEvent(const DataConn::CalendarEvent& e) {
    if (e.kind == "pay_in") {             // ref_id is the payment: the charge it paid, or, when it paid several or none, who paid
        std::set<int> ch; for (auto& a : g_app.conn->getAllocationsForMoney(e.ref_id)) if (a.charge_id > 0) ch.insert(a.charge_id);
        if (ch.size() == 1) OpenPaymentView(*ch.begin()); else if (e.user_id > 0) OpenWho(e.user_id); else if (!ch.empty()) OpenPaymentView(*ch.begin());
    }
    else if (e.kind == "installment" || e.kind.rfind("contract_", 0) == 0) OpenContractView(e.ref_id);
    else if (e.bill_id > 0) { for (auto& b : g_app.conn->getMonthlyBills(e.building_id, "")) if (b.id == e.bill_id) { OpenBillWindowById(b.id, b.building_id, b.ym); break; } }
    else if (e.user_id > 0) OpenWho(e.user_id);
    else if (e.ref_id > 0) OpenPaymentView(e.ref_id);
}

namespace {
enum { CK_IN, CK_CHARGE, CK_CONTRACT, CK_NOTE, CK_N };
struct CalItem { int kind = CK_CHARGE; std::string title, detail; double amount = 0; int ref = -1, user = -1, bill = -1, building = -1; std::string what; };
const ImU32 kCalCol[CK_N] = { IM_COL32(70, 185, 105, 255), IM_COL32(90, 150, 235, 255), IM_COL32(170, 125, 235, 255), IM_COL32(245, 205, 90, 255) };
const char* kCalName[CK_N] = { "Εισπράξεις", "Χρεώσεις", "Συμβάσεις", "Υπενθυμίσεις" };
ImU32 Fade(ImU32 c, int a) { return (c & ~IM_COL32_A_MASK) | ((ImU32)a << IM_COL32_A_SHIFT); }
int DaysIn(int y, int m) { static const int d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; return m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 29 : d[m - 1]; }
int WeekdayMon(int y, int m, int d) { static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 }; if (m < 3) y--; return ((y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7 + 6) % 7; }   // Monday = 0
std::string Iso(int y, int m, int d) { char b[40]; std::snprintf(b, sizeof b, "%04d-%02d-%02d", y, m, d); return b; }
std::string OneLine(const std::string& t) { return t.substr(0, t.find('\n')); }

void OpenCalItem(const CalItem& e) {
    if (e.kind == CK_NOTE) { for (auto& n : g_app.notes) if (n.id == e.ref) { OpenEditNote(n); break; } }
    else if (e.kind == CK_CONTRACT) OpenContractView(e.ref);
    else { DataConn::CalendarEvent x; x.kind = e.kind == CK_IN ? "pay_in" : "charge"; x.ref_id = e.ref; x.user_id = e.user; x.bill_id = e.bill; x.building_id = e.building; OpenCalendarEvent(x); }
}

void DrawCalendar() {
    static const char* kMon[12] = { "Ιανουάριος", "Φεβρουάριος", "Μάρτιος", "Απρίλιος", "Μάιος", "Ιούνιος", "Ιούλιος", "Αύγουστος", "Σεπτέμβριος", "Οκτώβριος", "Νοέμβριος", "Δεκέμβριος" };
    static const char* kDay[7] = { "Δευτέρα", "Τρίτη", "Τετάρτη", "Πέμπτη", "Παρασκευή", "Σάββατο", "Κυριακή" };
    static const char* kDayS[7] = { "Δε", "Τρ", "Τε", "Πε", "Πα", "Σα", "Κυ" };
    const std::string today = CurrentDateString();
    static int Y = 0, M = 0; static std::string sel; static bool on[CK_N] = { true, true, true, true };
    auto goToday = [&] { Y = std::atoi(today.substr(0, 4).c_str()); M = std::atoi(today.substr(5, 2).c_str()); sel = today; };
    if (Y == 0) goToday();
    auto step = [&](int by) { const int k = Y * 12 + M - 1 + by; Y = k / 12; M = k % 12 + 1; sel = today.substr(0, 7) == Iso(Y, M, 1).substr(0, 7) ? today : Iso(Y, M, 1); };
    // ---- the month, and moving through the months
    if (ImGui::ArrowButton("##calprev", ImGuiDir_Left)) step(-1);
    ImGui::SameLine(); if (ImGui::ArrowButton("##calnext", ImGuiDir_Right)) step(1);
    ImGui::SameLine(); if (ImGui::Button("Σήμερα")) goToday();
    ImGui::SameLine(0, 18); ImGui::SetWindowFontScale(1.3f); ImGui::Text("%s %d", kMon[M - 1], Y); ImGui::SetWindowFontScale(1.0f);
    const int dim = DaysIn(Y, M), first = WeekdayMon(Y, M, 1), weeks = (first + dim + 6) / 7;
    static Cached<std::vector<DataConn::CalendarEvent>> ec;
    const auto& ev = ec.get(Iso(Y, M, 1) + "|" + today, [&] { return g_app.conn->getCalendarEvents(Iso(Y, M, 1), Iso(Y, M, dim)); });
    std::vector<std::vector<CalItem>> days(dim + 1); int count[CK_N] = {}; long long sum[CK_N] = {};
    auto put = [&](const std::string& date, CalItem it, bool money) {
        const int d = date.size() >= 10 ? std::atoi(date.substr(8, 2).c_str()) : 0; if (d < 1 || d > dim) return;
        count[it.kind]++; if (money) sum[it.kind] += ToCents(it.amount);
        if (on[it.kind]) days[d].push_back(std::move(it)); };
    for (auto& n : g_app.notes) if (n.remind_on.rfind(Iso(Y, M, 1).substr(0, 7), 0) == 0) { CalItem c; c.kind = CK_NOTE; c.ref = n.id; c.title = n.title.empty() ? (n.content.empty() ? std::string("(χωρίς τίτλο)") : OneLine(n.content)) : n.title; c.detail = n.content; c.what = "Υπενθύμιση"; put(n.remind_on, c, false); }
    for (auto& e : ev) {
        CalItem c; c.title = e.title.empty() ? "(χωρίς όνομα)" : e.title; c.detail = e.detail; c.amount = e.amount; c.ref = e.ref_id; c.user = e.user_id; c.bill = e.bill_id; c.building = e.building_id;
        bool money = true;
        if (e.kind == "pay_in") { c.kind = CK_IN; c.what = "Είσπραξη από"; }
        else if (e.kind == "charge") { c.kind = CK_CHARGE; c.what = "Χρέωση σε"; }
        else { c.kind = CK_CONTRACT; money = e.kind == "installment";
               c.what = money ? "Δόση: θα πληρώσει" : e.kind == "contract_start" ? "Αρχίζει σύμβαση με" : "Λήγει σύμβαση με";
               if (!money) c.detail += (c.detail.empty() ? "" : " · ") + std::string("σύνολο σύμβασης"); }
        put(e.date, c, money);
    }
    // ---- the colours: how many and how much this month, and what is shown
    for (int k = 0; k < CK_N; k++) {
        const std::string lab = std::string(kCalName[k]) + " " + (sum[k] > 0 ? Eur(FromCents(sum[k])) : std::to_string(count[k]));
        if (k && ImGui::GetItemRectMax().x + 46 + ImGui::GetFrameHeight() + ImGui::CalcTextSize(lab.c_str()).x < ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x) ImGui::SameLine(0, 16);
        ImGui::PushStyleColor(ImGuiCol_CheckMark, kCalCol[k]); ImGui::PushStyleColor(ImGuiCol_Text, on[k] ? kCalCol[k] : Fade(kCalCol[k], 110));
        ImGui::Checkbox((lab + "###calk" + std::to_string(k)).c_str(), &on[k]); ImGui::PopStyleColor(2);
    }
    ImGui::Spacing();
    // ---- the days on the left, with all the height; the chosen day at their right
    const ImVec2 avail = ImGui::GetContentRegionAvail(); const ImGuiStyle& sty = ImGui::GetStyle();
    const float line = ImGui::GetTextLineHeight(), dayW = std::clamp(avail.x * 0.38f, std::min(320.0f, avail.x * 0.5f), 760.0f), cw = std::floor((avail.x - dayW - 12.0f) / 7.0f), headH = line + 6;
    const float ch = std::max(8.0f, std::floor((avail.y - headH - sty.ItemSpacing.y) / (float)weeks));
    ImDrawList* dl = ImGui::GetWindowDrawList(); const ImVec2 o = ImGui::GetCursorScreenPos();
    for (int c = 0; c < 7; c++) { const char* dn = ImGui::CalcTextSize(kDay[4]).x + 8 < cw ? kDay[c] : kDayS[c]; dl->AddText(ImVec2(o.x + c * cw + (cw - ImGui::CalcTextSize(dn).x) * 0.5f, o.y), ImGui::GetColorU32(ImGuiCol_TextDisabled), dn); }
    const float top = o.y + headH, lh = line + 3, dayX = o.x + avail.x - dayW;
    for (int d = 1; d <= dim; d++) {
        const int at = first + d - 1; const std::string iso = Iso(Y, M, d); const auto& it = days[d];
        const ImVec2 a(o.x + (at % 7) * cw + 1, top + (at / 7) * ch + 1), b(a.x + cw - 2, a.y + ch - 2);
        ImGui::SetCursorScreenPos(a); ImGui::PushID(d);
        if (ImGui::InvisibleButton("day", ImVec2(b.x - a.x, b.y - a.y))) sel = iso;
        const bool hov = ImGui::IsItemHovered();
        if (hov && ImGui::IsMouseDoubleClicked(0)) OpenAddReminder(iso);
        if (hov && iso != sel) {                           // the whole day, without clicking: at the right too, never over the month
            ImGui::SetNextWindowPos(ImVec2(dayX, o.y)); ImGui::BeginTooltip(); ImGui::Dummy(ImVec2(dayW - sty.WindowPadding.x * 2.0f, 0)); ImGui::Text("%s %s", kDay[at % 7], DateGr(iso).c_str());
            for (size_t k = 0; k < it.size() && k < 12; k++) {
                ImGui::PushStyleColor(ImGuiCol_Text, kCalCol[it[k].kind]); ImGui::Text("%s", ShowDate(it[k].what).c_str()); ImGui::PopStyleColor(); ImGui::SameLine();
                const std::string m = it[k].kind == CK_NOTE ? std::string() : " · " + Eur(it[k].amount);
                ImGui::Text("%s%s", TruncToWidth(OneLine(it[k].title), std::max(60.0f, dayX + dayW - ImGui::GetCursorScreenPos().x - ImGui::CalcTextSize(m.c_str()).x - 12.0f)).c_str(), m.c_str());
                if (it[k].kind != CK_NOTE && !it[k].detail.empty()) ImGui::TextDisabled("    %s", TruncToWidth(OneLine(it[k].detail), dayW - 50.0f).c_str());
            }
            if (it.size() > 12) ImGui::TextDisabled("και %d ακόμα", (int)it.size() - 12);
            ImGui::TextDisabled("Κλικ: η μέρα μένει εδώ · διπλό κλικ: νέα υπενθύμιση"); ImGui::EndTooltip();
        }
        dl->AddRectFilled(a, b, ImGui::GetColorU32(hov ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg, iso < today ? 0.5f : at % 7 >= 5 ? 0.75f : 1.0f), 5.0f);
        if (iso == sel) dl->AddRect(a, b, IM_COL32(150, 205, 255, 255), 5.0f, 0, 2.0f);
        dl->PushClipRect(a, b, true);
        const std::string num = std::to_string(d);
        if (iso == today) { const ImVec2 ns = ImGui::CalcTextSize(num.c_str()); dl->AddRectFilled(ImVec2(a.x + 3, a.y + 2), ImVec2(a.x + 11 + ns.x, a.y + 4 + ns.y), IM_COL32(245, 205, 90, 255), 5.0f); }
        dl->AddText(ImVec2(a.x + 7, a.y + 3), iso == today ? IM_COL32(25, 25, 30, 255) : ImGui::GetColorU32(ImGuiCol_Text, iso < today ? 0.6f : 1.0f), num.c_str());
        const int n = (int)it.size(), room = std::max(0, (int)((b.y - a.y - line - 8) / lh));        // lines under the number
        if (n > 0 && room == 0) {                         // no room for words: one dot for each, beside the number
            float x = a.x + 16 + ImGui::CalcTextSize("00").x;
            for (int k = 0; k < n && x < b.x - 6; k++, x += 9) dl->AddCircleFilled(ImVec2(x, a.y + 3 + line * 0.5f), 3.5f, kCalCol[it[k].kind]);
        } else {
            const bool two = n * 2 <= room;                // room for the reason too, on a second line
            const int show = n <= room ? n : room - 1; float y = a.y + line + 6;
            for (int k = 0; k < show; k++) {
                const CalItem& e = it[k]; const bool why = two && e.kind != CK_NOTE && !e.detail.empty(); const float h = why ? lh * 2 : lh;
                const ImVec2 p(a.x + 4, y), q(b.x - 4, y + h - 2);
                dl->AddRectFilled(p, q, Fade(kCalCol[e.kind], 46), 3.0f); dl->AddRectFilled(p, ImVec2(p.x + 3, q.y), kCalCol[e.kind], 3.0f);
                const float x0 = p.x + 7; float x1 = q.x - 3;
                if (e.kind != CK_NOTE) {                   // how much, at the right; whom, in what is left
                    const std::string m = Eur(e.amount); const float mw = ImGui::CalcTextSize(m.c_str()).x;
                    if (mw < x1 - x0) { dl->AddText(ImVec2(x1 - mw, y), kCalCol[e.kind], m.c_str()); x1 -= mw + 6; }
                }
                if (x1 - x0 > line * 1.5f) dl->AddText(ImVec2(x0, y), ImGui::GetColorU32(ImGuiCol_Text), TruncToWidth(OneLine(e.title), x1 - x0).c_str());
                if (why) dl->AddText(ImVec2(x0, y + line), ImGui::GetColorU32(ImGuiCol_TextDisabled), TruncToWidth(OneLine(e.detail), q.x - 3 - x0).c_str());
                y += h;
            }
            if (n > show) dl->AddText(ImVec2(a.x + 8, y), ImGui::GetColorU32(ImGuiCol_TextDisabled), ("+" + std::to_string(n - show) + (show ? " ακόμα" : "")).c_str());
        }
        dl->PopClipRect(); ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(ImVec2(dayX, o.y)); ImGui::BeginGroup();
    // ---- the chosen day, in full
    const int sd = std::clamp(std::atoi(sel.substr(8, 2).c_str()), 1, dim);
    ImGui::AlignTextToFramePadding(); ImGui::TextColored(kColLink, "%s %s", kDay[(first + sd - 1) % 7], DateGr(sel).c_str()); if (sel == today) { ImGui::SameLine(); ImGui::TextDisabled("· σήμερα"); }
    ImGui::SameLine(0, 18); if (ImGui::SmallButton("+ Υπενθύμιση")) OpenAddReminder(sel);
    ImGui::BeginChild("calday", ImVec2(dayW, std::max(40.0f, o.y + avail.y - ImGui::GetCursorScreenPos().y)), ImGuiChildFlags_Border);
    if (days[sd].empty()) ImGui::TextDisabled("Τίποτα αυτή τη μέρα.");
    else {
        static ListView dg; static const ListColDef dc[] = { LC("Τι"), LC("Ποιος"), LC("Ποσό"), LC("Γιατί") };
        auto text = [](const CalItem& e, int c) -> std::string { switch (c) { case 0: return e.what; case 1: return e.title; case 2: return e.kind != CK_NOTE ? Eur(e.amount) : std::string(); default: return e.detail; } };
        dg.Numbers({ {2, LN_MONEY, 0} });
        CalItem go; bool any = false;
        DrawMiniListN("calendar_day", dg, dc, 4, days[sd], text, [&](const CalItem& e, int c) {
            const std::string t = c == 3 ? OneLine(e.detail) : text(e, c);
            if (c == 0 || c == 2) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kCalCol[e.kind]), "%s", ShowDate(t).c_str());
            else { CellText(TruncToWidth(t, ImGui::GetContentRegionAvail().x).c_str()); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text(e, c).c_str()); } },
            [&](const CalItem& e) { go = e; any = true; }, [](const CalItem& e, int c) -> double { return c == 2 && e.kind != CK_NOTE ? e.amount : std::nan(""); });
        if (any) OpenCalItem(go);
    }
    ImGui::EndChild(); ImGui::EndGroup();
}
}

void DrawHomeCalendar(float height) {
    ImGui::BeginChild("homecal", ImVec2(0, height), ImGuiChildFlags_Border, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);      // the wheel moves the page
    DrawCalendar();
    ImGui::EndChild();
}

// One sticky note at the cursor: coloured paper held by a strip of tape, a soft shadow, a turned corner. A click opens it.
static void DrawSticky(const Note& n, const ImVec2& size) {
    static const ImU32 kPaper[] = { IM_COL32(255, 232, 130, 255), IM_COL32(255, 196, 176, 255), IM_COL32(172, 219, 250, 255), IM_COL32(192, 232, 172, 255), IM_COL32(222, 198, 248, 255) };
    static const ImU32 kFold[] = { IM_COL32(222, 192, 84, 255), IM_COL32(224, 154, 132, 255), IM_COL32(128, 182, 220, 255), IM_COL32(150, 198, 130, 255), IM_COL32(184, 156, 218, 255) };
    const int col = ((n.id % 5) + 5) % 5; const float fs = ImGui::GetFontSize();
    ImGui::PushID(n.id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("sticky", size)) OpenEditNote(n);
    const bool hov = ImGui::IsItemHovered(); if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float lift = hov ? 3.0f : 0.0f, f = fs * 1.4f, pad = fs * 0.75f;
    const ImVec2 a(p.x, p.y - lift), b(p.x + size.x, p.y + size.y - lift);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int k = 5; k >= 1; k--) dl->AddRectFilled(ImVec2(a.x + 3 - k * 0.5f, a.y + 5), ImVec2(b.x + k * 0.8f, b.y + 1 + lift + k * 1.4f), IM_COL32(0, 0, 0, 22), 4.0f);
    const ImVec2 paper[5] = { a, ImVec2(b.x, a.y), ImVec2(b.x, b.y - f), ImVec2(b.x - f, b.y), ImVec2(a.x, b.y) };
    dl->AddConvexPolyFilled(paper, 5, kPaper[col]);
    dl->AddRectFilledMultiColor(a, ImVec2(b.x, a.y + size.y * 0.45f), IM_COL32(255, 255, 255, 70), IM_COL32(255, 255, 255, 70), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0));
    dl->AddTriangleFilled(ImVec2(b.x, b.y - f), ImVec2(b.x - f, b.y), ImVec2(b.x - f, b.y - f), kFold[col]);
    {   // the tape, a little crooked, half on the note and half on the board
        const float ang = ((n.id * 7) % 9 - 4) * 0.018f, c = std::cos(ang), s = std::sin(ang), hw = size.x * 0.17f, hh = fs * 0.5f;
        const ImVec2 m((a.x + b.x) * 0.5f, a.y + 1);
        auto at = [&](float x, float y) { return ImVec2(m.x + x * c - y * s, m.y + x * s + y * c); };
        dl->AddQuadFilled(at(-hw, -hh), at(hw, -hh), at(hw, hh), at(-hw, hh), IM_COL32(245, 240, 220, 165));
        dl->AddLine(at(-hw, -hh), at(-hw, hh), IM_COL32(255, 255, 255, 120)); dl->AddLine(at(hw, -hh), at(hw, hh), IM_COL32(255, 255, 255, 120));
    }
    // ---- the words: title, text as far as it fits, and the day at the bottom
    ImFont* font = ImGui::GetFont(); const float wrap = size.x - pad * 2, footY = b.y - fs - pad * 0.7f;
    const std::string title = TruncToWidth(n.title.empty() ? "(χωρίς τίτλο)" : OneLine(n.title), wrap / 1.12f);
    float y = a.y + fs * 0.95f;
    dl->AddText(font, fs * 1.12f, ImVec2(a.x + pad, y), IM_COL32(38, 32, 22, 255), title.c_str());
    y += fs * 1.5f; dl->AddLine(ImVec2(a.x + pad, y), ImVec2(b.x - pad, y), IM_COL32(0, 0, 0, 38)); y += fs * 0.35f;
    const int lines = std::max(1, (int)((footY - y - 2) / fs));
    const bool more = font->CalcTextSizeA(fs, FLT_MAX, wrap, n.content.c_str()).y > lines * fs + 1;
    dl->PushClipRect(ImVec2(a.x, y), ImVec2(b.x, y + (more ? lines - 1 : lines) * fs), true);      // whole lines only
    dl->AddText(font, fs, ImVec2(a.x + pad, y), IM_COL32(62, 54, 40, 255), n.content.c_str(), nullptr, wrap);
    dl->PopClipRect();
    if (more) dl->AddText(ImVec2(a.x + pad, y + (lines - 1) * fs - fs * 0.25f), IM_COL32(62, 54, 40, 200), "…");
    if (n.remind_on.empty()) dl->AddText(ImVec2(a.x + pad, footY), IM_COL32(0, 0, 0, 115), DateGr(n.created_at.substr(0, 10)).c_str());
    else {                                               // a reminder: red when its day is here, quiet once it is past
        const std::string today = CurrentDateString(), t = n.remind_on == today ? std::string("Σήμερα") : "Υπενθύμιση " + DateGr(n.remind_on);
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str()); const bool now = n.remind_on == today, past = n.remind_on < today;
        dl->AddRectFilled(ImVec2(a.x + pad - 5, footY - 2), ImVec2(a.x + pad + ts.x + 6, footY + ts.y + 3), now ? IM_COL32(200, 50, 45, 255) : IM_COL32(0, 0, 0, past ? 22 : 45), 6.0f);
        dl->AddText(ImVec2(a.x + pad, footY), now ? IM_COL32(255, 255, 255, 255) : past ? IM_COL32(0, 0, 0, 120) : IM_COL32(40, 32, 22, 255), t.c_str());
    }
    if (hov && (more || title != n.title)) { ImGui::BeginTooltip(); ImGui::PushTextWrapPos(fs * 28); ImGui::TextUnformatted(ShowDate(n.title).c_str()); if (!n.content.empty()) { ImGui::Separator(); ImGui::TextUnformatted(ShowDate(n.content).c_str()); } ImGui::PopTextWrapPos(); ImGui::EndTooltip(); }
    ImGui::PopID();
}

// The board: every note, newest first, after an empty place for a new one. As tall as it needs to be: the page scrolls.
void DrawHomeNotes() {
    std::vector<const Note*> v; for (auto& n : g_app.notes) v.push_back(&n);
    std::sort(v.begin(), v.end(), [](const Note* a, const Note* b) { return a->id > b->id; });
    const float fs = ImGui::GetFontSize(), gap = fs * 1.5f, in = fs * 1.4f, W = std::floor(ImGui::GetContentRegionAvail().x);
    const int per = std::max(1, (int)((W - in * 2 + gap) / (fs * 15.0f + gap))), rows = ((int)v.size() + per) / per;      // (+1: the empty place)
    const ImVec2 card(std::floor((W - in * 2 - gap * (per - 1)) / per), std::floor(fs * 11.0f)), o = ImGui::GetCursorScreenPos();
    const float H = in * 2 + rows * card.y + (rows - 1) * gap;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(o, ImVec2(o.x + W, o.y + H), IM_COL32(58, 48, 40, 255), 10.0f); dl->AddRect(o, ImVec2(o.x + W, o.y + H), IM_COL32(104, 84, 64, 255), 10.0f, 0, 3.0f);
    for (int k = 0; k <= (int)v.size(); k++) {
        const ImVec2 p(o.x + in + (k % per) * (card.x + gap), o.y + in + (k / per) * (card.y + gap));
        ImGui::SetCursorScreenPos(p);
        if (k > 0) { DrawSticky(*v[k - 1], card); continue; }
        if (ImGui::InvisibleButton("##newnote", card)) OpenAddNote();
        const bool hov = ImGui::IsItemHovered(); if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const ImU32 c = hov ? IM_COL32(255, 232, 130, 255) : IM_COL32(200, 180, 150, 170); const ImVec2 q(p.x + card.x, p.y + card.y);
        dl->AddRectFilled(p, q, hov ? IM_COL32(255, 232, 130, 30) : IM_COL32(255, 255, 255, 10), 8.0f); dl->AddRect(p, q, c, 8.0f, 0, 1.5f);
        const char* t = "Νέα σημείωση"; const float mx = (p.x + q.x) * 0.5f, my = (p.y + q.y) * 0.5f - fs * 0.6f, r = fs * 0.8f;
        dl->AddLine(ImVec2(mx - r, my), ImVec2(mx + r, my), c, 3.0f); dl->AddLine(ImVec2(mx, my - r), ImVec2(mx, my + r), c, 3.0f);
        dl->AddText(ImVec2(mx - ImGui::CalcTextSize(t).x * 0.5f, my + r + fs * 0.5f), c, t);
    }
    ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + H)); ImGui::Dummy(ImVec2(1, fs * 0.5f));
}
