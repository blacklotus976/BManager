// Going back in time, for some things only (included by SqliteConn.cpp).
//
// The audit log keeps every row before and after each change, so «as it was after entry N» is: for each row changed since,
// the values its first later change found. What changed is split in groups that do not depend on each other (a building's
// management, a client with their charges and contracts, the store, the catalogue, the partners, the notes) and only the
// chosen groups go back. Going back is itself written to the log, so nothing is lost and it can be taken back the same way.
//
// The map (which record belongs to what):
//   tied together   allocation - its payment and charge | fund move - its payment, charge, κοινόχρηστο | expense share - its move
//                   monthly bill - its lines, payments, κοινόχρηστο and shares | charge - its contract | contract - its lines
//                   store move - its charge / contract | clearance - its charges | receipt - its payments
//   belongs to      a building: all the above when a κοινόχρηστο, a month or a fund move is in it, its apartments and residents
//                   a client: their charges, payments, contracts, offers | the store | the partners | the catalogue | the notes
//   shared          a service, partner, product, apartment made since stays when something that does not go back still uses it

namespace {
struct RwLink { const char* table; const char* col; const char* to; };
const RwLink kRwLinks[] = {
    { "charges", "contract_id", "contracts" }, { "payments", "receipt_id", "receipts" }, { "allocations", "payment_id", "payments" }, { "allocations", "charge_id", "charges" },
    { "partner_costs", "charge_id", "charges" }, { "partner_docs", "charge_id", "charges" }, { "partner_docs", "payment_id", "payments" }, { "settle_terms", "charge_id", "charges" },
    { "settle_costs", "job_id", "settle_terms" }, { "offer_uses", "charge_id", "charges" }, { "receipt_lines", "receipt_id", "receipts" }, { "receipt_lines", "charge_id", "charges" },
    { "joint_shares", "op_id", "joint_ops" }, { "monthly_bills", "op_id", "joint_ops" }, { "monthly_bill_reasons", "bill_id", "monthly_bills" },
    { "bill_line_pays", "bill_id", "monthly_bills" }, { "bill_whole_paid", "bill_id", "monthly_bills" },
    { "fund_moves", "payment_id", "payments" }, { "fund_moves", "charge_id", "charges" }, { "fund_moves", "joint_op_id", "joint_ops" }, { "fund_moves", "allocation_id", "allocations" },
    { "expense_shares", "move_id", "fund_moves" }, { "contract_items", "contract_id", "contracts" }, { "contract_lines", "contract_id", "contracts" },
    { "contract_cancels", "contract_id", "contracts" }, { "contract_service_split", "contract_id", "contracts" },
    { "store_moves", "charge_id", "charges" }, { "store_moves", "contract_id", "contracts" },
    { "settlement_lines", "settlement_id", "settlements" }, { "settlement_lines", "charge_id", "charges" }, { "settlement_lines", "job_id", "settle_terms" }, { "settlement_lines", "cost_charge_id", "charges" },
    { "payment_plans", "batch_id", "payment_batches" },
};
// a row of these is never left behind half: what hangs on it is money
const std::set<std::string> kRwWhole = { "charges", "payments", "allocations", "contracts", "monthly_bills", "joint_ops", "fund_moves", "settlements", "receipts" };

using RwFields = std::vector<std::pair<std::string, std::string>>;
int RwInt(const RwFields& f, const char* k) { return std::atoi(JsonField(f, k).c_str()); }
const char* RwEntityTable(const std::string& e) {
    return e == "client" || e == "user" ? "users" : e == "building" ? "buildings" : e == "apartment" ? "apartments" : e == "service" ? "services" : e == "partner" ? "partners"
         : e == "note" ? "notes" : e == "receipt" ? "receipts" : e == "payment" ? "payments" : e == "charge" ? "charges" : "";
}

struct Rewinder {
    sqlite3* db;
    struct Row { std::string table; long long rid = 0; bool had = false, live = false; std::string then, now, first, last; };
    std::vector<Row> rows;                                        // what differs between then and now
    std::map<std::pair<std::string, long long>, int> at;          // tables with an integer key: the row's place in rows
    std::map<std::string, bool> keyed;
    std::map<std::string, std::vector<std::string>> cols;
    std::map<std::string, sqlite3_stmt*> readers;
    std::map<int, int> batchBuilding;
    std::vector<DataConn::RewindGroup> groups; std::vector<std::vector<int>> members;

