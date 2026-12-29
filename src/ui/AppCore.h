// The basics every screen uses: includes, the test hooks (UI_NOTE), dates, money, colours, the confirm modal,
// AppState (g_app), Cached<>, cards, attachments, the error banner.
#pragma once
// ImGui/GLFW/OpenGL3 UI shell for PropertyManager, replacing the old FLTK UI.
// Single translation unit by design (small app, keeps the FLTK->ImGui swap easy to review).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Platform.h"
#include "App.h"
#include "DataConn.h"
#include "SqliteConn.h"
#include "HttpConn.h"
#include "models/User.h"
#include "models/Service.h"
#include "models/MasterService.h"
#include "models/Payment.h"
#include "models/Note.h"
#include "Config.h"
#include "Money.h"
#include "TextFold.h"
#include "Rf.h"
#include "Seed.h"
#include "imgui.h"
#if IMGUI_VERSION_NUM >= 19100 && !defined(ImGuiChildFlags_Border)
#define ImGuiChildFlags_Border ImGuiChildFlags_Borders   // renamed in Dear ImGui 1.91
#endif
#include "imgui_impl_glfw.h"
#include "imgui_internal.h"
#include "imgui_impl_opengl3.h"
#ifdef BM_UI_TEST
#include "UiTest.h"          // the UI test copy only (tests/ui): a script drives the app with synthetic input
#define UI_NOTE(label, mn, mx) uitest::Note(label, mn, mx)       // a widget ImGui does not name to the tests (combos)
#else
#define UI_NOTE(label, mn, mx) ((void)0)
#endif
#ifdef _WIN32
#include <windows.h>
#include <GL/gl.h>
#include <shobjidl.h>
#endif
#include <GLFW/glfw3.h>

#include <vector>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <string>
#include <set>
#include <array>
#include <map>
#include <tuple>
#include <unordered_map>
#include <cstdio>
#include <cstring>
#include <functional>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <ctime>


#include "DatePicker.h"
#include "JointKinds.h"
#include "ErrorLog.h"  
#include "MediaViewer.h"
#include "XlsxWriter.h"
#ifdef _WIN32
#include <shlobj.h>
#include <shellapi.h>
#endif


// ---- BM_RECEIPTS: receipts (Αποδείξεις) and partners' documents (Τιμολόγια / παραστατικά) in the UI.
// 0 (the default for now): never drawn anywhere - no tab, no column, no form, no button, no window. Nothing is deleted: the code
// stays, the database keeps every receipt and document, and building with -DBM_RECEIPTS=1 (CMake option BM_RECEIPTS=ON) brings it all back.
#ifndef BM_RECEIPTS
#define BM_RECEIPTS 0
#endif


// ---------------------------------------------------------------------------
// Confirm-before-write modal: shows old -> new field diffs and requires an
// explicit confirm before the write actually happens. Used by every
// add/edit/delete flow, per the existing client requirement (carried
// forward from the FLTK version).
// ---------------------------------------------------------------------------
struct FieldDiff { std::string field, oldVal, newVal; };

static constexpr bool kReceipts = BM_RECEIPTS != 0;

// ---------------------------------------------------------------------------
// Small text-buffer helper for ImGui inputs
// ---------------------------------------------------------------------------
struct TextBuf {
    char data[256];
    TextBuf() { data[0] = 0; }
    void set(const std::string& s) { std::snprintf(data, sizeof(data), "%s", s.c_str()); }
    std::string str() const { return std::string(data); }
};

// ---------------------------------------------------------------------------
// Money inputs. Amounts are euros with exactly two decimals; people type "12,50" as often as
// "12.50", so plain InputDouble/atof (which stop at the comma -> 12) are never used for money.
// ---------------------------------------------------------------------------
static const ImVec4 kInvalidMoneyCol(0.95f, 0.40f, 0.35f, 1.0f);

// colours: green = money in, red = money out, orange = owed, blue-grey = scheduled, blue = clickable, grey = muted
static const ImVec4 kColIn(0.35f, 0.80f, 0.50f, 1.0f);

static const ImVec4 kColOut(0.90f, 0.40f, 0.40f, 1.0f);

static const ImVec4 kColOwed(0.95f, 0.65f, 0.25f, 1.0f);

static const ImVec4 kColSched(0.60f, 0.70f, 0.85f, 1.0f);

static const ImVec4 kColLink(0.55f, 0.78f, 1.0f, 1.0f);

