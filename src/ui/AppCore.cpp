#include <unordered_map>
#include <cmath>
// Shared basics: dates, money, colours, the confirm modal, AppState (g_app), Cached, cards, attachments, error banner.
#include "imgui_internal.h"
#include <set>
#include "Ui.h"
// Plain text. In a table cell a value too long for its column slides left and right inside the cell, and shows whole on hover.
// ---- dates on screen: ONE shape everywhere -- dd.mm.yyyy (with a time: dd.mm.yyyy HH:MM; a month: mm.yyyy) --------------------
// The database keeps yyyy-mm-dd; anything that is exactly a stored date / time / month is shown this way (table cells do it by
// themselves through CellText, the rest call ShowDate).
static bool AllDigits(const std::string& s, size_t a, size_t n) { for (size_t i = a; i < a + n; i++) if (i >= s.size() || s[i] < '0' || s[i] > '9') return false; return true; }
static bool IsoDayAt(const std::string& s, size_t i) {
    if (i + 10 > s.size() || s[i + 4] != '-' || s[i + 7] != '-' || !AllDigits(s, i, 4) || !AllDigits(s, i + 5, 2) || !AllDigits(s, i + 8, 2)) return false;
    const int y = std::atoi(s.substr(i, 4).c_str()), m = std::atoi(s.substr(i + 5, 2).c_str()), d = std::atoi(s.substr(i + 8, 2).c_str());
    return y >= 1900 && y < 2200 && m >= 1 && m <= 12 && d >= 1 && d <= 31;
}
// A stored date / time / month, or any text with stored dates inside it («Έξοδα 2026-12», «από 2026-01-05 …»).
std::string ShowDate(const std::string& s) {
    if (s.size() < 7 || s.find('-') == std::string::npos) return s;
    if (s.size() == 7 && s[4] == '-' && AllDigits(s, 0, 4) && AllDigits(s, 5, 2)) return s.substr(5, 2) + "." + s.substr(0, 4);
    auto wordChar = [](char ch) { return (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '-' || ch == '_'; };
    // a month inside a text only after a word that is followed by one: a code like «ΤΙΜ 2024-05» stays as it was written
    static const char* kBefore[] = { "ξοδα ", "ξόδων ", "κόστους ", "εισπράξεις ", "οινόχρηστα ", "οινοχρήστων ", "ήνα ", "ήνας " };
    std::string out; size_t i = 0;
    while (i < s.size()) {
        const bool start = s[i] >= '0' && s[i] <= '9' && (i == 0 || !wordChar(s[i - 1]));
        if (start && IsoDayAt(s, i)) {
            size_t e = i + 10; std::string time;
            if (e + 6 <= s.size() && (s[e] == ' ' || s[e] == 'T') && AllDigits(s, e + 1, 2) && s[e + 3] == ':' && AllDigits(s, e + 4, 2)) {
                time = " " + s.substr(e + 1, 5); e += 6;
                if (e + 3 <= s.size() && s[e] == ':' && AllDigits(s, e + 1, 2)) e += 3;
                if (e < s.size() && s[e] == 'Z') e++;
            }
            if (e == s.size() || !wordChar(s[e])) { out += s.substr(i + 8, 2) + "." + s.substr(i + 5, 2) + "." + s.substr(i, 4) + time; i = e; continue; }
        }
        if (start && i + 7 <= s.size() && s[i + 4] == '-' && AllDigits(s, i, 4) && AllDigits(s, i + 5, 2) && (i + 7 == s.size() || !wordChar(s[i + 7]))) {
            bool month = false; for (const char* w : kBefore) { const size_t n = std::strlen(w); if (i >= n && s.compare(i - n, n, w) == 0) month = true; }
            if (month) { out += s.substr(i + 5, 2) + "." + s.substr(i, 4); i += 7; continue; }
        }
        out += s[i++];
    }
    return out;
}
void CellText(const char* text, const char* textEnd) {
    std::string shownDate;
    if (!textEnd && std::strchr(text, '-')) { shownDate = ShowDate(text); text = shownDate.c_str(); }      // stored dates in it
    if (!ImGui::GetCurrentTable() || textEnd) { ImGui::TextUnformatted(text, textEnd); return; }
    const ImVec2 size = ImGui::CalcTextSize(text);
    const float avail = ImGui::GetContentRegionAvail().x;
    if (size.x <= avail + 0.5f || size.y > ImGui::GetTextLineHeight() + 1.0f) { ImGui::TextUnformatted(text); return; }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    // what it would like to take, up to the list's widest column: the column sizing measures this
    ImGui::Dummy(ImVec2(size.x < 420.0f ? size.x : 420.0f, size.y));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
    const float over = size.x - avail, speed = 12.0f, pause = 2.5f, travel = over / speed;
    float t = (float)ImGui::GetTime(); t -= (float)(int)(t / (2.0f * (travel + pause))) * 2.0f * (travel + pause);
    const float x = t < pause ? 0.0f : t < pause + travel ? (t - pause) * speed : t < 2.0f * pause + travel ? over : over - (t - 2.0f * pause - travel) * speed;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p, ImVec2(p.x + avail, p.y + size.y), true);
    dl->AddText(ImVec2(p.x - x, p.y), ImGui::GetColorU32(ImGuiCol_Text), text);
    dl->PopClipRect();
}


// ---------------------------------------------------------------------------
// Small shared helpers
// ---------------------------------------------------------------------------
void GlfwErrorCallback(int error, const char* description) {
    fprintf(stderr, "GLFW Error %d: %s\n", error, description);
    errlog::Write("graphics", "GLFW " + std::to_string(error) + ": " + (description ? description : ""));
}

std::string CurrentTimestampString() {
    auto t = std::time(nullptr);
    std::tm tmv{};
    localtime_s(&tmv, &t);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmv);
    return buf;
}

std::string CurrentDateString() {
    auto t = std::time(nullptr);
    std::tm tmv{};
    localtime_s(&tmv, &t);
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tmv);
    return buf;
}

std::string CurrentTimestampFolder() {
    auto t = std::time(nullptr);
    std::tm tmv{};
    localtime_s(&tmv, &t);
    char buf[64];
    std::strftime(buf, sizeof(buf), "backup_%Y%m%d_%H%M%S", &tmv);
    return buf;
}