    explicit Rewinder(sqlite3* d) : db(d) {}
    ~Rewinder() { for (auto& [t, s] : readers) sqlite3_finalize(s); }

    template <class F> bool each(const std::string& sql, F f) {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) return false;
        while (sqlite3_step(st) == SQLITE_ROW) f(st);
        sqlite3_finalize(st); return true;
    }
    long long one(const std::string& sql) { long long v = 0; each(sql, [&](sqlite3_stmt* s) { v = sqlite3_column_int64(s, 0); }); return v; }
    void learn(const std::string& t) {
        if (cols.count(t)) return;
        auto& c = cols[t]; int pk = 0; bool integer = false;
        each("PRAGMA table_info(" + t + ")", [&](sqlite3_stmt* s) { c.push_back(ColText(s, 1)); if (sqlite3_column_int(s, 5) > 0) { pk++; integer = ColText(s, 2) == "INTEGER"; } });
        keyed[t] = pk == 1 && integer;
    }
    std::string liveRow(const std::string& t, long long rid) {
        auto it = readers.find(t);
        if (it == readers.end()) { sqlite3_stmt* s = nullptr; sqlite3_prepare_v2(db, ("SELECT " + JsonRowExpr(db, t, "") + " FROM " + t + " WHERE rowid = ?").c_str(), -1, &s, nullptr); it = readers.emplace(t, s).first; }
        std::string j; if (!it->second) return j;
        sqlite3_bind_int64(it->second, 1, rid);
        if (sqlite3_step(it->second) == SQLITE_ROW) j = ColText(it->second, 0);
        sqlite3_reset(it->second); return j;
    }
    // a row as it is, or as it last was
    RwFields fields(const std::string& t, long long id) {
        auto it = at.find({ t, id });
        if (it != at.end()) return FlatJson(rows[it->second].live ? rows[it->second].now : rows[it->second].then);
        return FlatJson(liveRow(t, id));
    }
    static std::string label(const RwFields& f) {
        for (const char* k : { "full_name", "address", "label", "name", "title" }) { const std::string v = JsonField(f, k); if (!v.empty()) return v; }
        return "#" + JsonField(f, "id");
    }