static const ImVec4 kColMuted(0.55f, 0.58f, 0.65f, 1.0f);

// We no longer owe partners anything: services are only tagged with the partner who did them (settled later, Εκκαθάριση).
// Every screen of «what we owe / pay a partner» is behind this switch (the code is kept).
static const bool kWeOwePartners = false;
static const ImVec4 kColWeOwe(0.78f, 0.55f, 0.95f, 1.0f);      // what WE still owe (to partners)

// ---------------------------------------------------------------------------
// Global app state
// ---------------------------------------------------------------------------
struct AppState {
    DataConn* conn = nullptr;        // what the screens use: the file, or the server in front of it
    DataConn* file = nullptr;        // the database file itself (SqliteConn), always open
    std::string dbPath;
    HttpConn* server = nullptr;      // set when conn goes through the .NET server (it is then the same object)
    std::string serverNote;          // what happened when connecting to the server (Settings shows it)

    // cached lists (reloaded on demand). Payments are NOT held in memory: screens ask the database
    // for exactly the rows/totals they show (findPayments / paymentTotals / paymentTotalsBy).
    std::vector<User> users;
    std::vector<Service> services;
    std::vector<DataConn::JointServiceSummary> jointServices;
    std::vector<Note> notes;
    std::unordered_map<int, size_t> userIdx, serviceIdx;   // id -> position, for O(1) name lookups
    long long reloadGen = 0;                               // bumped by reloadAll(): forces cached views to recompute

    void reloadUsers() {
        users = conn->searchUsers("", 0, 1 << 30);          // all clients (was capped at 5000)
        userIdx.clear(); for (size_t i = 0; i < users.size(); i++) userIdx[users[i].id] = i;
    }
    void reloadServices() {
        services = conn->searchServices("", 0, 1 << 30);
        serviceIdx.clear(); for (size_t i = 0; i < services.size(); i++) serviceIdx[services[i].id] = i;
    }
    void reloadJoint() { jointServices = conn->getJointServices(); }
    void reloadNotes() { notes = conn->getAllNotes(); }
    void reloadAll() { reloadUsers(); reloadServices(); reloadJoint(); reloadNotes(); reloadGen++; }

    const User* user(int id) const { auto it = userIdx.find(id); return it == userIdx.end() ? nullptr : &users[it->second]; }
    mutable std::map<int, std::string> goneNames;       // deleted clients: still named in the history
    bool userIsResident(int id) const { const User* u = user(id); return u ? u->resident : conn->getUserById(id).resident; }
    std::string userName(int id) const {
        const User* u = user(id);
        if (u) return u->full_name;
        if (id > 0) {
            auto it = goneNames.find(id);
            if (it == goneNames.end()) { User g = conn->getUserById(id); it = goneNames.emplace(id, g.id > 0 ? g.full_name + " (διαγραμμένος)" : "#" + std::to_string(id)).first; }
            return it->second;
        }
        return "#" + std::to_string(id);
    }
    std::string serviceLabel(int id) const {
        auto it = serviceIdx.find(id);
        return it == serviceIdx.end() ? "#" + std::to_string(id) : services[it->second].label;
    }
};
extern AppState g_app;      // (AppCore.cpp)
// Σύνδεση δεδομένων (Settings.cpp). The file is the default; BeginServerSwitch starts the server in the background (the
// login window shows "starting" meanwhile), PollServerSwitch (every frame) finishes it, SwitchToDirect stops the server.
// While the server is used, nothing is shown before a login.
bool ServerLoginNeeded();
void DrawServerLogin();
void BeginServerSwitch();
void PollServerSwitch();
void SwitchToDirect();
long long FrameDataVersion();      // the database's version when this frame began (AppCore.cpp)
void SetFrameDataVersion(long long v);

template <class T> struct Cached {
    long long ver = -1; std::string key; T val{};
    template <class F> const T& get(const std::string& k, F&& compute) {
        long long v = g_app.conn->dataVersion() * 1000003 + g_app.reloadGen;
        if (v != ver || k != key) {
            val = compute(); key = k;
            // something was written earlier in this frame: what this was built from (another cached list) may still be the old
            // one, so it is built again next frame instead of being kept as if it were current
            ver = g_app.conn->dataVersion() != FrameDataVersion() ? -1 : v;
        }
        return val;
    }
};