#ifdef _WIN32
// Native "Select Folder" dialog via the modern COM-based IFileDialog (with
// FOS_PICKFOLDERS), not the legacy/dated SHBrowseForFolder. No COM init was
// found anywhere else in this app (checked main.cpp / App.cpp), so this
// function owns its own CoInitializeEx/CoUninitialize pair, scoped tightly
// around the dialog call. Returns empty string if the user cancels or the
// dialog fails for any reason.
std::string PickFolderDialogWin32() {
    std::string result;
    HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool weInitialized = SUCCEEDED(hrInit);
    // RPC_E_CHANGED_MODE means COM was already initialized on this thread with a
    // different concurrency model -- that's fine, we just don't own it and must
    // not CoUninitialize what we didn't initialize.
    if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE) return result;

    IFileDialog* pFileDialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pFileDialog));
    if (SUCCEEDED(hr)) {
        DWORD opts = 0;
        pFileDialog->GetOptions(&opts);
        pFileDialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        pFileDialog->SetTitle(L"Επιλογή φακέλου για αντίγραφο ασφαλείας (CSV)");
        hr = pFileDialog->Show(nullptr);
        if (SUCCEEDED(hr)) {
            IShellItem* pItem = nullptr;
            if (SUCCEEDED(pFileDialog->GetResult(&pItem))) {
                PWSTR wpath = nullptr;
                if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &wpath))) {
                    int len = WideCharToMultiByte(CP_UTF8, 0, wpath, -1, nullptr, 0, nullptr, nullptr);
                    if (len > 0) {
                        std::string buf(len, '\0');
                        WideCharToMultiByte(CP_UTF8, 0, wpath, -1, buf.data(), len, nullptr, nullptr);
                        result = buf.c_str(); // trim the trailing null WideCharToMultiByte counted
                    }
                    CoTaskMemFree(wpath);
                }
                pItem->Release();
            }
        }
        pFileDialog->Release();
    }
    if (weInitialized) CoUninitialize();
    return result;
}
#endif

struct PendingConfirm {
    bool requested = false;
    bool open = false;
    std::string title;
    std::vector<FieldDiff> diffs;
    std::function<void()> onConfirm;
};
static PendingConfirm g_confirm;

void DiffAdd(std::vector<FieldDiff>& d, const char* field, const std::string& a, const std::string& b) {
    if (a != b) d.push_back({field, a.empty() ? "-" : a, b.empty() ? "-" : b});
}

// ---------------------------------------------------------------------------
// Modal helper: every dialog gets the X (top right) AND Escape. For EDIT dialogs
// `changes` returns the difference between what is stored and what is typed; when it
// is non-empty, closing first asks "discard changes?" with a stored-vs-typed
// comparison (same idea as the save confirmation) instead of silently losing edits.
// ---------------------------------------------------------------------------
// ---- the keys of every form ----------------------------------------------------------------------------------------------
static bool g_formEnterMuted = false;
void FormIgnoreNextEnter() { g_formEnterMuted = true; }
static int g_formEnterUsed = -1, g_formEscUsed = -1;     // the frame a key already pressed a button (one button per key)
static std::set<ImGuiID> g_guardedNow, g_guardedLast;    // modals that handle Esc themselves (BeginGuardedModal)
static ImGuiWindow* FormTopModal() { return ImGui::GetTopMostPopupModal(); }
static bool InFormNow() {                                // the button being drawn is in the form on top
    ImGuiWindow* m = FormTopModal(); ImGuiWindow* w = ImGui::GetCurrentWindow();
    ImGuiWindow* nav = GImGui->NavWindow;                // the keys go to the window that has the focus (not a dropdown over it)
    return m && w && w->RootWindow == m && nav && nav->RootWindow == m;
}
static bool MultilineActive() {
    ImGuiContext& g = *GImGui;
    if (!g.ActiveId) return false;
    ImGuiInputTextState* st = ImGui::GetInputTextState(g.ActiveId);
    return st && (st->Flags & ImGuiInputTextFlags_Multiline);
}
bool FormButton(const char* label, const ImVec2& size) {
    bool p = ImGui::Button(label, size);
    if (p || (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled)) return p;
    const int f = ImGui::GetFrameCount();
    if (g_formEnterUsed != f && InFormNow() && !MultilineActive() &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) { g_formEnterUsed = f; p = true; }
    return p;
}
bool FormCancel(const char* label, const ImVec2& size) {
    bool p = ImGui::Button(label, size);
    if (p || (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled)) return p;
    const int f = ImGui::GetFrameCount();
    ImGuiWindow* m = FormTopModal();
    if (g_formEscUsed != f && InFormNow() && m && !g_guardedNow.count(m->ID) && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { g_formEscUsed = f; p = true; }
    return p;
}
static void FormTab(bool back) {                         // the same as pressing Tab / Shift+Tab (next frame)
    ImGuiIO& io = ImGui::GetIO();
    if (back) io.AddKeyEvent(ImGuiMod_Shift, true);
    io.AddKeyEvent(ImGuiKey_Tab, true); io.AddKeyEvent(ImGuiKey_Tab, false);
    if (back) io.AddKeyEvent(ImGuiMod_Shift, false);
}
void FormKeysFrame() {
    if (g_formEnterMuted && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
        g_formEnterUsed = ImGui::GetFrameCount(); g_formEnterMuted = false; }
    g_guardedLast.swap(g_guardedNow); g_guardedNow.clear();
    ImGuiContext& g = *GImGui;
    ImGuiWindow* m = FormTopModal();
    if (!m || g.IO.KeyCtrl || g.IO.KeyAlt) return;
    const bool up = ImGui::IsKeyPressed(ImGuiKey_UpArrow), down = ImGui::IsKeyPressed(ImGuiKey_DownArrow);
    const bool left = ImGui::IsKeyPressed(ImGuiKey_LeftArrow), right = ImGui::IsKeyPressed(ImGuiKey_RightArrow);
    if (!(up || down || left || right)) return;
    if (!g.ActiveId) { if (up || down) FormTab(up); return; }               // nothing being written: ↑ ↓ go into the fields
    if (!g.ActiveIdWindow || g.ActiveIdWindow->RootWindow != m) return;
    ImGuiInputTextState* st = ImGui::GetInputTextState(g.ActiveId);
    if (!st || (st->Flags & ImGuiInputTextFlags_Multiline)) return;         // a note: the arrows move in its text
    if (up || down) { FormTab(up); return; }
    if (st->HasSelection() || g.IO.KeyShift) return;
    if (left && st->GetCursorPos() == 0) FormTab(true);
    else if (right && st->GetCursorPos() >= st->TextLen) FormTab(false);
}

static std::map<std::string, bool> g_discardAsk;
// A dialog follows its content (grows and shrinks with it, like before) until the user drags its edge or corner;
// from then on it keeps the user's size, until it is closed and opened again.
struct ModalFit { bool manual = false, moved = false; ImVec2 set = ImVec2(0, 0); bool fitting = false; };
static std::unordered_map<ImGuiID, ModalFit> g_modalFit;
static ImGuiWindow* g_fitPending = nullptr;
void FitModalOnOpen(const char* name) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 maxSz(vp->WorkSize.x, vp->WorkSize.y * 0.95f);
    const bool asked = (g.NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasSize) != 0;
    const ImVec2 askedSz = asked ? g.NextWindowData.SizeVal : ImVec2(0, 0);
    ImGuiWindow* w = ImGui::FindWindowByName(name);
    g_fitPending = nullptr;
    if (!w || !w->WasActive) {                     // opening: fit the content (or the size its code asked for)
        if (w) g_modalFit[w->ID] = ModalFit{};
        if (!asked) ImGui::SetNextWindowSize(ImVec2(0, 0), ImGuiCond_Always);
        else ImGui::SetNextWindowSize(askedSz, ImGuiCond_Always);
        if (!(g.NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasPos)) ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    } else {
        ModalFit& f = g_modalFit[w->ID];
        if (!f.manual) {                           // still following its content
            ImVec2 fit = ImGui::CalcWindowNextAutoFitSize(w);
            if (askedSz.x > 0) fit.x = std::max(fit.x, askedSz.x);
            if (askedSz.y > 0) fit.y = std::max(fit.y, askedSz.y);
            fit.x = std::min(fit.x, maxSz.x); fit.y = std::min(fit.y, maxSz.y);
            ImGui::SetNextWindowSize(fit, ImGuiCond_Always);
            f.set = fit; f.fitting = true; g_fitPending = w;
            if (!f.moved && !(g.NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasPos)) ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));   // stays centred as it grows
        } else if (asked) g.NextWindowData.HasFlags &= ~ImGuiNextWindowDataFlags_HasSize;   // the user's size wins over the code's
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(320, 120), maxSz);
}
void FitModalAfterBegin() {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    if (w != g_fitPending) return;
    g_fitPending = nullptr;
    ModalFit& f = g_modalFit[w->ID];
    if (ImGui::GetCurrentContext()->MovingWindow == w) f.moved = true;      // the user moved it: it stays where he put it
    if (f.fitting && (std::fabs(w->SizeFull.x - f.set.x) > 1.5f || std::fabs(w->SizeFull.y - f.set.y) > 1.5f) &&
        ImGui::GetCurrentContext()->ActiveId != 0) f.manual = true;          // the user dragged it: keep his size from now on
    f.fitting = false;
}
bool BeginModalFit(const char* name, bool* open, ImGuiWindowFlags flags) {
    FitModalOnOpen(name);
    const bool r = ImGui::BeginPopupModal(name, open, flags);
    if (r) FitModalAfterBegin();
    return r;
}