    bool read(long long afterId) {
        const std::string after = std::to_string(afterId);
        std::set<std::string> known, upgrades;
        for (const char* t : kAuditedTables) if (TableExists(db, t)) known.insert(t);
        // what an upgrade of the program wrote (the same second as its BASELINE rows) is not a change of the user's
        each("SELECT DISTINCT changed_at FROM audit_log WHERE id > " + after + " AND action_type = 'BASELINE' AND actor LIKE 'migration v%'", [&](sqlite3_stmt* s) { upgrades.insert(ColText(s, 0)); });
        std::map<std::pair<std::string, long long>, int> open;    // the life of the row being followed
        const bool ok = each("SELECT table_name, record_id, action_type, COALESCE(old_data,''), changed_at, COALESCE(new_data,''), datetime(changed_at,'localtime') FROM audit_log WHERE id > " + after +
             " AND category = 'business' AND action_type IN ('INSERT','UPDATE','DELETE') ORDER BY id", [&](sqlite3_stmt* s) {
            const std::string t = ColText(s, 0), act = ColText(s, 2);
            if (!known.count(t) || upgrades.count(ColText(s, 4))) return;
            learn(t);
            const std::string old = ColText(s, 3);
            // a scheduled charge that fell due by its date: the calendar did it
            if (t == "charges" && act == "UPDATE") {
                const auto a = FlatJson(old), b = FlatJson(ColText(s, 5));
                if (JsonField(a, "status") == "future" && JsonField(b, "status") == "pending") {
                    bool only = true; for (auto& [k, v] : a) if (k != "status" && JsonField(b, k.c_str()) != v) { only = false; break; }
                    if (only) return;
                }
            }
            const std::pair<std::string, long long> key{ t, sqlite3_column_int64(s, 1) };
            auto it = open.find(key);
            if (it == open.end()) {
                Row r; r.table = t; r.rid = key.second; r.had = act != "INSERT"; if (r.had) r.then = old; r.first = ColText(s, 6);
                rows.push_back(r); it = open.emplace(key, (int)rows.size() - 1).first;
            }
            Row& r = rows[it->second]; r.live = act != "DELETE"; r.last = ColText(s, 6);
            if (!r.live) { r.now = old; if (!keyed[t]) open.erase(it); }         // no key of its own: a later row with this number is another row
        });
        if (!ok) return false;
        std::vector<Row> net;
        for (auto& r : rows) {
            if (r.live) { r.now = liveRow(r.table, r.rid); r.live = !r.now.empty(); }
            if (!r.had && !r.live) continue;                      // came and went since
            if (r.had && r.live) {
                const auto a = FlatJson(r.then), b = FlatJson(r.now); bool same = true;
                for (auto& [k, v] : a) { bool has = false; for (auto& [k2, v2] : b) if (k2 == k) { has = true; if (v2 != v) same = false; break; } (void)has; if (!same) break; }
                if (same) continue;
            }
            net.push_back(std::move(r));
        }
        // written again as it was, under another number (tables with no key of their own): no change
        std::map<std::string, std::vector<int>> gone; std::set<int> same;
        auto text = [](const std::string& t, const std::string& j) { std::string s = t; for (auto& [k, v] : FlatJson(j)) s += "|" + k + "=" + v; return s; };
        for (int i = 0; i < (int)net.size(); i++) if (!keyed[net[i].table] && net[i].had && !net[i].live) gone[text(net[i].table, net[i].then)].push_back(i);
        for (int i = 0; i < (int)net.size(); i++) if (!keyed[net[i].table] && !net[i].had && net[i].live) {
            auto it = gone.find(text(net[i].table, net[i].now)); if (it == gone.end() || it->second.empty()) continue;
            same.insert(i); same.insert(it->second.back()); it->second.pop_back(); }
        rows.clear(); for (int i = 0; i < (int)net.size(); i++) if (!same.count(i)) rows.push_back(std::move(net[i]));
        for (int i = 0; i < (int)rows.size(); i++) if (keyed[rows[i].table]) at[{ rows[i].table, rows[i].rid }] = i;
        return true;
    }

    void learnBatches() {
        auto add = [&](const RwFields& f) {
            const int b = RwInt(f, "building_id"); if (b <= 0) return;
            if (const int k = RwInt(f, "batch_id"); k > 0) batchBuilding[k] = b;
            if (const int k = RwInt(FlatJson(JsonField(f, "params_json")), "cost_batch"); k > 0) batchBuilding[k] = b; };
        if (TableExists(db, "joint_ops")) each("SELECT " + JsonRowExpr(db, "joint_ops", "") + " FROM joint_ops", [&](sqlite3_stmt* s) { add(FlatJson(ColText(s, 0))); });
        for (auto& r : rows) if (r.table == "joint_ops" && r.had) add(FlatJson(r.then));
    }

