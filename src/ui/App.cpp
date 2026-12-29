// RunApp: the window, the style, the frame loop, the page switch, the windows every page can open, ui_prefs.ini.
#include "Ui.h"
static int g_ledgerTab = 0;          // 0 Χρεώσεις, 1 Πληρωμές, 2 Αποδείξεις, 3 Τιμολόγια
static int g_repPeriod = 1;          // 0 weekly, 1 monthly, 2 yearly (kept in ui_prefs.ini)
// ---------------------------------------------------------------------------
// Main loop
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Remembered view settings (column order, sort, list/card choice ...) -- stored in
// ui_prefs.ini next to the database and re-read at start, written whenever anything changes.
// ---------------------------------------------------------------------------
static std::string g_prefsPath, g_prefsLast;

static std::string PrefJoin(const std::vector<int>& v) {
    std::string s; for (size_t i = 0; i < v.size(); i++) s += (i ? "," : "") + std::to_string(v[i]); return s;
}
static std::vector<int> PrefSplit(const std::string& s) {
    std::vector<int> v; std::stringstream ss(s); std::string tok;
    while (std::getline(ss, tok, ',')) { try { v.push_back(std::stoi(tok)); } catch (...) { return {}; } }
    return v;
}
static std::string PrefSortStr(const ColSort& c) {
    std::string s; for (auto& k : c.keys) s += (s.empty() ? "" : ";") + std::to_string(k.first) + ":" + (k.second ? "1" : "0"); return s;
}
static void PrefSortParse(const std::string& s, ColSort& c, int ncols) {
    SortSpec keys; std::stringstream ss(s); std::string tok;
    while (std::getline(ss, tok, ';')) {
        size_t colon = tok.find(':'); if (colon == std::string::npos) continue;
        try { int col = std::stoi(tok.substr(0, colon)); if (col >= 0 && col < ncols) keys.push_back({ col, tok.substr(colon + 1) != "0" }); } catch (...) {}
    }
    c.keys = keys;
}
static void PrefOrderApply(const std::string& s, std::vector<int>& order) {
    auto v = PrefSplit(s);
    if (v.size() != order.size()) return;
    std::vector<int> sorted = v; std::sort(sorted.begin(), sorted.end());
    for (size_t i = 0; i < sorted.size(); i++) if (sorted[i] != (int)i) return;      // must be a permutation
    if (v.back() != (int)v.size() - 1) return;                                       // the actions column stays last
    order = v;
}
static std::string PrefsSerialize() {
    std::string s;
    auto kv = [&](const char* k, const std::string& v) { s += std::string(k) + "=" + v + "\n"; };
    kv("users_sort", PrefSortStr(UsersList().sort));          // the column order of every list: columns.ini
    kv("services_sort", PrefSortStr(ServicesList().sort));
    kv("payments_sort", PrefSortStr(PaymentsList().sort));
    kv("report_period", std::to_string(g_repPeriod));
    kv("apt_period", std::to_string(AptPeriodPref()));      kv("apt_group", AptGroupPref() ? "1" : "0");
    kv("nav_compact", NavCompact() ? "1" : "0");
    kv("winter_decor", WinterDecor() ? "1" : "0");        // Santa hat + lights on the bar          // the menu: icons only, or with their names
    { const int* q = QuickChargeCols(); kv("quick_charge_shows", PrefJoin({ q[0], q[1], q[2], q[3] })); }      // the details under who / what / partner / products
    kv("text_scale", std::to_string((int)std::lround(TextScale() * 100.0f)));      // the size of the letters, %
    return s;
}
static void PrefsLoad(const std::string& path) {
    g_prefsPath = path;
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        size_t eq = line.find('='); if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        auto flag = [&](bool& b) { b = (v != "0"); };
        auto num = [&](int& n, int lo, int hi) { try { int x = std::stoi(v); if (x >= lo && x <= hi) n = x; } catch (...) {} };
        if (k == "users_order") PrefOrderApply(v, UsersList().order);
        else if (k == "users_sort") PrefSortParse(v, UsersList().sort, UCOL_COUNT);
        else if (k == "services_order") PrefOrderApply(v, ServicesList().order);
        else if (k == "services_sort") PrefSortParse(v, ServicesList().sort, 8);
        else if (k == "payments_order") PrefOrderApply(v, PaymentsList().order);
        else if (k == "payments_sort") PrefSortParse(v, PaymentsList().sort, 9);
        else if (k == "users_residence") { bool b = true; flag(b); SetUsersShowResidencePref(b); }
        else if (k == "report_period") num(g_repPeriod, 0, 2);
        else if (k == "apt_period") { int pr = AptPeriodPref(); num(pr, 0, 4); SetAptPrefs(pr, AptGroupPref()); }
        else if (k == "apt_group") { bool b = AptGroupPref(); flag(b); SetAptPrefs(AptPeriodPref(), b); }
        else if (k == "nav_compact") { bool b = false; flag(b); SetNavCompact(b); }
        else if (k == "winter_decor") { bool b = false; flag(b); SetWinterDecor(b); }
        else if (k == "quick_charge_shows") { auto q = PrefSplit(v); if (q.size() == 4) for (int i = 0; i < 4; i++) QuickChargeCols()[i] = q[i]; }
        else if (k == "text_scale") { int pc = 100; num(pc, 60, 200); PresetTextScale(pc / 100.0f); }
    }
    g_prefsLast = PrefsSerialize();
}
static void PrefsSaveIfChanged() {
    if (g_prefsPath.empty()) return;
    std::string now = PrefsSerialize();
    if (now == g_prefsLast) return;
    std::ofstream f(g_prefsPath, std::ios::trunc);
    if (f.is_open()) { f << now; g_prefsLast = now; }
}
// One frame of the app: the page, the windows every page can open, the navigation bar.
static void DrawMainWindow() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("PropertyManagerMain", nullptr,
                  ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                  ImGuiWindowFlags_NoBringToFrontOnFocus);   // the navigation always stays on top of the page

    // Navigation: a thin icon bar along the top.
    {   // everything follows the data by itself: any change refreshes the loaded lists; a new day makes what fell due owed
        static std::string day = CurrentDateString();
        if (day != CurrentDateString()) { day = CurrentDateString(); g_app.conn->refreshDueCharges(); }
        static long long seen = g_app.conn->dataVersion();
        if (seen != g_app.conn->dataVersion()) { seen = g_app.conn->dataVersion(); g_app.reloadUsers(); g_app.reloadServices(); g_app.reloadJoint(); g_app.reloadNotes(); }
    }
    { static bool once = false; if (!once) { once = true; if (const char* e = std::getenv("BM_TEST_PAGE")) GoToPage(std::atoi(e)); } }   // tests only
    SetFrameDataVersion(g_app.conn->dataVersion());
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX(), NavBarH() + 6.0f));
    ImGui::BeginChild("pagecontent", ImVec2(0, 0), false);
    switch (CurrentPage()) {
        case PAGE_HOME:       DrawHomeScreen(); break;
        case PAGE_CLIENTS:    DrawUsersScreen(); break;
        case PAGE_BUILDINGS:
        case PAGE_APARTMENTS: DrawApartmentsScreen(); break;      // one page: buildings -> apartments -> residents
        case PAGE_SERVICES:   DrawServicesScreen(); break;
        case PAGE_HISTORY:    DrawHistoryScreen(); break;
        case PAGE_QUICKCHARGE: DrawQuickChargePage(); break;
        case PAGE_STORAGE: DrawStorageScreen(); break;
        case PAGE_JOINT:      DrawManagementScreen(); break;
        case PAGE_PACKAGES:   DrawMasterServicesScreen(); break;
        case PAGE_LEDGER:
            if (ImGui::BeginTabBar("ledger_top")) {
                if (ImGui::BeginTabItem("Χρεώσεις", nullptr, LedgerJump() ? ImGuiTabItemFlags_SetSelected : 0)) {
                    g_ledgerTab = 0;
                    DrawBillsScreen();
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Πληρωμές")) {
                    g_ledgerTab = 1;
                    if (ImGui::BeginTabBar("paymain")) {
                        if (ImGui::BeginTabItem("Πελάτες")) {
                            DrawPaymentsScreen(4);
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Συμβάσεις")) {
                            DrawPaymentsScreen(7);
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Διαχείριση")) {
                            DrawPaymentsScreen(3);
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Συνεργάτες (κόστη μας)")) {
                            DrawBillsPartners();
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Συνεργάτες πολυκατοικιών")) {
                            DrawBuildingPartnersLedger("bplp", 2);
                            ImGui::EndTabItem();
                        }
                        ImGui::EndTabBar();
                    }
                    ImGui::EndTabItem();
                }
                if (kReceipts && ImGui::BeginTabItem("Αποδείξεις")) {
                    g_ledgerTab = 2;
                    if (ImGui::BeginTabBar("rcmain")) {
                        if (ImGui::BeginTabItem("Πελάτες")) {
                            if (ImGui::Button("+ Νέα είσπραξη")) OpenRecordPayment(-1);
                            ImGui::SameLine();
                            DrawReceiptsScreen("clients");
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Συμβάσεις")) {
                            if (ImGui::Button("+ Νέα είσπραξη")) OpenRecordPayment(-1);
                            ImGui::SameLine();
                            DrawReceiptsScreen("contracts");
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Διαχείριση")) {
                            if (ImGui::Button("+ Νέα είσπραξη")) OpenRecordPayment(-1);
                            ImGui::SameLine();
                            DrawReceiptsScreen("managed");
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Συνεργάτες (πληρωμές μας)")) {
                            static std::string pf, pt; static ListModel<DataConn::PartnerJob> pm;
                            ImGui::TextDisabled("Ό,τι πληρώσαμε εμείς: σε συνεργάτες, ή χωρίς καταχωρημένο συνεργάτη (#-1). «Άνοιγμα» δείχνει τη χρέωση και τις πληρωμές της.");
                            if (DrawDateRange("rcpaydates", pf, pt)) pm.g.pager.Reset();
                            DrawPartnerJobsModel("rcpay", 0, 1, pf, pt, pm, true, std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2.4f));
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Συνεργάτες πολυκατοικιών")) {
                            DrawBuildingPartnersLedger("bplr", 2);
                            ImGui::EndTabItem();
                        }
                        ImGui::EndTabBar();
                    }
                    ImGui::EndTabItem();
                }
                if (kReceipts && ImGui::BeginTabItem("Τιμολόγια")) {      // only for partners: what they gave us for what we paid them (no split by clients / buildings / management)
                    g_ledgerTab = 3;
                    ImGui::TextDisabled("Τα τιμολόγια (και οι αποδείξεις) των συνεργατών για ό,τι τους πληρώσαμε. Καταχωρίζονται όταν πληρώνετε συνεργάτη· κλικ σε γραμμή: τα αρχεία του.");
                    DrawPartnerDocs(0);
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            LedgerJumpFrame();
            break;
        case PAGE_OFFERS:     DrawOffersScreen(); break;
        case PAGE_CONTRACTS:  DrawContractsScreen(); break;
        case PAGE_SCORING:    DrawScoringScreen(); break;
        case PAGE_SEARCH:     DrawSearchScreen(); break;
        case PAGE_NOTES:      HomeJumpToNotes(); GoToPage(PAGE_HOME); break;      // the notes are on the home page now
        case PAGE_PARTNERS:   DrawPartnersScreen(); break;
        case PAGE_SETTINGS:   DrawSettingsScreen(); break;
        case PAGE_STORY:      DrawStoryScreen(); break;
        case PAGE_DASHBOARD:
            if (ImGui::Button("◄ Πίσω στην Αρχική")) GoToPage(PAGE_HOME);
            ImGui::SameLine(); ImGui::TextDisabled("Αναλυτικά σύνολα");
            DrawDashboardScreen(); break;
        default: break;
    }
    ImGui::EndChild();
    // Each of these is driven by a global flag/id (g_show*Dialog / g_*Id) and can be
    // triggered from several different screens -- BUG THAT WAS HERE: they used to
    // also be called individually from inside those triggering screens (e.g.
    // DrawPaymentDialog() from both DrawPaymentsScreen AND DrawServiceDetailWindow),
    // so if two such screens were both "live" in the same frame (a detail window
    // open while its tab is also active), ImGui::OpenPopup/BeginPopupModal got
    // called TWICE with the same string ID in one frame -- a known ImGui footgun
    // that corrupts the shared popup-ID stack for the rest of the session (matches
    // the "close one window and then NOTHING reopens until restart" report exactly).
    // Fix: call each of these exactly once per frame, only here.
    DrawConfirmModal();
    DrawBillWindows(); DrawWholeSplitWindow();
    DrawBuildingPartnerCard();
    DrawUserProfileWindow();
    DrawContractViewWindows();
    DrawServiceDetailWindow();
    DrawPackageViewWindow();
    DrawResidentLedgerWindow();
    DrawErrorBanner();
    DrawExportNote();
    PrefsSaveIfChanged(); ColSaveIfChanged();
    DrawPaymentViewWindow();
    DrawJointViewWindow();
    DrawJointChargeDialog();
    DrawClientChargeDialog();
    DrawServiceDialog();
    DrawPaymentDialog();
    DrawPayOutDialog();
    DrawOwedWindow();
    DrawPackageChargeDialog();
    DrawResolveDialog();
    DrawReceiptViewWindow();
    DrawResidentCard();
    DrawRecordPaymentDialog();
    DrawAttachmentViewer();
    DrawPayOwnerPickPopup();
    DrawNodeGraphOverlay();
    DrawAuditLogWindow();
    DrawErrorLogWindow();
    DrawOfferDialog();
    ImGui::End();
    DrawNavBar();
}