bool BeginGuardedModal(const char* name, bool& show, ImGuiWindowFlags flags,
                              const std::function<std::vector<FieldDiff>()>& changes) {
    bool xOpen = true;
    // never taller than the window: long dialogs scroll instead of hiding their buttons below the screen
    ImGuiViewport* gvp = ImGui::GetMainViewport();
    (void)gvp; FitModalOnOpen(name);
    bool began = ImGui::BeginPopupModal(name, &xOpen, flags);
    bool& asking = g_discardAsk[name];
    if (began) { FitModalAfterBegin(); g_guardedNow.insert(ImGui::GetCurrentWindow()->ID); }      // its Esc is its own (it may ask about changes)
    if (!began) {
        if (show && !xOpen) {                                  // X was pressed
            if (changes && !changes().empty()) { ImGui::OpenPopup(name); asking = true; }
            else { show = false; asking = false; }
        }
        return false;
    }
    if (!asking && ImGui::IsKeyPressed(ImGuiKey_Escape, false) &&
        ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
        if (changes && !changes().empty()) asking = true;
        else { show = false; ImGui::CloseCurrentPopup(); }
    }
    if (asking) {
        const char* dn = "Απόρριψη αλλαγών;###discard";
        if (!ImGui::IsPopupOpen(dn)) ImGui::OpenPopup(dn);
        bool dOpen = true;
        ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
        if (BeginModalFit(dn, &dOpen, ImGuiWindowFlags_None)) {
            ImGui::TextWrapped("Έχετε κάνει αλλαγές που δεν έχουν αποθηκευτεί. Να απορριφθούν;");
            auto diffs = changes ? changes() : std::vector<FieldDiff>();
            if (ImGui::BeginTable("discarddiff", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn("Πεδίο"); ImGui::TableSetupColumn("Αποθηκευμένο"); ImGui::TableSetupColumn("Τώρα");
                ImGui::TableHeadersRow();
                for (auto& d : diffs) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0); CellText(d.field.c_str());
                    ImGui::TableSetColumnIndex(1); ImGui::TextColored(ImVec4(0.8f,0.4f,0.4f,1), "%s", ShowDate(d.oldVal).c_str());
                    ImGui::TableSetColumnIndex(2); ImGui::TextColored(ImVec4(0.4f,0.8f,0.4f,1), "%s", ShowDate(d.newVal).c_str());
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();
            if (ImGui::Button("Απόρριψη αλλαγών", ImVec2(170, 0))) { show = false; asking = false; ImGui::CloseCurrentPopup(); }
            ImGui::SameLine();
            if (ImGui::Button("Συνέχεια επεξεργασίας", ImVec2(190, 0))) { asking = false; ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        } else if (!dOpen) {
            asking = false;                                     // X on the question = keep editing
        }
        if (!show) ImGui::CloseCurrentPopup();
    }
    return true;
}
void RequestConfirm(const std::string& title, std::vector<FieldDiff> diffs, std::function<void()> onConfirm) {
    g_confirm.requested = true;
    g_confirm.title = title;
    g_confirm.diffs = std::move(diffs);
    if (!kReceipts) g_confirm.diffs.erase(std::remove_if(g_confirm.diffs.begin(), g_confirm.diffs.end(), [](const FieldDiff& d) {      // BM_RECEIPTS off
        return d.field == "Απόδειξη" || d.field == "Παραστατικό συνεργάτη"; }), g_confirm.diffs.end());
    g_confirm.onConfirm = std::move(onConfirm);
}

static struct { bool requested = false, open = false; std::string title, text; } g_notice;
void ShowNotice(const std::string& title, const std::string& text) { g_notice.requested = true; g_notice.title = title; g_notice.text = text; }
static void DrawNoticeModal() {
    if (g_notice.requested) { ImGui::OpenPopup("Ειδοποίηση"); g_notice.requested = false; g_notice.open = true; }
    if (!g_notice.open) return;
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
    if (BeginModalFit("Ειδοποίηση", nullptr, ImGuiWindowFlags_None)) {
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.35f, 1.0f), "%s", ShowDate(g_notice.title).c_str());
        ImGui::Separator();
        ImGui::TextWrapped("%s", ShowDate(g_notice.text).c_str());
        ImGui::Spacing();
        if (FormButton("OK", ImVec2(150, 0))) { g_notice.open = false; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    } else g_notice.open = false;
}
void DeleteButtonBottomRight(const char* label, const std::string& what, const std::string& name, const std::function<std::string()>& blocked,
                             const std::function<std::string()>& doIt, const std::function<void()>& closeDialog) {
    const float w = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SameLine(); ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - w));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.18f, 0.18f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.70f, 0.22f, 0.22f, 1.0f));
    const bool hit = ImGui::Button(label);
    ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ζητά δύο επιβεβαιώσεις");
    if (!hit) return;
    const std::string why = blocked ? blocked() : std::string();
    if (!why.empty()) { ShowNotice("Δεν γίνεται: " + what, why); return; }
    if (closeDialog) closeDialog();
    if (ImGui::GetCurrentWindow()->Flags & ImGuiWindowFlags_Popup) ImGui::CloseCurrentPopup();
    const std::string l = label, wh = what, nm = name; auto act = doIt;
    RequestConfirm(l + ": " + nm, { { wh, nm, "(διαγραφή)" } }, [l, wh, nm, act]() {
        RequestConfirm("Σίγουρα; Δεύτερη επιβεβαίωση. " + l + ": " + nm, { { wh, nm, "(διαγραφή)" } }, [l, act]() {
            const std::string err = act ? act() : std::string();
            if (!err.empty()) ShowNotice("Δεν έγινε: " + l, err);
        });
    });
}