    // whose is this row: "building:3", "user:7", "store", "partners", "catalog", "notes"
    std::string owner(const std::string& t, const RwFields& f, int depth = 0) {
        if (f.empty() || depth > 6) return "";
        auto up = [&](const char* table, const char* col) -> std::string { const int id = RwInt(f, col); return id > 0 ? owner(table, fields(table, id), depth + 1) : std::string(); };
        auto user = [&]() -> std::string { const int id = RwInt(f, "user_id"); return id > 0 ? "user:" + std::to_string(id) : std::string(); };
        if (t == "buildings") return "building:" + JsonField(f, "id");
        if (t == "users") {
            if (RwInt(f, "resident") == 1) { const std::string b = up("apartments", "apartment_id"); if (!b.empty()) return b; }
            return "user:" + JsonField(f, "id"); }
        if (t == "residents") return up("apartments", "apartment_id");
        if (t == "charges" || t == "payment_batches") {
            const int k = RwInt(f, t == "charges" ? "batch_id" : "id"); auto b = batchBuilding.find(k);
            if (b != batchBuilding.end()) return "building:" + std::to_string(b->second);
            if (t == "payment_batches") {
                std::string o;
                each("SELECT user_id FROM charges WHERE batch_id = " + std::to_string(k) + " AND user_id IS NOT NULL LIMIT 1", [&](sqlite3_stmt* s) { o = "user:" + ColText(s, 0); });
                if (o.empty()) for (auto& r : rows) if (r.table == "charges" && r.had && !r.live) { const auto c = FlatJson(r.then); if (RwInt(c, "batch_id") == k && RwInt(c, "user_id") > 0) { o = "user:" + JsonField(c, "user_id"); break; } }
                return o.empty() ? "partners" : o; }
            const std::string u = user(); if (!u.empty()) return u;
            const std::string c = up("contracts", "contract_id"); return c.empty() ? "partners" : c; }
        if (t == "payments" || t == "contracts" || t == "residencies" || t == "user_deletions") { const std::string u = user(); return u.empty() ? "partners" : u; }
        if (t == "receipts") { const std::string u = user(); return !u.empty() ? u : RwInt(f, "building_id") > 0 ? "building:" + JsonField(f, "building_id") : "partners"; }
        if (t == "offers") { const std::string u = user(); return u.empty() ? "catalog" : u; }
        if (t == "attachments" || t == "record_deletions") {
            const std::string to = RwEntityTable(JsonField(f, "entity")); const int id = RwInt(f, t == "attachments" ? "entity_id" : "record_id");
            const std::string o = to.empty() || id <= 0 ? std::string() : owner(to, fields(to, id), depth + 1);
            return o.empty() ? "notes" : o; }
        if (t == "store_moves") { std::string o = up("charges", "charge_id"); if (o.empty() || o == "partners") o = up("contracts", "contract_id"); return o.empty() ? "store" : o; }
        if (t == "payment_plans") return up("payment_batches", "batch_id");
        if (t == "store_items" || t == "store_item_partners") return "store";
        if (t == "partners" || t == "settlements") return "partners";
        if (t == "notes") return "notes";
        for (auto& l : kRwLinks) if (t == l.table) { const std::string o = up(l.to, l.col); if (!o.empty()) return o; }
        if (const int b = RwInt(f, "building_id"); b > 0) return "building:" + std::to_string(b);
        return "catalog";
    }
    static int rank(const std::string& o) { return o.rfind("building:", 0) == 0 ? 0 : o.rfind("user:", 0) == 0 ? 1 : o == "store" ? 2 : o == "partners" ? 3 : o == "catalog" ? 4 : 5; }

    void split() {
        learnBatches();
        std::vector<int> p(rows.size()); for (size_t i = 0; i < p.size(); i++) p[i] = (int)i;
        auto root = [&](int x) { while (p[x] != x) { p[x] = p[p[x]]; x = p[x]; } return x; };
        std::vector<std::string> own(rows.size());
        for (int i = 0; i < (int)rows.size(); i++) {
            const Row& r = rows[i];
            for (int side = 0; side < 2; side++) {
                if (side == 0 ? !r.had : !r.live) continue;
                const auto f = FlatJson(side == 0 ? r.then : r.now);
                for (auto& l : kRwLinks) if (r.table == l.table) { auto it = at.find({ l.to, RwInt(f, l.col) }); if (it != at.end()) p[root(i)] = root(it->second); }
                if (r.table == "attachments") { auto it = at.find({ RwEntityTable(JsonField(f, "entity")), RwInt(f, "entity_id") }); if (it != at.end()) p[root(i)] = root(it->second); }
                if (side == 0 || own[i].empty()) own[i] = owner(r.table, f);
            }
            if (own[i].empty()) own[i] = "notes";
        }
        // what is tied together goes to one owner: the building before the client, the client before the rest
        std::map<int, std::set<std::string>> who;
        for (int i = 0; i < (int)rows.size(); i++) {
            auto& w = who[root(i)];
            if (w.empty() || rank(own[i]) == rank(*w.begin())) w.insert(own[i]);
            else if (rank(own[i]) < rank(*w.begin())) { w.clear(); w.insert(own[i]); }
        }
        std::map<std::string, std::string> op;                    // owners that share something go back together
        auto oroot = [&](std::string x) { op.emplace(x, x); while (op[x] != x) x = op[x]; return x; };
        for (auto& [r, w] : who) for (auto& o : w) { const std::string a = oroot(*w.begin()), b = oroot(o); if (a != b) op[b] = a; }
        std::map<std::string, std::set<std::string>> all; for (auto& [o, x] : op) all[oroot(o)].insert(o);
        std::map<std::string, int> place;
        for (int i = 0; i < (int)rows.size(); i++) {
            const std::string o = oroot(*who[root(i)].begin());
            auto it = place.find(o);
            if (it == place.end()) {
                DataConn::RewindGroup g; int n = 0;
                for (auto& x : all[o]) {
                    g.key += (g.key.empty() ? "" : "+") + x;
                    const auto c = x.find(':'); if (c == std::string::npos) continue;
                    if (++n > 3) continue;
                    g.title += (g.title.empty() ? "" : " + ") + label(fields(x[0] == 'b' ? "buildings" : "users", std::atoll(x.c_str() + c + 1))); }
                if (n > 3) g.title += " + " + std::to_string(n - 3) + " ακόμη";
                g.kind = o.substr(0, o.find(':')); g.first = rows[i].first; g.last = rows[i].last;
                it = place.emplace(o, (int)groups.size()).first; groups.push_back(g); members.emplace_back();
            }
            auto& g = groups[it->second]; members[it->second].push_back(i);
            const Row& r = rows[i];
            if (r.first < g.first) g.first = r.first; if (r.last > g.last) g.last = r.last;
            DataConn::RewindPart* part = nullptr; for (auto& x : g.parts) if (x.table == r.table) part = &x;
            if (!part) { g.parts.push_back({ r.table }); part = &g.parts.back(); }
            if (!r.had) { g.added++; part->added++; } else if (!r.live) { g.removed++; part->removed++; } else { g.changed++; part->changed++; }
        }
    }