// ---- AppCore.cpp ---------------------------------------------------------------------------------------------
std::string ShowDate(const std::string& s);
void CellText(const char* text, const char* textEnd = nullptr);
void GlfwErrorCallback(int error, const char* description);
std::string CurrentTimestampString();
std::string CurrentDateString();
std::string CurrentTimestampFolder();
#ifdef _WIN32
std::string PickFolderDialogWin32();
#endif
void DiffAdd(std::vector<FieldDiff>& d, const char* field, const std::string& a, const std::string& b);
// ---- the keys of every form (a modal window) --------------------------------------------------------------------------
// Enter presses the form's FormButton (its «Αποθήκευση» / «Καταχώριση» / «Επιβεβαίωση»: only when enabled, never from a
// multi-line note), Esc presses its FormCancel («Άκυρο»), ↑ / ↓ go to the previous / next field, ← / → too when the
// cursor is already at the start / end of the text. Tab / Shift+Tab as always.
bool FormButton(const char* label, const ImVec2& size = ImVec2(0, 0));
bool FormCancel(const char* label, const ImVec2& size = ImVec2(0, 0));
void FormIgnoreNextEnter();                             // the UI test driver: its next Enter only ends typing in a field, it saves nothing
void FormKeysFrame();                                   // once a frame, right after NewFrame
bool BeginGuardedModal(const char* name, bool& show, ImGuiWindowFlags flags, const std::function<std::vector<FieldDiff>()>& changes = nullptr);
// Every dialog: when it opens it fits its content (or the size its code asked for), centred; then it can be moved and resized
// freely, and what is in it follows the new size.
void FitModalOnOpen(const char* name);   // before Begin
void FitModalAfterBegin();               // right after a Begin that returned true
bool BeginModalFit(const char* name, bool* open = nullptr, ImGuiWindowFlags flags = 0);
void RequestConfirm(const std::string& title, std::vector<FieldDiff> diffs, std::function<void()> onConfirm);
// A message with one «OK» (e.g. why something cannot be done).
void ShowNotice(const std::string& title, const std::string& text);
// The delete of an edit dialog: a red button at the bottom right of the dialog. It asks twice; then doIt() (returns an
// error, "" = done). blocked(): a reason it cannot be done now ("" = it can), shown instead of asking. closeDialog()
// closes the edit dialog before the questions (the dialog's own «open» flag).
void DeleteButtonBottomRight(const char* label, const std::string& what, const std::string& name, const std::function<std::string()>& blocked,
                             const std::function<std::string()>& doIt, const std::function<void()>& closeDialog);
void DrawConfirmModal();
std::string Eur(double v);
std::string DateGr(const std::string& iso);      // the same as ShowDate
std::string DateGr(int y, int m, int d);
GLFWwindow* MainWindow();                      // the program's window
void SetMainWindow(GLFWwindow* w);
ImVec2 SectionTitle(const char* label);
bool MoneyFieldHint(const TextBuf& b);
bool InputMoney(const char* label, double* v);
std::string SeriesLabel(const std::string& s);
std::string ChargeLabel(const Payment& p);
void OnFilesDropped(GLFWwindow*, int count, const char** paths);
void DrawAttachmentsPanel(const char* entity, int entityId);
void DrawAttachmentViewer();
bool BeginCard(const char* id, ImVec2 size, bool noScroll = false);
void EndCard();
void CardWrapNext(float cardWidth);
const char* KindLabel(const std::string& k);
ImVec4 KindColor(const std::string& k);
bool SubstrCI(const std::string& hay, const std::string& needle);
bool LinkCell(const std::string& text, const std::string& needle = "");
void TextHighlighted(const std::string& text, const std::string& needle);
std::string TruncToWidth(const std::string& s, float maxW);
std::string QtyStr(double q);
ImVec4 DirectionColor(const std::string& direction);
const char* DirectionBadge(const std::string& direction);
ImVec4 StatusColor(const std::string& status);
void StatusCell(const Payment& p);
void TickMark(bool on, bool done = false);      // a tick box that is only drawn (the row's click turns it); done = paid already: a faded tick, no box
void StatTile(const char* label, const std::string& value, ImVec4 accent, const char* sub, ImVec2 size);
long long DaysFromCivil(int y, int m, int d);
std::string IsoFromDays(long long z);
std::string WeekStartIso(const std::string& iso);
void DrawErrorBanner();
void CostCell(double v);
int DaysBetween(const std::string& a, const std::string& b);
void PayBadge(double due, double paid, bool future = false);
void MoneyCell(long long c, const ImVec4& col, bool dashIfZero = true);