void DrawConfirmModal() {
    DrawNoticeModal();
    if (g_confirm.requested) {
        ImGui::OpenPopup("Επιβεβαίωση");
        g_confirm.requested = false;
        g_confirm.open = true;
    }
    if (!g_confirm.open) return;
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Appearing);
    if (BeginGuardedModal("Επιβεβαίωση", g_confirm.open, ImGuiWindowFlags_None)) {
        ImGui::TextWrapped("%s", ShowDate(g_confirm.title).c_str());
        ImGui::Separator();
        if (ImGui::BeginTable("diff", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Πεδίο");
            ImGui::TableSetupColumn("Πριν");
            ImGui::TableSetupColumn("Μετά");
            ImGui::TableHeadersRow();
            for (auto& d : g_confirm.diffs) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); CellText(d.field.c_str());
                ImGui::TableSetColumnIndex(1); ImGui::TextColored(ImVec4(0.8f,0.4f,0.4f,1), "%s", ShowDate(d.oldVal).c_str());
                ImGui::TableSetColumnIndex(2); ImGui::TextColored(ImVec4(0.4f,0.8f,0.4f,1), "%s", ShowDate(d.newVal).c_str());
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
        if (FormButton("Επιβεβαίωση", ImVec2(150, 0))) {
            auto f = std::move(g_confirm.onConfirm); g_confirm.onConfirm = nullptr;
            g_confirm.open = false;
            if (f) f();          // (it may ask a second confirmation: RequestConfirm again)
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Ακύρωση", ImVec2(150, 0))) {
            g_confirm.open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}


// ---------------------------------------------------------------------------
// One look everywhere: money "1.234,56 €", dates "12.10.2026", and colours with a fixed meaning.
// ---------------------------------------------------------------------------
std::string Eur(double v) {
    long long c = ToCents(v);
    bool neg = c < 0; if (neg) c = -c;
    std::string whole = std::to_string(c / 100), g;
    for (size_t i = 0; i < whole.size(); i++) { if (i && (whole.size() - i) % 3 == 0) g += '.'; g += whole[i]; }
    char b[48]; std::snprintf(b, sizeof(b), "%s%s,%02lld €", neg ? "-" : "", g.c_str(), c % 100);
    return b;
}
std::string DateGr(const std::string& iso) { return ShowDate(iso); }
std::string DateGr(int y, int m, int d) { char b[16]; std::snprintf(b, sizeof(b), "%02d.%02d.%04d", d, m, y); return b; }
static GLFWwindow* g_glfwWindow = nullptr;
GLFWwindow* MainWindow() { return g_glfwWindow; }
void SetMainWindow(GLFWwindow* w) { g_glfwWindow = w; }
// A section title that is easy to find with the eye: tinted bar, accent stripe, larger accent text. Returns where the text ends.
ImVec2 SectionTitle(const char* label) {
    ImGui::Spacing();
    ImVec2 p = ImGui::GetCursorScreenPos(); float w = ImGui::GetContentRegionAvail().x;
    ImVec2 ts = ImGui::CalcTextSize(label);
    float h = ts.y + 10.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(40, 100, 150, 85), 3.0f);
    dl->AddRectFilled(p, ImVec2(p.x + 5.0f, p.y + h), IM_COL32(90, 205, 245, 255), 3.0f);
    dl->AddText(ImVec2(p.x + 14.0f, p.y + 5.0f), IM_COL32(205, 238, 255, 255), label);
    ImGui::Dummy(ImVec2(w, h + 3.0f));
    return ImVec2(p.x + 14.0f + ts.x + 10.0f, p.y + 2.0f);
}
// Red hint after a money text field that does not parse. Returns whether it is valid.
bool MoneyFieldHint(const TextBuf& b) {
    double v = 0.0;
    bool ok = ParseMoney(b.str(), v);
    if (!ok) { ImGui::SameLine(); ImGui::TextColored(kInvalidMoneyCol, "μη έγκυρο ποσό (π.χ. 12,50)"); }
    return ok;
}

// Drop-in for ImGui::InputDouble on money: while focused it keeps the typed text, otherwise it
// shows the value as 0.00. *v only changes to a valid, cent-exact amount. Returns true on change.
bool InputMoney(const char* label, double* v) {
    static std::map<ImGuiID, std::string> editing;   // text of the field(s) currently being typed in
    ImGuiID id = ImGui::GetID(label);
    auto it = editing.find(id);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%s", it != editing.end() ? it->second.c_str() : FormatMoney(*v).c_str());
   UiInputNumber(label, buf, sizeof(buf));
    bool changed = false;
    if (ImGui::IsItemActive()) {
        editing[id] = buf;
        double parsed = 0.0;
        if (ParseMoney(buf, parsed)) {
            if (ToCents(parsed) != ToCents(*v)) { *v = parsed; changed = true; }
        } else if (buf[0]) {
            ImGui::SameLine(); ImGui::TextColored(kInvalidMoneyCol, "μη έγκυρο ποσό");
        }
    } else {
        editing.erase(id);
    }
    return changed;
}

AppState g_app;

std::string SeriesLabel(const std::string& s) { return s == "A" ? "Α" : s == "P" ? "Π" : s; }

// A charge line's label: the service, marked when the line is one resident's share of a joint charge.
std::string ChargeLabel(const Payment& p) {
    std::string s = g_app.serviceLabel(p.service_id);
    if (p.joint_op_id > 0) s += "  [Κοινόχρηστο]";
    if (p.contract_id > 0) s += "  [Σύμβαση]";
    if (p.used_offer_id > 0) s += "  [Προσφορά: " + p.used_offer_name + "]";
    return s;
}

// A value computed from the database that is recomputed only when the data changed (any write on the
// connection), the caller's key changed (filters, selection), or the user pressed a refresh button.
// Wrap every screen's heavy computation in one of these: an unchanged screen then costs nothing per frame.
static long long g_frameDataVersion = -1;
long long FrameDataVersion() { return g_frameDataVersion; }
void SetFrameDataVersion(long long v) { g_frameDataVersion = v; }          // the database's version when this frame began

// =====================================================================================================
// ATTACHMENTS -- photos / videos / PDFs on receipts, payments, clients, buildings.
// Files arrive by drag & drop onto a «Συνημμένα» panel or through «Προσθήκη αρχείου…». They are copied into the
// database folder (content-addressed); the original can be moved or deleted afterwards.
// =====================================================================================================
static std::vector<std::string> g_droppedFiles;          // filled by the GLFW drop callback
static bool g_dropConsumed = false;
static std::string g_dropHint;
static double g_dropHintUntil = 0;
static int g_dropFrame = -1;                              // frame the files arrived in

void OnFilesDropped(GLFWwindow*, int count, const char** paths) {
    for (int i = 0; i < count; i++) g_droppedFiles.push_back(paths[i]);
    g_dropConsumed = false;
    g_dropFrame = -1;
}

#ifdef _WIN32
static std::vector<std::string> PickFilesDialogWin32() {
    std::vector<std::string> out;
    HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool weInitialized = SUCCEEDED(hrInit);
    if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE) return out;
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
        DWORD opts = 0; dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
        dlg->SetTitle(L"Επιλογή αρχείων για επισύναψη");
        if (SUCCEEDED(dlg->Show(nullptr))) {
            IShellItemArray* items = nullptr;
            if (SUCCEEDED(dlg->GetResults(&items))) {
                DWORD n = 0; items->GetCount(&n);
                for (DWORD i = 0; i < n; i++) {
                    IShellItem* it = nullptr;
                    if (FAILED(items->GetItemAt(i, &it))) continue;
                    PWSTR w = nullptr;
                    if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &w))) {
                        int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
                        std::string b(len, '\0'); WideCharToMultiByte(CP_UTF8, 0, w, -1, b.data(), len, nullptr, nullptr);
                        out.push_back(b.c_str());
                        CoTaskMemFree(w);
                    }
                    it->Release();
                }
                items->Release();
            }
        }
        dlg->Release();
    }
    if (weInitialized) CoUninitialize();
    return out;
}
#endif