    std::string err;
    bool run(const std::string& sql, const std::string& json, long long rid, bool useRid) {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { err = sqlite3_errmsg(db); return false; }
        if (!json.empty()) sqlite3_bind_text(st, 1, json.c_str(), -1, SQLITE_TRANSIENT);
        if (useRid) sqlite3_bind_int64(st, 2, rid);
        const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) err = sqlite3_errmsg(db);
        sqlite3_finalize(st); return ok;
    }
    bool put(const Row& r, const std::string& json, bool insert) {
        const auto f = FlatJson(json); std::string a, b;
        for (auto& c : cols[r.table]) { bool has = false; for (auto& [k, v] : f) if (k == c) { has = true; break; } if (!has) continue;
            const std::string v = "json_extract(?1, '$.\"" + c + "\"')";
            if (insert) { a += (a.empty() ? "" : ", ") + ("\"" + c + "\""); b += (b.empty() ? "" : ", ") + v; }
            else a += (a.empty() ? "" : ", ") + ("\"" + c + "\" = ") + v; }
        return insert ? run("INSERT INTO " + r.table + " (" + a + ") VALUES (" + b + ")", json, 0, false)
                      : run("UPDATE " + r.table + " SET " + a + " WHERE rowid = ?2", json, r.rid, true);
    }
    bool drop(const std::string& t, long long rid) { return run("DELETE FROM " + t + " WHERE rowid = ?2 AND ?1 IS NULL", "", rid, true); }

    // the chosen groups as they were; then every link must still hold: what the rest still needs stays (or comes back)
    bool apply(const std::set<std::string>& keys, DataConn::RewindResult& res) {
        using Bad = std::tuple<std::string, long long, std::string, int>;
        auto broken = [&]() { std::set<Bad> b; each("PRAGMA foreign_key_check", [&](sqlite3_stmt* s) { b.insert({ ColText(s, 0), sqlite3_column_int64(s, 1), ColText(s, 2), sqlite3_column_int(s, 3) }); }); return b; };
        const std::set<Bad> before = broken();
        std::vector<int> pick; std::set<int> chosen;
        for (size_t g = 0; g < groups.size(); g++) if (keys.count(groups[g].key)) for (int i : members[g]) { pick.push_back(i); chosen.insert(i); }
        if (pick.empty()) { err = "Δεν υπάρχει κάτι να γυρίσει πίσω."; return false; }
        for (int i : pick) if (rows[i].live && !rows[i].had) { if (!drop(rows[i].table, rows[i].rid)) return false; res.removed++; }
        for (int i : pick) if (rows[i].live && rows[i].had) { if (!put(rows[i], rows[i].then, false)) return false; res.changed++; }
        for (int i : pick) if (!rows[i].live && rows[i].had) { if (!put(rows[i], rows[i].then, true)) return false; res.restored++; }
        std::set<int> fixed;
        for (int round = 0; round < 50; round++) {
            std::vector<Bad> now; for (auto& b : broken()) if (!before.count(b)) now.push_back(b);
            if (now.empty()) return true;
            bool moved = false;
            for (auto& [t, rid, parent, fk] : now) {
                std::string col; each("PRAGMA foreign_key_list(" + t + ")", [&](sqlite3_stmt* s) { if (sqlite3_column_int(s, 0) == fk) col = ColText(s, 3); });
                const long long id = one("SELECT \"" + col + "\" FROM " + t + " WHERE rowid = " + std::to_string(rid));
                auto it = at.find({ parent, id });
                if (it != at.end() && fixed.count(it->second)) { moved = true; continue; }       // already put back in this round
                const bool ours = it != at.end() && chosen.count(it->second) && !rows[it->second].had;
                // these were not in the log before v73: a contract's / package's own detail goes with it
                if (ours && (t == "contract_service_split" || t == "package_line_payout" || t == "service_partner")) { if (!drop(t, rid)) return false; moved = true; continue; }
                if (it == at.end() || kRwWhole.count(parent) || !(ours || (!rows[it->second].live && rows[it->second].had))) {
                    err = "Κάτι που δεν γυρίζει πίσω στηρίζεται σε κάτι που γυρίζει (" + t + " → " + parent + "). Διάλεξε και τα δύο."; return false; }
                const Row& r = rows[it->second]; const std::string& j = ours ? r.now : r.then;
                if (!put(r, j, true)) return false;
                if (ours) res.removed--;
                res.kept.push_back({ parent, label(FlatJson(j)) }); fixed.insert(it->second); moved = true;
            }
            if (!moved) break;
        }
        err = "Οι συνδέσεις των εγγραφών δεν κλείνουν."; return false;
    }
    // charges whose paid sum is not what their payments say + payments given out more than once (must not grow)
    long long uneven() {
        return one("SELECT COUNT(*) FROM charges c WHERE CAST(ROUND(amount_paid*100) AS INTEGER) <> (SELECT COALESCE(SUM(CAST(ROUND(a.amount*100) AS INTEGER)),0) FROM allocations a WHERE a.charge_id = c.id)") +
               one("SELECT COUNT(*) FROM payments p WHERE CAST(ROUND(amount*100) AS INTEGER) < (SELECT COALESCE(SUM(CAST(ROUND(a.amount*100) AS INTEGER)),0) FROM allocations a WHERE a.payment_id = p.id)");
    }
};
}  // namespace

