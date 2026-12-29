void OpenContractForPackage(int pkgId);
// Χρέωση: charge in two moves.
#include "Ui.h"
// =====================================================================================================
// ΣΥΝΤΟΜΕΥΣΗ ΧΡΕΩΣΗΣ: charging in two moves on one spacious page. Left: who we charge (search over every attribute; the clients
// charged most recently to start with). Right: what we charge (a service, a package; a contract is made on its own page).
// Then «Χρέωση ►» opens the usual charge dialog for that client and that service / package.
// =====================================================================================================
// The rows of a search, read once when it changes; the list pages them like every other list.
template <class T> struct QcPages {
    std::string key; std::vector<T> rows; bool done = false, started = false;
    static constexpr int kPage = 1000000;
    void reset(const std::string& k) { if (k != key || !started) { key = k; rows.clear(); done = false; started = false; } }
    template <class F> void more(F&& fetch) { auto v = fetch((int)rows.size(), kPage); if ((int)v.size() < kPage) done = true; for (auto& x : v) rows.push_back(std::move(x)); }
    template <class F> void first(F&& fetch) { if (!started) { started = true; more(fetch); } }
    template <class F> void tail(F&& fetch, float rowH) {       // call inside the scrolling child, after the rows
        if (done) return;
        ImGui::TextDisabled("φόρτωση…");
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - rowH * 4) more(fetch);
    }
};
// the words of a search, each lit where it matches
static std::vector<std::string> QcWords(const std::string& q) {
    std::vector<std::string> v; std::string w;
    for (char ch : q) { if (ch == ' ' || ch == '\t') { if (!w.empty()) v.push_back(w); w.clear(); } else w += ch; }
    if (!w.empty()) v.push_back(w);
    return v;
}
// A result list as a table of every attribute (like the clients' list): matches lit in yellow in whatever column they are.
// cols: header and width; cell(row, col) gives the text; a click anywhere on a row picks it.
template <class T, class Cell, class Pick>
static void QcTable(const char* id, const std::vector<std::pair<const char*, float>>& cols, const std::vector<T>& rows, const std::vector<std::string>& nd,
                    Cell&& cell, Pick&& pick, const std::function<void()>& tail) {
    const float rowH = ImGui::GetFrameHeight();
    ImGui::BeginChild(id, ImVec2(0, std::max(rowH * 5, ImGui::GetContentRegionAvail().y - 10.0f)), ImGuiChildFlags_Border, ImGuiWindowFlags_HorizontalScrollbar);
    // the results on the list module (sort, filters, Excel); the words searched stay lit; a click on a row picks it
    static std::map<std::string, std::vector<ListColDef>> defs; static std::map<std::string, ListView> views;
    auto& cd = defs[id]; if ((int)cd.size() != (int)cols.size()) { cd.clear(); for (auto& c : cols) cd.push_back({ c.first, ImGuiTableColumnFlags_WidthFixed, c.second, true }); }
    ListView& g = views[id];
    if (g.order.empty()) for (int c = 0; c < (int)cols.size(); c++) g.order.push_back(c);
    DrawMiniList((std::string(id) + "_list").c_str(), g, cd.data(), (int)cd.size(), rows,
        [&](const T& r, int c) -> std::string { return cell(r, c); },
        [&](const T& r, int c) { const std::string t = cell(r, c); if (t.empty()) { ImGui::TextDisabled("—"); return; }
            SqText(TruncToWidth(t, ImGui::GetContentRegionAvail().x), nd);
            UI_NOTE(t.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax()); },      // (for the screen tests: where this text is)
        [&](const T& r) { pick(r); });
    if (tail) tail();
    ImGui::EndChild();
}
// the page's choices, kept between visits; a card's «Χρέωση» fills one of them and comes here
static int qc_who = -1, qc_kind = -1, qc_svc = -1, qc_pkg = -1;
static char qc_qWho[128] = "", qc_qWhat[128] = "";
void OpenQuickCharge(int userId, int kind, int id) {
    qc_who = userId; qc_kind = kind; qc_svc = kind == 0 ? id : -1; qc_pkg = kind == 1 ? id : -1; qc_qWho[0] = qc_qWhat[0] = 0;
    GoToPage(PAGE_QUICKCHARGE);
}
void DrawQuickChargePage() {
    // Spacious and quiet, like the search page: one centred column, one step at a time, nothing listed before it is asked for.
    // 1. who (search over every attribute; the recent clients only on a click) -> 2. what (service / package / contract, then its
    // search) -> «Χρέωση ►».
    int& who = qc_who; int& kind = qc_kind; int& svc = qc_svc; int& pkg = qc_pkg;
    char (&qWho)[128] = qc_qWho; char (&qWhat)[128] = qc_qWhat;
    const bool listing = who <= 0 || (who > 0 && kind >= 0 && kind < 2 && (kind == 0 ? svc <= 0 : pkg <= 0));
    const float colW = std::min(listing ? 1500.0f : 820.0f, ImGui::GetContentRegionAvail().x - 40.0f);      // a result table uses the width
    const float x0 = std::max(0.0f, (ImGui::GetContentRegionAvail().x - colW) * 0.5f);
    auto line = [&] { ImGui::SetCursorPosX(ImGui::GetCursorPosX() + x0); };
    const ImVec4 head(0.85f, 0.90f, 1.0f, 1), gold(0.95f, 0.80f, 0.35f, 1);
    ImGui::Dummy(ImVec2(0, 18.0f));
    line(); ImGui::SetWindowFontScale(1.6f); ImGui::TextColored(gold, "Χρέωση"); ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();
    auto pickList = [&](const char* id, float h, auto&& body) {
        line(); ImGui::BeginChild(id, ImVec2(colW, h), ImGuiChildFlags_Border); body(); ImGui::EndChild(); };

    // ---- 1. who (what we charge may be chosen already: from a service's or a package's card)
    const bool whatFirst = who <= 0 && (svc > 0 || pkg > 0);
    if (whatFirst) {
        line(); ImGui::TextDisabled(kind == 0 ? "Υπηρεσία:" : "Πακέτο:"); ImGui::SameLine();
        ImGui::TextColored(kColLink, "%s", (kind == 0 ? g_app.serviceLabel(svc) : g_app.conn->getPackageLabel(pkg)).c_str());
        ImGui::SameLine(); if (ImGui::SmallButton("αλλαγή##what0")) { svc = pkg = -1; kind = -1; }
        ImGui::Spacing();
    }
    if (who <= 0) {
        line(); ImGui::TextColored(head, "Ποιον χρεώνουμε;");
        line(); ImGui::SetNextItemWidth(colW);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 10));
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        UiInputTextWithHint("##qcwhoq", "όνομα, τηλέφωνο, διεύθυνση, ΑΦΜ, κωδικός, email…", qWho, sizeof(qWho));
        ImGui::PopStyleVar();
        if (!qWho[0]) { line(); ImGui::TextDisabled("Προτάσεις: πρώτα όσοι χρεώθηκαν πρόσφατα, μετά όλοι οι πελάτες."); }
        {
            // one scrolling list; the rows come from the database a page at a time as the end of the list comes near
            struct WhoRow { User u; std::string last; };
            static QcPages<WhoRow> wl;
            const std::string q = qWho;
            // suggestions: the recently charged first, then everybody else by name
            static Cached<std::vector<std::pair<int, std::string>>> recC; static std::set<int> recIds; static unsigned shown = 0;
            const auto& rec = recC.get("", [] { auto v = g_app.conn->recentChargedClients(30); recIds.clear(); for (auto& r : v) recIds.insert(r.first); shown++; return v; });
            static int baseOff = 0;                      // how many of all the clients were read already
            wl.reset(!q.empty() ? "q|" + q : "recent|" + std::to_string(shown));
            if (!wl.started) baseOff = 0;
            auto fetch = [&](int off, int lim) {
                std::vector<WhoRow> v;
                if (!q.empty()) { for (auto& u : g_app.conn->pageUsers(q, 0, {}, off, lim, {{3, true}}, 7)) v.push_back({ u, std::string() }); }
                else {
                    if (off == 0) for (auto& r : rec) { User u = g_app.conn->getUserById(r.first); if (u.id > 0) v.push_back({ u, r.second }); }
                    while ((int)v.size() < lim) {        // a full page, or the end
                        auto page = g_app.conn->pageUsers("", 0, {}, baseOff, lim, {{3, true}}, 7); baseOff += (int)page.size();
                        for (auto& u : page) if (!recIds.count(u.id)) v.push_back({ u, std::string() });
                        if ((int)page.size() < lim) break;
                    }
                }
                return v; };
            wl.first(fetch);
            ImGui::Spacing();
            if (wl.rows.empty()) { line(); ImGui::TextDisabled(!q.empty() ? "Κανένας πελάτης με αυτή την αναζήτηση." : "Κανένας πελάτης ακόμα."); }
            else {
                const float rowH = ImGui::GetFrameHeight();
                const std::vector<std::string> nd = QcWords(q);
                std::vector<std::pair<const char*, float>> cols = { {"Όνομα", 220}, {"Τύπος", 95}, {"ΚΩΔ", 90}, {"ΕΙΔ.ΚΩΔ", 90}, {"Τηλέφωνο", 115}, {"Email", 190},
                                                                    {"ΑΦΜ", 95}, {"Διεύθυνση", 190}, {"Περιοχή", 110}, {"Τ.Κ.", 65}, {"Επιπλέον", 200} };
                if (q.empty()) cols.push_back({ "Τελευταία χρέωση", 130 });
                line(); ImGui::BeginGroup();
                ImGui::PushItemWidth(colW);
                ImGui::BeginChild("##qcwhowrap", ImVec2(colW, std::max(rowH * 5, ImGui::GetContentRegionAvail().y - 10.0f)), ImGuiChildFlags_None);
                QcTable("##qcwholist", cols, wl.rows, nd, [](const WhoRow& r, int c) -> std::string {
                    const User& u = r.u;
                    switch (c) {
                        case 0: return u.full_name.empty() ? u.address : u.full_name;
                        case 1: return KindLabel(u.kind);
                        case 2: return u.code; case 3: return u.special_code; case 4: return u.phone; case 5: return u.email; case 6: return u.afm;
                        case 7: return u.address; case 8: return u.area; case 9: return u.postal_code;
                        case 10: { std::string x; for (auto& [k, v] : ExtraFromJson(u.extra_json)) x += (x.empty() ? "" : " · ") + k + ": " + v; if (!u.manager_name.empty()) x += (x.empty() ? "" : " · ") + u.manager_name; return x; }
                        default: return r.last.empty() ? std::string() : DateGr(r.last); } },
                    [&](const WhoRow& r) { who = r.u.id; if (svc <= 0 && pkg <= 0) { kind = -1; qWhat[0] = 0; } }, [&] { wl.tail(fetch, rowH); });
                ImGui::EndChild();
                ImGui::PopItemWidth();
                ImGui::EndGroup();
            }
        }
        return;
    }
    // the client chosen: one line, with «αλλαγή»
    line(); ImGui::TextDisabled("Πελάτης:"); ImGui::SameLine(); ImGui::TextColored(kColLink, "%s", g_app.userName(who).c_str());
    ImGui::SameLine(); if (ImGui::SmallButton("αλλαγή##who")) { who = -1; qWho[0] = 0; }
    ImGui::Spacing(); ImGui::Spacing();

    // ---- 2. what
    line(); ImGui::TextColored(head, "Τι χρεώνουμε;");
    if (kind == 1) { if (pkg > 0) OpenContractForPackage(pkg); kind = 2; }      // a package is never charged: it is a contract
    {   const char* names[3] = { "Υπηρεσία", "", "Σύμβαση (πακέτο)" };
        const float bw = (colW - ImGui::GetStyle().ItemSpacing.x) / 2.0f;
        line();
        for (int k = 0; k < 3; k += 2) {
            if (k) ImGui::SameLine();
            const bool on = kind == k;
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.55f, 0.75f, 1));
            if (ImGui::Button(names[k], ImVec2(bw, ImGui::GetFrameHeight() * 1.6f))) { kind = k; qWhat[0] = 0; svc = pkg = -1; }
            if (on) ImGui::PopStyleColor();
        }
    }
    if (kind < 0) return;
    ImGui::Spacing();
    if (kind == 2) {
        line(); ImGui::TextDisabled("Τα πακέτα δεν χρεώνονται: γίνονται σύμβαση (τιμή σε δόσεις), στη σελίδα των Συμβάσεων.");
        line(); if (ImGui::Button("Μετάβαση στις Συμβάσεις ►", ImVec2(260, ImGui::GetFrameHeight() * 1.4f))) GoToPage(PAGE_CONTRACTS);
        return;
    }
    const bool chosen = kind == 0 ? svc > 0 : pkg > 0;
    if (!chosen) {
        line(); ImGui::SetNextItemWidth(colW);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 10));
        UiInputTextWithHint("##qcwhatq", kind == 0 ? "αναζήτηση υπηρεσίας (όνομα, ΚΩΔ, σημειώσεις)…" : "αναζήτηση πακέτου ή υπηρεσίας του…", qWhat, sizeof(qWhat));
        ImGui::PopStyleVar();
        ImGui::Spacing();
        // the catalogue as one scrolling list, loaded a page at a time as the end comes near; matches lit in yellow
        struct WhatRow { int id; std::vector<std::string> cells; };
        static QcPages<WhatRow> wl;
        const std::string q = qWhat;
        wl.reset(std::to_string(kind) + "|" + q);
        auto fetch = [&](int off, int lim) {
            std::vector<WhatRow> v;
            if (kind == 0) for (auto& x : g_app.conn->pageServices(q, off, lim, {{1, true}}))
                v.push_back({ x.id, { x.label, x.code, x.suggested_price > 0.005 ? Eur(x.suggested_price) : std::string(),
                                      x.cost_price > 0.005 ? Eur(x.cost_price) : std::string(), x.extra_notes } });
            else for (auto& x : g_app.conn->pagePackages(q, {{0, true}}, off, lim))
                v.push_back({ x.pkg.id, { x.pkg.label, x.pkg.code, x.pkg.special_code, Eur(x.total), x.parts } });
            return v; };
        wl.first(fetch);
        if (wl.rows.empty()) { line(); ImGui::TextDisabled(kind == 0 ? "Καμία υπηρεσία με αυτή την αναζήτηση." : "Κανένα πακέτο με αυτή την αναζήτηση."); return; }
        const float rowH = ImGui::GetFrameHeight();
        const std::vector<std::string> nd = QcWords(q);
        const std::vector<std::pair<const char*, float>> cols = kind == 0
            ? std::vector<std::pair<const char*, float>>{ {"Υπηρεσία", 260}, {"ΚΩΔ", 100}, {"Τιμή", 100}, {"Κόστος", 100}, {"Σημειώσεις", 360} }
            : std::vector<std::pair<const char*, float>>{ {"Πακέτο", 240}, {"ΚΩΔ", 100}, {"ΕΙΔ.ΚΩΔ", 100}, {"Τιμή", 100}, {"Τι περιλαμβάνει", 520} };
        line(); ImGui::BeginChild("##qcwhatwrap", ImVec2(colW, std::max(rowH * 5, ImGui::GetContentRegionAvail().y - 10.0f)), ImGuiChildFlags_None);
        QcTable(kind == 0 ? "##qcwhatlist" : "##qcpkglist", cols, wl.rows, nd, [](const WhatRow& r, int c) -> std::string { return c < (int)r.cells.size() ? r.cells[c] : std::string(); },
                [&](const WhatRow& r) { if (kind == 0) svc = r.id; else pkg = r.id; }, [&] { wl.tail(fetch, rowH); });
        ImGui::EndChild();
        return;
    }
    // ---- chosen: the summary and «Χρέωση ►»
    const std::string what = kind == 0 ? g_app.serviceLabel(svc) : g_app.conn->getPackageLabel(pkg);
    line(); ImGui::TextDisabled(kind == 0 ? "Υπηρεσία:" : "Πακέτο:"); ImGui::SameLine(); ImGui::TextColored(kColLink, "%s", ShowDate(what).c_str());
    ImGui::SameLine(); if (ImGui::SmallButton("αλλαγή##what")) { svc = pkg = -1; qWhat[0] = 0; }
    ImGui::Spacing(); ImGui::Spacing();
    static bool offerAsk = false; static int offerPick = -1;      // (the offer is a step of the charge form itself)
    line();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.45f, 0.10f, 1)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.55f, 0.14f, 1));
    ImGui::BeginDisabled(offerAsk);
    if (ImGui::Button("Χρέωση ►", ImVec2(colW, ImGui::GetFrameHeight() * 1.8f))) { if (offerPick > 0) PresetOfferClaim(offerPick); OpenClientChargeWith(who, kind == 0 ? svc : -1, kind == 0 ? -1 : pkg); }
    ImGui::EndDisabled();
    ImGui::PopStyleColor(2);
}