// Native file picker. Linux: zenity if installed (ok=false when it isn't, so the caller asks for a path instead).
static std::vector<std::string> PickFiles(bool& ok) {
    ok = true;
#ifdef _WIN32
    return PickFilesDialogWin32();
#else
    std::vector<std::string> out;
    if (std::system("command -v zenity >/dev/null 2>&1") != 0) { ok = false; return out; }
    FILE* f = popen("zenity --file-selection --multiple --separator='\n' --title='Επιλογή αρχείων' 2>/dev/null", "r");
    if (!f) { ok = false; return out; }
    char line[4096];
    while (fgets(line, sizeof(line), f)) { std::string l = line; while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back(); if (!l.empty()) out.push_back(l); }
    pclose(f);
    return out;
#endif
}

static Attachment g_viewAttachment;
static bool g_showAttachmentViewer = false;
static ImageView g_imageView;
static VideoView g_videoView;
static std::string g_viewerError;

static void OpenAttachmentViewer(const Attachment& a) {
    g_viewAttachment = a; g_showAttachmentViewer = true; g_viewerError.clear();
    g_imageView.Close(); g_videoView.Close();
    std::string path = g_app.conn->attachmentFullPath(a);
    if (a.kind == "image") g_imageView.Open(path, g_viewerError);
    else if (a.kind == "video" && VideoView::Available()) g_videoView.Open(path, g_viewerError);
}

static std::string HumanSize(long long b) {
    char buf[32];
    if (b < 1024) std::snprintf(buf, sizeof(buf), "%lld B", b);
    else if (b < 1024 * 1024) std::snprintf(buf, sizeof(buf), "%.0f KB", b / 1024.0);
    else std::snprintf(buf, sizeof(buf), "%.1f MB", b / (1024.0 * 1024.0));
    return buf;
}

// «Συνημμένα» section for one record. Takes dropped files while the mouse is over it.
void DrawAttachmentsPanel(const char* entity, int entityId) {
    if (entityId <= 0) return;
    ImGui::PushID(entity); ImGui::PushID(entityId);
    std::vector<Attachment> list = g_app.conn->getAttachments(entity, entityId);   // one indexed query
    SectionTitle(("Συνημμένα (" + std::to_string(list.size()) + ")").c_str());
    ImGui::BeginChild("attpanel", ImVec2(0, 0), ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY);
    bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem |
                                          ImGuiHoveredFlags_AllowWhenBlockedByPopup);
    auto addFiles = [&](const std::vector<std::string>& files) {
        int ok = 0;
        for (auto& f : files) if (g_app.conn->addAttachment(entity, entityId, f, "") > 0) ok++;
        g_dropHint = std::to_string(ok) + " από " + std::to_string(files.size()) + " αρχεία επισυνάφθηκαν";
        g_dropHintUntil = ImGui::GetTime() + 4;
    };
    if (hovered && !g_droppedFiles.empty() && !g_dropConsumed) {
        std::vector<std::string> files; files.swap(g_droppedFiles);
        g_dropConsumed = true;
        addFiles(files);
    }
    static TextBuf manualPath; static bool askPath = false;
    if (ImGui::SmallButton("+ Προσθήκη αρχείου…")) {
        bool ok = true; auto files = PickFiles(ok);
        if (!ok) askPath = true; else if (!files.empty()) addFiles(files);
    }
    ImGui::SameLine(); ImGui::TextDisabled("ή σύρετε φωτογραφίες / βίντεο / PDF εδώ");
    if (askPath) {
        ImGui::SetNextItemWidth(360);
        UiInputTextWithHint("##path", "διαδρομή αρχείου", manualPath.data, sizeof(manualPath.data));
        ImGui::SameLine();
        if (ImGui::SmallButton("Επισύναψη") && !manualPath.str().empty()) { addFiles({manualPath.str()}); manualPath.set(""); askPath = false; }
    }
    for (auto& a : list) {
        ImGui::PushID(a.id);
        const char* tag = a.kind == "image" ? "[εικόνα]" : a.kind == "video" ? "[βίντεο]" : a.kind == "pdf" ? "[PDF]" : "[αρχείο]";
        ImGui::TextDisabled("%s", tag); ImGui::SameLine();
        if (ImGui::Selectable(a.file_name.c_str(), false, 0, ImVec2(260, 0))) OpenAttachmentViewer(a);
        ImGui::SameLine(); ImGui::TextDisabled("%s · %s", HumanSize(a.size_bytes).c_str(), ShowDate(a.created_at).c_str());
        if (std::string(entity) != "receipt") {                // receipt evidence can't be removed
            ImGui::SameLine();
            static TextBuf reason;
            if (ImGui::SmallButton("Αφαίρεση…")) { reason.set(""); ImGui::OpenPopup("rmatt"); }
            if (ImGui::BeginPopup("rmatt")) {
                ImGui::Text("Αφαίρεση «%s»", a.file_name.c_str());
                ImGui::TextDisabled("Μένει στο ιστορικό. Χρειάζεται αιτιολογία.");
                ImGui::SetNextItemWidth(300); UiInputText("##why", reason.data, sizeof(reason.data));
                ImGui::BeginDisabled(reason.str().size() < 3);
                if (ImGui::Button("Αφαίρεση")) { g_app.conn->removeAttachment(a.id, reason.str()); ImGui::CloseCurrentPopup(); }
                ImGui::EndDisabled();
                ImGui::EndPopup();
            }
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::PopID(); ImGui::PopID();
}

void DrawAttachmentViewer() {
    // files dropped outside any «Συνημμένα» panel: after one full frame unclaimed, explain where to drop them
    if (!g_droppedFiles.empty()) {
        if (g_dropFrame < 0) g_dropFrame = ImGui::GetFrameCount();
        else if (ImGui::GetFrameCount() > g_dropFrame + 1) {
            g_droppedFiles.clear();
            g_dropHint = "Σύρετε τα αρχεία πάνω σε μια ενότητα «Συνημμένα» (απόδειξη, πληρωμή ή πελάτη).";
            g_dropHintUntil = ImGui::GetTime() + 5;
        }
    }
    if (!g_dropHint.empty() && ImGui::GetTime() < g_dropHintUntil) {
        ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + 50), ImGuiCond_Always, ImVec2(0.5f, 0));
        ImGui::Begin("##drophint", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings);
        CellText(g_dropHint.c_str());
        ImGui::End();
    }
    if (!g_showAttachmentViewer) { if (g_imageView.IsOpen()) g_imageView.Close(); if (g_videoView.IsOpen()) g_videoView.Close(); return; }
    const Attachment& a = g_viewAttachment;
    ImGui::SetNextWindowSize(ImVec2(900, 640), ImGuiCond_FirstUseEver);
    std::string title = a.file_name + "###attviewer";
    if (ImGui::Begin(title.c_str(), &g_showAttachmentViewer, ImGuiWindowFlags_NoCollapse)) {
        std::string path = g_app.conn->attachmentFullPath(a);
        ImGui::TextDisabled("%s · προστέθηκε %s", HumanSize(a.size_bytes).c_str(), ShowDate(a.created_at).c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Άνοιγμα με εφαρμογή συστήματος")) OpenWithSystem(path);
        ImGui::SameLine();
        if (ImGui::SmallButton("Εμφάνιση στον φάκελο")) RevealInFolder(path);
        if (!g_viewerError.empty()) ImGui::TextColored(kInvalidMoneyCol, "%s", g_viewerError.c_str());
        if (a.kind == "image" && g_imageView.IsOpen()) g_imageView.Draw();
        else if (a.kind == "video" && g_videoView.IsOpen()) g_videoView.Draw(ImGui::GetIO().DeltaTime);
        else if (a.kind == "video") ImGui::TextWrapped("Η αναπαραγωγή μέσα στην εφαρμογή δεν είναι διαθέσιμη σε αυτή την έκδοση. Χρησιμοποιήστε «Άνοιγμα με εφαρμογή συστήματος».");
        else ImGui::TextWrapped("Αυτός ο τύπος αρχείου ανοίγει με την εφαρμογή του συστήματος.");
    }
    ImGui::End();
}