std::vector<DataConn::RewindGroup> SqliteConn::rewindGroups(long long afterId) {
    Rewinder w(db);
    if (!w.read(afterId)) { lastError_ = sqlite3_errmsg(db); return {}; }
    w.split();
    std::stable_sort(w.groups.begin(), w.groups.end(), [](const RewindGroup& a, const RewindGroup& b) { const int x = Rewinder::rank(a.key), y = Rewinder::rank(b.key); return x != y ? x < y : a.last > b.last; });
    return w.groups;
}

DataConn::RewindResult SqliteConn::rewindTo(long long afterId, const std::vector<std::string>& keys, bool tryOnly, const std::string& reason) {
    RewindResult res;
    if (spDepth_ > 0 || !sqlite3_get_autocommit(db)) { res.error = lastError_ = "Υπάρχει άλλη αλλαγή σε εξέλιξη."; return res; }
    executeQuery("PRAGMA foreign_keys = OFF;");
    const std::string oldReason = auditReason_; auditReason_ = reason;
    bool ok = executeQuery("BEGIN IMMEDIATE;"); std::string why = lastError_;
    if (ok) {
        {   Rewinder w(db);
            ok = w.read(afterId);
            if (ok) {
                w.split();
                const long long uneven = w.uneven();
                // the triggers that forbid or follow changes stand aside; the log's own stay on. All inside the transaction.
                std::vector<std::pair<std::string, std::string>> trig;
                w.each("SELECT name, sql FROM sqlite_master WHERE type = 'trigger' AND name NOT GLOB 'audit_*'", [&](sqlite3_stmt* s) { trig.push_back({ ColText(s, 0), ColText(s, 1) }); });
                for (auto& [n, sql] : trig) if (ok) { ok = executeQuery("DROP TRIGGER \"" + n + "\";"); why = lastError_; }
                if (ok) { ok = w.apply(std::set<std::string>(keys.begin(), keys.end()), res); if (!ok) why = w.err; }
                for (auto& [n, sql] : trig) if (ok) { ok = executeQuery(sql + ";"); why = lastError_; }
                if (ok) renewAuditTriggers();
                if (ok && w.uneven() > uneven) { ok = false; why = "Χρεώσεις και πληρωμές δεν συμφωνούν μετά την επιστροφή."; }
            } else why = sqlite3_errmsg(db);
        }
        if (ok) { executeQuery("DELETE FROM temp.receipt_due;"); ok = refreshDueCharges(); why = lastError_; }
        if (ok && !tryOnly) { ok = executeQuery("COMMIT;"); why = lastError_; if (!ok) executeQuery("ROLLBACK;"); }
        else executeQuery("ROLLBACK;");
        executeQuery("DELETE FROM temp.receipt_due;");
    }
    auditReason_ = oldReason;
    executeQuery("PRAGMA foreign_keys = ON;");
    res.ok = ok;
    if (!ok) res.error = lastError_ = why;
    return res;
}

