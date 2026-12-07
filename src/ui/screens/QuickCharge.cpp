// Συντόμευση Χρέωσης: charge in two moves.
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
void DrawQuickChargePage() {
    // Spacious and quiet, like the search page: one centred column, one step at a time, nothing listed before it is asked for.
    // 1. who (search over every attribute; the recent clients only on a click) -> 2. what (service / package / contract, then its
    // search) -> «Χρέωση ►».
    static int who = -1, kind = -1, svc = -1, pkg = -1;
    static char qWho[128] = "", qWhat[128] = "";
    static bool showRecent = false;
    const float colW = std::min(820.0f, ImGui::GetContentRegionAvail().x - 40.0f);
    const float x0 = std::max(0.0f, (ImGui::GetContentRegionAvail().x - colW) * 0.5f);
    auto line = [&] { ImGui::SetCursorPosX(ImGui::GetCursorPosX() + x0); };
    const ImVec4 head(0.85f, 0.90f, 1.0f, 1), gold(0.95f, 0.80f, 0.35f, 1);
    ImGui::Dummy(ImVec2(0, who > 0 ? 18.0f : std::max(40.0f, ImGui::GetContentRegionAvail().y * 0.22f)));
    line(); ImGui::SetWindowFontScale(1.6f); ImGui::TextColored(gold, "Συντόμευση Χρέωσης"); ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();
    auto pickList = [&](const char* id, float h, auto&& body) {
        line(); ImGui::BeginChild(id, ImVec2(colW, h), ImGuiChildFlags_Border); body(); ImGui::EndChild(); };

    // ---- 1. who
    if (who <= 0) {
        line(); ImGui::TextColored(head, "Ποιον χρεώνουμε;");
        line(); ImGui::SetNextItemWidth(colW);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 10));
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::InputTextWithHint("##qcwhoq", "όνομα, τηλέφωνο, διεύθυνση, ΑΦΜ, κωδικός, email…", qWho, sizeof(qWho));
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
                const std::vector<std::string> nd{ q };
                line(); ImGui::BeginChild("##qcwholist", ImVec2(colW, std::max(rowH * 4, ImGui::GetContentRegionAvail().y - 10.0f)), ImGuiChildFlags_Border);
                for (auto& r : wl.rows) {
                    ImGui::PushID(r.u.id);
                    const std::string name = r.u.full_name.empty() ? r.u.address : r.u.full_name;
                    const float y = ImGui::GetCursorPosY();
                    if (ImGui::Selectable("##pick", false, ImGuiSelectableFlags_AllowOverlap, ImVec2(0, rowH))) { who = r.u.id; kind = -1; svc = pkg = -1; qWhat[0] = 0; }
                    UI_NOTE(name.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
                    ImGui::SetCursorPosY(y + ImGui::GetStyle().FramePadding.y); ImGui::SameLine(ImGui::GetStyle().WindowPadding.x * 0.5f);
                    SqText(name, nd);
                    ImGui::SameLine(colW * 0.42f); ImGui::TextColored(KindColor(r.u.kind), "%s", KindLabel(r.u.kind));
                    ImGui::SameLine(colW * 0.58f);
                    if (r.last.empty()) SqText(r.u.phone + (r.u.address.empty() ? "" : "  ·  " + r.u.address), nd);
                    else ImGui::TextDisabled("%s", ("τελευταία χρέωση " + DateGr(r.last)).c_str());
                    ImGui::SetCursorPosY(y + rowH + ImGui::GetStyle().ItemSpacing.y); ImGui::Dummy(ImVec2(0, 0));
                    ImGui::PopID();
                }
                wl.tail(fetch, rowH);
                ImGui::EndChild();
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
        ImGui::InputTextWithHint("##qcwhatq", kind == 0 ? "αναζήτηση υπηρεσίας (όνομα, ΚΩΔ, σημειώσεις)…" : "αναζήτηση πακέτου ή υπηρεσίας του…", qWhat, sizeof(qWhat));
        ImGui::PopStyleVar();
        ImGui::Spacing();
        // the catalogue as one scrolling list, loaded a page at a time as the end comes near; matches lit in yellow
        struct WhatRow { int id; std::string label, sub, price, tip; };
        static QcPages<WhatRow> wl;
        const std::string q = qWhat;
        wl.reset(std::to_string(kind) + "|" + q);
        auto fetch = [&](int off, int lim) {
            std::vector<WhatRow> v;
            if (kind == 0) for (auto& x : g_app.conn->pageServices(q, off, lim, {{1, true}}))
                v.push_back({ x.id, x.label, x.code, x.suggested_price > 0.005 ? Eur(x.suggested_price) : std::string("—"), std::string() });
            else for (auto& x : g_app.conn->pagePackages(q, {{0, true}}, off, lim))
                v.push_back({ x.pkg.id, x.pkg.label, std::to_string(x.components) + " υπηρεσίες", Eur(x.total), x.parts });
            return v; };
        wl.first(fetch);
        if (wl.rows.empty()) { line(); ImGui::TextDisabled(kind == 0 ? "Καμία υπηρεσία με αυτή την αναζήτηση." : "Κανένα πακέτο με αυτή την αναζήτηση."); return; }
        const float rowH = ImGui::GetFrameHeight();
        const std::vector<std::string> nd{ q };
        line(); ImGui::BeginChild("##qcwhatlist", ImVec2(colW, std::max(rowH * 4, ImGui::GetContentRegionAvail().y - 10.0f)), ImGuiChildFlags_Border);
        for (auto& r : wl.rows) {
            ImGui::PushID(r.id);
            const float y = ImGui::GetCursorPosY();
            if (ImGui::Selectable("##pick", false, ImGuiSelectableFlags_AllowOverlap, ImVec2(0, rowH))) { if (kind == 0) svc = r.id; else pkg = r.id; }
            UI_NOTE(r.label.c_str(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            if (!r.tip.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", r.tip.c_str());
            ImGui::SetCursorPosY(y + ImGui::GetStyle().FramePadding.y); ImGui::SameLine(ImGui::GetStyle().WindowPadding.x * 0.5f);
            SqText(r.label, nd);
            ImGui::SameLine(colW * 0.62f); SqText(r.sub, nd);
            const float pw = ImGui::CalcTextSize(r.price.c_str()).x;
            ImGui::SameLine(colW - pw - ImGui::GetStyle().WindowPadding.x * 2); ImGui::TextDisabled("%s", r.price.c_str());
            ImGui::SetCursorPosY(y + rowH + ImGui::GetStyle().ItemSpacing.y); ImGui::Dummy(ImVec2(0, 0));
            ImGui::PopID();
        }
        wl.tail(fetch, rowH);
        ImGui::EndChild();
        return;
    }
    // ---- chosen: the summary and «Χρέωση ►»
    const std::string what = kind == 0 ? g_app.serviceLabel(svc) : g_app.conn->getPackageLabel(pkg);
    line(); ImGui::TextDisabled(kind == 0 ? "Υπηρεσία:" : "Πακέτο:"); ImGui::SameLine(); ImGui::TextColored(kColLink, "%s", what.c_str());
    ImGui::SameLine(); if (ImGui::SmallButton("αλλαγή##what")) { svc = pkg = -1; qWhat[0] = 0; }
    ImGui::Spacing(); ImGui::Spacing();
    line();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.45f, 0.10f, 1)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.55f, 0.14f, 1));
    if (ImGui::Button("Χρέωση ►", ImVec2(colW, ImGui::GetFrameHeight() * 1.8f))) { OpenClientChargeWith(who, kind == 0 ? svc : -1, kind == 0 ? -1 : pkg); }
    ImGui::PopStyleColor(2);
}