// ---------------------------------------------------------------------------
// Card helpers
// ---------------------------------------------------------------------------

bool BeginCard(const char* id, ImVec2 size, bool noScroll) {
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGuiChildFlags  childFlags = ImGuiChildFlags_Border;
    // NoScrollbar hides the bar; NoScrollWithMouse is what actually stops
    // ImGui from scrolling the child on wheel events. Both are needed when
    // the caller wants a truly frozen card (day banners, timeline rows).
    ImGuiWindowFlags winFlags = noScroll
        ? (ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)
        : 0;
    bool open = ImGui::BeginChild(id, size, childFlags, winFlags);
    return open;
}

void EndCard() {
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
}

void CardWrapNext(float cardWidth) {
    float avail = ImGui::GetContentRegionAvail().x;
    ImGuiStyle& style = ImGui::GetStyle();
    float lastX2 = ImGui::GetItemRectMax().x;
    float nextX2 = lastX2 + style.ItemSpacing.x + cardWidth;
    if (nextX2 < ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x)
        ImGui::SameLine();
}


const char* KindLabel(const std::string& k) { return k == "building" ? "Πολυκατοικία" : (k == "business" ? "Επιχείρηση" : "Ιδιώτης"); }
ImVec4 KindColor(const std::string& k) { return k == "building" ? ImVec4(0.95f, 0.75f, 0.45f, 1) : (k == "business" ? ImVec4(0.75f, 0.65f, 1.0f, 1) : ImVec4(0.55f, 0.85f, 1.0f, 1)); }

// ASCII-case-insensitive substring test (matches the app-wide search behaviour;
// Greek is stored uppercase, so byte-exact match on Greek is what we want).
// Fold text for searching: ASCII lower-cased; Greek lower/upper case, accents and the
// final sigma are all mapped to one unaccented capital, so "παπαδοπουλος" matches
// "ΠΑΠΑΔΟΠΟΥΛΟΣ" and "ελενη" matches "Ελένη".

bool SubstrCI(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return true;
    return FoldGreek(hay).find(FoldGreek(needle)) != std::string::npos;
}

// Finds the next case-insensitive occurrence of `needle` in `hay`, starting at
// `start`. Returns npos if none. Greek is stored uppercase so byte-compare is
// exact for it; ASCII-lowering handles the common Latin case.
static size_t FindCI(const std::string& hay, const std::string& needle, size_t start) {
    if (needle.empty() || hay.size() < needle.size()) return std::string::npos;
    for (size_t i = start; i + needle.size() <= hay.size(); i++) {
        bool ok = true;
        for (size_t j = 0; j < needle.size(); j++) {
            if (std::tolower((unsigned char)hay[i + j]) != std::tolower((unsigned char)needle[j])) { ok = false; break; }
        }
        if (ok) return i;
    }
    return std::string::npos;
}

bool LinkCell(const std::string& stored, const std::string& needle) {
    const std::string text = ShowDate(stored);
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    float w = std::max(8.0f, ImGui::GetContentRegionAvail().x);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.78f, 1.0f, 1.0f));
    TextHighlighted(text, needle);
    ImGui::PopStyleColor();
    ImVec2 p1 = ImVec2(p0.x + w, ImGui::GetCursorScreenPos().y);
#ifdef BM_UI_TEST
    uitest::Note(text.c_str(), p0, ImVec2(p0.x + std::min(w, ImGui::CalcTextSize(text.c_str()).x + 2), p1.y));
#endif
    bool hov = !text.empty() && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(p0, p1);
    if (hov) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::GetWindowDrawList()->AddLine(ImVec2(p0.x, p1.y - 1), ImVec2(p0.x + std::min(w, ImGui::CalcTextSize(text.c_str()).x), p1.y - 1), IM_COL32(140, 200, 255, 200));
        if (ImGui::IsMouseClicked(0)) return true;
    }
    return false;
}