// --- BACKUPS ---------------------------------------------------------------------------------------------------------
DataConn::BackupInfo SqliteConn::inspectBackup(const std::string& path) {
    BackupInfo b; b.path = path; b.name = std::filesystem::u8path(path).filename().u8string();
    std::error_code ec; b.bytes = (long long)std::filesystem::file_size(std::filesystem::u8path(path), ec);
    sqlite3* s = nullptr;
    if (sqlite3_open_v2(path.c_str(), &s, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK) {
        b.version = UserVersion(s);
        auto text = [&](const char* sql) { std::string v; sqlite3_stmt* st = nullptr; if (sqlite3_prepare_v2(s, sql, -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) v = ColText(st, 0); sqlite3_finalize(st); return v; };
        b.ok = b.version >= 9 && TableExists(s, "users") && TableExists(s, "charges") && TableExists(s, "audit_log");
        if (b.ok) {
            b.clients = std::atoi(text("SELECT COUNT(*) FROM users").c_str());
            b.charges = std::atoi(text("SELECT COUNT(*) FROM charges").c_str());
            b.lastChange = text("SELECT datetime(MAX(changed_at),'localtime') FROM audit_log WHERE category = 'business'");
        }
    }
    sqlite3_close(s);
    return b;
}
std::vector<DataConn::BackupInfo> SqliteConn::listBackups() {
    namespace fs = std::filesystem; std::vector<BackupInfo> out; std::error_code ec;
    const fs::path dbp = fs::u8path(dbPath_); const std::string stem = dbp.stem().u8string();
    for (auto& e : fs::directory_iterator(dbp.parent_path() / "backups", ec)) {
        const std::string n = e.path().filename().u8string();
        if (e.path().extension() == ".db" && (n.rfind(stem + "_", 0) == 0 || n.rfind("before_" + stem + "_", 0) == 0)) out.push_back(inspectBackup(e.path().u8string()));
    }
    std::sort(out.begin(), out.end(), [](const BackupInfo& a, const BackupInfo& b) { return a.lastChange != b.lastChange ? a.lastChange > b.lastChange : a.name > b.name; });
    return out;
}
// The open database becomes this backup. First a copy of how it is now (backups/before_..., never cleaned up); the pages are
// then replaced in one transaction. The program must start again after it (an older backup is upgraded on opening).
bool SqliteConn::restoreBackup(const std::string& path, std::string& safetyCopy) {
    namespace fs = std::filesystem;
    auto fail = [&](const std::string& w) { lastError_ = w; return false; };
    std::error_code ec;
    if (fs::equivalent(fs::u8path(path), fs::u8path(dbPath_), ec)) return fail("Αυτή είναι ήδη η ανοιχτή βάση.");
    const BackupInfo info = inspectBackup(path);
    if (!info.ok) return fail("Το αρχείο δεν είναι βάση του BManager.");
    if (info.version > UserVersion(db)) return fail("Το αντίγραφο είναι από νεότερη έκδοση του προγράμματος.");
    if (spDepth_ > 0 || !sqlite3_get_autocommit(db)) return fail("Υπάρχει άλλη αλλαγή σε εξέλιξη.");
    if (sqlite3* ro = bgDb_.load()) sqlite3_interrupt(ro);
    if (bgVerify_.joinable()) bgVerify_.join();
    sqlite3* src = nullptr;
    if (sqlite3_open_v2(path.c_str(), &src, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) { sqlite3_close(src); return fail("Το αντίγραφο δεν ανοίγει."); }
    {   std::string check; sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(src, "PRAGMA quick_check(1)", -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) check = ColText(st, 0);
        sqlite3_finalize(st);
        if (check != "ok") { sqlite3_close(src); return fail("Το αντίγραφο είναι χαλασμένο."); } }
    const fs::path dir = fs::u8path(dbPath_).parent_path() / "backups"; const std::string stem = fs::u8path(dbPath_).stem().u8string();
    fs::create_directories(dir, ec);
    char stamp[32]; { auto t = std::time(nullptr); std::tm tm{}; localtime_s(&tm, &t); std::strftime(stamp, sizeof stamp, "%Y%m%d_%H%M%S", &tm); }
    fs::path copy = dir / fs::u8path("before_" + stem + "_" + stamp + ".db");
    for (int i = 2; fs::exists(copy); i++) copy = dir / fs::u8path("before_" + stem + "_" + stamp + "_" + std::to_string(i) + ".db");
    safetyCopy = copy.u8string();
    {   std::string p = copy.generic_u8string(); for (size_t i = 0; (i = p.find('\'', i)) != std::string::npos; i += 2) p.insert(i, "'");
        if (!executeQuery("VACUUM INTO '" + p + "';")) { sqlite3_close(src); return false; } }
    int rc = SQLITE_ERROR;
    if (sqlite3_backup* b = sqlite3_backup_init(db, "main", src, "main")) {
        for (int i = 0; i < 100; i++) { rc = sqlite3_backup_step(b, -1); if (rc != SQLITE_BUSY && rc != SQLITE_LOCKED) break; sqlite3_sleep(50); }
        sqlite3_backup_finish(b); }
    sqlite3_close(src);
    if (rc != SQLITE_DONE) return fail(std::string("Η βάση δεν άλλαξε: ") + sqlite3_errmsg(db));
    // the daily checkpoints of the days that are no longer there: the whole file is kept aside, only those that match stay
    const fs::path anchor = dir / fs::u8path(stem + "_audit_anchor.txt");
    if (fs::exists(anchor, ec)) {
        fs::copy_file(anchor, dir / fs::u8path("before_" + stem + "_" + stamp + "_audit_anchor.txt"), fs::copy_options::overwrite_existing, ec);
        const std::string gen = AuditGenesis(db); std::vector<std::string> keep;
        { std::ifstream in(anchor); std::string line;
          while (std::getline(in, line)) {
              std::istringstream ls(line); std::string date, hash, g; long long id = 0; if (!(ls >> date >> id >> hash)) continue;
              if ((ls >> g) && g != gen) { keep.push_back(line); continue; }
              std::string have; sqlite3_stmt* st = nullptr; sqlite3_prepare_v2(db, "SELECT hash FROM audit_log WHERE id = ?", -1, &st, nullptr); sqlite3_bind_int64(st, 1, id);
              if (sqlite3_step(st) == SQLITE_ROW) have = ColText(st, 0); sqlite3_finalize(st);
              if (have == hash) keep.push_back(line); } }
        std::ofstream out(anchor, std::ios::trunc); for (auto& l : keep) out << l << "\n";
    }
    logAction("database", 0, "RESTORED", "", "{\"from\": \"" + info.name + "\", \"before\": \"" + copy.filename().u8string() + "\"}", "db");
    return true;
}
