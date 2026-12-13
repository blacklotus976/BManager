// Χρέωση: charge in two moves.
#include "Ui.h"
// =====================================================================================================
// ΣΥΝΤΟΜΕΥΣΗ ΧΡΕΩΣΗΣ: charging in two moves on one spacious page. Left: who we charge (search over every attribute; the clients
// charged most recently to start with). Right: what we charge (a service, a package; a contract is made on its own page).
// Then «Χρέωση ►» opens the usual charge dialog for that client and that service / package.
// =====================================================================================================
// A list that is read from the database a page at a time: the first page when the search changes, the next one
// whenever the list is scrolled near its end (a small "φόρτωση…" line sits at the end while there is more).
template <class T> struct QcPages {
    std::string key; std::vector<T> rows; bool done = false, started = false;
    static constexpr int kPage = 40;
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
    float tw = 0; for (auto& c : cols) tw += c.second + ImGui::GetStyle().CellPadding.x * 2;
    if (ImGui::BeginTable("##t", (int)cols.size(), ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit,
                          ImVec2(std::max(tw, ImGui::GetContentRegionAvail().x), 0))) {
        for (auto& c : cols) ImGui::TableSetupColumn(c.first, ImGuiTableColumnFlags_WidthFixed, c.second);
        ImGui::TableHeadersRow();
        int i = 0;
        for (auto& r : rows) {
            ImGui::PushID(i++);
            ImGui::TableNextRow(0, rowH);
            ImGui::TableSetColumnIndex(0);
            const float y = ImGui::GetCursorPosY();
            if (ImGui::Selectable("##pick", false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap, ImVec2(0, rowH))) pick(r);
            { const ImVec2 mn = ImGui::GetItemRectMin(); UI_NOTE(cell(r, 0).c_str(), mn, ImVec2(mn.x + cols[0].second, ImGui::GetItemRectMax().y)); }   // (the first cell: where a click lands)
            for (int c = 0; c < (int)cols.size(); c++) {
                ImGui::TableSetColumnIndex(c);
                if (c == 0) ImGui::SetCursorPosY(y);
                const std::string t = cell(r, c);
                if (t.empty()) ImGui::TextDisabled("—"); else SqText(TruncToWidth(t, ImGui::GetContentRegionAvail().x), nd);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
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
    static bool showRecent = false;
    const bool listing = (who <= 0 && (qWho[0] || showRecent)) || (who > 0 && kind >= 0 && kind < 2 && (kind == 0 ? svc <= 0 : pkg <= 0));
    const float colW = std::min(listing ? 1500.0f : 820.0f, ImGui::GetContentRegionAvail().x - 40.0f);      // a result table uses the width
    const float x0 = std::max(0.0f, (ImGui::GetContentRegionAvail().x - colW) * 0.5f);
    auto line = [&] { ImGui::SetCursorPosX(ImGui::GetCursorPosX() + x0); };
    const ImVec4 head(0.85f, 0.90f, 1.0f, 1), gold(0.95f, 0.80f, 0.35f, 1);
    ImGui::Dummy(ImVec2(0, who > 0 ? 18.0f : std::max(40.0f, ImGui::GetContentRegionAvail().y * 0.22f)));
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
        if (!qWho[0]) { line(); if (ImGui::SmallButton(showRecent ? "Απόκρυψη πρόσφατων πελατών" : "Πρόσφατα χρεωμένοι πελάτες")) showRecent = !showRecent; }
        if (qWho[0] || showRecent) {
            // one scrolling list; the rows come from the database a page at a time as the end of the list comes near
            struct WhoRow { User u; std::string last; };
            static QcPages<WhoRow> wl;
            const std::string q = qWho;
            wl.reset(q[0] ? "q|" + q : std::string("recent"));
            auto fetch = [&](int off, int lim) {
                std::vector<WhoRow> v;
                if (!q.empty()) { for (auto& u : g_app.conn->pageUsers(q, 0, {}, off, lim, {{3, true}}, 7)) v.push_back({ u, std::string() }); }
                else {      // most recent first; the query has no offset, so ask for up to the end of this page and keep the page
                    auto all = g_app.conn->recentChargedClients(off + lim);
                    for (size_t i = (size_t)off; i < all.size(); i++) { User u = g_app.conn->getUserById(all[i].first); if (u.id > 0) v.push_back({ u, all[i].second }); }
                }
                return v; };
            wl.first(fetch);
            ImGui::Spacing();
            if (wl.rows.empty()) { line(); ImGui::TextDisabled(!q.empty() ? "Κανένας πελάτης με αυτή την αναζήτηση." : "Κανένας πελάτης δεν έχει χρεωθεί ακόμα."); }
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
    {   const char* names[3] = { "Υπηρεσία", "Πακέτο υπηρεσιών", "Σύμβαση" };
        const float bw = (colW - ImGui::GetStyle().ItemSpacing.x * 2) / 3.0f;
        line();
        for (int k = 0; k < 3; k++) {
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
        line(); ImGui::TextDisabled("Μια σύμβαση (ετήσια τιμή σε δόσεις) φτιάχνεται στη σελίδα των Συμβάσεων.");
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
                v.push_back({ x.id, { x.label, x.code, std::to_string(x.id), x.suggested_price > 0.005 ? Eur(x.suggested_price) : std::string(),
                                      x.cost_price > 0.005 ? Eur(x.cost_price) : std::string(), x.extra_notes } });
            else for (auto& x : g_app.conn->pagePackages(q, {{0, true}}, off, lim))
                v.push_back({ x.pkg.id, { x.pkg.label, x.pkg.code, x.pkg.special_code, Eur(x.total), x.parts } });
            return v; };
        wl.first(fetch);
        if (wl.rows.empty()) { line(); ImGui::TextDisabled(kind == 0 ? "Καμία υπηρεσία με αυτή την αναζήτηση." : "Κανένα πακέτο με αυτή την αναζήτηση."); return; }
        const float rowH = ImGui::GetFrameHeight();
        const std::vector<std::string> nd = QcWords(q);
        const std::vector<std::pair<const char*, float>> cols = kind == 0
            ? std::vector<std::pair<const char*, float>>{ {"Υπηρεσία", 260}, {"ΚΩΔ", 100}, {"ID", 60}, {"Τιμή", 100}, {"Κόστος", 100}, {"Σημειώσεις", 360} }
            : std::vector<std::pair<const char*, float>>{ {"Πακέτο", 240}, {"ΚΩΔ", 100}, {"ΕΙΔ.ΚΩΔ", 100}, {"Τιμή", 100}, {"Τι περιλαμβάνει", 520} };
        line(); ImGui::BeginChild("##qcwhatwrap", ImVec2(colW, std::max(rowH * 5, ImGui::GetContentRegionAvail().y - 10.0f)), ImGuiChildFlags_None);
        QcTable(kind == 0 ? "##qcwhatlist" : "##qcpkglist", cols, wl.rows, nd, [](const WhatRow& r, int c) -> std::string { return c < (int)r.cells.size() ? r.cells[c] : std::string(); },
                [&](const WhatRow& r) { if (kind == 0) svc = r.id; else pkg = r.id; }, [&] { wl.tail(fetch, rowH); });
        ImGui::EndChild();
        return;
    }
    // ---- chosen: the summary and «Χρέωση ►»
    const std::string what = kind == 0 ? g_app.serviceLabel(svc) : g_app.conn->getPackageLabel(pkg);
    line(); ImGui::TextDisabled(kind == 0 ? "Υπηρεσία:" : "Πακέτο:"); ImGui::SameLine(); ImGui::TextColored(kColLink, "%s", what.c_str());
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