// The whole database as an Excel workbook people can read: a sheet per table, names in place of numbers, real dates and money,
// Greek headers, and the history of changes. Reads only.
#pragma once
#include "DataConn.h"
#include "DbWords.h"
#include "FlatJson.h"
#include "XlsxWriter.h"
#include <set>

inline std::vector<xlsx::Sheet> ExportAllSheets(DataConn& c, std::string& err) {
    using Rows = std::vector<std::vector<std::string>>;
    auto sql = [&](const std::string& q, std::vector<std::string>* cols = nullptr) { std::vector<std::string> h; Rows r; std::string e; if (!c.executeRawQuery(q, h, r, e)) err = e; if (cols) *cols = h; return r; };
    // the tables, the ones people look for first
    static const std::vector<std::pair<const char*, const char*>> kTables = {
        {"users", "Πελάτες"}, {"buildings", "Πολυκατοικίες"}, {"apartments", "Διαμερίσματα"}, {"residents", "Ένοικοι"}, {"charges", "Χρεώσεις"}, {"payments", "Πληρωμές"}, {"allocations", "Πληρωμή ανά χρέωση"},
        {"contracts", "Συμβάσεις"}, {"contract_items", "Υπηρεσίες συμβάσεων"}, {"contract_lines", "Συνεργάτες συμβάσεων"}, {"contract_service_split", "Μοίρασμα συμβάσεων"}, {"contract_cancels", "Ακυρώσεις συμβάσεων"},
        {"managed_buildings", "Σε διαχείριση"}, {"monthly_bills", "Μηνιαία έξοδα"}, {"monthly_bill_reasons", "Αιτίες εξόδων"}, {"bill_line_pays", "Πληρωμές εξόδων"}, {"joint_ops", "Κοινόχρηστα"}, {"joint_shares", "Μερίδια ενοίκων"}, {"bill_whole_paid", "Πληρωμένα μερίδια μήνα"},
        {"fund_moves", "Αποθεματικό"}, {"expense_shares", "Μερίδια αποθεματικού"}, {"deposit_limits", "Όρια αποθεματικού"}, {"building_partners", "Συνεργάτες πολυκατοικιών"}, {"building_expense_shortcuts", "Συντομεύσεις εξόδων"}, {"common_cost_shortcuts", "Κοινές συντομεύσεις"},
        {"services", "Υπηρεσίες"}, {"service_costs", "Κόστος υπηρεσιών"}, {"service_split", "Μοίρασμα υπηρεσιών"}, {"service_partner", "Συνεργάτης υπηρεσίας"}, {"service_users", "Υπηρεσίες πελατών"}, {"service_items", "Προϊόντα υπηρεσιών"},
        {"master_services", "Πακέτα"}, {"master_service_components", "Υπηρεσίες πακέτων"}, {"package_line_partners", "Συνεργάτες πακέτων"}, {"package_line_payout", "Κόστος πακέτων"}, {"package_items", "Προϊόντα πακέτων"},
        {"partners", "Συνεργάτες"}, {"partner_costs", "Χρεώσεις συνεργατών"}, {"partner_docs", "Παραστατικά συνεργατών"}, {"settlements", "Εκκαθαρίσεις"}, {"settlement_lines", "Γραμμές εκκαθαρίσεων"}, {"settle_terms", "Όροι εκκαθάρισης"}, {"settle_costs", "Έξοδα εκκαθάρισης"},
        {"store_items", "Αποθήκη"}, {"store_moves", "Κινήσεις αποθήκης"}, {"store_item_partners", "Προμηθευτές προϊόντων"}, {"offers", "Προσφορές"}, {"offer_uses", "Χρήσεις προσφορών"}, {"notes", "Σημειώσεις"},
        {"receipts", "Αποδείξεις"}, {"receipt_lines", "Γραμμές αποδείξεων"}, {"payment_batches", "Ομάδες χρεώσεων"}, {"payment_plans", "Δόσεις"}, {"joint_services", "Κοινόχρηστες υπηρεσίες"}, {"residencies", "Κατοικίες"}, {"attachments", "Συνημμένα"},
        {"user_deletions", "Διαγραμμένοι πελάτες"}, {"record_deletions", "Αρχείο διαγραφών"}, {"cleared_service_costs", "Παλιά κόστη υπηρεσιών"}, {"cleared_cost_lines", "Παλιές γραμμές κόστους"} };
    // a number's name; the number too when two have the same name
    std::map<std::string, std::map<std::string, std::string>> names;
    auto learn = [&](const char* t, const char* q) {
        auto& m = names[t]; std::map<std::string, int> seen; const auto rows = sql(q);
        for (auto& r : rows) seen[r[1]]++; for (auto& r : rows) m[r[0]] = seen[r[1]] > 1 || r[1].empty() ? r[1] + " (" + r[0] + ")" : r[1]; };
    learn("users", "SELECT id, full_name FROM users"); learn("services", "SELECT id, label FROM services"); learn("partners", "SELECT id, name FROM partners"); learn("buildings", "SELECT id, address FROM buildings");
    learn("apartments", "SELECT a.id, COALESCE(b.address,'') || ' · ' || a.label FROM apartments a LEFT JOIN buildings b ON b.id = a.building_id"); learn("master_services", "SELECT id, label FROM master_services");
    learn("store_items", "SELECT id, name FROM store_items"); learn("building_partners", "SELECT id, name FROM building_partners");
    static const std::map<std::string, const char*> link = { {"user_id", "users"}, {"legacy_user_id", "users"}, {"service_id", "services"}, {"partner_id", "partners"}, {"source_partner_id", "partners"}, {"cost_partner_id", "partners"},
        {"building_id", "buildings"}, {"client_building_id", "buildings"}, {"apartment_id", "apartments"}, {"master_service_id", "master_services"}, {"item_id", "store_items"} };
    static const std::set<std::string> money = { "amount", "amount_due", "amount_paid", "balance", "total", "cost", "suggested_price", "suggested_cost", "fixed_price", "unit_price", "line_price", "list_price", "discount", "unit_cost", "covered", "from_fund", "share", "paid",
        "min_amount", "exit_owed", "gross", "net", "vat", "ded_before_split", "ded_after_split", "ded_before_vat", "costs_partner", "partner_share", "partner_vat", "payable", "our_profit" };
    static const std::set<std::string> yesNo = { "active", "settled", "resident", "included", "whole", "is_fee", "pay_now", "items_set", "to_be_distributed", "hidden", "legacy_line" };
    static const std::set<std::string> number = { "qty", "final_qty", "min_stock", "installments", "copy_no", "uses", "size_bytes", "partner_pct", "pct", "vat_rate", "number" };
    static const std::set<std::string> json = { "extra_json", "params_json" };
    auto flat = [](const std::string& j) { std::string s; for (auto& [k, v] : FlatJson(j)) if (!v.empty()) s += (s.empty() ? "" : " · ") + k + ": " + v; return s.empty() && j != "{}" ? j : s; };
    auto cut = [](std::string s) { if (s.size() > 32000) { size_t n = 32000; while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--; s = s.substr(0, n) + "…"; } return s; };
    auto stamp = [](const std::string& s) { return s.size() >= 16 && s[4] == '-' ? s.substr(8, 2) + "." + s.substr(5, 2) + "." + s.substr(0, 4) + " " + s.substr(11, 5) : s; };
    auto shown = [&](const std::string& t, const std::string& col, const std::string& v) -> std::string {
        if (v.empty()) return v;
        std::string to; if (auto l = link.find(col); l != link.end()) to = l->second;
        if (to == "partners" && col == "partner_id" && (t == "monthly_bill_reasons" || t == "building_expense_shortcuts")) to = "building_partners";
        if (!to.empty()) { auto& m = names[to]; auto n = m.find(v); return n != m.end() ? n->second : v == "-1" || v == "0" ? "" : v; }
        if (yesNo.count(col)) return v == "1" ? "ναι" : v == "0" ? "όχι" : v;
        if (json.count(col)) return flat(v);
        const std::string w = DbValueWord(t, col, v); return w.empty() ? v : w; };
    auto cell = [&](const std::string& t, const std::string& col, const std::string& v) {
        if (v.empty()) return xlsx::T("");
        if (money.count(col)) return xlsx::N(std::atof(v.c_str()), xlsx::Money);
        if (number.count(col) || col == "id" || (col.size() > 3 && col.compare(col.size() - 3, 3, "_id") == 0 && !link.count(col) && col != "source_id")) return xlsx::N(std::atof(v.c_str()), v.find('.') == std::string::npos ? xlsx::Int : xlsx::Number);
        xlsx::Cell d; if (v.size() == 10 && v[4] == '-' && v[7] == '-' && xlsx::ParseShown(v, d)) return d;
        if (v.size() == 7 && col == "ym") return xlsx::T(v.substr(5) + "." + v.substr(0, 4));
        if (v.size() >= 19 && v[4] == '-' && v[13] == ':') return xlsx::T(stamp(v));
        return xlsx::T(cut(shown(t, col, v))); };

    std::set<std::string> have; for (auto& r : sql("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%'")) have.insert(r[0]);
    std::vector<std::pair<std::string, std::string>> tables; std::set<std::string> listed = { "audit_log" };
    for (auto& [t, n] : kTables) { listed.insert(t); if (have.count(t)) tables.push_back({ t, n }); }
    for (auto& t : have) if (!listed.count(t)) tables.push_back({ t, t });             // a table made later: never left out

    std::vector<xlsx::Sheet> out(1); out[0].name = "Περιεχόμενα"; out[0].filterRow = 0; out[0].rows.push_back({ xlsx::T("Φύλλο", xlsx::Header), xlsx::T("Εγγραφές", xlsx::Header) });
    const size_t kMax = 1000000;                                                       // an Excel sheet holds 1.048.576 rows
    auto finish = [&](xlsx::Sheet&& head, std::vector<std::vector<xlsx::Cell>>&& body) {
        const std::string name = head.name; const size_t n = body.size();
        for (size_t from = 0; from == 0 || from < n; from += kMax) {
            xlsx::Sheet s = head; s.filterRow = 1; if (from) s.name = name + " " + std::to_string(from / kMax + 1);
            for (size_t i = from; i < std::min(n, from + kMax); i++) s.rows.push_back(std::move(body[i])); out.push_back(std::move(s)); }
        out[0].rows.push_back({ xlsx::T(name), xlsx::N((double)n, xlsx::Int) }); };
    std::vector<std::string> empty;
    for (auto& [t, n] : tables) {
        std::vector<std::string> cols, info; std::string q;
        for (auto& r : sql("PRAGMA table_info(" + t + ")")) { const std::string& k = r[1]; cols.push_back(k);       // the moments are kept in UTC
            q += (q.empty() ? "" : ", ") + (k.size() > 3 && k.compare(k.size() - 3, 3, "_at") == 0 ? "COALESCE(datetime(\"" + k + "\",'localtime'), \"" + k + "\")" : "\"" + k + "\""); }
        const Rows rows = sql("SELECT " + q + " FROM " + t + " ORDER BY rowid");
        if (rows.empty()) { empty.push_back(n); continue; }
        std::vector<size_t> use; for (size_t i = 0; i < cols.size(); i++) for (auto& r : rows) if (!r[i].empty()) { use.push_back(i); break; }      // a column nobody filled in is left out
        const size_t typeAt = std::find(cols.begin(), cols.end(), "source_type") - cols.begin();
        xlsx::Sheet s; s.name = n; s.rows.emplace_back();
        for (size_t i : use) s.rows[0].push_back(xlsx::T(cols[i] == "direction" ? "Είδος κίνησης" : DbFieldWord(cols[i]), xlsx::Header));
        std::vector<std::vector<xlsx::Cell>> body; body.reserve(rows.size());
        for (auto& r : rows) { body.emplace_back(); for (size_t i : use)
            body.back().push_back(cols[i] == "source_id" && typeAt < cols.size() ? xlsx::T(shown(t, r[typeAt] == "package" ? "master_service_id" : "service_id", r[i])) : cell(t, cols[i], r[i])); }
        finish(std::move(s), std::move(body));
    }
    // the history: what each change changed
    if (have.count("audit_log")) {
        xlsx::Sheet s; s.name = "Ιστορικό αλλαγών"; s.rows.emplace_back(); for (const char* h : { "Πότε", "Ποιος", "Ενέργεια", "Τι", "Κωδ.", "Αλλαγές", "Αιτία" }) s.rows[0].push_back(xlsx::T(h, xlsx::Header));
        std::vector<std::vector<xlsx::Cell>> body; long long last = 0;
        for (;;) {                                                                     // in parts, a long history does not fill the memory twice
            const Rows rows = sql("SELECT id, datetime(changed_at,'localtime'), actor, action_type, table_name, record_id, COALESCE(old_data,''), COALESCE(new_data,''), COALESCE(reason,'') FROM audit_log WHERE category = 'business' AND id > " + std::to_string(last) + " ORDER BY id LIMIT 20000");
            if (rows.empty()) break; last = std::atoll(rows.back()[0].c_str());
            for (auto& r : rows) {
                const auto a = FlatJson(r[6]), b = FlatJson(r[7]); std::string what;
                auto word = [&](const std::string& k, const std::string& v) { const std::string x = shown(r[4], k, v); return x.empty() ? std::string("—") : x.size() == 10 && x[4] == '-' && x[7] == '-' ? x.substr(8) + "." + x.substr(5, 2) + "." + x.substr(0, 4) : x; };
                for (auto& [k, v] : b.empty() ? a : b) { if (k == "id" || k == "created_at") continue; const std::string old = JsonField(a, k.c_str());
                    if (r[3] == "UPDATE") { if (old == v) continue; what += (what.empty() ? "" : " · ") + (k == "direction" ? "Είδος κίνησης" : DbFieldWord(k)) + ": " + word(k, old) + " → " + word(k, v); }
                    else if (!v.empty()) what += (what.empty() ? "" : " · ") + (k == "direction" ? "Είδος κίνησης" : DbFieldWord(k)) + ": " + word(k, v); }
                const std::string tw = DbTableWord(r[4]);
                body.push_back({ xlsx::T(stamp(r[1])), xlsx::T(r[2]), xlsx::T(r[3] == "INSERT" ? "νέα" : r[3] == "UPDATE" ? "αλλαγή" : r[3] == "DELETE" ? "διαγραφή" : r[3]), xlsx::T(tw == "Εγγραφή" ? r[4] : tw), xlsx::N(std::atof(r[5].c_str()), xlsx::Int), xlsx::T(cut(what)), xlsx::T(r[8]) });
            }
        }
        if (!body.empty()) finish(std::move(s), std::move(body));
    }
    for (auto& n : empty) out[0].rows.push_back({ xlsx::T(n + " (άδειο, χωρίς φύλλο)"), xlsx::N(0, xlsx::Int) });
    if (!err.empty()) out.clear();
    return out;
}