int RunApp(DataConn* conn, const std::string& dbPath) {
    g_app.conn = g_app.file = conn;
    g_app.dbPath = dbPath;
    g_app.conn->ensureFeeService();      // the ΔΙΑΧΕΙΡΙΣΗ service is always there to charge
    if (ReadConfigSetting("data_mode") == "server") BeginServerSwitch();      // the server starts; the login comes before any data
    else g_app.reloadAll();
    PrefsLoad((std::filesystem::path(dbPath).parent_path() / "ui_prefs.ini").string());
    ColLoad((std::filesystem::path(dbPath).parent_path() / "columns.ini").u8string());

    glfwSetErrorCallback(GlfwErrorCallback);
    if (!glfwInit()) return 1;

    const char* glsl_version = "#version 130";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);   // let the OS scale the window frame on HiDPI

#ifdef BM_UI_TEST
    uitest::BeforeWindow();
#endif
    GLFWwindow* window = glfwCreateWindow(1400, 900, "PropertyManager", nullptr, nullptr);
    SetMainWindow(window);
    glfwSetWindowSizeLimits(window, 1100, 700, GLFW_DONT_CARE, GLFW_DONT_CARE);      // small enough to fit a laptop, big enough that the tables never crumple
    if (!window) return 1;
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    // Read the real DPI scale from the primary monitor (Windows: 1.0 = 100%, 1.25 = 125%, 1.5 = 150%, 2.0 = 200%).
    // The same scale is used for the font AND the style paddings so the whole UI grows together.
    float dpiX = 1.0f, dpiY = 1.0f;
    glfwGetMonitorContentScale(glfwGetPrimaryMonitor(), &dpiX, &dpiY);
    const float dpiScale = std::max(1.0f, std::max(dpiX, dpiY));

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;
    ImGui::StyleColorsDark();
    // A considered pass on top of the raw defaults: warmer/softer dark palette,
    // rounded corners instead of hard rectangles, slightly more breathing room.
    {
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowRounding = 10.0f;
        style.WindowBorderHoverPadding = 10.0f;     // every window's edges are easy to grab and drag bigger
        ImGui::GetIO().ConfigWindowsResizeFromEdges = true;
        style.ChildRounding = 8.0f;
        style.FrameRounding = 6.0f;
        style.PopupRounding = 7.0f;
        style.ScrollbarRounding = 8.0f;
        style.GrabRounding = 4.0f;
        style.TabRounding = 7.0f;
        style.ScrollbarSize = 18.0f;                // wide enough to grab with the mouse
        style.GrabMinSize = 28.0f;                  // (also the grab of sliders and of the scrollbars)
        style.TabBarBorderSize = 1.0f;
        style.SeparatorTextBorderSize = 2.0f;
        style.WindowTitleAlign = ImVec2(0.02f, 0.5f);
        style.WindowBorderSize = 1.0f;
        style.FrameBorderSize = 0.0f;
        style.WindowPadding = ImVec2(10, 10);
        style.FramePadding = ImVec2(10, 6);
        style.ItemSpacing = ImVec2(10, 8);
        style.ItemInnerSpacing = ImVec2(6, 6);
        style.CellPadding = ImVec2(8, 5);
        style.IndentSpacing = 18.0f;

        ImVec4* colors = style.Colors;
        colors[ImGuiCol_WindowBg]           = ImVec4(0.098f, 0.102f, 0.125f, 1.00f);
        colors[ImGuiCol_ChildBg]            = ImVec4(0.118f, 0.124f, 0.153f, 0.70f);
        colors[ImGuiCol_PopupBg]            = ImVec4(0.106f, 0.110f, 0.133f, 0.98f);
        colors[ImGuiCol_Border]             = ImVec4(0.27f, 0.29f, 0.36f, 0.45f);
        colors[ImGuiCol_FrameBg]            = ImVec4(0.16f, 0.17f, 0.21f, 1.00f);
        colors[ImGuiCol_FrameBgHovered]     = ImVec4(0.21f, 0.23f, 0.29f, 1.00f);
        colors[ImGuiCol_FrameBgActive]      = ImVec4(0.24f, 0.27f, 0.35f, 1.00f);
        colors[ImGuiCol_TitleBg]            = ImVec4(0.10f, 0.10f, 0.13f, 1.00f);
        colors[ImGuiCol_TitleBgActive]      = ImVec4(0.16f, 0.30f, 0.42f, 1.00f);
        colors[ImGuiCol_TitleBgCollapsed]   = ImVec4(0.09f, 0.09f, 0.11f, 1.00f);
        colors[ImGuiCol_MenuBarBg]          = ImVec4(0.12f, 0.12f, 0.15f, 1.00f);
        colors[ImGuiCol_ScrollbarBg]        = ImVec4(0.09f, 0.09f, 0.11f, 0.60f);
        colors[ImGuiCol_ScrollbarGrab]      = ImVec4(0.36f, 0.45f, 0.58f, 1.00f);
        colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.46f, 0.62f, 0.80f, 1.00f);
        colors[ImGuiCol_ScrollbarGrabActive]  = ImVec4(0.24f, 0.55f, 0.75f, 1.00f);
        colors[ImGuiCol_CheckMark]          = ImVec4(0.30f, 0.72f, 0.85f, 1.00f);
        colors[ImGuiCol_TextDisabled]       = ImVec4(0.62f, 0.66f, 0.74f, 1.00f);       // hints and notes: readable, still quieter than normal text
        colors[ImGuiCol_TextSelectedBg]     = ImVec4(0.24f, 0.55f, 0.75f, 0.45f);
        colors[ImGuiCol_SliderGrab]         = ImVec4(0.28f, 0.62f, 0.80f, 1.00f);
        colors[ImGuiCol_SliderGrabActive]   = ImVec4(0.32f, 0.70f, 0.90f, 1.00f);
        colors[ImGuiCol_Button]             = ImVec4(0.19f, 0.34f, 0.44f, 0.85f);
        colors[ImGuiCol_ButtonHovered]      = ImVec4(0.24f, 0.45f, 0.58f, 0.95f);
        colors[ImGuiCol_ButtonActive]       = ImVec4(0.20f, 0.55f, 0.70f, 1.00f);
        colors[ImGuiCol_Header]             = ImVec4(0.21f, 0.33f, 0.42f, 0.75f);
        colors[ImGuiCol_HeaderHovered]      = ImVec4(0.26f, 0.42f, 0.54f, 0.90f);
        colors[ImGuiCol_HeaderActive]       = ImVec4(0.24f, 0.48f, 0.62f, 1.00f);
        colors[ImGuiCol_Separator]          = ImVec4(0.26f, 0.27f, 0.33f, 0.65f);
        colors[ImGuiCol_SeparatorHovered]   = ImVec4(0.30f, 0.55f, 0.70f, 0.80f);
        colors[ImGuiCol_SeparatorActive]    = ImVec4(0.32f, 0.62f, 0.80f, 1.00f);
        colors[ImGuiCol_ResizeGrip]         = ImVec4(0.30f, 0.55f, 0.70f, 0.60f);
        colors[ImGuiCol_ResizeGripHovered]  = ImVec4(0.30f, 0.55f, 0.70f, 0.70f);
        colors[ImGuiCol_ResizeGripActive]   = ImVec4(0.32f, 0.62f, 0.80f, 0.95f);
        colors[ImGuiCol_Tab]                = ImVec4(0.13f, 0.15f, 0.19f, 1.00f);
        colors[ImGuiCol_TabHovered]         = ImVec4(0.24f, 0.42f, 0.54f, 0.90f);
        colors[ImGuiCol_TabActive]          = ImVec4(0.17f, 0.42f, 0.58f, 1.00f);
        colors[ImGuiCol_TabUnfocused]       = ImVec4(0.11f, 0.12f, 0.15f, 1.00f);
        colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.15f, 0.24f, 0.31f, 1.00f);
        colors[ImGuiCol_PlotLines]          = ImVec4(0.55f, 0.75f, 1.0f, 1.00f);
        colors[ImGuiCol_PlotHistogram]      = ImVec4(0.35f, 0.85f, 0.45f, 1.00f);
        colors[ImGuiCol_TableHeaderBg]      = ImVec4(0.15f, 0.20f, 0.27f, 1.00f);
        colors[ImGuiCol_TableBorderStrong]  = ImVec4(0.28f, 0.29f, 0.35f, 1.00f);
        colors[ImGuiCol_TableBorderLight]   = ImVec4(0.22f, 0.23f, 0.28f, 1.00f);
        colors[ImGuiCol_TableRowBg]         = ImVec4(1, 1, 1, 0.00f);
        colors[ImGuiCol_TableRowBgAlt]      = ImVec4(1, 1, 1, 0.05f);       // clearer stripes: easier to follow a row across
        colors[ImGuiCol_Text]               = ImVec4(0.90f, 0.92f, 0.96f, 1.00f);
        colors[ImGuiCol_TextDisabled]       = ImVec4(0.66f, 0.70f, 0.78f, 1.00f);       // hints and notes: clearly readable, still quieter than the text
        colors[ImGuiCol_TabSelectedOverline] = ImVec4(0.45f, 0.88f, 1.00f, 1.00f);
        colors[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(0.30f, 0.72f, 0.85f, 0.50f);
        colors[ImGuiCol_NavHighlight]       = ImVec4(0.30f, 0.72f, 0.85f, 0.80f);
        colors[ImGuiCol_TextSelectedBg]     = ImVec4(0.24f, 0.55f, 0.75f, 0.35f);
    }

    // The built-in ImGui font is ASCII-only, so Greek text (the app's own UI
    // labels, and any user/service/payment data typed in Greek) renders as
    // "?????". Load a system font with Greek glyph coverage instead. Segoe UI
    // ships on every Windows install and covers Greek + Latin; fall back to
    // the default font if it's somehow missing rather than failing to start.
    // NOTE: true color emoji (e.g. a bell glyph) is NOT covered by this --
    // ImGui's stb_truetype backend doesn't render color glyphs, only single-
    // color outlines, and Segoe UI Emoji is a color-only font. Any emoji used
    // in UI labels should be swapped for plain ASCII/text (e.g. "[!]" instead
    // of a bell icon) rather than relying on a font fix here.
    // 0x20A0-0x20CF = Currency Symbols block (includes the Euro sign, U+20AC) --
    // missing this was why every "€" rendered as "?" throughout the app.
    // This font-range list has repeatedly been the source of "?" glyphs whenever any
    // UI text used a symbol outside plain Latin/Greek -- Euro sign (Currency Symbols),
    // then arrow characters (Arrows block, used in direction badges), then triangles
    // (Geometric Shapes, used in the future-payments divider). Rather than keep
    // patching one symbol at a time, this now covers every block any UI text in this
    // app actually draws from.
    static const ImWchar greekRanges[] = {
        0x0020, 0x00FF, // Latin
        0x0370, 0x03FF, // Greek
        0x1F00, 0x1FFF, // Greek Extended
        0x2010, 0x2027, // General Punctuation (en/em dash, bullet, etc.)
        0x20A0, 0x20CF, // Currency Symbols (Euro sign)
        0x2190, 0x21FF, // Arrows
        0x2200, 0x22FF, // Mathematical Operators (minus sign U+2212)
        0x2300, 0x23FF, // Miscellaneous Technical (stopwatch ⏱ used on the dashboard)
        0x25A0, 0x25FF, // Geometric Shapes (triangles used in dividers)
        0
    };
    ImFontConfig fontCfg;
    fontCfg.OversampleH = 2;
    fontCfg.OversampleV = 2;
    // First font file that exists wins (ImGui asserts on a missing file, so probe first).
    static const char* kFontCandidates[] = {
        "C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
    };
    ImFont* greekFont = nullptr;
    const float baseFontPx = 18.0f * dpiScale;   // 18 at 100%, 22.5 at 125%, 27 at 150%, 36 at 200%
    for (const char* f : kFontCandidates) {
        if (!std::ifstream(f).good()) continue;
        greekFont = io.Fonts->AddFontFromFileTTF(f, baseFontPx, &fontCfg, greekRanges);
        if (greekFont) break;
    }
    if (greekFont) io.FontDefault = greekFont;

    // Scale every padding, border, rounding, scrollbar and item-spacing by the same factor
    // so the whole UI grows proportionally, not just the text.
    ImGui::GetStyle().ScaleAllSizes(dpiScale);
    SetTextScale(TextScale());                          // the size of the letters the person chose last time (ui_prefs.ini)

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    glfwSetDropCallback(window, OnFilesDropped);      // drag & drop files onto «Συνημμένα» panels
    ImGui_ImplOpenGL3_Init(glsl_version);
#ifdef BM_UI_TEST
    uitest::Init(window, dbPath);
#endif

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();

        ImGui_ImplOpenGL3_NewFrame();
#ifdef BM_UI_TEST
        if (uitest::Active()) uitest::NewFrame(window); else
#endif
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        FormKeysFrame();                                // the forms' keys: arrows between fields
        TextScaleKeys();

        PollServerSwitch();
        if (ServerLoginNeeded()) DrawServerLogin();     // through the .NET server: nothing is shown before a login
        else DrawMainWindow();

        ImGui::Render();
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.08f, 0.08f, 0.10f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
#ifdef BM_UI_TEST
        uitest::AfterRender(window);
#endif
        glfwSwapBuffers(window);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
