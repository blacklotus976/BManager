// Συμβάσεις: contracts, a new contract, a contract's window.
#include "Ui.h"
#include "Validate.h"
static std::vector<int> g_contractViewIds;           // contracts open in their own windows
void OpenContractView(int id) { if (std::find(g_contractViewIds.begin(), g_contractViewIds.end(), id) == g_contractViewIds.end()) g_contractViewIds.push_back(id);
                                 else ImGui::SetWindowFocus(("###contract_" + std::to_string(id)).c_str()); }     // already open: brought to the front

// =====================================================================================================
// ΣΥΜΒΑΣΕΙΣ -- a client's fixed yearly price for a service or package, paid in installments. The list of contracts, a new
// one, and one window per contract showing how its year is going: paid, owed, still to come, and collecting or paying early.
// =====================================================================================================
void CollectInstallments(int userId, const std::vector<DataConn::ContractInstallment>& parts) {
    std::map<int, double> left; std::set<int> future;
    for (auto& in : parts) for (int cid : in.charges) {
        Payment ch = g_app.conn->getPaymentById(cid);
        const double l = MoneySub(ch.amount_due, ch.amount_paid);
        if (ToCents(l) <= 0) continue;
        left[cid] = l;
        if (ch.status == "future") future.insert(cid);
    }
    OpenRecordPaymentFor(userId, left, future);
}