void TextHighlighted(const std::string& stored, const std::string& needle) {
    const std::string text = ShowDate(stored);
    if (needle.empty()) { CellText(text.c_str()); return; }
    if (needle.empty() || text.empty()) { CellText(text.c_str()); return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 hlCol = IM_COL32(255, 220, 40, 170);
    const float lineH = ImGui::GetTextLineHeight();
    size_t pos = 0;
    bool onLine = false;
    while (pos < text.size()) {
        size_t hit = FindCI(text, needle, pos);
        if (hit == std::string::npos) hit = text.size();
        if (hit > pos) {
            if (onLine) ImGui::SameLine(0, 0);
            CellText(text.substr(pos, hit - pos).c_str());
            onLine = true;
        }
        if (hit >= text.size()) return;
        if (onLine) ImGui::SameLine(0, 0);
        std::string seg = text.substr(hit, needle.size());
        ImVec2 p  = ImGui::GetCursorScreenPos();
        ImVec2 sz = ImGui::CalcTextSize(seg.c_str());
        dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + lineH), hlCol);
        CellText(seg.c_str());
        onLine = true;
        pos = hit + needle.size();
    }
}

// Shortens to fit maxW pixels; appends "..." when truncated. Guards the card
// and table layouts from being stretched/pushed apart by an over-long value.
std::string TruncToWidth(const std::string& stored, float maxW) { const std::string s = ShowDate(stored);
    if (maxW <= 0.0f || ImGui::CalcTextSize(s.c_str()).x <= maxW) return s;
    std::string cur = s;
    while (!cur.empty() && ImGui::CalcTextSize((cur + "...").c_str()).x > maxW) {
        cur.pop_back();
        while (!cur.empty() && ((unsigned char)cur.back() & 0xC0) == 0x80) cur.pop_back();   // never cut a UTF-8 character in half
        if (!cur.empty() && ((unsigned char)cur.back() & 0xC0) == 0xC0) cur.pop_back();       // dangling lead byte
    }
    return cur + "...";
}

// ---------------------------------------------------------------------------
// ΑΠΟΘΗΚΗ (store): the items we buy from partners and use in services.
// List -> «+» a purchase (quantity x suggested cost, optional supplier + his document) -> row click = the item's card.
// ---------------------------------------------------------------------------
std::string QtyStr(double q) {
    char b[32]; std::snprintf(b, sizeof b, "%.2f", q);
    std::string s = b; while (!s.empty() && s.back() == '0') s.pop_back(); if (!s.empty() && s.back() == '.') s.pop_back();
    return s.empty() ? "0" : s;
}

// Direction/type badge: green "down" arrow for money coming in from the client,
// red "up" arrow for money the manager fronted (client owes it back). "comment"
// is not a direction anymore -- a payment's optional comment lives in its `notes`
// field, an always-visible attribute alongside the amount, not a substitute type.
// Banking-app-style restraint: green = money in, red = money out.
ImVec4 DirectionColor(const std::string& direction) {
    return direction == "out" ? kColOut : kColIn;
}
const char* DirectionBadge(const std::string& direction) {
    return direction == "out" ? "\xE2\x86\x91 Πληρωμή" // "↑ Πληρωμή"
                               : "\xE2\x86\x93 Είσπραξη"; // "↓ Είσπραξη"
}

// Status color, restrained to the same 3-4 color banking-app system: green = resolved
// (settled/real), red = overdue (leftover pre-simplification data only), neutral
// gray-blue = future (just "scheduled", not itself an alert -- the amber "needs
// attention soon" tier lives only in the notifications popup, tied to proximity to
// resolution_date, not to this general status dot). Old "pending" rows fall back to
// the same neutral tone as future since they're not urgent by themselves either.
ImVec4 StatusColor(const std::string& status) {
    if (status == "future") return ImVec4(0.60f, 0.65f, 0.72f, 1);
    if (status == "overdue") return kColOut;
    if (status == "pending") return ImVec4(0.60f, 0.65f, 0.72f, 1);
    return kColIn; // paid / resolved (default)
}


// Status in words with its colour: Προγραμματισμένη / Οφείλεται / Εξοφλήθηκε (or Πληρώθηκε for money paid out).
void StatusCell(const Payment& p) {
    // four words: in = Εξοφλήθηκε (we got paid) / Οφειλή (owed to us); out = Πληρώθηκε (we paid) / Οφειλούμενη (we owe it)
    bool open = p.status == "future" || p.balance > 0.005;
    // (we owe partners nothing any more: the purple «Οφειλούμενη» is out of the screen, kept here for if it comes back)
    // if (p.direction == "out") ImGui::TextColored(open ? kColWeOwe : kColOut, open ? "Οφειλούμενη" : "Πληρώθηκε");
    if (p.direction == "out") { if (open) ImGui::TextDisabled("—"); else ImGui::TextColored(kColOut, "Πληρώθηκε"); }
    else ImGui::TextColored(open ? kColOwed : kColIn, open ? "Οφειλή" : "Εξοφλήθηκε");
}

// User Profile. Layout, top to bottom:
//   1. Top-right "Κλείσιμο" button (the window's own X has been removed --
//      the client explicitly disliked it -- and NoCollapse removes the
//      collapse triangle).
//   2. Four stat tiles: Εισπράχθηκαν / Πληρώθηκαν / Οφείλονται / Προς πληρωμή.
//   3. Attributes section (border-boxed), with an inline "Επεξεργασία" button
//      that reuses the existing edit-user dialog.
//   4. + Νέα Υπηρεσία / + Νέα Πληρωμή buttons.
//   5. Two columns: services list on the left; for whichever service is
//      currently hovered (or was last hovered), that service's payments on
//      the right. Click a service -> open Service Detail; click a payment ->
//      open Payment Viewer.
//
// Hovered service is persisted per-user in g_profileHoveredSvc so the right
// panel does not blank out the moment the mouse crosses the divider to click
// a payment row.
// Forward declaration: StatTile is defined further down (dashboard section),
// but DrawUserProfileWindow (below) uses it. Declaring the signature here lets
// the profile function compile without moving the whole tile helper up.
// Small stat tile used across the top of the dashboard and profile windows.
// Big bold value, small label on top, optional subtitle. Both the label and
// the value auto-shrink to fit the tile's width, so a long label like
// "Οφείλονται να εισπραχθούν" or a wide value like "12345.67 €" never
// overflows when the containing window gets narrow -- the tile stays legible
// at every size, React-flex-style.
void TickMark(bool on, bool done) {
    const float s = std::floor(ImGui::GetTextLineHeight() * 0.92f); const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + s, a.y + s);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!done) { dl->AddRectFilled(a, b, on ? IM_COL32(40, 125, 215, 255) : IM_COL32(50, 56, 70, 255), 3.0f);
                 dl->AddRect(a, b, on ? IM_COL32(150, 205, 255, 255) : IM_COL32(150, 158, 175, 255), 3.0f, 0, 1.5f); }
    if (on || done) { const ImVec2 p[3] = { ImVec2(a.x + s * 0.22f, a.y + s * 0.52f), ImVec2(a.x + s * 0.42f, a.y + s * 0.73f), ImVec2(a.x + s * 0.79f, a.y + s * 0.28f) };
                      dl->AddPolyline(p, 3, done ? IM_COL32(95, 190, 125, 150) : IM_COL32(255, 255, 255, 255), 0, std::max(2.0f, s * 0.13f)); }
    ImGui::Dummy(ImVec2(s, s));
}
void StatTile(const char* label, const std::string& value, ImVec4 accent, const char* sub, ImVec2 size) {
    if (size.y > 0.0f) size.y = std::floor(size.y * std::max(1.0f, ImGui::GetFontSize() / 18.0f));      // heights are for 18 px letters: bigger letters, taller tiles
    BeginCard(label, size, true);          // a tile never scrolls inside
    float availW = ImGui::GetContentRegionAvail().x;

    // Label: shrink font if it would overflow.
    {
        float w = ImGui::CalcTextSize(label).x;
        float scale = (w > availW && w > 0.0f) ? (availW / w) : 1.0f;
        if (scale < 1.0f) ImGui::SetWindowFontScale(scale);
        ImGui::TextDisabled("%s", label);
        if (scale < 1.0f) ImGui::SetWindowFontScale(1.0f);
    }

    // Value: preferred large scale, shrunk if needed.
    {
        ImGui::PushStyleColor(ImGuiCol_Text, accent);
        float w = ImGui::CalcTextSize(value.c_str()).x;
        float scale = 1.35f;
        if (w * scale > availW && w > 0.0f) scale = availW / w;
        ImGui::SetWindowFontScale(scale);
        CellText(value.c_str());
        ImGui::SetWindowFontScale(1.0f);
        ImGui::PopStyleColor();
    }

    if (sub && sub[0]) { ImGui::PushTextWrapPos(0.0f); ImGui::TextDisabled("%s", sub); ImGui::PopTextWrapPos(); }      // long notes wrap instead of being cut
    EndCard();
}


