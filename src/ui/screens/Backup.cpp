// Ρυθμίσεις → «Εξαγωγή όλων σε Excel» and «Παλιά αντίγραφα…» (one of them, or any file, becomes the open database).
#include "Ui.h"
#include "../../ExportAll.h"

void ExportEverything() {
    std::string err; const auto sheets = ExportAllSheets(*g_app.file, err);
    if (!err.empty()) { ShowNotice("Η εξαγωγή δεν έγινε", err); return; }
    SaveWorkbook("BManager " + std::filesystem::u8path(g_app.dbPath).stem().u8string(), sheets);
}

static bool g_showBackups = false;
void OpenBackupsWindow() { g_showBackups = true; }

static std::string PickDatabaseFile() {
    std::string result;
#ifdef _WIN32
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) return result;
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
        COMDLG_FILTERSPEC spec[] = { { L"Βάση δεδομένων (*.db)", L"*.db" }, { L"Όλα τα αρχεία", L"*.*" } };
        dlg->SetFileTypes(2, spec); dlg->SetTitle(L"Παλιό αντίγραφο της βάσης");
        DWORD o = 0; dlg->GetOptions(&o); dlg->SetOptions(o | FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM);
        IShellItem* it = nullptr; PWSTR w = nullptr;
        if (SUCCEEDED(dlg->Show(GetActiveWindow())) && SUCCEEDED(dlg->GetResult(&it))) {
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &w))) {
                const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
                if (n > 1) { result.assign(n, '\0'); WideCharToMultiByte(CP_UTF8, 0, w, -1, result.data(), n, nullptr, nullptr); result.pop_back(); }
                CoTaskMemFree(w); }
            it->Release(); }
        dlg->Release(); }
    if (SUCCEEDED(init)) CoUninitialize();
#endif
    return result;
}

static std::string Megabytes(long long b) { char t[32]; std::snprintf(t, sizeof t, "%.1f MB", b / 1048576.0); return t; }

static void AskRestore(const DataConn::BackupInfo& b) {
    if (g_app.conn != g_app.file) { ShowNotice("Παλιά αντίγραφα", "Πρώτα «Απευθείας στη βάση» στη σύνδεση δεδομένων: τώρα τη βάση την έχει ο server."); return; }
    if (!b.ok) { ShowNotice("Παλιά αντίγραφα", "Το αρχείο δεν είναι βάση του BManager: " + b.name); return; }
    const auto now = g_app.file->inspectBackup(g_app.dbPath);
    RequestConfirm("Το αντίγραφο γίνεται η κύρια βάση (η τωρινή κρατιέται στον φάκελο backups)", {
        { "Τελευταία αλλαγή", now.lastChange, b.lastChange }, { "Πελάτες και ένοικοι", std::to_string(now.clients), std::to_string(b.clients) },
        { "Χρεώσεις", std::to_string(now.charges), std::to_string(b.charges) }, { "Αρχείο", now.name, b.name } }, [path = b.path]() {
        std::string copy;
        if (!g_app.file->restoreBackup(path, copy)) { ShowNotice("Η βάση δεν άλλαξε", g_app.file->takeLastError()); return; }
        g_showBackups = false;
        if (!RelaunchApp()) ShowNotice("Κλείσε και άνοιξε το πρόγραμμα", "Το αντίγραφο μπήκε, αλλά το πρόγραμμα δεν ξεκίνησε μόνο του.");
        if (MainWindow()) glfwSetWindowShouldClose(MainWindow(), GLFW_TRUE); });
}

void DrawBackupsWindow() {
    static std::vector<DataConn::BackupInfo> list; static bool was = false;
    if (g_showBackups && !was) list = g_app.file->listBackups();
    was = g_showBackups; if (!g_showBackups) return;
    ImGui::SetNextWindowSize(ImVec2(860, 480), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Παλιά αντίγραφα", &g_showBackups)) {
        static ListView lv; static const ListColDef cols[] = { LC("Τελευταία αλλαγή"), LC("Αρχείο"), LC("Πελάτες"), LC("Χρεώσεις"), LC("Μέγεθος"), LCA };
        auto text = [](const DataConn::BackupInfo& b, int c) -> std::string {
            switch (c) { case 0: return b.lastChange; case 1: return b.name; case 2: return std::to_string(b.clients); case 3: return std::to_string(b.charges); case 4: return Megabytes(b.bytes); } return ""; };
        DrawMiniList("backups", lv, cols, 6, list, text, [&](const DataConn::BackupInfo& b, int c) {
            if (c < 5) { CellText(ShowDate(text(b, c)).c_str()); return; }
            ImGui::PushID(b.path.c_str()); if (ImGui::SmallButton("Να γίνει η κύρια")) AskRestore(b); ImGui::PopID(); }, [](const DataConn::BackupInfo&) {});
        if (ImGui::Button("Άλλο αρχείο…")) { const std::string p = PickDatabaseFile(); if (!p.empty()) AskRestore(g_app.file->inspectBackup(p)); }
    }
    ImGui::End();
}