// A service's partner in one small button: how it stands now; a click opens how many times it is done and who does it,
// the same partner every time or another one each time.
static void PartnerTimes(const std::string& service, int qty, std::vector<int>& part) {
    if ((int)part.size() != qty) part.resize(qty, part.empty() ? -1 : part.back());
    static std::map<int, Cached<std::string>> names;
    auto name = [](int p) -> std::string { return p <= 0 ? std::string() : names[p].get("", [&] { return g_app.conn->getPartner(p).name; }); };
    std::set<int> who(part.begin(), part.end());
    const int known = (int)std::count_if(part.begin(), part.end(), [](int p) { return p > 0; });
    std::string sum = known == 0 ? std::string("Συνεργάτης…") : who.size() == 1 ? name(part[0]) + (qty > 1 ? " · όλες" : "") : std::to_string(who.size() - (who.count(-1) ? 1 : 0)) + " συνεργάτες · " + std::to_string(known) + "/" + std::to_string(qty) + " φορές";
    if (ImGui::Button((sum + "###pt").c_str(), ImVec2(230, 0))) ImGui::OpenPopup("ptimes");
    if (known > 0 && who.size() > 1 && ImGui::IsItemHovered()) { std::string t; for (int k = 0; k < qty; k++) t += (k ? "\n" : "") + std::to_string(k + 1) + "η: " + (part[k] > 0 ? name(part[k]) : std::string("—")); ImGui::SetTooltip("%s", ShowDate(t).c_str()); }
    if (!ImGui::BeginPopup("ptimes")) return;
    static bool same = true; if (ImGui::IsWindowAppearing()) same = who.size() <= 1;
    ImGui::Text("%s", service.c_str()); ImGui::SameLine(); ImGui::TextDisabled(qty == 1 ? "· 1 φορά" : "· %d φορές", qty);
    if (qty > 1) {
        if (ImGui::RadioButton("Ίδιος κάθε φορά", same) && !same) { same = true; std::fill(part.begin(), part.end(), part[0]); }
        ImGui::SameLine(); if (ImGui::RadioButton("Διαφορετικός κάθε φορά", !same)) same = false;
    }
    if (same || qty == 1) { PickPartner("pts", part[0], 280); std::fill(part.begin(), part.end(), part[0]); }
    else {
        ImGui::BeginChild("##ptl", ImVec2(350, ImGui::GetFrameHeightWithSpacing() * (float)std::min(qty, 8) + 4));
        for (int t = 0; t < qty; t++) { ImGui::PushID(t); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%dη", t + 1); ImGui::SameLine(44); PickPartner("ptd", part[t], 280); ImGui::PopID(); }
        ImGui::EndChild();
    }
    if (ImGui::Button("Εντάξει", ImVec2(110, 0))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

static int SumServiceId() { static int id = 0; if (id == 0) id = g_app.conn->ensureContractSumService(); return id; }

static CtLine CtFrom(const DataConn::ContractLine& c) {
    CtLine l; l.sid = c.service_id; l.qty = std::max(1, c.qty); l.unit = c.unit; l.part = c.partners; l.items = c.items; l.itemsSet = c.itemsSet;
    if (c.cents() != ToCents(c.unit) * l.qty) { l.byTot = true; l.tot = FromCents(c.cents()); }
    return l;
}
std::vector<DataConn::ContractLine> CtOut(const std::vector<CtLine>& v) {
    std::vector<DataConn::ContractLine> out;
    for (auto& l : v) { DataConn::ContractLine x; x.service_id = l.sid; x.qty = l.qty; x.unit = l.unit; x.partners = l.part; if (l.byTot) x.total = l.tot; x.items = l.items; x.itemsSet = l.itemsSet; out.push_back(x); }
    return out;
}
// what a package suggests to start from: its services, with the times, prices and partners it was last saved with
std::vector<CtLine> CtOfPackage(int id) {
    std::vector<CtLine> v; const auto per = g_app.conn->getPackagePartners(id); const auto prods = g_app.conn->getPackageItems(id);
    for (auto& x : g_app.conn->getMasterServiceComponents(id)) {
        CtLine l; l.sid = x.id; l.qty = std::max(1, x.qty); l.unit = x.unit_price > 0.004 ? RoundMoney(x.unit_price) : RoundMoney(x.suggested_price / l.qty);
        if (ToCents(l.unit) * l.qty != ToCents(x.suggested_price)) { l.byTot = true; l.tot = x.suggested_price; }
        auto it = per.find(x.id); if (it != per.end()) l.part = it->second; l.part.resize(l.qty, -1);
        auto p = prods.find(x.id); if (p != prods.end()) { l.items = p->second; l.itemsSet = true; } v.push_back(l);
    }
    if (v.empty()) v.push_back(CtLine{});
    return v;
}
static std::vector<CtLine> CtOfContract(int id) { std::vector<CtLine> v; for (auto& l : g_app.conn->getContractLines(id)) v.push_back(CtFrom(l)); return v; }
// ---- the store products of the lines: each service's own × its times, until something is changed here
static std::vector<DataConn::LineItem> CtItems(const CtLine& l) {
    if (l.itemsSet || l.sid <= 0) return l.items;
    static std::map<int, Cached<std::vector<DataConn::LineItem>>> c;
    return c[l.sid].get("", [&] { std::vector<DataConn::LineItem> v; for (auto& s : g_app.conn->getServiceItems(l.sid)) { DataConn::LineItem x; x.item_id = s.item_id; x.name = s.name; x.code = s.code; x.each = s.qty; v.push_back(x); } return v; });
}
std::map<int, double> CtNeed(const std::vector<CtLine>& lines) { std::map<int, double> m; for (auto& l : lines) for (auto& x : CtItems(l)) if (x.qty(l.qty) > 0) m[x.item_id] += x.qty(l.qty); return m; }
std::string CtProducts(const std::vector<CtLine>& lines) {
    std::map<std::string, double> m; for (auto& l : lines) for (auto& x : CtItems(l)) if (x.qty(l.qty) > 0) m[x.name] += x.qty(l.qty);
    std::string t; for (auto& [n, q] : m) t += (t.empty() ? "" : ", ") + n + " ×" + QtyStr(q); return t; }
static void CtProductsBody(std::vector<CtLine>& lines) {
    for (int k = 0; k < (int)lines.size(); k++) {
        CtLine& l = lines[k]; if (l.sid <= 0) continue;
        ImGui::PushID(k); std::vector<DataConn::LineItem> v = CtItems(l); bool ch = false; int drop = -1;
        ImGui::SeparatorText((g_app.serviceLabel(l.sid) + " ×" + std::to_string(l.qty)).c_str());
        if (!v.empty() && ImGui::BeginTable("prods", 4, ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("Προϊόν", 0, 280); ImGui::TableSetupColumn("Κάθε φορά", 0, 120); ImGui::TableSetupColumn("ή τελική ποσότητα", 0, 150); ImGui::TableSetupColumn("", 0, 30);
            ImGui::TableHeadersRow();
            for (int i = 0; i < (int)v.size(); i++) {
                auto& x = v[i]; ImGui::PushID(i); ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); CellText(x.name.c_str());
                double each = x.total >= 0 ? x.total / l.qty : x.each, all = x.qty(l.qty);
                ImGui::TableNextColumn(); ImGui::SetNextItemWidth(110); if (ImGui::InputDouble("##e", &each, 0, 0, "%.2f")) { x.each = std::max(0.0, std::round(each * 100.0) / 100.0); x.total = -1; ch = true; }
                ImGui::TableNextColumn(); ImGui::SetNextItemWidth(110); if (ImGui::InputDouble("##t", &all, 0, 0, "%.2f")) { x.total = std::max(0.0, std::round(all * 100.0) / 100.0); x.each = x.total / l.qty; ch = true; }
                ImGui::TableNextColumn(); if (ImGui::SmallButton("×")) drop = i;
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (drop >= 0) { v.erase(v.begin() + drop); ch = true; }
        DataConn::ServiceItem add;
        if (PickStoreItem("ctitem", add) && std::none_of(v.begin(), v.end(), [&](const DataConn::LineItem& x) { return x.item_id == add.item_id; })) {
            DataConn::LineItem x; x.item_id = add.item_id; x.name = add.name; x.code = add.code; v.push_back(x); ch = true; }
        if (ch) { l.items = v; l.itemsSet = true; }
        ImGui::PopID();
    }
}
// «Προϊόντα…» under the lines of a package or of a new contract
static void CtProductsButton(std::vector<CtLine>& lines) {
    const std::string t = CtProducts(lines); const bool any = std::any_of(lines.begin(), lines.end(), [](const CtLine& l) { return l.sid > 0; });
    ImGui::BeginDisabled(!any); if (ImGui::Button("Προϊόντα…")) ImGui::OpenPopup("Προϊόντα αποθήκης"); ImGui::EndDisabled();
    if (!t.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%s", t.c_str()); }
    if (BeginModalFit("Προϊόντα αποθήκης", nullptr, ImGuiWindowFlags_None)) {
        CtProductsBody(lines); ImGui::Spacing();
        if (FormButton("Εντάξει", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}
// a contract that is already made: its products change here, and the stock follows
static void DrawContractProducts(int cid) {
    static std::vector<CtLine> lines; static std::map<int, double> had; static std::string err;
    if (ImGui::IsWindowAppearing()) { lines = CtOfContract(cid); had = CtNeed(lines); err.clear(); }
    CtProductsBody(lines); ImGui::Spacing();
    for (auto& w : StockShort(CtNeed(lines), had)) ImGui::TextColored(kColOwed, "%s", w.c_str());
    if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
    if (FormButton("Αποθήκευση", ImVec2(150, 0))) { if (g_app.conn->setContractItems(cid, CtOut(lines))) ImGui::CloseCurrentPopup(); else err = g_app.conn->takeLastError(); }
    ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
}
// a package is its services: other times, prices or partners are only this contract's
static bool CtSamePackage(int pkg, const std::vector<CtLine>& lines) {
    if (pkg <= 0) return false;
    static std::map<int, Cached<std::set<int>>> sets;
    const auto& a = sets[pkg].get("", [&] { std::set<int> s; for (auto& x : g_app.conn->getMasterServiceComponents(pkg)) s.insert(x.id); return s; });
    std::set<int> b; for (auto& l : lines) b.insert(l.sid); return a == b;
}
// The editor. Price each time or the line's final price: writing one works out the other. sum = all the lines; false = a line is not complete
bool CtEditLines(const char* id, std::vector<CtLine>& lines, long long& sum) {
    bool ok = true; int removeAt = -1; sum = 0;
    std::set<int> taken; for (auto& l : lines) if (l.sid > 0) taken.insert(l.sid);       // each service once: more of it = its «Φορές»
    if (ImGui::BeginTable(id, 5, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("Υπηρεσία", 0, 300); ImGui::TableSetupColumn("Φορές", 0, 110); ImGui::TableSetupColumn("Τιμή κάθε φορά", 0, 130);
        ImGui::TableSetupColumn("ή τελική τιμή", 0, 130); ImGui::TableSetupColumn("Συνεργάτης", 0, 240);
        ImGui::TableHeadersRow();
        for (int k = 0; k < (int)lines.size(); k++) {
            CtLine& l = lines[k]; ImGui::PushID(k); ImGui::TableNextRow();
            ImGui::TableNextColumn();
            { const int was = l.sid; PickService("sv", l.sid, 260, &taken);
              if (l.sid != was) { l.items.clear(); l.itemsSet = false; }          // another service, its own products
              if (l.sid != was) for (auto& x : g_app.services) if (x.id == l.sid) {          // starts with the service's own price and partner
                  if (l.cents() == 0) { l.unit = RoundMoney(x.suggested_price); l.byTot = false; }
                  if (std::none_of(l.part.begin(), l.part.end(), [](int p) { return p > 0; })) l.part.assign(l.qty, x.partner_id > 0 ? x.partner_id : -1); } }
            ImGui::SameLine(); if (ImGui::SmallButton("×")) removeAt = k;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Αφαίρεση της γραμμής");
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(100); if (ImGui::InputInt("##q", &l.qty)) l.qty = std::clamp(l.qty, 1, 99);
            if (l.byTot) l.unit = RoundMoney(l.tot / l.qty);
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(120);
            if (ImGui::InputDouble("##u", &l.unit, 0, 0, "%.2f")) { l.unit = std::max(0.0, RoundMoney(l.unit)); l.byTot = false; }
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(120); double t = FromCents(l.cents());
            if (ImGui::InputDouble("##t", &t, 0, 0, "%.2f")) { l.tot = std::max(0.0, RoundMoney(t)); l.byTot = true; }
            ImGui::TableNextColumn(); PartnerTimes(l.sid > 0 ? g_app.serviceLabel(l.sid) : std::string("Υπηρεσία"), l.qty, l.part);
            sum += l.cents(); if (l.sid <= 0) ok = false;
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (removeAt >= 0 && lines.size() > 1) lines.erase(lines.begin() + removeAt);
    if (ImGui::Button("+ Προσθήκη υπηρεσίας")) lines.push_back(CtLine{});
    ImGui::SameLine(); ImGui::PushID(id); CtProductsButton(lines); ImGui::PopID();
    std::set<int> seen; for (auto& l : lines) if (l.sid > 0 && !seen.insert(l.sid).second) { ok = false; ImGui::TextColored(kColOwed, "Η ίδια υπηρεσία δύο φορές: αυξήστε τις «Φορές» της."); break; }
    return ok;
}
struct CtNewPackage { TextBuf name, code, special; void set(const std::string& n) { name.set(n); code.set(""); special.set(""); } };
static bool CtNewPackageFields(CtNewPackage& p, bool changed) {      // the blueprint made together with the contract; false = no name yet
    SectionTitle(changed ? "Άλλες υπηρεσίες: γίνεται νέο πακέτο" : "Νέο πακέτο");
    ImGui::SetNextItemWidth(340); UiInputText("Όνομα πακέτου", p.name.data, sizeof(p.name.data));
    ImGui::SetNextItemWidth(160); UiInputText("ΚΩΔ", p.code.data, sizeof(p.code.data)); ImGui::SameLine();
    ImGui::SetNextItemWidth(160); UiInputText("Ειδικός κωδικός", p.special.data, sizeof(p.special.data));
    if (!VTrim(p.name.str()).empty()) return true;
    ImGui::TextColored(kColOwed, "Δώστε όνομα στο νέο πακέτο."); return false;
}

// A final-sum contract gets its package, an existing one or a new one made here. The money never changes: the lines must make its
// total exactly, and each service's card counts its share.
static void DrawAssignServices(int cid, const DataConn::Contract& c) {
    struct St { int mode = 2, pkg = -1, filled = -1; std::vector<CtLine> lines; CtNewPackage np; std::string err; };
    static std::map<int, St> sts; St& st = sts[cid];
    auto variant = [&] { st.np.set(g_app.conn->getPackageLabel(st.pkg) + " (παραλλαγή)"); };
    if (ImGui::IsWindowAppearing()) {
        st = St{}; st.np.set(c.label); st.lines = CtOfContract(cid);
        if (c.source_type == "package" && !c.toDistribute && c.source_id > 0) { st.mode = 1; st.pkg = st.filled = c.source_id; variant(); }
        if (st.lines.empty()) st.lines.push_back(CtLine{});
    }
    if (ImGui::RadioButton("Νέο πακέτο εδώ", st.mode == 2)) { st.mode = 2; if (st.lines.empty()) st.lines.push_back(CtLine{}); st.filled = -1; }     // starts from the lines shown
    ImGui::SameLine(); if (ImGui::RadioButton("Υπάρχον πακέτο", st.mode == 1)) { st.mode = 1; st.lines.clear(); st.pkg = st.filled = -1; }
    if (st.mode == 1) {
        PickPackage("apkg", st.pkg, 360);
        if (st.pkg > 0 && st.filled != st.pkg) { st.filled = st.pkg; st.lines = CtOfPackage(st.pkg); variant(); }
    }
    ImGui::Spacing();
    bool ready = false; const bool fixed = st.mode == 1 && CtSamePackage(st.pkg, st.lines);
    if (st.mode == 2 || st.pkg > 0) {
        long long sum = 0; ready = CtEditLines("ctlines", st.lines, sum);
        const long long diff = ToCents(c.total) - sum; if (diff != 0) ready = false;
        if (diff == 0) ImGui::TextColored(kColIn, "Σύνολο: %s = η τιμή της σύμβασης", Eur(FromCents(sum)).c_str());
        else ImGui::TextColored(kColOut, "Σύνολο: %s · πρέπει να είναι %s (%s %s)", Eur(FromCents(sum)).c_str(), Eur(c.total).c_str(), diff > 0 ? "λείπουν" : "περισσεύουν", Eur(FromCents(std::llabs(diff))).c_str());
        if (!fixed && !CtNewPackageFields(st.np, st.mode == 1)) ready = false;
    }
    {   static std::map<int, Cached<std::map<int, double>>> had; for (auto& w : StockShort(CtNeed(st.lines), had[cid].get("", [&] { return CtNeed(CtOfContract(cid)); }))) ImGui::TextColored(kColOwed, "%s", w.c_str()); }
    if (!st.err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(st.err).c_str());
    ImGui::BeginDisabled(!ready);
    if (FormButton(fixed ? "Αποθήκευση" : "Αποθήκευση και δημιουργία πακέτου", ImVec2(fixed ? 150 : 300, 0))) {
        if (g_app.conn->distributeContract(cid, fixed ? st.pkg : -1, CtOut(st.lines), VTrim(st.np.name.str()), VTrim(st.np.code.str()), VTrim(st.np.special.str()))) { g_app.reloadAll(); ImGui::CloseCurrentPopup(); }
        else st.err = g_app.conn->takeLastError();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(); if (FormCancel("Άκυρο", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
}

void DrawContractViewWindows() {
    std::vector<int> ids = g_contractViewIds;
    for (size_t w = 0; w < ids.size(); w++) {
        const int id = ids[w];
        struct V { DataConn::Contract c; std::vector<DataConn::ContractItem> items; std::vector<DataConn::ContractLine> lines; std::vector<DataConn::ContractInstallment> inst; std::vector<Receipt> rc; };
        static std::map<int, Cached<V>> cache;
        const V& v = cache[id].get("", [&] { V x; x.c = g_app.conn->getContract(id); x.items = g_app.conn->getContractItems(id); x.lines = g_app.conn->getContractLines(id); x.inst = g_app.conn->getContractInstallments(id); x.rc = g_app.conn->getContractReceipts(id); return x; });
        bool open = true;
        ImGui::SetNextWindowSize(ImVec2(760, 620), ImGuiCond_FirstUseEver);
        std::string title = "Καρτέλα σύμβασης: " + v.c.label + " · " + v.c.user_name + "###contract_" + std::to_string(id);
        ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse);
        if (ImGui::SmallButton("Κλείσιμο")) open = false;
        ImGui::SameLine();
        if (LinkCell(v.c.user_name)) OpenUserProfile(v.c.user_id);
        ImGui::SameLine(); ImGui::TextDisabled("%s – %s · %d δόσεις · %s", DateGr(v.c.start_date).c_str(), DateGr(v.c.end_date).c_str(), v.c.installments, v.c.cancelled ? (v.c.open ? "ακυρωμένη, εκκρεμεί οφειλή" : "ακυρωμένη, ολοκληρώθηκε") : v.c.open ? "σε ισχύ" : "παλιά: ολοκληρώθηκε και εξοφλήθηκε");
        ImGui::TextDisabled("Ημ/νία Εισαγωγής: %s · ενεργή έως %s", ShowDate(v.c.created_at).c_str(), DateGr(v.c.end_date).c_str());
        if (v.c.cancelled) ImGui::TextColored(kColOut, "Ακυρώθηκε: πληρώθηκαν %s, %s", Eur(v.c.collected).c_str(), ToCents(v.c.owedNow) > 0 ? ("οφείλονται " + Eur(v.c.owedNow)).c_str() : "δεν οφείλεται τίποτα.");
        else if (v.c.open) {
            ImGui::SameLine(); if (ImGui::SmallButton("Ακύρωση σύμβασης…")) ImGui::OpenPopup("Ακύρωση σύμβασης");
            if (BeginModalFit("Ακύρωση σύμβασης", nullptr, ImGuiWindowFlags_None)) {
                static TextBuf why; static std::string err;
                if (ImGui::IsWindowAppearing()) { why.set(""); err.clear(); }
                ImGui::TextWrapped("Οι απλήρωτες μελλοντικές δόσεις αφαιρούνται. Ό,τι έχει ήδη περάσει η ημερομηνία του μένει οφειλή.");
                UiInputText("Αιτία", why.data, sizeof(why.data));
                if (!err.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(err).c_str());
                ImGui::BeginDisabled(why.str().empty());
                if (ImGui::Button("Ακύρωση σύμβασης", ImVec2(180, 0))) { if (g_app.conn->cancelContract(id, why.str())) ImGui::CloseCurrentPopup(); else err = g_app.conn->takeLastError(); }
                ImGui::EndDisabled();
                ImGui::SameLine(); if (ImGui::Button("Πίσω", ImVec2(100, 0))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }
        // an old contract (ended, cancelled, or paid and done): nothing is coming any more, only what is still owed stays
        const bool old = v.c.cancelled || !v.c.open || (!v.c.end_date.empty() && v.c.end_date < CurrentDateString());
        if (!v.c.notes.empty()) ImGui::TextWrapped("%s", ShowDate(v.c.notes).c_str());
        if (ImGui::BeginTable("cttiles", old ? 3 : 4, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextRow();
            auto tile = [](const char* t, double x, ImVec4 col) { ImGui::TableNextColumn(); StatTile(t, Eur(x), col, nullptr, ImVec2(ImGui::GetContentRegionAvail().x, 76)); };
            tile("Τιμή σύμβασης", v.c.total, ImVec4(0.55f, 0.80f, 1.0f, 1)); tile("Πληρώθηκαν", v.c.collected, kColIn); tile("Οφείλονται τώρα", v.c.owedNow, kColOwed); if (!old) tile("Μελλοντικές", v.c.scheduled, kColSched);
            ImGui::EndTable();
        }
        if (ToCents(v.c.cost) > 0) ImGui::TextDisabled("Κόστος για εμάς %s · κέρδος %s", Eur(v.c.cost).c_str(), Eur(MoneySub(v.c.total, v.c.cost)).c_str());
        bool sumOnly = false; for (auto& i : v.items) if (i.service_id == SumServiceId()) sumOnly = true;
        if (v.c.source_type == "package" && !v.c.toDistribute) {          // its package, and what this contract has of it
            std::string svc; for (auto& l : v.lines) svc += (svc.empty() ? "" : ", ") + g_app.serviceLabel(l.service_id) + (l.qty > 1 ? " ×" + std::to_string(l.qty) : "") + " " + Eur(FromCents(l.cents()));
            if (v.lines.empty()) for (auto& i : v.items) svc += (svc.empty() ? "" : ", ") + i.label + " " + Eur(i.amount);
            ImGui::AlignTextToFramePadding(); CellText("Πακέτο:"); ImGui::SameLine(); if (LinkCell(v.c.label)) OpenPackageView(v.c.source_id);
            if (sumOnly) { ImGui::SameLine(); if (ImGui::SmallButton("Αλλαγή κατανομής…")) ImGui::OpenPopup("Υπηρεσίες σύμβασης"); }
            ImGui::TextWrapped("%s", svc.c_str());
            if (!v.lines.empty()) {
                std::vector<CtLine> cl; for (auto& l : v.lines) cl.push_back(CtFrom(l)); const std::string p = CtProducts(cl);
                if (ImGui::SmallButton("Προϊόντα…")) ImGui::OpenPopup("Προϊόντα σύμβασης"); ImGui::SameLine(); ImGui::TextDisabled("%s", p.empty() ? "κανένα από την αποθήκη" : p.c_str());
                if (BeginModalFit("Προϊόντα σύμβασης", nullptr, ImGuiWindowFlags_None)) { DrawContractProducts(id); ImGui::EndPopup(); }
            }
        } else {
            ImGui::TextColored(kColOwed, "Προς κατανομή: τελικό ποσό, χωρίς πακέτο ακόμα");
            ImGui::SameLine(); if (ImGui::SmallButton("Κατανομή σε πακέτο…")) ImGui::OpenPopup("Υπηρεσίες σύμβασης");
        }
        ImGui::SetNextWindowSize(ImVec2(1040, 0), ImGuiCond_Appearing);
        if (sumOnly && BeginModalFit("Υπηρεσίες σύμβασης", nullptr, ImGuiWindowFlags_None)) { DrawAssignServices(id, v.c); ImGui::EndPopup(); }
        ImGui::Separator();
        std::vector<DataConn::ContractInstallment> due;
        for (auto& in : v.inst) if (!in.future && ToCents(in.balance) > 0) due.push_back(in);
        ImGui::BeginDisabled(due.empty());
        if (ImGui::Button("Είσπραξη όλων των οφειλών")) CollectInstallments(v.c.user_id, due);
        ImGui::EndDisabled();
        {
            static std::map<int, ListView> gs; static const ListColDef cols[6] = { LC("Ημ/νία"), LC("Δόση"), LC("Πληρώθηκε"), LC("Μένει"), LC("Κατάσταση"), LCA };
            auto state = [](const DataConn::ContractInstallment& in) -> std::string { return ToCents(in.balance) <= 0 ? "Εξοφλήθηκε" : in.future ? "Μελλοντική" : ToCents(in.paid) > 0 ? "Μερικώς · οφείλεται" : "Οφείλεται"; };
            auto text = [state](const DataConn::ContractInstallment& in, int c) -> std::string { switch (c) { case 0: return ShowDate(in.date); case 1: return Eur(in.due); case 2: return Eur(in.paid); case 3: return Eur(in.balance); case 4: return state(in); default: return ""; } };
            const int uid0 = v.c.user_id;
            auto text_num_ctinst = [state](const DataConn::ContractInstallment& in, int c) -> double { switch (c) { case 0: return std::nan(""); case 1: return (double)(in.due); case 2: return (double)(in.paid); case 3: return (double)(in.balance); case 4: return std::nan(""); default: return std::nan(""); }  return std::nan(""); };
            if (!gs.count(id)) gs[id].sort.keys = { { 0, true } };      // the installments in the order they come due (a date column starts newest first otherwise)
            gs[id].Numbers({ {1, LN_MONEY, true}, {2, LN_MONEY, false}, {3, LN_MONEY, false} });
            std::vector<DataConn::ContractInstallment> shownInst;
            for (auto& in : v.inst) if (!old || !in.future) shownInst.push_back(in);
            if (old && shownInst.size() < v.inst.size()) ImGui::TextDisabled("Παλιά σύμβαση: δεν δείχνει μελλοντικές δόσεις, μόνο ό,τι πληρώθηκε ή οφείλεται.");
            DrawMiniListN("ctinst", gs[id], cols, 6, shownInst, text, [&](const DataConn::ContractInstallment& in, int c) {
                const bool settled = ToCents(in.balance) <= 0;
                if (c == 0) CellText(DateGr(in.date).c_str());
                else if (c == 1) CellText(Eur(in.due).c_str());
                else if (c == 2) { if (ToCents(in.paid) > 0) ImGui::TextColored(kColIn, "%s", Eur(in.paid).c_str()); else ImGui::TextDisabled("—"); }
                else if (c == 3) { if (!settled) CellText(Eur(in.balance).c_str()); else ImGui::TextDisabled("—"); }
                else if (c == 4) ImGui::TextColored(settled ? kColIn : in.future ? kColSched : kColOwed, "%s", state(in).c_str());
                else if (!settled && ImGui::SmallButton(in.future ? "Επίλυση νωρίς" : "Είσπραξη")) CollectInstallments(uid0, {in}); }, [](const DataConn::ContractInstallment&) {}, text_num_ctinst);
        }
        if (kReceipts) SectionTitle(("Αποδείξεις (" + std::to_string(v.rc.size()) + ")").c_str());
        if (kReceipts && v.rc.empty()) ImGui::TextDisabled("Καμία απόδειξη ακόμα.");
        if (kReceipts) for (auto& r : v.rc) {
            ImGui::PushID(r.id);
            if (LinkCell(ReceiptNo(r))) OpenReceiptView(r.id);
            ImGui::SameLine(); ImGui::TextDisabled("%s · %s · καταχωρήθηκε %s%s", DateGr(r.issue_date).c_str(), Eur(r.total).c_str(), ShowDate(r.created_at).c_str(), r.status == "void" ? " · ΑΚΥΡΩΜΕΝΗ" : "");
            ImGui::PopID();
        }
        ImGui::End();
        if (!open) g_contractViewIds.erase(std::remove(g_contractViewIds.begin(), g_contractViewIds.end(), id), g_contractViewIds.end());
    }
}

static void DrawContractsList() {
    static int state = 1; static char text[128] = "";
    enum { CT_WHO, CT_LABEL, CT_START, CT_END, CT_TOTAL, CT_COLL, CT_OWED, CT_SCHED, CT_NEXT, CT_ACT, CT_CREATED, CT_COUNT };
    static const ListColDef cols[CT_COUNT] = {
        { "Πελάτης", ImGuiTableColumnFlags_WidthFixed, 220.0f, true },     { "Σύμβαση", ImGuiTableColumnFlags_WidthFixed, 240.0f, true },
        { "Έναρξη", ImGuiTableColumnFlags_WidthFixed, 95.0f, true },       { "Ενεργή έως", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Τιμή σύμβασης", ImGuiTableColumnFlags_WidthFixed, 100.0f, true }, { "Πληρώθηκαν", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Οφείλονται", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },  { "Μελλοντικές", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
        { "Επόμενη δόση", ImGuiTableColumnFlags_WidthFixed, 110.0f, true }, { "", ImGuiTableColumnFlags_WidthFixed, 80.0f, false },
        { "Ημ/νία Εισαγωγής", ImGuiTableColumnFlags_WidthFixed, 150.0f, true } };
    static ListModel<DataConn::Contract> m;
    m.Init(CT_COUNT, {{CT_START, true}}, 20);        // from the earliest to the future ones
    { static bool once = false; if (!once) { once = true; m.g.order = { CT_WHO, CT_LABEL, CT_CREATED, CT_START, CT_END, CT_TOTAL, CT_COLL, CT_OWED, CT_SCHED, CT_NEXT, CT_ACT }; } }
    bool ch = false;
    ImGui::SetNextItemWidth(120); ch |= ImGui::Combo("##ctstate", &state, "Όλες\0Τρέχουσες\0Παλιές\0Προς κατανομή\0");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("«Προς κατανομή»: όσες έγιναν με τελικό ποσό και δεν έχουν πακέτο ακόμα");
    ImGui::SameLine(); 
    if (ch) m.g.pager.Reset();
    const std::string key = std::to_string(state) + "|" + text;
    static Cached<DataConn::ContractTotals> tc;
    const auto& t = tc.get(key, [&] { return g_app.conn->contractTotals(0, state, text); });
    ImGui::Text("%d συμβάσεις · ", t.count); ImGui::SameLine(0, 0);
    ImGui::TextColored(ImVec4(0.55f, 0.80f, 1.0f, 1), "αξία %s", Eur(t.total).c_str()); ImGui::SameLine();
    ImGui::TextColored(kColIn, "· πληρώθηκαν %s", Eur(t.collected).c_str()); ImGui::SameLine();
    ImGui::TextColored(kColOwed, "· οφείλονται %s", Eur(t.owedNow).c_str()); ImGui::SameLine();
    if (state != 2) ImGui::TextColored(kColSched, "· μελλοντικές %s", Eur(t.scheduled).c_str());      // old ones: nothing is coming
    else ImGui::NewLine();          // (end the line, or the list starts beside it)
    auto ctFetch = [&](const SortSpec& s, int off, int lim) { return g_app.conn->pageContracts(0, state, text, MapSort(s, {{CT_WHO, 0}, {CT_LABEL, 1}, {CT_START, 2}, {CT_END, 3}, {CT_TOTAL, 4}, {CT_COLL, 5}, {CT_OWED, 6}, {CT_SCHED, 7}, {CT_NEXT, 8}}), off, lim); };
    auto ctText = [](const DataConn::Contract& r, int c) -> std::string {
        switch (c) { case CT_CREATED: return ShowDate(r.created_at); case CT_WHO: return r.user_name; case CT_LABEL: return r.label; case CT_START: return DateGr(r.start_date); case CT_END: return DateGr(r.end_date); case CT_TOTAL: return Eur(r.total);
                     case CT_COLL: return Eur(r.collected); case CT_OWED: return Eur(r.owedNow); case CT_SCHED: return Eur(r.scheduled); case CT_NEXT: return r.next_date.empty() ? std::string() : DateGr(r.next_date); default: return ""; } };
    m.g.DrawClearFilters();
    const auto& pg = m.LoadF(key, ctFetch, [&] { return t.count; }, ctText, CT_COUNT);
    auto ctNum = [](const auto& r, int c) -> double { return c == CT_TOTAL ? r.total : c == CT_COLL ? r.collected : c == CT_OWED ? r.owedNow : c == CT_SCHED ? r.scheduled : std::nan(""); };
    m.SetData(key, ctFetch, ctText, CT_COUNT);
    m.numOf = ctNum;
    m.dbTotals = [tot = t.total, coll = t.collected, owed = t.owedNow, sched = t.scheduled] {      // the database's sums of the same query (contractTotals)
        return ListDbSums({ {CT_TOTAL, tot}, {CT_COLL, coll}, {CT_OWED, owed}, {CT_SCHED, sched} }); };
    float h = std::max(160.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.6f);
    m.g.Numbers({ {CT_TOTAL, LN_MONEY, true}, {CT_COLL, LN_MONEY, false}, {CT_OWED, LN_MONEY, false}, {CT_SCHED, LN_MONEY, false} });
    static bool linked = false;      // the press was on the client or the package: the row does not open the contract too
    if (m.g.Begin("contracts", "cttable", cols, CT_COUNT, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable, ImVec2(0, h))) {
        auto P = [&](int col) { return m.g.Pos(col); };
        for (auto& r : pg.rows) {
            ImGui::PushID(r.id); m.g.Row();
            ImGui::TableSetColumnIndex(0); if (RowClick("##row") && !linked) OpenContractView(r.id);
            ImGui::TableSetColumnIndex(P(CT_WHO)); if (LinkCell(r.user_name)) { linked = true; OpenUserProfile(r.user_id); }
            ImGui::TableSetColumnIndex(P(CT_LABEL));
            if (r.toDistribute || (r.source_type == "service" && r.source_id == SumServiceId())) {      // a final sum: no package (yet)
                ImGui::TextColored(kColOwed, "Προς κατανομή"); ImGui::SameLine(); CellText(r.label.c_str());
            } else if (r.source_type == "package") {
                if (LinkCell(r.label)) { linked = true; OpenPackageView(r.source_id); }
            } else CellText(r.label.c_str());
            if (r.cancelled) { ImGui::SameLine(); ImGui::TextDisabled(ToCents(r.owedNow) > 0 ? "(ακυρωμένη, οφείλει)" : "(ακυρωμένη, ολοκληρώθηκε)"); }
            ImGui::TableSetColumnIndex(P(CT_CREATED)); ImGui::TextDisabled("%s", ShowDate(r.created_at).c_str());
            ImGui::TableSetColumnIndex(P(CT_START)); CellText(DateGr(r.start_date).c_str());
            ImGui::TableSetColumnIndex(P(CT_END)); CellText(DateGr(r.end_date).c_str());
            ImGui::TableSetColumnIndex(P(CT_TOTAL)); CellText(Eur(r.total).c_str());
            ImGui::TableSetColumnIndex(P(CT_COLL)); ImGui::TextColored(kColIn, "%s", Eur(r.collected).c_str());
            ImGui::TableSetColumnIndex(P(CT_OWED)); if (ToCents(r.owedNow) > 0) ImGui::TextColored(kColOwed, "%s", Eur(r.owedNow).c_str()); else ImGui::TextDisabled("—");
            const bool old = r.cancelled || !r.open || (!r.end_date.empty() && r.end_date < CurrentDateString());     // nothing more is coming
            ImGui::TableSetColumnIndex(P(CT_SCHED)); if (!old && ToCents(r.scheduled) > 0) ImGui::TextColored(kColSched, "%s", Eur(r.scheduled).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(CT_NEXT)); if (!old && !r.next_date.empty()) CellText(DateGr(r.next_date).c_str()); else ImGui::TextDisabled("—");
            ImGui::TableSetColumnIndex(P(CT_ACT));
            if (r.toDistribute || (r.source_type == "service" && r.source_id == SumServiceId())) { if (ImGui::SmallButton("Κατανομή…")) OpenContractView(r.id); if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ορίστε ποιες υπηρεσίες / πακέτο περιλάμβανε (για τα στατιστικά τους)."); }
            else if (ImGui::SmallButton("Άνοιγμα")) OpenContractView(r.id);
            ImGui::PopID();
        }
        m.g.End();
    }
    if (!ImGui::IsMouseDown(0) && !ImGui::IsMouseReleased(0)) linked = false;
    DrawPager(m.g.pager, "ctpg");
}

static int g_ctPkgReq = -1;           // «Χρέωση πακέτου» anywhere: a new contract for it instead
static bool g_ctNewTabReq = false;
void OpenContractForPackage(int pkgId) { g_ctPkgReq = pkgId; g_ctNewTabReq = true; GoToPage(PAGE_CONTRACTS); }
static void DrawNewContract() {
    // kind 0: a package (the blueprint: its services). Times, prices and partners are this contract's own; other services make a new
    // package together with the contract. kind 1: only a final sum, its package told later from the contract's window
    static int client = -1, kind = 0, pkg = -1, lastPkg = -1, months = 12, nPay = 12; static bool ownDates = false; static std::vector<std::string> dates;
    static std::string start = CurrentDateString(), msg;
    static TextBuf notes, sumLabel, sumPrice; static std::vector<CtLine> lines; static CtNewPackage np;
    ImGui::TextDisabled("Σταθερή τιμή για όλη τη διάρκεια, σε δόσεις. Οι επόμενες δόσεις μένουν μελλοντικές και οφείλονται μόλις περάσει η ημερομηνία τους.");
    {   // the contracts made so far, without their client: one click fills in the same package, times, prices, partners and installments
        static Cached<std::vector<DataConn::Contract>> tpl;
        const auto& t = tpl.get("", [] { return g_app.conn->contractTemplates(12); });
        if (!t.empty()) {
            ImGui::TextDisabled("Προηγούμενες συμβάσεις:");
            for (auto& x : t) {
                const std::string lbl = x.label + " · " + Eur(x.total) + " · " + std::to_string(x.installments) + " δόσεις";
                if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize(lbl.c_str()).x + 40) ImGui::SameLine();
                ImGui::PushID(x.id);
                if (ImGui::SmallButton(lbl.c_str())) {
                    months = x.months; nPay = x.installments; ownDates = false;
                    if (x.toDistribute || x.source_type != "package") { kind = 1; sumLabel.set(x.label); sumPrice.set(FormatMoney(x.total)); }
                    else { kind = 0; pkg = lastPkg = x.source_id; lines = CtOfContract(x.id); for (auto& l : lines) if (l.items.empty()) l.itemsSet = false; if (lines.empty()) lines = CtOfPackage(pkg); np.set(g_app.conn->getPackageLabel(pkg) + " (παραλλαγή)"); }
                }
                ImGui::PopID();
            }
            ImGui::Separator();
        }
    }
    ImGui::AlignTextToFramePadding(); CellText("Πελάτης:"); ImGui::SameLine(110); PickClient("ctcli", client, 360);
    ImGui::AlignTextToFramePadding(); CellText("Για:"); ImGui::SameLine(110);
    if (g_ctPkgReq > 0) { kind = 0; pkg = g_ctPkgReq; lastPkg = -1; g_ctPkgReq = -1; }
    ImGui::RadioButton("Πακέτο", &kind, 0); ImGui::SameLine(); ImGui::RadioButton("Τελικό ποσό", &kind, 1);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Μόνο ένα συνολικό ποσό, σε δόσεις. Τι περιλαμβάνει ορίζεται αργότερα από την καρτέλα της σύμβασης.");
    ImGui::SameLine();
    if (kind == 1) { ImGui::SetNextItemWidth(320); UiInputTextWithHint("##ctsumlabel", "περιγραφή, π.χ. Ετήσια συντήρηση", sumLabel.data, sizeof(sumLabel.data)); }
    else {
        PickPackage("ctpkg", pkg, 320); ImGui::SameLine();
        if (ImGui::Button("+ Νέο πακέτο από την αρχή")) { pkg = lastPkg = -1; lines.assign(1, CtLine{}); np.set(""); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Το πακέτο φτιάχνεται μαζί με τη σύμβαση και μπορεί να ξαναχρησιμοποιηθεί.");
        static Cached<std::vector<std::pair<int, std::string>>> top;
        const auto& t = top.get("", [] { return g_app.conn->topContractPackages(6); });
        if (!t.empty()) { ImGui::TextDisabled("Συχνά πακέτα:"); for (auto& [id, label] : t) { ImGui::SameLine(); ImGui::PushID(id); if (ImGui::SmallButton(label.c_str())) { pkg = id; lastPkg = -1; } ImGui::PopID(); } }
        if (pkg > 0 && pkg != lastPkg) { lastPkg = pkg; lines = CtOfPackage(pkg); np.set(g_app.conn->getPackageLabel(pkg) + " (παραλλαγή)"); }
    }
    ImGui::AlignTextToFramePadding(); CellText("Έναρξη:"); ImGui::SameLine(110); DatePicker("ctstart", start, ImVec2(0, 1));
    ImGui::AlignTextToFramePadding(); CellText("Διάρκεια:"); ImGui::SameLine(110); ImGui::SetNextItemWidth(120); if (ImGui::InputInt("μήνες##ctmonths", &months)) months = std::max(1, std::min(months, 600));
    ImGui::AlignTextToFramePadding(); CellText("Πληρωμές:"); ImGui::SameLine(110); ImGui::SetNextItemWidth(120); if (ImGui::InputInt("δόσεις##ctpay", &nPay)) nPay = std::max(1, std::min(nPay, 600));
    ImGui::SameLine(); ImGui::Checkbox("Δικές μου ημερομηνίες", &ownDates);
    {   // evenly over the duration by default; with own dates every payment gets its own day
        const auto even = g_app.conn->contractDefaultDates(start, months, nPay);
        static std::string lastPlan; const std::string plan = start + "|" + std::to_string(months) + "|" + std::to_string(nPay);
        if (!ownDates || plan != lastPlan) dates = even;
        lastPlan = plan;
        if (ownDates) {
            ImGui::BeginChild("##ctdates", ImVec2(0, std::min(220.0f, 34.0f * (float)nPay + 8.0f)), ImGuiChildFlags_Border);
            for (int i = 0; i < nPay; i++) { ImGui::PushID(i); ImGui::AlignTextToFramePadding(); ImGui::Text("Δόση %d:", i + 1); ImGui::SameLine(90); DatePicker("ctd", dates[i], ImVec2(0, 1)); ImGui::PopID(); }
            ImGui::EndChild();
        } else if (!dates.empty()) ImGui::TextDisabled("Δόσεις: %s, %s%s έως %s", DateGr(dates.front()).c_str(), dates.size() > 1 ? DateGr(dates[1]).c_str() : "", dates.size() > 2 ? ", ..." : "", DateGr(dates.back()).c_str());
    }
    long long total = 0; bool ok = true, changed = false;
    if (kind == 1) {
        ImGui::AlignTextToFramePadding(); CellText("Τελικό ποσό:"); ImGui::SameLine(110); ImGui::SetNextItemWidth(140); UiInputNumber("€##ctsum", sumPrice.data, sizeof(sumPrice.data));
        double p = 0; if (!sumPrice.str().empty() && (!ParseMoney(sumPrice.str(), p) || ToCents(p) < 0)) { ok = false; ImGui::TextColored(kColOut, "Το ποσό δεν είναι έγκυρο."); }
        total = ToCents(p);
    }
    else if (lines.empty()) ImGui::TextDisabled("Διαλέξτε πακέτο, ή φτιάξτε νέο από την αρχή.");
    else {
        ok = CtEditLines("ctnewlines", lines, total);
        changed = !CtSamePackage(pkg, lines);
        if (changed && !CtNewPackageFields(np, pkg > 0)) ok = false;
    }
    const auto shortOf = kind == 0 ? StockShort(CtNeed(lines)) : std::vector<std::string>{};
    for (auto& w : shortOf) ImGui::TextColored(kColOwed, "%s", w.c_str());
    if (total > 0) ImGui::TextColored(kColIn, "Σύνολο %s · %d δόσεις των περίπου %s", Eur(FromCents(total)).c_str(), nPay, Eur(FromCents(total / nPay)).c_str());
    UiInputText("Σημειώσεις", notes.data, sizeof(notes.data));
    if (!msg.empty()) ImGui::TextColored(kColOut, "%s", ShowDate(msg).c_str());
    ImGui::BeginDisabled(!ok || client <= 0 || total <= 0 || start.empty());
    if (FormButton("Δημιουργία σύμβασης", ImVec2(200, 0))) {
        DataConn::Contract c; c.user_id = client; c.start_date = start; c.installments = nPay; c.months = months; if (ownDates) c.dates = dates; c.notes = notes.str();
        std::vector<DataConn::ContractItem> items;
        if (kind == 1) {
            c.source_type = "service"; c.source_id = SumServiceId(); c.label = VTrim(sumLabel.str()).empty() ? std::string("Σύμβαση") : VTrim(sumLabel.str());
            DataConn::ContractItem it; it.service_id = SumServiceId(); it.label = "— (τελικό ποσό)"; it.amount = FromCents(total); items.push_back(it);
        } else {
            c.source_type = "package"; c.source_id = pkg; c.lines = CtOut(lines); c.label = changed ? VTrim(np.name.str()) : g_app.conn->getPackageLabel(pkg);
            for (auto& l : lines) { DataConn::ContractItem it; it.service_id = l.sid; it.label = g_app.conn->getServiceById(l.sid).label; it.amount = FromCents(l.cents()); items.push_back(it); }
        }
        std::vector<FieldDiff> d = { {"Πελάτης", "-", g_app.userName(client)}, {"Σύμβαση", "-", c.label}, {"Έναρξη", "-", DateGr(start)},
                                     {"Τιμή σύμβασης", "-", Eur(FromCents(total))}, {"Διάρκεια", "-", std::to_string(months) + " μήνες"}, {"Δόσεις", "-", std::to_string(nPay)} };
        const bool mk = kind == 0 && changed; const std::string nn = VTrim(np.name.str()), nc = VTrim(np.code.str()), ns = VTrim(np.special.str());
        if (mk) d.push_back({"Νέο πακέτο", "-", nn});
        if (kind == 0) if (const std::string p = CtProducts(lines); !p.empty()) d.push_back({"Από την αποθήκη", "-", p});
        for (auto& w : shortOf) d.push_back({"Προσοχή", "-", w});
        RequestConfirm("Νέα σύμβαση", d, [c, items, mk, nn, nc, ns]() mutable {
            if (mk) {                                    // the blueprint first; if the contract is then refused, the next try uses the same one
                const int made = g_app.conn->createPackage(nn, nc, ns, c.lines); if (made <= 0) { msg = g_app.conn->takeLastError(); return; }
                c.source_id = pkg = lastPkg = made;
            }
            const int id = g_app.conn->addContract(c, items);
            if (id > 0) { OpenContractView(id); msg.clear(); lines.clear(); pkg = lastPkg = -1; notes.set(""); sumLabel.set(""); sumPrice.set(""); }
            else msg = g_app.conn->takeLastError();
            g_app.reloadAll();
        });
    }
    ImGui::EndDisabled();
}

void DrawContractsScreen() {
    ImGui::SetWindowFontScale(1.2f); CellText("Συμβάσεις"); ImGui::SetWindowFontScale(1.0f);
    if (ImGui::BeginTabBar("contracttabs")) {
        if (ImGui::BeginTabItem("Τρέχουσες συμβάσεις")) { DrawContractsList(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Πακέτα")) { DrawMasterServicesScreen(); ImGui::EndTabItem(); }      // packages are made for contracts: they live here
        if (ImGui::BeginTabItem("Νέα σύμβαση", nullptr, g_ctNewTabReq ? ImGuiTabItemFlags_SetSelected : 0)) { g_ctNewTabReq = false; DrawNewContract(); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
}