long long DaysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}
std::string IsoFromDays(long long z) {
    z += 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = (long long)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned d = doy - (153 * mp + 2) / 5 + 1;
    unsigned m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
    char b[16]; std::snprintf(b, sizeof(b), "%04d-%02u-%02u", (int)y, m, d);
    return b;
}

// ---------------------------------------------------------------------------
// RESIDENT LEDGER: opened from a building's resident list. A separate window with
// that resident's money organised for the building context: totals, a month-by-month
// breakdown (building dues are monthly), then their services grouped by package, each
// with its own payments. Payments always stay per client; the building only gives the
// context (where the client lives).
// ---------------------------------------------------------------------------
// Week start (Monday) of an ISO date, for grouping by week.
std::string WeekStartIso(const std::string& iso) {
    std::tm t{}; t.tm_year = std::atoi(iso.substr(0, 4).c_str()) - 1900; t.tm_mon = std::atoi(iso.substr(5, 2).c_str()) - 1;
    t.tm_mday = std::atoi(iso.substr(8, 2).c_str()); t.tm_hour = 12; std::mktime(&t);
    int back = (t.tm_wday + 6) % 7; t.tm_mday -= back; std::mktime(&t);
    char b[16]; std::strftime(b, sizeof(b), "%Y-%m-%d", &t); return b;
}

// ---------------------------------------------------------------------------
// GENERAL REPORTS ("Γενικές Αναφορές") -- a summary landing page: totals, the
// progression over time (weekly / monthly / yearly), then per-service and per-client
// logistics. Only real (non-future) payments count as money moved; "Προγραμματισμένες"
// shows the future ones separately. Clicking a bar in the progression chart narrows
// every figure below it to that single period.
// ---------------------------------------------------------------------------
static long long RepDaysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}

// A database error pops up as a red bar at the bottom until it is dismissed (or 12 s pass).
static std::string g_errorText; static double g_errorUntil = 0.0;
void DrawErrorBanner() {
    std::string e = g_app.conn ? g_app.conn->takeLastError() : "";
    if (!e.empty()) { g_errorText = e; g_errorUntil = ImGui::GetTime() + 12.0; }
    if (g_errorText.empty() || ImGui::GetTime() > g_errorUntil) { g_errorText.clear(); return; }
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y - 18.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.45f, 0.10f, 0.12f, 0.96f));
    if (ImGui::Begin("##dberror", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing)) {
        CellText("Σφάλμα βάσης δεδομένων:");
        ImGui::SameLine(); ImGui::TextWrapped("%s", ShowDate(g_errorText).c_str());
        ImGui::SameLine(); if (ImGui::SmallButton("Κλείσιμο")) g_errorText.clear();
    }
    ImGui::End();
    ImGui::PopStyleColor();
}


// money that went OUT (a purchase): shown as a minus, in the cost colour
void CostCell(double v) { if (v > 0.005) ImGui::TextColored(kColOut, "%s", Eur(-v).c_str()); else ImGui::TextDisabled("—"); }

// =====================================================================================================
// OFFERS (Προσφορές) -- discounts for one client or everyone, on all services, one service or one package, for a
// limited time. They never change prices: a matching offer is suggested when charging, and can be claimed or ignored.
// =====================================================================================================
int DaysBetween(const std::string& a, const std::string& b) {        // b - a in days
    int y1, m1, d1, y2, m2, d2;
    if (std::sscanf(a.c_str(), "%d-%d-%d", &y1, &m1, &d1) != 3 || std::sscanf(b.c_str(), "%d-%d-%d", &y2, &m2, &d2) != 3) return 0;
    return (int)(RepDaysFromCivil(y2, m2, d2) - RepDaysFromCivil(y1, m1, d1));
}


// =====================================================================================================
// ΧΡΕΩΣΕΙΣ / ΑΠΟΘΕΜΑΤΙΚΟ
// A bill says "you owe us this". It stays open until money fills it: every payment, whole or part, is recorded
// with «Είσπραξη» (money in, with its receipt) or «Πληρωμή» (money out to a partner) and the bill closes only when
// nothing is left. Clients are billed one by one; a building is billed once (a κοινόχρηστο) and that total is split
// into one bill per resident, each paid and receipted on its own. The Αποθεματικό lists every movement of money.
// =====================================================================================================
// Paid / partly / not yet, as a coloured word.
void PayBadge(double due, double paid, bool future) {
    if (future) { ImGui::TextColored(kColSched, "Προγραμματισμένη"); return; }
    long long d = ToCents(due), p = ToCents(paid);
    if (p >= d && d > 0) ImGui::TextColored(kColIn, "Εξοφλήθηκε");
    else if (p > 0) ImGui::TextColored(kColOwed, "Μερικώς");
    else ImGui::TextColored(kColOut, "Απλήρωτη");
}

void MoneyCell(long long c, const ImVec4& col, bool dashIfZero) {
    if (c == 0 && dashIfZero) ImGui::TextDisabled("—"); else ImGui::TextColored(col, "%s", Eur(FromCents(c)).c_str());
}