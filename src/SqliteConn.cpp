#include <tuple>
#include <cctype>
#include "FlatJson.h"
#include "SqliteConn.h"
#include "ErrorLog.h"
#include "Platform.h"
#include "Money.h"
#include "Score.h"
#include "Rf.h"
#include "Sha256.h"
#include "TextFold.h"
#include <map>
#include <set>
#include <cstdlib>
#ifndef _WIN32
#include <unistd.h>
#endif
#include <iostream>
#include <filesystem>
#include <algorithm>
#include <sstream>
#include <tuple>
#include <fstream>
#include <chrono>
#include <iomanip>
#include <unordered_map>

// Helper to convert struct to JSON string manually for audit
static std::string userToJson(const User& u) {
    return "{ \"id\": " + std::to_string(u.id) + ", \"full_name\": \"" + u.full_name + "\", \"phone\": \"" + u.phone +
           "\", \"special_code\": \"" + u.special_code + "\", \"apartment_id\": " + std::to_string(u.apartment_id) + " }";
}

static std::string ColText(sqlite3_stmt* s, int i) {
    const unsigned char* t = sqlite3_column_text(s, i);
    return t ? (const char*)t : "";
}

static bool ColumnExists(sqlite3* db, const std::string& table, const std::string& col) {
    bool found = false;
    sqlite3_stmt* stmt = nullptr;
    std::string sql = "PRAGMA table_info(" + table + ")";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            if (ColText(stmt, 1) == col) { found = true; break; }
        }
    }
    sqlite3_finalize(stmt);
    return found;
}

// ONE select + ONE row-mapper for every query that returns Users. The users table
// no longer stores address/area/ΤΚ/apartment -- they are derived here from
// users -> apartments -> buildings, so "where does this client live" is always
// read through the same join and can't drift between code paths (the old
// per-query positional column mapping is exactly what made earlier schema
// additions so error-prone). Append a WHERE/ORDER clause to use it.
static std::string TableRowsJson(sqlite3* db, const std::string& table, const std::string& where);
static void ArchiveDeletion(sqlite3* db, const std::string& entity, int recordId, const std::string& label, bool hidden, const std::string& snapshot);
static std::string NotHiddenSql(const char* entity, const std::string& idExpr);

// A building client has no apartment: "where" is its own building (cb).
// where a client is (as shown and searched): his own address, else his apartment's building; a building: its own building's
#define USER_ADDR_SQL "(CASE WHEN u.kind = 'building' THEN COALESCE(cb.address, '') ELSE COALESCE(NULLIF(u.own_address,''), b.address, '') END)"
#define USER_AREA_SQL "(CASE WHEN u.kind = 'building' THEN COALESCE(cb.area, '') ELSE COALESCE(NULLIF(u.own_area,''), b.area, '') END)"
#define USER_TK_SQL "(CASE WHEN u.kind = 'building' THEN COALESCE(cb.postal_code, '') ELSE COALESCE(NULLIF(u.own_postal_code,''), b.postal_code, '') END)"
static const char* kUserSelect =
    "SELECT u.id, u.full_name, u.phone, u.special_code, COALESCE(datetime(u.created_at,'localtime'),''), u.apartment_id, "
    "       a.label, COALESCE(b.id, cb.id), CASE WHEN u.kind = 'building' THEN COALESCE(cb.address, '') ELSE COALESCE(NULLIF(u.own_address,''), b.address, '') END, CASE WHEN u.kind = 'building' THEN COALESCE(cb.area, '') ELSE COALESCE(NULLIF(u.own_area,''), b.area, '') END, CASE WHEN u.kind = 'building' THEN COALESCE(cb.postal_code, '') ELSE COALESCE(NULLIF(u.own_postal_code,''), b.postal_code, '') END, "
    "       COALESCE(u.kind, 'person'), COALESCE(u.email, ''), COALESCE(u.afm, ''), COALESCE(u.client_building_id, -1), COALESCE(u.resident, 0), "
    "       COALESCE(u.code, ''), COALESCE(u.extra_json, ''), COALESCE(u.manager_name, '') "
    "FROM users u "
    "LEFT JOIN apartments a ON a.id = u.apartment_id "
    "LEFT JOIN buildings  b ON b.id = a.building_id "
    "LEFT JOIN buildings  cb ON cb.id = u.client_building_id ";

static User MapUserRow(sqlite3_stmt* s) {
    User u;
    u.id           = sqlite3_column_int(s, 0);
    u.full_name    = ColText(s, 1);
    u.phone        = ColText(s, 2);
    u.special_code = ColText(s, 3);
    u.created_at   = ColText(s, 4);
    u.apartment_id = sqlite3_column_type(s, 5) == SQLITE_NULL ? -1 : sqlite3_column_int(s, 5);
    u.apartment    = ColText(s, 6);
    u.building_id  = sqlite3_column_type(s, 7) == SQLITE_NULL ? -1 : sqlite3_column_int(s, 7);
    u.address      = ColText(s, 8);
    u.area         = ColText(s, 9);
    u.postal_code  = ColText(s, 10);
    u.kind         = ColText(s, 11);
    u.email        = ColText(s, 12);
    u.afm          = ColText(s, 13);
    u.client_building_id = sqlite3_column_int(s, 14);
    u.resident     = sqlite3_column_int(s, 15) != 0;
    u.code         = ColText(s, 16);
    u.extra_json   = ColText(s, 17);
    u.manager_name = ColText(s, 18);
    return u;
}

static std::string serviceToJson(const Service& s) {
    return "{ \"id\": " + std::to_string(s.id) + ", \"label\": \"" + s.label + "\", \"suggested_price\": " + FormatMoney(s.suggested_price) + " }";
}

// Direction is a 2-value attribute (in/out) after the client's revert away from
// "comment" as a pseudo-direction (comment/notes is now just the always-visible
// `notes` text field, not a payment type). Any stray 'comment' row left over from
// before that revert (local seed/test data, not production) is read defensively
// as 'in' rather than migrated in the DB, so it doesn't silently vanish from sums.
static std::string NormalizeDirection(const char* raw) {
    std::string d = raw ? raw : "in";
    if (d == "comment") return "in";
    return d;
}

// One column list + one reader for every payment query, so no function depends on the table's physical
// column order (they used SELECT * with hard-coded positions). Timestamps are stored UTC and returned in
// local time; the date is one ISO column split back into the parts the UI uses.
static const char* kPaymentCols =
    "p.id, p.service_id, p.user_id, p.apartment_id, p.charge_date, p.amount_due, p.amount_paid, p.balance, "
    "p.status, p.direction, p.notes, COALESCE(p.resolution_date,''), "
    "COALESCE(datetime(p.resolved_at,'localtime'),''), COALESCE(datetime(p.created_at,'localtime'),''), "
    // the receipt covering the money paid on this charge (an issued one first), -1 = none
    "COALESCE((SELECT rl.receipt_id FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id "
    "          WHERE rl.charge_id = p.id ORDER BY (r.status = 'issued') DESC, rl.receipt_id DESC LIMIT 1), -1), "
    "COALESCE(p.batch_id,-1), "
    // the joint charge (κοινόχρηστο) this line is a share of, -1 = none (joint_ops.batch_id is unique)
    "COALESCE((SELECT o.id FROM joint_ops o WHERE o.batch_id = p.batch_id), -1), "
    // the offer used for this charge (offer_uses, one row per charge): "id|name|list price|discount" in ONE lookup
    "COALESCE((SELECT u.offer_id || char(31) || o.name || char(31) || u.list_price || char(31) || u.discount "
    "          FROM offer_uses u JOIN offers o ON o.id = u.offer_id WHERE u.charge_id = p.id LIMIT 1), ''), "
    "COALESCE(p.contract_id, -1)";

static Payment ReadPayment(sqlite3_stmt* st) {
    auto txt = [&](int c) { const unsigned char* t = sqlite3_column_text(st, c); return std::string(t ? (const char*)t : ""); };
    auto optInt = [&](int c) { return sqlite3_column_type(st, c) == SQLITE_NULL ? -1 : sqlite3_column_int(st, c); };
    Payment p;
    p.id = sqlite3_column_int(st, 0);
    p.service_id = sqlite3_column_int(st, 1);
    p.user_id = optInt(2);
    p.apartment_id = optInt(3);
    std::sscanf(txt(4).c_str(), "%d-%d-%d", &p.year, &p.month, &p.day);
    p.amount_due = sqlite3_column_double(st, 5);
    p.amount_paid = sqlite3_column_double(st, 6);
    p.balance = sqlite3_column_double(st, 7);
    p.status = txt(8);
    p.direction = NormalizeDirection(sqlite3_column_type(st, 9) == SQLITE_NULL ? "in" : txt(9).c_str());
    p.notes = txt(10);
    p.resolution_date = txt(11);
    p.resolved_at = txt(12);
    p.created_at = txt(13);
    p.receipt_id = sqlite3_column_int(st, 14);
    p.batch_id = sqlite3_column_int(st, 15);
    p.joint_op_id = sqlite3_column_int(st, 16);
    {
        std::string u = txt(17);                         // "id\x1fname\x1flist price\x1fdiscount" or ""
        std::vector<std::string> f; size_t b = 0;
        for (size_t k; (k = u.find('\x1f', b)) != std::string::npos; b = k + 1) f.push_back(u.substr(b, k - b));
        if (!u.empty()) f.push_back(u.substr(b));
        p.contract_id = sqlite3_column_int(st, 18);
        if (f.size() == 4) { p.used_offer_id = std::atoi(f[0].c_str()); p.used_offer_name = f[1]; p.used_list_price = std::atof(f[2].c_str()); p.used_discount = std::atof(f[3].c_str()); }
    }
    return p;
}

static std::string PayDate(const Payment& p) {
    char d[16]; std::snprintf(d, sizeof(d), "%04d-%02d-%02d", p.year, p.month, p.day);
    return d;
}

// Runs a payment query (sql must select kPaymentCols FROM payments p ...) with int binds.
static std::vector<Payment> QueryPayments(sqlite3* db, const std::string& sql, std::initializer_list<int> binds = {}) {
    std::vector<Payment> out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { std::cerr << "SQL: " << sqlite3_errmsg(db) << "\n"; return out; }
    int i = 1;
    for (int b : binds) sqlite3_bind_int(st, i++, b);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadPayment(st));
    sqlite3_finalize(st);
    return out;
}

static std::string paymentToJson(const Payment& p) {
    return "{ \"id\": " + std::to_string(p.id) + ", \"service_id\": " + std::to_string(p.service_id) + ", \"user_id\": " + std::to_string(p.user_id) + ", \"year\": " + std::to_string(p.year) + ", \"month\": " + std::to_string(p.month) + ", \"amount_due\": " + FormatMoney(p.amount_due) + ", \"amount_paid\": " + FormatMoney(p.amount_paid) + ", \"status\": \"" + p.status + "\", \"direction\": \"" + p.direction + "\", \"resolution_date\": \"" + p.resolution_date + "\", \"resolved_at\": \"" + p.resolved_at + "\" }";
}

static std::string AuditCanonical(const std::string& prev, const std::string& id, const std::string& at,
                                  const std::string& actor, const std::string& table, const std::string& recordId,
                                  const std::string& action, const std::string& oldData, const std::string& newData,
                                  const std::string& reason, const std::string& category);
static std::string JsonRowExpr(sqlite3* db, const std::string& table, const std::string& prefix);
static const char* kAuditedTables[] = {
    "buildings", "apartments", "users", "residencies", "services", "service_users", "master_services",
    "master_service_components", "payment_batches", "charges", "payments", "allocations", "receipts", "notes",
    "attachments", "joint_services", "joint_ops", "joint_shares", "payment_plans", "offers", "offer_uses",
    "service_costs", "partners", "partner_costs", "user_deletions", "record_deletions", "managed_buildings", "fund_moves", "residents", "expense_shares", "contracts", "contract_items", "receipt_lines", "partner_docs", "monthly_bills", "monthly_bill_reasons", "bill_line_pays", "deposit_limits", "contract_cancels",
    "building_partners", "building_expense_shortcuts",
    "store_items", "store_item_partners", "store_moves", "service_items", "package_items",
    "service_split", "contract_lines", "bill_whole_paid", "settle_terms", "settle_costs", "settlements", "settlement_lines", "package_line_partners", "common_cost_shortcuts",
    "contract_service_split", "service_partner", "package_line_payout",
};

static bool TableExists(sqlite3* db, const std::string& t) {
    sqlite3_stmt* st = nullptr; bool yes = false;
    sqlite3_prepare_v2(db, "SELECT 1 FROM sqlite_master WHERE type='table' AND name=?", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, t.c_str(), -1, SQLITE_TRANSIENT);
    yes = sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    return yes;
}

static DataConn::AuditCheck VerifyAudit(sqlite3* db, const std::string& dbPath);
static std::string QuickAuditCheck(sqlite3* db, const std::string& dbPath);

static int UserVersion(sqlite3* db) {
    int v = 0; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return v;
}

SqliteConn::SqliteConn(const std::string& dbPath) {
    dbPath_ = dbPath;
    errlog::SetFolder(std::filesystem::u8path(dbPath).parent_path().u8string());
    int rc = sqlite3_open(dbPath.c_str(), &db);
    if (rc) {
        std::cerr << "Can't open database: " << sqlite3_errmsg(db) << std::endl;
        return;
    }
    registerSqlFunctions();   // audit_hash / app_actor / app_reason / fold -- the triggers and searches need them
    // WAL: a reader (the background integrity check) never blocks the app's writes, and a crash mid-write
    // can't corrupt the file. busy_timeout: wait briefly instead of failing if the file is momentarily locked.
    executeQuery("PRAGMA journal_mode=WAL;");
    sqlite3_busy_timeout(db, 5000);
    const int versionAtOpen = UserVersion(db);

    // Create tables if not exist
    std::string schema = R"(
        CREATE TABLE IF NOT EXISTS buildings (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            address TEXT NOT NULL,
            area TEXT,
            postal_code TEXT,
            afm TEXT,
            created_at TEXT DEFAULT (datetime('now'))
        );
        CREATE TABLE IF NOT EXISTS apartments (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            building_id INTEGER NOT NULL,
            label TEXT NOT NULL,
            FOREIGN KEY (building_id) REFERENCES buildings(id) ON DELETE CASCADE
        );
        -- Column order is deliberate: id, full_name, phone, created_at, special_code,
        -- apartment_id is exactly what a LEGACY users table ends up as after the
        -- restructure migration below drops its old columns, so fresh and migrated
        -- databases are identical (raw view / CSV headers match by position).
        CREATE TABLE IF NOT EXISTS users (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            full_name TEXT NOT NULL,
            phone TEXT,
            created_at TEXT DEFAULT (datetime('now')),
            special_code TEXT,
            apartment_id INTEGER REFERENCES apartments(id) ON DELETE SET NULL
        );
        CREATE TABLE IF NOT EXISTS services (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            label TEXT NOT NULL,
            extra_notes TEXT,
            created_at TEXT DEFAULT (datetime('now')),
            suggested_price REAL DEFAULT 0
        );
        CREATE TABLE IF NOT EXISTS service_users (
            service_id INTEGER NOT NULL,
            user_id INTEGER NOT NULL,
            PRIMARY KEY (service_id, user_id),
            FOREIGN KEY (service_id) REFERENCES services(id) ON DELETE CASCADE,
            FOREIGN KEY (user_id) REFERENCES users(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS master_services (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            label TEXT NOT NULL,
            created_at TEXT DEFAULT (datetime('now'))
        );
        CREATE TABLE IF NOT EXISTS master_service_components (
            master_service_id INTEGER NOT NULL,
            service_id INTEGER NOT NULL,
            PRIMARY KEY (master_service_id, service_id),
            FOREIGN KEY (master_service_id) REFERENCES master_services(id) ON DELETE CASCADE,
            FOREIGN KEY (service_id) REFERENCES services(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS payments (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            service_id INTEGER NOT NULL,
            year INTEGER NOT NULL,
            month INTEGER NOT NULL,
            day INTEGER DEFAULT 1,
            amount_due REAL DEFAULT 0,
            amount_paid REAL DEFAULT 0,
            balance REAL DEFAULT 0,
            status TEXT DEFAULT 'pending',
            notes TEXT,
            user_id INTEGER,
            direction TEXT DEFAULT 'in',
            FOREIGN KEY (service_id) REFERENCES services(id) ON DELETE CASCADE,
            FOREIGN KEY (user_id) REFERENCES users(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS notes (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            title TEXT,
            content TEXT,
            created_at TEXT DEFAULT (datetime('now'))
        );
        CREATE TABLE IF NOT EXISTS audit_log (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            table_name TEXT,
            record_id INTEGER,
            action_type TEXT,
            old_data TEXT,
            new_data TEXT,
            changed_at TEXT DEFAULT (datetime('now'))
        );
        CREATE INDEX IF NOT EXISTS idx_users_name ON users(full_name);
        CREATE INDEX IF NOT EXISTS idx_payments_service ON payments(service_id);
        CREATE INDEX IF NOT EXISTS idx_payments_date ON payments(year, month, day);
        CREATE INDEX IF NOT EXISTS idx_service_users_user ON service_users(user_id);
        CREATE INDEX IF NOT EXISTS idx_payments_user ON payments(user_id);
    )";
    // The original schema and the ad-hoc migrations below date from before v7. A database at v7+ has been through
    // them; running them again would misfire since v9, where `payments` means money (they'd add line columns to it).
    if (UserVersion(db) < 7) {
    executeQuery(schema);

    if (!ColumnExists(db, "services", "suggested_price"))
        executeQuery("ALTER TABLE services ADD COLUMN suggested_price REAL DEFAULT 0;");

    // --- Migration for DBs created before service_users / payments.user_id existed ---
    // (services used to carry a single "user_id" FK; payments had no user_id at all)
    {
        bool servicesHasUserId = false;
        sqlite3_stmt* stmt;
        sqlite3_prepare_v2(db, "PRAGMA table_info(services)", -1, &stmt, nullptr);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string colName = (const char*)sqlite3_column_text(stmt, 1);
            if (colName == "user_id") { servicesHasUserId = true; break; }
        }
        sqlite3_finalize(stmt);
        if (servicesHasUserId) {
            executeQuery("INSERT OR IGNORE INTO service_users (service_id, user_id) "
                         "SELECT id, user_id FROM services WHERE user_id IS NOT NULL;");
            executeQuery("ALTER TABLE services DROP COLUMN user_id;");
        }
    }
    {
        bool paymentsHasUserId = false;
        sqlite3_stmt* stmt;
        sqlite3_prepare_v2(db, "PRAGMA table_info(payments)", -1, &stmt, nullptr);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string colName = (const char*)sqlite3_column_text(stmt, 1);
            if (colName == "user_id") { paymentsHasUserId = true; break; }
        }
        sqlite3_finalize(stmt);
        if (!paymentsHasUserId) {
            executeQuery("ALTER TABLE payments ADD COLUMN user_id INTEGER REFERENCES users(id);");
            // Best-effort backfill: assign each payment to its service's (then-single) owner.
            executeQuery("UPDATE payments SET user_id = "
                         "(SELECT su.user_id FROM service_users su WHERE su.service_id = payments.service_id LIMIT 1) "
                         "WHERE user_id IS NULL;");
        }
    }

    // --- Migration: payments.direction (in = collect from client, out = manager
    // paid on client's behalf) added after initial ship ---
    {
        bool paymentsHasDirection = false;
        sqlite3_stmt* stmt;
        sqlite3_prepare_v2(db, "PRAGMA table_info(payments)", -1, &stmt, nullptr);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string colName = (const char*)sqlite3_column_text(stmt, 1);
            if (colName == "direction") { paymentsHasDirection = true; break; }
        }
        sqlite3_finalize(stmt);
        if (!paymentsHasDirection) {
            executeQuery("ALTER TABLE payments ADD COLUMN direction TEXT DEFAULT 'in';");
        }
    }

    // --- Migration: payments.resolution_date / resolved_at (future-payment
    // resolution) added after initial ship ---
    {
        bool hasResolutionDate = false, hasResolvedAt = false;
        sqlite3_stmt* stmt;
        sqlite3_prepare_v2(db, "PRAGMA table_info(payments)", -1, &stmt, nullptr);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string colName = (const char*)sqlite3_column_text(stmt, 1);
            if (colName == "resolution_date") hasResolutionDate = true;
            if (colName == "resolved_at") hasResolvedAt = true;
        }
        sqlite3_finalize(stmt);
        if (!hasResolutionDate) {
            executeQuery("ALTER TABLE payments ADD COLUMN resolution_date TEXT;");
        }
        if (!hasResolvedAt) {
            executeQuery("ALTER TABLE payments ADD COLUMN resolved_at TEXT;");
        }
    }

    // --- Migration: drop payments.repeat_days (confirmed dead code, never read
    // anywhere) and payments.is_future (superseded by status='future' -- the
    // simplified status model already treats "future" as the single source of
    // truth; is_future was a second, redundant flag that had to be kept in sync
    // by hand on every write path). Same PRAGMA table_info(...) + DROP COLUMN
    // pattern as the services.user_id migration above -- the vendored SQLite
    // supports DROP COLUMN directly, so no rebuild-the-table dance is needed. ---
    {
        bool hasRepeatDays = false, hasIsFuture = false;
        sqlite3_stmt* stmt;
        sqlite3_prepare_v2(db, "PRAGMA table_info(payments)", -1, &stmt, nullptr);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string colName = (const char*)sqlite3_column_text(stmt, 1);
            if (colName == "repeat_days") hasRepeatDays = true;
            if (colName == "is_future") hasIsFuture = true;
        }
        sqlite3_finalize(stmt);
        if (hasRepeatDays) {
            executeQuery("ALTER TABLE payments DROP COLUMN repeat_days;");
        }
        if (hasIsFuture) {
            executeQuery("ALTER TABLE payments DROP COLUMN is_future;");
        }
    }

    // --- Migration: users.special_code (client's own legacy code, second key,
    // no enforced uniqueness) added after initial ship ---
    {
        bool usersHasSpecialCode = false;
        sqlite3_stmt* stmt;
        sqlite3_prepare_v2(db, "PRAGMA table_info(users)", -1, &stmt, nullptr);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string colName = (const char*)sqlite3_column_text(stmt, 1);
            if (colName == "special_code") { usersHasSpecialCode = true; break; }
        }
        sqlite3_finalize(stmt);
        if (!usersHasSpecialCode) {
            executeQuery("ALTER TABLE users ADD COLUMN special_code TEXT;");
        }
    }


    // --- Migration: buildings + apartments become real tables; users stop carrying
    // an address and just point at an apartment (users.apartment_id) ---
    //
    // A LEGACY users table is recognised by still having its own `address` column.
    // For those, in order:
    //   1. snapshot the whole DB first (VACUUM INTO -- a consistent copy), because
    //      the last step irreversibly drops columns,
    //   2. build one `buildings` row per distinct (address, area, ΤΚ) found among
    //      the users, one `apartments` row per distinct (building, apartment label),
    //      and point each user at theirs -- NOTHING about where people live is lost,
    //   3. drop the old per-user columns. address/area/postal_code/apartment now
    //      live in buildings/apartments; `afm` and `contract_code` (ΣΥΜΒΟΛΑΙΟ) are
    //      dropped on purpose -- the client confirmed they are not needed.
    // Users with no address stay unassigned (apartment_id NULL) rather than being
    // parked in a fake "no address" building. Runs inside one transaction: if any
    // step fails it rolls back and the legacy table is left exactly as it was.
    // A fresh/already-migrated DB has no `address` column, so this is skipped.
    if (!ColumnExists(db, "users", "apartment_id")) {
        executeQuery("ALTER TABLE users ADD COLUMN apartment_id INTEGER REFERENCES apartments(id) ON DELETE SET NULL;");
    }
    if (ColumnExists(db, "users", "address")) {
        // Very old DBs predate the free-text apartment column; the SQL below reads it.
        if (!ColumnExists(db, "users", "apartment")) {
            executeQuery("ALTER TABLE users ADD COLUMN apartment TEXT;");
        }

        std::string bak = dbPath + ".pre-buildings.bak";
        {
            std::ifstream exists(bak, std::ios::binary);
            if (!exists.good()) {
                std::string q;
                for (char c : bak) { q += c; if (c == '\'') q += '\''; }
                executeQuery("VACUUM INTO '" + q + "';");
            }
        }

        std::string mig =
            "BEGIN;"
            "INSERT INTO buildings (address, area, postal_code, afm) "
            "  SELECT DISTINCT TRIM(address), COALESCE(TRIM(area),''), COALESCE(TRIM(postal_code),''), '' "
            "  FROM users WHERE address IS NOT NULL AND TRIM(address) <> '';"
            "INSERT INTO apartments (building_id, label) "
            "  SELECT DISTINCT b.id, COALESCE(NULLIF(TRIM(u.apartment),''),'—') "
            "  FROM users u JOIN buildings b ON b.address = TRIM(u.address) "
            "       AND b.area = COALESCE(TRIM(u.area),'') AND b.postal_code = COALESCE(TRIM(u.postal_code),'') "
            "  WHERE u.address IS NOT NULL AND TRIM(u.address) <> '';"
            "UPDATE users SET apartment_id = ("
            "  SELECT a.id FROM apartments a JOIN buildings b ON b.id = a.building_id "
            "  WHERE b.address = TRIM(users.address) AND b.area = COALESCE(TRIM(users.area),'') "
            "    AND b.postal_code = COALESCE(TRIM(users.postal_code),'') "
            "    AND a.label = COALESCE(NULLIF(TRIM(users.apartment),''),'—') LIMIT 1) "
            "  WHERE address IS NOT NULL AND TRIM(address) <> '';"
            "ALTER TABLE users DROP COLUMN address;"
            "ALTER TABLE users DROP COLUMN area;"
            "ALTER TABLE users DROP COLUMN postal_code;"
            "ALTER TABLE users DROP COLUMN apartment;";
        if (ColumnExists(db, "users", "contract_code")) mig += "ALTER TABLE users DROP COLUMN contract_code;";
        if (ColumnExists(db, "users", "afm"))           mig += "ALTER TABLE users DROP COLUMN afm;";
        mig += "COMMIT;";

        char* err = nullptr;
        if (sqlite3_exec(db, mig.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
            std::cerr << "Buildings migration failed, rolling back: " << (err ? err : "?") << std::endl;
            sqlite3_free(err);
            sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr);
        }
    }
    executeQuery("CREATE INDEX IF NOT EXISTS idx_users_apartment ON users(apartment_id);");
    executeQuery("CREATE INDEX IF NOT EXISTS idx_apartments_building ON apartments(building_id);");

    // --- Migration: audit_log.category (business vs db) added after initial ship ---
    {
        bool auditHasCategory = false;
        sqlite3_stmt* stmt;
        sqlite3_prepare_v2(db, "PRAGMA table_info(audit_log)", -1, &stmt, nullptr);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string colName = (const char*)sqlite3_column_text(stmt, 1);
            if (colName == "category") { auditHasCategory = true; break; }
        }
        sqlite3_finalize(stmt);
        if (!auditHasCategory) {
            executeQuery("ALTER TABLE audit_log ADD COLUMN category TEXT DEFAULT 'db';");
        }
    }

    // --- Migration: drop the abandoned auto-scheduling / recurrence concept.
    // Client's decision: the app logs/registers payments (including scheduling
    // ahead as future payments, which already exists) -- it is not the app's
    // job to automatically re-run anything periodical, that's on the user.
    // services.service_type / period_days / last_run_date / next_due_date were
    // all tied to that abandoned concept. Same PRAGMA table_info(...) + DROP
    // COLUMN pattern as the services.user_id migration above. ---
    {
        bool hasServiceType = false, hasPeriodDays = false, hasLastRunDate = false, hasNextDueDate = false;
        sqlite3_stmt* stmt;
        sqlite3_prepare_v2(db, "PRAGMA table_info(services)", -1, &stmt, nullptr);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string colName = (const char*)sqlite3_column_text(stmt, 1);
            if (colName == "service_type") hasServiceType = true;
            if (colName == "period_days") hasPeriodDays = true;
            if (colName == "last_run_date") hasLastRunDate = true;
            if (colName == "next_due_date") hasNextDueDate = true;
        }
        sqlite3_finalize(stmt);
        if (hasServiceType) executeQuery("ALTER TABLE services DROP COLUMN service_type;");
        if (hasPeriodDays) executeQuery("ALTER TABLE services DROP COLUMN period_days;");
        if (hasLastRunDate) executeQuery("ALTER TABLE services DROP COLUMN last_run_date;");
        if (hasNextDueDate) {
            // Old DBs carry an index on this column; SQLite refuses to drop an indexed column.
            executeQuery("DROP INDEX IF EXISTS idx_services_due;");
            executeQuery("ALTER TABLE services DROP COLUMN next_due_date;");
        }
    }

    // --- Undo: the "service sub-items" feature (service_items table +
    // payments.service_item_id) from a previous session was rejected by the
    // client in favor of the master_services/master_service_components design
    // below -- a clean removal of an unreleased feature, not data-preserving. ---
    {
        bool paymentsHasServiceItemId = false;
        sqlite3_stmt* stmt;
        sqlite3_prepare_v2(db, "PRAGMA table_info(payments)", -1, &stmt, nullptr);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            std::string colName = (const char*)sqlite3_column_text(stmt, 1);
            if (colName == "service_item_id") { paymentsHasServiceItemId = true; break; }
        }
        sqlite3_finalize(stmt);
        if (paymentsHasServiceItemId) {
            executeQuery("ALTER TABLE payments DROP COLUMN service_item_id;");
        }
        executeQuery("DROP TABLE IF EXISTS service_items;");
    }

    // Greek Headers Map
    // users: id, full_name, phone, created_at, special_code, apartment_id (see schema note)
    // --- Migration: apartment history. residencies = who lived where and when; payments get the
    // apartment they were made from (snapshot at the payment's date) and the minute they were
    // entered. Done once; old data is back-filled from the current assignments. ---
    if (UserVersion(db) < 2) {
        executeQuery("CREATE TABLE IF NOT EXISTS residencies ("
                     "id INTEGER PRIMARY KEY AUTOINCREMENT, user_id INTEGER NOT NULL, apartment_id INTEGER NOT NULL, "
                     "from_date TEXT NOT NULL, to_date TEXT);"
                     "CREATE INDEX IF NOT EXISTS idx_res_apartment ON residencies(apartment_id);"
                     "CREATE INDEX IF NOT EXISTS idx_res_user ON residencies(user_id);");
        if (!ColumnExists(db, "payments", "apartment_id")) executeQuery("ALTER TABLE payments ADD COLUMN apartment_id INTEGER;");
        if (!ColumnExists(db, "payments", "created_at"))   executeQuery("ALTER TABLE payments ADD COLUMN created_at TEXT;");
        int nRes = 0;
        { sqlite3_stmt* st; sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM residencies", -1, &st, nullptr);
          if (sqlite3_step(st) == SQLITE_ROW) nRes = sqlite3_column_int(st, 0); sqlite3_finalize(st); }
        if (nRes == 0) {
            // one open stay per client who currently has an apartment, starting no later than their first payment
            executeQuery("INSERT INTO residencies (user_id, apartment_id, from_date) "
                         "SELECT u.id, u.apartment_id, "
                         "  MIN(COALESCE(date(u.created_at), date('now','localtime')), "
                         "      COALESCE((SELECT MIN(printf('%04d-%02d-%02d', year, month, day)) FROM payments WHERE user_id = u.id), '9999-12-31')) "
                         "FROM users u WHERE u.apartment_id IS NOT NULL;");
        }
        executeQuery("UPDATE payments SET apartment_id = ("
                     "  SELECT r.apartment_id FROM residencies r WHERE r.user_id = payments.user_id "
                     "  AND r.from_date <= printf('%04d-%02d-%02d', payments.year, payments.month, payments.day) "
                     "  AND (r.to_date IS NULL OR r.to_date >= printf('%04d-%02d-%02d', payments.year, payments.month, payments.day)) "
                     "  ORDER BY r.from_date DESC, r.id DESC LIMIT 1) WHERE apartment_id IS NULL;"
                     "UPDATE payments SET apartment_id = (SELECT apartment_id FROM users WHERE users.id = payments.user_id) WHERE apartment_id IS NULL;"
                     "UPDATE payments SET created_at = printf('%04d-%02d-%02d 00:00:00', year, month, day) WHERE created_at IS NULL;"
                     "CREATE INDEX IF NOT EXISTS idx_payments_apartment ON payments(apartment_id);");
        if (UserVersion(db) < 2) executeQuery("PRAGMA user_version = 2;");
    }

    }   // end of pre-v7 schema + migrations

    // --- Migration v3: money is euros with exactly two decimals. Older rows could hold float noise
    // (e.g. 182.52499999999998) or a balance that drifted from due - paid; snap every amount to whole
    // cents and re-derive balance in cents. One transaction, logged once, never re-run. ---
    if (UserVersion(db) < 3) {
        auto fixed = [&](const char* sql) { executeQuery(sql); return sqlite3_changes(db); };
        executeQuery("BEGIN;");
        int nPay = fixed("UPDATE payments SET "
                         " amount_due  = ROUND(COALESCE(amount_due,0), 2),"
                         " amount_paid = ROUND(COALESCE(amount_paid,0), 2),"
                         " balance     = (CAST(ROUND(COALESCE(amount_due,0)*100) AS INTEGER) - CAST(ROUND(COALESCE(amount_paid,0)*100) AS INTEGER)) / 100.0 "
                         "WHERE amount_due IS NOT ROUND(COALESCE(amount_due,0), 2) OR amount_paid IS NOT ROUND(COALESCE(amount_paid,0), 2) "
                         "   OR balance IS NOT (CAST(ROUND(COALESCE(amount_due,0)*100) AS INTEGER) - CAST(ROUND(COALESCE(amount_paid,0)*100) AS INTEGER)) / 100.0;");
        int nSvc = fixed("UPDATE services SET suggested_price = ROUND(suggested_price, 2) WHERE suggested_price IS NOT ROUND(suggested_price, 2);");
        executeQuery("PRAGMA user_version = 3;");
        executeQuery("COMMIT;");
        if (nPay + nSvc > 0)
            logAction("migration", 3, "MONEY_TO_CENTS", "",
                      "{ \"payments_fixed\": " + std::to_string(nPay) + ", \"services_fixed\": " + std::to_string(nSvc) + " }", "db");
    }

    // --- Migration v4: receipts. N payments -> 1 receipt via payments.receipt_id (one column, so a
    // payment can never be on two receipts). Triggers make an ISSUED receipt and the money on its
    // payments unchangeable from anywhere, the SQL console included; the only way out is voiding. ---
    if (UserVersion(db) < 4) {
        executeQuery("BEGIN;");
        executeQuery(R"(
            CREATE TABLE IF NOT EXISTS receipts (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                series      TEXT    NOT NULL DEFAULT 'A',
                number      INTEGER NOT NULL,
                issue_date  TEXT    NOT NULL,
                user_id     INTEGER REFERENCES users(id),
                building_id INTEGER REFERENCES buildings(id),
                total       REAL    NOT NULL CHECK (total > 0),
                method      TEXT    NOT NULL CHECK (method IN ('cash','collector','bank','ebanking','card','iris','other')),
                rf_code     TEXT,
                paper_ref   TEXT,
                bank_ref    TEXT,
                notes       TEXT,
                status      TEXT    NOT NULL DEFAULT 'issued' CHECK (status IN ('issued','void')),
                void_reason TEXT,
                voided_at   TEXT,
                created_at  TEXT    DEFAULT (datetime('now','localtime')),
                UNIQUE (series, number)
            );
            CREATE INDEX IF NOT EXISTS idx_receipts_user ON receipts(user_id);
            CREATE INDEX IF NOT EXISTS idx_receipts_date ON receipts(issue_date);
            CREATE UNIQUE INDEX IF NOT EXISTS idx_receipts_rf ON receipts(rf_code) WHERE rf_code IS NOT NULL AND status = 'issued';

            CREATE TRIGGER IF NOT EXISTS trg_receipts_no_delete BEFORE DELETE ON receipts
            BEGIN SELECT RAISE(ABORT, 'Οι αποδείξεις δεν διαγράφονται - ακυρώστε την απόδειξη'); END;

            CREATE TRIGGER IF NOT EXISTS trg_receipts_locked BEFORE UPDATE ON receipts
            WHEN OLD.status = 'void'
              OR NEW.series IS NOT OLD.series OR NEW.number IS NOT OLD.number OR NEW.issue_date IS NOT OLD.issue_date
              OR NEW.user_id IS NOT OLD.user_id OR NEW.building_id IS NOT OLD.building_id OR NEW.total IS NOT OLD.total
              OR NEW.method IS NOT OLD.method OR NEW.rf_code IS NOT OLD.rf_code OR NEW.created_at IS NOT OLD.created_at
              OR (NEW.status = 'void' AND TRIM(COALESCE(NEW.void_reason,'')) = '')
            BEGIN SELECT RAISE(ABORT, 'Η απόδειξη έχει εκδοθεί και δεν αλλάζει - μόνο ακύρωση με αιτιολογία'); END;
        )");
        if (!ColumnExists(db, "payments", "receipt_id"))
            executeQuery("ALTER TABLE payments ADD COLUMN receipt_id INTEGER REFERENCES receipts(id);");
        executeQuery(R"(
            CREATE INDEX IF NOT EXISTS idx_payments_receipt ON payments(receipt_id);

            CREATE TRIGGER IF NOT EXISTS trg_payments_receipted_update BEFORE UPDATE ON payments
            WHEN OLD.receipt_id IS NOT NULL
             AND (SELECT status FROM receipts WHERE id = OLD.receipt_id) = 'issued'
             AND (NEW.amount_due IS NOT OLD.amount_due OR NEW.amount_paid IS NOT OLD.amount_paid
                  OR NEW.user_id IS NOT OLD.user_id OR NEW.service_id IS NOT OLD.service_id
                  OR NEW.direction IS NOT OLD.direction OR NEW.status IS NOT OLD.status
                  OR NEW.receipt_id IS NOT OLD.receipt_id)
            BEGIN SELECT RAISE(ABORT, 'Η πληρωμή έχει απόδειξη - ακυρώστε πρώτα την απόδειξη για να την αλλάξετε'); END;

            CREATE TRIGGER IF NOT EXISTS trg_payments_receipted_delete BEFORE DELETE ON payments
            WHEN OLD.receipt_id IS NOT NULL AND (SELECT status FROM receipts WHERE id = OLD.receipt_id) = 'issued'
            BEGIN SELECT RAISE(ABORT, 'Η πληρωμή έχει απόδειξη - ακυρώστε πρώτα την απόδειξη για να τη διαγράψετε'); END;
        )");
        executeQuery("PRAGMA user_version = 4;");
        executeQuery("COMMIT;");
    }

    // --- Migration v5: payment <-> apartment history is permanent. A payment records the apartment it
    // was made for (snapshot at its date, or chosen by hand for e.g. arrears paid after moving out).
    // Deleting an apartment, building or client that payments point at would erase "who paid for which
    // apartment", so the DB refuses it; the apartment of a receipted payment is frozen like its amounts. ---
    if (UserVersion(db) < 5) {
        executeQuery("BEGIN;");
        executeQuery(R"(
            CREATE TRIGGER IF NOT EXISTS trg_apartments_keep_payments BEFORE DELETE ON apartments
            WHEN EXISTS (SELECT 1 FROM payments WHERE apartment_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Το διαμέρισμα έχει πληρωμές στο ιστορικό του και δεν διαγράφεται'); END;

            CREATE TRIGGER IF NOT EXISTS trg_users_keep_payments BEFORE DELETE ON users
            WHEN EXISTS (SELECT 1 FROM payments WHERE user_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Ο πελάτης έχει πληρωμές στο ιστορικό του και δεν διαγράφεται'); END;

            DROP TRIGGER IF EXISTS trg_payments_receipted_update;
            CREATE TRIGGER trg_payments_receipted_update BEFORE UPDATE ON payments
            WHEN OLD.receipt_id IS NOT NULL
             AND (SELECT status FROM receipts WHERE id = OLD.receipt_id) = 'issued'
             AND (NEW.amount_due IS NOT OLD.amount_due OR NEW.amount_paid IS NOT OLD.amount_paid
                  OR NEW.user_id IS NOT OLD.user_id OR NEW.service_id IS NOT OLD.service_id
                  OR NEW.apartment_id IS NOT OLD.apartment_id
                  OR NEW.direction IS NOT OLD.direction OR NEW.status IS NOT OLD.status
                  OR NEW.receipt_id IS NOT OLD.receipt_id)
            BEGIN SELECT RAISE(ABORT, 'Η πληρωμή έχει απόδειξη - ακυρώστε πρώτα την απόδειξη για να την αλλάξετε'); END;
        )");
        executeQuery("PRAGMA user_version = 5;");
        executeQuery("COMMIT;");
    }

    // --- Migration v6: indexes for the queries the screens actually run (verified with EXPLAIN QUERY PLAN):
    // the payments date-range filter (expression must match BuildPaymentPageWhere's text exactly), the
    // timeline by date, "history of record X", and residency-on-date lookups. ---
    if (UserVersion(db) < 6) {
        executeQuery(
            "CREATE INDEX IF NOT EXISTS idx_payments_isodate ON payments(printf('%04d-%02d-%02d', year, month, day));"
            "CREATE INDEX IF NOT EXISTS idx_audit_changed ON audit_log(changed_at);"
            "CREATE INDEX IF NOT EXISTS idx_audit_record ON audit_log(table_name, record_id);"
            "CREATE INDEX IF NOT EXISTS idx_res_user_from ON residencies(user_id, from_date);"
            "PRAGMA user_version = 6;");
    }

    // --- Migration v7: real date/datetime columns, payment batches, trustworthy audit log. ---
    //  * payments.year/month/day -> pay_date ('YYYY-MM-DD', CHECKed); timestamps stored UTC ('YYYY-MM-DD HH:MM:SS')
    //    and shown in local time; the table is rebuilt with an explicit column order.
    //  * payment_batches + payments.batch_id: payments created together (a package charge).
    //  * receipts rebuilt the same way (UTC timestamps, ISO date CHECK).
    //  * audit_log rebuilt with actor / reason / prev_hash / hash; legacy entries kept and chained, then one
    //    BASELINE snapshot per existing row so every row has a known starting state.
    if (UserVersion(db) < 7) {
        executeQuery("BEGIN;");
        executeQuery(
            "DROP TRIGGER IF EXISTS trg_payments_receipted_update;"
            "DROP TRIGGER IF EXISTS trg_payments_receipted_delete;"
            "DROP TRIGGER IF EXISTS trg_receipts_locked;"
            "DROP TRIGGER IF EXISTS trg_receipts_no_delete;"
            "DROP TRIGGER IF EXISTS trg_apartments_keep_payments;"
            "DROP TRIGGER IF EXISTS trg_users_keep_payments;"
            "CREATE TABLE IF NOT EXISTS payment_batches ("
            "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  label TEXT,"
            "  created_at TEXT NOT NULL DEFAULT (datetime('now')) CHECK (created_at IS datetime(created_at)));");

        executeQuery(R"(
            CREATE TABLE receipts_v7 (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                series      TEXT    NOT NULL DEFAULT 'A',
                number      INTEGER NOT NULL,
                issue_date  TEXT    NOT NULL CHECK (issue_date IS date(issue_date)),
                user_id     INTEGER REFERENCES users(id),
                building_id INTEGER REFERENCES buildings(id),
                total       REAL    NOT NULL CHECK (total > 0),
                method      TEXT    NOT NULL CHECK (method IN ('cash','collector','bank','ebanking','card','iris','other')),
                rf_code     TEXT,
                paper_ref   TEXT,
                bank_ref    TEXT,
                notes       TEXT,
                status      TEXT    NOT NULL DEFAULT 'issued' CHECK (status IN ('issued','void')),
                void_reason TEXT,
                voided_at   TEXT CHECK (voided_at IS NULL OR voided_at IS datetime(voided_at)),
                created_at  TEXT NOT NULL DEFAULT (datetime('now')) CHECK (created_at IS datetime(created_at)),
                UNIQUE (series, number)
            );
            INSERT INTO receipts_v7 SELECT id, series, number, issue_date, user_id, building_id, total, method, rf_code, paper_ref,
                   bank_ref, notes, status, void_reason, datetime(voided_at, 'utc'), COALESCE(datetime(created_at, 'utc'), datetime('now'))
            FROM receipts;
            DROP TABLE receipts;
            ALTER TABLE receipts_v7 RENAME TO receipts;
            CREATE INDEX IF NOT EXISTS idx_receipts_user ON receipts(user_id);
            CREATE INDEX IF NOT EXISTS idx_receipts_date ON receipts(issue_date);
            CREATE UNIQUE INDEX IF NOT EXISTS idx_receipts_rf ON receipts(rf_code) WHERE rf_code IS NOT NULL AND status = 'issued';
        )");

        int fixedDates = 0;
        { sqlite3_stmt* st = nullptr;
          sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM payments WHERE date(printf('%04d-%02d-%02d', year, month, day)) IS NOT printf('%04d-%02d-%02d', year, month, day)", -1, &st, nullptr);
          if (sqlite3_step(st) == SQLITE_ROW) fixedDates = sqlite3_column_int(st, 0);
          sqlite3_finalize(st); }
        executeQuery(R"(
            CREATE TABLE payments_v7 (
                id              INTEGER PRIMARY KEY AUTOINCREMENT,
                service_id      INTEGER NOT NULL REFERENCES services(id),
                user_id         INTEGER REFERENCES users(id),
                apartment_id    INTEGER REFERENCES apartments(id),
                pay_date        TEXT    NOT NULL CHECK (pay_date IS date(pay_date)),
                amount_due      REAL    NOT NULL DEFAULT 0,
                amount_paid     REAL    NOT NULL DEFAULT 0,
                balance         REAL    NOT NULL DEFAULT 0,
                status          TEXT    NOT NULL DEFAULT 'paid',
                direction       TEXT    NOT NULL DEFAULT 'in' CHECK (direction IN ('in','out')),
                notes           TEXT,
                resolution_date TEXT CHECK (resolution_date IS NULL OR resolution_date IS date(resolution_date)),
                resolved_at     TEXT CHECK (resolved_at IS NULL OR resolved_at IS datetime(resolved_at)),
                created_at      TEXT NOT NULL DEFAULT (datetime('now')) CHECK (created_at IS datetime(created_at)),
                receipt_id      INTEGER REFERENCES receipts(id),
                batch_id        INTEGER REFERENCES payment_batches(id)
            );
            INSERT INTO payments_v7
            SELECT id, service_id, user_id, apartment_id,
                   COALESCE(date(printf('%04d-%02d-%02d', year, month, day)), '1970-01-01'),
                   COALESCE(amount_due, 0), COALESCE(amount_paid, 0), COALESCE(balance, 0),
                   COALESCE(status, 'paid'),
                   CASE WHEN direction IN ('in','out') THEN direction ELSE 'in' END,
                   notes,
                   date(NULLIF(resolution_date, '')),
                   datetime(NULLIF(resolved_at, ''), 'utc'),
                   COALESCE(datetime(created_at, 'utc'), datetime(printf('%04d-%02d-%02d', year, month, day)), datetime('now')),
                   receipt_id, NULL
            FROM payments;
            DROP TABLE payments;
            ALTER TABLE payments_v7 RENAME TO payments;
            CREATE INDEX IF NOT EXISTS idx_payments_date      ON payments(pay_date);
            CREATE INDEX IF NOT EXISTS idx_payments_user_date ON payments(user_id, pay_date);
            CREATE INDEX IF NOT EXISTS idx_payments_service   ON payments(service_id);
            CREATE INDEX IF NOT EXISTS idx_payments_apartment ON payments(apartment_id);
            CREATE INDEX IF NOT EXISTS idx_payments_receipt   ON payments(receipt_id);
            CREATE INDEX IF NOT EXISTS idx_payments_batch     ON payments(batch_id);
            CREATE INDEX IF NOT EXISTS idx_payments_status    ON payments(status, pay_date);

            CREATE TRIGGER trg_receipts_no_delete BEFORE DELETE ON receipts
            BEGIN SELECT RAISE(ABORT, 'Οι αποδείξεις δεν διαγράφονται - ακυρώστε την απόδειξη'); END;

            CREATE TRIGGER trg_receipts_locked BEFORE UPDATE ON receipts
            WHEN OLD.status = 'void'
              OR NEW.series IS NOT OLD.series OR NEW.number IS NOT OLD.number OR NEW.issue_date IS NOT OLD.issue_date
              OR NEW.user_id IS NOT OLD.user_id OR NEW.building_id IS NOT OLD.building_id OR NEW.total IS NOT OLD.total
              OR NEW.method IS NOT OLD.method OR NEW.rf_code IS NOT OLD.rf_code OR NEW.created_at IS NOT OLD.created_at
              OR (NEW.status = 'void' AND TRIM(COALESCE(NEW.void_reason,'')) = '')
            BEGIN SELECT RAISE(ABORT, 'Η απόδειξη έχει εκδοθεί και δεν αλλάζει - μόνο ακύρωση με αιτιολογία'); END;

            CREATE TRIGGER trg_payments_receipted_update BEFORE UPDATE ON payments
            WHEN OLD.receipt_id IS NOT NULL
             AND (SELECT status FROM receipts WHERE id = OLD.receipt_id) = 'issued'
             AND (NEW.amount_due IS NOT OLD.amount_due OR NEW.amount_paid IS NOT OLD.amount_paid
                  OR NEW.user_id IS NOT OLD.user_id OR NEW.service_id IS NOT OLD.service_id
                  OR NEW.apartment_id IS NOT OLD.apartment_id OR NEW.pay_date IS NOT OLD.pay_date
                  OR NEW.direction IS NOT OLD.direction OR NEW.status IS NOT OLD.status
                  OR NEW.receipt_id IS NOT OLD.receipt_id OR NEW.batch_id IS NOT OLD.batch_id)
            BEGIN SELECT RAISE(ABORT, 'Η πληρωμή έχει απόδειξη - ακυρώστε πρώτα την απόδειξη για να την αλλάξετε'); END;

            CREATE TRIGGER trg_payments_receipted_delete BEFORE DELETE ON payments
            WHEN OLD.receipt_id IS NOT NULL AND (SELECT status FROM receipts WHERE id = OLD.receipt_id) = 'issued'
            BEGIN SELECT RAISE(ABORT, 'Η πληρωμή έχει απόδειξη - ακυρώστε πρώτα την απόδειξη για να τη διαγράψετε'); END;

            CREATE TRIGGER trg_payments_batch_fixed BEFORE UPDATE OF batch_id ON payments
            WHEN NEW.batch_id IS NOT OLD.batch_id
            BEGIN SELECT RAISE(ABORT, 'Η ομάδα μιας πληρωμής ορίζεται μόνο κατά τη δημιουργία της'); END;

            CREATE TRIGGER trg_apartments_keep_payments BEFORE DELETE ON apartments
            WHEN EXISTS (SELECT 1 FROM payments WHERE apartment_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Το διαμέρισμα έχει πληρωμές στο ιστορικό του και δεν διαγράφεται'); END;

            CREATE TRIGGER trg_users_keep_payments BEFORE DELETE ON users
            WHEN EXISTS (SELECT 1 FROM payments WHERE user_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Ο πελάτης έχει πληρωμές στο ιστορικό του και δεν διαγράφεται'); END;
        )");

        // audit_log: rebuild with the trust columns, keep legacy rows
        executeQuery(R"(
            CREATE TABLE audit_log_v7 (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                changed_at  TEXT    NOT NULL DEFAULT (datetime('now')),
                actor       TEXT    NOT NULL DEFAULT '',
                table_name  TEXT    NOT NULL,
                record_id   INTEGER,
                action_type TEXT    NOT NULL,
                old_data    TEXT,
                new_data    TEXT,
                reason      TEXT    NOT NULL DEFAULT '',
                category    TEXT    NOT NULL DEFAULT 'business',
                prev_hash   TEXT,
                hash        TEXT
            );
            INSERT INTO audit_log_v7 (id, changed_at, actor, table_name, record_id, action_type, old_data, new_data, reason, category)
            SELECT id, COALESCE(datetime(changed_at), datetime('now')), 'πριν την v7', COALESCE(table_name, ''), record_id,
                   COALESCE(action_type, ''), old_data, new_data, '', COALESCE(category, 'db')
            FROM audit_log ORDER BY id;
            DROP TABLE audit_log;
            ALTER TABLE audit_log_v7 RENAME TO audit_log;
            CREATE INDEX IF NOT EXISTS idx_audit_changed ON audit_log(changed_at);
            CREATE INDEX IF NOT EXISTS idx_audit_record  ON audit_log(table_name, record_id, id);
        )");
        for (const char* t : kAuditedTables) {
            if (!TableExists(db, t)) continue;   // tables added by later migrations
            executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v7', "
                         "'Αρχική κατάσταση κατά την ενεργοποίηση του αμετάβλητου ιστορικού' FROM " + t + ";");
        }
        // chain everything that exists so far, in order
        {
            sqlite3_stmt* rd = nullptr; sqlite3_stmt* up = nullptr;
            sqlite3_prepare_v2(db, "SELECT id, changed_at, actor, table_name, record_id, action_type, old_data, new_data, reason, category "
                                   "FROM audit_log ORDER BY id", -1, &rd, nullptr);
            sqlite3_prepare_v2(db, "UPDATE audit_log SET prev_hash = ?, hash = ? WHERE id = ?", -1, &up, nullptr);
            auto txt = [&](int c) { const unsigned char* t = sqlite3_column_text(rd, c); return std::string(t ? (const char*)t : ""); };
            std::string prev;
            while (sqlite3_step(rd) == SQLITE_ROW) {
                std::string h = Sha256Hex(AuditCanonical(prev, txt(0), txt(1), txt(2), txt(3), txt(4), txt(5), txt(6), txt(7), txt(8), txt(9)));
                sqlite3_bind_text(up, 1, prev.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(up, 2, h.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int64(up, 3, sqlite3_column_int64(rd, 0));
                sqlite3_step(up); sqlite3_reset(up);
                prev = h;
            }
            sqlite3_finalize(rd); sqlite3_finalize(up);
        }
        ensureAuditTriggers();
        logAction("migration", 7, "SCHEMA_V7", "",
                  "{\"pay_date\": true, \"utc_timestamps\": true, \"audit_chain\": true, \"normalized_invalid_dates\": " + std::to_string(fixedDates) + "}", "db");
        executeQuery("PRAGMA user_version = 7;");
        if (!executeQuery("COMMIT;")) { executeQuery("ROLLBACK;"); std::cerr << "migration v7 failed\n"; }
    }


    // --- Migration v8: the date index also carries the amounts, so per-day / per-period totals (dashboard,
    // reports) read the index in date order instead of sorting the table: 2.2 s -> 0.46 s at 1M payments. ---
    if (UserVersion(db) < 8) {
        executeQuery("BEGIN;"
                     "DROP INDEX IF EXISTS idx_payments_date;"
                     "CREATE INDEX idx_payments_date ON payments(pay_date, status, direction, amount_due, amount_paid, balance);"
                     "PRAGMA user_version = 8;"
                     "COMMIT;");
    }


    // --- Migration v9: bills and payments are separate. ---
    //  * The old "payments" lines are what is OWED: renamed to `charges` (ids and history kept). amount_paid /
    //    balance stay on the charge but are now maintained by the database from allocations.
    //  * `payments` is now MONEY that moved: date, amount, method, reference, optional receipt.
    //  * `allocations` say how much of which payment settles which charge (partial payments, one transfer for
    //    several bills, instalments). A payment's unallocated remainder is the client's credit.
    //  * Receipts belong to money (payments). An issued receipt freezes its payments, their allocations and the
    //    money fields of the charges they settle.
    //  * Every previously paid line becomes one payment + one allocation; receipts move to those payments.
    if (UserVersion(db) < 9) {
        executeQuery("BEGIN;");
        bool v9ok = executeQuery(R"(
            DROP TRIGGER IF EXISTS trg_payments_receipted_update;
            DROP TRIGGER IF EXISTS trg_payments_receipted_delete;
            DROP TRIGGER IF EXISTS trg_payments_batch_fixed;
            DROP TRIGGER IF EXISTS audit_payments_ins;
            DROP TRIGGER IF EXISTS audit_payments_upd;
            DROP TRIGGER IF EXISTS audit_payments_del;
            DROP TRIGGER IF EXISTS trg_users_keep_payments;
            DROP TRIGGER IF EXISTS trg_apartments_keep_payments;
            ALTER TABLE payments RENAME TO charges;

            CREATE TABLE payments (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                user_id     INTEGER REFERENCES users(id),
                pay_date    TEXT    NOT NULL CHECK (pay_date IS date(pay_date)),
                amount      REAL    NOT NULL CHECK (amount > 0),
                direction   TEXT    NOT NULL DEFAULT 'in' CHECK (direction IN ('in','out')),
                method      TEXT    NOT NULL DEFAULT 'unspecified'
                            CHECK (method IN ('unspecified','cash','collector','bank','ebanking','card','iris','other')),
                reference   TEXT,
                notes       TEXT,
                receipt_id  INTEGER REFERENCES receipts(id),
                batch_id    INTEGER REFERENCES payment_batches(id),
                legacy_line INTEGER,
                created_at  TEXT    NOT NULL DEFAULT (datetime('now')) CHECK (created_at IS datetime(created_at))
            );
            CREATE TABLE allocations (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                payment_id  INTEGER NOT NULL REFERENCES payments(id),
                charge_id   INTEGER NOT NULL REFERENCES charges(id),
                amount      REAL    NOT NULL CHECK (amount > 0),
                created_at  TEXT    NOT NULL DEFAULT (datetime('now')),
                UNIQUE (payment_id, charge_id)
            );

            INSERT INTO payments (user_id, pay_date, amount, direction, method, reference, notes, receipt_id, batch_id, legacy_line, created_at)
            SELECT c.user_id, c.pay_date, c.amount_paid, c.direction,
                   COALESCE((SELECT r.method FROM receipts r WHERE r.id = c.receipt_id), 'unspecified'),
                   (SELECT r.bank_ref FROM receipts r WHERE r.id = c.receipt_id),
                   NULL, c.receipt_id, c.batch_id, c.id, COALESCE(c.resolved_at, c.created_at)
            FROM charges c WHERE c.status != 'future' AND c.amount_paid > 0 ORDER BY c.id;

            INSERT INTO allocations (payment_id, charge_id, amount, created_at)
            SELECT p.id, c.id, MIN(c.amount_paid, c.amount_due), p.created_at
            FROM payments p JOIN charges c ON c.id = p.legacy_line
            WHERE MIN(c.amount_paid, c.amount_due) > 0;

            UPDATE charges SET
                amount_paid = COALESCE((SELECT CAST(ROUND(SUM(a.amount) * 100) AS INTEGER) FROM allocations a WHERE a.charge_id = charges.id), 0) / 100.0;
            UPDATE charges SET balance = (CAST(ROUND(amount_due * 100) AS INTEGER) - CAST(ROUND(amount_paid * 100) AS INTEGER)) / 100.0;

            -- rebuild charges without the old receipt_id (receipts now belong to money); same ids, same rows
            CREATE TABLE charges_v9 (
                id              INTEGER PRIMARY KEY AUTOINCREMENT,
                service_id      INTEGER NOT NULL REFERENCES services(id),
                user_id         INTEGER REFERENCES users(id),
                apartment_id    INTEGER REFERENCES apartments(id),
                pay_date        TEXT    NOT NULL CHECK (pay_date IS date(pay_date)),
                amount_due      REAL    NOT NULL DEFAULT 0,
                amount_paid     REAL    NOT NULL DEFAULT 0,
                balance         REAL    NOT NULL DEFAULT 0,
                status          TEXT    NOT NULL DEFAULT 'paid',
                direction       TEXT    NOT NULL DEFAULT 'in' CHECK (direction IN ('in','out')),
                notes           TEXT,
                resolution_date TEXT CHECK (resolution_date IS NULL OR resolution_date IS date(resolution_date)),
                resolved_at     TEXT CHECK (resolved_at IS NULL OR resolved_at IS datetime(resolved_at)),
                created_at      TEXT NOT NULL DEFAULT (datetime('now')) CHECK (created_at IS datetime(created_at)),
                batch_id        INTEGER REFERENCES payment_batches(id)
            );
            INSERT INTO charges_v9 SELECT id, service_id, user_id, apartment_id, pay_date, amount_due, amount_paid, balance, status,
                   direction, notes, resolution_date, resolved_at, created_at, batch_id FROM charges ORDER BY id;
            DROP TABLE charges;
            ALTER TABLE charges_v9 RENAME TO charges;
            CREATE INDEX IF NOT EXISTS idx_charges_date      ON charges(pay_date, status, direction, amount_due, amount_paid, balance);
            CREATE INDEX IF NOT EXISTS idx_charges_user_date ON charges(user_id, pay_date);
            CREATE INDEX IF NOT EXISTS idx_charges_service   ON charges(service_id);
            CREATE INDEX IF NOT EXISTS idx_charges_apartment ON charges(apartment_id);
            CREATE INDEX IF NOT EXISTS idx_charges_batch     ON charges(batch_id);
            CREATE INDEX IF NOT EXISTS idx_charges_status    ON charges(status, pay_date);

            CREATE INDEX IF NOT EXISTS idx_money_user_date ON payments(user_id, pay_date);
            CREATE INDEX IF NOT EXISTS idx_money_receipt   ON payments(receipt_id);
            CREATE INDEX IF NOT EXISTS idx_money_date      ON payments(pay_date);
            CREATE INDEX IF NOT EXISTS idx_alloc_charge    ON allocations(charge_id);
            CREATE INDEX IF NOT EXISTS idx_alloc_payment   ON allocations(payment_id);

            -- charges.amount_paid / balance follow the allocations, in exact cents
            CREATE TRIGGER trg_alloc_sync_ins AFTER INSERT ON allocations BEGIN
                UPDATE charges SET amount_paid = (SELECT COALESCE(SUM(CAST(ROUND(amount*100) AS INTEGER)),0) FROM allocations WHERE charge_id = NEW.charge_id) / 100.0
                WHERE id = NEW.charge_id;
                UPDATE charges SET balance = (CAST(ROUND(amount_due*100) AS INTEGER) - CAST(ROUND(amount_paid*100) AS INTEGER)) / 100.0 WHERE id = NEW.charge_id;
            END;
            CREATE TRIGGER trg_alloc_sync_upd AFTER UPDATE ON allocations BEGIN
                UPDATE charges SET amount_paid = (SELECT COALESCE(SUM(CAST(ROUND(amount*100) AS INTEGER)),0) FROM allocations WHERE charge_id = charges.id) / 100.0
                WHERE id IN (NEW.charge_id, OLD.charge_id);
                UPDATE charges SET balance = (CAST(ROUND(amount_due*100) AS INTEGER) - CAST(ROUND(amount_paid*100) AS INTEGER)) / 100.0
                WHERE id IN (NEW.charge_id, OLD.charge_id);
            END;
            CREATE TRIGGER trg_alloc_sync_del AFTER DELETE ON allocations BEGIN
                UPDATE charges SET amount_paid = (SELECT COALESCE(SUM(CAST(ROUND(amount*100) AS INTEGER)),0) FROM allocations WHERE charge_id = OLD.charge_id) / 100.0
                WHERE id = OLD.charge_id;
                UPDATE charges SET balance = (CAST(ROUND(amount_due*100) AS INTEGER) - CAST(ROUND(amount_paid*100) AS INTEGER)) / 100.0 WHERE id = OLD.charge_id;
            END;
            -- balance also follows a change of the amount owed
            CREATE TRIGGER trg_charge_balance AFTER UPDATE OF amount_due ON charges BEGIN
                UPDATE charges SET balance = (CAST(ROUND(amount_due*100) AS INTEGER) - CAST(ROUND(amount_paid*100) AS INTEGER)) / 100.0 WHERE id = NEW.id;
            END;

            -- an allocation never exceeds what the payment brought or what the charge asks, and matches direction
            CREATE TRIGGER trg_alloc_check_ins BEFORE INSERT ON allocations BEGIN
                SELECT RAISE(ABORT, 'Η κατανομή ξεπερνά το ποσό της πληρωμής')
                WHERE (SELECT COALESCE(SUM(CAST(ROUND(amount*100) AS INTEGER)),0) FROM allocations WHERE payment_id = NEW.payment_id)
                      + CAST(ROUND(NEW.amount*100) AS INTEGER) > (SELECT CAST(ROUND(amount*100) AS INTEGER) FROM payments WHERE id = NEW.payment_id);
                SELECT RAISE(ABORT, 'Η κατανομή ξεπερνά το υπόλοιπο της χρέωσης')
                WHERE (SELECT COALESCE(SUM(CAST(ROUND(amount*100) AS INTEGER)),0) FROM allocations WHERE charge_id = NEW.charge_id)
                      + CAST(ROUND(NEW.amount*100) AS INTEGER) > (SELECT CAST(ROUND(amount_due*100) AS INTEGER) FROM charges WHERE id = NEW.charge_id);
                SELECT RAISE(ABORT, 'Η πληρωμή και η χρέωση πρέπει να έχουν την ίδια κατεύθυνση')
                WHERE (SELECT direction FROM payments WHERE id = NEW.payment_id) IS NOT (SELECT direction FROM charges WHERE id = NEW.charge_id);
                SELECT RAISE(ABORT, 'Η πληρωμή έχει απόδειξη - δεν αλλάζει η κατανομή της')
                WHERE (SELECT r.status FROM payments p JOIN receipts r ON r.id = p.receipt_id WHERE p.id = NEW.payment_id) = 'issued';
            END;
            CREATE TRIGGER trg_alloc_check_upd BEFORE UPDATE ON allocations BEGIN
                SELECT RAISE(ABORT, 'Η πληρωμή έχει απόδειξη - δεν αλλάζει η κατανομή της')
                WHERE (SELECT r.status FROM payments p JOIN receipts r ON r.id = p.receipt_id WHERE p.id = OLD.payment_id) = 'issued';
                SELECT RAISE(ABORT, 'Η κατανομή ξεπερνά το ποσό της πληρωμής')
                WHERE (SELECT COALESCE(SUM(CAST(ROUND(amount*100) AS INTEGER)),0) FROM allocations WHERE payment_id = NEW.payment_id AND id != OLD.id)
                      + CAST(ROUND(NEW.amount*100) AS INTEGER) > (SELECT CAST(ROUND(amount*100) AS INTEGER) FROM payments WHERE id = NEW.payment_id);
                SELECT RAISE(ABORT, 'Η κατανομή ξεπερνά το υπόλοιπο της χρέωσης')
                WHERE (SELECT COALESCE(SUM(CAST(ROUND(amount*100) AS INTEGER)),0) FROM allocations WHERE charge_id = NEW.charge_id AND id != OLD.id)
                      + CAST(ROUND(NEW.amount*100) AS INTEGER) > (SELECT CAST(ROUND(amount_due*100) AS INTEGER) FROM charges WHERE id = NEW.charge_id);
            END;
            CREATE TRIGGER trg_alloc_check_del BEFORE DELETE ON allocations BEGIN
                SELECT RAISE(ABORT, 'Η πληρωμή έχει απόδειξη - δεν αλλάζει η κατανομή της')
                WHERE (SELECT r.status FROM payments p JOIN receipts r ON r.id = p.receipt_id WHERE p.id = OLD.payment_id) = 'issued';
            END;

            -- money on an issued receipt is frozen
            CREATE TRIGGER trg_money_receipted_update BEFORE UPDATE ON payments
            WHEN OLD.receipt_id IS NOT NULL AND (SELECT status FROM receipts WHERE id = OLD.receipt_id) = 'issued'
             AND (NEW.amount IS NOT OLD.amount OR NEW.user_id IS NOT OLD.user_id OR NEW.pay_date IS NOT OLD.pay_date
                  OR NEW.direction IS NOT OLD.direction OR NEW.method IS NOT OLD.method OR NEW.receipt_id IS NOT OLD.receipt_id
                  OR NEW.batch_id IS NOT OLD.batch_id)
            BEGIN SELECT RAISE(ABORT, 'Η πληρωμή έχει απόδειξη - ακυρώστε πρώτα την απόδειξη για να την αλλάξετε'); END;
            CREATE TRIGGER trg_money_receipted_delete BEFORE DELETE ON payments
            WHEN OLD.receipt_id IS NOT NULL AND (SELECT status FROM receipts WHERE id = OLD.receipt_id) = 'issued'
            BEGIN SELECT RAISE(ABORT, 'Η πληρωμή έχει απόδειξη - ακυρώστε πρώτα την απόδειξη για να τη διαγράψετε'); END;
            CREATE TRIGGER trg_money_keep_allocated BEFORE DELETE ON payments
            WHEN EXISTS (SELECT 1 FROM allocations WHERE payment_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Η πληρωμή έχει κατανομές - αφαιρέστε τις πρώτα'); END;

            -- a charge settled (even partly) by receipted money keeps what was billed
            CREATE TRIGGER trg_charge_receipted_update BEFORE UPDATE OF amount_due, user_id, service_id, apartment_id, pay_date, direction, status ON charges
            WHEN EXISTS (SELECT 1 FROM allocations a JOIN payments p ON p.id = a.payment_id JOIN receipts r ON r.id = p.receipt_id
                         WHERE a.charge_id = OLD.id AND r.status = 'issued')
             AND (NEW.amount_due IS NOT OLD.amount_due OR NEW.user_id IS NOT OLD.user_id OR NEW.service_id IS NOT OLD.service_id
                  OR NEW.apartment_id IS NOT OLD.apartment_id OR NEW.pay_date IS NOT OLD.pay_date OR NEW.direction IS NOT OLD.direction
                  OR NEW.status IS NOT OLD.status)
            BEGIN SELECT RAISE(ABORT, 'Η χρέωση έχει εξοφληθεί με απόδειξη - ακυρώστε πρώτα την απόδειξη για να την αλλάξετε'); END;
            CREATE TRIGGER trg_charge_keep_allocated BEFORE DELETE ON charges
            WHEN EXISTS (SELECT 1 FROM allocations WHERE charge_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Η χρέωση έχει πληρωμές - αφαιρέστε τις πρώτα'); END;
            CREATE TRIGGER trg_charge_batch_fixed BEFORE UPDATE OF batch_id ON charges
            WHEN NEW.batch_id IS NOT OLD.batch_id
            BEGIN SELECT RAISE(ABORT, 'Η ομάδα μιας χρέωσης ορίζεται μόνο κατά τη δημιουργία της'); END;
            CREATE TRIGGER trg_money_batch_fixed BEFORE UPDATE OF batch_id ON payments
            WHEN NEW.batch_id IS NOT OLD.batch_id
            BEGIN SELECT RAISE(ABORT, 'Η ομάδα μιας πληρωμής ορίζεται μόνο κατά τη δημιουργία της'); END;

            CREATE TRIGGER trg_apartments_keep_payments BEFORE DELETE ON apartments
            WHEN EXISTS (SELECT 1 FROM charges WHERE apartment_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Το διαμέρισμα έχει πληρωμές στο ιστορικό του και δεν διαγράφεται'); END;
            CREATE TRIGGER trg_users_keep_payments BEFORE DELETE ON users
            WHEN EXISTS (SELECT 1 FROM charges WHERE user_id = OLD.id) OR EXISTS (SELECT 1 FROM payments WHERE user_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Ο πελάτης έχει πληρωμές στο ιστορικό του και δεν διαγράφεται'); END;
        )");
        // rows were reshaped: a new baseline generation for the integrity check, then this schema's triggers
        for (const char* t : kAuditedTables) {
            if (!v9ok || !TableExists(db, t)) continue;
            v9ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v9', "
                         "'Διαχωρισμός χρεώσεων και πληρωμών' FROM " + t + ";");
        }
        if (v9ok) {
            ensureAuditTriggers();
            logAction("migration", 9, "SCHEMA_V9", "", "{\"charges\": true, \"payments\": \"money\", \"allocations\": true}", "db");
            v9ok = executeQuery("PRAGMA user_version = 9;") && executeQuery("COMMIT;");
        }
        if (!v9ok) {
            std::string why = lastError_;
            executeQuery("ROLLBACK;");
            lastError_ = "Η αναβάθμιση της βάσης (v9) απέτυχε και αναιρέθηκε, τα δεδομένα δεν άλλαξαν: " + why;
            std::cerr << lastError_ << "\n";
        }
    }


    // --- Migration v10: attachments (files live next to the database, the rows are here and audited). ---
    if (UserVersion(db) < 10) {
        bool ok = executeQuery(R"(
            BEGIN;
            CREATE TABLE IF NOT EXISTS attachments (
                id             INTEGER PRIMARY KEY AUTOINCREMENT,
                entity         TEXT    NOT NULL CHECK (entity IN ('receipt','payment','charge','client','building','apartment')),
                entity_id      INTEGER NOT NULL,
                sha256         TEXT    NOT NULL CHECK (length(sha256) = 64),
                file_name      TEXT    NOT NULL,
                kind           TEXT    NOT NULL CHECK (kind IN ('image','video','pdf','other')),
                size_bytes     INTEGER NOT NULL CHECK (size_bytes >= 0),
                stored_path    TEXT    NOT NULL,
                note           TEXT,
                created_at     TEXT    NOT NULL DEFAULT (datetime('now')),
                removed_at     TEXT,
                removed_reason TEXT
            );
            CREATE INDEX IF NOT EXISTS idx_attachments_entity ON attachments(entity, entity_id);
            CREATE TRIGGER IF NOT EXISTS trg_attachments_no_delete BEFORE DELETE ON attachments
            BEGIN SELECT RAISE(ABORT, 'Τα συνημμένα δεν διαγράφονται - αφαιρέστε τα με αιτιολογία'); END;
            CREATE TRIGGER IF NOT EXISTS trg_attachments_fixed BEFORE UPDATE ON attachments
            WHEN NEW.entity IS NOT OLD.entity OR NEW.entity_id IS NOT OLD.entity_id OR NEW.sha256 IS NOT OLD.sha256
              OR NEW.file_name IS NOT OLD.file_name OR NEW.kind IS NOT OLD.kind OR NEW.size_bytes IS NOT OLD.size_bytes
              OR NEW.stored_path IS NOT OLD.stored_path OR NEW.created_at IS NOT OLD.created_at
              OR OLD.removed_at IS NOT NULL
              OR (NEW.removed_at IS NOT NULL AND (OLD.entity = 'receipt' OR TRIM(COALESCE(NEW.removed_reason,'')) = ''))
            BEGIN SELECT RAISE(ABORT, 'Το συνημμένο δεν αλλάζει (αφαίρεση μόνο με αιτιολογία, ποτέ από απόδειξη)'); END;
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 10; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v10) απέτυχε: " + why; }
    }

    // --- Migration v11: Κοινόχρηστα = a cost split across a collection of apartments. ---
    // joint_services: catalog (a services row + split kind). joint_ops: one charge of a cost to apartments;
    // joint_shares: every apartment/resident it considered, included with its amount or excluded with a
    // reason. The included shares' charges carry the op's batch_id and the share's apartment.
    // Ops and shares are a record of what was decided: never updated or deleted (fix the charges instead).
    if (UserVersion(db) < 11) {
        bool ok = executeQuery(R"(
            BEGIN;
            CREATE TABLE IF NOT EXISTS joint_services (
                id         INTEGER PRIMARY KEY AUTOINCREMENT,
                service_id INTEGER NOT NULL UNIQUE REFERENCES services(id),
                kind       TEXT    NOT NULL DEFAULT 'equal',
                active     INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0,1)),
                created_at TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE TABLE IF NOT EXISTS joint_ops (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                building_id INTEGER REFERENCES buildings(id),
                source_type TEXT    NOT NULL CHECK (source_type IN ('joint','service','package')),
                source_id   INTEGER NOT NULL,
                kind        TEXT    NOT NULL DEFAULT 'equal',
                label       TEXT    NOT NULL,
                total       REAL    NOT NULL CHECK (total > 0),
                op_date     TEXT    NOT NULL CHECK (op_date IS date(op_date)),
                params_json TEXT    NOT NULL DEFAULT '{}' CHECK (json_valid(params_json)),
                note        TEXT,
                batch_id    INTEGER NOT NULL UNIQUE REFERENCES payment_batches(id),
                created_at  TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE INDEX IF NOT EXISTS idx_joint_ops_building ON joint_ops(building_id, op_date);
            CREATE TABLE IF NOT EXISTS joint_shares (
                id             INTEGER PRIMARY KEY AUTOINCREMENT,
                op_id          INTEGER NOT NULL REFERENCES joint_ops(id),
                apartment_id   INTEGER NOT NULL REFERENCES apartments(id),
                user_id        INTEGER REFERENCES users(id),
                amount         REAL    NOT NULL DEFAULT 0,
                included       INTEGER NOT NULL CHECK (included IN (0,1)),
                exclude_reason TEXT,
                CHECK (included = 0 OR (amount > 0 AND user_id IS NOT NULL)),
                CHECK (included = 1 OR TRIM(COALESCE(exclude_reason,'')) <> '')
            );
            CREATE INDEX IF NOT EXISTS idx_joint_shares_op ON joint_shares(op_id);
            CREATE INDEX IF NOT EXISTS idx_joint_shares_apt ON joint_shares(apartment_id);
            CREATE TRIGGER IF NOT EXISTS trg_joint_ops_fixed BEFORE UPDATE ON joint_ops
            BEGIN SELECT RAISE(ABORT, 'Η κοινόχρηστη χρέωση δεν αλλάζει - διορθώστε τις χρεώσεις των ενοίκων'); END;
            CREATE TRIGGER IF NOT EXISTS trg_joint_ops_no_delete BEFORE DELETE ON joint_ops
            BEGIN SELECT RAISE(ABORT, 'Η κοινόχρηστη χρέωση δεν διαγράφεται'); END;
            CREATE TRIGGER IF NOT EXISTS trg_joint_shares_fixed BEFORE UPDATE ON joint_shares
            BEGIN SELECT RAISE(ABORT, 'Η κατανομή κοινοχρήστων δεν αλλάζει'); END;
            CREATE TRIGGER IF NOT EXISTS trg_joint_shares_no_delete BEFORE DELETE ON joint_shares
            BEGIN SELECT RAISE(ABORT, 'Η κατανομή κοινοχρήστων δεν διαγράφεται'); END;
        )");
        if (ok) {
            ensureAuditTriggers();
            // the old "joint" services (one service shared by several clients) join the catalog; their past
            // charges stay as they are
            ok = executeQuery(R"(
                INSERT OR IGNORE INTO joint_services (service_id, kind)
                SELECT s.id, CASE WHEN s.label LIKE '%ΠΕΤΡΕΛ%' OR s.label LIKE '%πετρελ%' THEN 'heating_oil' ELSE 'equal' END
                FROM services s WHERE (SELECT COUNT(*) FROM service_users su WHERE su.service_id = s.id) > 1;
                PRAGMA user_version = 11; COMMIT;)");
        }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v11) απέτυχε: " + why; }
    }

    // --- Migration v12: installment plans (δόσεις). One row per plan; its charges are the plan's batch. ---
    if (UserVersion(db) < 12) {
        bool ok = executeQuery(R"(
            BEGIN;
            CREATE TABLE IF NOT EXISTS payment_plans (
                id           INTEGER PRIMARY KEY AUTOINCREMENT,
                batch_id     INTEGER NOT NULL UNIQUE REFERENCES payment_batches(id),
                installments INTEGER NOT NULL CHECK (installments >= 2),
                every        TEXT    NOT NULL CHECK (every IN ('month','week')),
                receipt_mode TEXT    NOT NULL CHECK (receipt_mode IN ('end','each')),
                total        REAL    NOT NULL CHECK (total > 0),
                created_at   TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE TRIGGER IF NOT EXISTS trg_payment_plans_fixed BEFORE UPDATE ON payment_plans
            BEGIN SELECT RAISE(ABORT, 'Το πρόγραμμα δόσεων δεν αλλάζει - διορθώστε τις δόσεις'); END;
            CREATE TRIGGER IF NOT EXISTS trg_payment_plans_no_delete BEFORE DELETE ON payment_plans
            BEGIN SELECT RAISE(ABORT, 'Το πρόγραμμα δόσεων δεν διαγράφεται'); END;
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 12; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v12) απέτυχε: " + why; }
    }

    // --- Migration v13: offers (discounts) and which charges used them. ---
    if (UserVersion(db) < 13) {
        bool ok = executeQuery(R"(
            BEGIN;
            CREATE TABLE IF NOT EXISTS offers (
                id            INTEGER PRIMARY KEY AUTOINCREMENT,
                name          TEXT    NOT NULL CHECK (TRIM(name) <> ''),
                kind          TEXT    NOT NULL CHECK (kind IN ('percent','fixed')),
                value         REAL    NOT NULL CHECK (value > 0 AND (kind = 'fixed' OR value <= 100)),
                user_id       INTEGER REFERENCES users(id),
                target_type   TEXT    NOT NULL CHECK (target_type IN ('all','service','package')),
                target_id     INTEGER,
                valid_from    TEXT    NOT NULL CHECK (valid_from IS date(valid_from)),
                valid_to      TEXT    NOT NULL CHECK (valid_to IS date(valid_to) AND valid_to >= valid_from),
                status        TEXT    NOT NULL DEFAULT 'active' CHECK (status IN ('active','cancelled')),
                note          TEXT,
                cancel_reason TEXT,
                created_at    TEXT    NOT NULL DEFAULT (datetime('now')),
                CHECK (target_type = 'all' OR target_id IS NOT NULL),
                CHECK (status = 'active' OR TRIM(COALESCE(cancel_reason,'')) <> '')
            );
            CREATE TRIGGER IF NOT EXISTS trg_offers_no_delete BEFORE DELETE ON offers
            BEGIN SELECT RAISE(ABORT, 'Οι προσφορές δεν διαγράφονται - ακυρώνονται με αιτιολογία'); END;
            CREATE TRIGGER IF NOT EXISTS trg_offers_cancelled_fixed BEFORE UPDATE ON offers WHEN OLD.status = 'cancelled'
            BEGIN SELECT RAISE(ABORT, 'Η προσφορά έχει ακυρωθεί και δεν αλλάζει'); END;
            CREATE TABLE IF NOT EXISTS offer_uses (
                id         INTEGER PRIMARY KEY AUTOINCREMENT,
                offer_id   INTEGER NOT NULL REFERENCES offers(id),
                charge_id  INTEGER NOT NULL,
                list_price REAL    NOT NULL CHECK (list_price >= 0),
                discount   REAL    NOT NULL CHECK (discount > 0 AND discount <= list_price),
                created_at TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE INDEX IF NOT EXISTS idx_offer_uses_offer ON offer_uses(offer_id);
            CREATE INDEX IF NOT EXISTS idx_offer_uses_charge ON offer_uses(charge_id);
            CREATE TRIGGER IF NOT EXISTS trg_offer_uses_fixed BEFORE UPDATE ON offer_uses
            BEGIN SELECT RAISE(ABORT, 'Η χρήση προσφοράς δεν αλλάζει'); END;
            CREATE TRIGGER IF NOT EXISTS trg_offer_uses_no_delete BEFORE DELETE ON offer_uses
            BEGIN SELECT RAISE(ABORT, 'Η χρήση προσφοράς δεν διαγράφεται'); END;
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 13; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v13) απέτυχε: " + why; }
    }

    // --- Migration v14: packages are never deleted or rewritten, so history keeps what was once offered. ---
    //  * master_services.active = 0 retires a package (hidden from lists and pickers, still readable).
    //  * master_service_components.removed_at marks a service taken out of a package (kept, not deleted).
    if (UserVersion(db) < 14) {
        bool ok = executeQuery("BEGIN;") &&
                  executeQuery("ALTER TABLE master_services ADD COLUMN active INTEGER NOT NULL DEFAULT 1;") &&
                  executeQuery("ALTER TABLE master_services ADD COLUMN retired_at TEXT;") &&
                  executeQuery("ALTER TABLE master_service_components ADD COLUMN removed_at TEXT;");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 14; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v14) απέτυχε: " + why; }
    }

    // --- Migration v15 (additions only): what a service costs US by default, and the partners (people who do jobs).
    // New tables, so nothing existing changes shape. A charge's own cost is a paid-out line, not a column. ---
    if (UserVersion(db) < 15) {
        bool ok = executeQuery(R"(
            BEGIN;
            CREATE TABLE IF NOT EXISTS service_costs (
                service_id INTEGER PRIMARY KEY REFERENCES services(id),
                cost       REAL NOT NULL CHECK (cost >= 0)
            );
            CREATE TABLE IF NOT EXISTS partners (
                id         INTEGER PRIMARY KEY AUTOINCREMENT,
                name       TEXT NOT NULL CHECK (TRIM(name) <> ''),
                trade      TEXT,
                phone      TEXT,
                email      TEXT,
                afm        TEXT,
                notes      TEXT,
                active     INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0,1)),
                created_at TEXT NOT NULL DEFAULT (datetime('now'))
            );
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 15; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v15) απέτυχε: " + why; }
    }

    // --- Migration v16 (additions only): which business partner a paid-out (cost) line was paid to. ---
    if (UserVersion(db) < 16) {
        bool ok = executeQuery(R"(
            BEGIN;
            CREATE TABLE IF NOT EXISTS partner_costs (
                charge_id  INTEGER PRIMARY KEY REFERENCES charges(id),
                partner_id INTEGER NOT NULL REFERENCES partners(id)
            );
            CREATE INDEX IF NOT EXISTS idx_partner_costs_partner ON partner_costs(partner_id);
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 16; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v16) απέτυχε: " + why; }
    }

    // --- Migration v17 (additions only): when a client was deleted (the client row itself stays: the books reference it). ---
    if (UserVersion(db) < 17) {
        bool ok = executeQuery(R"(
            BEGIN;
            CREATE TABLE IF NOT EXISTS user_deletions (
                user_id    INTEGER PRIMARY KEY REFERENCES users(id),
                deleted_at TEXT NOT NULL DEFAULT (datetime('now')),
                note       TEXT
            );
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 17; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v17) απέτυχε: " + why; }
    }

    // --- Migration v18 (additions only): the archive of deleted things (hidden rows and snapshots of removed ones). ---
    if (UserVersion(db) < 18) {
        bool ok = executeQuery(R"(
            BEGIN;
            CREATE TABLE IF NOT EXISTS record_deletions (
                id            INTEGER PRIMARY KEY AUTOINCREMENT,
                entity        TEXT    NOT NULL,
                record_id     INTEGER NOT NULL,
                label         TEXT,
                deleted_at    TEXT    NOT NULL DEFAULT (datetime('now')),
                hidden        INTEGER NOT NULL DEFAULT 0 CHECK (hidden IN (0,1)),
                restored_at   TEXT,
                snapshot_json TEXT
            );
            CREATE INDEX IF NOT EXISTS idx_record_deletions_rec ON record_deletions(entity, record_id);
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 18; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v18) απέτυχε: " + why; }
    }

    // --- Migration v19: one list of clients of three kinds. A building is a client like any other (its phone and
    // email are the διαχειριστής's): one client row per building, created with it and following its address and ΑΦΜ.
    // Every client may have an email and an ΑΦΜ. ---
    if (UserVersion(db) < 19) {
        bool ok = executeQuery("BEGIN;") &&
                  executeQuery("ALTER TABLE users ADD COLUMN kind TEXT NOT NULL DEFAULT 'person' CHECK (kind IN ('person','building','business'));") &&
                  executeQuery("ALTER TABLE users ADD COLUMN email TEXT;") &&
                  executeQuery("ALTER TABLE users ADD COLUMN afm TEXT;") &&
                  executeQuery("ALTER TABLE users ADD COLUMN client_building_id INTEGER REFERENCES buildings(id);") &&
                  executeQuery(R"(
            CREATE UNIQUE INDEX IF NOT EXISTS idx_users_client_building ON users(client_building_id) WHERE client_building_id IS NOT NULL;
            INSERT INTO users (full_name, kind, afm, client_building_id)
                SELECT address, 'building', afm, id FROM buildings b
                WHERE NOT EXISTS (SELECT 1 FROM users u WHERE u.client_building_id = b.id);
            CREATE TRIGGER IF NOT EXISTS trg_buildings_client_new AFTER INSERT ON buildings
            BEGIN INSERT INTO users (full_name, kind, afm, client_building_id) VALUES (NEW.address, 'building', NEW.afm, NEW.id); END;
            CREATE TRIGGER IF NOT EXISTS trg_buildings_client_edit AFTER UPDATE OF address, afm ON buildings
            BEGIN UPDATE users SET full_name = NEW.address, afm = NEW.afm WHERE client_building_id = NEW.id; END;
        )");
        // rows were reshaped (new columns): a new baseline generation for the integrity check
        for (const char* t : kAuditedTables) {
            if (!ok || !TableExists(db, t)) continue;
            ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v19', "
                         "'Πελάτες τριών ειδών: ιδιώτες, πολυκατοικίες, επιχειρήσεις' FROM " + t + ";");
        }
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 19; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v19) απέτυχε: " + why; }
    }

    // --- Migration v20 (additions only): the buildings we manage as their διαχειριστής. Only these have κοινόχρηστα
    // (costs split into the apartments) and a building fund; every other building is just a client. A building that
    // already had joint charges is under management from the start. ---
    if (UserVersion(db) < 20) {
        bool ok = executeQuery(R"(
            BEGIN;
            CREATE TABLE IF NOT EXISTS managed_buildings (
                building_id INTEGER PRIMARY KEY REFERENCES buildings(id),
                active      INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0,1)),
                started_at  TEXT    NOT NULL DEFAULT (datetime('now')),
                ended_at    TEXT,
                note        TEXT
            );
        )");
        if (ok) {
            ensureAuditTriggers();          // first, so the rows below are recorded like any other
            ok = executeQuery("INSERT OR IGNORE INTO managed_buildings (building_id) SELECT DISTINCT building_id FROM joint_ops "
                              "WHERE building_id IS NOT NULL AND building_id IN (SELECT id FROM buildings);") &&
                 executeQuery("PRAGMA user_version = 20; COMMIT;");
        }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v20) απέτυχε: " + why; }
    }

    // --- Migration v21 (additions only): the building fund (ταμείο πολυκατοικίας) of the buildings we manage, as a
    // ledger that is only ever added to. In: residents' money on the building's κοινόχρηστα (contributions, charges
    // for jobs) - each with its payment and receipt. Out: what the building's κοινόχρηστα cost when it is paid, other
    // expenses paid from the fund, and our own bills to the building paid from it. The database writes the moves of
    // money on κοινόχρηστα itself (allocation triggers), so nothing can be missed; a removed or changed allocation
    // leaves a correcting move, never an edited one. Balance = in - out. It may go negative. ---
    if (UserVersion(db) < 21) {
        bool ok = executeQuery(R"(
            BEGIN;
            CREATE TABLE IF NOT EXISTS fund_moves (
                id            INTEGER PRIMARY KEY AUTOINCREMENT,
                building_id   INTEGER NOT NULL REFERENCES buildings(id),
                move_date     TEXT    NOT NULL CHECK (move_date IS date(move_date)),
                direction     TEXT    NOT NULL CHECK (direction IN ('in','out')),
                amount        REAL    NOT NULL CHECK (amount > 0),
                kind          TEXT    NOT NULL CHECK (kind IN ('contribution','collection','expense','our_bill','opening','correction')),
                description   TEXT,
                user_id       INTEGER REFERENCES users(id),
                apartment_id  INTEGER,
                partner_id    INTEGER REFERENCES partners(id),
                payee         TEXT,
                payment_id    INTEGER REFERENCES payments(id),
                charge_id     INTEGER REFERENCES charges(id),
                joint_op_id   INTEGER REFERENCES joint_ops(id),
                allocation_id INTEGER,
                created_at    TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE INDEX IF NOT EXISTS idx_fund_moves_building ON fund_moves(building_id, move_date, id);
            CREATE INDEX IF NOT EXISTS idx_fund_moves_alloc ON fund_moves(allocation_id);
            CREATE TRIGGER IF NOT EXISTS trg_fund_moves_no_update BEFORE UPDATE ON fund_moves
            BEGIN SELECT RAISE(ABORT, 'Οι κινήσεις ταμείου δεν αλλάζουν - καταχωρίστε διόρθωση'); END;
            CREATE TRIGGER IF NOT EXISTS trg_fund_moves_no_delete BEFORE DELETE ON fund_moves
            BEGIN SELECT RAISE(ABORT, 'Οι κινήσεις ταμείου δεν διαγράφονται - καταχωρίστε διόρθωση'); END;
        )");
        if (ok) {
            ensureAuditTriggers();
            // what already happened: residents' money on κοινόχρηστα in, their costs paid out
            ok = executeQuery(R"(
                INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, user_id, apartment_id, payment_id, charge_id, joint_op_id, allocation_id)
                SELECT o.building_id, COALESCE(m.pay_date, date('now','localtime')), 'in', a.amount,
                       CASE WHEN o.kind = 'contribution' THEN 'contribution' ELSE 'collection' END, o.label, c.user_id, c.apartment_id, a.payment_id, a.charge_id, o.id, a.id
                FROM allocations a JOIN charges c ON c.id = a.charge_id JOIN joint_ops o ON o.batch_id = c.batch_id
                LEFT JOIN payments m ON m.id = a.payment_id
                WHERE c.direction = 'in' AND o.building_id IN (SELECT id FROM buildings) ORDER BY a.id;
                INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, partner_id, payment_id, charge_id, joint_op_id, allocation_id)
                SELECT o.building_id, COALESCE(m.pay_date, date('now','localtime')), 'out', a.amount, 'expense', o.label,
                       (SELECT partner_id FROM partner_costs WHERE charge_id = c.id), a.payment_id, a.charge_id, o.id, a.id
                FROM allocations a JOIN charges c ON c.id = a.charge_id
                JOIN joint_ops o ON CAST(json_extract(o.params_json, '$.cost_batch') AS INTEGER) = c.batch_id
                LEFT JOIN payments m ON m.id = a.payment_id
                WHERE c.direction = 'out' AND o.building_id IN (SELECT id FROM buildings) ORDER BY a.id;
            )") && executeQuery(R"(
                CREATE TRIGGER IF NOT EXISTS trg_fund_collect AFTER INSERT ON allocations
                WHEN EXISTS (SELECT 1 FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id
                             WHERE c.id = NEW.charge_id AND c.direction = 'in' AND o.building_id IN (SELECT id FROM buildings))
                BEGIN
                    INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, user_id, apartment_id, payment_id, charge_id, joint_op_id, allocation_id)
                    SELECT o.building_id, COALESCE((SELECT pay_date FROM payments WHERE id = NEW.payment_id), date('now','localtime')), 'in', NEW.amount,
                           CASE WHEN o.kind = 'contribution' THEN 'contribution' ELSE 'collection' END, o.label, c.user_id, c.apartment_id,
                           NEW.payment_id, NEW.charge_id, o.id, NEW.id
                    FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE c.id = NEW.charge_id;
                END;
                CREATE TRIGGER IF NOT EXISTS trg_fund_cost_paid AFTER INSERT ON allocations
                WHEN EXISTS (SELECT 1 FROM charges c JOIN joint_ops o ON CAST(json_extract(o.params_json, '$.cost_batch') AS INTEGER) = c.batch_id
                             WHERE c.id = NEW.charge_id AND c.direction = 'out' AND o.building_id IN (SELECT id FROM buildings))
                BEGIN
                    INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, partner_id, payment_id, charge_id, joint_op_id, allocation_id)
                    SELECT o.building_id, COALESCE((SELECT pay_date FROM payments WHERE id = NEW.payment_id), date('now','localtime')), 'out', NEW.amount, 'expense', o.label,
                           (SELECT partner_id FROM partner_costs WHERE charge_id = c.id), NEW.payment_id, NEW.charge_id, o.id, NEW.id
                    FROM charges c JOIN joint_ops o ON CAST(json_extract(o.params_json, '$.cost_batch') AS INTEGER) = c.batch_id WHERE c.id = NEW.charge_id;
                END;
                -- an allocation taken back or made smaller: the fund gets the opposite move (the original stays)
                CREATE TRIGGER IF NOT EXISTS trg_fund_alloc_removed AFTER DELETE ON allocations
                WHEN EXISTS (SELECT 1 FROM fund_moves WHERE allocation_id = OLD.id)
                BEGIN
                    INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, user_id, apartment_id, partner_id, payment_id, charge_id, joint_op_id)
                    SELECT building_id, date('now','localtime'), CASE direction WHEN 'in' THEN 'out' ELSE 'in' END, OLD.amount, 'correction',
                           'Αναίρεση: ' || COALESCE(description, ''), user_id, apartment_id, partner_id, payment_id, charge_id, joint_op_id
                    FROM fund_moves WHERE allocation_id = OLD.id ORDER BY id LIMIT 1;
                END;
                CREATE TRIGGER IF NOT EXISTS trg_fund_alloc_changed AFTER UPDATE OF amount ON allocations
                WHEN NEW.amount <> OLD.amount AND EXISTS (SELECT 1 FROM fund_moves WHERE allocation_id = OLD.id)
                BEGIN
                    INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, user_id, apartment_id, partner_id, payment_id, charge_id, joint_op_id)
                    SELECT building_id, date('now','localtime'),
                           CASE WHEN NEW.amount > OLD.amount THEN direction WHEN direction = 'in' THEN 'out' ELSE 'in' END,
                           ABS(NEW.amount - OLD.amount), 'correction', 'Διόρθωση ποσού: ' || COALESCE(description, ''),
                           user_id, apartment_id, partner_id, payment_id, charge_id, joint_op_id
                    FROM fund_moves WHERE allocation_id = OLD.id ORDER BY id LIMIT 1;
                END;
            )") && executeQuery("PRAGMA user_version = 21; COMMIT;");
        }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v21) απέτυχε: " + why; }
    }

    // --- Migration v22: a free comment on every fund move (what we did and why), next to its reason. ---
    if (UserVersion(db) < 22) {
        bool ok = executeQuery("BEGIN;") && executeQuery("ALTER TABLE fund_moves ADD COLUMN note TEXT;");
        if (ok) ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT 'fund_moves', rowid, 'BASELINE', NULL, ") + JsonRowExpr(db, "fund_moves", "") + ", 'db', 'migration v22', "
                         "'Σχόλιο στις κινήσεις ταμείου' FROM fund_moves;");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 22; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v22) απέτυχε: " + why; }
    }

    // --- Migration v23: residents are not clients. A resident is a stay in an apartment of a building we manage:
    // name, phone, email, from when to when; coming back is a new stay. His shares, payments and receipts hang on an
    // accounting record (users.resident = 1) that is never listed, searched or rated as a client. Everybody who lived
    // in an apartment becomes a resident; somebody who ALSO has his own services charged stays a client, and gets a
    // separate accounting record as a resident (his past κοινόχρηστα stay where they were). ---
    if (UserVersion(db) < 23) {
        bool ok = executeQuery("BEGIN;") &&
                  executeQuery("ALTER TABLE users ADD COLUMN resident INTEGER NOT NULL DEFAULT 0;") &&
                  executeQuery(R"(
            CREATE TABLE IF NOT EXISTS residents (
                id           INTEGER PRIMARY KEY AUTOINCREMENT,
                user_id      INTEGER NOT NULL REFERENCES users(id),
                apartment_id INTEGER NOT NULL REFERENCES apartments(id),
                full_name    TEXT    NOT NULL CHECK (TRIM(full_name) <> ''),
                phone        TEXT,
                email        TEXT,
                start_date   TEXT    NOT NULL CHECK (start_date IS date(start_date)),
                end_date     TEXT    CHECK (end_date IS NULL OR end_date IS date(end_date)),
                note         TEXT,
                created_at   TEXT    NOT NULL DEFAULT (datetime('now')),
                CHECK (end_date IS NULL OR end_date >= start_date)
            );
            CREATE INDEX IF NOT EXISTS idx_residents_apartment ON residents(apartment_id);
            CREATE INDEX IF NOT EXISTS idx_residents_user ON residents(user_id);
            CREATE TRIGGER IF NOT EXISTS trg_residents_no_delete BEFORE DELETE ON residents
            BEGIN SELECT RAISE(ABORT, 'Οι ένοικοι δεν διαγράφονται - καταχωρίστε την αποχώρηση'); END;
        )");
        if (ok) {
            ensureAuditTriggers();
            for (const char* t : kAuditedTables) {          // rows were reshaped: a new baseline generation
                if (!ok || !TableExists(db, t)) continue;
                ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                             "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v23', "
                             "'Ένοικοι χωριστά από τους πελάτες' FROM " + t + ";");
            }
        }
        if (ok) {
            struct Cand { int id; std::string name, phone, email; int apt; std::string created; bool own; };
            std::vector<Cand> cands;
            sqlite3_stmt* st = nullptr;
            sqlite3_prepare_v2(db,
                "SELECT u.id, u.full_name, COALESCE(u.phone,''), COALESCE(u.email,''), COALESCE(u.apartment_id,-1), COALESCE(date(u.created_at),date('now','localtime')), "
                "  EXISTS (SELECT 1 FROM charges c WHERE c.user_id = u.id AND c.direction = 'in' "
                "          AND (c.batch_id IS NULL OR c.batch_id NOT IN (SELECT batch_id FROM joint_ops WHERE batch_id IS NOT NULL))) "
                "FROM users u WHERE COALESCE(u.kind,'person') = 'person' AND u.client_building_id IS NULL AND ("
                "  u.apartment_id IS NOT NULL OR EXISTS (SELECT 1 FROM residencies r WHERE r.user_id = u.id) "
                "  OR EXISTS (SELECT 1 FROM joint_shares s WHERE s.user_id = u.id)) ORDER BY u.id", -1, &st, nullptr);
            while (sqlite3_step(st) == SQLITE_ROW)
                cands.push_back({sqlite3_column_int(st, 0), ColText(st, 1), ColText(st, 2), ColText(st, 3), sqlite3_column_int(st, 4), ColText(st, 5), sqlite3_column_int(st, 6) != 0});
            sqlite3_finalize(st);
            auto q = [](const std::string& s) { std::string o = "'"; for (char c : s) { if (c == '\'') o += "''"; else o += c; } return o + "'"; };
            for (auto& c : cands) {
                if (!ok) break;
                std::string uid = std::to_string(c.id), shadow = uid;
                if (c.own) {        // a client too: the resident gets his own accounting record, the client stops "living" anywhere
                    ok = executeQuery("INSERT INTO users (full_name, phone, email, kind, resident, apartment_id) VALUES (" + q(c.name) + "," + q(c.phone) + "," + q(c.email) +
                                      ",'person',1," + (c.apt > 0 ? std::to_string(c.apt) : std::string("NULL")) + ");");
                    shadow = std::to_string(sqlite3_last_insert_rowid(db));
                    ok = ok && executeQuery("UPDATE users SET apartment_id = NULL WHERE id = " + uid + ";");
                } else ok = executeQuery("UPDATE users SET resident = 1 WHERE id = " + uid + ";");
                // his stays: from the residency history, or one open stay where he lives now
                std::vector<std::tuple<int, std::string, std::string>> stays;
                sqlite3_prepare_v2(db, "SELECT apartment_id, from_date, COALESCE(to_date,'') FROM residencies WHERE user_id = ? AND apartment_id IN (SELECT id FROM apartments) ORDER BY from_date, id", -1, &st, nullptr);
                sqlite3_bind_int(st, 1, c.id);
                while (sqlite3_step(st) == SQLITE_ROW) stays.emplace_back(sqlite3_column_int(st, 0), ColText(st, 1), ColText(st, 2));
                sqlite3_finalize(st);
                if (stays.empty() && c.apt > 0) stays.emplace_back(c.apt, c.created, "");
                for (auto& [apt, from, to] : stays) {
                    if (!ok) break;
                    std::string f = from.size() == 10 ? from : c.created, t = to;
                    if (!t.empty() && t < f) t = f;
                    ok = executeQuery("INSERT INTO residents (user_id, apartment_id, full_name, phone, email, start_date, end_date) VALUES (" + shadow + "," + std::to_string(apt) + "," +
                                      q(c.name) + "," + q(c.phone) + "," + q(c.email) + "," + q(f) + "," + (t.empty() ? std::string("NULL") : q(t)) + ");");
                }
            }
        }
        if (ok) ok = executeQuery("PRAGMA user_version = 23; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v23) απέτυχε: " + why; }
    }

    // --- Migration v24:
    //  * residents.legacy_user_id: somebody who was a client AND a resident before v23 kept his old κοινόχρηστα on his
    //    client record (receipted money is never moved between people); the stay points to it, so the resident's views
    //    show his whole history and what he still owes.
    //  * residents.exit_owed: what he still owed the day he left (former residents who owe are their own case).
    //  * management fees (joint_ops.kind = 'fee'): our pay for managing the building, split over the residents. It is
    //    OUR income, never the building's money: the fund ignores it. ---
    if (UserVersion(db) < 24) {
        bool ok = executeQuery("BEGIN;") &&
                  executeQuery("ALTER TABLE residents ADD COLUMN legacy_user_id INTEGER REFERENCES users(id);") &&
                  executeQuery("ALTER TABLE residents ADD COLUMN exit_owed REAL;") &&
                  executeQuery(R"(
            DROP TRIGGER IF EXISTS trg_fund_collect;
            CREATE TRIGGER trg_fund_collect AFTER INSERT ON allocations
            WHEN EXISTS (SELECT 1 FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id
                         WHERE c.id = NEW.charge_id AND c.direction = 'in' AND o.kind <> 'fee' AND o.building_id IN (SELECT id FROM buildings))
            BEGIN
                INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, user_id, apartment_id, payment_id, charge_id, joint_op_id, allocation_id)
                SELECT o.building_id, COALESCE((SELECT pay_date FROM payments WHERE id = NEW.payment_id), date('now','localtime')), 'in', NEW.amount,
                       CASE WHEN o.kind = 'contribution' THEN 'contribution' ELSE 'collection' END, o.label, c.user_id, c.apartment_id,
                       NEW.payment_id, NEW.charge_id, o.id, NEW.id
                FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE c.id = NEW.charge_id;
            END;
        )");
        if (ok) {
            ensureAuditTriggers();
            ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT 'residents', rowid, 'BASELINE', NULL, ") + JsonRowExpr(db, "residents", "") + ", 'db', 'migration v24', "
                         "'Σύνδεση με παλιό λογαριασμό, οφειλή αποχώρησης' FROM residents;");
        }
        if (ok) ok = executeQuery(R"(
            UPDATE residents SET legacy_user_id = (
                SELECT rs.user_id FROM residencies rs JOIN users u ON u.id = rs.user_id
                WHERE COALESCE(u.resident,0) = 0 AND rs.user_id <> residents.user_id AND rs.apartment_id = residents.apartment_id
                  AND u.full_name = residents.full_name ORDER BY rs.from_date LIMIT 1)
            WHERE legacy_user_id IS NULL;
        )") && executeQuery("PRAGMA user_version = 24; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v24) απέτυχε: " + why; }
    }

    // --- v25: an expense of a building's fund is shared among its residents for INFORMATION only (whose part it was):
    // it never makes anybody owe. Only fundings (and our fees) are charged. Rows are never changed or removed. ---
    if (UserVersion(db) < 25) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TABLE IF NOT EXISTS expense_shares (
                id           INTEGER PRIMARY KEY AUTOINCREMENT,
                move_id      INTEGER NOT NULL REFERENCES fund_moves(id),
                apartment_id INTEGER NOT NULL REFERENCES apartments(id),
                user_id      INTEGER NOT NULL REFERENCES users(id),
                amount       REAL    NOT NULL CHECK (amount > 0),
                created_at   TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE INDEX IF NOT EXISTS idx_expense_shares_move ON expense_shares(move_id);
            CREATE INDEX IF NOT EXISTS idx_expense_shares_user ON expense_shares(user_id);
            CREATE TRIGGER IF NOT EXISTS trg_expense_shares_fixed BEFORE UPDATE ON expense_shares
            BEGIN SELECT RAISE(ABORT, 'Ο επιμερισμός εξόδου δεν αλλάζει'); END;
            CREATE TRIGGER IF NOT EXISTS trg_expense_shares_no_delete BEFORE DELETE ON expense_shares
            BEGIN SELECT RAISE(ABORT, 'Ο επιμερισμός εξόδου δεν διαγράφεται'); END;
        )");
        if (ok) ensureAuditTriggers();
        ok = ok && executeQuery("PRAGMA user_version = 25; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v25) απέτυχε: " + why; }
    }

    // --- v26: a client's own number (ΚΩΔ, editable; id stays the database's), extra details and a building's manager.
    // Existing clients start with their old number as their code. ---
    if (UserVersion(db) < 26) {
        bool ok = executeQuery("BEGIN;") &&
                  executeQuery("ALTER TABLE users ADD COLUMN code TEXT;") &&
                  executeQuery("ALTER TABLE users ADD COLUMN extra_json TEXT;") &&
                  executeQuery("ALTER TABLE users ADD COLUMN manager_name TEXT;");
        ok = ok && executeQuery("UPDATE users SET code = CAST(id AS TEXT) WHERE COALESCE(resident, 0) = 0;");
        if (ok) {
            ensureAuditTriggers();
            ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT 'users', rowid, 'BASELINE', NULL, ") + JsonRowExpr(db, "users", "") + ", 'db', 'migration v26', "
                         "'Κωδικός πελάτη, επιπλέον στοιχεία, διαχειριστής' FROM users;") &&
                 executeQuery("PRAGMA user_version = 26; COMMIT;");
        }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v26) απέτυχε: " + why; }
    }

    // --- v27: Συμβάσεις. A contract keeps its own copy of the services; its installments are charges that point to it,
    // and payments and receipts reach it through those charges. Contracts are never removed or rewritten. ---
    if (UserVersion(db) < 27) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TABLE IF NOT EXISTS contracts (
                id           INTEGER PRIMARY KEY AUTOINCREMENT,
                user_id      INTEGER NOT NULL REFERENCES users(id),
                source_type  TEXT    NOT NULL CHECK (source_type IN ('service','package')),
                source_id    INTEGER NOT NULL,
                label        TEXT    NOT NULL,
                start_date   TEXT    NOT NULL,
                end_date     TEXT    NOT NULL,
                total        REAL    NOT NULL CHECK (total > 0),
                cost         REAL    NOT NULL DEFAULT 0,
                installments INTEGER NOT NULL CHECK (installments >= 1),
                partner_id   INTEGER,
                notes        TEXT,
                created_at   TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE TABLE IF NOT EXISTS contract_items (
                id           INTEGER PRIMARY KEY AUTOINCREMENT,
                contract_id  INTEGER NOT NULL REFERENCES contracts(id),
                service_id   INTEGER NOT NULL,
                label        TEXT    NOT NULL,
                amount       REAL    NOT NULL,
                cost         REAL    NOT NULL DEFAULT 0
            );
            CREATE INDEX IF NOT EXISTS idx_contracts_user ON contracts(user_id);
            CREATE INDEX IF NOT EXISTS idx_contract_items ON contract_items(contract_id);
            ALTER TABLE charges ADD COLUMN contract_id INTEGER REFERENCES contracts(id);
            CREATE INDEX IF NOT EXISTS idx_charges_contract ON charges(contract_id);
            CREATE TRIGGER IF NOT EXISTS trg_contracts_fixed BEFORE UPDATE ON contracts
            BEGIN SELECT RAISE(ABORT, 'Η σύμβαση δεν αλλάζει'); END;
            CREATE TRIGGER IF NOT EXISTS trg_contracts_no_delete BEFORE DELETE ON contracts
            BEGIN SELECT RAISE(ABORT, 'Η σύμβαση δεν διαγράφεται'); END;
            CREATE TRIGGER IF NOT EXISTS trg_contract_items_fixed BEFORE UPDATE ON contract_items
            BEGIN SELECT RAISE(ABORT, 'Οι υπηρεσίες της σύμβασης δεν αλλάζουν'); END;
            CREATE TRIGGER IF NOT EXISTS trg_contract_items_no_delete BEFORE DELETE ON contract_items
            BEGIN SELECT RAISE(ABORT, 'Οι υπηρεσίες της σύμβασης δεν διαγράφονται'); END;
        )");
        if (ok) {
            ensureAuditTriggers();
            ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT 'charges', rowid, 'BASELINE', NULL, ") + JsonRowExpr(db, "charges", "") + ", 'db', 'migration v27', "
                         "'Σύνδεση χρεώσεων με συμβάσεις' FROM charges;") &&
                 executeQuery("PRAGMA user_version = 27; COMMIT;");
        }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v27) απέτυχε: " + why; }
    }

    // --- v28: a building's monthly expenses (joint_ops.kind = 'monthly'). While a bill is open its collections stay out of the
    // fund; once it is resolved, a resident's late payment goes back into the fund (the Αποθεματικό) that covered it. ---
    if (UserVersion(db) < 28) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TABLE IF NOT EXISTS monthly_bills (
                id            INTEGER PRIMARY KEY AUTOINCREMENT,
                building_id   INTEGER NOT NULL REFERENCES buildings(id),
                ym            TEXT    NOT NULL,
                op_id         INTEGER NOT NULL UNIQUE REFERENCES joint_ops(id),
                total         REAL    NOT NULL CHECK (total > 0),
                status        TEXT    NOT NULL DEFAULT 'open' CHECK (status IN ('open','resolved')),
                resolved_date TEXT,
                covered       REAL    NOT NULL DEFAULT 0,
                note          TEXT,
                created_at    TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE TABLE IF NOT EXISTS monthly_bill_reasons (
                id      INTEGER PRIMARY KEY AUTOINCREMENT,
                bill_id INTEGER NOT NULL REFERENCES monthly_bills(id),
                reason  TEXT    NOT NULL,
                amount  REAL    NOT NULL
            );
            CREATE INDEX IF NOT EXISTS idx_monthly_bills ON monthly_bills(building_id, ym);
            CREATE INDEX IF NOT EXISTS idx_monthly_bill_reasons ON monthly_bill_reasons(bill_id);
            CREATE TRIGGER IF NOT EXISTS trg_monthly_bills_no_delete BEFORE DELETE ON monthly_bills
            BEGIN SELECT RAISE(ABORT, 'Τα μηνιαία έξοδα δεν διαγράφονται'); END;
            CREATE TRIGGER IF NOT EXISTS trg_monthly_bill_reasons_fixed BEFORE UPDATE ON monthly_bill_reasons
            BEGIN SELECT RAISE(ABORT, 'Η ανάλυση εξόδων δεν αλλάζει'); END;
            CREATE TRIGGER IF NOT EXISTS trg_monthly_bill_reasons_no_delete BEFORE DELETE ON monthly_bill_reasons
            BEGIN SELECT RAISE(ABORT, 'Η ανάλυση εξόδων δεν διαγράφεται'); END;
            DROP TRIGGER IF EXISTS trg_fund_collect;
            CREATE TRIGGER trg_fund_collect AFTER INSERT ON allocations
            WHEN EXISTS (SELECT 1 FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id
                         WHERE c.id = NEW.charge_id AND c.direction = 'in' AND o.kind <> 'fee' AND o.building_id IN (SELECT id FROM buildings)
                           AND (o.kind <> 'monthly' OR EXISTS (SELECT 1 FROM monthly_bills mb WHERE mb.op_id = o.id AND mb.status = 'resolved')))
            BEGIN
                INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, user_id, apartment_id, payment_id, charge_id, joint_op_id, allocation_id)
                SELECT o.building_id, COALESCE((SELECT pay_date FROM payments WHERE id = NEW.payment_id), date('now','localtime')), 'in', NEW.amount,
                       CASE o.kind WHEN 'contribution' THEN 'contribution' WHEN 'monthly' THEN 'correction' ELSE 'collection' END,
                       CASE o.kind WHEN 'monthly' THEN 'Επιστροφή στο αποθεματικό: ' || o.label ELSE o.label END, c.user_id, c.apartment_id,
                       NEW.payment_id, NEW.charge_id, CASE o.kind WHEN 'monthly' THEN NULL ELSE o.id END, NEW.id
                FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE c.id = NEW.charge_id;
            END;
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 28; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v28) απέτυχε: " + why; }
    }

    // --- v29: a resident paying back what the deposit covered says so in the deposit's moves, with the cost it belonged to. ---
    if (UserVersion(db) < 29) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            DROP TRIGGER IF EXISTS trg_fund_collect;
            CREATE TRIGGER trg_fund_collect AFTER INSERT ON allocations
            WHEN EXISTS (SELECT 1 FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id
                         WHERE c.id = NEW.charge_id AND c.direction = 'in' AND o.kind <> 'fee' AND o.building_id IN (SELECT id FROM buildings)
                           AND (o.kind <> 'monthly' OR EXISTS (SELECT 1 FROM monthly_bills mb WHERE mb.op_id = o.id AND mb.status = 'resolved')))
            BEGIN
                INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, user_id, apartment_id, payment_id, charge_id, joint_op_id, allocation_id)
                SELECT o.building_id, COALESCE((SELECT pay_date FROM payments WHERE id = NEW.payment_id), date('now','localtime')), 'in', NEW.amount,
                       CASE o.kind WHEN 'contribution' THEN 'contribution' WHEN 'monthly' THEN 'correction' ELSE 'collection' END,
                       CASE o.kind WHEN 'monthly' THEN 'Από οφειλή: ' || o.label || ' (συνολικό κόστος ' || printf('%.2f', o.total) || ' €, το κάλυψε το αποθεματικό)' ELSE o.label END, c.user_id, c.apartment_id,
                       NEW.payment_id, NEW.charge_id, CASE o.kind WHEN 'monthly' THEN NULL ELSE o.id END, NEW.id
                FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE c.id = NEW.charge_id;
            END;
        )") && executeQuery("PRAGMA user_version = 29; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v29) απέτυχε: " + why; }
    }

    // --- v30: the level a building's Αποθεματικό should stay above. ---
    if (UserVersion(db) < 30) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TABLE IF NOT EXISTS deposit_limits (
                building_id INTEGER PRIMARY KEY REFERENCES buildings(id),
                min_amount  REAL NOT NULL CHECK (min_amount >= 0)
            );
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 30; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v30) απέτυχε: " + why; }
    }

    // --- v31: a logged monthly cost can be taken back while nothing was collected; a contract can be ended. ---
    if (UserVersion(db) < 31) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            DROP TRIGGER IF EXISTS trg_monthly_bills_no_delete;
            DROP TRIGGER IF EXISTS trg_monthly_bill_reasons_no_delete;
            DROP TRIGGER IF EXISTS trg_joint_ops_no_delete;
            CREATE TRIGGER trg_joint_ops_no_delete BEFORE DELETE ON joint_ops WHEN OLD.kind <> 'monthly'
            BEGIN SELECT RAISE(ABORT, 'Η κοινόχρηστη χρέωση δεν διαγράφεται'); END;
            DROP TRIGGER IF EXISTS trg_joint_shares_no_delete;
            CREATE TRIGGER trg_joint_shares_no_delete BEFORE DELETE ON joint_shares
            WHEN (SELECT kind FROM joint_ops WHERE id = OLD.op_id) <> 'monthly'
            BEGIN SELECT RAISE(ABORT, 'Η κατανομή κοινοχρήστων δεν διαγράφεται'); END;
            CREATE TABLE IF NOT EXISTS contract_cancels (
                contract_id  INTEGER PRIMARY KEY REFERENCES contracts(id),
                cancelled_on TEXT NOT NULL DEFAULT (date('now','localtime')),
                reason       TEXT
            );
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 31; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v31) απέτυχε: " + why; }
    }

    // --- v32: a partner's IBAN and extra details. ---
    if (UserVersion(db) < 32) {
        bool ok = executeQuery("BEGIN;") && executeQuery("ALTER TABLE partners ADD COLUMN iban TEXT;") && executeQuery("ALTER TABLE partners ADD COLUMN extra_json TEXT;");
        if (ok) {
            ensureAuditTriggers();
            ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT 'partners', rowid, 'BASELINE', NULL, ") + JsonRowExpr(db, "partners", "") + ", 'db', 'migration v32', 'IBAN και επιπλέον στοιχεία' FROM partners;") &&
                 executeQuery("PRAGMA user_version = 32; COMMIT;");
        }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v32) απέτυχε: " + why; }
    }

    // --- v33: a charge's own date is charge_date (payments keep pay_date: when the money came), completed_on is when the last
    //     money filled it, and status always follows the money. Each receipt keeps its own lines. ---
    if (UserVersion(db) < 33) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            ALTER TABLE charges RENAME COLUMN pay_date TO charge_date;
            ALTER TABLE charges ADD COLUMN completed_on TEXT;
            DROP TRIGGER IF EXISTS trg_charge_receipted_update;
            CREATE TRIGGER trg_charge_receipted_update BEFORE UPDATE OF amount_due, user_id, service_id, apartment_id, charge_date, direction ON charges
            WHEN EXISTS (SELECT 1 FROM allocations a JOIN payments p ON p.id = a.payment_id JOIN receipts r ON r.id = p.receipt_id
                         WHERE a.charge_id = OLD.id AND r.status = 'issued')
             AND (NEW.amount_due IS NOT OLD.amount_due OR NEW.user_id IS NOT OLD.user_id OR NEW.service_id IS NOT OLD.service_id
                  OR NEW.apartment_id IS NOT OLD.apartment_id OR NEW.charge_date IS NOT OLD.charge_date OR NEW.direction IS NOT OLD.direction)
            BEGIN SELECT RAISE(ABORT, 'Η χρέωση έχει εξοφληθεί με απόδειξη - ακυρώστε πρώτα την απόδειξη για να την αλλάξετε'); END;
            CREATE TRIGGER trg_charge_state_ins AFTER INSERT ON charges BEGIN
                UPDATE charges SET
                    status = CASE WHEN CAST(ROUND(balance*100) AS INTEGER) <= 0 THEN 'paid' WHEN status = 'future' THEN 'future' ELSE 'pending' END,
                    completed_on = CASE WHEN CAST(ROUND(balance*100) AS INTEGER) <= 0 THEN charge_date END
                WHERE id = NEW.id;
            END;
            CREATE TRIGGER trg_charge_state_upd AFTER UPDATE OF balance, status ON charges BEGIN
                UPDATE charges SET
                    status = CASE WHEN CAST(ROUND(balance*100) AS INTEGER) <= 0 THEN 'paid' WHEN status = 'future' THEN 'future' ELSE 'pending' END,
                    completed_on = CASE WHEN CAST(ROUND(balance*100) AS INTEGER) <= 0 THEN
                        COALESCE((SELECT MAX(m.pay_date) FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = charges.id), charge_date) END
                WHERE id = NEW.id;
            END;
            CREATE TABLE IF NOT EXISTS receipt_lines (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                receipt_id  INTEGER NOT NULL REFERENCES receipts(id),
                charge_id   INTEGER NOT NULL,
                service_id  INTEGER,
                charge_date TEXT,
                label       TEXT,
                amount      REAL NOT NULL CHECK (amount > 0),
                UNIQUE (receipt_id, charge_id)
            );
            CREATE TRIGGER IF NOT EXISTS trg_receipt_lines_fixed BEFORE UPDATE ON receipt_lines
            BEGIN SELECT RAISE(ABORT, 'Οι γραμμές απόδειξης δεν αλλάζουν'); END;
            CREATE TRIGGER IF NOT EXISTS trg_receipt_lines_no_delete BEFORE DELETE ON receipt_lines
            BEGIN SELECT RAISE(ABORT, 'Οι γραμμές απόδειξης δεν διαγράφονται'); END;
        )");
        if (ok) {
            ensureAuditTriggers();
            ok = executeQuery(R"(
                UPDATE charges SET status = status;
                INSERT INTO receipt_lines (receipt_id, charge_id, service_id, charge_date, label, amount)
                SELECT m.receipt_id, a.charge_id, c.service_id, c.charge_date, COALESCE(c.notes,''), SUM(CAST(ROUND(a.amount*100) AS INTEGER)) / 100.0
                FROM allocations a JOIN payments m ON m.id = a.payment_id JOIN charges c ON c.id = a.charge_id
                WHERE m.receipt_id IS NOT NULL GROUP BY m.receipt_id, a.charge_id;
            )") && executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT 'charges', rowid, 'BASELINE', NULL, ") + JsonRowExpr(db, "charges", "") + ", 'db', 'migration v33', 'Ημερομηνία χρέωσης, ολοκλήρωση, κατάσταση από τα χρήματα' FROM charges;") &&
                 executeQuery("PRAGMA user_version = 33; COMMIT;");
        }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v33) απέτυχε: " + why; }
    }

    // --- v34: a resident's stay can only point at a resident's accounting record. ---
    if (UserVersion(db) < 34) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TRIGGER IF NOT EXISTS trg_residents_only_residents BEFORE INSERT ON residents
            WHEN COALESCE((SELECT resident FROM users WHERE id = NEW.user_id), 0) <> 1
            BEGIN SELECT RAISE(ABORT, 'Ο ένοικος πρέπει να έχει δική του εγγραφή ενοίκου'); END;
            PRAGMA user_version = 34; COMMIT;
        )");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v34) απέτυχε: " + why; }
    }
    // --- v35: Τιμολόγια: the document a partner gave us for what we paid him. ---
    if (UserVersion(db) < 35) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TABLE IF NOT EXISTS partner_docs (
                id         INTEGER PRIMARY KEY AUTOINCREMENT,
                payment_id INTEGER NOT NULL REFERENCES payments(id),
                charge_id  INTEGER REFERENCES charges(id),
                partner_id INTEGER REFERENCES partners(id),
                doc_type   TEXT NOT NULL CHECK (doc_type IN ('invoice','receipt')),
                number     TEXT,
                doc_date   TEXT NOT NULL CHECK (doc_date IS date(doc_date)),
                amount     REAL NOT NULL CHECK (amount > 0),
                notes      TEXT,
                created_at TEXT NOT NULL DEFAULT (datetime('now'))
            );
            CREATE INDEX IF NOT EXISTS idx_partner_docs_partner ON partner_docs(partner_id, doc_date);
            CREATE TRIGGER IF NOT EXISTS trg_partner_docs_fixed BEFORE UPDATE ON partner_docs
            BEGIN SELECT RAISE(ABORT, 'Το τιμολόγιο δεν αλλάζει'); END;
            CREATE TRIGGER IF NOT EXISTS trg_partner_docs_no_delete BEFORE DELETE ON partner_docs
            BEGIN SELECT RAISE(ABORT, 'Το τιμολόγιο δεν διαγράφεται'); END;
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 35; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v35) απέτυχε: " + why; }
    }
    // --- v36: a managed building's own partners (whoever the building pays), a monthly cost line can name one, and the
    //     shortcuts for logging next month's costs (reason, suggested price, partner). ---
    if (UserVersion(db) < 36) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TABLE IF NOT EXISTS building_partners (
                id                INTEGER PRIMARY KEY AUTOINCREMENT,
                building_id       INTEGER NOT NULL REFERENCES buildings(id),
                name              TEXT    NOT NULL CHECK (length(trim(name)) > 0),
                trade             TEXT,
                address           TEXT,
                phone             TEXT,
                email             TEXT,
                afm               TEXT,
                iban              TEXT,
                notes             TEXT,
                source_partner_id INTEGER REFERENCES partners(id),
                active            INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0,1)),
                created_at        TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE INDEX IF NOT EXISTS idx_building_partners ON building_partners(building_id);
            CREATE TABLE IF NOT EXISTS building_expense_shortcuts (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                building_id INTEGER NOT NULL REFERENCES buildings(id),
                label       TEXT    NOT NULL CHECK (length(trim(label)) > 0),
                amount      REAL    NOT NULL DEFAULT 0 CHECK (amount >= 0),
                partner_id  INTEGER REFERENCES building_partners(id),
                sort        INTEGER NOT NULL DEFAULT 0,
                uses        INTEGER NOT NULL DEFAULT 0,
                last_used   TEXT,
                created_at  TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE INDEX IF NOT EXISTS idx_building_expense_shortcuts ON building_expense_shortcuts(building_id);
            ALTER TABLE monthly_bill_reasons ADD COLUMN partner_id INTEGER REFERENCES building_partners(id);
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 36; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v36) απέτυχε: " + why; }
    }
    // --- v37: a client's own address, area and ΤΚ (any kind; a building's are its building's). Named own_* because a plain
    //     users.address would wake the very old migration above. What was kept as extra rows under those names moves here. ---
    if (UserVersion(db) < 37) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            ALTER TABLE users ADD COLUMN own_address TEXT;
            ALTER TABLE users ADD COLUMN own_area TEXT;
            ALTER TABLE users ADD COLUMN own_postal_code TEXT;
            UPDATE buildings SET area = (SELECT json_extract(u.extra_json, '$."Περιοχή"') FROM users u WHERE u.client_building_id = buildings.id AND json_valid(u.extra_json) LIMIT 1)
             WHERE COALESCE(area,'') = '' AND EXISTS (SELECT 1 FROM users u WHERE u.client_building_id = buildings.id AND json_valid(u.extra_json) AND json_extract(u.extra_json, '$."Περιοχή"') IS NOT NULL);
            UPDATE buildings SET postal_code = (SELECT json_extract(u.extra_json, '$."Τ.Κ."') FROM users u WHERE u.client_building_id = buildings.id AND json_valid(u.extra_json) LIMIT 1)
             WHERE COALESCE(postal_code,'') = '' AND EXISTS (SELECT 1 FROM users u WHERE u.client_building_id = buildings.id AND json_valid(u.extra_json) AND json_extract(u.extra_json, '$."Τ.Κ."') IS NOT NULL);
            UPDATE users SET own_address = json_extract(extra_json, '$."Διεύθυνση"'), own_area = json_extract(extra_json, '$."Περιοχή"'), own_postal_code = json_extract(extra_json, '$."Τ.Κ."')
             WHERE kind != 'building' AND json_valid(extra_json);
            UPDATE users SET extra_json = json_remove(extra_json, '$."Διεύθυνση"', '$."Περιοχή"', '$."Τ.Κ."') WHERE json_valid(extra_json);
            UPDATE users SET extra_json = '' WHERE extra_json = '{}';
        )");
        if (ok) {
            ensureAuditTriggers();
            for (const char* t : kAuditedTables) {          // rows were reshaped (new columns): a new baseline generation for the integrity check
                if (!ok || !TableExists(db, t)) continue;
                ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                             "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v37', "
                             "'Διεύθυνση, περιοχή και Τ.Κ. σε κάθε πελάτη' FROM " + t + ";");
            }
        }
        if (ok) ok = executeQuery("PRAGMA user_version = 37; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v37) απέτυχε: " + why; }
    }
    // --- v38: a service's own code (ΚΩΔ), like a client's: the office's numbering, not the database id ---
    if (UserVersion(db) < 38) {
        bool ok = executeQuery("BEGIN;") && (ColumnExists(db, "services", "code") || executeQuery("ALTER TABLE services ADD COLUMN code TEXT;"));
        if (ok) {
            ensureAuditTriggers();
            for (const char* t : kAuditedTables) {          // rows were reshaped (a new column): a new baseline generation for the integrity check
                if (!ok || !TableExists(db, t)) continue;
                ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                             "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v38', "
                             "'Κωδικός (ΚΩΔ) σε κάθε υπηρεσία' FROM " + t + ";");
            }
        }
        if (ok) ok = executeQuery("PRAGMA user_version = 38; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v38) απέτυχε: " + why; }
    }
    // --- v39: a building partner's own details, name -> value (nothing is required besides the name) ---
    if (UserVersion(db) < 39) {
        bool ok = executeQuery("BEGIN;") && (!TableExists(db, "building_partners") || ColumnExists(db, "building_partners", "extra_json") ||
                                             executeQuery("ALTER TABLE building_partners ADD COLUMN extra_json TEXT;"));
        if (ok) {
            ensureAuditTriggers();
            for (const char* t : kAuditedTables) {          // rows were reshaped (a new column): a new baseline generation for the integrity check
                if (!ok || !TableExists(db, t)) continue;
                ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                             "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v39', "
                             "'Επιπλέον στοιχεία στους συνεργάτες πολυκατοικίας' FROM " + t + ";");
            }
        }
        if (ok) ok = executeQuery("PRAGMA user_version = 39; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v39) απέτυχε: " + why; }
    }
    // --- v40: receipts belong to charges (receipt_lines), issued when a charge is paid in full.
    //     No extra locks on receipted charges (kept free for experimenting); only the lookup index. ---
    if (UserVersion(db) < 40) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE INDEX IF NOT EXISTS idx_receipt_lines_charge ON receipt_lines(charge_id);
        )");
        if (ok) ok = executeQuery("PRAGMA user_version = 40; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v40) απέτυχε: " + why; }
    }
    // --- v41: Αποθήκη. Items (name, code, suggested cost), their suppliers, every purchase / use, and which items a
    //     service uses. A purchase from a partner is also a normal cost line owed to him (charges + partner_costs). ---
    if (UserVersion(db) < 41) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TABLE IF NOT EXISTS store_items (
                id             INTEGER PRIMARY KEY AUTOINCREMENT,
                name           TEXT NOT NULL CHECK (TRIM(name) <> ''),
                code           TEXT,
                suggested_cost REAL NOT NULL DEFAULT 0,
                notes          TEXT,
                active         INTEGER NOT NULL DEFAULT 1,
                created_at     TEXT NOT NULL DEFAULT (datetime('now'))
            );
            CREATE TABLE IF NOT EXISTS store_item_partners (
                item_id    INTEGER NOT NULL REFERENCES store_items(id),
                partner_id INTEGER NOT NULL REFERENCES partners(id),
                PRIMARY KEY (item_id, partner_id)
            );
            CREATE TABLE IF NOT EXISTS store_moves (
                id         INTEGER PRIMARY KEY AUTOINCREMENT,
                item_id    INTEGER NOT NULL REFERENCES store_items(id),
                kind       TEXT NOT NULL CHECK (kind IN ('in','use')),
                qty        REAL NOT NULL,
                unit_cost  REAL NOT NULL DEFAULT 0,
                total      REAL NOT NULL DEFAULT 0,
                partner_id INTEGER REFERENCES partners(id),
                charge_id  INTEGER REFERENCES charges(id),
                move_date  TEXT NOT NULL,
                notes      TEXT,
                created_at TEXT NOT NULL DEFAULT (datetime('now'))
            );
            CREATE INDEX IF NOT EXISTS idx_store_moves_item ON store_moves(item_id, move_date);
            CREATE INDEX IF NOT EXISTS idx_store_moves_charge ON store_moves(charge_id);
            CREATE TABLE IF NOT EXISTS service_items (
                service_id INTEGER NOT NULL REFERENCES services(id),
                item_id    INTEGER NOT NULL REFERENCES store_items(id),
                qty        REAL NOT NULL DEFAULT 1,
                PRIMARY KEY (service_id, item_id)
            );
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 41; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v41) απέτυχε: " + why; }
    }
    // --- v42: each store item can have a warning limit: when its stock falls below it, the home page says so ---
    if (UserVersion(db) < 42) {
        bool ok = executeQuery("BEGIN;") && (!TableExists(db, "store_items") || ColumnExists(db, "store_items", "min_stock") ||
                                             executeQuery("ALTER TABLE store_items ADD COLUMN min_stock REAL NOT NULL DEFAULT 0 CHECK (min_stock >= 0);"));
        if (ok) {
            ensureAuditTriggers();
            for (const char* t : kAuditedTables) {          // rows were reshaped (a new column): a new baseline generation for the integrity check
                if (!ok || !TableExists(db, t)) continue;
                ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                             "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v42', "
                             "'Όριο ειδοποίησης αποθέματος στα προϊόντα' FROM " + t + ";");
            }
        }
        if (ok) ok = executeQuery("PRAGMA user_version = 42; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v42) απέτυχε: " + why; }
    }
    // --- v43: a month's expenses can be charged to the whole building as one (no split to the residents), chosen per month ---
    if (UserVersion(db) < 43) {
        bool ok = executeQuery("BEGIN;") && (!TableExists(db, "monthly_bills") || ColumnExists(db, "monthly_bills", "whole") ||
                                             executeQuery("ALTER TABLE monthly_bills ADD COLUMN whole INTEGER NOT NULL DEFAULT 0 CHECK (whole IN (0,1));"));
        if (ok) {
            ensureAuditTriggers();
            for (const char* t : { "monthly_bills" }) {          // the rows were reshaped (a new column): a new baseline for the integrity check
                if (!ok || !TableExists(db, t)) continue;
                ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                             "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v43', "
                             "'Μηνιαία έξοδα: επιλογή ανάλυσης στους ενοίκους ή όλη η πολυκατοικία' FROM " + t + ";");
            }
        }
        if (ok) ok = executeQuery("PRAGMA user_version = 43; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v43) απέτυχε: " + why; }
    }
    // --- v44: a receipt issued by itself when a charge was paid in full (issueChargeReceipt) is linked by receipt_lines
    //     only, not by payments.receipt_id, so nothing kept its charge in step with it. v40 leaves receipted charges open
    //     to corrections (the apartment, the date, the money paid, «Διόρθωση»), and that stays. Two things now need the
    //     receipt voided first: deleting the charge (its receipt would point at nothing) and changing what the receipt
    //     says was billed (the amount, the client, the service, the direction). ---
    if (UserVersion(db) < 44) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            DROP TRIGGER IF EXISTS trg_charge_receipted_update;
            CREATE TRIGGER trg_charge_receipted_update BEFORE UPDATE OF amount_due, user_id, service_id, apartment_id, charge_date, direction ON charges
            WHEN (EXISTS (SELECT 1 FROM allocations a JOIN payments p ON p.id = a.payment_id JOIN receipts r ON r.id = p.receipt_id
                          WHERE a.charge_id = OLD.id AND r.status = 'issued')
                  AND (NEW.amount_due IS NOT OLD.amount_due OR NEW.user_id IS NOT OLD.user_id OR NEW.service_id IS NOT OLD.service_id
                       OR NEW.apartment_id IS NOT OLD.apartment_id OR NEW.charge_date IS NOT OLD.charge_date OR NEW.direction IS NOT OLD.direction))
              OR (EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id WHERE rl.charge_id = OLD.id AND r.status = 'issued')
                  AND (CAST(ROUND(NEW.amount_due*100) AS INTEGER) IS NOT CAST(ROUND(OLD.amount_due*100) AS INTEGER) OR NEW.user_id IS NOT OLD.user_id
                       OR NEW.service_id IS NOT OLD.service_id OR NEW.direction IS NOT OLD.direction))
            BEGIN SELECT RAISE(ABORT, 'Η χρέωση έχει εξοφληθεί με απόδειξη - ακυρώστε πρώτα την απόδειξη για να την αλλάξετε'); END;
            DROP TRIGGER IF EXISTS trg_charge_receipted_delete;
            CREATE TRIGGER trg_charge_receipted_delete BEFORE DELETE ON charges
            WHEN EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id WHERE rl.charge_id = OLD.id AND r.status = 'issued')
            BEGIN SELECT RAISE(ABORT, 'Η χρέωση έχει απόδειξη - ακυρώστε πρώτα την απόδειξη για να τη διαγράψετε'); END;
            PRAGMA user_version = 44; COMMIT;)");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v44) απέτυχε: " + why; }
    }
    // --- v45: Εκκαθάριση με συνεργάτη. A job charged «χωρίς κόστος τώρα» is tied to a partner (settle_terms: his %, the ΦΠΑ)
    //     with cost lines (settle_costs: who bears each); settlements / settlement_lines keep each Εκκαθάριση with its numbers
    //     (src/Settle.h). service_split: a service's suggested split. New tables only: nothing that exists changes. ---
    if (UserVersion(db) < 45) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TABLE IF NOT EXISTS service_split (
                service_id  INTEGER PRIMARY KEY REFERENCES services(id),
                partner_pct REAL NOT NULL CHECK (partner_pct >= 0 AND partner_pct <= 100),
                vat_rate    REAL NOT NULL DEFAULT 24 CHECK (vat_rate >= 0 AND vat_rate <= 100)
            );
            CREATE TABLE IF NOT EXISTS settle_terms (
                charge_id   INTEGER PRIMARY KEY REFERENCES charges(id),
                partner_id  INTEGER NOT NULL REFERENCES partners(id),
                partner_pct REAL NOT NULL CHECK (partner_pct >= 0 AND partner_pct <= 100),
                vat_rate    REAL NOT NULL DEFAULT 24 CHECK (vat_rate >= 0 AND vat_rate <= 100),
                created_at  TEXT NOT NULL DEFAULT (datetime('now'))
            );
            CREATE TABLE IF NOT EXISTS settle_costs (
                id        INTEGER PRIMARY KEY AUTOINCREMENT,
                charge_id INTEGER NOT NULL REFERENCES charges(id),
                reason    TEXT NOT NULL,
                amount    REAL NOT NULL CHECK (amount > 0),
                borne_by  TEXT NOT NULL DEFAULT 'shared' CHECK (borne_by IN ('shared','ours','partner'))
            );
            CREATE INDEX IF NOT EXISTS idx_settle_costs_charge ON settle_costs(charge_id);
            CREATE INDEX IF NOT EXISTS idx_settle_terms_partner ON settle_terms(partner_id);
            CREATE TABLE IF NOT EXISTS settlements (
                id          INTEGER PRIMARY KEY AUTOINCREMENT,
                partner_id  INTEGER NOT NULL REFERENCES partners(id),
                settle_date TEXT NOT NULL CHECK (settle_date IS date(settle_date)),
                cutoff_rule TEXT NOT NULL CHECK (cutoff_rule IN ('charge','paid')),
                status      TEXT NOT NULL DEFAULT 'applied' CHECK (status IN ('applied','closed')),
                notes       TEXT,
                created_at  TEXT NOT NULL DEFAULT (datetime('now')),
                closed_at   TEXT
            );
            CREATE TABLE IF NOT EXISTS settlement_lines (
                id             INTEGER PRIMARY KEY AUTOINCREMENT,
                settlement_id  INTEGER NOT NULL REFERENCES settlements(id),
                charge_id      INTEGER NOT NULL UNIQUE REFERENCES charges(id),
                cutoff_date    TEXT NOT NULL CHECK (cutoff_date IS date(cutoff_date)),
                partner_pct    REAL NOT NULL, vat_rate REAL NOT NULL,
                gross REAL NOT NULL, net REAL NOT NULL, vat REAL NOT NULL,
                costs_shared REAL NOT NULL, costs_ours REAL NOT NULL, costs_partner REAL NOT NULL,
                partner_share REAL NOT NULL, partner_vat REAL NOT NULL, payable REAL NOT NULL, our_profit REAL NOT NULL,
                cost_charge_id INTEGER REFERENCES charges(id)
            );
            -- what an Εκκαθάριση recorded never changes; a closed one is final, and so are its jobs' terms and costs
            CREATE TRIGGER IF NOT EXISTS trg_settlement_lines_fixed BEFORE UPDATE ON settlement_lines
            BEGIN SELECT RAISE(ABORT, 'Οι γραμμές μιας εκκαθάρισης δεν αλλάζουν'); END;
            CREATE TRIGGER IF NOT EXISTS trg_settlement_lines_no_delete BEFORE DELETE ON settlement_lines
            BEGIN SELECT RAISE(ABORT, 'Οι γραμμές μιας εκκαθάρισης δεν διαγράφονται'); END;
            CREATE TRIGGER IF NOT EXISTS trg_settlements_no_delete BEFORE DELETE ON settlements
            BEGIN SELECT RAISE(ABORT, 'Μια εκκαθάριση δεν διαγράφεται'); END;
            CREATE TRIGGER IF NOT EXISTS trg_settlements_closed BEFORE UPDATE ON settlements WHEN OLD.status = 'closed'
            BEGIN SELECT RAISE(ABORT, 'Η εκκαθάριση έχει κλείσει οριστικά'); END;
            CREATE TRIGGER IF NOT EXISTS trg_settle_terms_settled_upd BEFORE UPDATE ON settle_terms
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.charge_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι όροι της δεν αλλάζουν'); END;
            CREATE TRIGGER IF NOT EXISTS trg_settle_terms_settled_del BEFORE DELETE ON settle_terms
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.charge_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι όροι της δεν αλλάζουν'); END;
            CREATE TRIGGER IF NOT EXISTS trg_settle_costs_settled_ins BEFORE INSERT ON settle_costs
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = NEW.charge_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: τα κόστη της δεν αλλάζουν'); END;
            CREATE TRIGGER IF NOT EXISTS trg_settle_costs_settled_upd BEFORE UPDATE ON settle_costs
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.charge_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: τα κόστη της δεν αλλάζουν'); END;
            CREATE TRIGGER IF NOT EXISTS trg_settle_costs_settled_del BEFORE DELETE ON settle_costs
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.charge_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: τα κόστη της δεν αλλάζουν'); END;
            -- a settled job keeps what was billed
            CREATE TRIGGER IF NOT EXISTS trg_charge_settled_update BEFORE UPDATE OF amount_due, user_id, service_id, direction ON charges
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.id)
             AND (CAST(ROUND(NEW.amount_due*100) AS INTEGER) IS NOT CAST(ROUND(OLD.amount_due*100) AS INTEGER) OR NEW.user_id IS NOT OLD.user_id
                  OR NEW.service_id IS NOT OLD.service_id OR NEW.direction IS NOT OLD.direction)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί με τον συνεργάτη - δεν αλλάζει'); END;
            CREATE TRIGGER IF NOT EXISTS trg_charge_settled_delete BEFORE DELETE ON charges
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί με τον συνεργάτη - δεν διαγράφεται'); END;
        )");
        if (ok) { ensureAuditTriggers(); ok = executeQuery("PRAGMA user_version = 45; COMMIT;"); }
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v45) απέτυχε: " + why; }
    }
    // --- v46: the Εκκαθάριση's deductions apply at one of three places (before the ΦΠΑ step, before the split with the
    //     partner, after it) instead of «who bears them». settle_costs gets a stage (shared -> before_split, ours ->
    //     after_split, the partner's -> before_split); settlement_lines names its deduction columns the same way. ---
    if (UserVersion(db) < 46) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TABLE settle_costs_v46 (
                id        INTEGER PRIMARY KEY AUTOINCREMENT,
                charge_id INTEGER NOT NULL REFERENCES charges(id),
                reason    TEXT NOT NULL,
                amount    REAL NOT NULL CHECK (amount > 0),
                stage     TEXT NOT NULL DEFAULT 'before_split' CHECK (stage IN ('before_vat','before_split','after_split'))
            );
            INSERT INTO settle_costs_v46 (id, charge_id, reason, amount, stage)
                SELECT id, charge_id, reason, amount, CASE borne_by WHEN 'ours' THEN 'after_split' ELSE 'before_split' END FROM settle_costs;
            DROP TABLE settle_costs;
            ALTER TABLE settle_costs_v46 RENAME TO settle_costs;
            CREATE INDEX IF NOT EXISTS idx_settle_costs_charge ON settle_costs(charge_id);
            CREATE TRIGGER IF NOT EXISTS trg_settle_costs_settled_ins BEFORE INSERT ON settle_costs
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = NEW.charge_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι κρατήσεις της δεν αλλάζουν'); END;
            CREATE TRIGGER IF NOT EXISTS trg_settle_costs_settled_upd BEFORE UPDATE ON settle_costs
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.charge_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι κρατήσεις της δεν αλλάζουν'); END;
            CREATE TRIGGER IF NOT EXISTS trg_settle_costs_settled_del BEFORE DELETE ON settle_costs
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.charge_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι κρατήσεις της δεν αλλάζουν'); END;
            ALTER TABLE settlement_lines RENAME COLUMN costs_shared TO ded_before_split;
            ALTER TABLE settlement_lines RENAME COLUMN costs_ours TO ded_after_split;
            ALTER TABLE settlement_lines ADD COLUMN ded_before_vat REAL NOT NULL DEFAULT 0;
        )");
        if (ok) {
            ensureAuditTriggers();
            for (const char* t : { "settle_costs", "settlement_lines" }) {      // reshaped: a new baseline for the integrity check
                if (!ok) break;
                ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                             "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v46', "
                             "'Κρατήσεις εκκαθάρισης σε τρία σημεία' FROM " + t + ";");
            }
        }
        if (ok) ok = executeQuery("PRAGMA user_version = 46; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v46) απέτυχε: " + why; }
    }
    // --- v47: a month's line can be our own payment for managing (is_fee). The buildings list shows the latest one. ---
    if (UserVersion(db) < 47) {
        bool ok = executeQuery("BEGIN;") &&
                  executeQuery("ALTER TABLE monthly_bill_reasons ADD COLUMN is_fee INTEGER NOT NULL DEFAULT 0 CHECK (is_fee IN (0,1));") &&
                  executeQuery("PRAGMA user_version = 47; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v47) απέτυχε: " + why; }
    }
    // --- v48: v47 added is_fee without a new baseline, so the integrity check saw every older month line as changed. ---
    if (UserVersion(db) < 48) {
        bool ok = executeQuery("BEGIN;");
        if (ok) {
            ensureAuditTriggers();
            ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT 'monthly_bill_reasons', rowid, 'BASELINE', NULL, ") + JsonRowExpr(db, "monthly_bill_reasons", "") + ", 'db', 'migration v48', "
                         "'Αμοιβή διαχείρισης ως γραμμή του μήνα (is_fee)' FROM monthly_bill_reasons;");
        }
        if (ok) ok = executeQuery("PRAGMA user_version = 48; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v48) απέτυχε: " + why; }
    }
    // --- v49: a package line has a count and its own price; a package can have a fixed final price. ---
    if (UserVersion(db) < 49) {
        bool ok = executeQuery("BEGIN;");
        if (ok && !ColumnExists(db, "master_service_components", "qty")) ok = executeQuery("ALTER TABLE master_service_components ADD COLUMN qty INTEGER NOT NULL DEFAULT 1;");
        if (ok && !ColumnExists(db, "master_service_components", "unit_price")) ok = executeQuery("ALTER TABLE master_service_components ADD COLUMN unit_price REAL;");
        if (ok && !ColumnExists(db, "master_services", "fixed_price")) ok = executeQuery("ALTER TABLE master_services ADD COLUMN fixed_price REAL;");
        if (ok) ensureAuditTriggers();
        for (const char* t : { "master_service_components", "master_services" })
            if (ok) ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) SELECT '") + t +
                                      "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v49', 'Πακέτα: πλήθος, τιμή γραμμής, τελική τιμή' FROM " + t + ";");
        if (ok) ok = executeQuery("PRAGMA user_version = 49; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v49) απέτυχε: " + why; }
    }
    // --- v50: a month's lines are paid one by one (or together): each paid line is a row here. Months paid before get
    //     their lines as paid on the day the month was paid, the Αποθεματικό part on the last lines. ---
    if (UserVersion(db) < 50) {
        bool ok = executeQuery("BEGIN;") && executeQuery(R"(
            CREATE TABLE IF NOT EXISTS bill_line_pays (
                id         INTEGER PRIMARY KEY AUTOINCREMENT,
                bill_id    INTEGER NOT NULL REFERENCES monthly_bills(id),
                reason_id  INTEGER NOT NULL,
                pay_date   TEXT    NOT NULL,
                amount     REAL    NOT NULL,
                from_fund  REAL    NOT NULL DEFAULT 0,
                created_at TEXT    NOT NULL DEFAULT (datetime('now'))
            );
            CREATE INDEX IF NOT EXISTS idx_bill_line_pays ON bill_line_pays(bill_id);
            CREATE INDEX IF NOT EXISTS idx_bill_line_pays_r ON bill_line_pays(reason_id);
        )");
        if (ok) {   // the months already paid: every line paid that day; what the Αποθεματικό covered goes on the lines from the last up
            sqlite3_stmt* q = nullptr;
            std::vector<std::tuple<int, std::string, long long>> bills;
            if (sqlite3_prepare_v2(db, "SELECT id, COALESCE(resolved_date, date('now')), CAST(ROUND(covered*100) AS INTEGER) FROM monthly_bills WHERE status = 'resolved'", -1, &q, nullptr) == SQLITE_OK)
                while (sqlite3_step(q) == SQLITE_ROW) bills.emplace_back(sqlite3_column_int(q, 0), ColText(q, 1), sqlite3_column_int64(q, 2));
            sqlite3_finalize(q);
            for (auto& [bid, date, cov] : bills) {
                std::vector<std::pair<int, long long>> lines;
                if (sqlite3_prepare_v2(db, "SELECT id, CAST(ROUND(amount*100) AS INTEGER) FROM monthly_bill_reasons WHERE bill_id = ? ORDER BY id", -1, &q, nullptr) == SQLITE_OK) {
                    sqlite3_bind_int(q, 1, bid); while (sqlite3_step(q) == SQLITE_ROW) lines.emplace_back(sqlite3_column_int(q, 0), sqlite3_column_int64(q, 1)); }
                sqlite3_finalize(q);
                long long left = cov;
                for (int i = (int)lines.size() - 1; i >= 0 && ok; i--) {
                    const long long ff = std::min(left, std::max(0LL, lines[i].second)); left -= ff;
                    sqlite3_stmt* ins = nullptr;
                    sqlite3_prepare_v2(db, "INSERT INTO bill_line_pays (bill_id, reason_id, pay_date, amount, from_fund) VALUES (?,?,?,?,?)", -1, &ins, nullptr);
                    sqlite3_bind_int(ins, 1, bid); sqlite3_bind_int(ins, 2, lines[i].first); sqlite3_bind_text(ins, 3, date.c_str(), -1, SQLITE_TRANSIENT);
                    sqlite3_bind_double(ins, 4, FromCents(lines[i].second)); sqlite3_bind_double(ins, 5, FromCents(ff));
                    ok = sqlite3_step(ins) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(ins);
                }
            }
        }
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery("PRAGMA user_version = 50; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v50) απέτυχε: " + why; }
    }
    // --- v52: a package has its own codes, like a client: ΚΩΔ and ΕΙΔ.ΚΩΔ. ---
    if (UserVersion(db) < 52) {
        bool ok = executeQuery("BEGIN;");
        if (ok && !ColumnExists(db, "master_services", "code")) ok = executeQuery("ALTER TABLE master_services ADD COLUMN code TEXT;");
        if (ok && !ColumnExists(db, "master_services", "special_code")) ok = executeQuery("ALTER TABLE master_services ADD COLUMN special_code TEXT;");
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) SELECT 'master_services', rowid, 'BASELINE', NULL, ") +
                                  JsonRowExpr(db, "master_services", "") + ", 'db', 'migration v52', 'Πακέτα: ΚΩΔ, ΕΙΔ.ΚΩΔ' FROM master_services;");
        if (ok) ok = executeQuery("PRAGMA user_version = 52; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v52) απέτυχε: " + why; }
    }
    // --- v53: who does each copy of a service in a package (a partner per copy) ---
    if (UserVersion(db) < 53) {
        bool ok = executeQuery("BEGIN;");
        if (ok) ok = executeQuery("CREATE TABLE IF NOT EXISTS package_line_partners (master_service_id INTEGER NOT NULL REFERENCES master_services(id) ON DELETE CASCADE, "
                                  "service_id INTEGER NOT NULL, copy_no INTEGER NOT NULL, partner_id INTEGER NOT NULL REFERENCES partners(id), "
                                  "PRIMARY KEY (master_service_id, service_id, copy_no));");
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery("PRAGMA user_version = 53; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v53) απέτυχε: " + why; }
    }
    // --- v54: common cost shortcuts (for every building, no partner); a building's own shortcut may inherit one ---
    if (UserVersion(db) < 54) {
        bool ok = executeQuery("BEGIN;");
        if (ok) ok = executeQuery("CREATE TABLE IF NOT EXISTS common_cost_shortcuts (id INTEGER PRIMARY KEY AUTOINCREMENT, label TEXT NOT NULL UNIQUE CHECK (length(trim(label)) > 0), "
                                  "amount REAL NOT NULL DEFAULT 0 CHECK (amount >= 0), sort INTEGER NOT NULL DEFAULT 0, active INTEGER NOT NULL DEFAULT 1, "
                                  "created_at TEXT NOT NULL DEFAULT (datetime('now')));");
        if (ok && !ColumnExists(db, "building_expense_shortcuts", "common_id")) ok = executeQuery("ALTER TABLE building_expense_shortcuts ADD COLUMN common_id INTEGER REFERENCES common_cost_shortcuts(id);");
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery("PRAGMA user_version = 54; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v54) απέτυχε: " + why; }
    }
    // --- v51: the lines v50 marked as paid were written before the history knew the table: their starting record. ---
    if (UserVersion(db) < 51) {
        bool ok = executeQuery("BEGIN;");
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                                  "SELECT 'bill_line_pays', rowid, 'BASELINE', NULL, ") + JsonRowExpr(db, "bill_line_pays", "") + ", 'db', 'migration v51', 'Πληρωμή εξόδων ανά γραμμή' "
                                  "FROM bill_line_pays WHERE NOT EXISTS (SELECT 1 FROM audit_log l WHERE l.table_name = 'bill_line_pays' AND l.record_id = bill_line_pays.rowid);");
        if (ok) ok = executeQuery("PRAGMA user_version = 51; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v51) απέτυχε: " + why; }
    }
    // --- v55: a cost line can be paid in parts (each part its own row): the one-row-per-line rule goes ---
    if (UserVersion(db) < 55) {
        bool ok = executeQuery("BEGIN;");
        if (ok) ok = executeQuery("DROP INDEX IF EXISTS idx_bill_line_pays_reason; CREATE INDEX IF NOT EXISTS idx_bill_line_pays_r ON bill_line_pays(reason_id);");
        if (ok) ok = executeQuery("PRAGMA user_version = 55; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v55) απέτυχε: " + why; }
    }
    // --- v56: how the partner of each service of a package gets paid (cost now / later, or an Εκκαθάριση), remembered ---
    if (UserVersion(db) < 56) {
        bool ok = executeQuery("BEGIN;");
        if (ok) ok = executeQuery("CREATE TABLE IF NOT EXISTS package_line_payout (master_service_id INTEGER NOT NULL REFERENCES master_services(id) ON DELETE CASCADE, "
                                  "service_id INTEGER NOT NULL, mode TEXT NOT NULL DEFAULT 'cost' CHECK (mode IN ('cost','settle')), cost REAL NOT NULL DEFAULT -1, "
                                  "pay_now INTEGER NOT NULL DEFAULT 1, pct REAL NOT NULL DEFAULT -1, vat REAL NOT NULL DEFAULT 24, PRIMARY KEY (master_service_id, service_id));");
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery("PRAGMA user_version = 56; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v56) απέτυχε: " + why; }
    }
    // --- v57: a final-sum contract told later what it was for: each service's share of its total ---
    if (UserVersion(db) < 57) {
        bool ok = executeQuery("BEGIN;");
        if (ok) ok = executeQuery("CREATE TABLE IF NOT EXISTS contract_service_split (contract_id INTEGER NOT NULL REFERENCES contracts(id), service_id INTEGER NOT NULL REFERENCES services(id), "
                                  "amount REAL NOT NULL, PRIMARY KEY (contract_id, service_id));");
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery("PRAGMA user_version = 57; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v57) απέτυχε: " + why; }
    }
    // --- v58: a service is tied to the partner who does it ---
    if (UserVersion(db) < 58) {
        bool ok = executeQuery("BEGIN;");
        if (ok) ok = executeQuery("CREATE TABLE IF NOT EXISTS service_partner (service_id INTEGER PRIMARY KEY REFERENCES services(id), partner_id INTEGER NOT NULL REFERENCES partners(id));");
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery("PRAGMA user_version = 58; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v58) απέτυχε: " + why; }
    }
    // --- v59: no more costs: a service has a suggested partner and «εκκαθαρισμένη»; a charge names its partner (a tag only).
    //     The old cost lines are kept in cleared_cost_lines and taken off the books where nothing holds them (paid, receipted,
    //     settled ones stay); the services' costs are kept in cleared_service_costs.
    if (UserVersion(db) < 59) {
        bool ok = executeQuery("BEGIN;");
        if (ok && !ColumnExists(db, "charges", "partner_id")) ok = executeQuery("ALTER TABLE charges ADD COLUMN partner_id INTEGER REFERENCES partners(id);");
        if (ok && !ColumnExists(db, "services", "partner_id")) ok = executeQuery("ALTER TABLE services ADD COLUMN partner_id INTEGER REFERENCES partners(id);");
        if (ok && !ColumnExists(db, "services", "settled")) ok = executeQuery("ALTER TABLE services ADD COLUMN settled INTEGER NOT NULL DEFAULT 0;");
        if (ok) ok = executeQuery("UPDATE services SET partner_id = (SELECT sp.partner_id FROM service_partner sp WHERE sp.service_id = services.id) WHERE partner_id IS NULL;");
        if (ok) ok = executeQuery(
            "UPDATE charges SET partner_id = COALESCE("
            " (SELECT pc.partner_id FROM charges x JOIN partner_costs pc ON pc.charge_id = x.id WHERE charges.batch_id IS NOT NULL AND x.batch_id = charges.batch_id "
            "   AND x.direction = 'out' AND x.service_id = charges.service_id AND x.user_id IS charges.user_id ORDER BY x.id LIMIT 1),"
            " (SELECT st.partner_id FROM settle_terms st WHERE st.charge_id = charges.id)) WHERE direction = 'in' AND partner_id IS NULL;");
        if (ok) ok = executeQuery("CREATE TABLE IF NOT EXISTS cleared_service_costs (service_id INTEGER PRIMARY KEY, cost REAL NOT NULL, cleared_at TEXT NOT NULL DEFAULT (datetime('now')));"
                                  "INSERT OR IGNORE INTO cleared_service_costs (service_id, cost) SELECT service_id, cost FROM service_costs;"
                                  "DELETE FROM service_costs;");
        if (ok) ok = executeQuery("CREATE TABLE IF NOT EXISTS cleared_cost_lines AS SELECT c.*, CAST(NULL AS INTEGER) AS cost_partner_id, CAST(NULL AS TEXT) AS cleared_at FROM charges c WHERE 0;");
        std::vector<int> ids;
        if (ok) {   // the cost lines of client charges (a charge's own out line, or a contract's), not joint, not of an Εκκαθάριση
            sqlite3_stmt* st = nullptr;
            const std::string q = std::string("SELECT x.id FROM charges x WHERE x.direction = 'out' "
                " AND COALESCE(x.batch_id,-1) NOT IN (SELECT batch_id FROM joint_ops WHERE batch_id IS NOT NULL)"
                " AND COALESCE(x.batch_id,-1) NOT IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops WHERE json_extract(params_json,'$.cost_batch') IS NOT NULL)") +
                " AND NOT EXISTS (SELECT 1 FROM settlement_lines l WHERE l.cost_charge_id = x.id OR l.charge_id = x.id)"
                " AND (x.contract_id IS NOT NULL OR EXISTS (SELECT 1 FROM charges c WHERE c.direction = 'in' AND c.batch_id IS NOT NULL AND c.batch_id = x.batch_id AND c.service_id = x.service_id))";
            if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) == SQLITE_OK) { while (sqlite3_step(st) == SQLITE_ROW) ids.push_back(sqlite3_column_int(st, 0)); sqlite3_finalize(st); }
            else { lastError_ = sqlite3_errmsg(db); ok = false; }
        }
        int cleared = 0, kept = 0;
        for (int id : ids) {     // each on its own: one that something still holds (a payment, a receipt) stays as it was
            if (!ok) break;
            const std::string i = std::to_string(id);
            executeQuery("SAVEPOINT cl;");
            const bool d = executeQuery("INSERT INTO cleared_cost_lines SELECT c.*, (SELECT partner_id FROM partner_costs WHERE charge_id = c.id), datetime('now') FROM charges c WHERE c.id = " + i + ";")
                        && executeQuery("DELETE FROM partner_costs WHERE charge_id = " + i + "; DELETE FROM charges WHERE id = " + i + ";");
            if (d) { executeQuery("RELEASE cl;"); cleared++; } else { executeQuery("ROLLBACK TO cl; RELEASE cl;"); kept++; }
        }
        lastError_.clear();
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery("PRAGMA user_version = 59; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v59) απέτυχε: " + why; }
        else std::fprintf(stderr, "v59: %d cost lines cleared, %d kept (paid / receipted)\n", cleared, kept);
    }
    // --- v60: v59 reshaped charges and services (partner_id, settled) without a new baseline: the integrity check saw every row
    // as changed outside the log. The new baseline, as every reshaping migration takes.
    if (UserVersion(db) < 60) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok) ensureAuditTriggers();
        for (const char* t : { "charges", "services", "building_expense_shortcuts" }) {      // (v54 reshaped building_expense_shortcuts without one too)
            if (!ok) break;
            ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v60', "
                         "'Συνεργάτης ως ετικέτα, εκκαθαρισμένη υπηρεσία' FROM " + t + ";");
        }
        // v51 (its own starting record for the lines v50 marked paid) sat after v54, so a database passing 50 -> 52 never had it: once more here
        if (ok) ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                                  "SELECT 'bill_line_pays', rowid, 'BASELINE', NULL, ") + JsonRowExpr(db, "bill_line_pays", "") + ", 'db', 'migration v60', 'Πληρωμή εξόδων ανά γραμμή' "
                                  "FROM bill_line_pays WHERE NOT EXISTS (SELECT 1 FROM audit_log l WHERE l.table_name = 'bill_line_pays' AND l.record_id = bill_line_pays.rowid);");
        if (ok) ok = executeQuery("PRAGMA user_version = 60; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v60) απέτυχε: " + why; }
    }
    // --- v61: v59 tagged a client charge with its partner only when its cost line sat in the same batch, so most single
    //     charges lost him: tag them from their cost line (kept in partner_costs, or cleared into cleared_cost_lines) by the
    //     same batch, else the same client, service and date. And every service starts «not cleared», for the Εκκαθάριση. ---
    if (UserVersion(db) < 61) {
        bool ok = executeQuery("BEGIN;");
        if (ok) ok = executeQuery("UPDATE charges SET partner_id = (SELECT pc.partner_id FROM charges x JOIN partner_costs pc ON pc.charge_id = x.id "
                                  " WHERE x.direction = 'out' AND x.service_id = charges.service_id AND x.user_id IS charges.user_id "
                                  " AND ((charges.batch_id IS NOT NULL AND x.batch_id = charges.batch_id) OR x.charge_date = charges.charge_date) ORDER BY x.id LIMIT 1) "
                                  "WHERE direction = 'in' AND partner_id IS NULL;");
        if (ok && TableExists(db, "cleared_cost_lines"))
            ok = executeQuery("UPDATE charges SET partner_id = (SELECT x.cost_partner_id FROM cleared_cost_lines x "
                              " WHERE x.cost_partner_id IS NOT NULL AND x.service_id = charges.service_id AND x.user_id IS charges.user_id "
                              " AND ((charges.batch_id IS NOT NULL AND x.batch_id = charges.batch_id) OR x.charge_date = charges.charge_date) ORDER BY x.id LIMIT 1) "
                              "WHERE direction = 'in' AND partner_id IS NULL;");
        if (ok) ok = executeQuery("UPDATE services SET settled = 0 WHERE settled <> 0;");
        if (ok) ok = executeQuery("PRAGMA user_version = 61; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v61) απέτυχε: " + why; }
    }
    // --- v62: a contract points to a package and keeps its own version of it: each service, how many times, the price and the
    //     partner each time (contract_lines). A final-sum contract is «to be distributed» until it gets one. The «never changes»
    //     guard now covers what a contract is (client, money, dates), so its package can be told later. ---
    if (UserVersion(db) < 62) {
        bool ok = executeQuery("BEGIN;");
        if (ok && !ColumnExists(db, "contracts", "to_be_distributed")) ok = executeQuery("ALTER TABLE contracts ADD COLUMN to_be_distributed INTEGER NOT NULL DEFAULT 0;");
        if (ok && !ColumnExists(db, "contract_service_split", "partner_id")) ok = executeQuery("ALTER TABLE contract_service_split ADD COLUMN partner_id INTEGER;");
        if (ok) ok = executeQuery("CREATE TABLE IF NOT EXISTS contract_lines (contract_id INTEGER NOT NULL REFERENCES contracts(id), service_id INTEGER NOT NULL REFERENCES services(id), "
                                  "copy_no INTEGER NOT NULL, amount REAL NOT NULL, partner_id INTEGER REFERENCES partners(id), PRIMARY KEY (contract_id, service_id, copy_no));");
        if (ok) ok = executeQuery("DROP TRIGGER IF EXISTS trg_contracts_fixed;");
        if (ok) ok = executeQuery("CREATE TRIGGER trg_contracts_fixed BEFORE UPDATE ON contracts WHEN OLD.user_id IS NOT NEW.user_id OR OLD.total IS NOT NEW.total "
                                  "OR OLD.start_date IS NOT NEW.start_date OR OLD.end_date IS NOT NEW.end_date OR OLD.installments IS NOT NEW.installments "
                                  "OR OLD.created_at IS NOT NEW.created_at BEGIN SELECT RAISE(ABORT, 'Η σύμβαση δεν αλλάζει'); END;");
        if (ok) ok = executeQuery("UPDATE contracts SET to_be_distributed = 1 WHERE id IN (SELECT i.contract_id FROM contract_items i JOIN services s ON s.id = i.service_id "
                                  "WHERE s.label = 'ΣΥΜΒΑΣΗ ΜΕ ΤΕΛΙΚΟ ΠΟΣΟ') AND NOT EXISTS (SELECT 1 FROM contract_service_split x WHERE x.contract_id = contracts.id);");
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery("PRAGMA user_version = 62; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v62) απέτυχε: " + why; }
    }
    // --- v63: a month logged on the whole building, split later: who paid what of what the building collected ---
    if (UserVersion(db) < 63) {
        bool ok = executeQuery("BEGIN;");
        if (ok) ok = executeQuery("CREATE TABLE IF NOT EXISTS bill_whole_paid (bill_id INTEGER NOT NULL REFERENCES monthly_bills(id), apartment_id INTEGER NOT NULL, "
                                  "user_id INTEGER NOT NULL, share REAL NOT NULL, paid REAL NOT NULL, created_at TEXT NOT NULL DEFAULT (datetime('now')), PRIMARY KEY (bill_id, apartment_id, user_id));");
        if (ok) ensureAuditTriggers();
        if (ok) ok = executeQuery("PRAGMA user_version = 63; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v63) απέτυχε: " + why; }
    }
    // --- v64: v62 reshaped contracts and contract_service_split (a new column each) without a new baseline: the integrity
    //     check saw every row as changed outside the log. The new baseline, as every reshaping migration takes. ---
    if (UserVersion(db) < 64) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok) ensureAuditTriggers();
        for (const char* t : { "contracts", "contract_service_split" }) {
            if (!ok || !TableExists(db, t)) continue;
            ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                         "SELECT '") + t + "', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, t, "") + ", 'db', 'migration v64', "
                         "'Σύμβαση με πακέτο και κατανομή' FROM " + t + ";");
        }
        if (ok) ok = executeQuery("PRAGMA user_version = 64; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v64) απέτυχε: " + why; }
    }
    // --- v65: every contract is an implementation of a package (a contract for one service gets a package of its own) ---
    if (UserVersion(db) < 65) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok && !ColumnExists(db, "master_service_components", "line_price")) ok = executeQuery("ALTER TABLE master_service_components ADD COLUMN line_price REAL;");
        if (ok) { ensureAuditTriggers(); contractsToPackages(); }
        if (ok) ok = executeQuery("PRAGMA user_version = 65; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v65) απέτυχε: " + why; }
    }
    // --- v66: a note can have a reminder, a day in the calendar ---
    if (UserVersion(db) < 66) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok && !ColumnExists(db, "notes", "remind_on"))
            ok = executeQuery("ALTER TABLE notes ADD COLUMN remind_on TEXT CHECK (remind_on IS NULL OR remind_on IS date(remind_on));");
        if (ok) { ensureAuditTriggers();
            ok = executeQuery("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                              "SELECT 'notes', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, "notes", "") + ", 'db', 'migration v66', 'Υπενθύμιση στις σημειώσεις' FROM notes;"); }
        if (ok) ok = executeQuery("PRAGMA user_version = 66; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v66) απέτυχε: " + why; }
    }
    // --- v67: a final-sum contract distributed to a package is called by the package's name (it kept the old one) ---
    if (UserVersion(db) < 67) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok) ok = executeQuery("UPDATE contracts SET label = (SELECT m.label FROM master_services m WHERE m.id = contracts.source_id) "
                                  "WHERE source_type = 'package' AND COALESCE(to_be_distributed,0) = 0 AND EXISTS (SELECT 1 FROM master_services m WHERE m.id = contracts.source_id AND m.label IS NOT contracts.label) "
                                  "AND id IN (SELECT i.contract_id FROM contract_items i JOIN services s ON s.id = i.service_id WHERE s.label = 'ΣΥΜΒΑΣΗ ΜΕ ΤΕΛΙΚΟ ΠΟΣΟ');");
        if (ok) ok = executeQuery("PRAGMA user_version = 67; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v67) απέτυχε: " + why; }
    }
    // --- v68: an apartment has details of the office's own, like a client ---
    if (UserVersion(db) < 68) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok && !ColumnExists(db, "apartments", "extra_json")) ok = executeQuery("ALTER TABLE apartments ADD COLUMN extra_json TEXT;");
        if (ok) { ensureAuditTriggers();
            ok = executeQuery("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                              "SELECT 'apartments', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, "apartments", "") + ", 'db', 'migration v68', 'Επιπλέον στοιχεία διαμερίσματος' FROM apartments;"); }
        if (ok) ok = executeQuery("PRAGMA user_version = 68; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v68) απέτυχε: " + why; }
    }
    // --- v69: contracts still made for a single service since v65: each gets its package, and is called by it ---
    if (UserVersion(db) < 69) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok && !ColumnExists(db, "master_service_components", "line_price")) ok = executeQuery("ALTER TABLE master_service_components ADD COLUMN line_price REAL;");
        if (ok) { ensureAuditTriggers(); contractsToPackages(); }
        if (ok) ok = executeQuery("PRAGMA user_version = 69; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v69) απέτυχε: " + why; }
    }
    // --- v70: a package line can start from a final price of its own (100 for 3 times), exact to the cent ---
    if (UserVersion(db) < 70) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok && !ColumnExists(db, "master_service_components", "line_price")) ok = executeQuery("ALTER TABLE master_service_components ADD COLUMN line_price REAL;");
        if (ok) { ensureAuditTriggers();
            ok = executeQuery("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                              "SELECT 'master_service_components', rowid, 'BASELINE', NULL, " + JsonRowExpr(db, "master_service_components", "") + ", 'db', 'migration v70', 'Πακέτα: τελική τιμή γραμμής' FROM master_service_components;"); }
        if (ok) ok = executeQuery("PRAGMA user_version = 70; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v70) απέτυχε: " + why; }
    }
    // --- v71: a corrected month's total follows into its joint_ops row (it kept the first total for ever). ---
    if (UserVersion(db) < 71) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok) { ensureAuditTriggers();
            ok = executeQuery("DROP TRIGGER IF EXISTS trg_joint_ops_fixed; CREATE TRIGGER trg_joint_ops_fixed BEFORE UPDATE ON joint_ops "
                              "WHEN OLD.kind <> 'monthly' OR NEW.id IS NOT OLD.id OR NEW.kind IS NOT OLD.kind OR NEW.building_id IS NOT OLD.building_id OR NEW.source_type IS NOT OLD.source_type "
                              "  OR NEW.source_id IS NOT OLD.source_id OR NEW.label IS NOT OLD.label OR NEW.op_date IS NOT OLD.op_date OR NEW.params_json IS NOT OLD.params_json OR NEW.batch_id IS NOT OLD.batch_id "
                              "BEGIN SELECT RAISE(ABORT, 'Η κοινόχρηστη χρέωση δεν αλλάζει - διορθώστε τις χρεώσεις των ενοίκων'); END;"
                              "UPDATE joint_ops SET total = (SELECT b.total FROM monthly_bills b WHERE b.op_id = joint_ops.id) WHERE kind = 'monthly' "
                              "  AND EXISTS (SELECT 1 FROM monthly_bills b WHERE b.op_id = joint_ops.id AND CAST(ROUND(b.total*100) AS INTEGER) <> CAST(ROUND(joint_ops.total*100) AS INTEGER));"); }
        if (ok) ok = executeQuery("PRAGMA user_version = 71; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v71) απέτυχε: " + why; }
    }
    // --- v72: a contract takes its products from the store (the move names the contract and the service), and a package keeps
    //     its own products for a service: so many each time, or a final quantity. ---
    if (UserVersion(db) < 72) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok && !ColumnExists(db, "store_moves", "contract_id")) ok = executeQuery("ALTER TABLE store_moves ADD COLUMN contract_id INTEGER REFERENCES contracts(id);");
        if (ok && !ColumnExists(db, "store_moves", "service_id")) ok = executeQuery("ALTER TABLE store_moves ADD COLUMN service_id INTEGER REFERENCES services(id);");
        if (ok && !ColumnExists(db, "master_service_components", "items_set")) ok = executeQuery("ALTER TABLE master_service_components ADD COLUMN items_set INTEGER NOT NULL DEFAULT 0;");
        if (ok) ok = executeQuery("CREATE TABLE IF NOT EXISTS package_items (master_service_id INTEGER NOT NULL REFERENCES master_services(id), service_id INTEGER NOT NULL REFERENCES services(id), "
                                  "item_id INTEGER NOT NULL REFERENCES store_items(id), qty REAL NOT NULL, final_qty REAL, PRIMARY KEY (master_service_id, service_id, item_id));"
                                  "CREATE INDEX IF NOT EXISTS idx_store_moves_contract ON store_moves(contract_id);");
        if (ok) { ensureAuditTriggers();
            for (const char* t : { "store_moves", "master_service_components" })
                if (ok) ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) SELECT '") + t + "', rowid, 'BASELINE', NULL, " +
                                          JsonRowExpr(db, t, "") + ", 'db', 'migration v72', 'Προϊόντα σε πακέτα και συμβάσεις' FROM " + t + ";"); }
        if (ok) ok = executeQuery("PRAGMA user_version = 72; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v72) απέτυχε: " + why; }
    }
    // --- v73: three details of contracts, services and packages join the change log, so going back in time covers them too. ---
    if (UserVersion(db) < 73) {
        bool ok = executeQuery("BEGIN IMMEDIATE;");
        if (ok) { ensureAuditTriggers();
            for (const char* t : { "contract_service_split", "service_partner", "package_line_payout" })
                if (ok && TableExists(db, t)) ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) SELECT '") + t + "', rowid, 'BASELINE', NULL, " +
                                          JsonRowExpr(db, t, "") + ", 'db', 'migration v73', 'Μπαίνουν στο ιστορικό' FROM " + t + ";"); }
        if (ok) ok = executeQuery("PRAGMA user_version = 73; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v73) απέτυχε: " + why; }
    }
    // --- v74: a job for the Εκκαθάριση is a charge AND a partner (it was the charge alone), so an installment of a contract done by
    //     several partners is one job for each, over their part of it (settle_terms.part). The products taken from the store are a
    //     deduction the program writes itself (settle_costs.source = 'store'; settle_terms.store_auto = 0 once the user changes it).
    //     An Εκκαθάριση can be undone: its rows may be deleted while it is not closed and nothing of it was paid. ---
    if (UserVersion(db) < 74) {
        bool ok = executeQuery("BEGIN IMMEDIATE;") && executeQuery(R"(
            DROP TRIGGER IF EXISTS trg_settlement_lines_fixed; DROP TRIGGER IF EXISTS trg_settlement_lines_no_delete;
            DROP TRIGGER IF EXISTS trg_settlements_no_delete;
            DROP TRIGGER IF EXISTS trg_settle_terms_settled_upd; DROP TRIGGER IF EXISTS trg_settle_terms_settled_del;
            DROP TRIGGER IF EXISTS trg_settle_costs_settled_ins; DROP TRIGGER IF EXISTS trg_settle_costs_settled_upd; DROP TRIGGER IF EXISTS trg_settle_costs_settled_del;
            DROP TRIGGER IF EXISTS trg_charge_settled_update; DROP TRIGGER IF EXISTS trg_charge_settled_delete;
            CREATE TABLE settle_terms_v74 (
                id          INTEGER PRIMARY KEY,
                charge_id   INTEGER NOT NULL REFERENCES charges(id) ON DELETE CASCADE,
                partner_id  INTEGER NOT NULL REFERENCES partners(id),
                partner_pct REAL NOT NULL CHECK (partner_pct >= 0 AND partner_pct <= 100),
                vat_rate    REAL NOT NULL DEFAULT 24 CHECK (vat_rate >= 0 AND vat_rate <= 100),
                part        REAL CHECK (part > 0),                 -- of the charge's amount, theirs to split with us (NULL: all of it)
                store_auto  INTEGER NOT NULL DEFAULT 1 CHECK (store_auto IN (0,1)),
                created_at  TEXT NOT NULL DEFAULT (datetime('now')),
                UNIQUE (charge_id, partner_id)
            );
            INSERT INTO settle_terms_v74 (id, charge_id, partner_id, partner_pct, vat_rate, store_auto, created_at)
                SELECT charge_id, charge_id, partner_id, partner_pct, vat_rate, NOT EXISTS (SELECT 1 FROM settle_costs k WHERE k.charge_id = t.charge_id), created_at FROM settle_terms t;
            CREATE TABLE settle_costs_v74 (
                id         INTEGER PRIMARY KEY AUTOINCREMENT,
                charge_id  INTEGER NOT NULL REFERENCES charges(id) ON DELETE CASCADE,
                partner_id INTEGER NOT NULL REFERENCES partners(id),
                reason     TEXT NOT NULL,
                amount     REAL NOT NULL CHECK (amount > 0),
                stage      TEXT NOT NULL DEFAULT 'before_split' CHECK (stage IN ('before_vat','before_split','after_split')),
                source     TEXT                                    -- 'store': written by the program from the store's moves
            );
            INSERT INTO settle_costs_v74 (id, charge_id, partner_id, reason, amount, stage)
                SELECT k.id, k.charge_id, t.partner_id, k.reason, k.amount, k.stage FROM settle_costs k JOIN settle_terms t ON t.charge_id = k.charge_id;
            CREATE TABLE settlement_lines_v74 (
                id             INTEGER PRIMARY KEY AUTOINCREMENT,
                settlement_id  INTEGER NOT NULL REFERENCES settlements(id),
                charge_id      INTEGER NOT NULL REFERENCES charges(id),
                partner_id     INTEGER NOT NULL REFERENCES partners(id),
                cutoff_date    TEXT NOT NULL CHECK (cutoff_date IS date(cutoff_date)),
                partner_pct    REAL NOT NULL, vat_rate REAL NOT NULL,
                gross REAL NOT NULL, net REAL NOT NULL, vat REAL NOT NULL,
                ded_before_vat REAL NOT NULL DEFAULT 0, ded_before_split REAL NOT NULL, ded_after_split REAL NOT NULL,
                partner_share REAL NOT NULL, partner_vat REAL NOT NULL, payable REAL NOT NULL, our_profit REAL NOT NULL,
                cost_charge_id INTEGER REFERENCES charges(id),
                UNIQUE (charge_id, partner_id)
            );
            INSERT INTO settlement_lines_v74 (id, settlement_id, charge_id, partner_id, cutoff_date, partner_pct, vat_rate, gross, net, vat, ded_before_vat, ded_before_split, ded_after_split,
                                              partner_share, partner_vat, payable, our_profit, cost_charge_id)
                SELECT l.id, l.settlement_id, l.charge_id, se.partner_id, l.cutoff_date, l.partner_pct, l.vat_rate, l.gross, l.net, l.vat, l.ded_before_vat, l.ded_before_split, l.ded_after_split,
                       l.partner_share, l.partner_vat, l.payable, l.our_profit, l.cost_charge_id FROM settlement_lines l JOIN settlements se ON se.id = l.settlement_id;
            DROP TABLE settle_terms; DROP TABLE settle_costs; DROP TABLE settlement_lines;
            ALTER TABLE settle_terms_v74 RENAME TO settle_terms;
            ALTER TABLE settle_costs_v74 RENAME TO settle_costs;
            ALTER TABLE settlement_lines_v74 RENAME TO settlement_lines;
            CREATE INDEX idx_settle_terms_partner ON settle_terms(partner_id);
            CREATE INDEX idx_settle_costs_charge ON settle_costs(charge_id, partner_id);
            CREATE INDEX idx_settlement_lines_settlement ON settlement_lines(settlement_id);
            CREATE INDEX idx_settlement_lines_cost ON settlement_lines(cost_charge_id);
            CREATE TRIGGER trg_settlement_lines_fixed BEFORE UPDATE ON settlement_lines
            BEGIN SELECT RAISE(ABORT, 'Οι γραμμές μιας εκκαθάρισης δεν αλλάζουν'); END;
            CREATE TRIGGER trg_settlement_lines_no_delete BEFORE DELETE ON settlement_lines
            WHEN EXISTS (SELECT 1 FROM settlements WHERE id = OLD.settlement_id AND status = 'closed') OR EXISTS (SELECT 1 FROM charges WHERE id = OLD.cost_charge_id AND amount_paid > 0.005)
            BEGIN SELECT RAISE(ABORT, 'Η εκκαθάριση έκλεισε ή ο συνεργάτης πληρώθηκε: οι γραμμές της δεν διαγράφονται'); END;
            CREATE TRIGGER trg_settlements_no_delete BEFORE DELETE ON settlements
            WHEN OLD.status = 'closed' OR EXISTS (SELECT 1 FROM settlement_lines WHERE settlement_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Μια εκκαθάριση με δουλειές ή κλειστή δεν διαγράφεται'); END;
            CREATE TRIGGER trg_settle_terms_settled_upd BEFORE UPDATE ON settle_terms
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.charge_id AND partner_id = OLD.partner_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι όροι της δεν αλλάζουν'); END;
            CREATE TRIGGER trg_settle_terms_settled_del BEFORE DELETE ON settle_terms
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.charge_id AND partner_id = OLD.partner_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι όροι της δεν αλλάζουν'); END;
            CREATE TRIGGER trg_settle_costs_settled_ins BEFORE INSERT ON settle_costs
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = NEW.charge_id AND partner_id = NEW.partner_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι κρατήσεις της δεν αλλάζουν'); END;
            CREATE TRIGGER trg_settle_costs_settled_upd BEFORE UPDATE ON settle_costs
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.charge_id AND partner_id = OLD.partner_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι κρατήσεις της δεν αλλάζουν'); END;
            CREATE TRIGGER trg_settle_costs_settled_del BEFORE DELETE ON settle_costs
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.charge_id AND partner_id = OLD.partner_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι κρατήσεις της δεν αλλάζουν'); END;
            CREATE TRIGGER trg_charge_settled_update BEFORE UPDATE OF amount_due, user_id, service_id, direction ON charges
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.id)
             AND (CAST(ROUND(NEW.amount_due*100) AS INTEGER) IS NOT CAST(ROUND(OLD.amount_due*100) AS INTEGER) OR NEW.user_id IS NOT OLD.user_id
                  OR NEW.service_id IS NOT OLD.service_id OR NEW.direction IS NOT OLD.direction)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί με τον συνεργάτη - δεν αλλάζει'); END;
            CREATE TRIGGER trg_charge_settled_delete BEFORE DELETE ON charges
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί με τον συνεργάτη - δεν διαγράφεται'); END;
        )");
        if (ok) { ensureAuditTriggers();
            for (const char* t : { "settle_terms", "settle_costs", "settlement_lines" })
                if (ok) ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) SELECT '") + t + "', rowid, 'BASELINE', NULL, " +
                                          JsonRowExpr(db, t, "") + ", 'db', 'migration v74', 'Εκκαθάριση ανά συνεργάτη' FROM " + t + ";"); }
        if (ok) ok = executeQuery("PRAGMA user_version = 74; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v74) απέτυχε: " + why; }
    }
    // --- v75: a contract comes to the Εκκαθάριση once, when it is over (all of it paid, or cancelled with nothing owed): one job for
    //     each service and partner, over what was collected for it (settle_terms.contract_id / service_id / part; charge_id is then
    //     its last installment). The products a job took are only suggestions, so a deduction may say which one it is (item_id).
    //     Deductions and lines name their job (job_id). A plain job's id is its charge's id; a contract's start at kContractJobs. ---
    if (UserVersion(db) < 75) {
        bool ok = executeQuery("BEGIN IMMEDIATE;") && executeQuery(R"(
            DROP TRIGGER IF EXISTS trg_settlement_lines_fixed; DROP TRIGGER IF EXISTS trg_settlement_lines_no_delete;
            DROP TRIGGER IF EXISTS trg_settlements_no_delete;
            DROP TRIGGER IF EXISTS trg_settle_terms_settled_upd; DROP TRIGGER IF EXISTS trg_settle_terms_settled_del;
            DROP TRIGGER IF EXISTS trg_settle_costs_settled_ins; DROP TRIGGER IF EXISTS trg_settle_costs_settled_upd; DROP TRIGGER IF EXISTS trg_settle_costs_settled_del;
            DROP TRIGGER IF EXISTS trg_charge_settled_update; DROP TRIGGER IF EXISTS trg_charge_settled_delete;
            CREATE TABLE settle_terms_v75 (
                id          INTEGER PRIMARY KEY,
                charge_id   INTEGER NOT NULL REFERENCES charges(id) ON DELETE CASCADE,
                partner_id  INTEGER NOT NULL REFERENCES partners(id),
                partner_pct REAL NOT NULL CHECK (partner_pct >= 0 AND partner_pct <= 100),
                vat_rate    REAL NOT NULL DEFAULT 24 CHECK (vat_rate >= 0 AND vat_rate <= 100),
                contract_id INTEGER REFERENCES contracts(id),
                service_id  INTEGER REFERENCES services(id),
                part        REAL CHECK (part > 0),                 -- a contract's job: what was collected for it (NULL: the whole charge)
                created_at  TEXT NOT NULL DEFAULT (datetime('now')),
                UNIQUE (contract_id, service_id, partner_id)
            );
            INSERT INTO settle_terms_v75 (id, charge_id, partner_id, partner_pct, vat_rate, contract_id, service_id, part, created_at)
                SELECT CASE WHEN t.part IS NULL THEN t.charge_id ELSE 1000000000 + t.id END, t.charge_id, t.partner_id, t.partner_pct, t.vat_rate,
                       CASE WHEN t.part IS NULL THEN NULL ELSE c.contract_id END, CASE WHEN t.part IS NULL THEN NULL ELSE c.service_id END, t.part, t.created_at
                FROM settle_terms t JOIN charges c ON c.id = t.charge_id
                WHERE t.part IS NULL OR EXISTS (SELECT 1 FROM settlement_lines l WHERE l.charge_id = t.charge_id AND l.partner_id = t.partner_id);
            CREATE TABLE settle_costs_v75 (
                id      INTEGER PRIMARY KEY AUTOINCREMENT,
                job_id  INTEGER NOT NULL REFERENCES settle_terms(id) ON DELETE CASCADE,
                reason  TEXT NOT NULL,
                amount  REAL NOT NULL CHECK (amount > 0),
                stage   TEXT NOT NULL DEFAULT 'before_split' CHECK (stage IN ('before_vat','before_split','after_split')),
                item_id INTEGER REFERENCES store_items(id)         -- the store's product it stands for, if any
            );
            INSERT INTO settle_costs_v75 (id, job_id, reason, amount, stage)
                SELECT k.id, n.id, k.reason, k.amount, k.stage FROM settle_costs k JOIN settle_terms_v75 n ON n.charge_id = k.charge_id AND n.partner_id = k.partner_id
                WHERE k.source IS NULL OR EXISTS (SELECT 1 FROM settlement_lines l WHERE l.charge_id = k.charge_id AND l.partner_id = k.partner_id);
            CREATE TABLE settlement_lines_v75 (
                id             INTEGER PRIMARY KEY AUTOINCREMENT,
                settlement_id  INTEGER NOT NULL REFERENCES settlements(id),
                job_id         INTEGER NOT NULL UNIQUE REFERENCES settle_terms(id),
                charge_id      INTEGER NOT NULL REFERENCES charges(id),
                partner_id     INTEGER NOT NULL REFERENCES partners(id),
                cutoff_date    TEXT NOT NULL CHECK (cutoff_date IS date(cutoff_date)),
                partner_pct    REAL NOT NULL, vat_rate REAL NOT NULL,
                gross REAL NOT NULL, net REAL NOT NULL, vat REAL NOT NULL,
                ded_before_vat REAL NOT NULL DEFAULT 0, ded_before_split REAL NOT NULL, ded_after_split REAL NOT NULL,
                partner_share REAL NOT NULL, partner_vat REAL NOT NULL, payable REAL NOT NULL, our_profit REAL NOT NULL,
                cost_charge_id INTEGER REFERENCES charges(id)
            );
            INSERT INTO settlement_lines_v75 (id, settlement_id, job_id, charge_id, partner_id, cutoff_date, partner_pct, vat_rate, gross, net, vat, ded_before_vat, ded_before_split, ded_after_split,
                                              partner_share, partner_vat, payable, our_profit, cost_charge_id)
                SELECT l.id, l.settlement_id, n.id, l.charge_id, l.partner_id, l.cutoff_date, l.partner_pct, l.vat_rate, l.gross, l.net, l.vat, l.ded_before_vat, l.ded_before_split, l.ded_after_split,
                       l.partner_share, l.partner_vat, l.payable, l.our_profit, l.cost_charge_id
                FROM settlement_lines l LEFT JOIN settle_terms_v75 n ON n.charge_id = l.charge_id AND n.partner_id = l.partner_id;
            DROP TABLE settle_terms; DROP TABLE settle_costs; DROP TABLE settlement_lines;
            ALTER TABLE settle_terms_v75 RENAME TO settle_terms;
            ALTER TABLE settle_costs_v75 RENAME TO settle_costs;
            ALTER TABLE settlement_lines_v75 RENAME TO settlement_lines;
            CREATE INDEX idx_settle_terms_partner ON settle_terms(partner_id);
            CREATE INDEX idx_settle_terms_charge ON settle_terms(charge_id);
            CREATE INDEX idx_settle_costs_job ON settle_costs(job_id);
            CREATE INDEX idx_settlement_lines_settlement ON settlement_lines(settlement_id);
            CREATE INDEX idx_settlement_lines_charge ON settlement_lines(charge_id);
            CREATE INDEX idx_settlement_lines_cost ON settlement_lines(cost_charge_id);
            CREATE TRIGGER trg_settlement_lines_fixed BEFORE UPDATE ON settlement_lines
            BEGIN SELECT RAISE(ABORT, 'Οι γραμμές μιας εκκαθάρισης δεν αλλάζουν'); END;
            CREATE TRIGGER trg_settlement_lines_no_delete BEFORE DELETE ON settlement_lines
            WHEN EXISTS (SELECT 1 FROM settlements WHERE id = OLD.settlement_id AND status = 'closed') OR EXISTS (SELECT 1 FROM charges WHERE id = OLD.cost_charge_id AND amount_paid > 0.005)
            BEGIN SELECT RAISE(ABORT, 'Η εκκαθάριση έκλεισε ή ο συνεργάτης πληρώθηκε: οι γραμμές της δεν διαγράφονται'); END;
            CREATE TRIGGER trg_settlements_no_delete BEFORE DELETE ON settlements
            WHEN OLD.status = 'closed' OR EXISTS (SELECT 1 FROM settlement_lines WHERE settlement_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Μια εκκαθάριση με δουλειές ή κλειστή δεν διαγράφεται'); END;
            CREATE TRIGGER trg_settle_terms_settled_upd BEFORE UPDATE ON settle_terms WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE job_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι όροι της δεν αλλάζουν'); END;
            CREATE TRIGGER trg_settle_terms_settled_del BEFORE DELETE ON settle_terms WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE job_id = OLD.id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι όροι της δεν αλλάζουν'); END;
            CREATE TRIGGER trg_settle_costs_settled_ins BEFORE INSERT ON settle_costs WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE job_id = NEW.job_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι κρατήσεις της δεν αλλάζουν'); END;
            CREATE TRIGGER trg_settle_costs_settled_upd BEFORE UPDATE ON settle_costs WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE job_id = OLD.job_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι κρατήσεις της δεν αλλάζουν'); END;
            CREATE TRIGGER trg_settle_costs_settled_del BEFORE DELETE ON settle_costs WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE job_id = OLD.job_id)
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί: οι κρατήσεις της δεν αλλάζουν'); END;
            CREATE TRIGGER trg_charge_settled_update BEFORE UPDATE OF amount_due, user_id, service_id, direction ON charges
            WHEN (CAST(ROUND(NEW.amount_due*100) AS INTEGER) IS NOT CAST(ROUND(OLD.amount_due*100) AS INTEGER) OR NEW.user_id IS NOT OLD.user_id
                  OR NEW.service_id IS NOT OLD.service_id OR NEW.direction IS NOT OLD.direction)
             AND (EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.id)
                  OR (OLD.direction = 'in' AND EXISTS (SELECT 1 FROM settle_terms t JOIN settlement_lines l ON l.job_id = t.id WHERE t.contract_id = OLD.contract_id)))
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί με τον συνεργάτη - δεν αλλάζει'); END;
            CREATE TRIGGER trg_charge_settled_delete BEFORE DELETE ON charges
            WHEN EXISTS (SELECT 1 FROM settlement_lines WHERE charge_id = OLD.id)
                 OR (OLD.direction = 'in' AND EXISTS (SELECT 1 FROM settle_terms t JOIN settlement_lines l ON l.job_id = t.id WHERE t.contract_id = OLD.contract_id))
            BEGIN SELECT RAISE(ABORT, 'Η δουλειά έχει εκκαθαριστεί με τον συνεργάτη - δεν διαγράφεται'); END;
        )");
        if (ok) { renewAuditTriggers();      // in order again where going back in time had left them behind the others
            for (const char* t : { "settle_terms", "settle_costs", "settlement_lines" })
                if (ok) ok = executeQuery(std::string("INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) SELECT '") + t + "', rowid, 'BASELINE', NULL, " +
                                          JsonRowExpr(db, t, "") + ", 'db', 'migration v75', 'Εκκαθάριση σύμβασης μία φορά, ανά υπηρεσία και συνεργάτη' FROM " + t + ";"); }
        if (ok) ok = executeQuery("PRAGMA user_version = 75; COMMIT;");
        if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK;"); lastError_ = "Η αναβάθμιση της βάσης (v75) απέτυχε: " + why; }
    }
    // Repair: v55 and v57 were once placed after v56 / v58, so a database could pass them by; both are safe to run again.
    executeQuery("DROP INDEX IF EXISTS idx_bill_line_pays_reason;");
    executeQuery("CREATE TABLE IF NOT EXISTS contract_service_split (contract_id INTEGER NOT NULL REFERENCES contracts(id), service_id INTEGER NOT NULL REFERENCES services(id), "
                 "amount REAL NOT NULL, PRIMARY KEY (contract_id, service_id));");
    setupReceiptWatch();
    // Every REFERENCES in the schema is enforced from here on (after the migrations, which reshape tables).
    executeQuery("PRAGMA foreign_keys = ON;");

    executeQuery("CREATE INDEX IF NOT EXISTS idx_joint_shares_user ON joint_shares(user_id);");
    // the history cube reads only these columns of a date range: with them all in one index it never opens the rows themselves
    // (about 3x faster on a big database); package lines («Πακέτο: ...») have a small index of their own
    executeQuery("CREATE INDEX IF NOT EXISTS idx_charges_cube ON charges(charge_date, direction, status, user_id, service_id, amount_due, batch_id, contract_id);");
    executeQuery("CREATE INDEX IF NOT EXISTS idx_charges_pkgline ON charges(charge_date) WHERE notes LIKE 'Πακέτο: %';");

    // A scheduled bill falls due on its date: from then on it is owed like any other (every screen tells "due" from
    // "scheduled" by the status, so the status must follow the calendar). Bills already settled with an issued receipt
    // keep their status (the database does not let them change).
    refreshDueCharges();

    // Audit triggers must exist and be exactly ours. After a schema migration they are regenerated as part of
    // it; on a plain start any difference means someone dropped or altered them -> restore, record it, warn.
    {
        bool migratedNow = versionAtOpen < 13;
        int restored = ensureAuditTriggers();
        if (restored > 0 && !migratedNow) {
            logAction("audit", 0, "TRIGGERS_RESTORED", "", "{\"count\": " + std::to_string(restored) + "}", "db");
            lastError_ = "Ο μηχανισμός καταγραφής ιστορικού είχε αφαιρεθεί ή αλλοιωθεί και αποκαταστάθηκε (" +
                         std::to_string(restored) + "). Ελέγξτε το ιστορικό αλλαγών.";
        }
        // Startup stays fast at any size: the chain since the last daily checkpoint is verified now; the full
        // check (every entry + every live row) runs on its own read-only connection in the background and
        // reports through the same error banner when it finds something.
        std::string quick = QuickAuditCheck(db, dbPath_);
        if (!quick.empty()) lastError_ = "Έλεγχος ακεραιότητας ιστορικού: " + quick;
        writeAuditAnchor();
        std::string pathCopy = dbPath_;
        bgVerify_ = std::thread([this, pathCopy] {
            sqlite3* ro = nullptr;
            if (sqlite3_open_v2(pathCopy.c_str(), &ro, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) { sqlite3_close(ro); return; }
            sqlite3_busy_timeout(ro, 5000);
            bgDb_.store(ro);
            AuditCheck chk = VerifyAudit(ro, pathCopy);
            bgDb_.store(nullptr);
            sqlite3_close(ro);
            if (!chk.ok) {
                std::lock_guard<std::mutex> lk(bgMutex_);
                bgMessage_ = "Έλεγχος ακεραιότητας ιστορικού: " + chk.problems.front() +
                             (chk.problems.size() > 1 ? " (+" + std::to_string(chk.problems.size() - 1) + " ακόμη)" : "");
            }
        });
    }

    greekHeaders["users"] = {"ΚΩΔ", "ΟΝΟΜΑ", "ΤΗΛ", "ΗΜ/ΝΙΑ ΔΗΜ.", "ΕΙΔ. ΚΩΔ.", "ΚΩΔ ΔΙΑΜΕΡΙΣΜΑΤΟΣ"};
    greekHeaders["buildings"] = {"ΚΩΔ", "ΔΙΕΥΘΥΝΣΗ", "ΠΕΡΙΟΧΗ", "ΤΚ", "ΑΦΜ", "ΗΜ/ΝΙΑ ΔΗΜ."};
    greekHeaders["apartments"] = {"ΚΩΔ", "ΚΩΔ ΚΤΙΡΙΟΥ", "ΔΙΑΜΕΡΙΣΜΑ"};
    greekHeaders["services"] = {"ΚΩΔ ΥΠΗΡ.", "ΠΕΡΙΓΡΑΦΗ", "ΣΗΜΕΙΩΣΕΙΣ", "ΗΜ/ΝΙΑ ΔΗΜ."};
    greekHeaders["service_users"] = {"ΚΩΔ ΥΠΗΡ.", "ΚΩΔ ΧΡΗΣΤΗ"};
    greekHeaders["charges"] = {"ΚΩΔ", "ΚΩΔ ΥΠΗΡ.", "ΚΩΔ ΧΡΗΣΤΗ", "ΚΩΔ ΔΙΑΜ.", "ΗΜ/ΝΙΑ", "ΟΦΕΙΛΗ", "ΠΛΗΡΩΘΗΚΑΝ", "ΥΠΟΛΟΙΠΟ",
                               "ΚΑΤΑΣΤΑΣΗ", "ΤΥΠΟΣ", "ΣΧΟΛΙΑ", "ΗΜ/ΝΙΑ ΕΠΙΛΥΣΗΣ", "ΕΠΙΛΥΘΗΚΕ (UTC)", "ΚΑΤΑΧΩΡΗΘΗΚΕ (UTC)", "ΟΜΑΔΑ"};
    greekHeaders["payments"] = {"ΚΩΔ", "ΚΩΔ ΧΡΗΣΤΗ", "ΗΜ/ΝΙΑ", "ΠΟΣΟ", "ΤΥΠΟΣ", "ΤΡΟΠΟΣ", "ΑΝΑΦΟΡΑ", "ΣΧΟΛΙΑ", "ΚΩΔ ΑΠΟΔΕΙΞΗΣ",
                                "ΟΜΑΔΑ", "ΑΡΧΙΚΗ ΓΡΑΜΜΗ", "ΚΑΤΑΧΩΡΗΘΗΚΕ (UTC)"};
    greekHeaders["allocations"] = {"ΚΩΔ", "ΚΩΔ ΠΛΗΡΩΜΗΣ", "ΚΩΔ ΧΡΕΩΣΗΣ", "ΠΟΣΟ", "ΚΑΤΑΧΩΡΗΘΗΚΕ (UTC)"};
    greekHeaders["master_services"] = {"ΚΩΔ", "ΕΤΙΚΕΤΑ", "ΗΜ/ΝΙΑ ΔΗΜ."};
    greekHeaders["master_service_components"] = {"ΚΩΔ ΠΑΚΕΤΟΥ", "ΚΩΔ ΥΠΗΡ."};
    greekHeaders["receipts"] = {"ΚΩΔ", "ΣΕΙΡΑ", "ΑΡΙΘΜΟΣ", "ΗΜ/ΝΙΑ ΕΚΔ.", "ΚΩΔ ΧΡΗΣΤΗ", "ΚΩΔ ΚΤΙΡΙΟΥ", "ΣΥΝΟΛΟ",
                                "ΤΡΟΠΟΣ", "ΚΩΔ. RF", "ΑΡ. ΧΑΡΤΙΝΗΣ", "ΤΡΑΠ. ΑΝΑΦΟΡΑ", "ΣΗΜΕΙΩΣΕΙΣ", "ΚΑΤΑΣΤΑΣΗ",
                                "ΑΙΤΙΑ ΑΚΥΡΩΣΗΣ", "ΑΚΥΡΩΘΗΚΕ ΣΤΙΣ", "ΗΜ/ΝΙΑ ΔΗΜ."};
    greekHeaders["notes"] = {"ΚΩΔ", "ΤΙΤΛΟΣ", "ΠΕΡΙΕΧΟΜΕΝΟ", "ΗΜ/ΝΙΑ ΔΗΜ.", "ΥΠΕΝΘΥΜΙΣΗ"};
}

SqliteConn::~SqliteConn() {
    if (sqlite3* ro = bgDb_.load()) sqlite3_interrupt(ro);     // stop a background check still running
    if (bgVerify_.joinable()) bgVerify_.join();
    if (db) sqlite3_close(db);
}

double SqliteConn::costOf(int serviceId) {
    sqlite3_stmt* st = nullptr; double v = 0.0;
    if (sqlite3_prepare_v2(db, "SELECT cost FROM service_costs WHERE service_id=?", -1, &st, nullptr) != SQLITE_OK) return 0.0;
    sqlite3_bind_int(st, 1, serviceId);
    if (sqlite3_step(st) == SQLITE_ROW) v = RoundMoney(sqlite3_column_double(st, 0));
    sqlite3_finalize(st);
    return v;
}
double SqliteConn::getServiceCost(int serviceId) { return costOf(serviceId); }
bool SqliteConn::setServiceCost(int serviceId, double cost) {
    cost = RoundMoney(cost);
    sqlite3_stmt* st = nullptr;
    if (cost <= 0.0) sqlite3_prepare_v2(db, "DELETE FROM service_costs WHERE service_id=?", -1, &st, nullptr);
    else sqlite3_prepare_v2(db, "INSERT INTO service_costs (service_id, cost) VALUES (?1, ?2) ON CONFLICT(service_id) DO UPDATE SET cost = ?2", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, serviceId);
    if (cost > 0.0) sqlite3_bind_double(st, 2, cost);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE;
}

std::string SqliteConn::codeOf(int serviceId) {
    sqlite3_stmt* st = nullptr; std::string v;
    sqlite3_prepare_v2(db, "SELECT COALESCE(code,'') FROM services WHERE id=?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, serviceId);
    if (sqlite3_step(st) == SQLITE_ROW) v = ColText(st, 0);
    sqlite3_finalize(st);
    return v;
}

double SqliteConn::priceOf(int serviceId) {
    sqlite3_stmt* st = nullptr; double v = 0.0;
    sqlite3_prepare_v2(db, "SELECT COALESCE(suggested_price,0) FROM services WHERE id=?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, serviceId);
    if (sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_double(st, 0);
    sqlite3_finalize(st);
    return v;
}

bool SqliteConn::executeQuery(const std::string& sql) {
    char* errMsg = nullptr;
    int rc = sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &errMsg);
    if(rc != SQLITE_OK) { std::cerr << "SQL Error: " << errMsg << std::endl; lastError_ = errMsg ? errMsg : "SQL error"; sqlite3_free(errMsg); return false; }
    return true;
}

void SqliteConn::logAction(const std::string& table, int recordId, const std::string& action, const std::string& oldData, const std::string& newData, const std::string& category) {
    std::string sql = "INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                      "VALUES (?, ?, ?, ?, ?, ?, app_actor(), app_reason())";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, table.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt, 2, recordId);
    sqlite3_bind_text(stmt, 3, action.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 4, oldData.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 5, newData.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 6, category.c_str(), -1, SQLITE_STATIC);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

// --- USERS ---
// Every read goes through kUserSelect / MapUserRow (top of file), so a client's
// address / area / ΤΚ are his own (own_address...), or the ones of his apartment's building, or (a building client) its
// building's (USER_ADDR_SQL...). Writes keep a building's on the building and anyone else's on the users row.

std::vector<User> SqliteConn::searchUsers(const std::string& query, int offset, int limit) {
    std::vector<User> results;
    // Free-text: what identifies a client AND where they live (location columns
    // belong to the building/apartment now, reached through the join).
    std::string sql = std::string(kUserSelect) +
        "WHERE NOT EXISTS (SELECT 1 FROM user_deletions d WHERE d.user_id = u.id) AND (u.full_name LIKE '%' || ?1 || '%' OR u.phone LIKE '%' || ?1 || '%' "
        "   OR u.special_code LIKE '%' || ?1 || '%' OR a.label LIKE '%' || ?1 || '%' "
        "   OR " USER_ADDR_SQL " LIKE '%' || ?1 || '%' OR " USER_AREA_SQL " LIKE '%' || ?1 || '%' "
        "   OR " USER_TK_SQL " LIKE '%' || ?1 || '%') "
        "ORDER BY u.id LIMIT ?2 OFFSET ?3";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, query.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, limit);
    sqlite3_bind_int(stmt, 3, offset);
    while (sqlite3_step(stmt) == SQLITE_ROW) results.push_back(MapUserRow(stmt));
    sqlite3_finalize(stmt);
    return results;
}

// Multi-field AND search for the Αναζήτηση tab: each NON-EMPTY field of `criteria`
// becomes one AND-ed case-insensitive LIKE clause (LOWER() on both sides, matching
// how the rest of the app treats Greek text -- SQLite's built-in LIKE case-folding
// is ASCII-only). address/area/postal_code/apartment are matched against the
// client's building/apartment through the join. Parameterized: every user-supplied
// value is bound via '?', never concatenated into the SQL text.
std::vector<User> SqliteConn::advancedSearchUsers(const User& criteria, const std::string& idQuery) {
    std::vector<User> results;
    std::string sql = std::string(kUserSelect) + "WHERE NOT EXISTS (SELECT 1 FROM user_deletions d WHERE d.user_id = u.id)";
    std::vector<std::string> binds;
    auto addClause = [&](const char* col, const std::string& val) {
        if (val.empty()) return;
        sql += std::string(" AND LOWER(") + col + ") LIKE '%' || LOWER(?) || '%'";
        binds.push_back(val);
    };
    addClause("CAST(u.id AS TEXT)", idQuery);
    addClause("u.full_name", criteria.full_name);
    addClause("u.phone", criteria.phone);
    addClause(USER_ADDR_SQL, criteria.address);
    addClause(USER_AREA_SQL, criteria.area);
    addClause(USER_TK_SQL, criteria.postal_code);
    addClause("a.label", criteria.apartment);
    addClause("u.special_code", criteria.special_code);
    sql += " ORDER BY u.full_name LIMIT 2000";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    for (size_t i = 0; i < binds.size(); i++) sqlite3_bind_text(stmt, (int)i + 1, binds[i].c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) results.push_back(MapUserRow(stmt));
    sqlite3_finalize(stmt);
    return results;
}

static void BindApartment(sqlite3_stmt* stmt, int idx, int apartmentId) {
    if (apartmentId < 0) sqlite3_bind_null(stmt, idx);
    else sqlite3_bind_int(stmt, idx, apartmentId);
}

bool SqliteConn::addUser(const User& u) {
    if (u.kind == "building") {     // a building client: create the building; its client row follows (trigger)
        if (!savepoint("add_bclient")) return false;
        Building b; b.address = !u.address.empty() ? u.address : u.full_name; b.afm = u.afm; b.area = u.area; b.postal_code = u.postal_code;
        int bid = addBuilding(b);
        sqlite3_stmt* st = nullptr;
        bool ok = bid > 0 && sqlite3_prepare_v2(db, "UPDATE users SET phone = ?, email = ?, special_code = ?, code = ?, extra_json = ?, manager_name = ?, full_name = ? WHERE client_building_id = ?", -1, &st, nullptr) == SQLITE_OK;
        if (ok) {
            sqlite3_bind_text(st, 1, u.phone.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, u.email.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(st, 3, u.special_code.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(st, 4, u.code.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 5, u.extra_json.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(st, 6, u.manager_name.c_str(), -1, SQLITE_TRANSIENT);
            const std::string name = !u.full_name.empty() ? u.full_name : b.address;
            sqlite3_bind_text(st, 7, name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 8, bid);
            ok = sqlite3_step(st) == SQLITE_DONE;
        }
        sqlite3_finalize(st);
        if (!ok || !release("add_bclient")) { rollbackTo("add_bclient"); return false; }
        return true;
    }
    std::string sql = "INSERT INTO users (full_name, phone, special_code, apartment_id, kind, email, afm, code, extra_json, manager_name, own_address, own_area, own_postal_code) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, u.full_name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, u.phone.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, u.special_code.c_str(), -1, SQLITE_TRANSIENT);
    BindApartment(stmt, 4, u.kind == "building" ? -1 : u.apartment_id);
    std::string kind = (u.kind == "business") ? "business" : "person";      // building clients come only with their building
    sqlite3_bind_text(stmt, 5, kind.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, u.email.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 7, u.afm.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 8, u.code.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 9, u.extra_json.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 10, u.manager_name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 11, u.address.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(stmt, 12, u.area.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 13, u.postal_code.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) {
        int newId = (int)sqlite3_last_insert_rowid(db);
        if (u.apartment_id > 0)
            executeQuery("INSERT INTO residencies (user_id, apartment_id, from_date) VALUES (" + std::to_string(newId) + "," + std::to_string(u.apartment_id) + ", date('now','localtime'));");
        return true;
    }
    return false;
}

bool SqliteConn::editUser(int id, const User& u) {
    User old = getUserById(id);
    // a person or a business that is in fact a building: it gets its building (its address); the client stays the same row,
    // with all its charges and history (the client row the new building would make on its own is not kept)
    if (old.kind != "building" && u.kind == "building") {
        if (!savepoint("to_building")) return false;
        Building b; b.address = !u.address.empty() ? u.address : u.full_name; b.afm = u.afm; b.area = u.area; b.postal_code = u.postal_code;
        const int bid = addBuilding(b);
        const std::string sid = std::to_string(id), sb = std::to_string(bid);
        const bool ok = bid > 0
            && executeQuery("DELETE FROM users WHERE client_building_id = " + sb + " AND id <> " + sid + ";")
            && executeQuery("UPDATE users SET kind = 'building', client_building_id = " + sb + ", apartment_id = NULL WHERE id = " + sid + ";")
            && executeQuery("UPDATE residencies SET to_date = date('now','localtime') WHERE user_id = " + sid + " AND to_date IS NULL;");
        if (!ok || !release("to_building")) { rollbackTo("to_building"); return false; }
        old = getUserById(id);
    }
    // the kind of a building client never changes (it belongs to its building); a person can become a business
    std::string kind = old.kind == "building" ? "building" : (u.kind == "business" ? "business" : "person");
    std::string name = u.full_name;
    if (kind == "building" && old.client_building_id > 0) {        // its address (= its name), area, ΤΚ and ΑΦΜ are the building's: change them there
        Building b = getBuildingById(old.client_building_id);
        // the building is its address; the client's name is its own (a name that was just the address follows the address)
        const std::string addr = !u.address.empty() ? u.address : b.address;
        if (b.id > 0 && (b.address != addr || b.afm != u.afm || b.area != u.area || b.postal_code != u.postal_code)) {
            b.address = addr; b.afm = u.afm; b.area = u.area; b.postal_code = u.postal_code; editBuilding(b.id, b);
        }
        if (name.empty() || name == old.address) name = addr;        // no name of its own: called by its building's address
    }
    std::string sql = "UPDATE users SET full_name=?, phone=?, special_code=?, apartment_id=?, kind=?, email=?, afm=?, code=?, extra_json=?, manager_name=?, own_address=?, own_area=?, own_postal_code=? WHERE id=?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, u.phone.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, u.special_code.c_str(), -1, SQLITE_TRANSIENT);
    BindApartment(stmt, 4, kind == "building" ? -1 : u.apartment_id);
    sqlite3_bind_text(stmt, 5, kind.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, u.email.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 7, u.afm.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 8, u.code.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 9, u.extra_json.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 10, u.manager_name.c_str(), -1, SQLITE_TRANSIENT);
    const bool own = kind != "building";                             // a building's are kept on the building
    sqlite3_bind_text(stmt, 11, own ? u.address.c_str() : "", -1, SQLITE_TRANSIENT); sqlite3_bind_text(stmt, 12, own ? u.area.c_str() : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 13, own ? u.postal_code.c_str() : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 14, id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) {
        if (old.apartment_id != u.apartment_id) {          // moved: close the old stay, open the new one
            executeQuery("UPDATE residencies SET to_date = date('now','localtime') WHERE user_id = " + std::to_string(id) + " AND to_date IS NULL;");
            if (u.apartment_id > 0)
                executeQuery("INSERT INTO residencies (user_id, apartment_id, from_date) VALUES (" + std::to_string(id) + "," + std::to_string(u.apartment_id) + ", date('now','localtime'));");
        }
         return true;
    }
    return false;
}

bool SqliteConn::removeUser(int id) {
    if (!userDeletedAt(id).empty()) return true;
    if (getUserById(id).id < 0) { lastError_ = "Ο πελάτης δεν υπάρχει."; return false; }
    {   const User u = getUserById(id);          // a building under management: its management ends first
        if (u.client_building_id > 0 && isBuildingManaged(u.client_building_id)) { lastError_ = "Η πολυκατοικία είναι υπό διαχείριση. Τερματίστε πρώτα τη διαχείριση και μετά διαγράψτε."; return false; } }
    if (!savepoint("rm_user")) return false;
    std::string sid = std::to_string(id);
    for (auto& stay : getResidentStays(id))                       // a resident moves to the past residents, with what he owes noted
        if (stay.active() && !endResident(stay.id, [] { std::time_t t = std::time(nullptr); std::tm tm{}; localtime_s(&tm, &t); char d[16]; std::strftime(d, sizeof(d), "%Y-%m-%d", &tm); return std::string(d); }())) { rollbackTo("rm_user"); return false; }
    bool ok = executeQuery("UPDATE residencies SET to_date = date('now','localtime') WHERE user_id = " + sid + " AND to_date IS NULL;") &&   // his stay ends
              executeQuery("UPDATE users SET apartment_id = NULL WHERE id = " + sid + ";") &&
              executeQuery("INSERT INTO user_deletions (user_id) VALUES (" + sid + ");");                                                      // and when he was deleted
    if (!ok) { rollbackTo("rm_user"); return false; }
    ArchiveDeletion(db, "user", id, getUserById(id).full_name, true, TableRowsJson(db, "users", "id = " + sid));
    return release("rm_user");
}

std::string SqliteConn::userDeletedAt(int id) {
    sqlite3_stmt* st = nullptr; std::string r;
    sqlite3_prepare_v2(db, "SELECT datetime(deleted_at,'localtime') FROM user_deletions WHERE user_id = ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, id);
    if (sqlite3_step(st) == SQLITE_ROW) r = ColText(st, 0);
    sqlite3_finalize(st);
    return r;
}

User SqliteConn::getUserById(int id) {
    User u;
    std::string sql = std::string(kUserSelect) + "WHERE u.id=?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_int(stmt, 1, id);
    if (sqlite3_step(stmt) == SQLITE_ROW) u = MapUserRow(stmt);
    sqlite3_finalize(stmt);
    return u;
}

// --- BUILDINGS & APARTMENTS ---
std::vector<Building> SqliteConn::getBuildings() {
    std::vector<Building> out;
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "SELECT id, address, area, postal_code, afm, created_at FROM buildings ORDER BY address, area, id", -1, &stmt, nullptr);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Building b;
        b.id = sqlite3_column_int(stmt, 0);
        b.address = ColText(stmt, 1);
        b.area = ColText(stmt, 2);
        b.postal_code = ColText(stmt, 3);
        b.afm = ColText(stmt, 4);
        b.created_at = ColText(stmt, 5);
        out.push_back(b);
    }
    sqlite3_finalize(stmt);
    return out;
}

Building SqliteConn::getBuildingById(int id) {
    Building b;
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "SELECT id, address, area, postal_code, afm, created_at FROM buildings WHERE id=?", -1, &stmt, nullptr);
    sqlite3_bind_int(stmt, 1, id);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        b.id = sqlite3_column_int(stmt, 0);
        b.address = ColText(stmt, 1);
        b.area = ColText(stmt, 2);
        b.postal_code = ColText(stmt, 3);
        b.afm = ColText(stmt, 4);
        b.created_at = ColText(stmt, 5);
    }
    sqlite3_finalize(stmt);
    return b;
}

static std::string BuildingToJson(const Building& b) {
    return "{ \"id\": " + std::to_string(b.id) + ", \"address\": \"" + b.address + "\", \"area\": \"" + b.area +
           "\", \"postal_code\": \"" + b.postal_code + "\", \"afm\": \"" + b.afm + "\" }";
}

int SqliteConn::addBuilding(const Building& b) {
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "INSERT INTO buildings (address, area, postal_code, afm) VALUES (?,?,?,?)", -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, b.address.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, b.area.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, b.postal_code.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, b.afm.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return -1;
    int id = (int)sqlite3_last_insert_rowid(db);
    return id;
}

bool SqliteConn::editBuilding(int id, const Building& b) {
    Building old = getBuildingById(id);
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "UPDATE buildings SET address=?, area=?, postal_code=?, afm=? WHERE id=?", -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, b.address.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, b.area.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, b.postal_code.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, b.afm.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 5, id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return false;
    return true;
}

// FK cascades are not enforced in this app, so the cleanup is explicit and runs in
// one transaction: residents of this building's apartments are UNASSIGNED (never
// deleted), then its apartments, then the building itself.
// The rows of `table` matching `where`, as a JSON array (every column, taken from the table itself).
static std::string TableRowsJson(sqlite3* db, const std::string& table, const std::string& where) {
    std::string cols; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, ("PRAGMA table_info(" + table + ")").c_str(), -1, &st, nullptr) != SQLITE_OK) return "[]";
    while (sqlite3_step(st) == SQLITE_ROW) {
        std::string n = (const char*)sqlite3_column_text(st, 1);
        cols += (cols.empty() ? "" : ", ") + std::string("'") + n + "', \"" + n + "\"";
    }
    sqlite3_finalize(st);
    if (cols.empty()) return "[]";
    std::string r = "[]";
    if (sqlite3_prepare_v2(db, ("SELECT COALESCE(json_group_array(json_object(" + cols + ")), '[]') FROM " + table + " WHERE " + where).c_str(), -1, &st, nullptr) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_text(st, 0)) r = (const char*)sqlite3_column_text(st, 0);
        sqlite3_finalize(st);
    }
    return r;
}
// Records a deletion. hidden = true: the row stays in its table and the lists skip it; false: it was removed and the snapshot is what is left.
static void ArchiveDeletion(sqlite3* db, const std::string& entity, int recordId, const std::string& label, bool hidden, const std::string& snapshot) {
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO record_deletions (entity, record_id, label, hidden, snapshot_json) VALUES (?,?,?,?,?)", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, entity.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, recordId);
    sqlite3_bind_text(st, 3, label.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 4, hidden ? 1 : 0);
    sqlite3_bind_text(st, 5, snapshot.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(st); sqlite3_finalize(st);
}
// SQL condition: this row of `entity` is not hidden by a deletion (or the deletion was restored)
static std::string NotHiddenSql(const char* entity, const std::string& idExpr) {
    return std::string("NOT EXISTS (SELECT 1 FROM record_deletions dh WHERE dh.entity = '") + entity + "' AND dh.record_id = " + idExpr + " AND dh.hidden = 1 AND dh.restored_at IS NULL)";
}

bool SqliteConn::removeBuilding(int id) {
    Building old = getBuildingById(id);
    char* err = nullptr;
    std::string sid = std::to_string(id);
    { sqlite3_stmt* mg = nullptr; bool managed = false;
      sqlite3_prepare_v2(db, "SELECT 1 FROM managed_buildings WHERE building_id = ?1 UNION ALL SELECT 1 FROM fund_moves WHERE building_id = ?1 LIMIT 1", -1, &mg, nullptr);
      sqlite3_bind_int(mg, 1, id); managed = sqlite3_step(mg) == SQLITE_ROW; sqlite3_finalize(mg);
      if (managed) { lastError_ = isBuildingManaged(id) ? "Η πολυκατοικία είναι υπό διαχείριση. Τερματίστε πρώτα τη διαχείριση και μετά διαγράψτε."
                                                        : "Η πολυκατοικία έχει ιστορικό διαχείρισης ή κινήσεις αποθεματικού και δεν διαγράφεται."; return false; } }
    const std::string snap = "{\"building\":" + TableRowsJson(db, "buildings", "id = " + sid) + ",\"apartments\":" + TableRowsJson(db, "apartments", "building_id = " + sid) +
                             ",\"residencies\":" + TableRowsJson(db, "residencies", "apartment_id IN (SELECT id FROM apartments WHERE building_id = " + sid + ")") + "}";
    std::string sql =
        "BEGIN;"
        "UPDATE users SET apartment_id = NULL WHERE apartment_id IN (SELECT id FROM apartments WHERE building_id = " + sid + ");"
        "DELETE FROM residencies WHERE apartment_id IN (SELECT id FROM apartments WHERE building_id = " + sid + ");"
        "DELETE FROM apartments WHERE building_id = " + sid + ";"
        // its client stays in the books (its charges reference it) but leaves the lists, like a deleted client
        "INSERT OR IGNORE INTO user_deletions (user_id, note) SELECT id, 'η πολυκατοικία διαγράφηκε' FROM users WHERE client_building_id = " + sid + ";"
        "UPDATE users SET client_building_id = NULL WHERE client_building_id = " + sid + ";"
        "DELETE FROM buildings WHERE id = " + sid + ";"
        "COMMIT;";
    if (sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
        std::cerr << "removeBuilding failed: " << (err ? err : "?") << std::endl;
        lastError_ = err ? err : "removeBuilding failed";
        sqlite3_free(err);
        sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }
    ArchiveDeletion(db, "building", id, old.address, false, snap);
    return true;
}

std::vector<Apartment> SqliteConn::getApartmentsForBuilding(int buildingId) {
    std::vector<Apartment> out;
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "SELECT id, building_id, label, COALESCE(extra_json,'') FROM apartments WHERE building_id=? ORDER BY id", -1, &stmt, nullptr);
    sqlite3_bind_int(stmt, 1, buildingId);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Apartment a;
        a.id = sqlite3_column_int(stmt, 0);
        a.building_id = sqlite3_column_int(stmt, 1);
        a.label = ColText(stmt, 2); a.extra_json = ColText(stmt, 3);
        out.push_back(a);
    }
    sqlite3_finalize(stmt);
    return out;
}

bool SqliteConn::setApartmentExtra(int id, const std::string& extraJson) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "UPDATE apartments SET extra_json = NULLIF(?2,'') WHERE id = ?1", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
    sqlite3_bind_int(st, 1, id); sqlite3_bind_text(st, 2, (extraJson == "{}" ? std::string() : extraJson).c_str(), -1, SQLITE_TRANSIENT);
    const bool ok = sqlite3_step(st) == SQLITE_DONE && sqlite3_changes(db) == 1; if (!ok) lastError_ = "Τα στοιχεία του διαμερίσματος δεν αποθηκεύτηκαν.";
    sqlite3_finalize(st); return ok;
}

int SqliteConn::addApartment(int buildingId, const std::string& label) {
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "INSERT INTO apartments (building_id, label) VALUES (?,?)", -1, &stmt, nullptr);
    sqlite3_bind_int(stmt, 1, buildingId);
    sqlite3_bind_text(stmt, 2, label.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return -1;
    int id = (int)sqlite3_last_insert_rowid(db);
    return id;
}

bool SqliteConn::editApartment(int id, const std::string& label) {
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "UPDATE apartments SET label=? WHERE id=?", -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, label.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return false;
    return true;
}

// Residents are unassigned, not deleted (see removeBuilding).
bool SqliteConn::removeApartment(int id) {
    char* err = nullptr;
    std::string sid = std::to_string(id);
    const std::string snap = "{\"apartment\":" + TableRowsJson(db, "apartments", "id = " + sid) + ",\"residencies\":" + TableRowsJson(db, "residencies", "apartment_id = " + sid) + "}";
    std::string aptLabel;
    { sqlite3_stmt* q = nullptr; sqlite3_prepare_v2(db, "SELECT COALESCE(b.address,'') || ' - ' || a.label FROM apartments a LEFT JOIN buildings b ON b.id = a.building_id WHERE a.id = ?", -1, &q, nullptr);
      sqlite3_bind_int(q, 1, id); if (sqlite3_step(q) == SQLITE_ROW && sqlite3_column_text(q, 0)) aptLabel = (const char*)sqlite3_column_text(q, 0); sqlite3_finalize(q); }
    std::string sql =
        "BEGIN;"
        "UPDATE users SET apartment_id = NULL WHERE apartment_id = " + sid + ";"
        "DELETE FROM residencies WHERE apartment_id = " + sid + ";"
        "DELETE FROM apartments WHERE id = " + sid + ";"
        "COMMIT;";
    if (sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
        std::cerr << "removeApartment failed: " << (err ? err : "?") << std::endl;
        lastError_ = err ? err : "removeApartment failed";
        sqlite3_free(err);
        sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }
    ArchiveDeletion(db, "apartment", id, aptLabel, false, snap);
    return true;
}

// --- APARTMENT HISTORY ---
int SqliteConn::apartmentAt(int userId, int y, int m, int d) {
    if (userId <= 0) return -1;
    char date[16]; std::snprintf(date, sizeof(date), "%04d-%02d-%02d", y, m, d);
    int apt = -1;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT apartment_id FROM residencies WHERE user_id=?1 AND from_date<=?2 AND (to_date IS NULL OR to_date>=?2) "
                           "ORDER BY from_date DESC, id DESC LIMIT 1", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, userId); sqlite3_bind_text(st, 2, date, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) apt = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (apt > 0) return apt;
    // No stay covers the date. Before the client's FIRST recorded stay (e.g. older payments of a client added today):
    // the first stay's apartment. Between two stays or after the last one ended: no apartment (-1), so a charge is
    // never put in an apartment the client did not live in at that date. No history at all: where they live now.
    int first = -1; std::string firstFrom; bool any = false;
    sqlite3_prepare_v2(db, "SELECT apartment_id, from_date FROM residencies WHERE user_id=? ORDER BY from_date, id LIMIT 1", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, userId);
    if (sqlite3_step(st) == SQLITE_ROW) { any = true; first = sqlite3_column_int(st, 0); firstFrom = ColText(st, 1); }
    sqlite3_finalize(st);
    if (any) return std::string(date) < firstFrom ? first : -1;
    sqlite3_prepare_v2(db, "SELECT apartment_id FROM users WHERE id=?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, userId);
    if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL) apt = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return apt;
}

static std::vector<Residency> ReadResidencies(sqlite3* db, const std::string& where, int arg) {
    std::vector<Residency> out;
    sqlite3_stmt* st = nullptr;
    std::string sql = "SELECT id, user_id, apartment_id, from_date, COALESCE(to_date,'') FROM residencies WHERE " + where + " ORDER BY from_date, id";
    sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr);
    sqlite3_bind_int(st, 1, arg);
    while (sqlite3_step(st) == SQLITE_ROW) {
        Residency r;
        r.id = sqlite3_column_int(st, 0); r.user_id = sqlite3_column_int(st, 1); r.apartment_id = sqlite3_column_int(st, 2);
        r.from_date = ColText(st, 3); r.to_date = ColText(st, 4);
        out.push_back(r);
    }
    sqlite3_finalize(st);
    return out;
}
std::vector<Residency> SqliteConn::getResidencies(int apartmentId) { return ReadResidencies(db, "apartment_id=?", apartmentId); }
std::vector<Residency> SqliteConn::getUserResidencies(int userId)  { return ReadResidencies(db, "user_id=?", userId); }

bool SqliteConn::setResidencyHistory(int userId, const std::vector<Residency>& history) {
    char* err = nullptr;
    std::string uid = std::to_string(userId);
    std::string sql = "BEGIN; DELETE FROM residencies WHERE user_id = " + uid + ";";
    int currentApt = -1;
    for (auto& r : history) {
        std::string from = r.from_date.empty() ? "1970-01-01" : r.from_date;
        sql += "INSERT INTO residencies (user_id, apartment_id, from_date, to_date) VALUES (" + uid + "," + std::to_string(r.apartment_id) + ",'" + from + "',"
             + (r.to_date.empty() ? std::string("NULL") : "'" + r.to_date + "'") + ");";
        if (r.to_date.empty()) currentApt = r.apartment_id;
    }
    sql += "UPDATE users SET apartment_id = " + (currentApt > 0 ? std::to_string(currentApt) : std::string("NULL")) + " WHERE id = " + uid + ";";
    sql += "UPDATE charges SET apartment_id = COALESCE(("
           "SELECT r.apartment_id FROM residencies r WHERE r.user_id = charges.user_id "
           "AND r.from_date <= charges.charge_date "
           "AND (r.to_date IS NULL OR r.to_date >= charges.charge_date) "
           "ORDER BY r.from_date DESC, r.id DESC LIMIT 1), apartment_id) WHERE user_id = " + uid +
           // receipted payments keep the apartment printed on their receipt
           " AND NOT EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts rc ON rc.id = rl.receipt_id "
           "                 WHERE rl.charge_id = charges.id AND rc.status = 'issued');COMMIT;";
    if (sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
        lastError_ = err ? err : "setResidencyHistory failed";
        sqlite3_free(err);
        sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }
    return true;
}

std::vector<Payment> SqliteConn::getPaymentsForApartment(int apartmentId) {
    return QueryPayments(db, std::string("SELECT ") + kPaymentCols + " FROM charges p WHERE p.apartment_id = ? ORDER BY p.charge_date, p.id", {apartmentId});
}

std::string SqliteConn::takeLastError() {
    std::string e; e.swap(lastError_);
    if (e.empty()) { std::lock_guard<std::mutex> lk(bgMutex_); e.swap(bgMessage_); }
    if (!e.empty()) errlog::Write("database", e);
    return e;
}

std::string SqliteConn::errorLogPath() { return errlog::Path(); }

void SqliteConn::autoBackup(int keep) {
    namespace fs = std::filesystem;
    try {
        fs::path dbp(dbPath_);
        if (!fs::exists(dbp) || fs::file_size(dbp) == 0) return;
        fs::path dir = dbp.parent_path() / "backups";
        fs::create_directories(dir);
        auto t = std::time(nullptr); std::tm tmv{}; localtime_s(&tmv, &t);
        char name[48]; std::strftime(name, sizeof(name), "%Y%m%d", &tmv);
        fs::path target = dir / (dbp.stem().string() + "_" + name + ".db");
        if (!fs::exists(target)) {
            std::string p = target.generic_string();
            for (size_t i = 0; (i = p.find('\'', i)) != std::string::npos; i += 2) p.insert(i, "'");
            executeQuery("VACUUM INTO '" + p + "';");
        }
        std::vector<fs::path> mine;
        for (auto& e : fs::directory_iterator(dir))
            if (e.path().extension() == ".db" && e.path().filename().string().rfind(dbp.stem().string() + "_", 0) == 0) mine.push_back(e.path());
        std::sort(mine.begin(), mine.end());
        while ((int)mine.size() > keep) { fs::remove(mine.front()); mine.erase(mine.begin()); }
    } catch (const std::exception& e) { lastError_ = std::string("Αντίγραφο ασφαλείας: ") + e.what(); }
}

// --- SERVICES ---
// NOTE: The source transcript explicitly deferred these implementations
// ("similar patterns, omitted for brevity") and never provided them in
// a "final dump" later in the chat. These are STUB implementations
// (minimal but functional pass-through queries) added to make the
// project compile and link; they were not present in the transcript.
std::vector<Service> SqliteConn::searchServices(const std::string& query, int offset, int limit) {
    std::vector<Service> results;
    std::string sql = "SELECT id, label, extra_notes, created_at FROM services WHERE (words(label || ' ' || COALESCE(code,'') || ' ' || COALESCE(extra_notes,''), ?) OR ? = '') AND " + NotHiddenSql("service", "services.id") + " LIMIT ? OFFSET ?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_text(stmt,1,query.c_str(),-1,SQLITE_STATIC);
    sqlite3_bind_text(stmt,2,query.c_str(),-1,SQLITE_STATIC);
    sqlite3_bind_int(stmt,3,limit);
    sqlite3_bind_int(stmt,4,offset);
    while(sqlite3_step(stmt) == SQLITE_ROW) {
        Service s;
        s.id = sqlite3_column_int(stmt,0);
        s.label = (const char*)sqlite3_column_text(stmt,1);
        s.extra_notes = sqlite3_column_text(stmt,2) ? (const char*)sqlite3_column_text(stmt,2) : "";
        s.created_at = sqlite3_column_text(stmt,3) ? (const char*)sqlite3_column_text(stmt,3) : "";
        s.suggested_price = priceOf(s.id); s.code = codeOf(s.id);
        s.cost_price = costOf(s.id); tagOf(s);
        results.push_back(s);
    }
    sqlite3_finalize(stmt);
    return results;
}

std::vector<Service> SqliteConn::advancedSearchServices(const std::string& label, const std::string& extra_notes,
                                                          const std::string& idQuery) {
    std::vector<Service> results;
    std::string sql = "SELECT id, label, extra_notes, created_at FROM services WHERE 1=1";
    std::vector<std::string> binds;
    auto addClause = [&](const char* colExpr, const std::string& val) {
        if (val.empty()) return;
        sql += std::string(" AND LOWER(") + colExpr + ") LIKE '%' || LOWER(?) || '%'";
        binds.push_back(val);
    };
    addClause("CAST(id AS TEXT)", idQuery);
    addClause("label", label);
    addClause("extra_notes", extra_notes);
    sql += " ORDER BY label LIMIT 2000";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    for (size_t i = 0; i < binds.size(); i++) sqlite3_bind_text(stmt, (int)i + 1, binds[i].c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Service s;
        s.id = sqlite3_column_int(stmt,0);
        s.label = (const char*)sqlite3_column_text(stmt,1);
        s.extra_notes = sqlite3_column_text(stmt,2) ? (const char*)sqlite3_column_text(stmt,2) : "";
        s.created_at = sqlite3_column_text(stmt,3) ? (const char*)sqlite3_column_text(stmt,3) : "";
        s.suggested_price = priceOf(s.id); s.code = codeOf(s.id);
        s.cost_price = costOf(s.id); tagOf(s);
        results.push_back(s);
    }
    sqlite3_finalize(stmt);
    return results;
}

bool SqliteConn::addService(int userId, const Service& s) {
    return addServiceGetId(userId, s) >= 0;
}

int SqliteConn::addServiceGetId(int userId, const Service& in) {
    Service s = in; s.suggested_price = RoundMoney(s.suggested_price);
    if (s.suggested_price < 0.0) return -1;    // the price is only a suggestion: 0 = none
    std::string sql = "INSERT INTO services (label, extra_notes, suggested_price, code) VALUES (?,?,?,?)";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_text(stmt,1,s.label.c_str(),-1,SQLITE_STATIC);
    sqlite3_bind_text(stmt,2,s.extra_notes.c_str(),-1,SQLITE_STATIC);
    sqlite3_bind_double(stmt,3,s.suggested_price);
    sqlite3_bind_text(stmt,4,s.code.c_str(),-1,SQLITE_TRANSIENT);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if(rc != SQLITE_DONE) return -1;
    int id = sqlite3_last_insert_rowid(db);
    s.id = id;
    if (in.cost_price > 0.0) setServiceCost(id, in.cost_price);
    if (userId >= 0 && !addServiceUser(id, userId)) return -1;   // userId < 0: independent service, no roster row
    return id;
}

bool SqliteConn::addServiceUser(int serviceId, int userId) {
    std::string sql = "INSERT OR IGNORE INTO service_users (service_id, user_id) VALUES (?,?)";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_int(stmt,1,serviceId);
    sqlite3_bind_int(stmt,2,userId);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if(rc == SQLITE_DONE) {  return true; }
    return false;
}

std::vector<User> SqliteConn::getUsersForService(int serviceId) {
    std::vector<User> results;
    std::string sql = std::string(kUserSelect) +
        "JOIN service_users su ON su.user_id = u.id WHERE su.service_id=? ORDER BY u.full_name";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_int(stmt, 1, serviceId);
    while (sqlite3_step(stmt) == SQLITE_ROW) results.push_back(MapUserRow(stmt));
    sqlite3_finalize(stmt);
    return results;
}

bool SqliteConn::editService(int id, const Service& in) {
    Service s = in; s.suggested_price = RoundMoney(s.suggested_price);
    if (s.suggested_price < 0.0) return false;
    Service old = getServiceById(id);
    std::string sql = "UPDATE services SET label=?, extra_notes=?, suggested_price=?, code=? WHERE id=?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_text(stmt,1,s.label.c_str(),-1,SQLITE_STATIC);
    sqlite3_bind_text(stmt,2,s.extra_notes.c_str(),-1,SQLITE_STATIC);
    sqlite3_bind_double(stmt,3,s.suggested_price);
    sqlite3_bind_text(stmt,4,s.code.c_str(),-1,SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt,5,id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) { setServiceCost(id, in.cost_price); return true; }
    return false;
}

bool SqliteConn::removeService(int id) {
    Service s = getServiceById(id);
    if (s.id < 0) { lastError_ = "Η υπηρεσία δεν υπάρχει."; return false; }
    ArchiveDeletion(db, "service", id, s.label, true, TableRowsJson(db, "services", "id = " + std::to_string(id)));     // hidden: the row and every charge of it stay
    return true;
}

Service SqliteConn::getServiceById(int id) {
    Service s; std::string sql = "SELECT * FROM services WHERE id=?";
    sqlite3_stmt* stmt; sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr); sqlite3_bind_int(stmt,1,id);
    if(sqlite3_step(stmt) == SQLITE_ROW) {
        s.id = sqlite3_column_int(stmt,0);
        s.label = (const char*)sqlite3_column_text(stmt,1);
        s.extra_notes = sqlite3_column_text(stmt,2) ? (const char*)sqlite3_column_text(stmt,2) : "";
        s.created_at = sqlite3_column_text(stmt,3) ? (const char*)sqlite3_column_text(stmt,3) : "";
        s.suggested_price = priceOf(s.id); s.code = codeOf(s.id);
        s.cost_price = costOf(s.id); tagOf(s);
    }
    sqlite3_finalize(stmt);
    return s;
}

std::vector<Service> SqliteConn::getServicesForUser(int userId) {
    std::vector<Service> results;
    std::string sql = "SELECT s.* FROM services s JOIN service_users su ON su.service_id = s.id WHERE su.user_id=?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_int(stmt,1,userId);
    while(sqlite3_step(stmt) == SQLITE_ROW) {
        Service s;
        s.id = sqlite3_column_int(stmt,0);
        s.label = (const char*)sqlite3_column_text(stmt,1);
        s.extra_notes = sqlite3_column_text(stmt,2) ? (const char*)sqlite3_column_text(stmt,2) : "";
        s.created_at = sqlite3_column_text(stmt,3) ? (const char*)sqlite3_column_text(stmt,3) : "";
        s.suggested_price = priceOf(s.id); s.code = codeOf(s.id);
        s.cost_price = costOf(s.id); tagOf(s);
        results.push_back(s);
    }
    sqlite3_finalize(stmt);
    return results;
}

// --- MASTER SERVICES (named packages grouping several real, independent
// services -- an organizational/viewing grouping only; payments still attach
// to one real component service + one user exactly as before, unchanged). ---
std::vector<MasterService> SqliteConn::getMasterServices() {
    std::vector<MasterService> results;
    std::string sql = "SELECT id, label, COALESCE(code,''), COALESCE(special_code,'') FROM master_services WHERE active = 1 ORDER BY label";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        MasterService ms;
        ms.id = sqlite3_column_int(stmt,0);
        ms.label = sqlite3_column_text(stmt,1) ? (const char*)sqlite3_column_text(stmt,1) : "";
        ms.code = ColText(stmt, 2); ms.special_code = ColText(stmt, 3);
        results.push_back(ms);
    }
    sqlite3_finalize(stmt);
    return results;
}

std::vector<Service> SqliteConn::getMasterServiceComponents(int masterServiceId) {
    std::vector<Service> results;
    std::string sql = "SELECT s.id, s.label, s.extra_notes, COALESCE(datetime(s.created_at,'localtime'),''), MAX(1, COALESCE(msc.qty,1)), msc.unit_price, msc.line_price FROM services s "
                       "JOIN master_service_components msc ON msc.service_id = s.id "
                       "WHERE msc.master_service_id=? AND msc.removed_at IS NULL ORDER BY s.label";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_int(stmt,1,masterServiceId);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Service s;
        s.id = sqlite3_column_int(stmt,0);
        s.label = sqlite3_column_text(stmt,1) ? (const char*)sqlite3_column_text(stmt,1) : "";
        s.extra_notes = sqlite3_column_text(stmt,2) ? (const char*)sqlite3_column_text(stmt,2) : "";
        s.created_at = sqlite3_column_text(stmt,3) ? (const char*)sqlite3_column_text(stmt,3) : "";
        s.code = codeOf(s.id); s.qty = sqlite3_column_int(stmt, 4);
        s.own_price = sqlite3_column_type(stmt, 5) == SQLITE_NULL ? -1.0 : RoundMoney(sqlite3_column_double(stmt, 5));
        s.unit_price = s.own_price < 0 ? priceOf(s.id) : s.own_price;
        s.suggested_price = FromCents(ToCents(s.unit_price) * s.qty);                 // the line: one × how many
        if (sqlite3_column_type(stmt, 6) != SQLITE_NULL) s.suggested_price = RoundMoney(sqlite3_column_double(stmt, 6));      // or its own final price
        s.cost_price = FromCents(ToCents(costOf(s.id)) * s.qty); tagOf(s);
        if (s.qty > 1) s.label += " ×" + std::to_string(s.qty);
        results.push_back(s);
    }
    sqlite3_finalize(stmt);
    {   // a fixed final price: the lines are scaled to it (to the cent, the last line takes the rest)
        const double fixed = getPackageFixedPrice(masterServiceId);
        if (fixed >= 0 && !results.empty()) {
            long long sum = 0; for (auto& r : results) sum += ToCents(r.suggested_price);
            long long left = ToCents(fixed);
            for (size_t i = 0; i < results.size(); i++) {
                long long part = i + 1 == results.size() ? left
                               : (sum > 0 ? (long long)std::llround((double)ToCents(results[i].suggested_price) * ToCents(fixed) / sum) : ToCents(fixed) / (long long)results.size());
                part = std::min(part, left); left -= part;
                results[i].suggested_price = FromCents(part); results[i].unit_price = FromCents(part / std::max(1, results[i].qty));
            }
        }
    }
    return results;
}

int SqliteConn::addMasterService(const std::string& label) {
    std::string sql = "INSERT INTO master_services (label) VALUES (?)";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_text(stmt,1,label.c_str(),-1,SQLITE_STATIC);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return -1;
    int id = sqlite3_last_insert_rowid(db);
    return id;
}

bool SqliteConn::addMasterServiceComponent(int masterServiceId, int serviceId) {
    std::string sql = "INSERT INTO master_service_components (master_service_id, service_id) VALUES (?1,?2) "
                      "ON CONFLICT(master_service_id, service_id) DO UPDATE SET removed_at = NULL WHERE removed_at IS NOT NULL";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_int(stmt,1,masterServiceId);
    sqlite3_bind_int(stmt,2,serviceId);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) {
        return true;
    }
    return false;
}

bool SqliteConn::setPackageLine(int masterServiceId, int serviceId, int qty, double unitPrice) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "UPDATE master_service_components SET qty = ?3, unit_price = ?4, line_price = NULL WHERE master_service_id = ?1 AND service_id = ?2", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
    sqlite3_bind_int(st, 1, masterServiceId); sqlite3_bind_int(st, 2, serviceId); sqlite3_bind_int(st, 3, std::max(1, qty));
    if (unitPrice < 0) sqlite3_bind_null(st, 4); else sqlite3_bind_double(st, 4, RoundMoney(unitPrice));
    const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st); return ok;
}
bool SqliteConn::setPackageFixedPrice(int masterServiceId, double price) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "UPDATE master_services SET fixed_price = ?2 WHERE id = ?1", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
    sqlite3_bind_int(st, 1, masterServiceId);
    if (price < 0) sqlite3_bind_null(st, 2); else sqlite3_bind_double(st, 2, RoundMoney(price));
    const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st); return ok;
}
double SqliteConn::getPackageFixedPrice(int masterServiceId) {
    sqlite3_stmt* st = nullptr; double v = -1;
    if (sqlite3_prepare_v2(db, "SELECT fixed_price FROM master_services WHERE id = ?1", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, masterServiceId);
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL) v = RoundMoney(sqlite3_column_double(st, 0));
    }
    sqlite3_finalize(st); return v;
}

bool SqliteConn::removeMasterServiceComponent(int masterServiceId, int serviceId) {
    std::string sql = "UPDATE master_service_components SET removed_at = datetime('now') WHERE master_service_id=? AND service_id=? AND removed_at IS NULL";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_int(stmt,1,masterServiceId);
    sqlite3_bind_int(stmt,2,serviceId);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) {
        return true;
    }
    return false;
}

bool SqliteConn::removeMasterService(int id) {
    // retired, never deleted: charges made from it and its old contents stay explainable
    std::string sql = "UPDATE master_services SET active = 0, retired_at = datetime('now') WHERE id=? AND active = 1";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_int(stmt,1,id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) {  return true; }
    return false;
}

std::vector<DataConn::MasterServiceSummary> SqliteConn::getMasterServiceSummaries() {
    std::vector<DataConn::MasterServiceSummary> results;
    for (auto& ms : getMasterServices()) {
        DataConn::MasterServiceSummary sum;
        sum.masterService = ms;
        sum.components = getMasterServiceComponents(ms.id);
        for (auto& comp : sum.components) {
            sum.componentRosters.push_back(getUsersForService(comp.id));
        }
        results.push_back(sum);
    }
    return results;
}

// --- PAYMENTS (Including Future) ---

// Inserts one payment (money snapped to cents, balance = due - paid) and returns its id, -1 on failure.


// NOTE: STUB (not present in transcript) — added to satisfy DataConn interface.

// NOTE: STUB (not present in transcript).

Payment SqliteConn::getPaymentById(int id) {
    auto v = QueryPayments(db, std::string("SELECT ") + kPaymentCols + " FROM charges p WHERE p.id = ?", {id});
    return v.empty() ? Payment{} : v[0];
}

std::vector<Payment> SqliteConn::getPaymentsForService(int serviceId) {
    return QueryPayments(db, std::string("SELECT ") + kPaymentCols + " FROM charges p WHERE p.service_id = ? ORDER BY p.charge_date, p.id", {serviceId});
}

std::vector<Payment> SqliteConn::getPaymentsForUser(int userId) {
    return QueryPayments(db, std::string("SELECT ") + kPaymentCols + " FROM charges p WHERE p.user_id = ? ORDER BY p.charge_date, p.id", {userId});
}

std::vector<Payment> SqliteConn::getRecentPayments(int limit) {
    return QueryPayments(db, std::string("SELECT ") + kPaymentCols + " FROM charges p WHERE p.status != 'future' ORDER BY p.charge_date DESC, p.id DESC LIMIT ?", {limit});
}

// Relational search: payment's own columns plus a JOIN against users/services so the
// caller can filter by owner name / service label too (a payment carries user_id/service_id
// but not the text itself). All params are optional; year/month/day <= 0 and empty strings
// are simply not filtered on. Fully parameterized -- no raw concatenation of user input.
std::vector<Payment> SqliteConn::advancedSearchPayments(const std::string& year, const std::string& month, const std::string& day,
                                                          const std::string& amount_due_query, const std::string& amount_paid_query,
                                                          const std::string& status, const std::string& direction,
                                                          const std::string& notes, const std::string& resolution_date,
                                                          const std::string& userName, const std::string& serviceLabel,
                                                          const std::string& idQuery, const std::string& serviceIdQuery,
                                                          const std::string& userIdQuery) {
    std::vector<Payment> results;
    std::string sql =
        std::string("SELECT ") + kPaymentCols + " FROM charges p "
        "LEFT JOIN users u ON u.id = p.user_id "
        "LEFT JOIN services s ON s.id = p.service_id "
        "WHERE 1=1";
    std::vector<std::string> params;
    // All numeric-ish fields (own id, year/month/day, foreign keys) are matched as
    // substrings against the stringified column, same as every text field, so
    // half-written numbers narrow results the same way half-written text does.
    auto addTextClause = [&](const char* colExpr, const std::string& val) {
        if (val.empty()) return;
        sql += std::string(" AND LOWER(") + colExpr + ") LIKE '%' || LOWER(?) || '%'";
        params.push_back(val);
    };
    addTextClause("CAST(p.id AS TEXT)", idQuery);
    addTextClause("CAST(CAST(strftime('%Y', p.charge_date) AS INTEGER) AS TEXT)", year);
    addTextClause("CAST(CAST(strftime('%m', p.charge_date) AS INTEGER) AS TEXT)", month);
    addTextClause("CAST(CAST(strftime('%d', p.charge_date) AS INTEGER) AS TEXT)", day);
    addTextClause("CAST(p.amount_due AS TEXT)", amount_due_query);
    addTextClause("CAST(p.amount_paid AS TEXT)", amount_paid_query);
    addTextClause("p.status", status);
    addTextClause("p.direction", direction);
    addTextClause("p.notes", notes);
    addTextClause("p.resolution_date", resolution_date);
    addTextClause("u.full_name", userName);
    addTextClause("s.label", serviceLabel);
    addTextClause("CAST(p.service_id AS TEXT)", serviceIdQuery);
    addTextClause("CAST(p.user_id AS TEXT)", userIdQuery);
    sql += " ORDER BY p.charge_date DESC, p.id DESC LIMIT 2000";

    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    for (size_t i = 0; i < params.size(); i++) {
        sqlite3_bind_text(stmt, (int)i + 1, params[i].c_str(), -1, SQLITE_TRANSIENT);
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) results.push_back(ReadPayment(stmt));
    sqlite3_finalize(stmt);
    return results;
}

std::vector<Payment> SqliteConn::getAllPayments() {
    return QueryPayments(db, std::string("SELECT ") + kPaymentCols + " FROM charges p ORDER BY p.charge_date, p.id");
}

std::vector<Payment> SqliteConn::getFuturePayments() {
    return QueryPayments(db, std::string("SELECT ") + kPaymentCols + " FROM charges p WHERE p.status = 'future' ORDER BY p.charge_date, p.id");
}

// --- TIMELINE ---
// Table/action -> a human-readable Greek notice, for the "friendly" (App-notices)
// rendering mode. Falls back to a generic phrasing for anything not special-cased.
static std::string friendlyNotice(const std::string& table, const std::string& action, int recordId) {
    static const std::unordered_map<std::string, std::string> tableNames = {
        {"users", "έναν χρήστη"}, {"services", "μια υπηρεσία"},
        {"service_users", "μια σύνδεση χρήστη-υπηρεσίας"}, {"payments", "μια είσπραξη/πληρωμή"}, {"charges", "μια χρέωση"}, {"allocations", "μια εξόφληση χρέωσης"}
    };
    std::string what = tableNames.count(table) ? tableNames.at(table) : ("κάτι στο " + table);
    std::string verb = action == "INSERT" ? "Προσθέσατε" : action == "UPDATE" ? "Επεξεργαστήκατε" : action == "DELETE" ? "Διαγράψατε" : action;
    return verb + " " + what + " (#" + std::to_string(recordId) + ")";
}

std::vector<DataConn::AuditRow> SqliteConn::auditRows(long long beforeId, int limit, const std::string& from, const std::string& to) {
    std::vector<AuditRow> out;
    sqlite3_stmt* st = nullptr;
    const char* sql = "SELECT id, datetime(changed_at, 'localtime'), actor, table_name, COALESCE(record_id, -1), action_type, COALESCE(old_data, ''), COALESCE(new_data, ''), reason "
                      "FROM audit_log WHERE category = 'business' AND (?1 <= 0 OR id < ?1) "
                      "AND (?2 = '' OR date(changed_at, 'localtime') >= ?2) AND (?3 = '' OR date(changed_at, 'localtime') <= ?3) "
                      "ORDER BY id DESC LIMIT ?4";
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int64(st, 1, beforeId);
    sqlite3_bind_text(st, 2, from.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, to.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 4, limit);
    while (sqlite3_step(st) == SQLITE_ROW) {
        AuditRow r;
        r.id = sqlite3_column_int64(st, 0); r.at = ColText(st, 1); r.actor = ColText(st, 2); r.table = ColText(st, 3);
        r.recordId = sqlite3_column_int(st, 4); r.action = ColText(st, 5); r.oldData = ColText(st, 6); r.newData = ColText(st, 7); r.reason = ColText(st, 8);
        out.push_back(std::move(r));
    }
    sqlite3_finalize(st);
    return out;
}

std::vector<std::string> SqliteConn::getTimelineActions(const std::string& dateFilter, int offset, int limit,
                                                          const std::string& category, bool friendly) {
    std::vector<std::string> actions;
    // stored UTC, shown local; the optional filter is a UTC prefix (only "" is used today)
    std::string sql = "SELECT datetime(changed_at, 'localtime'), table_name, action_type, old_data, new_data, record_id, category FROM audit_log WHERE changed_at GLOB ?";
    if (!category.empty()) sql += " AND category = ?";
    sql += " ORDER BY changed_at DESC LIMIT ? OFFSET ?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    std::string filter = dateFilter.empty() ? "*" : dateFilter + "*";
    int idx = 1;
    sqlite3_bind_text(stmt, idx++, filter.c_str(), -1, SQLITE_STATIC);
    if (!category.empty()) sqlite3_bind_text(stmt, idx++, category.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt, idx++, limit);
    sqlite3_bind_int(stmt, idx++, offset);
    while(sqlite3_step(stmt) == SQLITE_ROW) {
        std::string date = (const char*)sqlite3_column_text(stmt,0);
        std::string table = (const char*)sqlite3_column_text(stmt,1);
        std::string action = (const char*)sqlite3_column_text(stmt,2);
        int recordId = sqlite3_column_int(stmt,5);
        if (friendly) {
            actions.push_back(date + " | " + friendlyNotice(table, action, recordId));
        } else {
            actions.push_back(date + " | " + table + " " + action + " (#" + std::to_string(recordId) + ")");
        }
    }
    sqlite3_finalize(stmt);
    return actions;
}



// --- NOTES ---
std::vector<Note> SqliteConn::getAllNotes() {
    std::vector<Note> results;
    std::string sql = std::string("SELECT id, title, content, created_at, remind_on FROM notes WHERE ") + NotHiddenSql("note", "notes.id") + " ORDER BY id DESC";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Note n;
        n.id = sqlite3_column_int(stmt, 0);
        n.title = sqlite3_column_text(stmt, 1) ? (const char*)sqlite3_column_text(stmt, 1) : "";
        n.content = sqlite3_column_text(stmt, 2) ? (const char*)sqlite3_column_text(stmt, 2) : "";
        n.created_at = sqlite3_column_text(stmt, 3) ? (const char*)sqlite3_column_text(stmt, 3) : "";
        n.remind_on = ColText(stmt, 4);
        results.push_back(n);
    }
    sqlite3_finalize(stmt);
    return results;
}

bool SqliteConn::addNote(const Note& n) {
    std::string sql = "INSERT INTO notes (title, content, remind_on) VALUES (?,?,NULLIF(?,''))";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, n.title.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, n.content.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 3, n.remind_on.c_str(), -1, SQLITE_STATIC);
    int rc = sqlite3_step(stmt);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) {
        int id = sqlite3_last_insert_rowid(db);
        return true;
    }
    return false;
}

bool SqliteConn::editNote(int id, const Note& n) {
    std::string sql = "UPDATE notes SET title=?, content=?, remind_on=NULLIF(?3,'') WHERE id=?4";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, n.title.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, n.content.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 3, n.remind_on.c_str(), -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt, 4, id);
    int rc = sqlite3_step(stmt);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) {  return true; }
    return false;
}

bool SqliteConn::removeNote(int id) {
    std::string sid = std::to_string(id);
    std::string snap = TableRowsJson(db, "notes", "id = " + sid);
    if (snap == "[]") return false;
    sqlite3_stmt* q = nullptr; std::string title;
    sqlite3_prepare_v2(db, "SELECT COALESCE(title,'') FROM notes WHERE id = ?", -1, &q, nullptr); sqlite3_bind_int(q, 1, id);
    if (sqlite3_step(q) == SQLITE_ROW && sqlite3_column_text(q, 0)) title = (const char*)sqlite3_column_text(q, 0);
    sqlite3_finalize(q);
    ArchiveDeletion(db, "note", id, title, true, snap);
    return true;
}

// --- BACKUP ---
bool SqliteConn::exportAllTablesToCSV(const std::string& folder) {
    std::vector<std::string> tables = {"buildings", "apartments", "users", "services", "service_users", "master_services", "master_service_components", "charges", "payments", "allocations", "receipts", "notes"};
    for(const auto& t : tables) {
        std::string path = folder + "/" + t + "_backup.csv";
        std::ofstream file(path);
        if(!file.is_open()) return false;
        auto cols = getTableColumns(t);
        auto greek = greekHeaders[t];
        // one header per real column: Greek name where we have one, the column name otherwise
        for(size_t i=0; i<cols.size(); ++i) file << (i?",":"") << "\"" << (i < greek.size() ? greek[i] : cols[i]) << "\"";
        file << "\n";
        auto rows = getPaginatedData(t, 0, 999999); // get all
        for(auto& row : rows) {
            for(size_t i=0; i<row.size(); ++i) file << (i?",":"") << "\"" << row[i] << "\"";
            file << "\n";
        }
        file.close();
    }
    return true;
}

// --- RAW VIEW ---
std::vector<std::vector<std::string>> SqliteConn::getPaginatedData(const std::string& table, int offset, int limit) {
    std::vector<std::vector<std::string>> rows;
    std::string sql = "SELECT * FROM " + table + " LIMIT ? OFFSET ?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_int(stmt,1,limit); sqlite3_bind_int(stmt,2,offset);
    while(sqlite3_step(stmt) == SQLITE_ROW) {
        std::vector<std::string> row;
        for(int i=0; i<sqlite3_column_count(stmt); ++i) {
            const char* val = (const char*)sqlite3_column_text(stmt,i);
            row.push_back(val ? val : "");
        }
        rows.push_back(row);
    }
    sqlite3_finalize(stmt);
    return rows;
}

std::vector<std::string> SqliteConn::getTableColumns(const std::string& table) {
    std::vector<std::string> cols;
    std::string sql = "PRAGMA table_info(" + table + ")";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    while(sqlite3_step(stmt) == SQLITE_ROW) cols.push_back((const char*)sqlite3_column_text(stmt,1));
    sqlite3_finalize(stmt);
    return cols;
}

int SqliteConn::getRowCount(const std::string& table) {
    int count = 0;
    std::string sql = "SELECT COUNT(*) FROM " + table;
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    if(sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int(stmt,0);
    sqlite3_finalize(stmt);
    return count;
}


std::vector<DataConn::JointServiceSummary> SqliteConn::getJointServices() {
    std::vector<JointServiceSummary> results;
    // Find services that have more than one user in service_users
    std::string sql = R"(
        SELECT s.id, s.label, s.extra_notes, s.created_at,
               COUNT(su.user_id) as owner_count
        FROM services s
        JOIN service_users su ON su.service_id = s.id
        GROUP BY s.id
        HAVING COUNT(su.user_id) > 1
        ORDER BY s.label
    )";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        JointServiceSummary jss;
        Service& s = jss.service;
        s.id = sqlite3_column_int(stmt, 0);
        s.label = (const char*)sqlite3_column_text(stmt, 1);
        s.extra_notes = sqlite3_column_text(stmt, 2) ? (const char*)sqlite3_column_text(stmt, 2) : "";
        s.created_at = sqlite3_column_text(stmt, 3) ? (const char*)sqlite3_column_text(stmt, 3) : "";
        s.suggested_price = priceOf(s.id); s.code = codeOf(s.id);
        s.cost_price = costOf(s.id); tagOf(s);

        // Get users for this service
        jss.users = getUsersForService(s.id);

        // Sum payments per user
        jss.userTotalPaid.clear();
        jss.userTotalDue.clear();
        jss.userNet.clear();
        long long totDue = 0, totPaid = 0, totNet = 0;    // cents: the net must hit exactly 0
        for (auto& u : jss.users) {
            auto payments = getPaymentsForUser(u.id); // only this user's payments
            long long due = 0, paid = 0, paidOut = 0, collected = 0;
            for (auto& p : payments) {
                if (p.service_id == s.id && p.status != "future") { // only payments for this service, excl. future
                    due += ToCents(p.amount_due);
                    paid += ToCents(p.amount_paid);
                    if (p.direction == "out") paidOut += ToCents(p.amount_paid); else collected += ToCents(p.amount_paid);
                }
            }
            jss.userTotalDue.push_back(FromCents(due));
            jss.userTotalPaid.push_back(FromCents(paid));
            jss.userNet.push_back(FromCents(paidOut - collected));
            totDue += due; totPaid += paid; totNet += paidOut - collected;
        }
        jss.totalDue = FromCents(totDue);
        jss.totalPaid = FromCents(totPaid);
        jss.totalNet = FromCents(totNet);
        results.push_back(jss);
    }
    sqlite3_finalize(stmt);
    return results;
}

bool SqliteConn::executeRawQuery(const std::string& sql, std::vector<std::string>& outColumns,
                                  std::vector<std::vector<std::string>>& outRows, std::string& outError) {
    outColumns.clear();
    outRows.clear();
    outError.clear();
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        outError = sqlite3_errmsg(db);
        return false;
    }
    // Read-only by design: writes here would bypass the app's rules and are what an audit trail must not
    // allow (DROP TRIGGER, editing history). Every change goes through the app's own screens.
    if (!sqlite3_stmt_readonly(stmt)) {
        outError = "Η κονσόλα SQL είναι μόνο για ανάγνωση (SELECT). Οι αλλαγές γίνονται από τις οθόνες της εφαρμογής.";
        sqlite3_finalize(stmt);
        return false;
    }
    int colCount = sqlite3_column_count(stmt);
    for (int i = 0; i < colCount; i++) {
        const char* name = sqlite3_column_name(stmt, i);
        outColumns.push_back(name ? name : "");
    }
    int rc;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        std::vector<std::string> row;
        for (int i = 0; i < colCount; i++) {
            const unsigned char* txt = sqlite3_column_text(stmt, i);
            row.push_back(txt ? (const char*)txt : "");
        }
        outRows.push_back(row);
    }
    if (rc != SQLITE_DONE) {
        outError = sqlite3_errmsg(db);
        sqlite3_finalize(stmt);
        return false;
    }
    int changes = sqlite3_changes(db);
    sqlite3_finalize(stmt);
    if (colCount == 0) {
        outColumns.push_back("result");
        std::vector<std::string> row;
        row.push_back(std::to_string(changes) + " row(s) affected");
        outRows.push_back(row);
    }
    return true;
}


// --- PAGED "PHONE BOOK" PICKERS (dashboard filters) ------------------------
// These fetch only one page at a time. LIKE-based, fully parameterized.
// The letter filter matches the exact form the caller passes -- for Greek
// stored in uppercase (the seed convention) the caller passes uppercase, and
// LIKE is byte-exact for those 2-byte sequences. For ASCII, LIKE is already
// case-insensitive, so "A%" matches both "ALEX" and "alex".

std::vector<User> SqliteConn::pickerUsers(const std::vector<std::string>& letters,
                                           const std::string& nameSearch,
                                           int offset, int limit,
                                           bool reverseSort) {
    std::vector<User> results;
    std::string sql = std::string(kUserSelect) + "WHERE 1=1";
    std::vector<std::string> binds;
    if (!letters.empty()) {
        sql += " AND (";
        for (size_t i = 0; i < letters.size(); i++) {
            if (i > 0) sql += " OR ";
            sql += "u.full_name LIKE ? || '%'";
            binds.push_back(letters[i]);
        }
        sql += ")";
    }
    if (!nameSearch.empty()) {
        sql += " AND LOWER(u.full_name) LIKE '%' || LOWER(?) || '%'";
        binds.push_back(nameSearch);
    }
    sql += reverseSort ? " ORDER BY u.full_name DESC" : " ORDER BY u.full_name ASC";
    sql += " LIMIT ? OFFSET ?";

    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : binds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, idx++, limit);
    sqlite3_bind_int(stmt, idx++, offset);
    while (sqlite3_step(stmt) == SQLITE_ROW) results.push_back(MapUserRow(stmt));
    sqlite3_finalize(stmt);
    return results;
}

int SqliteConn::pickerUsersCount(const std::vector<std::string>& letters,
                                  const std::string& nameSearch) {
    std::string sql = "SELECT COUNT(*) FROM users WHERE 1=1";
    std::vector<std::string> binds;
    if (!letters.empty()) {
        sql += " AND (";
        for (size_t i = 0; i < letters.size(); i++) {
            if (i > 0) sql += " OR ";
            sql += "full_name LIKE ? || '%'";
            binds.push_back(letters[i]);
        }
        sql += ")";
    }
    if (!nameSearch.empty()) {
        sql += " AND LOWER(full_name) LIKE '%' || LOWER(?) || '%'";
        binds.push_back(nameSearch);
    }
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : binds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    int count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    return count;
}





std::vector<Service> SqliteConn::pickerServices(const std::string& nameSearch,
                                                 int offset, int limit) {
    std::vector<Service> results;
    std::string sql = "SELECT id, label, extra_notes, created_at FROM services WHERE 1=1";
    std::vector<std::string> binds;
    if (!nameSearch.empty()) {
        sql += " AND LOWER(label) LIKE '%' || LOWER(?) || '%'";
        binds.push_back(nameSearch);
    }
    sql += " ORDER BY label ASC LIMIT ? OFFSET ?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : binds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, idx++, limit);
    sqlite3_bind_int(stmt, idx++, offset);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Service s;
        s.id = sqlite3_column_int(stmt, 0);
        s.label = sqlite3_column_text(stmt, 1) ? (const char*)sqlite3_column_text(stmt, 1) : "";
        s.extra_notes = sqlite3_column_text(stmt, 2) ? (const char*)sqlite3_column_text(stmt, 2) : "";
        s.created_at = sqlite3_column_text(stmt, 3) ? (const char*)sqlite3_column_text(stmt, 3) : "";
        s.suggested_price = priceOf(s.id); s.code = codeOf(s.id);
        s.cost_price = costOf(s.id); tagOf(s);
        results.push_back(s);
    }
    sqlite3_finalize(stmt);
    return results;
}

int SqliteConn::pickerServicesCount(const std::string& nameSearch) {
    std::string sql = "SELECT COUNT(*) FROM services WHERE 1=1";
    std::vector<std::string> binds;
    if (!nameSearch.empty()) {
        sql += " AND LOWER(label) LIKE '%' || LOWER(?) || '%'";
        binds.push_back(nameSearch);
    }
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : binds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    int count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    return count;
}

// --- PAGED LIST QUERIES (offset/limit) -------------------------------------
// These build a WHERE clause from the caller's filter set and return only the
// requested slice. The corresponding countX functions build the same WHERE
// with SELECT COUNT(*) so the pager can show "X-Y of Z" without fetching
// anything extra.

// Shared builder for pageUsers / countUsers so both stay in lockstep.
// What each column of the client list shows, as SQL (whitelisted, never built from user text). Column numbers: 0 id, 1 address,
// 2 apartment, 3 name, 4 phone, 5 area, 6 ΤΚ, 7 special code, 8 kind, 9 email, 10 ΑΦΜ, 11 code, 12 extra, 13 manager.
// A building is called by its address and shows no name; people and businesses have a name and (optionally) an address of their own.
static std::string UserColExpr(int col) {
    switch (col) {
        case 0: return "CAST(u.id AS TEXT)";
        case 1: return "CASE WHEN u.kind = 'building' THEN COALESCE(cb.address, '') ELSE COALESCE(NULLIF(u.own_address,''), b.address, '') END";
        case 2: return "COALESCE(a.label,'')";
        case 3: return "CASE WHEN u.kind = 'building' AND u.full_name = COALESCE(cb.address,'') THEN '' ELSE u.full_name END";
        case 4: return "COALESCE(u.phone,'')";
        case 5: return "CASE WHEN u.kind = 'building' THEN COALESCE(cb.area, '') ELSE COALESCE(NULLIF(u.own_area,''), b.area, '') END";
        case 6: return "CASE WHEN u.kind = 'building' THEN COALESCE(cb.postal_code, '') ELSE COALESCE(NULLIF(u.own_postal_code,''), b.postal_code, '') END";
        case 7: return "COALESCE(u.special_code,'')";
        case 8: return "CASE COALESCE(u.kind,'person') WHEN 'building' THEN 'Πολυκατοικία' WHEN 'business' THEN 'Επιχείρηση' ELSE 'Ιδιώτης' END";
        case 9: return "COALESCE(u.email,'')";
        case 10: return "COALESCE(u.afm,'')";
        case 11: return "COALESCE(u.code,'')";
        case 12: return "COALESCE(u.extra_json,'')";
        case 13: return "COALESCE(u.manager_name,'')";
        case 14: return "COALESCE(strftime('%d.%m.%Y', u.created_at, 'localtime'),'')";      // Ημ/νία εισαγωγής, as shown
        default: return "";
    }
}
static const char* kUserExtraEach = "json_each(CASE WHEN json_valid(u.extra_json) THEN u.extra_json ELSE '{}' END) je";

static std::string BuildUserPageWhere(const std::string& query, int scope,
                                       const std::vector<std::string>& letters,
                                       std::vector<std::string>& bindValues, int kinds = 7,
                                       const DataConn::ColFilters* cf = nullptr, int skipCol = -1) {
    // residents are never clients: their accounting record is not listed here
    // kinds bit 8: the past clients instead of the current ones
    std::string where = std::string(kinds & 8 ? " WHERE EXISTS" : " WHERE NOT EXISTS") + " (SELECT 1 FROM user_deletions d WHERE d.user_id = u.id) AND COALESCE(u.resident, 0) = 0";
    if ((kinds & 7) != 7) {          // 1 people, 2 buildings, 4 businesses
        std::string in;
        if (kinds & 1) in += std::string(in.empty() ? "" : ",") + "'person'";
        if (kinds & 2) in += std::string(in.empty() ? "" : ",") + "'building'";
        if (kinds & 4) in += std::string(in.empty() ? "" : ",") + "'business'";
        where += in.empty() ? " AND 0" : " AND COALESCE(u.kind, 'person') IN (" + in + ")";
    }
    if (!query.empty()) {
        bindValues.push_back(query);
        switch (scope) {
            case 1:  where += " AND u.full_name    LIKE '%' || ? || '%'"; break;
            case 2:  where += " AND words(COALESCE(u.special_code,'') || ' ' || COALESCE(u.code,''), ?)"; break;
            case 3:  where += " AND u.phone        LIKE '%' || ? || '%'"; break;
            case 4:  where += " AND " USER_ADDR_SQL " LIKE '%' || ? || '%'"; break;
            default:
                where += " AND (CAST(u.id AS TEXT) = ? OR words(COALESCE(u.full_name,'') || ' ' || COALESCE(u.phone,'') || ' ' || COALESCE(u.special_code,'') || ' ' || COALESCE(u.code,'') || ' ' || "
                         "COALESCE(a.label,'') || ' ' || COALESCE(" USER_ADDR_SQL ",'') || ' ' || COALESCE(" USER_AREA_SQL ",'') || ' ' || COALESCE(" USER_TK_SQL ",'') || ' ' || "
                         "COALESCE(u.email,'') || ' ' || COALESCE(u.afm,'') || ' ' || COALESCE(u.manager_name,'') || ' ' || COALESCE(u.extra_json,''), ?))";
                bindValues.push_back(query);
                break;
        }
    }
    if (!letters.empty()) {
        where += " AND (";
        for (size_t i = 0; i < letters.size(); i++) {
            if (i > 0) where += " OR ";
            where += "u.full_name LIKE ? || '%'";
            bindValues.push_back(letters[i]);
        }
        where += ")";
    }
    if (cf) {
        for (auto& [col, vals] : cf->in) {
            if (col == skipCol || vals.empty()) continue;
            std::string qs; for (auto& v : vals) { qs += qs.empty() ? "?" : ",?"; bindValues.push_back(v); }
            if (col == 12) where += std::string(" AND EXISTS (SELECT 1 FROM ") + kUserExtraEach + " WHERE je.key || ': ' || je.value IN (" + qs + "))";
            else { const std::string e = UserColExpr(col); if (!e.empty()) where += " AND (" + e + ") IN (" + qs + ")"; else for (size_t k = 0; k < vals.size(); k++) bindValues.pop_back(); }
        }
        for (auto& [col, t] : cf->text) {
            const std::string e = UserColExpr(col);
            if (col == skipCol || t.empty() || e.empty()) continue;
            where += " AND instr(fold(" + e + "), fold(?)) > 0"; bindValues.push_back(t);
        }
    }
    return where;
}

// ORDER BY for the list-header sort. Column numbers are the Πελάτες table's own
// (0 id, 1 address, 2 apartment, 3 name, 4 phone, 5 area, 6 ΤΚ, 7 special code); anything
// else falls back to the name. Whitelisted, never built from user text.
static std::string UserOrderBy(const SortSpec& spec) {
    std::string out;
    for (auto& k : spec) {
        const char* key = nullptr;
        switch (k.first) {
            case 0: key = "u.id"; break;           case 1: key = USER_ADDR_SQL; break;
            case 2: key = "a.label"; break;        case 3: key = "u.full_name"; break;
            case 4: key = "u.phone"; break;        case 5: key = USER_AREA_SQL; break;
            case 6: key = USER_TK_SQL; break;  case 7: key = "u.special_code"; break;
            case 8: key = "u.kind"; break;         case 9: key = "u.email"; break;
            case 10: key = "u.afm"; break;         case 11: key = "u.code"; break;
            case 12: key = "u.extra_json"; break;  case 13: key = "u.manager_name"; break;
            case 14: key = "u.created_at"; break;
            default: break;
        }
        if (key) out += std::string(out.empty() ? "" : ", ") + key + (k.second ? " ASC" : " DESC");
    }
    if (out.empty()) out = "u.full_name ASC";
    return out + ", u.id ASC";
}

std::vector<User> SqliteConn::pageUsers(const std::string& query, int scope,
                                         const std::vector<std::string>& letters,
                                         int offset, int limit, const SortSpec& sort, int kinds, const ColFilters* cf) {
    std::vector<std::string> binds;
    std::string where = BuildUserPageWhere(query, scope, letters, binds, kinds, cf);
    std::string sql = std::string(kUserSelect) + where + " ORDER BY " + UserOrderBy(sort) + " LIMIT ? OFFSET ?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : binds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, idx++, limit);
    sqlite3_bind_int(stmt, idx++, offset);
    std::vector<User> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) results.push_back(MapUserRow(stmt));
    sqlite3_finalize(stmt);
    return results;
}

int SqliteConn::countUsers(const std::string& query, int scope,
                            const std::vector<std::string>& letters, int kinds, const ColFilters* cf) {
    std::vector<std::string> binds;
    std::string where = BuildUserPageWhere(query, scope, letters, binds, kinds, cf);
    // kUserSelect's FROM/JOINs are reused so a.label/b.* exist for the WHERE
    // clauses above; COUNT(*) is applied on top of that same join.
    std::string sql =
        "SELECT COUNT(*) FROM users u "
        "LEFT JOIN apartments a ON a.id = u.apartment_id "
        "LEFT JOIN buildings  b ON b.id = a.building_id "
        "LEFT JOIN buildings  cb ON cb.id = u.client_building_id " + where;
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : binds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    int count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    return count;
}

std::vector<std::pair<std::string, int>> SqliteConn::distinctUserValues(int col, const std::string& search, const std::string& query, int scope,
                                         const std::vector<std::string>& letters, int kinds, const ColFilters* cf, int limit) {
    std::vector<std::pair<std::string, int>> out;
    const std::string e = col == 12 ? std::string("je.key || ': ' || je.value") : UserColExpr(col);
    if (e.empty()) return out;
    std::vector<std::string> binds;
    std::string where = BuildUserPageWhere(query, scope, letters, binds, kinds, cf, col);       // its own filter does not hide its own values
    if (!search.empty()) { where += " AND instr(fold(" + e + "), fold(?)) > 0"; binds.push_back(search); }
    std::string sql = "SELECT " + e + " AS v, COUNT(DISTINCT u.id) FROM users u "
        "LEFT JOIN apartments a ON a.id = u.apartment_id LEFT JOIN buildings b ON b.id = a.building_id "
        "LEFT JOIN buildings cb ON cb.id = u.client_building_id " + (col == 12 ? ", " + std::string(kUserExtraEach) + " " : std::string()) +
        where + " GROUP BY v ORDER BY " + (col == 0 ? "CAST(v AS INTEGER)" : "fold(v)") + " LIMIT ?";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    int i = 1;
    for (auto& b : binds) sqlite3_bind_text(st, i++, b.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, i, limit);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back({ColText(st, 0), sqlite3_column_int(st, 1)});
    sqlite3_finalize(st);
    return out;
}

// Services table columns: 0 id, 1 label, 2 price, 3 notes.
static std::string ServiceOrderBy(const SortSpec& spec) {
    std::string out;
    for (auto& k : spec) {
        const char* key = nullptr;
        switch (k.first) {
            case 0: key = "s.id"; break;  case 1: key = "s.label"; break;
            case 2: key = "s.suggested_price"; break;  case 3: key = "s.extra_notes"; break;
            case 4: key = "COALESCE((SELECT cost FROM service_costs WHERE service_id = s.id), 0)"; break;
            case 5: key = "s.created_at"; break;
            case 7: key = "fold(COALESCE(s.code,''))"; break;
            default: break;
        }
        if (key) out += std::string(out.empty() ? "" : ", ") + key + (k.second ? " ASC" : " DESC");
    }
    if (out.empty()) out = "s.label ASC";
    return out + ", s.id ASC";
}

std::vector<Service> SqliteConn::pageServices(const std::string& query, int offset, int limit, const SortSpec& sort) {
    // Joint services (>=2 owners) live on their own tab -- the subquery excludes
    // them so the pager total reflects only what this tab actually shows.
    std::string sql =
        "SELECT s.id, s.label, s.extra_notes, COALESCE(datetime(s.created_at,'localtime'),'') FROM services s "
        "WHERE (SELECT COUNT(*) FROM service_users su WHERE su.service_id = s.id) <= 1 "
        "AND NOT EXISTS (SELECT 1 FROM joint_services j WHERE j.service_id = s.id) AND " + NotHiddenSql("service", "s.id");
    std::vector<std::string> binds;
    if (!query.empty()) {
        sql += " AND words(s.label || ' ' || COALESCE(s.code,'') || ' ' || COALESCE(s.extra_notes,'') || ' ' || s.id, ?) ";
        binds.push_back(query);
    }
    sql += " ORDER BY " + ServiceOrderBy(sort) + " LIMIT ? OFFSET ?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : binds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, idx++, limit);
    sqlite3_bind_int(stmt, idx++, offset);
    std::vector<Service> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Service s;
        s.id = sqlite3_column_int(stmt, 0);
        s.label = ColText(stmt, 1);
        s.extra_notes = ColText(stmt, 2);
        s.created_at = ColText(stmt, 3);
        s.suggested_price = priceOf(s.id); s.code = codeOf(s.id);
        s.cost_price = costOf(s.id); tagOf(s);
        results.push_back(s);
    }
    sqlite3_finalize(stmt);
    return results;
}

int SqliteConn::countServices(const std::string& query) {
    std::string sql =
        "SELECT COUNT(*) FROM services s "
        "WHERE (SELECT COUNT(*) FROM service_users su WHERE su.service_id = s.id) <= 1 "
        "AND NOT EXISTS (SELECT 1 FROM joint_services j WHERE j.service_id = s.id) AND " + NotHiddenSql("service", "s.id");
    std::vector<std::string> binds;
    if (!query.empty()) {
        sql += " AND words(s.label || ' ' || COALESCE(s.code,'') || ' ' || COALESCE(s.extra_notes,'') || ' ' || s.id, ?) ";
        binds.push_back(query);
    }
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : binds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    int count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    return count;
}

// Shared builder for pagePayments / countPayments. Text binds are pushed first
// (startDate/endDate/direction), then int binds (userId/serviceId), so the
// placeholder order in the SQL matches the bind order below.
static const char* kMissingReceiptSql =
    // a fully paid client charge (not a resident's κοινόχρηστο share) that has no issued receipt
    " AND p.direction = 'in' AND CAST(ROUND(p.amount_due*100) AS INTEGER) > 0 AND CAST(ROUND(p.balance*100) AS INTEGER) <= 0"
    " AND (p.batch_id IS NULL OR p.batch_id NOT IN (SELECT batch_id FROM joint_ops WHERE batch_id IS NOT NULL))"
    " AND NOT EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts rc ON rc.id = rl.receipt_id WHERE rl.charge_id = p.id AND rc.status = 'issued')";

static std::string BuildPaymentPageWhere(const std::string& startDate, const std::string& endDate,
                                          int userId, int serviceId,
                                          const std::string& status, const std::string& direction,
                                          std::vector<std::string>& textBinds,
                                          std::vector<int>& intBinds, bool missingReceipt = false, int joint = 0) {
    std::string where = " WHERE 1=1";
    if (missingReceipt) where += kMissingReceiptSql;
    if (joint == 4) where += " AND (batch_id IS NULL OR (batch_id NOT IN (SELECT batch_id FROM joint_ops) AND batch_id NOT IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops WHERE json_extract(params_json,'$.cost_batch') IS NOT NULL))) AND contract_id IS NULL";
    if (joint == 7) where += " AND contract_id IS NOT NULL";
    if (joint == 1) where += " AND batch_id IN (SELECT batch_id FROM joint_ops)";
    if (joint == 2) where += " AND (batch_id IS NULL OR (batch_id NOT IN (SELECT batch_id FROM joint_ops) AND batch_id NOT IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops WHERE json_extract(params_json,'$.cost_batch') IS NOT NULL)))";
    if (joint == 3) where += " AND (batch_id IN (SELECT batch_id FROM joint_ops) OR batch_id IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops WHERE json_extract(params_json,'$.cost_batch') IS NOT NULL))";
    if (!startDate.empty()) {
        where += " AND charge_date >= ?";
        textBinds.push_back(startDate);
    }
    if (!endDate.empty()) {
        where += " AND charge_date <= ?";
        textBinds.push_back(endDate);
    }
    // Placeholder order must equal bind order: every text placeholder first (dates, direction),
    // then the int ones -- direction used to come after user/service, so "client + type" bound
    // 'in' to user_id and matched nothing.
    if (direction == "in" || direction == "out") {
        where += " AND direction = ?";
        textBinds.push_back(direction);
    }
    if (status == "future")        where += " AND status = 'future'";
    else if (status == "resolved") where += " AND status != 'future'";
    if (userId >= 0)    { where += " AND user_id = ?";    intBinds.push_back(userId); }
    if (serviceId >= 0) { where += " AND service_id = ?"; intBinds.push_back(serviceId); }
    return where;
}

std::vector<Payment> SqliteConn::pagePayments(const std::string& startDate, const std::string& endDate,
                                               int userId, int serviceId,
                                               const std::string& status, const std::string& direction,
                                               int offset, int limit, const SortSpec& sort, bool missingReceiptOnly, int joint) {
    std::vector<std::string> textBinds;
    std::vector<int> intBinds;
    std::string where = BuildPaymentPageWhere(startDate, endDate, userId, serviceId, status, direction,
                                               textBinds, intBinds, missingReceiptOnly, joint);
    // Payments table columns: 0 id, 1 date, 2 client, 3 service, 4 type, 5 status,
    // 6 due, 7 paid, 8 notes. Client/service sort by NAME (sub-select), not by id.
    std::string order;
    for (auto& k : sort) {
        std::string d = k.second ? " ASC" : " DESC";
        std::string part;
        switch (k.first) {
            case 0: part = "id" + d; break;
            case 1: part = "charge_date" + d; break;
            case 2: part = "(SELECT full_name FROM users WHERE users.id = p.user_id)" + d; break;
            case 3: part = "(SELECT label FROM services WHERE services.id = p.service_id)" + d; break;
            case 4: part = "direction" + d; break;
            case 5: part = "status" + d; break;
            case 6: part = "amount_due" + d; break;
            case 7: part = "amount_paid" + d; break;
            case 8: part = "notes" + d; break;
            case 9: part = "(SELECT MAX(r.number) FROM receipt_lines rl "
                           "JOIN receipts r ON r.id = rl.receipt_id WHERE rl.charge_id = p.id AND r.status = 'issued')" + d; break;
            default: break;
        }
        if (!part.empty()) order += std::string(order.empty() ? "" : ", ") + part;
    }
    if (order.empty()) order = "charge_date DESC";
    order += ", id DESC";
    std::string sql = std::string("SELECT ") + kPaymentCols + " FROM charges p" + where + " ORDER BY " + order + " LIMIT ? OFFSET ?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : textBinds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    for (auto i : intBinds)   sqlite3_bind_int (stmt, idx++, i);
    sqlite3_bind_int(stmt, idx++, limit);
    sqlite3_bind_int(stmt, idx++, offset);
    std::vector<Payment> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) results.push_back(ReadPayment(stmt));
    sqlite3_finalize(stmt);
    return results;
}

std::pair<double, double> SqliteConn::sumPayments(const std::string& startDate, const std::string& endDate,
                               int userId, int serviceId,
                               const std::string& status, const std::string& direction, bool missingReceiptOnly, int joint) {
    std::vector<std::string> textBinds;
    std::vector<int> intBinds;
    std::string where = BuildPaymentPageWhere(startDate, endDate, userId, serviceId, status, direction,
                                               textBinds, intBinds, missingReceiptOnly, joint);
    std::string sql = "SELECT COALESCE(SUM(amount_due),0), COALESCE(SUM(amount_paid),0) FROM charges p" + where;
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : textBinds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    for (auto i : intBinds)   sqlite3_bind_int (stmt, idx++, i);
    std::pair<double, double> r{ 0.0, 0.0 };
    if (sqlite3_step(stmt) == SQLITE_ROW) r = { sqlite3_column_double(stmt, 0), sqlite3_column_double(stmt, 1) };
    sqlite3_finalize(stmt);
    return r;
}
int SqliteConn::countPayments(const std::string& startDate, const std::string& endDate,
                               int userId, int serviceId,
                               const std::string& status, const std::string& direction, bool missingReceiptOnly, int joint) {
    std::vector<std::string> textBinds;
    std::vector<int> intBinds;
    std::string where = BuildPaymentPageWhere(startDate, endDate, userId, serviceId, status, direction,
                                               textBinds, intBinds, missingReceiptOnly, joint);
    std::string sql = "SELECT COUNT(*) FROM charges p" + where;
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr);
    int idx = 1;
    for (auto& b : textBinds) sqlite3_bind_text(stmt, idx++, b.c_str(), -1, SQLITE_TRANSIENT);
    for (auto i : intBinds)   sqlite3_bind_int (stmt, idx++, i);
    int count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    return count;
}

// --- RECEIPTS -------------------------------------------------------------
static const char* kReceiptCols =
    "id, series, number, issue_date, COALESCE(user_id,-1), COALESCE(building_id,-1), total, method, "
    "COALESCE(rf_code,''), COALESCE(paper_ref,''), COALESCE(bank_ref,''), COALESCE(notes,''), status, "
    "COALESCE(void_reason,''), COALESCE(datetime(voided_at,'localtime'),''), COALESCE(datetime(created_at,'localtime'),'')";

// "joint" when the receipt pays charges of a joint operation (the residents' shares), else "personal".
// The check walks the PAYMENT's batch (km.batch_id) — that is what the Payments view filters on.
// A receipt with no joint-batch payment AND a building user is still "personal" at this level (the
// building-as-client case); the sub-tab filters use a broader rule so it lands in Διαχείριση.
static std::string ReceiptKindSql(const std::string& idExpr) {
    return "CASE WHEN EXISTS (SELECT 1 FROM receipt_lines kl JOIN charges kc ON kc.id = kl.charge_id WHERE kl.receipt_id = " + idExpr + " AND kc.batch_id IN (SELECT batch_id FROM joint_ops)) THEN 'joint' ELSE 'personal' END";
}

static Receipt ReadReceipt(sqlite3_stmt* st) {
    auto txt = [&](int c) { const unsigned char* t = sqlite3_column_text(st, c); return std::string(t ? (const char*)t : ""); };
    Receipt r;
    r.id = sqlite3_column_int(st, 0);       r.series = txt(1);               r.number = sqlite3_column_int(st, 2);
    r.issue_date = txt(3);                  r.user_id = sqlite3_column_int(st, 4);
    r.building_id = sqlite3_column_int(st, 5);
    r.total = RoundMoney(sqlite3_column_double(st, 6));
    r.method = txt(7); r.rf_code = txt(8); r.paper_ref = txt(9); r.bank_ref = txt(10); r.notes = txt(11);
    r.status = txt(12); r.void_reason = txt(13); r.voided_at = txt(14); r.created_at = txt(15);
    if (sqlite3_column_count(st) > 16) r.kind = txt(16);
    return r;
}

static std::string JsonEsc(const std::string& in) {
    std::string o;
    for (char c : in) {
        switch (c) {
            case '"': o += "\\\""; break;  case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;  case '\r': o += "\\r"; break;  case '\t': o += "\\t"; break;
            default: if ((unsigned char)c < 0x20) { char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); o += b; } else o += c;
        }
    }
    return o;
}

static std::string receiptToJson(const Receipt& r, const std::vector<int>& paymentIds) {
    std::string ids;
    for (size_t i = 0; i < paymentIds.size(); i++) ids += (i ? "," : "") + std::to_string(paymentIds[i]);
    return "{ \"id\": " + std::to_string(r.id) + ", \"series\": \"" + JsonEsc(r.series) + "\", \"number\": " + std::to_string(r.number) +
           ", \"issue_date\": \"" + JsonEsc(r.issue_date) + "\", \"user_id\": " + std::to_string(r.user_id) +
           ", \"building_id\": " + std::to_string(r.building_id) + ", \"total\": " + FormatMoney(r.total) +
           ", \"method\": \"" + JsonEsc(r.method) + "\", \"rf_code\": \"" + JsonEsc(r.rf_code) +
           "\", \"paper_ref\": \"" + JsonEsc(r.paper_ref) + "\", \"bank_ref\": \"" + JsonEsc(r.bank_ref) +
           "\", \"status\": \"" + JsonEsc(r.status) + "\", \"payments\": [" + ids + "] }";
}




int SqliteConn::nextReceiptNumber(const std::string& series) {
    int n = 1;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT COALESCE(MAX(number),0) + 1 FROM receipts WHERE series = ?", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, (series.empty() ? std::string("A") : series).c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}


bool SqliteConn::voidReceipt(int id, const std::string& reason) {
    std::string why = reason;
    while (!why.empty() && std::isspace((unsigned char)why.back())) why.pop_back();
    if (why.empty()) { lastError_ = "Η ακύρωση απόδειξης χρειάζεται αιτιολογία."; return false; }
    Receipt old = getReceiptById(id);
    if (old.id < 0) { lastError_ = "Η απόδειξη δεν υπάρχει."; return false; }
    if (old.status == "void") { lastError_ = "Η απόδειξη είναι ήδη ακυρωμένη."; return false; }

    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "UPDATE receipts SET status='void', void_reason=?, voided_at=datetime('now') WHERE id=?", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, why.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 2, id);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return false; }
    auto ids = getReceiptPaymentIds(id);
    Receipt now = getReceiptById(id);
    return true;
}

Receipt SqliteConn::getReceiptById(int id) {
    Receipt r;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, (std::string("SELECT ") + kReceiptCols + ", " + ReceiptKindSql("receipts.id") + " FROM receipts WHERE id = ?").c_str(), -1, &st, nullptr);
    sqlite3_bind_int(st, 1, id);
    if (sqlite3_step(st) == SQLITE_ROW) r = ReadReceipt(st);
    sqlite3_finalize(st);
    return r;
}

std::vector<Receipt> SqliteConn::getReceipts(int offset, int limit) {
    std::vector<Receipt> out;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, (std::string("SELECT ") + kReceiptCols + " FROM receipts ORDER BY issue_date DESC, id DESC LIMIT ? OFFSET ?").c_str(), -1, &st, nullptr);
    sqlite3_bind_int(st, 1, limit); sqlite3_bind_int(st, 2, offset);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadReceipt(st));
    sqlite3_finalize(st);
    return out;
}

std::vector<Receipt> SqliteConn::getReceiptsForUser(int userId) {
    std::vector<Receipt> out;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, (std::string("SELECT ") + kReceiptCols + " FROM receipts WHERE user_id = ? ORDER BY issue_date DESC, id DESC").c_str(), -1, &st, nullptr);
    sqlite3_bind_int(st, 1, userId);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadReceipt(st));
    sqlite3_finalize(st);
    return out;
}



// --- AUDIT TRUST ------------------------------------------------------------------------------------
// The audit log is written by triggers inside the database, so every write path is covered (app code,
// SQL console, a future server). Rows are append-only (UPDATE/DELETE refused) and hash-chained:
//   hash = SHA-256(prev_hash ␟ id ␟ changed_at ␟ actor ␟ table ␟ record_id ␟ action ␟ old ␟ new ␟ reason ␟ category)
// so changing or removing any past entry breaks every hash after it. verifyAuditLog() also compares each
// live row with its last audited snapshot, which catches changes made after someone removed the triggers.


static std::string AuditCanonical(const std::string& prev, const std::string& id, const std::string& at,
                                  const std::string& actor, const std::string& table, const std::string& recordId,
                                  const std::string& action, const std::string& oldData, const std::string& newData,
                                  const std::string& reason, const std::string& category) {
    const char US = '\x1f';
    return prev + US + id + US + at + US + actor + US + table + US + recordId + US + action + US +
           oldData + US + newData + US + reason + US + category;
}

static void SqlAuditHash(sqlite3_context* ctx, int, sqlite3_value** argv) {
    const unsigned char* t = sqlite3_value_text(argv[0]);
    std::string h = Sha256Hex(t ? std::string((const char*)t, sqlite3_value_bytes(argv[0])) : std::string());
    sqlite3_result_text(ctx, h.c_str(), -1, SQLITE_TRANSIENT);
}
static void SqlFold(sqlite3_context* ctx, int, sqlite3_value** argv) {
    const unsigned char* t = sqlite3_value_text(argv[0]);
    std::string f = FoldGreek(t ? (const char*)t : "");
    sqlite3_result_text(ctx, f.c_str(), (int)f.size(), SQLITE_TRANSIENT);
}
// words(hay, q): every word of q is somewhere in hay (accents and capitals ignored) - the search boxes
static void SqlWords(sqlite3_context* ctx, int, sqlite3_value** argv) {
    const unsigned char* h = sqlite3_value_text(argv[0]); const unsigned char* q = sqlite3_value_text(argv[1]);
    const std::string hay = FoldGreek(h ? (const char*)h : ""), qq = FoldGreek(q ? (const char*)q : "");
    size_t i = 0; bool ok = true;
    while (ok && i < qq.size()) {
        while (i < qq.size() && (qq[i] == ' ' || qq[i] == ',')) i++;
        size_t j = i; while (j < qq.size() && qq[j] != ' ' && qq[j] != ',') j++;
        if (j > i && hay.find(qq.substr(i, j - i)) == std::string::npos) ok = false;
        i = j;
    }
    sqlite3_result_int(ctx, ok ? 1 : 0);
}
// heat(r): the thermal colour of a 0..1 position, as an IM_COL32 integer (the cube asks the database for its colours)
static void SqlHeat(sqlite3_context* ctx, int, sqlite3_value** argv) {
    sqlite3_result_int64(ctx, (sqlite3_int64)DataConn::Heat(sqlite3_value_double(argv[0])));
}
static void SqlAppActor(sqlite3_context* ctx, int, sqlite3_value**) {
    auto* self = static_cast<SqliteConn*>(sqlite3_user_data(ctx));
    sqlite3_result_text(ctx, self->auditActor_.c_str(), -1, SQLITE_TRANSIENT);
}
static void SqlAppReason(sqlite3_context* ctx, int, sqlite3_value**) {
    auto* self = static_cast<SqliteConn*>(sqlite3_user_data(ctx));
    sqlite3_result_text(ctx, self->auditReason_.c_str(), -1, SQLITE_TRANSIENT);
}

static std::string DefaultActor() {
    const char* u = std::getenv("USERNAME"); if (!u) u = std::getenv("USER");
    const char* h = std::getenv("COMPUTERNAME"); if (!h) h = std::getenv("HOSTNAME");
    std::string host = h ? h : "";
#ifndef _WIN32
    if (host.empty()) { char b[256] = {0}; if (gethostname(b, sizeof(b) - 1) == 0) host = b; }
#endif
    return std::string(u ? u : "unknown") + "@" + (host.empty() ? "unknown" : host);
}

void SqliteConn::setAuditActor(const std::string& actor) { auditActor_ = actor.empty() ? DefaultActor() : actor; }

void SqliteConn::registerSqlFunctions() {
    if (auditActor_.empty()) auditActor_ = DefaultActor();
    sqlite3_create_function_v2(db, "audit_hash", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, nullptr, SqlAuditHash, nullptr, nullptr, nullptr);
    sqlite3_create_function_v2(db, "fold", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, nullptr, SqlFold, nullptr, nullptr, nullptr);
    sqlite3_create_function_v2(db, "words", 2, SQLITE_UTF8 | SQLITE_DETERMINISTIC, nullptr, SqlWords, nullptr, nullptr, nullptr);
    sqlite3_create_function_v2(db, "heat", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, nullptr, SqlHeat, nullptr, nullptr, nullptr);
    sqlite3_create_function_v2(db, "app_actor", 0, SQLITE_UTF8, this, SqlAppActor, nullptr, nullptr, nullptr);
    sqlite3_create_function_v2(db, "app_reason", 0, SQLITE_UTF8, this, SqlAppReason, nullptr, nullptr, nullptr);
}

// json_object('c1', X."c1", ...) over the table's current columns.
static std::string JsonRowExpr(sqlite3* db, const std::string& table, const std::string& prefix) {
    std::string cols;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, ("PRAGMA table_info(" + table + ")").c_str(), -1, &st, nullptr);
    while (sqlite3_step(st) == SQLITE_ROW) {
        std::string c = (const char*)sqlite3_column_text(st, 1);
        cols += (cols.empty() ? "" : ", ") + std::string("'") + c + "', " + prefix + "\"" + c + "\"";
    }
    sqlite3_finalize(st);
    return "json_object(" + cols + ")";
}

static std::map<std::string, std::string> ExpectedAuditTriggers(sqlite3* db) {
    std::map<std::string, std::string> out;
    for (const char* t : kAuditedTables) {
        if (!TableExists(db, t)) continue;       // created by a later migration
        std::string T = t, oldJ = JsonRowExpr(db, T, "OLD."), newJ = JsonRowExpr(db, T, "NEW.");
        auto ins = [&](const std::string& action, const std::string& rid, const std::string& o, const std::string& n) {
            return "INSERT INTO audit_log (table_name, record_id, action_type, old_data, new_data, category, actor, reason) "
                   "VALUES ('" + T + "', " + rid + ", '" + action + "', " + o + ", " + n + ", 'business', app_actor(), app_reason());";
        };
        out["audit_" + T + "_ins"] = "CREATE TRIGGER audit_" + T + "_ins AFTER INSERT ON " + T + " BEGIN " + ins("INSERT", "NEW.rowid", "NULL", newJ) + " END";
        out["audit_" + T + "_upd"] = "CREATE TRIGGER audit_" + T + "_upd AFTER UPDATE ON " + T + " WHEN " + oldJ + " IS NOT " + newJ +
                                     " BEGIN " + ins("UPDATE", "NEW.rowid", oldJ, newJ) + " END";
        out["audit_" + T + "_del"] = "CREATE TRIGGER audit_" + T + "_del AFTER DELETE ON " + T + " BEGIN " + ins("DELETE", "OLD.rowid", oldJ, "NULL") + " END";
    }
    // the log itself: hash-chain each new entry; nothing may be edited or removed afterwards
    out["audit_log_chain"] =
        "CREATE TRIGGER audit_log_chain AFTER INSERT ON audit_log BEGIN "
        "UPDATE audit_log SET prev_hash = COALESCE((SELECT hash FROM audit_log WHERE id < NEW.id ORDER BY id DESC LIMIT 1), ''), "
        "hash = audit_hash(COALESCE((SELECT hash FROM audit_log WHERE id < NEW.id ORDER BY id DESC LIMIT 1), '') || char(31) || NEW.id || char(31) || "
        "COALESCE(NEW.changed_at,'') || char(31) || COALESCE(NEW.actor,'') || char(31) || COALESCE(NEW.table_name,'') || char(31) || "
        "COALESCE(NEW.record_id,'') || char(31) || COALESCE(NEW.action_type,'') || char(31) || COALESCE(NEW.old_data,'') || char(31) || "
        "COALESCE(NEW.new_data,'') || char(31) || COALESCE(NEW.reason,'') || char(31) || COALESCE(NEW.category,'')) "
        "WHERE id = NEW.id; END";
    out["audit_log_no_forged_hash"] =
        "CREATE TRIGGER audit_log_no_forged_hash BEFORE INSERT ON audit_log WHEN NEW.hash IS NOT NULL OR NEW.prev_hash IS NOT NULL "
        "BEGIN SELECT RAISE(ABORT, 'Το ιστορικό αλλαγών συμπληρώνεται μόνο από τη βάση'); END";
    out["audit_log_append_only"] =
        "CREATE TRIGGER audit_log_append_only BEFORE UPDATE ON audit_log WHEN OLD.hash IS NOT NULL "
        "OR NEW.id IS NOT OLD.id OR NEW.changed_at IS NOT OLD.changed_at OR NEW.actor IS NOT OLD.actor "
        "OR NEW.table_name IS NOT OLD.table_name OR NEW.record_id IS NOT OLD.record_id OR NEW.action_type IS NOT OLD.action_type "
        "OR NEW.old_data IS NOT OLD.old_data OR NEW.new_data IS NOT OLD.new_data OR NEW.reason IS NOT OLD.reason "
        "OR NEW.category IS NOT OLD.category "
        "BEGIN SELECT RAISE(ABORT, 'Το ιστορικό αλλαγών δεν τροποποιείται'); END";
    out["audit_log_no_delete"] =
        "CREATE TRIGGER audit_log_no_delete BEFORE DELETE ON audit_log "
        "BEGIN SELECT RAISE(ABORT, 'Το ιστορικό αλλαγών δεν διαγράφεται'); END";
    return out;
}

int SqliteConn::ensureAuditTriggers() {
    int fixed = 0;
    auto expected = ExpectedAuditTriggers(db);
    {
        std::vector<std::string> stale;
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT name FROM sqlite_master WHERE type='trigger' AND name GLOB 'audit_*'", -1, &st, nullptr);
        while (sqlite3_step(st) == SQLITE_ROW) { std::string n = (const char*)sqlite3_column_text(st, 0); if (!expected.count(n)) stale.push_back(n); }
        sqlite3_finalize(st);
        for (auto& n : stale) { executeQuery("DROP TRIGGER IF EXISTS " + n + ";"); fixed++; }
    }
    for (auto& [name, sql] : expected) {
        std::string current;
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT sql FROM sqlite_master WHERE type='trigger' AND name=?", -1, &st, nullptr);
        sqlite3_bind_text(st, 1, name.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) current = (const char*)sqlite3_column_text(st, 0);
        sqlite3_finalize(st);
        if (current == sql) continue;
        fixed++;
        executeQuery("DROP TRIGGER IF EXISTS " + name + ";");
        executeQuery(sql + ";");
    }
    return fixed;
}

// The newest trigger of a table runs first, and the log must: a change is written before the changes it causes. So after
// another trigger is made on a logged table, the log's are made again.
void SqliteConn::renewAuditTriggers() {
    for (auto& [name, sql] : ExpectedAuditTriggers(db)) { (void)sql; executeQuery("DROP TRIGGER IF EXISTS " + name + ";"); }
    ensureAuditTriggers();
}

// The identity of this database's history: the hash of its very first entry (a replaced database has another one).
static std::string AuditGenesis(sqlite3* db) {
    sqlite3_stmt* st = nullptr; std::string g;
    sqlite3_prepare_v2(db, "SELECT hash FROM audit_log WHERE hash IS NOT NULL ORDER BY id LIMIT 1", -1, &st, nullptr);
    if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_text(st, 0)) g = (const char*)sqlite3_column_text(st, 0);
    sqlite3_finalize(st);
    return g;
}
// The checkpoints that belong to this database: "<date> <id> <hash> <genesis>" lines with its genesis (older lines without one
// are kept and checked as they always were)
static std::vector<std::tuple<std::string, long long, std::string>> ReadAnchors(const std::filesystem::path& file, const std::string& genesis) {
    std::vector<std::tuple<std::string, long long, std::string>> out;
    std::ifstream in(file); std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line); std::string date, hash, gen; long long id = 0;
        if (!(ls >> date >> id >> hash)) continue;
        if ((ls >> gen) && gen != genesis) continue;          // another database's checkpoint
        out.emplace_back(date, id, hash);
    }
    return out;
}

// Appends "<local date> <last audit id> <its hash> <genesis>" to backups/audit_anchor.txt once a day. The file lives
// outside the database, so rewriting the whole chain inside the DB no longer matches the anchors.
void SqliteConn::writeAuditAnchor() {
    namespace fs = std::filesystem;
    try {
        fs::path dir = fs::path(dbPath_).parent_path() / "backups";
        fs::create_directories(dir);
        fs::path anchor = dir / (fs::path(dbPath_).stem().string() + "_audit_anchor.txt");
        auto t = std::time(nullptr); std::tm tmv{}; localtime_s(&tmv, &t);
        char today[16]; std::strftime(today, sizeof(today), "%Y-%m-%d", &tmv);
        std::string last;
        { std::ifstream in(anchor); std::string line; while (std::getline(in, line)) if (!line.empty()) last = line; }
        if (last.rfind(today, 0) == 0 && last.find(AuditGenesis(db)) != std::string::npos) return;      // today's checkpoint of THIS database is there
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT id, hash FROM audit_log WHERE hash IS NOT NULL ORDER BY id DESC LIMIT 1", -1, &st, nullptr);
        if (sqlite3_step(st) == SQLITE_ROW) {
            std::ofstream out(anchor, std::ios::app);
            out << today << " " << sqlite3_column_int64(st, 0) << " " << (const char*)sqlite3_column_text(st, 1) << " " << AuditGenesis(db) << "\n";
        }
        sqlite3_finalize(st);
    } catch (const std::exception&) {}
}

DataConn::AuditCheck SqliteConn::verifyAuditLog() { return VerifyAudit(db, dbPath_); }

// Full integrity check on any connection (the app's own, or a read-only one in a background thread).
static DataConn::AuditCheck VerifyAudit(sqlite3* db, const std::string& dbPath_) {
    DataConn::AuditCheck r;
    auto problem = [&](const std::string& p) { r.ok = false; if (r.problems.size() < 50) r.problems.push_back(p); };

    // 1. triggers present and exactly as installed
    for (auto& [name, sql] : ExpectedAuditTriggers(db)) {
        sqlite3_stmt* st = nullptr; std::string current;
        sqlite3_prepare_v2(db, "SELECT sql FROM sqlite_master WHERE type='trigger' AND name=?", -1, &st, nullptr);
        sqlite3_bind_text(st, 1, name.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) current = (const char*)sqlite3_column_text(st, 0);
        sqlite3_finalize(st);
        if (current != sql) problem("Ο μηχανισμός καταγραφής " + name + (current.empty() ? " λείπει" : " έχει αλλοιωθεί"));
    }

    // 2. hash chain
    {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT id, changed_at, actor, table_name, record_id, action_type, old_data, new_data, reason, category, "
                               "prev_hash, hash FROM audit_log ORDER BY id", -1, &st, nullptr);
        auto txt = [&](int c) { const unsigned char* t = sqlite3_column_text(st, c); return std::string(t ? (const char*)t : ""); };
        std::string prev;
        while (sqlite3_step(st) == SQLITE_ROW) {
            r.entries++;
            std::string id = txt(0), prevHash = txt(10), hash = txt(11);
            std::string expect = Sha256Hex(AuditCanonical(prev, id, txt(1), txt(2), txt(3), txt(4), txt(5), txt(6), txt(7), txt(8), txt(9)));
            if (prevHash != prev || hash != expect) { problem("Η αλυσίδα του ιστορικού σπάει στην εγγραφή #" + id); break; }
            prev = hash;
        }
        sqlite3_finalize(st);
    }

    // 3. every live row equals its last audited snapshot; nothing vanished without a DELETE entry
    long long sinceId = 0;
    {
        sqlite3_stmt* st = nullptr;
        // the most recent baseline generation (each schema change that reshapes rows takes a new one)
        sqlite3_prepare_v2(db, "SELECT COALESCE(MIN(id), 0) FROM audit_log WHERE action_type = 'BASELINE' AND actor = "
                               "(SELECT actor FROM audit_log WHERE action_type = 'BASELINE' ORDER BY id DESC LIMIT 1)", -1, &st, nullptr);
        if (sqlite3_step(st) == SQLITE_ROW) sinceId = sqlite3_column_int64(st, 0);
        sqlite3_finalize(st);
    }
    for (const char* t : kAuditedTables) {
        std::string T = t;
        if (!TableExists(db, T)) continue;
        std::string sql =
            "SELECT x.rowid FROM " + T + " x WHERE " + JsonRowExpr(db, T, "x.") + " IS NOT "
            "(SELECT new_data FROM audit_log a WHERE a.table_name = '" + T + "' AND a.record_id = x.rowid ORDER BY a.id DESC LIMIT 1) "
            "UNION ALL "
            // only entries written by the triggers (from the v7 baseline on): older app-written entries used
            // record_id loosely (a client id for residencies, a service id for service_users)
            "SELECT a.record_id FROM audit_log a WHERE a.table_name = '" + T + "' AND a.id >= " + std::to_string(sinceId) + " AND a.id = (SELECT MAX(id) FROM audit_log b "
            "WHERE b.table_name = a.table_name AND b.record_id = a.record_id) AND a.action_type != 'DELETE' "
            "AND NOT EXISTS (SELECT 1 FROM " + T + " y WHERE y.rowid = a.record_id) LIMIT 20";
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { problem("Έλεγχος " + T + ": " + sqlite3_errmsg(db)); continue; }
        while (sqlite3_step(st) == SQLITE_ROW)
            problem("Η εγγραφή " + T + " #" + std::to_string(sqlite3_column_int64(st, 0)) + " άλλαξε χωρίς καταγραφή στο ιστορικό");
        sqlite3_finalize(st);
    }

    // 3b. attachment files are still there, with the recorded size (the content hash is their file name)
    if (TableExists(db, "attachments")) {
        namespace fs = std::filesystem;
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT id, stored_path, size_bytes, file_name FROM attachments WHERE removed_at IS NULL", -1, &st, nullptr);
        while (sqlite3_step(st) == SQLITE_ROW) {
            fs::path f = fs::path(dbPath_).parent_path() / fs::u8path((const char*)sqlite3_column_text(st, 1));
            std::error_code ec;
            if (!fs::exists(f, ec) || (long long)fs::file_size(f, ec) != sqlite3_column_int64(st, 2))
                problem(std::string("Το συνημμένο «") + (const char*)sqlite3_column_text(st, 3) + "» λείπει ή έχει αλλοιωθεί");
        }
        sqlite3_finalize(st);
    }

    // 4. daily anchors written outside the database still match
    namespace fs = std::filesystem;
    fs::path anchor = fs::path(dbPath_).parent_path() / "backups" / (fs::path(dbPath_).stem().string() + "_audit_anchor.txt");
    for (auto& [date, id, hash] : ReadAnchors(anchor, AuditGenesis(db))) {
        sqlite3_stmt* st = nullptr; std::string have;
        sqlite3_prepare_v2(db, "SELECT hash FROM audit_log WHERE id = ?", -1, &st, nullptr);
        sqlite3_bind_int64(st, 1, id);
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_text(st, 0)) have = (const char*)sqlite3_column_text(st, 0);
        sqlite3_finalize(st);
        if (have != hash) problem("Το σημείο ελέγχου της " + date + " (εγγραφή #" + std::to_string(id) + ") δεν ταιριάζει με το ιστορικό");
    }
    return r;
}

// --- PAYMENT QUERIES & TOTALS IN SQL -----------------------------------------------------------------
namespace {
struct Bind { bool text; std::string s; double d; };

// WHERE clause for a PaymentFilter over "payments p" (+ the joins it needs). Binds are kept in one ordered
// list next to their placeholders, so they can never get out of step.
struct PayWhere {
    std::string joins, where = " WHERE 1=1";
    std::vector<Bind> binds;
    void text(const std::string& clause, const std::string& v) { where += clause; binds.push_back({true, v, 0}); }
    void num(const std::string& clause, double v) { where += clause; binds.push_back({false, "", v}); }
};

PayWhere BuildPayWhere(const DataConn::PaymentFilter& f) {
    PayWhere w;
    if (!f.fromDate.empty()) w.text(" AND p.charge_date >= ?", f.fromDate);
    if (!f.toDate.empty())   w.text(" AND p.charge_date <= ?", f.toDate);
    if (f.userId >= 0)       w.num(" AND p.user_id = ?", f.userId);
    if (f.serviceId >= 0)    w.num(" AND p.service_id = ?", f.serviceId);
    if (f.apartmentId >= 0)  w.num(" AND p.apartment_id = ?", f.apartmentId);
    if (f.direction == "in" || f.direction == "out") w.text(" AND p.direction = ?", f.direction);
    if (f.status == 1) w.where += " AND p.status != 'future'";
    if (f.status == 2) w.where += " AND p.status = 'future'";
    if (f.owed == 1) w.where += " AND p.balance <= 0.005";
    if (f.owed == 2) w.where += " AND p.balance > 0.005";
    if (f.missingReceipt) w.where += kMissingReceiptSql;
    if (f.partnerId >= 0) w.num(" AND p.id IN (SELECT charge_id FROM partner_costs WHERE partner_id = ?)", f.partnerId);
    if (f.minDue > 0) w.num(" AND p.amount_due >= ?", f.minDue);
    if (f.maxDue > 0) w.num(" AND p.amount_due <= ?", f.maxDue);
    if (f.joint == 4) w.where += " AND (p.batch_id IS NULL OR (p.batch_id NOT IN (SELECT batch_id FROM joint_ops) AND p.batch_id NOT IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops WHERE json_extract(params_json,'$.cost_batch') IS NOT NULL))) AND p.contract_id IS NULL";
    if (f.joint == 7) w.where += " AND p.contract_id IS NOT NULL";
    if (f.joint == 1) w.where += " AND p.batch_id IN (SELECT batch_id FROM joint_ops)";
    if (f.joint == 2) w.where += " AND (p.batch_id IS NULL OR (p.batch_id NOT IN (SELECT batch_id FROM joint_ops) AND p.batch_id NOT IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops WHERE json_extract(params_json,'$.cost_batch') IS NOT NULL)))";
    if (f.joint == 3) w.where += " AND (p.batch_id IN (SELECT batch_id FROM joint_ops) OR p.batch_id IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops WHERE json_extract(params_json,'$.cost_batch') IS NOT NULL))";
    if (f.jointOpId >= 0) w.num(" AND p.batch_id = (SELECT batch_id FROM joint_ops WHERE id = ?)", f.jointOpId);
    if (f.requireUser) w.where += " AND p.user_id IS NOT NULL";
    if (f.oursOnly) w.where += " AND COALESCE(p.batch_id, -1) NOT IN (SELECT batch_id FROM joint_ops WHERE kind <> 'fee' AND batch_id IS NOT NULL)"
                               " AND COALESCE(p.batch_id, -1) NOT IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops"
                               " WHERE kind <> 'fee' AND json_extract(params_json,'$.cost_batch') IS NOT NULL)";
    bool needNames = !f.text.empty() || !f.clientText.empty() || !f.serviceText.empty() || !f.buildingText.empty();
    if (needNames)
        w.joins = " LEFT JOIN users u ON u.id = p.user_id LEFT JOIN services s ON s.id = p.service_id"
                  " LEFT JOIN apartments ua ON ua.id = u.apartment_id LEFT JOIN buildings ub ON ub.id = ua.building_id";
    auto has = [&](const std::string& expr, const std::string& needle) {
        if (!needle.empty()) w.text(" AND instr(fold(" + expr + "), fold(?)) > 0", needle);
    };
    has("COALESCE(u.full_name,'') || ' ' || COALESCE(s.label,'') || ' ' || COALESCE(p.notes,'') || ' ' || p.status || ' ' || p.charge_date || ' ' || COALESCE(ub.address,'')", f.text);
    has("COALESCE(u.full_name,'')", f.clientText);
    has("COALESCE(s.label,'')", f.serviceText);
    has("COALESCE(p.notes,'')", f.notesText);
    has("COALESCE(ub.address,'')", f.buildingText);
    return w;
}

void BindAll(sqlite3_stmt* st, const std::vector<Bind>& binds, int first = 1) {
    int i = first;
    for (auto& b : binds) {
        if (b.text) sqlite3_bind_text(st, i++, b.s.c_str(), -1, SQLITE_TRANSIENT);
        else if (b.d == (double)(long long)b.d) sqlite3_bind_int64(st, i++, (long long)b.d);
        else sqlite3_bind_double(st, i++, b.d);
    }
}

// cents of an amount column
std::string C(const std::string& col) { return "CAST(ROUND(" + col + " * 100) AS INTEGER)"; }

const std::string kTotalsCols =
    "COUNT(*), "
    "TOTAL(CASE WHEN p.status != 'future' AND p.direction = 'in'  THEN " + C("p.amount_paid") + " END), "
    "TOTAL(CASE WHEN p.status != 'future' AND p.direction = 'out' THEN " + C("p.amount_paid") + " END), "
    "TOTAL(CASE WHEN p.direction = 'in'  AND p.balance > 0.005 THEN " + C("p.balance") + " END), "
    "TOTAL(CASE WHEN p.direction = 'out' AND p.balance > 0.005 THEN " + C("p.balance") + " END), "
    "TOTAL(CASE WHEN p.status  = 'future' AND p.direction = 'in'  THEN " + C("p.amount_due") + " END), "
    "TOTAL(CASE WHEN p.status  = 'future' AND p.direction = 'out' THEN " + C("p.amount_due") + " END), "
    "TOTAL(" + C("p.amount_due") + "), TOTAL(" + C("p.amount_paid") + ")";

DataConn::MoneyTotals ReadTotals(sqlite3_stmt* st, int c0) {
    DataConn::MoneyTotals t;
    auto e = [&](int c) { return FromCents((long long)sqlite3_column_double(st, c)); };
    t.count = sqlite3_column_int64(st, c0);
    t.collected = e(c0 + 1); t.paidOut = e(c0 + 2); t.owedIn = e(c0 + 3); t.owedOut = e(c0 + 4);
    t.futureIn = e(c0 + 5); t.futureOut = e(c0 + 6); t.dueAll = e(c0 + 7); t.paidAll = e(c0 + 8);
    return t;
}
} // namespace

std::vector<Payment> SqliteConn::findPayments(const PaymentFilter& f, PayOrder order, int offset, int limit) {
    PayWhere w = BuildPayWhere(f);
    const char* ord = order == PayOrder::DateAsc ? " ORDER BY p.charge_date, p.id"
                    : order == PayOrder::ResolutionDesc ? " ORDER BY p.resolution_date DESC, p.id DESC"
                    : " ORDER BY p.charge_date DESC, p.id DESC";
    std::string custom;
    for (auto& k : f.sort) {
        std::string d = k.second ? " ASC" : " DESC", part;
        switch (k.first) {
            case 0: part = "p.charge_date" + d; break;
            case 1: part = "(SELECT full_name FROM users WHERE users.id = p.user_id)" + d; break;
            case 2: part = "(SELECT label FROM services WHERE services.id = p.service_id)" + d; break;
            case 3: part = "p.amount_due" + d; break;
            case 4: part = "p.amount_paid" + d; break;
            case 5: part = "(p.amount_due - p.amount_paid)" + d; break;
            case 7: part = "p.created_at" + d; break;
            case 6: part = "(CASE WHEN p.status = 'future' THEN 3 WHEN p.amount_paid >= p.amount_due THEN 2 WHEN p.amount_paid > 0 THEN 1 ELSE 0 END)" + d; break;
            default: break;
        }
        if (!part.empty()) custom += (custom.empty() ? " ORDER BY " : ", ") + part;
    }
    if (!custom.empty()) { custom += ", p.id DESC"; ord = custom.c_str(); }
    std::string sql = std::string("SELECT ") + kPaymentCols + " FROM charges p" + w.joins + w.where + ord + " LIMIT ? OFFSET ?";
    std::vector<Payment> out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    BindAll(st, w.binds);
    sqlite3_bind_int(st, (int)w.binds.size() + 1, limit);
    sqlite3_bind_int(st, (int)w.binds.size() + 2, offset);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadPayment(st));
    sqlite3_finalize(st);
    return out;
}

long long SqliteConn::countPaymentsWhere(const PaymentFilter& f) {
    return paymentTotals(f).count;
}

DataConn::MoneyTotals SqliteConn::paymentTotals(const PaymentFilter& f) {
    PayWhere w = BuildPayWhere(f);
    std::string sql = "SELECT " + kTotalsCols + " FROM charges p" + w.joins + w.where;
    MoneyTotals t;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return t; }
    BindAll(st, w.binds);
    if (sqlite3_step(st) == SQLITE_ROW) t = ReadTotals(st, 0);
    sqlite3_finalize(st);
    return t;
}

std::vector<DataConn::GroupedTotals> SqliteConn::paymentTotalsBy(PayGroup group, const PaymentFilter& f) {
    PayWhere w = BuildPayWhere(f);
    std::string key = group == PayGroup::User ? "COALESCE(p.user_id,-1)"
                    : group == PayGroup::Service ? "p.service_id"
                    : group == PayGroup::Apartment ? "COALESCE(p.apartment_id,-1)"
                    : group == PayGroup::Day ? "p.charge_date"
                    : group == PayGroup::ApartmentUser ? "COALESCE(p.apartment_id,-1) || '|' || COALESCE(p.user_id,-1)"
                    : "COALESCE(p.user_id,-1) || '|' || p.service_id";
    // group by the real columns (not the text key) so SQLite can stream an index instead of sorting
    std::string groupCols = group == PayGroup::User ? "p.user_id" : group == PayGroup::Service ? "p.service_id"
                          : group == PayGroup::Apartment ? "p.apartment_id" : group == PayGroup::Day ? "p.charge_date"
                          : group == PayGroup::ApartmentUser ? "p.apartment_id, p.user_id"
                          : "p.user_id, p.service_id";
    std::string sql = "SELECT " + key + ", " + kTotalsCols + " FROM charges p" + w.joins + w.where + " GROUP BY " + groupCols;
    std::vector<GroupedTotals> out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    BindAll(st, w.binds);
    while (sqlite3_step(st) == SQLITE_ROW) {
        const unsigned char* k = sqlite3_column_text(st, 0);
        out.push_back({k ? (const char*)k : "", ReadTotals(st, 1)});
    }
    sqlite3_finalize(st);
    return out;
}

// Fast startup check: the newest daily checkpoint still matches, and every entry after it chains correctly.
// O(entries since the last checkpoint). Returns "" when fine, else the problem.
static std::string QuickAuditCheck(sqlite3* db, const std::string& dbPath) {
    namespace fs = std::filesystem;
    long long fromId = 0; std::string fromHash, lastLine;
    {
        for (auto& [date, id, hash] : ReadAnchors(fs::path(dbPath).parent_path() / "backups" / (fs::path(dbPath).stem().string() + "_audit_anchor.txt"), AuditGenesis(db))) { fromId = id; fromHash = hash; }
    }
    sqlite3_stmt* st = nullptr;
    if (fromId > 0) {
        sqlite3_prepare_v2(db, "SELECT hash FROM audit_log WHERE id = ?", -1, &st, nullptr);
        sqlite3_bind_int64(st, 1, fromId);
        std::string have;
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_text(st, 0)) have = (const char*)sqlite3_column_text(st, 0);
        sqlite3_finalize(st);
        if (have != fromHash) return "το τελευταίο σημείο ελέγχου (εγγραφή #" + std::to_string(fromId) + ") δεν ταιριάζει";
    }
    sqlite3_prepare_v2(db, "SELECT id, changed_at, actor, table_name, record_id, action_type, old_data, new_data, reason, category, "
                           "prev_hash, hash FROM audit_log WHERE id > ? ORDER BY id", -1, &st, nullptr);
    sqlite3_bind_int64(st, 1, fromId);
    auto txt = [&](int c) { const unsigned char* t = sqlite3_column_text(st, c); return std::string(t ? (const char*)t : ""); };
    std::string prev = fromHash, problem;
    bool first = true;
    while (sqlite3_step(st) == SQLITE_ROW) {
        std::string id = txt(0);
        if (first && fromId == 0) prev = txt(10);           // no checkpoint yet: start from the first row's own prev
        first = false;
        std::string expect = Sha256Hex(AuditCanonical(prev, id, txt(1), txt(2), txt(3), txt(4), txt(5), txt(6), txt(7), txt(8), txt(9)));
        if (txt(10) != prev || txt(11) != expect) { problem = "η αλυσίδα του ιστορικού σπάει στην εγγραφή #" + id; break; }
        prev = txt(11);
    }
    sqlite3_finalize(st);
    return problem;
}

// --- BILLS (charges) AND MONEY (payments) ---------------------------------------------------------------
// Savepoints instead of BEGIN so these operations nest (e.g. editPaymentWithReceipt = editPayment + receipt).
bool SqliteConn::savepoint(const char* name) {
    if (!executeQuery(std::string("SAVEPOINT ") + name + ";")) return false;
    spDepth_++;
    return true;
}
// Every operation ends here: before its savepoint is released, the charges it paid in full get their receipts,
// inside the same transaction (all or nothing).
bool SqliteConn::release(const char* name) {
    if (spDepth_ <= 1 && !issueDueReceipts()) return false;   // only the outermost operation issues (its data is complete)
    if (!executeQuery(std::string("RELEASE ") + name + ";")) return false;
    if (spDepth_ > 0) spDepth_--;
    return true;
}

// A connection-local watch list: any client charge whose balance reaches 0 is noted in temp.receipt_due.
// TEMP objects are never written to the file, so the schema and the audit chain are untouched.
void SqliteConn::setupReceiptWatch() {
    executeQuery(
        "CREATE TEMP TABLE IF NOT EXISTS receipt_due (charge_id INTEGER PRIMARY KEY);"
        "CREATE TEMP TRIGGER IF NOT EXISTS trg_receipt_due AFTER UPDATE OF balance ON main.charges "
        "WHEN NEW.direction = 'in' AND CAST(ROUND(NEW.balance*100) AS INTEGER) <= 0 AND CAST(ROUND(NEW.amount_due*100) AS INTEGER) > 0 "
        "BEGIN INSERT OR IGNORE INTO receipt_due (charge_id) VALUES (NEW.id); END;");
}

// Receipt rules:
//  * a client charge gets ONE receipt when it is paid in full, never for part payments. A package is one
//    charge per service, so one receipt per service; a contract is one charge per installment, so one per installment;
//  * an installment plan (payment_plans) gets one receipt for all its charges once the whole plan is paid;
//  * a resident's κοινόχρηστο share gets no receipt;
//  * payments to partners get no receipt from us (their τιμολόγιο is recorded instead, see payOutWithDoc).
bool SqliteConn::issueDueReceipts() {
    std::vector<int> due;
    {   sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db, "SELECT charge_id FROM temp.receipt_due ORDER BY charge_id", -1, &st, nullptr) != SQLITE_OK) return true;
        while (sqlite3_step(st) == SQLITE_ROW) due.push_back(sqlite3_column_int(st, 0));
        sqlite3_finalize(st); }
    if (due.empty()) return true;
    if (!executeQuery("DELETE FROM temp.receipt_due;")) return false;
    std::set<int> done;
    for (int cid : due) {
        if (done.count(cid)) continue;
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db,
            "SELECT COALESCE(c.batch_id,-1), "
            "  (c.direction = 'in' AND c.status != 'future' AND CAST(ROUND(c.balance*100) AS INTEGER) <= 0 AND CAST(ROUND(c.amount_due*100) AS INTEGER) > 0), "
            "  EXISTS (SELECT 1 FROM joint_ops o WHERE o.batch_id = c.batch_id), "
            "  EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id WHERE rl.charge_id = c.id AND r.status = 'issued'), "
            "  EXISTS (SELECT 1 FROM payment_plans pl WHERE pl.batch_id = c.batch_id) "
            "FROM charges c WHERE c.id = ?", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, cid);
        bool found = sqlite3_step(st) == SQLITE_ROW;
        int batch = found ? sqlite3_column_int(st, 0) : -1;
        bool paid = found && sqlite3_column_int(st, 1), joint = found && sqlite3_column_int(st, 2);
        bool receipted = found && sqlite3_column_int(st, 3), plan = found && sqlite3_column_int(st, 4);
        sqlite3_finalize(st);
        done.insert(cid);
        if (!paid || joint || receipted) continue;
        std::vector<int> ids{cid};
        std::string notes;
        if (plan) {           // the whole plan, once its last installment is paid
            int open = 0; ids.clear();
            sqlite3_prepare_v2(db, "SELECT c.id, (c.status = 'future' OR CAST(ROUND(c.balance*100) AS INTEGER) > 0) FROM charges c WHERE c.batch_id = ? AND c.direction = 'in' "
                                   "AND NOT EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id WHERE rl.charge_id = c.id AND r.status = 'issued') ORDER BY c.id", -1, &st, nullptr);
            sqlite3_bind_int(st, 1, batch);
            while (sqlite3_step(st) == SQLITE_ROW) { int id = sqlite3_column_int(st, 0); done.insert(id); if (sqlite3_column_int(st, 1)) open++; else ids.push_back(id); }
            sqlite3_finalize(st);
            if (open > 0 || ids.empty()) continue;
            PaymentPlan p = getPlanForBatch(batch);
            notes = "Εξόφληση σε " + std::to_string(p.installments) + " δόσεις — " + p.label;
        }
        if (issueChargeReceipt(ids, notes) < 0) return false;
    }
    return true;
}

// One receipt for these fully paid charges, for exactly what they billed. Dated today: a receipt is issued when the
// money is complete, so numbers and dates always run in the same order.
int SqliteConn::issueChargeReceipt(const std::vector<int>& chargeIds, const std::string& notes) {
    auto refuse = [&](const std::string& why) { lastError_ = why; return -1; };
    if (chargeIds.empty()) return refuse("Δεν υπάρχει εξοφλημένη χρέωση για απόδειξη.");
    std::string list;
    for (int id : chargeIds) list += (list.empty() ? "" : ",") + std::to_string(id);
    long long total = 0; std::set<int> users; std::set<std::string> methods; std::string bankRef;
    {   sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, ("SELECT COALESCE(SUM(CAST(ROUND(amount_due*100) AS INTEGER)),0), COUNT(DISTINCT COALESCE(user_id,-1)), MIN(COALESCE(user_id,-1)) FROM charges WHERE id IN (" + list + ")").c_str(), -1, &st, nullptr);
        if (sqlite3_step(st) == SQLITE_ROW) { total = sqlite3_column_int64(st, 0); if (sqlite3_column_int(st, 1) == 1) users.insert(sqlite3_column_int(st, 2)); }
        sqlite3_finalize(st);
        sqlite3_prepare_v2(db, ("SELECT m.method, COALESCE(m.reference,'') FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id IN (" + list + ") AND m.direction = 'in' ORDER BY m.pay_date DESC, m.id DESC").c_str(), -1, &st, nullptr);
        // the payment that completed it (the latest) says how it was paid
        while (sqlite3_step(st) == SQLITE_ROW) { std::string mth = ColText(st, 0); if (methods.empty() && !mth.empty() && mth != "unspecified") methods.insert(mth); if (bankRef.empty()) bankRef = ColText(st, 1); }
        sqlite3_finalize(st); }
    if (total <= 0) return refuse("Το σύνολο της απόδειξης πρέπει να είναι μεγαλύτερο από 0.");
    Receipt r;
    if (receiptTemplate_) r = *receiptTemplate_;
    r.id = -1; r.status = "issued";
    r.series = r.series.empty() ? "A" : r.series;
    if (!receiptTemplate_ || r.method.empty() || r.method == "unspecified") r.method = methods.size() == 1 ? *methods.begin() : "cash";
    static const char* kMethods[] = {"cash", "collector", "bank", "ebanking", "card", "iris", "other"};
    if (std::find(std::begin(kMethods), std::end(kMethods), r.method) == std::end(kMethods)) r.method = "other";
    if (r.bank_ref.empty()) r.bank_ref = bankRef;
    if (!notes.empty()) r.notes = notes;
    r.user_id = users.size() == 1 ? *users.begin() : -1;
    r.number = nextReceiptNumber(r.series);
    r.total = FromCents(total);
    { char ref[32]; std::snprintf(ref, sizeof(ref), "%s%07d", r.series.c_str(), r.number); r.rf_code = MakeRfCode(ref); }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO receipts (series, number, issue_date, user_id, building_id, total, method, rf_code, paper_ref, bank_ref, notes) "
                           "VALUES (?,?,date('now','localtime'),?,?,?,?,?,?,?,?)", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, r.series.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (st, 2, r.number);
    if (r.user_id > 0) sqlite3_bind_int(st, 3, r.user_id); else sqlite3_bind_null(st, 3);
    if (r.building_id > 0) sqlite3_bind_int(st, 4, r.building_id); else sqlite3_bind_null(st, 4);
    sqlite3_bind_double(st, 5, r.total);
    sqlite3_bind_text(st, 6, r.method.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 7, r.rf_code.c_str(), -1, SQLITE_TRANSIENT);
    auto bindOpt = [&](int i, const std::string& v) { if (v.empty()) sqlite3_bind_null(st, i); else sqlite3_bind_text(st, i, v.c_str(), -1, SQLITE_TRANSIENT); };
    // a paper number belongs to one receipt only
    bindOpt(8, issuedNow_.empty() ? r.paper_ref : std::string()); bindOpt(9, r.bank_ref); bindOpt(10, r.notes);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return refuse(std::string("Αποτυχία έκδοσης απόδειξης: ") + sqlite3_errmsg(db));
    int rid = (int)sqlite3_last_insert_rowid(db);
    if (!executeQuery("INSERT INTO receipt_lines (receipt_id, charge_id, service_id, charge_date, label, amount) "
                      "SELECT " + std::to_string(rid) + ", c.id, c.service_id, c.charge_date, COALESCE(c.notes,''), CAST(ROUND(c.amount_due*100) AS INTEGER) / 100.0 "
                      "FROM charges c WHERE c.id IN (" + list + ");"))
        return refuse(std::string("Αποτυχία γραμμών απόδειξης: ") + lastError_);
    issuedNow_.push_back(rid);
    return rid;
}
void SqliteConn::rollbackTo(const char* name) {
    std::string why = lastError_;
    executeQuery(std::string("ROLLBACK TO ") + name + "; RELEASE " + name + ";");
    if (spDepth_ > 0) spDepth_--;
    lastError_ = why;
}


int SqliteConn::insertCharge(const Payment& in, int batchId) {
    Payment p = in;
    p.amount_due = RoundMoney(p.amount_due);
    int aptId = p.apartment_id >= 0 ? p.apartment_id : apartmentAt(p.user_id, p.year, p.month, p.day);
    std::string date = PayDate(p);
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO charges (service_id, user_id, apartment_id, charge_date, amount_due, amount_paid, balance, status, "
                           "direction, notes, resolution_date, resolved_at, created_at, batch_id) "
                           "VALUES (?,?,?,?,?,0,?,?,?,?,?, datetime(?11,'utc'), COALESCE(datetime(?12,'utc'), datetime('now')), ?13)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, p.service_id);
    if (p.user_id > 0) sqlite3_bind_int(st, 2, p.user_id); else sqlite3_bind_null(st, 2);
    if (aptId > 0) sqlite3_bind_int(st, 3, aptId); else sqlite3_bind_null(st, 3);
    sqlite3_bind_text(st, 4, date.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 5, p.amount_due);
    sqlite3_bind_double(st, 6, p.amount_due);                       // balance before any money
    sqlite3_bind_text(st, 7, p.status.empty() ? "paid" : p.status.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 8, p.direction.empty() ? "in" : p.direction.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 9, p.notes.c_str(), -1, SQLITE_TRANSIENT);
    if (p.resolution_date.empty()) sqlite3_bind_null(st, 10); else sqlite3_bind_text(st, 10, p.resolution_date.c_str(), -1, SQLITE_TRANSIENT);
    if (p.resolved_at.empty()) sqlite3_bind_null(st, 11); else sqlite3_bind_text(st, 11, p.resolved_at.c_str(), -1, SQLITE_TRANSIENT);
    if (p.created_at.empty()) sqlite3_bind_null(st, 12); else sqlite3_bind_text(st, 12, p.created_at.c_str(), -1, SQLITE_TRANSIENT);
    if (batchId > 0) sqlite3_bind_int(st, 13, batchId); else sqlite3_bind_null(st, 13);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return -1;
    int cid = (int)sqlite3_last_insert_rowid(db);
    if (in.partner_id > 0 && p.direction == "in") setChargePartner(cid, in.partner_id);     // a charge names its partner: a tag only
    if (in.partner_id > 0 && p.direction == "out") {
        sqlite3_prepare_v2(db, "INSERT INTO partner_costs (charge_id, partner_id) VALUES (?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, cid); sqlite3_bind_int(st, 2, in.partner_id);
        rc = sqlite3_step(st);
        if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
        sqlite3_finalize(st);
        if (rc != SQLITE_DONE) return -1;
    }
    if (in.offer_id > 0) {                     // the claimed offer: list price and discount, next to the charge
        double list = RoundMoney(in.list_price), disc = MoneySub(list, p.amount_due);
        if (ToCents(disc) > 0) {
            sqlite3_prepare_v2(db, "INSERT INTO offer_uses (offer_id, charge_id, list_price, discount) VALUES (?,?,?,?)", -1, &st, nullptr);
            sqlite3_bind_int(st, 1, in.offer_id); sqlite3_bind_int(st, 2, cid);
            sqlite3_bind_double(st, 3, list); sqlite3_bind_double(st, 4, disc);
            rc = sqlite3_step(st);
            if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
            sqlite3_finalize(st);
            if (rc != SQLITE_DONE) return -1;
        }
    }
    return cid;
}

int SqliteConn::insertMoney(const MoneyPayment& in) {
    MoneyPayment m = in;
    m.amount = RoundMoney(m.amount);
    if (ToCents(m.amount) <= 0) { lastError_ = "Το ποσό της πληρωμής πρέπει να είναι μεγαλύτερο από 0."; return -1; }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO payments (user_id, pay_date, amount, direction, method, reference, notes, batch_id, created_at) "
                           "VALUES (?,?,?,?,?,?,?,?, COALESCE(datetime(?9,'utc'), datetime('now')))", -1, &st, nullptr);
    if (m.user_id > 0) sqlite3_bind_int(st, 1, m.user_id); else sqlite3_bind_null(st, 1);
    sqlite3_bind_text(st, 2, m.pay_date.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 3, m.amount);
    sqlite3_bind_text(st, 4, m.direction.empty() ? "in" : m.direction.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 5, m.method.empty() ? "unspecified" : m.method.c_str(), -1, SQLITE_TRANSIENT);
    if (m.reference.empty()) sqlite3_bind_null(st, 6); else sqlite3_bind_text(st, 6, m.reference.c_str(), -1, SQLITE_TRANSIENT);
    if (m.notes.empty()) sqlite3_bind_null(st, 7); else sqlite3_bind_text(st, 7, m.notes.c_str(), -1, SQLITE_TRANSIENT);
    if (m.batch_id > 0) sqlite3_bind_int(st, 8, m.batch_id); else sqlite3_bind_null(st, 8);
    if (m.created_at.empty()) sqlite3_bind_null(st, 9); else sqlite3_bind_text(st, 9, m.created_at.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? (int)sqlite3_last_insert_rowid(db) : -1;
}

bool SqliteConn::allocate(int paymentId, int chargeId, double amount) {
    amount = RoundMoney(amount);
    if (ToCents(amount) <= 0) return true;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO allocations (payment_id, charge_id, amount) VALUES (?,?,?) "
                           "ON CONFLICT(payment_id, charge_id) DO UPDATE SET amount = (CAST(ROUND(amount*100) AS INTEGER) + CAST(ROUND(excluded.amount*100) AS INTEGER)) / 100.0",
                       -1, &st, nullptr);
    sqlite3_bind_int(st, 1, paymentId); sqlite3_bind_int(st, 2, chargeId); sqlite3_bind_double(st, 3, amount);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE;
}

// Moves the money paid on a charge to `desiredPaid` the way the old single-line screens expect:
// more -> a new payment (same client/date/direction, in the charge's batch); less -> trims payments that pay only
// this charge and have no issued receipt (newest first). Anything else (receipted money, money shared with other
// bills) is refused with a message pointing to the client's payments.
bool SqliteConn::reconcilePaid(int chargeId, double desiredPaid) {
    Payment c = getPaymentById(chargeId);
    long long want = ToCents(desiredPaid), have = ToCents(c.amount_paid), due = ToCents(c.amount_due);
    if (want == have) return true;
    if (want > have) {
        long long addMoney = want - have;
        long long addAlloc = std::min(want, std::max(due, 0LL)) - have;
        MoneyPayment m;
        m.user_id = c.user_id; m.direction = c.direction; m.batch_id = c.batch_id;
        char d[16]; std::snprintf(d, sizeof(d), "%04d-%02d-%02d", c.year, c.month, c.day); m.pay_date = d;
        m.amount = FromCents(addMoney);
        int mid = insertMoney(m);
        if (mid < 0) return false;
        return addAlloc <= 0 || allocate(mid, chargeId, FromCents(addAlloc));
    }
    long long toRemove = have - want;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db,
        "SELECT a.id, a.payment_id, CAST(ROUND(a.amount*100) AS INTEGER), CAST(ROUND(m.amount*100) AS INTEGER), "
        "       (SELECT COUNT(*) FROM allocations x WHERE x.payment_id = a.payment_id), "
        "       COALESCE((SELECT status FROM receipts r WHERE r.id = m.receipt_id), '') "
        "FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = ? ORDER BY a.payment_id DESC", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, chargeId);
    struct Row { long long allocId, payId, alloc, money, nAlloc; std::string rstatus; };
    std::vector<Row> rows;
    while (sqlite3_step(st) == SQLITE_ROW)
        rows.push_back({sqlite3_column_int64(st, 0), sqlite3_column_int64(st, 1), sqlite3_column_int64(st, 2),
                        sqlite3_column_int64(st, 3), sqlite3_column_int64(st, 4), (const char*)sqlite3_column_text(st, 5)});
    sqlite3_finalize(st);
    for (auto& r : rows) {
        if (toRemove <= 0) break;
        if (r.rstatus == "issued" || r.nAlloc != 1) continue;
        long long cut = std::min(toRemove, r.alloc);
        long long newAlloc = r.alloc - cut, newMoney = r.money - cut;
        std::string sql = newAlloc > 0
            ? "UPDATE allocations SET amount = " + std::to_string(newAlloc) + " / 100.0 WHERE id = " + std::to_string(r.allocId) + ";"
            : "DELETE FROM allocations WHERE id = " + std::to_string(r.allocId) + ";";
        sql += newMoney > 0
            ? "UPDATE payments SET amount = " + std::to_string(newMoney) + " / 100.0 WHERE id = " + std::to_string(r.payId) + ";"
            : "DELETE FROM payments WHERE id = " + std::to_string(r.payId) + ";";
        if (!executeQuery(sql)) return false;
        toRemove -= cut;
    }
    if (toRemove > 0) {
        lastError_ = "Η μείωση του πληρωμένου ποσού αφορά πληρωμή με απόδειξη ή πληρωμή που εξοφλεί κι άλλες χρεώσεις. "
                     "Ακυρώστε την απόδειξη ή διορθώστε την πληρωμή από την καρτέλα του πελάτη.";
        return false;
    }
    return true;
}

bool SqliteConn::reviseCharge(int chargeId, double newDue, double newPaid, const std::string& reason) {
    Payment c = getPaymentById(chargeId);
    if (c.id <= 0) { lastError_ = "Η χρέωση δεν βρέθηκε."; return false; }
    newDue = RoundMoney(newDue); newPaid = RoundMoney(newPaid);
    if (ToCents(newDue) < 0 || ToCents(newPaid) < 0) { lastError_ = "Τα ποσά δεν μπορεί να είναι αρνητικά."; return false; }
    if (ToCents(newPaid) > ToCents(newDue)) { lastError_ = "Το πληρωμένο ποσό ξεπερνά το νέο ποσό της χρέωσης: μειώστε πρώτα το πληρωμένο."; return false; }
    const std::string keepReason = auditReason_;
    auditReason_ = reason.empty() ? "Διόρθωση από το Ιστορικό ενεργειών" : "Διόρθωση: " + reason;
    auto done = [&](bool ok) { auditReason_ = keepReason; return ok; };
    if (!savepoint("revise_charge")) return done(false);
    // paid first when it goes down (the amount may go under the old paid), the amount first when it goes up
    const bool paidDown = ToCents(newPaid) < ToCents(c.amount_paid);
    if (paidDown && !reconcilePaid(chargeId, newPaid)) { rollbackTo("revise_charge"); return done(false); }
    if (ToCents(newDue) != ToCents(c.amount_due)) {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "UPDATE charges SET amount_due = ? WHERE id = ?", -1, &st, nullptr);
        sqlite3_bind_double(st, 1, newDue); sqlite3_bind_int(st, 2, chargeId);
        const int rc = sqlite3_step(st);
        if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
        sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { rollbackTo("revise_charge"); return done(false); }
    }
    if (!paidDown && !reconcilePaid(chargeId, newPaid)) { rollbackTo("revise_charge"); return done(false); }
    if (!release("revise_charge")) { rollbackTo("revise_charge"); return done(false); }
    return done(true);
}

int SqliteConn::jointOpOfCharge(int chargeId) {
    sqlite3_stmt* st = nullptr; int id = -1;
    if (sqlite3_prepare_v2(db, "SELECT o.id FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id "
                               "   OR CAST(json_extract(o.params_json, '$.cost_batch') AS INTEGER) = c.batch_id "
                               "WHERE c.id = ? AND c.batch_id IS NOT NULL LIMIT 1", -1, &st, nullptr) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, chargeId);
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return id;
}

bool SqliteConn::addPayment(const Payment& in) {
    return addPaymentsWithReceipt({in}, "", nullptr) > 0;
}

int SqliteConn::insertPayment(const Payment& in, int batchId) {   // a charge + the money already paid on it
    int cid = insertCharge(in, batchId);
    if (cid < 0) return -1;
    if (in.status != "future" && ToCents(in.amount_paid) > 0 && !reconcilePaid(cid, in.amount_paid)) return -1;
    return cid;
}

int SqliteConn::addPaymentBatch(const std::vector<Payment>& lines, const std::string& label) {
    if (addPaymentsWithReceipt(lines, label, nullptr) < 0) return -1;
    if (lines.size() < 2) return 0;
    sqlite3_stmt* st = nullptr; int id = -1;
    sqlite3_prepare_v2(db, "SELECT MAX(id) FROM payment_batches", -1, &st, nullptr);
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return id;
}

// Charges (one, or several as one batch) + the money paid now as ONE payment per client & direction (a package
// paid at once is one transfer), allocated per charge; optionally its receipt. All or nothing.
int SqliteConn::addPaymentsWithReceipt(const std::vector<Payment>& lines, const std::string& batchLabel, const Receipt* receipt, bool receiptPerLine) {
    if (lines.empty()) { lastError_ = "Δεν υπάρχουν πληρωμές για καταχώριση."; return -1; }
    if (!savepoint("add_lines")) return -1;
    auto fail = [&]() { rollbackTo("add_lines"); lastError_ = "Δεν αποθηκεύτηκε τίποτα: " + lastError_; return -1; };
    int batchId = -1;
    if (lines.size() > 1) {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "INSERT INTO payment_batches (label) VALUES (?)", -1, &st, nullptr);
        sqlite3_bind_text(st, 1, batchLabel.c_str(), -1, SQLITE_TRANSIENT);
        int rc = sqlite3_step(st);
        sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
        batchId = (int)sqlite3_last_insert_rowid(db);
    }
    std::vector<int> charges;
    std::map<std::tuple<int, std::string, int>, std::vector<std::pair<int, Payment>>> paidNow;   // (client, direction, line when one receipt per line) -> lines
    for (const auto& p : lines) {
        int cid = insertCharge(p, batchId);
        if (cid < 0) return fail();
        charges.push_back(cid);
        if (p.status != "future" && ToCents(p.amount_paid) > 0)
            paidNow[{p.user_id, p.direction.empty() ? "in" : p.direction, receiptPerLine ? (int)charges.size() : 0}].push_back({cid, p});
    }
    std::vector<int> moneyIds;
    for (auto& [key, group] : paidNow) {
        long long total = 0;
        for (auto& [cid, p] : group) total += ToCents(p.amount_paid);
        MoneyPayment m;
        m.user_id = std::get<0>(key); m.direction = std::get<1>(key); m.amount = FromCents(total); m.batch_id = batchId;
        m.pay_date = PayDate(group.front().second);
        if (receipt) { m.method = receipt->method; m.reference = receipt->bank_ref; }
        int mid = insertMoney(m);
        if (mid < 0) return fail();
        if (std::get<1>(key) != "out") moneyIds.push_back(mid);        // a receipt covers money received, never our own payments
        for (auto& [cid, p] : group) {
            double alloc = std::min(RoundMoney(p.amount_paid), RoundMoney(p.amount_due));
            if (!allocate(mid, cid, alloc)) return fail();
        }
    }
    // receipts: each line that is now paid in full gets its own (issued on release); `receipt` only says how it was paid
    (void)receiptPerLine;
    receiptTemplate_ = receipt; issuedNow_.clear();
    bool ok = release("add_lines");
    receiptTemplate_ = nullptr;
    if (!ok) return fail();
    return charges.front();
}

bool SqliteConn::isMonthlyShare(int chargeId) {
    sqlite3_stmt* st = nullptr; bool yes = false;
    sqlite3_prepare_v2(db, "SELECT 1 FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE c.id = ? AND o.kind = 'monthly'", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, chargeId); yes = sqlite3_step(st) == SQLITE_ROW; sqlite3_finalize(st);
    return yes;
}

bool SqliteConn::editPayment(int id, const Payment& in) {
    Payment p = in;
    p.amount_due = RoundMoney(p.amount_due);
    Payment old = getPaymentById(id);
    if (old.contract_id > 0 && ToCents(old.amount_due) != ToCents(p.amount_due)) { lastError_ = "Το ποσό δόσης σύμβασης δεν αλλάζει."; return false; }
    if (isMonthlyShare(id) && (ToCents(old.amount_due) != ToCents(p.amount_due) || old.user_id != p.user_id)) { lastError_ = "Το μερίδιο μηνιαίων εξόδων δεν αλλάζει: ακυρώστε όλη την καταχώριση."; return false; }
    if (old.user_id != p.user_id) {          // money that also paid other charges can't follow this one to someone else
        sqlite3_stmt* sh = nullptr; bool shared = false;
        sqlite3_prepare_v2(db, "SELECT 1 FROM allocations a WHERE a.charge_id = ?1 AND EXISTS (SELECT 1 FROM allocations x WHERE x.payment_id = a.payment_id AND x.charge_id <> ?1)", -1, &sh, nullptr);
        sqlite3_bind_int(sh, 1, id); shared = sqlite3_step(sh) == SQLITE_ROW; sqlite3_finalize(sh);
        if (shared) { lastError_ = "Η πληρωμή αυτής της χρέωσης εξοφλεί κι άλλες χρεώσεις: ο πελάτης δεν αλλάζει."; return false; }
    }
    int aptId = p.apartment_id;
    if (aptId < 0) {
        bool moved = old.user_id != p.user_id || old.year != p.year || old.month != p.month || old.day != p.day;
        aptId = moved ? apartmentAt(p.user_id, p.year, p.month, p.day) : old.apartment_id;
    }
    if (!savepoint("edit_line")) return false;
    std::string date = PayDate(p);
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db, "UPDATE charges SET charge_date=?, amount_due=?, status=?, notes=?, user_id=?, direction=?, "
                           "resolution_date=?, resolved_at=datetime(?8,'utc'), apartment_id=? WHERE id=?", -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, date.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 2, p.amount_due);
    sqlite3_bind_text(stmt, 3, p.status.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, p.notes.c_str(), -1, SQLITE_TRANSIENT);
    if (p.user_id > 0) sqlite3_bind_int(stmt, 5, p.user_id); else sqlite3_bind_null(stmt, 5);
    sqlite3_bind_text(stmt, 6, p.direction.empty() ? "in" : p.direction.c_str(), -1, SQLITE_TRANSIENT);
    if (p.resolution_date.empty()) sqlite3_bind_null(stmt, 7); else sqlite3_bind_text(stmt, 7, p.resolution_date.c_str(), -1, SQLITE_TRANSIENT);
    if (p.resolved_at.empty()) sqlite3_bind_null(stmt, 8); else sqlite3_bind_text(stmt, 8, p.resolved_at.c_str(), -1, SQLITE_TRANSIENT);
    if (aptId > 0) sqlite3_bind_int(stmt, 9, aptId); else sqlite3_bind_null(stmt, 9);
    sqlite3_bind_int(stmt, 10, id);
    int rc = sqlite3_step(stmt);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);   // e.g. refused: settled with a receipted payment
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) { rollbackTo("edit_line"); return false; }
    // money paid only for this line follows the line's client / date / direction (as the old single-row model did)
    std::string sid = std::to_string(id);
    if (!executeQuery("UPDATE payments SET user_id = (SELECT user_id FROM charges WHERE id = " + sid + "), "
                      "direction = (SELECT direction FROM charges WHERE id = " + sid + ") "
                      "WHERE id IN (SELECT a.payment_id FROM allocations a WHERE a.charge_id = " + sid + ") "
                      "AND (SELECT COUNT(*) FROM allocations x WHERE x.payment_id = payments.id) = 1 "
                      "AND (receipt_id IS NULL OR (SELECT status FROM receipts r WHERE r.id = payments.receipt_id) = 'void') "
                      "AND (user_id IS NOT (SELECT user_id FROM charges WHERE id = " + sid + ") "
                      "  OR direction IS NOT (SELECT direction FROM charges WHERE id = " + sid + "));"))
        { rollbackTo("edit_line"); return false; }
    double desired = p.status == "future" ? 0.0 : p.amount_paid;
    if (!reconcilePaid(id, desired)) { rollbackTo("edit_line"); return false; }
    { Payment now = getPaymentById(id);
      if (ToCents(now.amount_paid) > ToCents(now.amount_due)) { lastError_ = "Το ποσό της χρέωσης δεν μπορεί να είναι μικρότερο από όσα έχουν πληρωθεί (" + FormatMoney(now.amount_paid) + " €)."; rollbackTo("edit_line"); return false; } }
    if (!closePlanIfPaid(old.batch_id)) { rollbackTo("edit_line"); return false; }
    if (!release("edit_line")) { rollbackTo("edit_line"); return false; }
    return true;
}

bool SqliteConn::payOutCharge(int chargeId, double amount, const std::string& payDate) {
    Payment c = getPaymentById(chargeId);
    if (c.id <= 0 || c.direction != "out") { lastError_ = "Η γραμμή δεν είναι κόστος που πληρώνουμε."; return false; }
    long long a = ToCents(amount), bal = ToCents(c.balance);
    if (a <= 0) { lastError_ = "Το ποσό πρέπει να είναι μεγαλύτερο από 0."; return false; }
    if (a > bal) { lastError_ = "Το ποσό ξεπερνά αυτό που οφείλουμε (" + FormatMoney(c.balance) + " €)."; return false; }
    if (payDate.size() != 10) { lastError_ = "Μη έγκυρη ημερομηνία."; return false; }
    if (!savepoint("pay_out")) return false;
    MoneyPayment m; m.user_id = -1; m.direction = "out"; m.amount = FromCents(a); m.batch_id = c.batch_id; m.pay_date = payDate;
    int mid = insertMoney(m);
    if (mid < 0 || !allocate(mid, chargeId, FromCents(a))) { rollbackTo("pay_out"); return false; }
    if (a == bal && !executeQuery("UPDATE charges SET status = 'paid' WHERE id = " + std::to_string(chargeId) + ";")) { rollbackTo("pay_out"); return false; }
    return release("pay_out");
}
// A payment to a partner with the document he gave us for it (docType "invoice", "receipt", or "" for none). All or nothing.
bool SqliteConn::payOutWithDoc(int chargeId, double amount, const std::string& payDate, const std::string& method, const std::string& docType, const std::string& number, const std::string& docDate, const std::string& notes) {
    Payment c = getPaymentById(chargeId);
    if (c.id <= 0 || c.direction != "out") { lastError_ = "Η γραμμή δεν είναι κόστος που πληρώνουμε."; return false; }
    long long a = ToCents(amount), bal = ToCents(c.balance);
    if (a <= 0) { lastError_ = "Το ποσό πρέπει να είναι μεγαλύτερο από 0."; return false; }
    if (a > bal) { lastError_ = "Το ποσό ξεπερνά αυτό που οφείλουμε (" + FormatMoney(c.balance) + " €)."; return false; }
    if (payDate.size() != 10) { lastError_ = "Μη έγκυρη ημερομηνία."; return false; }
    if (!docType.empty() && docDate.size() != 10) { lastError_ = "Ορίστε την ημερομηνία του παραστατικού."; return false; }
    // the partner's τιμολόγιο is for the whole job: it is recorded with the payment that settles it in full
    if (!docType.empty() && a != bal) {
        lastError_ = "Το παραστατικό του συνεργάτη καταχωρίζεται με την εξόφληση: πληρώστε όλο το υπόλοιπο (" + FormatMoney(c.balance) +
                     " €) ή καταχωρίστε την πληρωμή χωρίς παραστατικό και προσθέστε το όταν εξοφληθεί.";
        return false;
    }
    if (!savepoint("pay_doc")) return false;
    MoneyPayment m; m.user_id = -1; m.direction = "out"; m.amount = FromCents(a); m.batch_id = c.batch_id; m.pay_date = payDate; m.method = method; m.reference = number;
    int mid = insertMoney(m);
    if (mid < 0 || !allocate(mid, chargeId, FromCents(a))) { rollbackTo("pay_doc"); return false; }
    if (!docType.empty()) {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "INSERT INTO partner_docs (payment_id, charge_id, partner_id, doc_type, number, doc_date, amount, notes) VALUES (?,?,(SELECT partner_id FROM partner_costs WHERE charge_id = ?2),?,?,?,?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, mid); sqlite3_bind_int(st, 2, chargeId); sqlite3_bind_text(st, 3, docType.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 4, number.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 5, docDate.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_double(st, 6, RoundMoney(c.amount_due)); sqlite3_bind_text(st, 7, notes.c_str(), -1, SQLITE_TRANSIENT);   // the full job
        const int rc = sqlite3_step(st); if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { rollbackTo("pay_doc"); return false; }
    }
    return release("pay_doc");
}

std::vector<DataConn::PartnerDoc> SqliteConn::getPartnerDocs(int partnerId, const std::string& from, const std::string& to) {
    std::vector<PartnerDoc> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT d.id, d.payment_id, COALESCE(d.partner_id,-1), COALESCE(pr.name,''), d.doc_type, COALESCE(d.number,''), d.doc_date, d.amount, COALESCE(d.notes,''), COALESCE(m.pay_date,''), COALESCE(m.method,''), COALESCE(s.label,''), COALESCE(d.charge_id,-1) "
                               "FROM partner_docs d LEFT JOIN partners pr ON pr.id = d.partner_id LEFT JOIN payments m ON m.id = d.payment_id LEFT JOIN charges c ON c.id = d.charge_id LEFT JOIN services s ON s.id = c.service_id "
                               "WHERE (?1 <= 0 OR d.partner_id = ?1) AND (?2 = '' OR d.doc_date >= ?2) AND (?3 = '' OR d.doc_date <= ?3) ORDER BY d.doc_date DESC, d.id DESC", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, partnerId); sqlite3_bind_text(st, 2, from.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, to.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        PartnerDoc d; d.id = sqlite3_column_int(st, 0); d.payment_id = sqlite3_column_int(st, 1); d.partner_id = sqlite3_column_int(st, 2); d.partner = ColText(st, 3); d.type = ColText(st, 4); d.number = ColText(st, 5);
        d.date = ColText(st, 6); d.amount = RoundMoney(sqlite3_column_double(st, 7)); d.notes = ColText(st, 8); d.pay_date = ColText(st, 9); d.method = ColText(st, 10); d.what = ColText(st, 11); d.charge_id = sqlite3_column_int(st, 12);
        out.push_back(d);
    }
    sqlite3_finalize(st);
    return out;
}

// What a charge is: part of a contract, of a package (several different services charged together), or a single service.
#define KIND_SQL "CASE WHEN c.contract_id IS NOT NULL THEN 'contract' WHEN c.batch_id IS NOT NULL AND (SELECT COUNT(DISTINCT x.service_id) FROM charges x WHERE x.batch_id = c.batch_id AND x.direction = 'in') > 1 THEN 'package' ELSE 'service' END"
static const int kCubePackageBase = 1000000;      // contracts cube: a package contract's key = this + the package id
#define OURS_SQL "(c.batch_id IS NULL OR (c.batch_id NOT IN (SELECT batch_id FROM joint_ops WHERE batch_id IS NOT NULL) AND c.batch_id NOT IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops WHERE json_extract(params_json,'$.cost_batch') IS NOT NULL)))"

std::vector<DataConn::ClientMix> SqliteConn::clientMix(const std::string& from, const std::string& to) {
    std::vector<ClientMix> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT user_id, SUM(CASE WHEN k='service' THEN v ELSE 0 END), SUM(CASE WHEN k='package' THEN v ELSE 0 END), SUM(CASE WHEN k='contract' THEN v ELSE 0 END) FROM ("
                               "SELECT c.user_id AS user_id, " KIND_SQL " AS k, CAST(ROUND(c.amount_due*100) AS INTEGER) AS v FROM charges c WHERE c.direction = 'in' AND c.status != 'future' AND c.user_id IS NOT NULL AND " OURS_SQL
                               " AND (?1 = '' OR c.charge_date >= ?1) AND (?2 = '' OR c.charge_date <= ?2)) GROUP BY user_id", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, from.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, to.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) { ClientMix m; m.user_id = sqlite3_column_int(st, 0); m.services = FromCents(sqlite3_column_int64(st, 1)); m.packages = FromCents(sqlite3_column_int64(st, 2)); m.contracts = FromCents(sqlite3_column_int64(st, 3)); out.push_back(m); }
    sqlite3_finalize(st);
    return out;
}

std::vector<DataConn::ProfitRow> SqliteConn::profitAnalysis(const std::string& from, const std::string& to) {
    std::vector<ProfitRow> out; sqlite3_stmt* st = nullptr;
    const char* sql =
        "SELECT k, label, SUM(d='in'), SUM(CASE WHEN d='in' THEN due ELSE 0 END), SUM(CASE WHEN d='out' THEN due ELSE 0 END), SUM(CASE WHEN d='in' THEN paid ELSE 0 END), SUM(CASE WHEN d='in' THEN bal ELSE 0 END), SUM(CASE WHEN d='out' THEN paid ELSE 0 END), SUM(CASE WHEN d='out' THEN bal ELSE 0 END), COUNT(DISTINCT CASE WHEN d='in' THEN uid END), "
        "  SUM(CASE WHEN d='in' THEN wdays ELSE 0 END) / NULLIF(SUM(CASE WHEN d='in' THEN paid ELSE 0 END),0) FROM ("
        " SELECT " KIND_SQL " AS k, CASE WHEN c.contract_id IS NOT NULL THEN COALESCE((SELECT label FROM contracts WHERE id = c.contract_id),'') "
        "   WHEN (" KIND_SQL ") = 'package' THEN COALESCE(NULLIF((SELECT label FROM payment_batches WHERE id = c.batch_id),''),'Πακέτο') ELSE COALESCE(s.label,'') END AS label, x.direction AS d, c.user_id AS uid, "
        "   CAST(ROUND(x.amount_due*100) AS INTEGER) AS due, CAST(ROUND(x.amount_paid*100) AS INTEGER) AS paid, CAST(ROUND(x.balance*100) AS INTEGER) AS bal, "
        "   COALESCE((SELECT SUM(CAST(ROUND(a.amount*100) AS INTEGER) * MAX(0, julianday(m.pay_date) - julianday(x.charge_date))) FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = x.id),0) AS wdays "
        // x = the line itself; c = what it belongs to. What an Εκκαθάριση owes the partner belongs to the job it settled: same
        // service / package / contract and same date, so the job shows its final profit once it is settled.
        " FROM charges x JOIN charges c ON c.id = COALESCE((SELECT sl.charge_id FROM settlement_lines sl WHERE sl.cost_charge_id = x.id), x.id) "
        " LEFT JOIN services s ON s.id = c.service_id WHERE x.status != 'future' AND " OURS_SQL " AND (?1 = '' OR c.charge_date >= ?1) AND (?2 = '' OR c.charge_date <= ?2)"
        ") GROUP BY k, label";
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, from.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, to.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        ProfitRow r; r.kind = ColText(st, 0); r.label = ColText(st, 1); r.lines = sqlite3_column_int(st, 2); r.charged = FromCents(sqlite3_column_int64(st, 3)); r.cost = FromCents(sqlite3_column_int64(st, 4));
        r.collected = FromCents(sqlite3_column_int64(st, 5)); r.owed = FromCents(sqlite3_column_int64(st, 6)); r.costPaid = FromCents(sqlite3_column_int64(st, 7)); r.costOwed = FromCents(sqlite3_column_int64(st, 8)); r.clients = sqlite3_column_int(st, 9);
        r.avgDays = sqlite3_column_type(st, 10) == SQLITE_NULL ? -1.0 : sqlite3_column_double(st, 10);
        out.push_back(r);
    }
    sqlite3_finalize(st);
    return out;
}

// The scores (src/Score.h). One pass over our own charges, one over their payments.
std::vector<DataConn::ScoreRow> SqliteConn::scoreRows(int by, const std::string& since, const std::string& until) {
    std::vector<ScoreRow> out; if (by < 0 || by > 3) return out;
    const bool contracts = by == 1 || by == 3;
    const std::string name = by < 2 ? "COALESCE(u.full_name,'')" : by == 2 ? "COALESCE(s.label,'')"
        : "COALESCE((SELECT m.label FROM contracts k JOIN master_services m ON m.id = k.source_id WHERE k.id = c.contract_id AND k.source_type = 'package'), (SELECT label FROM contracts WHERE id = c.contract_id), '')";
    const std::string key = by < 2 ? "CAST(c.user_id AS TEXT)" : name;
    const std::string from = " FROM charges c JOIN users u ON u.id = c.user_id LEFT JOIN services s ON s.id = c.service_id ",
        mine = std::string(" c.direction = 'in' AND COALESCE(u.resident,0) = 0 AND ") + OURS_SQL + (contracts ? " AND c.contract_id IS NOT NULL " : " AND c.contract_id IS NULL ")
        + (by == 3 ? "AND NOT EXISTS (SELECT 1 FROM contracts k WHERE k.id = c.contract_id AND COALESCE(k.to_be_distributed,0) = 1) " : "");
    struct Acc { ScoreRow r; long long cleared = 0, waiting = 0, owed = 0, late = 0, came = 0; double points = 0, rated = 0; std::set<int> jobs, clients; };
    std::map<std::string, Acc> at; sqlite3_stmt* st = nullptr;
    std::string sql = "SELECT " + key + ", " + name + ", c.id, c.user_id, COALESCE(c.contract_id,-1), CAST(ROUND(c.amount_paid*100) AS INTEGER), CAST(ROUND(c.balance*100) AS INTEGER), c.status = 'future', "
        "julianday('now','localtime','start of day') - julianday(c.charge_date), (?1 = '' OR c.charge_date >= ?1), (SELECT SUM(CAST(ROUND(l.our_profit*100) AS INTEGER)) FROM settlement_lines l WHERE l.charge_id = c.id), (SELECT SUM(CAST(ROUND(l.gross*100) AS INTEGER)) FROM settlement_lines l WHERE l.charge_id = c.id)" + from + "WHERE (?2 = '' OR c.charge_date <= ?2) AND" + mine;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, since.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, until.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        const long long paid = sqlite3_column_int64(st, 5), bal = std::max(0LL, (long long)sqlite3_column_int64(st, 6));
        const bool future = sqlite3_column_int(st, 7) != 0, inPeriod = sqlite3_column_int(st, 9) != 0; const double days = std::max(0.0, sqlite3_column_double(st, 8));
        if (future && paid <= 0) continue;                            // not due yet, nothing paid
        const bool open = !future && bal > 0; if (!inPeriod && (!open || by >= 2)) continue;      // an older debt still counts for the client, not for how a service does in the period
        Acc& a = at[ColText(st, 0)]; if (a.r.name.empty()) a.r.name = ColText(st, 1);
        a.r.id = by < 2 ? sqlite3_column_int(st, 3) : sqlite3_column_int(st, 4);
        if (inPeriod) a.jobs.insert(sqlite3_column_int(st, contracts ? 4 : 2)); a.clients.insert(sqlite3_column_int(st, 3));
        // a contract's job sits on its last installment, over the money of all of them: one charge may go below zero, their sum does not
        if (inPeriod) { a.came += paid; if (sqlite3_column_type(st, 10) != SQLITE_NULL) { a.cleared += sqlite3_column_int64(st, 10); a.waiting += paid - (long long)sqlite3_column_int64(st, 11); } else a.waiting += paid; }
        if (open) {
            a.owed += bal; a.r.oldestDays = std::max(a.r.oldestDays, (int)days);
            if (days > score::kGraceDays) { a.late += bal; a.rated += (double)bal; a.points += (double)bal * score::Days(days); }
        }
    }
    sqlite3_finalize(st); st = nullptr;
    sql = "SELECT " + key + ", CAST(ROUND(a.amount*100) AS INTEGER), julianday(p.pay_date) - julianday(c.charge_date)" + from +
          "JOIN allocations a ON a.charge_id = c.id JOIN payments p ON p.id = a.payment_id WHERE (?1 = '' OR c.charge_date >= ?1) AND (?2 = '' OR c.charge_date <= ?2) AND" + mine;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, since.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, until.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) if (auto it = at.find(ColText(st, 0)); it != at.end()) {
        const double amt = (double)sqlite3_column_int64(st, 1); if (amt <= 0) continue;
        it->second.rated += amt; it->second.points += amt * score::Days(sqlite3_column_double(st, 2)); }
    sqlite3_finalize(st);
    auto value = [&](const Acc& a) { const double all = FromCents(a.cleared + a.waiting); return by < 2 ? all : a.jobs.empty() ? 0.0 : all / (double)a.jobs.size(); };
    std::vector<double> brought, times; for (auto& [k, a] : at) { if (value(a) > 0.005) brought.push_back(value(a)); times.push_back((double)a.jobs.size()); }
    const double usual = score::Median(brought), usualTimes = score::Median(times);
    for (auto& [k, a] : at) {
        ScoreRow& r = a.r; r.cleared = FromCents(a.cleared); r.waiting = FromCents(a.waiting); r.kept = FromCents(a.cleared + a.waiting);
        r.owed = FromCents(a.owed); r.late = FromCents(a.late); r.jobs = (int)a.jobs.size(); r.clients = (int)a.clients.size();
        r.profit = score::Against(value(a), usual); r.often = score::Against(r.jobs, usualTimes); r.both = score::Both(r.profit, r.often);
        r.clear = score::Clear(r.owed, FromCents(a.owed + a.came)); r.delay = a.rated > 0 ? a.points / a.rated : -1;
        out.push_back(r);
    }
    return out;
}

// The history cube. Time steps are counted from `from`: days, weeks, calendar months, quarters or years.
// mode 0: services, 1: packages, 2: contracts (by what they are for). Every client and catalog entry is listed (also with nothing
// in the period: the reversed view shows exactly those), the cells only where something happened.
// the same service given to several clients is one service in the cube: its id = the lowest id among the one-client services with that label
static std::string CanonSvcSql(const std::string& col) {
    return "COALESCE((SELECT MIN(s2.id) FROM services s2 WHERE s2.label = (SELECT s3.label FROM services s3 WHERE s3.id = " + col + ") "
           "AND (SELECT COUNT(*) FROM service_users su WHERE su.service_id = s2.id) <= 1 AND NOT EXISTS (SELECT 1 FROM joint_services j WHERE j.service_id = s2.id)), " + col + ")";
}
DataConn::CubeData SqliteConn::historyCube(const std::string& from, const std::string& to, int unit, int mode, int sources) {
    CubeData out;
    if (from.size() != 10 || to.size() != 10 || to < from) return out;
    auto tExpr = [&](const std::string& d) -> std::string {
        switch (unit) {
        case 1:  return "(CAST(julianday(" + d + ") - julianday(?1) AS INTEGER) / 7)";
        case 2:  return "((CAST(substr(" + d + ",1,4) AS INTEGER)*12 + CAST(substr(" + d + ",6,2) AS INTEGER)) - (CAST(strftime('%Y',?1) AS INTEGER)*12 + CAST(strftime('%m',?1) AS INTEGER)))";
        case 3:  return "(((CAST(substr(" + d + ",1,4) AS INTEGER)*12 + CAST(substr(" + d + ",6,2) AS INTEGER) - 1) / 3) - ((CAST(strftime('%Y',?1) AS INTEGER)*12 + CAST(strftime('%m',?1) AS INTEGER) - 1) / 3))";
        case 4:  return "(CAST(substr(" + d + ",1,4) AS INTEGER) - CAST(strftime('%Y',?1) AS INTEGER))";
        default: return "CAST(julianday(" + d + ") - julianday(?1) AS INTEGER)";
        }
    };
    sqlite3_stmt* st = nullptr;
    auto bind2 = [&]() { sqlite3_bind_text(st, 1, from.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, to.c_str(), -1, SQLITE_TRANSIENT); };
    // the time steps and their labels
    int n = 0;
    if (sqlite3_prepare_v2(db, ("SELECT " + tExpr("?2") + " + 1").c_str(), -1, &st, nullptr) == SQLITE_OK) { bind2(); if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0); }
    sqlite3_finalize(st);
    if (n <= 0) return out;
    if (unit <= 1) {
        const char* lab = unit == 1 ? "date(?1, '+' || (i*7) || ' days')" : "date(?1, '+' || i || ' days')";
        if (sqlite3_prepare_v2(db, (std::string("WITH RECURSIVE b(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM b WHERE i+1 < ") + std::to_string(n) + ") SELECT " + lab + " FROM b").c_str(), -1, &st, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(st, 1, from.c_str(), -1, SQLITE_TRANSIENT);
            while (sqlite3_step(st) == SQLITE_ROW) { std::string d = ColText(st, 0); out.buckets.push_back(d.size() == 10 ? d.substr(8, 2) + "." + d.substr(5, 2) + "." + d.substr(0, 4) : d); }
        } else lastError_ = sqlite3_errmsg(db);
        sqlite3_finalize(st);
    } else {
        const int fy = std::atoi(from.substr(0, 4).c_str()), fm = std::atoi(from.substr(5, 2).c_str()) - 1;
        for (int i = 0; i < n; i++) {
            char b[32];
            if (unit == 2) { const int m = fy * 12 + fm + i; std::snprintf(b, sizeof b, "%02d.%d", m % 12 + 1, m / 12); }
            else if (unit == 3) { const int q = (fy * 12 + fm) / 3 + i; std::snprintf(b, sizeof b, "Τ%d %d", q % 4 + 1, q / 4); }
            else std::snprintf(b, sizeof b, "%d", fy + i);
            out.buckets.push_back(b);
        }
    }
    out.buckets.resize(n);
    if (mode >= 10) return cubeOther(out, from, to, n, mode, sources, tExpr("@D"));

    // the catalog of the second axis: id -> name (every entry, sold or not)
    std::vector<std::pair<int, std::string>> catalog;
    auto readCatalog = [&](const std::string& sql, int idOffset, const std::string& prefix) {
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK)
            while (sqlite3_step(st) == SQLITE_ROW) {
                const std::string label = ColText(st, 1);
                const bool named = label.rfind("Πακέτο", 0) == 0 || label.rfind("ΠΑΚΕΤΟ", 0) == 0 || label.rfind("πακέτο", 0) == 0;   // «Πακέτο Χειμώνα»: no second «Πακέτο: »
                catalog.push_back({ sqlite3_column_int(st, 0) + idOffset, (named ? std::string() : prefix) + label });
            }
        else lastError_ = sqlite3_errmsg(db);
        sqlite3_finalize(st);
    };
    const std::string plainServices = "SELECT s.id, s.label FROM services s WHERE (SELECT COUNT(*) FROM service_users su WHERE su.service_id = s.id) <= 1 "
                                      "AND NOT EXISTS (SELECT 1 FROM joint_services j WHERE j.service_id = s.id) AND " + NotHiddenSql("service", "s.id");
    const std::string packages = "SELECT id, label FROM master_services WHERE active = 1";
    if (mode == 1) readCatalog(packages, 0, "");
    else if (mode == 2) { readCatalog(plainServices, 0, ""); readCatalog(packages, kCubePackageBase, "Πακέτο: "); }
    else readCatalog(plainServices + " AND s.id = (SELECT MIN(s4.id) FROM services s4 WHERE s4.label = s.label AND (SELECT COUNT(*) FROM service_users su4 WHERE su4.service_id = s4.id) <= 1 AND NOT EXISTS (SELECT 1 FROM joint_services j4 WHERE j4.service_id = s4.id)) ORDER BY s.id", 0, "");

    // the cells, coloured by the database (midpoint rank of ties, see heat())
    // the cell's place among all cells (midpoint rank of ties, 0..1) for money and for quantity: the colour (heat) and, as is, the
    // particles' amount -- the cube needs nothing else from the program
    const std::string rkM = "(CASE WHEN COUNT(*) OVER () = 1 THEN 0.5 ELSE (percent_rank() OVER (ORDER BY m) * (COUNT(*) OVER () - 1) + cume_dist() OVER (ORDER BY m) * COUNT(*) OVER () - 1) / (2.0 * (COUNT(*) OVER () - 1)) END)";
    const std::string rkQ = "(CASE WHEN COUNT(*) OVER () = 1 THEN 0.5 ELSE (percent_rank() OVER (ORDER BY q) * (COUNT(*) OVER () - 1) + cume_dist() OVER (ORDER BY q) * COUNT(*) OVER () - 1) / (2.0 * (COUNT(*) OVER () - 1)) END)";
    const std::string heatCols = "heat(rm), heat(rq), rm, rq";
    std::string inner;
    if (mode == 1) {        // one sale = one package charge (its batch); a package line says "Πακέτο: <name>" (else: a batch of several services).
        // With «ως σύμβαση»: a package contract's installments too, each on its own date, under the package's name; qty = contracts with an installment in that step
        std::string parts;
        if (sources & 1)
            parts += " SELECT c.user_id AS u, CASE WHEN c.notes LIKE 'Πακέτο: %' THEN substr(c.notes, 9) WHEN pb.label LIKE 'Πακέτο: %' THEN substr(pb.label, 9) "
                     "  ELSE COALESCE(NULLIF(pb.label, ''), 'Πακέτο') END AS s, " + tExpr("c.charge_date") + " AS t, 'b' || COALESCE(c.batch_id, -c.id) AS g, CAST(ROUND(c.amount_due*100) AS INTEGER) AS m"
                     " FROM charges c LEFT JOIN payment_batches pb ON pb.id = c.batch_id"
                     " WHERE c.direction = 'in' AND c.status != 'future' AND c.user_id IS NOT NULL AND c.contract_id IS NULL AND " OURS_SQL
                     " AND (c.batch_id IN (SELECT b FROM multi) OR c.notes LIKE 'Πακέτο: %')"
                     " AND c.charge_date >= ?1 AND c.charge_date <= ?2";
        if (sources & 2)
            parts += std::string(parts.empty() ? "" : " UNION ALL") +
                     " SELECT c.user_id, ms.label, " + tExpr("c.charge_date") + ", 'k' || c.contract_id, CAST(ROUND(c.amount_due*100) AS INTEGER)"
                     " FROM charges c JOIN contracts k ON k.id = c.contract_id AND k.source_type = 'package' JOIN master_services ms ON ms.id = k.source_id"
                     " WHERE c.direction = 'in' AND c.status != 'future' AND c.user_id IS NOT NULL AND c.charge_date >= ?1 AND c.charge_date <= ?2";
        if (parts.empty()) parts = " SELECT 0 AS u, '' AS s, 0 AS t, '' AS g, 0 AS m WHERE 0";
        inner = " SELECT u, s, t, COUNT(DISTINCT g) AS q, SUM(m) AS m FROM (" + parts + ") GROUP BY u, s, t";
    }
    else if (mode == 2)     // contracts by what they are for; qty = contracts with an installment in that step
        inner = " SELECT c.user_id AS u, CASE k.source_type WHEN 'service' THEN k.source_id ELSE " + std::to_string(kCubePackageBase) + " + k.source_id END AS s, " + tExpr("c.charge_date") + " AS t, "
                "  COUNT(DISTINCT c.contract_id) AS q, SUM(CAST(ROUND(c.amount_due*100) AS INTEGER)) AS m"
                " FROM charges c JOIN contracts k ON k.id = c.contract_id"
                " WHERE c.direction = 'in' AND c.status != 'future' AND c.user_id IS NOT NULL"
                " AND c.charge_date >= ?1 AND c.charge_date <= ?2 GROUP BY u, s, t";
    else
    {   // every service line, by where it came from (each on its own date): 1 on its own, 2 inside a package, 4 a contract's installment
        // (a contract counts under what it is for: its service, or «Πακέτο: …»)
        const std::string isPkg = "(c.notes LIKE 'Πακέτο: %' OR c.batch_id IN (SELECT b FROM multi))";
        std::string src;
        if (sources & 4) src += std::string(src.empty() ? "" : " OR ") + "c.contract_id IS NOT NULL";
        if (sources & 2) src += std::string(src.empty() ? "" : " OR ") + "(c.contract_id IS NULL AND " + isPkg + ")";
        if (sources & 1) src += std::string(src.empty() ? "" : " OR ") + "(c.contract_id IS NULL AND NOT " + isPkg + ")";
        if (src.empty()) src = "0";
        inner = " SELECT c.user_id AS u, CASE WHEN c.contract_id IS NOT NULL THEN (CASE k.source_type WHEN 'service' THEN COALESCE((SELECT x.cid FROM canon x WHERE x.id = k.source_id), k.source_id) "
                "   ELSE " + std::to_string(kCubePackageBase) + " + k.source_id END) ELSE cn.cid END AS s, " + tExpr("c.charge_date") + " AS t, COUNT(*) AS q, SUM(CAST(ROUND(c.amount_due*100) AS INTEGER)) AS m"
                " FROM charges c LEFT JOIN canon cn ON cn.id = c.service_id LEFT JOIN contracts k ON k.id = c.contract_id"
                " WHERE c.direction = 'in' AND c.status != 'future' AND c.user_id IS NOT NULL AND (c.service_id IS NOT NULL OR k.id IS NOT NULL) AND " OURS_SQL
                " AND (" + src + ") AND c.charge_date >= ?1 AND c.charge_date <= ?2 GROUP BY u, s, t";
    }
    // worked out once per query, not once per charge (what made a big database slow): which service stands for the ones with its
    // name (the lowest id among the one-client, non-joint services with that label), and which batches hold several services
    const std::string with =
        "WITH plain(id, label) AS MATERIALIZED (SELECT s.id, s.label FROM services s WHERE NOT EXISTS (SELECT 1 FROM joint_services j WHERE j.service_id = s.id) "
        "    AND (SELECT COUNT(*) FROM service_users su WHERE su.service_id = s.id) <= 1), "
        " canon(id, cid) AS MATERIALIZED (SELECT s.id, COALESCE((SELECT MIN(p.id) FROM plain p WHERE p.label = s.label), s.id) FROM services s), "
        " multi(b) AS MATERIALIZED (SELECT batch_id FROM charges WHERE batch_id IS NOT NULL AND direction = 'in' AND charge_date >= ?1 AND charge_date <= ?2 "
        "    GROUP BY batch_id HAVING COUNT(DISTINCT service_id) > 1) ";
    const std::string sql = with + "SELECT u, s, t, q, m, " + heatCols + " FROM (SELECT u, s, t, q, m, " + rkM + " AS rm, " + rkQ + " AS rq FROM (" + inner + "))";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    bind2();
    std::map<int, std::pair<long long, int>> um, sm;
    std::map<std::string, int> byName;                    // packages: name -> id (catalog first; a name not in it gets its own negative id)
    for (auto& [id, nm] : catalog) byName.emplace(nm, id);
    int nextOwn = -1;
    while (sqlite3_step(st) == SQLITE_ROW) {
        CubeCell c; c.user_id = sqlite3_column_int(st, 0);
        if (mode == 1) {
            const std::string nm = ColText(st, 1);
            auto it = byName.find(nm);
            if (it == byName.end()) { it = byName.emplace(nm, nextOwn--).first; catalog.push_back({ it->second, nm }); }
            c.service_id = it->second;
        } else c.service_id = sqlite3_column_int(st, 1);
        c.t = sqlite3_column_int(st, 2); c.qty = sqlite3_column_int(st, 3);
        const long long cents = sqlite3_column_int64(st, 4); c.money = FromCents(cents);
        c.heat_money = (unsigned)sqlite3_column_int64(st, 5); c.heat_qty = (unsigned)sqlite3_column_int64(st, 6);
        c.rank_money = (float)sqlite3_column_double(st, 7); c.rank_qty = (float)sqlite3_column_double(st, 8);
        if (c.t < 0 || c.t >= n) continue;
        out.cells.push_back(c);
        um[c.user_id].first += cents; um[c.user_id].second += c.qty; sm[c.service_id].first += cents; sm[c.service_id].second += c.qty;
    }
    sqlite3_finalize(st);
    // every client of ours (not residents, not deleted) and anyone with a cell, with their keys and totals
    if (sqlite3_prepare_v2(db, "SELECT u.id, u.full_name, COALESCE(u.code,''), COALESCE(u.special_code,''), COALESCE(b1.address, b2.address, ''), "
                               "  COALESCE(u.resident,0) = 0 AND NOT EXISTS (SELECT 1 FROM user_deletions d WHERE d.user_id = u.id), COALESCE(b1.area, b2.area, ''), COALESCE(b1.postal_code, b2.postal_code, ''), COALESCE(u.phone,'') FROM users u "
                               "LEFT JOIN apartments a ON a.id = u.apartment_id LEFT JOIN buildings b1 ON b1.id = a.building_id LEFT JOIN buildings b2 ON b2.id = u.client_building_id", -1, &st, nullptr) == SQLITE_OK)
        while (sqlite3_step(st) == SQLITE_ROW) {
            const int id = sqlite3_column_int(st, 0); auto it = um.find(id);
            if (it == um.end() && sqlite3_column_int(st, 5) == 0) continue;
            CubeKey k; k.id = id; k.name = ColText(st, 1); k.code = ColText(st, 2); k.special = ColText(st, 3); k.address = ColText(st, 4); k.area = ColText(st, 6); k.postal = ColText(st, 7); k.phone = ColText(st, 8);
            if (it != um.end()) { k.money = FromCents(it->second.first); k.qty = it->second.second; }
            out.users.push_back(k);
        }
    sqlite3_finalize(st);
    {   std::set<int> listed;
        for (auto& [id, nm] : catalog) {
            if (!listed.insert(id).second) continue;
            CubeKey k; k.id = id; k.name = nm; k.code = id >= kCubePackageBase ? "Π" + std::to_string(id - kCubePackageBase) : id < 0 ? std::string("—") : std::to_string(id);
            if (auto it = sm.find(id); it != sm.end()) { k.money = FromCents(it->second.first); k.qty = it->second.second; }
            out.services.push_back(k);
        }
        for (auto& [id, v] : sm) if (!listed.count(id)) {               // sold, but no longer in the catalog (a hidden service...)
            CubeKey k; k.id = id; k.money = FromCents(v.first); k.qty = v.second; k.code = std::to_string(id);
            sqlite3_prepare_v2(db, id >= kCubePackageBase ? "SELECT CASE WHEN label LIKE 'Πακέτο%' OR label LIKE 'ΠΑΚΕΤΟ%' THEN label ELSE 'Πακέτο: ' || label END FROM master_services WHERE id = ?" : "SELECT label FROM services WHERE id = ?", -1, &st, nullptr);
            sqlite3_bind_int(st, 1, id >= kCubePackageBase ? id - kCubePackageBase : id);
            k.name = sqlite3_step(st) == SQLITE_ROW ? ColText(st, 0) : "#" + std::to_string(id);
            sqlite3_finalize(st);
            out.services.push_back(k);
        }
    }
    auto byMoney = [](const CubeKey& a, const CubeKey& b) { return a.money != b.money ? a.money > b.money : (a.qty != b.qty ? a.qty > b.qty : a.id < b.id); };
    std::sort(out.users.begin(), out.users.end(), byMoney); std::sort(out.services.begin(), out.services.end(), byMoney);
    return out;
}

// Partners and buildings in the cube. The first axis: partners (10 services, 11 packages, 12 contracts; sources 1 direct cost, 2 εκκαθάριση,
// 3 both) or managed buildings (20 common costs of the months, 21 money into the reserve, 22 money taken from it). The second axis is keyed by
// name. Costs come back negative; the colours follow their size.
DataConn::CubeData SqliteConn::cubeOther(CubeData& out, const std::string& from, const std::string& to, int n, int mode, int sources, const std::string& tTemplate) {
    auto tExpr = [&](const std::string& d) { std::string t = tTemplate; for (size_t k; (k = t.find("@D")) != std::string::npos; ) t.replace(k, 2, d); return t; };
    const bool partners = mode < 20;
    const bool negative = mode != 21;
    const std::string kindName = "CASE fm.kind WHEN 'contribution' THEN 'Χρηματοδότηση' WHEN 'collection' THEN 'Είσπραξη' WHEN 'expense' THEN 'Έξοδο' "
                                 "WHEN 'our_bill' THEN 'Αμοιβή μας' WHEN 'opening' THEN 'Αρχικό υπόλοιπο' ELSE 'Διόρθωση' END";
    const std::string contractName = "CASE k.source_type WHEN 'service' THEN (SELECT label FROM services WHERE id = k.source_id) "
                                     "ELSE 'Πακέτο: ' || (SELECT label FROM master_services WHERE id = k.source_id) END";
    std::string parts;
    auto add = [&](const std::string& q) { parts += (parts.empty() ? "" : " UNION ALL ") + q; };
    if (partners) {
        const std::string pk = "substr(c.notes, 9)";
        const std::string pkgOfCost = "CASE WHEN instr(" + pk + ", ' (') > 0 THEN substr(" + pk + ", 1, instr(" + pk + ", ' (') - 1) ELSE " + pk + " END";
        if (sources & 1) {      // what we paid or owe a partner directly (a cost line), on its date
            const std::string sx = mode == 10 ? "sv.label" : mode == 11 ? "(CASE WHEN c.notes LIKE 'Κόστος: %' THEN " + pkgOfCost + " END)" : "(CASE WHEN c.contract_id IS NOT NULL THEN " + contractName + " END)";
            add("SELECT pc.partner_id AS u, " + sx + " AS s, " + tExpr("c.charge_date") + " AS t, 1 AS q, CAST(ROUND(c.amount_due*100) AS INTEGER) AS m "
                "FROM charges c JOIN partner_costs pc ON pc.charge_id = c.id LEFT JOIN services sv ON sv.id = c.service_id LEFT JOIN contracts k ON k.id = c.contract_id "
                "WHERE c.direction = 'out' AND c.status != 'future' AND c.charge_date >= ?1 AND c.charge_date <= ?2 "
                "AND c.id NOT IN (SELECT cost_charge_id FROM settlement_lines WHERE cost_charge_id IS NOT NULL)");
        }
        if (sources & 2) {      // what an Εκκαθάριση gave the partner for a job, on the settlement's date
            const std::string sx = mode == 10 ? "sv.label" : mode == 11 ? "(CASE WHEN c.notes LIKE 'Πακέτο: %' THEN substr(c.notes, 9) END)" : "(CASE WHEN c.contract_id IS NOT NULL THEN " + contractName + " END)";
            add("SELECT se.partner_id AS u, " + sx + " AS s, " + tExpr("se.settle_date") + " AS t, 1 AS q, CAST(ROUND(sl.payable*100) AS INTEGER) AS m "
                "FROM settlement_lines sl JOIN settlements se ON se.id = sl.settlement_id JOIN charges c ON c.id = sl.charge_id "
                "LEFT JOIN services sv ON sv.id = c.service_id LEFT JOIN contracts k ON k.id = c.contract_id "
                "WHERE se.settle_date >= ?1 AND se.settle_date <= ?2");
        }
    } else if (mode == 20) {    // each reason of a month's expenses, under the common cost it stands for (by the building's shortcut, or by name)
        add("SELECT b.building_id AS u, COALESCE((SELECT cc.label FROM common_cost_shortcuts cc WHERE cc.id = (SELECT es.common_id FROM building_expense_shortcuts es "
            "  WHERE es.building_id = b.building_id AND fold(trim(es.label)) = fold(trim(r.reason)) AND es.common_id IS NOT NULL LIMIT 1)), "
            "  (SELECT cc.label FROM common_cost_shortcuts cc WHERE cc.active = 1 AND fold(trim(cc.label)) = fold(trim(r.reason)) LIMIT 1), trim(r.reason)) AS s, "
            + tExpr("(b.ym || '-01')") + " AS t, 1 AS q, CAST(ROUND(r.amount*100) AS INTEGER) AS m "
            "FROM monthly_bill_reasons r JOIN monthly_bills b ON b.id = r.bill_id WHERE (b.ym || '-01') >= substr(?1, 1, 8) || '01' AND (b.ym || '-01') <= ?2");
    } else {                    // the reserve: what came in (by kind), what was taken (by who was paid, else the kind)
        const std::string sx = mode == 21 ? kindName : "COALESCE((SELECT name FROM partners WHERE id = fm.partner_id), NULLIF(trim(fm.payee), ''), " + kindName + ")";
        add("SELECT fm.building_id AS u, " + sx + " AS s, " + tExpr("fm.move_date") + " AS t, 1 AS q, CAST(ROUND(fm.amount*100) AS INTEGER) AS m FROM fund_moves fm "
            "WHERE fm.direction = '" + std::string(mode == 21 ? "in" : "out") + "' AND fm.move_date >= ?1 AND fm.move_date <= ?2");
    }
    if (parts.empty()) parts = "SELECT 0 AS u, '' AS s, 0 AS t, 0 AS q, 0 AS m WHERE 0";
    const std::string inner = "SELECT u, s, t, SUM(q) AS q, SUM(m) AS m FROM (" + parts + ") WHERE s IS NOT NULL AND s != '' GROUP BY u, s, t";
    const std::string rkM = "(CASE WHEN COUNT(*) OVER () = 1 THEN 0.5 ELSE (percent_rank() OVER (ORDER BY m) * (COUNT(*) OVER () - 1) + cume_dist() OVER (ORDER BY m) * COUNT(*) OVER () - 1) / (2.0 * (COUNT(*) OVER () - 1)) END)";
    const std::string rkQ = "(CASE WHEN COUNT(*) OVER () = 1 THEN 0.5 ELSE (percent_rank() OVER (ORDER BY q) * (COUNT(*) OVER () - 1) + cume_dist() OVER (ORDER BY q) * COUNT(*) OVER () - 1) / (2.0 * (COUNT(*) OVER () - 1)) END)";
    const std::string sql = "SELECT u, s, t, q, m, heat(rm), heat(rq), rm, rq FROM (SELECT u, s, t, q, m, " + rkM + " AS rm, " + rkQ + " AS rq FROM (" + inner + "))";
    // the second axis: every entry there could be (even with nothing in the period), then whatever else turns up
    std::vector<std::pair<int, std::string>> catalog; std::map<std::string, int> byName;
    sqlite3_stmt* st = nullptr;
    auto readNames = [&](const std::string& q) {
        if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) == SQLITE_OK)
            while (sqlite3_step(st) == SQLITE_ROW) { const std::string nm = ColText(st, 0); if (!nm.empty() && byName.emplace(nm, (int)catalog.size() + 1).second) catalog.push_back({ (int)catalog.size() + 1, nm }); }
        sqlite3_finalize(st); };
    if (mode == 10) readNames("SELECT DISTINCT s.label FROM services s WHERE NOT EXISTS (SELECT 1 FROM joint_services j WHERE j.service_id = s.id) AND " + NotHiddenSql("service", "s.id") + " ORDER BY s.label");
    else if (mode == 11) readNames("SELECT label FROM master_services WHERE active = 1 ORDER BY label");
    else if (mode == 12) readNames("SELECT DISTINCT " + contractName + " FROM contracts k");
    else if (mode == 20) readNames("SELECT label FROM common_cost_shortcuts WHERE active = 1 ORDER BY sort, label");
    else if (mode == 21) for (const char* k : { "Χρηματοδότηση", "Είσπραξη", "Αρχικό υπόλοιπο", "Διόρθωση" }) { byName.emplace(k, (int)catalog.size() + 1); catalog.push_back({ (int)catalog.size() + 1, k }); }
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, from.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, to.c_str(), -1, SQLITE_TRANSIENT);
    std::map<int, std::pair<long long, int>> um, sm;
    while (sqlite3_step(st) == SQLITE_ROW) {
        const std::string nm = ColText(st, 1);
        auto it = byName.find(nm);
        if (it == byName.end()) { if (mode == 11) continue;        // a cost note that is not a package
            it = byName.emplace(nm, (int)catalog.size() + 1).first; catalog.push_back({ it->second, nm }); }
        CubeCell c; c.user_id = sqlite3_column_int(st, 0); c.service_id = it->second; c.t = sqlite3_column_int(st, 2); c.qty = sqlite3_column_int(st, 3);
        long long cents = sqlite3_column_int64(st, 4); if (negative) cents = -cents;
        c.money = FromCents(cents);
        c.heat_money = (unsigned)sqlite3_column_int64(st, 5); c.heat_qty = (unsigned)sqlite3_column_int64(st, 6);
        c.rank_money = (float)sqlite3_column_double(st, 7); c.rank_qty = (float)sqlite3_column_double(st, 8);
        if (c.t < 0 || c.t >= n) continue;
        out.cells.push_back(c);
        um[c.user_id].first += cents; um[c.user_id].second += c.qty; sm[c.service_id].first += cents; sm[c.service_id].second += c.qty;
    }
    sqlite3_finalize(st);
    // the first axis: every active partner / managed building, and anyone with a cell
    const char* rowsSql = partners ? "SELECT id, name, COALESCE(trade,''), COALESCE(phone,''), active FROM partners"
                                   : "SELECT b.id, b.address, COALESCE(b.area,''), COALESCE(b.postal_code,''), COALESCE(mb.active,0) FROM buildings b JOIN managed_buildings mb ON mb.building_id = b.id";
    if (sqlite3_prepare_v2(db, rowsSql, -1, &st, nullptr) == SQLITE_OK)
        while (sqlite3_step(st) == SQLITE_ROW) {
            const int id = sqlite3_column_int(st, 0); auto it = um.find(id);
            if (it == um.end() && sqlite3_column_int(st, 4) == 0) continue;
            CubeKey k; k.id = id; k.name = ColText(st, 1);
            if (partners) { k.area = ColText(st, 2); k.phone = ColText(st, 3); } else { k.address = k.name; k.area = ColText(st, 2); k.postal = ColText(st, 3); }
            if (it != um.end()) { k.money = FromCents(it->second.first); k.qty = it->second.second; }
            out.users.push_back(k);
        }
    sqlite3_finalize(st);
    for (auto& [id, nm] : catalog) {
        CubeKey k; k.id = id; k.name = nm; k.code = std::to_string(id);
        if (auto it = sm.find(id); it != sm.end()) { k.money = FromCents(it->second.first); k.qty = it->second.second; }
        out.services.push_back(k);
    }
    auto bySize = [](const CubeKey& a, const CubeKey& b) { const double x = std::fabs(a.money), y = std::fabs(b.money); return x != y ? x > y : (a.qty != b.qty ? a.qty > b.qty : a.id < b.id); };
    std::sort(out.users.begin(), out.users.end(), bySize); std::sort(out.services.begin(), out.services.end(), bySize);
    return out;
}

bool SqliteConn::removePayment(int id) {
    Payment old = getPaymentById(id);
    if (old.contract_id > 0) { lastError_ = "Η δόση σύμβασης δεν διαγράφεται."; return false; }
    if (isMonthlyShare(id)) { lastError_ = "Το μερίδιο μηνιαίων εξόδων δεν διαγράφεται μόνο του: ακυρώστε όλη την καταχώριση."; return false; }
    {   // on an issued receipt (its own, or one over the money that paid it): void the receipt first (the triggers refuse it too)
        sqlite3_stmt* st = nullptr; bool receipted = false;
        sqlite3_prepare_v2(db, "SELECT EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id WHERE rl.charge_id = ?1 AND r.status = 'issued') "
                               "OR EXISTS (SELECT 1 FROM allocations a JOIN payments p ON p.id = a.payment_id JOIN receipts r ON r.id = p.receipt_id "
                               "           WHERE a.charge_id = ?1 AND r.status = 'issued')", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, id);
        if (sqlite3_step(st) == SQLITE_ROW) receipted = sqlite3_column_int(st, 0) != 0;
        sqlite3_finalize(st);
        if (receipted) { lastError_ = "Η χρέωση έχει απόδειξη - ακυρώστε πρώτα την απόδειξη για να τη διαγράψετε."; return false; }
    }
    int batch = old.batch_id;
    if (!savepoint("remove_line")) return false;
    std::string sid = std::to_string(id);
    const std::string snap = "{\"charge\":" + TableRowsJson(db, "charges", "id = " + sid) + ",\"allocations\":" + TableRowsJson(db, "allocations", "charge_id = " + sid) +
        ",\"store_moves\":" + TableRowsJson(db, "store_moves", "charge_id = " + sid) +
        ",\"payments\":" + TableRowsJson(db, "payments", "id IN (SELECT a.payment_id FROM allocations a WHERE a.charge_id = " + sid + " AND (SELECT COUNT(*) FROM allocations x WHERE x.payment_id = a.payment_id) = 1)") + "}";
    // the money that paid only this line goes with it; money on an issued receipt is refused by the triggers
    bool ok = executeQuery(
        "CREATE TEMP TABLE IF NOT EXISTS _gone(id INTEGER); DELETE FROM _gone;"
        "INSERT INTO _gone SELECT a.payment_id FROM allocations a WHERE a.charge_id = " + sid +
        "  AND (SELECT COUNT(*) FROM allocations x WHERE x.payment_id = a.payment_id) = 1;"
        "DELETE FROM allocations WHERE charge_id = " + sid + ";"
        "DELETE FROM payments WHERE id IN (SELECT id FROM _gone);"
        "DELETE FROM store_moves WHERE charge_id = " + sid + ";"          // what it moved in the store is undone with it
        "DELETE FROM charges WHERE id = " + sid + ";");
    if (!ok) { rollbackTo("remove_line"); return false; }
    // removing the last open installment can complete a plan -> its one receipt
    if (!closePlanIfPaid(batch)) { rollbackTo("remove_line"); return false; }
    ArchiveDeletion(db, "payment", id, "Χρέωση #" + sid + " · " + getServiceById(old.service_id).label + " · " + PayDate(old) + " · " + FormatMoney(old.amount_due) + " €", false, snap);
    return release("remove_line");
}

// Receipt over money payments. One payment, or payments recorded together (same batch) of one client.
int SqliteConn::issueReceiptInTx(const Receipt& in, const std::vector<int>& moneyIdsIn) {
    auto refuse = [&](const std::string& why) { lastError_ = why; return -1; };
    std::vector<int> ids = moneyIdsIn;
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    if (ids.empty()) return refuse("Δεν υπάρχει είσπραξη για να εκδοθεί απόδειξη (μελλοντική ή απλήρωτη χρέωση;).");
    static const char* kMethods[] = {"cash", "collector", "bank", "ebanking", "card", "iris", "other"};
    if (std::none_of(std::begin(kMethods), std::end(kMethods), [&](const char* m) { return in.method == m; }))
        return refuse("Άγνωστος τρόπος πληρωμής: " + in.method);
    std::string series = in.series.empty() ? "A" : in.series;
    std::string rf = NormalizeRfCode(in.rf_code);
    if (!rf.empty() && !IsValidRfCode(rf)) return refuse("Μη έγκυρος κωδικός RF: " + in.rf_code);

    long long totalCents = 0;
    std::set<int> batches, users;
    bool anyUnbatched = false;
    for (int mid : ids) {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT m.direction, CAST(ROUND(m.amount*100) AS INTEGER), COALESCE(r.status,''), COALESCE(m.batch_id,-1), "
                               "COALESCE(m.user_id,-1) FROM payments m LEFT JOIN receipts r ON r.id = m.receipt_id WHERE m.id = ?", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, mid);
        if (sqlite3_step(st) != SQLITE_ROW) { sqlite3_finalize(st); return refuse("Η πληρωμή #" + std::to_string(mid) + " δεν υπάρχει."); }
        std::string direction = (const char*)sqlite3_column_text(st, 0);
        long long cents = sqlite3_column_int64(st, 1);
        std::string onReceipt = (const char*)sqlite3_column_text(st, 2);
        int batch = sqlite3_column_int(st, 3);
        users.insert(sqlite3_column_int(st, 4));
        sqlite3_finalize(st);
        if (direction != "in")     return refuse("Η πληρωμή #" + std::to_string(mid) + " είναι πληρωμή προς τρίτους, όχι είσπραξη.");
        {   // a receipt proves money that paid charges: its total is exactly what its lines say
            sqlite3_stmt* ac = nullptr; long long allocated = 0;
            sqlite3_prepare_v2(db, "SELECT COALESCE(SUM(CAST(ROUND(amount*100) AS INTEGER)),0) FROM allocations WHERE payment_id = ?", -1, &ac, nullptr);
            sqlite3_bind_int(ac, 1, mid); if (sqlite3_step(ac) == SQLITE_ROW) allocated = sqlite3_column_int64(ac, 0); sqlite3_finalize(ac);
            if (allocated != cents) return refuse("Η απόδειξη πρέπει να ταιριάζει ακριβώς με τις χρεώσεις: η πληρωμή είναι " + FormatMoney(FromCents(cents)) + " € αλλά εξοφλεί " + FormatMoney(FromCents(allocated)) + " €.");
        }
        if (onReceipt == "issued") return refuse("Η πληρωμή #" + std::to_string(mid) + " έχει ήδη απόδειξη.");
        if (batch > 0) batches.insert(batch); else anyUnbatched = true;
        totalCents += cents;
    }
    if (totalCents <= 0) return refuse("Το σύνολο της απόδειξης πρέπει να είναι μεγαλύτερο από 0.");
    if (ids.size() > 1 && (anyUnbatched || batches.size() != 1 || users.size() != 1))
        return refuse("Κοινή απόδειξη επιτρέπεται μόνο για πληρωμές που καταχωρίστηκαν μαζί (π.χ. χρέωση πακέτου) για τον ίδιο πελάτη.");

    int number = nextReceiptNumber(series);
    if (rf.empty()) { char ref[32]; std::snprintf(ref, sizeof(ref), "%s%07d", series.c_str(), number); rf = MakeRfCode(ref); }
    Receipt r = in;
    r.series = series; r.number = number; r.total = FromCents(totalCents); r.rf_code = rf;
    if (r.user_id < 0 && users.size() == 1) r.user_id = *users.begin();
    if (r.issue_date.empty()) {        // the screens ask for the date; anything automatic uses the day the money came
        std::string list0; for (int mid : ids) list0 += (list0.empty() ? "" : ",") + std::to_string(mid);
        sqlite3_stmt* ds = nullptr; sqlite3_prepare_v2(db, ("SELECT MAX(pay_date) FROM payments WHERE id IN (" + list0 + ")").c_str(), -1, &ds, nullptr);
        if (sqlite3_step(ds) == SQLITE_ROW) r.issue_date = ColText(ds, 0);
        sqlite3_finalize(ds);
    }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO receipts (series, number, issue_date, user_id, building_id, total, method, rf_code, paper_ref, bank_ref, notes) "
                           "VALUES (?,?,?,?,?,?,?,?,?,?,?)", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, r.series.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int (st, 2, r.number);
    sqlite3_bind_text(st, 3, r.issue_date.c_str(), -1, SQLITE_TRANSIENT);
    if (r.user_id > 0) sqlite3_bind_int(st, 4, r.user_id); else sqlite3_bind_null(st, 4);
    if (r.building_id > 0) sqlite3_bind_int(st, 5, r.building_id); else sqlite3_bind_null(st, 5);
    sqlite3_bind_double(st, 6, r.total);
    sqlite3_bind_text(st, 7, r.method.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 8, r.rf_code.c_str(), -1, SQLITE_TRANSIENT);
    auto bindOpt = [&](int i, const std::string& v) { if (v.empty()) sqlite3_bind_null(st, i); else sqlite3_bind_text(st, i, v.c_str(), -1, SQLITE_TRANSIENT); };
    bindOpt(9, r.paper_ref); bindOpt(10, r.bank_ref); bindOpt(11, r.notes);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return refuse(std::string("Αποτυχία έκδοσης απόδειξης: ") + sqlite3_errmsg(db));
    r.id = (int)sqlite3_last_insert_rowid(db);
    std::string list;
    for (int mid : ids) list += (list.empty() ? "" : ",") + std::to_string(mid);
    // the receipt records how the money came in: the payments take its method / reference
    if (!executeQuery("UPDATE payments SET receipt_id = " + std::to_string(r.id) + ", method = '" + r.method + "'" +
                      (r.bank_ref.empty() ? std::string() : ", reference = " + std::string("'") + [&] { std::string e; for (char c : r.bank_ref) { if (c == '\'') e += '\''; e += c; } return e; }() + "'") +
                      " WHERE id IN (" + list + ");"))
        return refuse(std::string("Αποτυχία σύνδεσης πληρωμής: ") + lastError_);
    if (!executeQuery("INSERT INTO receipt_lines (receipt_id, charge_id, service_id, charge_date, label, amount) "
                      "SELECT " + std::to_string(r.id) + ", a.charge_id, c.service_id, c.charge_date, COALESCE(c.notes,''), SUM(CAST(ROUND(a.amount*100) AS INTEGER)) / 100.0 "
                      "FROM allocations a JOIN charges c ON c.id = a.charge_id WHERE a.payment_id IN (" + list + ") GROUP BY a.charge_id;"))
        return refuse(std::string("Αποτυχία γραμμών απόδειξης: ") + lastError_);
    return r.id;
}

// Receipts for the charges this money paid (e.g. again, after a receipt was voided). Only charges paid in full get one.
int SqliteConn::issueReceiptForMoney(const Receipt& r, const std::vector<int>& moneyIds) {
    std::set<int> charges;
    for (int mid : moneyIds) {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT charge_id FROM allocations WHERE payment_id = ?", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, mid);
        while (sqlite3_step(st) == SQLITE_ROW) charges.insert(sqlite3_column_int(st, 0));
        sqlite3_finalize(st);
    }
    return issueReceipt(r, std::vector<int>(charges.begin(), charges.end()));
}

// Receipts for these charge lines: one per charge (one per plan), only for charges paid in full that have none.
int SqliteConn::issueReceipt(const Receipt& r, const std::vector<int>& chargeIds) {
    for (int cid : chargeIds) {
        Payment c = getPaymentById(cid);
        if (c.id < 0) { lastError_ = "Η πληρωμή #" + std::to_string(cid) + " δεν υπάρχει."; return -1; }
        if (c.status == "future") { lastError_ = "Η πληρωμή #" + std::to_string(cid) + " είναι μελλοντική - επιλύστε την πρώτα."; return -1; }
        if (c.direction != "in") { lastError_ = "Η πληρωμή #" + std::to_string(cid) + " είναι πληρωμή προς τρίτους, όχι είσπραξη."; return -1; }
    }
    if (chargeIds.empty()) { lastError_ = "Δεν υπάρχει χρέωση για απόδειξη."; return -1; }
    if (!savepoint("receipt")) return -1;
    for (int cid : chargeIds) executeQuery("INSERT OR IGNORE INTO temp.receipt_due (charge_id) VALUES (" + std::to_string(cid) + ");");
    receiptTemplate_ = &r; issuedNow_.clear();
    bool ok = issueDueReceipts();
    receiptTemplate_ = nullptr;
    if (!ok || !release("receipt")) { rollbackTo("receipt"); return -1; }
    if (issuedNow_.empty()) {
        lastError_ = "Απόδειξη εκδίδεται μόνο για χρέωση που έχει εξοφληθεί πλήρως και δεν έχει ήδη απόδειξη "
                     "(τα κοινόχρηστα των ενοίκων δεν έχουν απόδειξη· οι δόσεις παίρνουν μία απόδειξη στο τέλος).";
        return -1;
    }
    return issuedNow_.front();
}

bool SqliteConn::editPaymentWithReceipt(int id, const Payment& payment, const Receipt& receipt) {
    // the receipt comes by itself if the edit pays the charge in full; `receipt` says how the money came in
    receiptTemplate_ = &receipt; issuedNow_.clear();
    bool ok = editPayment(id, payment);
    receiptTemplate_ = nullptr;
    return ok;
}

int SqliteConn::recordPayment(const MoneyPayment& money, const std::vector<Allocation>& allocations, const Receipt* receipt) {
    if (!savepoint("record_money")) return -1;
    auto fail = [&]() { rollbackTo("record_money"); lastError_ = "Δεν αποθηκεύτηκε τίποτα: " + lastError_; return -1; };
    MoneyPayment m = money;
    if (receipt) { m.method = receipt->method; if (m.reference.empty()) m.reference = receipt->bank_ref; }
    if (m.batch_id <= 0 && !allocations.empty()) {   // money that pays only one batch's bills belongs to that batch
        std::set<int> b;
        for (auto& a : allocations) b.insert(getPaymentById(a.charge_id).batch_id);
        if (b.size() == 1 && *b.begin() > 0) m.batch_id = *b.begin();
    }
    int mid = insertMoney(m);
    if (mid < 0) return fail();
    for (auto& a : allocations) {
        if (!allocate(mid, a.charge_id, a.amount)) return fail();
    }
    receiptTemplate_ = receipt; issuedNow_.clear();
    bool ok = release("record_money");      // charges this money completed get their receipts here
    receiptTemplate_ = nullptr;
    if (!ok) return fail();
    return mid;
}

bool SqliteConn::recordPayments(const std::vector<std::pair<MoneyPayment, std::vector<Allocation>>>& list) {
    if (list.empty()) { lastError_ = "Κανένα ποσό."; return false; }
    if (!savepoint("record_many")) return false;
    for (auto& [m, al] : list) if (recordPayment(m, al, nullptr) <= 0) { const std::string why = lastError_; rollbackTo("record_many"); lastError_ = why; return false; }
    return release("record_many");
}

static const char* kMoneyCols =
    "m.id, COALESCE(m.user_id,-1), m.pay_date, m.amount, m.direction, m.method, COALESCE(m.reference,''), COALESCE(m.notes,''), "
    "COALESCE(m.receipt_id, (SELECT rl.receipt_id FROM allocations ra JOIN receipt_lines rl ON rl.charge_id = ra.charge_id JOIN receipts rr ON rr.id = rl.receipt_id "
    "  WHERE ra.payment_id = m.id ORDER BY (rr.status = 'issued') DESC, rl.receipt_id DESC LIMIT 1), -1), COALESCE(m.batch_id,-1), COALESCE(datetime(m.created_at,'localtime'),''), ";

static std::vector<MoneyPayment> QueryMoney(sqlite3* db, const std::string& sql, int bind) {
    std::vector<MoneyPayment> out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, bind);
    auto txt = [&](int c) { const unsigned char* t = sqlite3_column_text(st, c); return std::string(t ? (const char*)t : ""); };
    while (sqlite3_step(st) == SQLITE_ROW) {
        MoneyPayment m;
        m.id = sqlite3_column_int(st, 0); m.user_id = sqlite3_column_int(st, 1); m.pay_date = txt(2);
        m.amount = RoundMoney(sqlite3_column_double(st, 3)); m.direction = txt(4); m.method = txt(5); m.reference = txt(6);
        m.notes = txt(7); m.receipt_id = sqlite3_column_int(st, 8); m.batch_id = sqlite3_column_int(st, 9); m.created_at = txt(10);
        m.allocated = RoundMoney(sqlite3_column_double(st, 11));
        out.push_back(m);
    }
    sqlite3_finalize(st);
    return out;
}

std::vector<MoneyPayment> SqliteConn::getMoneyForUser(int userId) {
    return QueryMoney(db, std::string("SELECT ") + kMoneyCols +
        "COALESCE((SELECT SUM(CAST(ROUND(a.amount*100) AS INTEGER)) FROM allocations a WHERE a.payment_id = m.id), 0) / 100.0 "
        "FROM payments m WHERE m.user_id = ? ORDER BY m.pay_date DESC, m.id DESC", userId);
}
std::vector<MoneyPayment> SqliteConn::getRecentMoney(int limit) {
    return QueryMoney(db, std::string("SELECT ") + kMoneyCols +
        "COALESCE((SELECT SUM(CAST(ROUND(a.amount*100) AS INTEGER)) FROM allocations a WHERE a.payment_id = m.id), 0) / 100.0 "
        "FROM payments m ORDER BY m.pay_date DESC, m.created_at DESC, m.id DESC LIMIT ?", limit);
}
std::vector<MoneyPayment> SqliteConn::getMoneyForCharge(int chargeId) {
    return QueryMoney(db, std::string("SELECT ") + kMoneyCols + "a.amount "
        "FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = ? ORDER BY m.pay_date, m.id", chargeId);
}
std::vector<MoneyPayment> SqliteConn::getReceiptMoney(int receiptId) {
    return QueryMoney(db, std::string("SELECT ") + kMoneyCols +
        "COALESCE((SELECT SUM(CAST(ROUND(a.amount*100) AS INTEGER)) FROM allocations a WHERE a.payment_id = m.id), 0) / 100.0 "
        "FROM payments m WHERE m.receipt_id = ?1 OR m.id IN (SELECT a.payment_id FROM allocations a JOIN receipt_lines rl ON rl.charge_id = a.charge_id "
        "WHERE rl.receipt_id = ?1) ORDER BY m.id", receiptId);
}

std::vector<Allocation> SqliteConn::getAllocationsForMoney(int paymentId) {
    std::vector<Allocation> out;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT payment_id, charge_id, amount FROM allocations WHERE payment_id = ? ORDER BY charge_id", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, paymentId);
    while (sqlite3_step(st) == SQLITE_ROW)
        out.push_back({sqlite3_column_int(st, 0), sqlite3_column_int(st, 1), RoundMoney(sqlite3_column_double(st, 2))});
    sqlite3_finalize(st);
    return out;
}

std::vector<Payment> SqliteConn::getOpenCharges(int userId) {
    return QueryPayments(db, std::string("SELECT ") + kPaymentCols +
        // open bills, plus the not-yet-due installments of payment plans (they can be paid early)
        " FROM charges p WHERE p.user_id = ? AND p.balance > 0.005 ORDER BY p.charge_date, p.id", {userId});
}

double SqliteConn::getClientCredit(int userId) {
    double credit = 0.0;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT COALESCE(SUM(CAST(ROUND(m.amount*100) AS INTEGER) - "
                           "  COALESCE((SELECT SUM(CAST(ROUND(a.amount*100) AS INTEGER)) FROM allocations a WHERE a.payment_id = m.id), 0)), 0) "
                           "FROM payments m WHERE m.user_id = ? AND m.direction = 'in'", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, userId);
    if (sqlite3_step(st) == SQLITE_ROW) credit = FromCents(sqlite3_column_int64(st, 0));
    sqlite3_finalize(st);
    return credit;
}

// charge ids a receipt covers (through its money's allocations)
std::vector<int> SqliteConn::getReceiptPaymentIds(int receiptId) {
    std::vector<int> out;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT DISTINCT charge_id FROM receipt_lines WHERE receipt_id = ? ORDER BY charge_id", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, receiptId);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(sqlite3_column_int(st, 0));
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::getReceiptIdForPayment(int chargeId) {
    Payment c = getPaymentById(chargeId);
    return c.id < 0 ? -1 : c.receipt_id;
}

std::vector<DataConn::ReceiptLine> SqliteConn::getReceiptLines(int receiptId) {
    std::vector<ReceiptLine> out;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT charge_id, CAST(ROUND(amount*100) AS INTEGER), COALESCE(service_id,-1), COALESCE(charge_date,''), COALESCE(label,'') FROM receipt_lines WHERE receipt_id = ? ORDER BY charge_id", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, receiptId);
    struct Row { int cid; long long cents; int svc; std::string date, label; };
    std::vector<Row> rows;
    while (sqlite3_step(st) == SQLITE_ROW) rows.push_back({sqlite3_column_int(st, 0), sqlite3_column_int64(st, 1), sqlite3_column_int(st, 2), ColText(st, 3), ColText(st, 4)});
    sqlite3_finalize(st);
    for (auto& r : rows) {
        Payment c = getPaymentById(r.cid);
        if (c.id < 0) {                 // the charge is gone (its receipt was voided first): the receipt still says what it was
            c.id = r.cid; c.service_id = r.svc; c.notes = r.label; c.amount_due = FromCents(r.cents); c.amount_paid = FromCents(r.cents);
            std::sscanf(r.date.c_str(), "%d-%d-%d", &c.year, &c.month, &c.day);
        }
        out.push_back({c, FromCents(r.cents)});
    }
    return out;
}

// --- RECEIPTS SEARCH: EXISTS sub-queries over receipt -> money -> allocations -> charges, all indexed ---
static std::string ReceiptWhere(const DataConn::ReceiptQuery& q, std::vector<std::string>& binds) {
    std::string w = " WHERE 1=1";
    if (!q.fromDate.empty()) { w += " AND r.issue_date >= ?"; binds.push_back(q.fromDate); }
    if (!q.toDate.empty())   { w += " AND r.issue_date <= ?"; binds.push_back(q.toDate); }
    if (q.status == 1) w += " AND r.status = 'issued'";
    if (q.status == 2) w += " AND r.status = 'void'";
    if (!q.number.empty()) {
        w += " AND instr(fold(r.series || '-' || r.number || ' ' || COALESCE(r.paper_ref,'') || ' ' || COALESCE(r.bank_ref,'') || ' ' || COALESCE(r.rf_code,'')), fold(?)) > 0";
        binds.push_back(q.number);
    }
    if (!q.text.empty()) {
        w += " AND (instr(fold(r.series || '-' || r.number || ' ' || printf('%06d', r.number) || ' ' || COALESCE(r.paper_ref,'') || ' ' || "
             "COALESCE(r.bank_ref,'') || ' ' || COALESCE(r.rf_code,'')), fold(?)) > 0 "
             "OR instr(fold(COALESCE((SELECT full_name FROM users u WHERE u.id = r.user_id),'')), fold(?)) > 0)";
        binds.push_back(q.text); binds.push_back(q.text);
    }
    if (q.kind == "managed") {
        // Διαχείριση: only what a resident paid for his building. The building's own bills to us are under Πελάτες.
        w += " AND (EXISTS (SELECT 1 FROM receipt_lines kl JOIN charges kc ON kc.id = kl.charge_id WHERE kl.receipt_id = r.id AND kc.batch_id IN (SELECT batch_id FROM joint_ops)))";
    }
    if (q.kind == "contracts") w += " AND EXISTS (SELECT 1 FROM receipt_lines kl JOIN charges kc ON kc.id = kl.charge_id WHERE kl.receipt_id = r.id AND kc.contract_id IS NOT NULL)";
    if (q.kind == "clients") {
        w += " AND NOT EXISTS (SELECT 1 FROM receipt_lines kl JOIN charges kc ON kc.id = kl.charge_id WHERE kl.receipt_id = r.id AND kc.contract_id IS NOT NULL)";
        // Πελάτες: money received from a person/business client for their OWN purchase.
        // Excluded: any receipt for a resident's share. A building's own bills are listed here in Πληρωμές, so their receipts are too.
        w += " AND NOT EXISTS (SELECT 1 FROM receipt_lines kl JOIN charges kc ON kc.id = kl.charge_id WHERE kl.receipt_id = r.id AND kc.batch_id IN (SELECT batch_id FROM joint_ops))";
    }
    const std::string covers = "SELECT 1 FROM receipt_lines rl JOIN charges c ON c.id = rl.charge_id WHERE rl.receipt_id = r.id";
    std::string conds;
    for (auto& c : q.conds) {
        std::string e;
        std::string id = std::to_string(c.id);
        switch (c.field) {
            case DataConn::ReceiptCond::Client:   e = "(r.user_id = " + id + " OR EXISTS (" + covers + " AND c.user_id = " + id + "))"; break;
            case DataConn::ReceiptCond::Service:  e = "EXISTS (" + covers + " AND c.service_id = " + id + ")"; break;
            case DataConn::ReceiptCond::Package:  e = "EXISTS (" + covers + " AND c.service_id IN (SELECT service_id FROM master_service_components WHERE master_service_id = " + id + "))"; break;
            case DataConn::ReceiptCond::Building: e = "EXISTS (" + covers + " AND c.apartment_id IN (SELECT id FROM apartments WHERE building_id = " + id + "))"; break;
            case DataConn::ReceiptCond::Method:   e = "r.method = ?"; binds.push_back(c.text); break;
        }
        if (c.negate) e = "NOT " + e;
        conds += (conds.empty() ? "" : (q.matchAll ? " AND " : " OR ")) + e;
    }
    if (!conds.empty()) w += " AND (" + conds + ")";
    return w;
}

namespace { std::string OrderBy(const SortSpec& sort, const std::vector<std::string>& names, const std::string& fallback); }

std::vector<Receipt> SqliteConn::searchReceipts(const ReceiptQuery& q, int offset, int limit) {
    std::vector<std::string> binds;
    std::vector<std::string> sortCols;
    sortCols.push_back("r.series, r.number");
    sortCols.push_back("r.issue_date");
    if (q.kind == "managed") {
        // Managed layout: 0=number, 1=date, 2=building, 3=recipient, 4=method, 5=references, 6=total, 7=status
        sortCols.push_back("(SELECT COALESCE(b.address,'') FROM payments m JOIN allocations a ON a.payment_id = m.id JOIN charges c ON c.id = a.charge_id JOIN joint_ops o ON o.batch_id = c.batch_id JOIN buildings b ON b.id = o.building_id WHERE m.receipt_id = r.id OR a.charge_id IN (SELECT charge_id FROM receipt_lines WHERE receipt_id = r.id) LIMIT 1)");
        sortCols.push_back("(SELECT fold(u.full_name) FROM users u WHERE u.id = r.user_id)");
        sortCols.push_back("r.method");
        sortCols.push_back("COALESCE(r.paper_ref, r.bank_ref, '')");
        sortCols.push_back("r.total");
        sortCols.push_back("r.status");
    } else {
        // Client / personal layout: 0=number, 1=date, 2=client, 3=method, 4=references, 5=total, 6=status, 7=Για
        sortCols.push_back("(SELECT fold(u.full_name) FROM users u WHERE u.id = r.user_id)");
        sortCols.push_back("r.method");
        sortCols.push_back("COALESCE(r.paper_ref, r.bank_ref, '')");
        sortCols.push_back("r.total");
        sortCols.push_back("r.status");
        sortCols.push_back(ReceiptKindSql("r.id"));
    }
    while (sortCols.size() < 9) sortCols.push_back("r.id");        // the actions column
    sortCols.push_back("r.created_at");                            // 9: when it was logged
    std::string sql = std::string("SELECT ") + kReceiptCols + ", " + ReceiptKindSql("r.id") + " FROM receipts r" + ReceiptWhere(q, binds) +
                      OrderBy(q.sort, sortCols, "r.issue_date DESC, r.id DESC") + " LIMIT ? OFFSET ?";
    std::vector<Receipt> out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    int i = 1;
    for (auto& b : binds) sqlite3_bind_text(st, i++, b.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, i++, limit); sqlite3_bind_int(st, i++, offset);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadReceipt(st));
    sqlite3_finalize(st);
    return out;
}

long long SqliteConn::countReceipts(const ReceiptQuery& q, double* total) {
    std::vector<std::string> binds;
    std::string sql = "SELECT COUNT(*), TOTAL(CASE WHEN r.status = 'issued' THEN CAST(ROUND(r.total*100) AS INTEGER) END) FROM receipts r" + ReceiptWhere(q, binds);
    long long n = 0;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return 0; }
    int i = 1;
    for (auto& b : binds) sqlite3_bind_text(st, i++, b.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) { n = sqlite3_column_int64(st, 0); if (total) *total = FromCents((long long)sqlite3_column_double(st, 1)); }
    sqlite3_finalize(st);
    return n;
}

// --- ΜΗΝΙΑΙΑ ΕΞΟΔΑ ------------------------------------------------------------------------------------------
// The lines of a month: each with a reason, more than 0 (our fee may be 0), a partner of this building; one fee line at most.
bool SqliteConn::checkBillReasons(int buildingId, const std::vector<BillReason>& reasons, long long& total) {
    auto refuse = [&](const std::string& why) { lastError_ = why; return false; };
    total = 0; int fees = 0;
    for (auto& r : reasons) {
        if (r.reason.find_first_not_of(" \t") == std::string::npos) return refuse("Κάθε έξοδο χρειάζεται αιτία.");
        if (r.is_fee) { if (++fees > 1) return refuse("Η αμοιβή μας μπαίνει μία φορά τον μήνα.");
                        if (ToCents(r.amount) < 0) return refuse("Η αμοιβή μας δεν μπορεί να είναι αρνητική.");
                        if (r.partner_id > 0) return refuse("Η αμοιβή μας δεν έχει συνεργάτη."); }
        else if (ToCents(r.amount) <= 0) return refuse("Κάθε έξοδο πρέπει να είναι μεγαλύτερο από 0.");
        if (r.partner_id > 0) { const BuildingPartner bp = getBuildingPartner(r.partner_id);
            if (bp.building_id != buildingId || !bp.active) return refuse("Ο συνεργάτης «" + r.partner + "» δεν είναι συνεργάτης αυτής της πολυκατοικίας."); }
        total += ToCents(r.amount);
    }
    if (total <= 0) return refuse("Δεν γράφτηκε κανένα έξοδο.");
    return true;
}

bool SqliteConn::insertBillReasons(int billId, const std::vector<BillReason>& reasons) {
    for (auto& r : reasons) {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "INSERT INTO monthly_bill_reasons (bill_id, reason, amount, partner_id, is_fee) VALUES (?,?,?,?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, billId); sqlite3_bind_text(st, 2, r.reason.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_double(st, 3, RoundMoney(r.amount));
        if (r.partner_id > 0) sqlite3_bind_int(st, 4, r.partner_id); else sqlite3_bind_null(st, 4);
        sqlite3_bind_int(st, 5, r.is_fee ? 1 : 0);
        const int rc = sqlite3_step(st); sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return false; }
    }
    return true;
}

int SqliteConn::addMonthlyBill(int buildingId, const std::string& ym, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& shares) {
    auto refuse = [&](const std::string& why) { lastError_ = why; return -1; };
    if (getBuildingById(buildingId).id < 0) return refuse("Η πολυκατοικία δεν υπάρχει.");
    int y = 0, m = 0;
    if (ym.size() != 7 || std::sscanf(ym.c_str(), "%d-%d", &y, &m) != 2 || m < 1 || m > 12) return refuse("Μη έγκυρος μήνας.");
    long long total = 0;
    if (!checkBillReasons(buildingId, reasons, total)) return -1;
    {   sqlite3_stmt* q = nullptr; int open = 0;
        sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM monthly_bills WHERE building_id = ? AND status = 'open'", -1, &q, nullptr);
        sqlite3_bind_int(q, 1, buildingId); if (sqlite3_step(q) == SQLITE_ROW) open = sqlite3_column_int(q, 0); sqlite3_finalize(q);
        // (was: a month may stay open with lines still to pay and a new month did not wait for it)
        if (open > 0) return refuse("Υπάρχουν ενεργά έξοδα: διορθώστε τα («Διόρθωση εξόδων…») ή πληρώστε τα πρώτα· νέα έκδοση μόλις κλείσουν."); }
    // charged on the month's last day, or today while the month is still running: the residents owe at once
    std::time_t now = std::time(nullptr); std::tm tm{}; localtime_s(&tm, &now); char today[16]; std::strftime(today, sizeof(today), "%Y-%m-%d", &tm);
    std::string date; {
        sqlite3_stmt* d = nullptr; sqlite3_prepare_v2(db, "SELECT date(? || '-01', '+1 month', '-1 day')", -1, &d, nullptr);
        sqlite3_bind_text(d, 1, ym.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(d) == SQLITE_ROW) date = ColText(d, 0);
        sqlite3_finalize(d);
    }
    if (date > today) date = today;
    if (!savepoint("mbill")) return -1;
    auto fail = [&]() { rollbackTo("mbill"); return -1; };
    int svc = -1;
    for (auto& j : getJointCatalog(true)) if (j.service.label == "Μηνιαία έξοδα") svc = j.service.id;
    if (svc <= 0) { Service sv; sv.label = "Μηνιαία έξοδα"; sv.extra_notes = "Τα έξοδα του μήνα μιας πολυκατοικίας, ανά ένοικο."; int jid = addJointService(sv, "equal"); if (jid > 0) svc = getJointServiceById(jid).service.id; }
    if (svc <= 0) return fail();
    JointOp op; op.building_id = buildingId; op.source_type = "service"; op.source_id = svc; op.kind = "monthly"; op.label = "Έξοδα " + ym; op.total = FromCents(total); op.op_date = date;
    JointLine line; line.service_id = svc; line.total = FromCents(total);
    const bool whole = shares.empty();
    std::vector<JointShare> sh = shares;
    if (whole) {               // the whole building as one: one share, the building's own client, no apartment
        JointShare w; w.user_id = buildingClientId(buildingId); w.apartment_id = 0; w.amount = FromCents(total);
        if (w.user_id <= 0) { lastError_ = "Η πολυκατοικία δεν έχει δική της καρτέλα πελάτη."; return fail(); }
        sh.push_back(w);
    }
    int opId = chargeJoint(op, {line}, sh);
    if (opId <= 0) return fail();
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO monthly_bills (building_id, ym, op_id, total, note, whole) VALUES (?,?,?,?,?,?)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_text(st, 2, ym.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 3, opId);
    sqlite3_bind_double(st, 4, FromCents(total)); sqlite3_bind_text(st, 5, note.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 6, whole ? 1 : 0);
    int rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
    const int id = (int)sqlite3_last_insert_rowid(db);
    if (!insertBillReasons(id, reasons)) return fail();
    if (!release("mbill")) return fail();
    return id;
}

int SqliteConn::buildingClientId(int buildingId) {
    int id = -1; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT id FROM users WHERE client_building_id = ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, buildingId);
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return id;
}

std::vector<DataConn::MonthlyBill> SqliteConn::getMonthlyBills(int buildingId, const std::string& ym, bool openOnly) {
    std::vector<MonthlyBill> out; sqlite3_stmt* st = nullptr;
    std::string sql =
        "SELECT * FROM (SELECT b.id AS id, b.building_id, b.ym AS ym, b.op_id, b.status AS status, COALESCE(b.resolved_date,''), COALESCE(b.note,''), b.total, b.covered, "
        "  COALESCE((SELECT SUM(CASE c.direction WHEN 'in' THEN 1 ELSE -1 END * CAST(ROUND(c.amount_paid*100) AS INTEGER)) FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE o.id = b.op_id),0), "
        "  COALESCE((SELECT SUM(CAST(ROUND(c.balance*100) AS INTEGER)) FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE o.id = b.op_id AND c.direction = 'in'),0) AS owed, "
        "  COALESCE(datetime(b.created_at,'localtime'),''), COALESCE(b.whole,0), "
        "  COALESCE((SELECT SUM(CAST(ROUND(lp.amount*100) AS INTEGER)) FROM bill_line_pays lp WHERE lp.bill_id = b.id),0), "
        "  COALESCE((SELECT SUM(CAST(ROUND(lp.from_fund*100) AS INTEGER)) FROM bill_line_pays lp WHERE lp.bill_id = b.id),0), "
        "  (SELECT COUNT(*) FROM bill_whole_paid w WHERE w.bill_id = b.id), "
        "  COALESCE((SELECT SUM(CAST(ROUND(w.paid*100) AS INTEGER)) FROM bill_whole_paid w WHERE w.bill_id = b.id),0) "
        "  FROM monthly_bills b WHERE b.building_id = ?1) t WHERE (?2 = '' OR t.ym = ?2)";
    if (openOnly) sql += " AND (t.status = 'open' OR t.owed > 0)";
    sql += " ORDER BY t.id DESC";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_text(st, 2, ym.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        MonthlyBill b; b.id = sqlite3_column_int(st, 0); b.building_id = sqlite3_column_int(st, 1); b.ym = ColText(st, 2); b.op_id = sqlite3_column_int(st, 3);
        b.status = ColText(st, 4); b.resolved_date = ColText(st, 5); b.note = ColText(st, 6); b.total = RoundMoney(sqlite3_column_double(st, 7)); b.covered = RoundMoney(sqlite3_column_double(st, 8));
        b.collected = FromCents(sqlite3_column_int64(st, 9)); b.owed = FromCents(sqlite3_column_int64(st, 10)); b.created_at = ColText(st, 11); b.whole = sqlite3_column_int(st, 12) != 0;
        b.paid = FromCents(sqlite3_column_int64(st, 13)); b.from_fund = FromCents(sqlite3_column_int64(st, 14));
        b.analysed_parts = sqlite3_column_int(st, 15); b.analysed = !b.whole && b.analysed_parts > 0; b.building_paid = FromCents(sqlite3_column_int64(st, 16));
        if (b.whole) b.building_paid = b.collected;
        out.push_back(b);
    }
    sqlite3_finalize(st);
    return out;
}

std::vector<DataConn::BillReason> SqliteConn::getBillReasons(int billId) {
    std::vector<BillReason> out; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT r.reason, r.amount, COALESCE(r.partner_id,-1), COALESCE(p.name,''), r.is_fee, r.id, "
                           "  lp.n IS NOT NULL AND lp.ps >= CAST(ROUND(r.amount*100) AS INTEGER), COALESCE(lp.pd,''), COALESCE(lp.ff,0), COALESCE(lp.ps,0) "
                           "FROM monthly_bill_reasons r LEFT JOIN building_partners p ON p.id = r.partner_id "
                           "LEFT JOIN (SELECT reason_id, COUNT(*) n, SUM(CAST(ROUND(amount*100) AS INTEGER)) ps, MAX(pay_date) pd, SUM(from_fund) ff FROM bill_line_pays GROUP BY reason_id) lp ON lp.reason_id = r.id "
                           "WHERE r.bill_id = ? ORDER BY r.id", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, billId);
    while (sqlite3_step(st) == SQLITE_ROW) { BillReason r; r.reason = ColText(st, 0); r.amount = RoundMoney(sqlite3_column_double(st, 1)); r.partner_id = sqlite3_column_int(st, 2); r.partner = ColText(st, 3); r.is_fee = sqlite3_column_int(st, 4) != 0;
        r.id = sqlite3_column_int(st, 5); r.paid = sqlite3_column_int(st, 6) != 0; r.paid_date = ColText(st, 7); r.from_fund = RoundMoney(sqlite3_column_double(st, 8)); r.paid_amt = FromCents(sqlite3_column_int64(st, 9)); out.push_back(r); }
    sqlite3_finalize(st);
    return out;
}

std::vector<DataConn::BillShare> SqliteConn::getBillShares(int billId) {
    std::vector<BillShare> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT c.user_id, c.apartment_id, COALESCE((SELECT r.full_name FROM residents r WHERE r.user_id = c.user_id ORDER BY r.start_date DESC LIMIT 1), u.full_name, ''), "
                           "CASE WHEN a.id IS NULL AND u.client_building_id IS NOT NULL THEN 'Όλη η πολυκατοικία' ELSE COALESCE(a.label,'') END, c.id, CAST(ROUND(c.amount_due*100) AS INTEGER), CAST(ROUND(c.amount_paid*100) AS INTEGER), CAST(ROUND(c.balance*100) AS INTEGER) "
                           ", c.direction = 'out' "
                           "FROM monthly_bills b JOIN joint_ops o ON o.id = b.op_id JOIN charges c ON c.batch_id = o.batch_id "
                           "LEFT JOIN users u ON u.id = c.user_id LEFT JOIN apartments a ON a.id = c.apartment_id WHERE b.id = ? ORDER BY a.label, c.user_id, c.id", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, billId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        const int uid = sqlite3_column_int(st, 0), apt = sqlite3_column_int(st, 1);
        if (out.empty() || out.back().user_id != uid || out.back().apartment_id != apt) { out.emplace_back(); out.back().user_id = uid; out.back().apartment_id = apt; out.back().name = ColText(st, 2); out.back().apartment = ColText(st, 3); }
        BillShare& s = out.back();
        if (sqlite3_column_int(st, 8)) {          // money given back after a correction: off what the share is and what it paid
            s.amount = FromCents(ToCents(s.amount) - sqlite3_column_int64(st, 5)); s.paid = FromCents(ToCents(s.paid) - sqlite3_column_int64(st, 6)); continue; }
        s.charges.push_back(sqlite3_column_int(st, 4));
        s.amount = FromCents(ToCents(s.amount) + sqlite3_column_int64(st, 5)); s.paid = FromCents(ToCents(s.paid) + sqlite3_column_int64(st, 6)); s.balance = FromCents(ToCents(s.balance) + sqlite3_column_int64(st, 7));
    }
    sqlite3_finalize(st);
    return out;
}

bool SqliteConn::cancelMonthlyBill(int billId) {
    MonthlyBill b; bool found = false; int bid = -1; std::string ym;
    { sqlite3_stmt* st = nullptr; sqlite3_prepare_v2(db, "SELECT building_id, ym FROM monthly_bills WHERE id = ?", -1, &st, nullptr); sqlite3_bind_int(st, 1, billId);
      if (sqlite3_step(st) == SQLITE_ROW) { bid = sqlite3_column_int(st, 0); ym = ColText(st, 1); } sqlite3_finalize(st); }
    for (auto& x : getMonthlyBills(bid, ym)) if (x.id == billId) { b = x; found = true; }
    if (!found) { lastError_ = "Τα έξοδα δεν υπάρχουν."; return false; }
    if (b.status != "open") { lastError_ = "Το κόστος έχει ήδη πληρωθεί και δεν ακυρώνεται."; return false; }
    if (ToCents(b.collected) > 0) { lastError_ = "Έχουν γίνει εισπράξεις για αυτό το κόστος και δεν ακυρώνεται."; return false; }
    if (ToCents(b.paid) > 0) { lastError_ = "Έχουν πληρωθεί γραμμές αυτού του κόστους και δεν ακυρώνεται."; return false; }
    if (!savepoint("mcancel")) return false;
    const std::string op = std::to_string(b.op_id), id = std::to_string(billId);
    const std::string snap = "{\"bill\":" + TableRowsJson(db, "monthly_bills", "id = " + id) + ",\"reasons\":" + TableRowsJson(db, "monthly_bill_reasons", "bill_id = " + id) +
        ",\"shares\":" + TableRowsJson(db, "joint_shares", "op_id = " + op) + ",\"charges\":" + TableRowsJson(db, "charges", "batch_id = (SELECT batch_id FROM joint_ops WHERE id = " + op + ")") + "}";
    const bool ok = executeQuery("DELETE FROM monthly_bill_reasons WHERE bill_id = " + id + ";") && executeQuery("DELETE FROM monthly_bills WHERE id = " + id + ";") &&
                    executeQuery("DELETE FROM charges WHERE batch_id = (SELECT batch_id FROM joint_ops WHERE id = " + op + ");") &&
                    executeQuery("DELETE FROM joint_shares WHERE op_id = " + op + ";") && executeQuery("DELETE FROM joint_ops WHERE id = " + op + ";");
    if (!ok) { std::string why = lastError_; rollbackTo("mcancel"); lastError_ = why; return false; }
    ArchiveDeletion(db, "charge", b.op_id, "Μηνιαία έξοδα " + b.ym + " · " + FormatMoney(b.total) + " €", false, snap);
    return release("mcancel");
}

double SqliteConn::lastBillFee(int buildingId) {
    double v = -1; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT r.amount FROM monthly_bill_reasons r JOIN monthly_bills b ON b.id = r.bill_id "
                           "WHERE b.building_id = ? AND r.is_fee = 1 ORDER BY b.ym DESC, b.id DESC LIMIT 1", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, buildingId);
    if (sqlite3_step(st) == SQLITE_ROW) v = RoundMoney(sqlite3_column_double(st, 0));
    sqlite3_finalize(st);
    return v;
}

// Corrects the active month. Per person and apartment the share goes from what it is (D, of which P paid) to its new amount T:
//   T > D  they owe the difference (what was paid stays); T < D  they owe less
//   what was paid beyond T pays what the same person still owes in this month (another apartment)
// If money would have to go back to someone (a resident paid more than the new shares, a line was paid more than its new
// amount), nothing changes and *returned = -1: the month has to start over (redoMonthlyBill).
bool SqliteConn::editMonthlyBill(int billId, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& shares, double* returned) {
    return correctBill(billId, note, reasons, shares, returned, false);
}
bool SqliteConn::redoMonthlyBill(int billId, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& shares) {
    return correctBill(billId, note, reasons, shares, nullptr, true);
}

bool SqliteConn::correctBill(int billId, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& sharesIn, double* returned, bool startOver) {
    if (returned) *returned = 0;
    auto refuse = [&](const std::string& why) { lastError_ = why; return false; };
    MonthlyBill b; int bid = -1; std::string ym;
    { sqlite3_stmt* st = nullptr; sqlite3_prepare_v2(db, "SELECT building_id, ym FROM monthly_bills WHERE id = ?", -1, &st, nullptr); sqlite3_bind_int(st, 1, billId);
      if (sqlite3_step(st) == SQLITE_ROW) { bid = sqlite3_column_int(st, 0); ym = ColText(st, 1); } sqlite3_finalize(st); }
    for (auto& x : getMonthlyBills(bid, ym)) if (x.id == billId) b = x;
    if (b.id <= 0) return refuse("Τα έξοδα δεν υπάρχουν.");
    if (b.status != "open") return refuse("Τα έξοδα έχουν ήδη πληρωθεί και δεν διορθώνονται.");
    long long total = 0;
    if (!checkBillReasons(bid, reasons, total)) return false;
    std::vector<JointShare> shares = sharesIn;
    const int wholeUser = buildingClientId(bid);
    if (shares.empty()) { if (wholeUser <= 0) return refuse("Η πολυκατοικία δεν έχει δική της καρτέλα πελάτη.");
                          JointShare w; w.user_id = wholeUser; w.apartment_id = 0; w.amount = FromCents(total); shares.push_back(w); }
    long long sum = 0; std::map<std::pair<int,int>, long long> target;
    for (auto& sh : shares) {
        if (sh.user_id <= 0) return refuse("Μερίδιο χωρίς ένοικο δεν μπορεί να χρεωθεί.");
        if (sh.apartment_id <= 0 && sh.user_id != wholeUser) return refuse("Κάθε μερίδιο χρειάζεται διαμέρισμα.");
        if (ToCents(sh.amount) <= 0) return refuse("Κάθε μερίδιο που χρεώνεται πρέπει να είναι μεγαλύτερο από 0.");
        const std::pair<int,int> k{ sh.user_id, std::max(sh.apartment_id, 0) };
        if (target.count(k)) return refuse("Το ίδιο διαμέρισμα/ένοικος εμφανίζεται δύο φορές.");
        target[k] = ToCents(sh.amount); sum += ToCents(sh.amount);
    }
    if (sum != total) return refuse("Τα μερίδια αθροίζουν " + FormatMoney(FromCents(sum)) + " € αντί για " + FormatMoney(FromCents(total)) + " €.");

    // the month's charges now, per person and apartment
    struct Ch { int id; long long due, paid; bool locked; };
    std::map<std::pair<int,int>, std::vector<Ch>> now;
    int batch = -1, svc = -1; std::string date;
    {   sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT o.batch_id, o.source_id, o.op_date FROM joint_ops o WHERE o.id = ?", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, b.op_id); if (sqlite3_step(st) == SQLITE_ROW) { batch = sqlite3_column_int(st, 0); svc = sqlite3_column_int(st, 1); date = ColText(st, 2); } sqlite3_finalize(st);
        sqlite3_prepare_v2(db, "SELECT c.id, c.user_id, COALESCE(c.apartment_id,0), CAST(ROUND(c.amount_due*100) AS INTEGER), CAST(ROUND(c.amount_paid*100) AS INTEGER), "
                               "  EXISTS (SELECT 1 FROM receipt_lines rl JOIN receipts r ON r.id = rl.receipt_id WHERE rl.charge_id = c.id AND r.status = 'issued') "
                               "  OR EXISTS (SELECT 1 FROM allocations a JOIN payments p ON p.id = a.payment_id JOIN receipts r ON r.id = p.receipt_id WHERE a.charge_id = c.id AND r.status = 'issued'), "
                               "  c.direction FROM charges c WHERE c.batch_id = ? ORDER BY c.id", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, batch);
        while (sqlite3_step(st) == SQLITE_ROW) {
            const std::pair<int,int> k{ sqlite3_column_int(st, 1), sqlite3_column_int(st, 2) };
            if (ColText(st, 6) == "out") {
                now[k].push_back({ -sqlite3_column_int(st, 0), sqlite3_column_int64(st, 3), sqlite3_column_int64(st, 4), true }); continue; }   // a return given: counted, never changed
            now[k].push_back({ sqlite3_column_int(st, 0), sqlite3_column_int64(st, 3), sqlite3_column_int64(st, 4), sqlite3_column_int(st, 5) != 0 });
        }
        sqlite3_finalize(st);
    }
    if (batch <= 0 || svc <= 0) return refuse("Δεν βρέθηκαν οι χρεώσεις του μήνα.");
    // a month analysed later: what the building had paid counts for the apartments it was given to
    std::map<std::pair<int,int>, long long> given; const std::pair<int,int> bldKey{ wholeUser, 0 };
    if (b.analysed) for (auto& w : getWholeBillPaid(billId)) { given[{ w.user_id, w.apartment_id }] += ToCents(w.paid); given[bldKey] -= ToCents(w.paid); }
    // the lines already paid (all or part): each follows its line to the new list, if the new amount still covers what was paid
    struct PaidLine { int reasonId; std::string reason; long long amount, paid; int partner; };
    std::vector<PaidLine> paidLines; std::map<int, size_t> lineTo;           // old line -> its place in the new list
    {   sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT r.id, r.reason, CAST(ROUND(r.amount*100) AS INTEGER), SUM(CAST(ROUND(lp.amount*100) AS INTEGER)), COALESCE(r.partner_id,-1) "
                               "FROM bill_line_pays lp JOIN monthly_bill_reasons r ON r.id = lp.reason_id WHERE lp.bill_id = ? GROUP BY r.id ORDER BY r.id", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, billId);
        while (sqlite3_step(st) == SQLITE_ROW) paidLines.push_back({ sqlite3_column_int(st, 0), ColText(st, 1), sqlite3_column_int64(st, 2), sqlite3_column_int64(st, 3), sqlite3_column_int(st, 4) });
        sqlite3_finalize(st); }
    bool moneyBack = false;
    {   std::set<size_t> used;
        for (int pass = 0; pass < 3; pass++)              // the same line (its id), then exactly the same text and amount, then the same text
            for (auto& p : paidLines) for (size_t i = 0; i < reasons.size() && !lineTo.count(p.reasonId); i++) {
                const auto& r = reasons[i];
                if (used.count(i) || ToCents(r.amount) < p.paid) continue;
                const bool sameText = r.reason == p.reason && std::max(r.partner_id, -1) == p.partner;
                if (pass == 0 ? r.id == p.reasonId : r.id <= 0 && sameText && (pass == 2 || ToCents(r.amount) == p.amount)) { lineTo[p.reasonId] = i; used.insert(i); }
            }
        moneyBack = lineTo.size() != paidLines.size(); }
    {   std::map<int, long long> over;                    // person -> paid in this month less the new shares
        std::map<std::pair<int,int>, long long> at = given;
        for (auto& [k, v] : now) for (auto& c : v) at[k] += c.id < 0 ? -c.paid : c.paid;
        for (auto& [k, p] : at) { over[k.first] += p; if (b.analysed && p > (target.count(k) ? target[k] : 0)) moneyBack = true; }
        for (auto& [k, t] : target) over[k.first] -= t;
        for (auto& [u, c] : over) if (c > 0) moneyBack = true; }
    if (moneyBack && !startOver) { if (returned) *returned = -1; return refuse("Η διόρθωση χρειάζεται επιστροφή χρημάτων: ο μήνας πρέπει να ξεκινήσει από την αρχή."); }
    if (moneyBack) for (auto& [k, v] : now) for (auto& c : v) if (c.id > 0 && c.locked) return refuse("Υπάρχει απόδειξη για χρήματα αυτού του μήνα: ακυρώστε την πρώτα.");
    if (!savepoint("mbedit")) return false;
    auto fail = [&]() { std::string why = lastError_; rollbackTo("mbedit"); lastError_ = why; return false; };
    auto exec = [&](sqlite3_stmt* st) { const int rc = sqlite3_step(st); if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st); return rc == SQLITE_DONE; };
    const std::string today = [] { std::time_t t = std::time(nullptr); std::tm tm{}; localtime_s(&tm, &t); char d[16]; std::strftime(d, sizeof(d), "%Y-%m-%d", &tm); return std::string(d); }();
    // One clean charge per person and apartment, with the new share. What was paid is laid on them again, each payment as it was
    // (its day, its amount): first on the apartment it was for, then on the same person's others. Starting over: no payments at all.
    // A charge with an issued receipt is never touched: only the rest of its apartment's share is worked out again.
    const std::string bs = std::to_string(batch), sid = std::to_string(billId);
    if (moneyBack) {
        const std::string ch = "(SELECT id FROM charges WHERE batch_id = " + bs + ")";
        ArchiveDeletion(db, "charge", b.op_id, "Διόρθωση εξόδων " + b.ym + " από την αρχή · εισπράξεις " + FormatMoney(b.collected) + " €", false,
            "{\"bill\":" + TableRowsJson(db, "monthly_bills", "id = " + sid) + ",\"reasons\":" + TableRowsJson(db, "monthly_bill_reasons", "bill_id = " + sid) +
            ",\"line_pays\":" + TableRowsJson(db, "bill_line_pays", "bill_id = " + sid) + ",\"charges\":" + TableRowsJson(db, "charges", "batch_id = " + bs) +
            ",\"allocations\":" + TableRowsJson(db, "allocations", "charge_id IN " + ch) + ",\"payments\":" + TableRowsJson(db, "payments", "id IN (SELECT payment_id FROM allocations WHERE charge_id IN " + ch + ")") + "}");
        if (!executeQuery("DELETE FROM bill_whole_paid WHERE bill_id = " + sid + "; DELETE FROM bill_line_pays WHERE bill_id = " + sid + ";")) return fail();
        if (ToCents(b.from_fund) > 0 && fundAdjust(bid, b.from_fund, today, "Επιστροφή στο αποθεματικό: διόρθωση εξόδων " + b.ym, false) <= 0) return fail();
        given.clear(); paidLines.clear();
    }
    std::set<int> kept; std::map<std::pair<int,int>, long long> keptDue;
    if (!moneyBack) for (auto& [k, v] : now) for (auto& c : v) if (c.id > 0 && (c.locked || (b.analysed && k == bldKey))) { kept.insert(c.id); keptDue[k] += c.due; }
    std::string keptIds = "-1"; for (int id : kept) keptIds += "," + std::to_string(id);
    const std::string redone = "(SELECT id FROM charges WHERE batch_id = " + bs + " AND id NOT IN (" + keptIds + "))";
    struct Part { int pay, apt; long long c; bool moved; };
    std::map<int, std::vector<Part>> pool;               // person -> what they paid, oldest first
    std::map<int, long long> gaveBack, drop;             // person -> given back by an older correction; payment -> how much of it goes
    {   sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, ("SELECT a.payment_id, c.user_id, COALESCE(c.apartment_id,0), CAST(ROUND(a.amount*100) AS INTEGER), c.direction, COALESCE(p.notes,'') LIKE 'Μεταφορά από διόρθωση%' "
                                "FROM allocations a JOIN payments p ON p.id = a.payment_id JOIN charges c ON c.id = a.charge_id WHERE a.charge_id IN " + redone + " ORDER BY p.pay_date, a.id").c_str(), -1, &st, nullptr);
        while (sqlite3_step(st) == SQLITE_ROW) {
            const Part p{ sqlite3_column_int(st, 0), sqlite3_column_int(st, 2), sqlite3_column_int64(st, 3), sqlite3_column_int(st, 5) != 0 };
            const int user = sqlite3_column_int(st, 1);
            if (moneyBack) drop[p.pay] += p.c;
            else if (ColText(st, 4) == "out") { drop[p.pay] += p.c; gaveBack[user] += p.c; }
            else pool[user].push_back(p);
        }
        sqlite3_finalize(st); }
    for (auto& [user, c] : gaveBack) for (int pass = 0; pass < 2; pass++) for (auto it = pool[user].rbegin(); it != pool[user].rend() && c > 0; ++it) {      // money that went out and in again: neither stays
        if (pass == 0 && !it->moved) continue;
        const long long x = std::min(c, it->c); it->c -= x; c -= x; drop[it->pay] += x; }
    if (!executeQuery("DELETE FROM allocations WHERE charge_id IN " + redone + "; DELETE FROM charges WHERE batch_id = " + bs + " AND direction = 'out';")) return fail();
    for (auto& [pay, c] : drop) {                        // a payment that also paid something else keeps that part
        const std::string p = std::to_string(pay), x = std::to_string(c);
        if (!executeQuery("DELETE FROM payments WHERE id = " + p + " AND CAST(ROUND(amount*100) AS INTEGER) <= " + x + ";"
                          "UPDATE payments SET amount = (CAST(ROUND(amount*100) AS INTEGER) - " + x + ") / 100.0 WHERE id = " + p + ";")) return fail();
    }
    const std::string receiptWhy = "Υπάρχει απόδειξη για μερίδιο που μικραίνει: ακυρώστε την πρώτα.";
    struct Room { int charge; long long c; };
    std::map<std::pair<int,int>, Room> room;             // the new charges, and how much each still takes
    std::set<std::pair<int,int>> keys; for (auto& [k, v] : now) keys.insert(k); for (auto& [k, v] : target) keys.insert(k); for (auto& [k, v] : given) keys.insert(k);
    for (auto& k : keys) {
        const long long T = target.count(k) ? target[k] : 0, rest = T - (given.count(k) ? given[k] : 0) - (keptDue.count(k) ? keptDue[k] : 0);
        if (rest < 0) { lastError_ = receiptWhy; return fail(); }
        char pct[32]; std::snprintf(pct, sizeof(pct), "%.1f", 100.0 * (double)T / (double)total);
        const std::string text = "Κοινόχρηστο: Έξοδα " + b.ym + " · μερίδιο " + FormatMoney(FromCents(T)) + " από " + FormatMoney(FromCents(total)) + " (" + pct + "%)";
        int cid = -1;
        for (auto& c : now[k]) {
            if (c.id <= 0 || kept.count(c.id)) continue;
            const bool use = cid < 0 && rest > 0;
            sqlite3_stmt* st = nullptr;
            sqlite3_prepare_v2(db, use ? "UPDATE charges SET amount_due = ?2, notes = ?3 WHERE id = ?1" : "DELETE FROM charges WHERE id = ?1", -1, &st, nullptr);
            sqlite3_bind_int(st, 1, c.id);
            if (use) { cid = c.id; sqlite3_bind_double(st, 2, FromCents(rest)); sqlite3_bind_text(st, 3, text.c_str(), -1, SQLITE_TRANSIENT); }
            if (!exec(st)) return fail();
        }
        if (cid < 0 && rest > 0) {
            Payment p; p.user_id = k.first; p.apartment_id = k.second; p.service_id = svc; p.amount_due = FromCents(rest); p.status = "pending"; p.direction = "in"; p.notes = text;
            p.year = std::atoi(date.substr(0, 4).c_str()); p.month = std::atoi(date.substr(5, 2).c_str()); p.day = std::atoi(date.substr(8, 2).c_str());
            if ((cid = insertCharge(p, batch)) < 0) return fail();
        }
        if (rest > 0) room[k] = { cid, rest };
    }
    for (auto& [user, parts] : pool) {
        auto lay = [&](Part& p, Room& r) { const long long x = std::min(p.c, r.c); if (x <= 0) return true; p.c -= x; r.c -= x; return allocate(p.pay, r.charge, FromCents(x)); };
        for (auto& p : parts) if (auto it = room.find({ user, p.apt }); it != room.end() && !lay(p, it->second)) return fail();
        for (auto& p : parts) for (auto& [k, r] : room) if (k.first == user && !lay(p, r)) return fail();
        for (auto& p : parts) if (p.c > 0) { lastError_ = receiptWhy; return fail(); }
    }
    // the lines, the shares and the month's total; the payments of a line follow it to its new row
    if (!executeQuery("DELETE FROM monthly_bill_reasons WHERE bill_id = " + std::to_string(billId) + ";") || !insertBillReasons(billId, reasons)) return fail();
    if (!paidLines.empty()) {
        std::vector<int> fresh;
        {   sqlite3_stmt* st = nullptr;
            sqlite3_prepare_v2(db, "SELECT id FROM monthly_bill_reasons WHERE bill_id = ? ORDER BY id", -1, &st, nullptr);
            sqlite3_bind_int(st, 1, billId); while (sqlite3_step(st) == SQLITE_ROW) fresh.push_back(sqlite3_column_int(st, 0)); sqlite3_finalize(st); }
        if (fresh.size() != reasons.size()) { lastError_ = "Οι γραμμές των εξόδων δεν αποθηκεύτηκαν σωστά."; return fail(); }
        std::string cases; for (auto& [from, i] : lineTo) cases += " WHEN " + std::to_string(from) + " THEN " + std::to_string(fresh[i]);
        if (!executeQuery("UPDATE bill_line_pays SET reason_id = CASE reason_id" + cases + " ELSE reason_id END WHERE bill_id = " + std::to_string(billId) + ";")) return fail();
    }
    if (sharesIn.empty()) { if (!executeQuery("DELETE FROM bill_whole_paid WHERE bill_id = " + std::to_string(billId) + ";")) return fail(); }
    else for (auto& [k, t] : target) if (given.count(k) && k.second > 0 && !executeQuery("UPDATE bill_whole_paid SET share = " + std::to_string(t) + " / 100.0 WHERE bill_id = " + std::to_string(billId) +
                                                          " AND user_id = " + std::to_string(k.first) + " AND apartment_id = " + std::to_string(k.second) + ";")) return fail();
    if (!executeQuery("DELETE FROM joint_shares WHERE op_id = " + std::to_string(b.op_id) + ";")) return fail();
    for (auto& sh : shares) {
        if (sh.apartment_id <= 0) continue;                  // the building as one has no joint_shares row
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "INSERT INTO joint_shares (op_id, apartment_id, user_id, amount, included) VALUES (?,?,?,?,1)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, b.op_id); sqlite3_bind_int(st, 2, sh.apartment_id); sqlite3_bind_int(st, 3, sh.user_id); sqlite3_bind_double(st, 4, RoundMoney(sh.amount));
        if (!exec(st)) return fail();
    }
    {   sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "UPDATE monthly_bills SET total = ?, note = ?, whole = ? WHERE id = ?", -1, &st, nullptr);
        sqlite3_bind_double(st, 1, FromCents(total)); sqlite3_bind_text(st, 2, note.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 3, sharesIn.empty() ? 1 : 0); sqlite3_bind_int(st, 4, billId);
        if (!exec(st)) return fail();
    }
    if (!executeQuery("UPDATE joint_ops SET total = (SELECT total FROM monthly_bills WHERE id = " + sid + ") WHERE id = " + std::to_string(b.op_id) + ";")) return fail();
    if (!closeBillIfPaid(billId, today)) return fail();       // the last unpaid line was taken out: nothing is left to pay
    return release("mbedit") || fail();
}

std::vector<DataConn::WholeSplit> SqliteConn::getWholeBillPaid(int billId) {
    std::vector<WholeSplit> out; sqlite3_stmt* st = nullptr;
    if (!TableExists(db, "bill_whole_paid")) return out;
    if (sqlite3_prepare_v2(db, "SELECT apartment_id, user_id, share, paid FROM bill_whole_paid WHERE bill_id = ? ORDER BY rowid", -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, billId);
    while (sqlite3_step(st) == SQLITE_ROW) { WholeSplit w; w.apartment_id = sqlite3_column_int(st, 0); w.user_id = sqlite3_column_int(st, 1);
                                             w.share = RoundMoney(sqlite3_column_double(st, 2)); w.paid = RoundMoney(sqlite3_column_double(st, 3)); out.push_back(w); }
    sqlite3_finalize(st); return out;
}
bool SqliteConn::splitWholeBill(int billId, const std::vector<WholeSplit>& parts) {
    auto refuse = [&](const std::string& why) { lastError_ = why; return false; };
    int bid = -1, opId = -1, whole = 0; std::string ym;
    { sqlite3_stmt* st = nullptr; sqlite3_prepare_v2(db, "SELECT building_id, ym, op_id, COALESCE(whole,0) FROM monthly_bills WHERE id = ?", -1, &st, nullptr); sqlite3_bind_int(st, 1, billId);
      if (sqlite3_step(st) == SQLITE_ROW) { bid = sqlite3_column_int(st, 0); ym = ColText(st, 1); opId = sqlite3_column_int(st, 2); whole = sqlite3_column_int(st, 3); } sqlite3_finalize(st); }
    if (bid <= 0) return refuse("Τα έξοδα δεν υπάρχουν.");
    if (!whole) return refuse("Αυτά τα έξοδα είναι ήδη μοιρασμένα στα διαμερίσματα.");
    const int wholeUser = buildingClientId(bid);
    int batch = -1, svc = -1; std::string date;
    { sqlite3_stmt* st = nullptr; sqlite3_prepare_v2(db, "SELECT batch_id, source_id, op_date FROM joint_ops WHERE id = ?", -1, &st, nullptr); sqlite3_bind_int(st, 1, opId);
      if (sqlite3_step(st) == SQLITE_ROW) { batch = sqlite3_column_int(st, 0); svc = sqlite3_column_int(st, 1); date = ColText(st, 2); } sqlite3_finalize(st); }
    if (batch <= 0 || svc <= 0 || wholeUser <= 0) return refuse("Δεν βρέθηκαν οι χρεώσεις του μήνα.");
    // the building's charges now: what it was charged and what it collected
    struct Ch { int id; long long due, paid; };
    std::vector<Ch> mine; long long D = 0, P = 0;
    { sqlite3_stmt* st = nullptr;
      sqlite3_prepare_v2(db, "SELECT id, CAST(ROUND(amount_due*100) AS INTEGER), CAST(ROUND(amount_paid*100) AS INTEGER) FROM charges WHERE batch_id = ? AND user_id = ? AND direction = 'in' ORDER BY id", -1, &st, nullptr);
      sqlite3_bind_int(st, 1, batch); sqlite3_bind_int(st, 2, wholeUser);
      while (sqlite3_step(st) == SQLITE_ROW) { mine.push_back({ sqlite3_column_int(st, 0), sqlite3_column_int64(st, 1), sqlite3_column_int64(st, 2) }); D += mine.back().due; P += mine.back().paid; }
      sqlite3_finalize(st); }
    if (parts.empty()) return refuse("Χρειάζεται τουλάχιστον ένα διαμέρισμα.");
    long long sumShare = 0, sumPaid = 0; std::set<std::pair<int,int>> seen;
    for (auto& w : parts) {
        if (w.apartment_id <= 0 || w.user_id <= 0) return refuse("Κάθε μερίδιο χρειάζεται διαμέρισμα και ένοικο.");
        if (!seen.insert({ w.apartment_id, w.user_id }).second) return refuse("Το ίδιο διαμέρισμα εμφανίζεται δύο φορές.");
        if (ToCents(w.share) < 0 || ToCents(w.paid) < 0) return refuse("Τα ποσά δεν μπορούν να είναι αρνητικά.");
        if (ToCents(w.paid) > ToCents(w.share)) return refuse("Ένα διαμέρισμα δεν μπορεί να έχει πληρώσει περισσότερα από το μερίδιό του.");
        sumShare += ToCents(w.share); sumPaid += ToCents(w.paid);
    }
    if (sumShare != D) return refuse("Τα μερίδια κάνουν " + FormatMoney(FromCents(sumShare)) + " €, τα έξοδα " + FormatMoney(FromCents(D)) + " €: πρέπει να είναι ίσα.");
    if (sumPaid != P) return refuse("Όσα πλήρωσαν τα διαμερίσματα κάνουν " + FormatMoney(FromCents(sumPaid)) + " €, εισπράχθηκαν " + FormatMoney(FromCents(P)) + " €: πρέπει να είναι ίσα.");
    if (!savepoint("wsplit")) return false;
    auto fail = [&]() { const std::string why = lastError_; rollbackTo("wsplit"); lastError_ = why; return false; };
    // the building keeps only what it collected (it stays paid, its receipts as they are); what it still owed goes to the apartments
    for (auto& c : mine) {
        if (c.due == c.paid) continue;
        sqlite3_stmt* st = nullptr;
        if (c.paid == 0) sqlite3_prepare_v2(db, "DELETE FROM charges WHERE id = ?1", -1, &st, nullptr);
        else { sqlite3_prepare_v2(db, "UPDATE charges SET amount_due = ?2 WHERE id = ?1", -1, &st, nullptr); sqlite3_bind_double(st, 2, FromCents(c.paid)); }
        sqlite3_bind_int(st, 1, c.id);
        const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (!ok) return fail();
    }
    for (auto& w : parts) {
        const long long owe = ToCents(w.share) - ToCents(w.paid);
        if (owe > 0) {
            Payment p; p.user_id = w.user_id; p.apartment_id = w.apartment_id; p.service_id = svc; p.amount_due = FromCents(owe); p.status = "pending"; p.direction = "in";
            p.notes = "Έξοδα " + ym + " (ανάλυση από την πολυκατοικία)";
            p.year = std::atoi(date.substr(0, 4).c_str()); p.month = std::atoi(date.substr(5, 2).c_str()); p.day = std::atoi(date.substr(8, 2).c_str());
            if (insertCharge(p, batch) < 0) return fail();
        }
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "INSERT INTO joint_shares (op_id, apartment_id, user_id, amount, included) VALUES (?,?,?,?,1)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, opId); sqlite3_bind_int(st, 2, w.apartment_id); sqlite3_bind_int(st, 3, w.user_id); sqlite3_bind_double(st, 4, RoundMoney(w.share));
        bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (!ok) return fail();
        sqlite3_prepare_v2(db, "INSERT INTO bill_whole_paid (bill_id, apartment_id, user_id, share, paid) VALUES (?,?,?,?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, billId); sqlite3_bind_int(st, 2, w.apartment_id); sqlite3_bind_int(st, 3, w.user_id);
        sqlite3_bind_double(st, 4, RoundMoney(w.share)); sqlite3_bind_double(st, 5, RoundMoney(w.paid));
        ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (!ok) return fail();
    }
    if (!executeQuery("UPDATE monthly_bills SET whole = 0 WHERE id = " + std::to_string(billId) + ";")) return fail();
    return release("wsplit");
}
double SqliteConn::billCollectedUnspent(int billId) {
    sqlite3_stmt* st = nullptr; long long c = 0;
    if (sqlite3_prepare_v2(db,
        "SELECT COALESCE((SELECT SUM(CASE c.direction WHEN 'in' THEN 1 ELSE -1 END * CAST(ROUND(c.amount_paid*100) AS INTEGER)) FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE o.id = b.op_id),0) "
        " - COALESCE((SELECT SUM(CAST(ROUND(lp.amount*100) AS INTEGER) - CAST(ROUND(lp.from_fund*100) AS INTEGER)) FROM bill_line_pays lp WHERE lp.bill_id = b.id),0) "
        "FROM monthly_bills b WHERE b.id = ?", -1, &st, nullptr) == SQLITE_OK) { sqlite3_bind_int(st, 1, billId); if (sqlite3_step(st) == SQLITE_ROW) c = sqlite3_column_int64(st, 0); }
    sqlite3_finalize(st);
    return FromCents(std::max(0LL, c));
}

bool SqliteConn::payBillLines(int billId, const std::vector<int>& reasonIds, const std::string& date) {
    std::vector<std::pair<int, double>> a;
    for (auto& r : getBillReasons(billId)) if (!r.paid && std::find(reasonIds.begin(), reasonIds.end(), r.id) != reasonIds.end()) a.push_back({ r.id, FromCents(ToCents(r.amount) - ToCents(r.paid_amt)) });
    if (a.empty()) { lastError_ = "Διαλέξτε τουλάχιστον μία απλήρωτη γραμμή."; return false; }
    return payBillAmounts(billId, a, date);
}
// Every line paid: the month is resolved. What the Αποθεματικό gave beyond what is still missing goes back to it.
bool SqliteConn::closeBillIfPaid(int billId, const std::string& date) {
    MonthlyBill b; long long ffAll = 0;
    { sqlite3_stmt* st = nullptr; int bid = -1; std::string ym;
      sqlite3_prepare_v2(db, "SELECT building_id, ym FROM monthly_bills WHERE id = ?", -1, &st, nullptr); sqlite3_bind_int(st, 1, billId);
      if (sqlite3_step(st) == SQLITE_ROW) { bid = sqlite3_column_int(st, 0); ym = ColText(st, 1); } sqlite3_finalize(st);
      for (auto& x : getMonthlyBills(bid, ym)) if (x.id == billId) b = x; }
    if (b.id <= 0) return false;
    bool all = true, any = false;
    for (auto& r : getBillReasons(billId)) { all &= r.paid || ToCents(r.amount) == 0; any |= r.paid; }
    if (!all || !any) return true;
    ffAll = ToCents(b.from_fund);
    const long long missing = std::max(0LL, ToCents(b.total) - ToCents(b.collected));
    if (ffAll > missing && fundAdjust(b.building_id, FromCents(ffAll - missing), date, "Επιστροφή στο αποθεματικό: εισπράξεις " + b.ym + " μετά την κάλυψη", false) <= 0) return false;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "UPDATE monthly_bills SET status = 'resolved', resolved_date = ?, covered = ? WHERE id = ?", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, date.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_double(st, 2, FromCents(std::min(ffAll, missing))); sqlite3_bind_int(st, 3, billId);
    const int rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return false; }
    return true;
}

bool SqliteConn::payBillAmounts(int billId, const std::vector<std::pair<int, double>>& amounts, const std::string& date) {
    MonthlyBill b; bool found = false;
    { sqlite3_stmt* st = nullptr; sqlite3_prepare_v2(db, "SELECT building_id, ym FROM monthly_bills WHERE id = ?", -1, &st, nullptr); sqlite3_bind_int(st, 1, billId);
      if (sqlite3_step(st) == SQLITE_ROW) { b.building_id = sqlite3_column_int(st, 0); b.ym = ColText(st, 1); found = true; } sqlite3_finalize(st); }
    if (!found) { lastError_ = "Τα έξοδα δεν υπάρχουν."; return false; }
    found = false;
    for (auto& x : getMonthlyBills(b.building_id, b.ym)) if (x.id == billId) { b = x; found = true; }
    if (!found) return false;
    if (b.status == "resolved") { lastError_ = "Τα έξοδα έχουν ήδη πληρωθεί."; return false; }
    const auto reasons = getBillReasons(billId);
    // each line: what is paid now (at most what is left of it; the rest stays owed)
    struct Pick { const BillReason* r; long long amt; };
    std::vector<Pick> pick; long long want = 0;
    for (auto& [rid, amt] : amounts) for (auto& r : reasons) if (r.id == rid && !r.paid) {
        const long long left = ToCents(r.amount) - ToCents(r.paid_amt), a = std::min(ToCents(amt), left);
        if (a > 0) { pick.push_back({ &r, a }); want += a; }
    }
    if (!pick.empty()) for (auto& r : reasons) if (!r.paid && ToCents(r.amount) == 0 && std::none_of(pick.begin(), pick.end(), [&](const Pick& x) { return x.r == &r; })) pick.push_back({ &r, 0 });   // a 0 € line goes with any payment
    if (pick.empty()) { lastError_ = "Διαλέξτε τουλάχιστον μία απλήρωτη γραμμή και ένα ποσό."; return false; }
    // first what the residents paid for this month (and no line used yet), then the Αποθεματικό
    const long long pot = ToCents(billCollectedUnspent(billId));
    const long long fromPot = std::min(want, pot), fromFund = want - fromPot;
    if (fromFund > 0 && fromFund > ToCents(getFundBalance(b.building_id))) {
        lastError_ = "Το αποθεματικό δεν φτάνει: χρειάζονται " + FormatMoney(FromCents(fromFund)) + " € και υπάρχουν " + FormatMoney(getFundBalance(b.building_id)) + " €."; return false; }
    if (!savepoint("mpay")) return false;
    auto fail = [&] { const std::string why = lastError_; rollbackTo("mpay"); lastError_ = why; return false; };
    std::string what;
    for (auto& x : pick) if (x.amt > 0) what += (what.empty() ? "" : ", ") + x.r->reason + (x.amt < ToCents(x.r->amount) - ToCents(x.r->paid_amt) || ToCents(x.r->paid_amt) > 0 ? " (μέρος " + FormatMoney(FromCents(x.amt)) + " €)" : std::string());
    if (fromFund > 0 && fundExpense(b.building_id, FromCents(fromFund), date, "Κάλυψη κόστους " + b.ym + ": " + what + " (" + FormatMoney(FromCents(want)) + " €, από εισπράξεις " +
                                    FormatMoney(FromCents(fromPot)) + " €)", -1, "") <= 0) return fail();
    long long fundLeft = fromFund;
    for (int i = (int)pick.size() - 1; i >= 0; i--) {         // the Αποθεματικό part on the last lines
        const long long ff = std::min(fundLeft, pick[i].amt); fundLeft -= ff;
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "INSERT INTO bill_line_pays (bill_id, reason_id, pay_date, amount, from_fund) VALUES (?,?,?,?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, billId); sqlite3_bind_int(st, 2, pick[i].r->id); sqlite3_bind_text(st, 3, date.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_double(st, 4, FromCents(pick[i].amt)); sqlite3_bind_double(st, 5, FromCents(ff));
        const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (!ok) return fail();
    }
    // every line paid: the month is resolved. What the Αποθεματικό gave beyond what is still missing goes back to it
    // (residents paid after it covered a line); what residents still owe returns to it as they pay, as before.
    if (!closeBillIfPaid(billId, date)) return fail();
    return release("mpay");
}

bool SqliteConn::resolveMonthlyBill(int billId, const std::string& date) {
    std::vector<int> ids; for (auto& r : getBillReasons(billId)) if (!r.paid) ids.push_back(r.id);
    if (ids.empty()) { lastError_ = "Τα έξοδα έχουν ήδη πληρωθεί."; return false; }
    return payBillLines(billId, ids, date);
}

static std::string IdList(const std::vector<int>& ids) { std::string r; for (int i : ids) { if (!r.empty()) r += ","; r += std::to_string(i); } return r.empty() ? "-1" : r; }
std::vector<DataConn::AptCharge> SqliteConn::apartmentCharges(const std::vector<int>& userIds) {
    std::vector<AptCharge> out; sqlite3_stmt* st = nullptr;
    const std::string sql =
        "SELECT c.id, c.user_id, o.id, COALESCE(mb.id,-1), COALESCE(o.building_id,-1), o.kind, COALESCE(mb.ym, substr(o.op_date,1,7)), COALESCE(mb.status,''), "
        "  CASE WHEN o.kind = 'monthly' THEN 'Κοινόχρηστα (μερίδιο)' ELSE COALESCE(NULLIF(TRIM(c.notes),''), sv.label, o.label) END, c.charge_date, c.amount_due + COALESCE(w.paid,0), c.amount_paid + COALESCE(w.paid,0), c.balance "
        "FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id LEFT JOIN monthly_bills mb ON mb.op_id = o.id LEFT JOIN services sv ON sv.id = c.service_id "
        // a month analysed later: the charge is only what was left; the share and what was already given through the building count too (once)
        "LEFT JOIN bill_whole_paid w ON w.bill_id = mb.id AND w.user_id = c.user_id AND w.apartment_id = c.apartment_id "
        "  AND c.id = (SELECT MIN(c2.id) FROM charges c2 WHERE c2.batch_id = c.batch_id AND c2.user_id = c.user_id AND c2.apartment_id = c.apartment_id AND c2.direction = 'in') "
        "WHERE c.direction = 'in' AND c.user_id IN (" + IdList(userIds) + ") "
        "UNION ALL "                    // a share that was already paid in full when the month was analysed: it has no charge of its own
        "SELECT -1, w.user_id, o.id, mb.id, mb.building_id, o.kind, mb.ym, mb.status, 'Κοινόχρηστα (μερίδιο)', o.op_date, w.share, w.paid, 0 "
        "FROM bill_whole_paid w JOIN monthly_bills mb ON mb.id = w.bill_id JOIN joint_ops o ON o.id = mb.op_id "
        "WHERE w.user_id IN (" + IdList(userIds) + ") AND NOT EXISTS (SELECT 1 FROM charges c WHERE c.batch_id = o.batch_id AND c.user_id = w.user_id AND c.apartment_id = w.apartment_id AND c.direction = 'in') "
        "ORDER BY 10 DESC, 1 DESC";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    auto T = [&](int i) { const unsigned char* t = sqlite3_column_text(st, i); return t ? std::string((const char*)t) : std::string(); };
    while (sqlite3_step(st) == SQLITE_ROW) {
        AptCharge a; a.charge_id = sqlite3_column_int(st, 0); a.user_id = sqlite3_column_int(st, 1); a.op_id = sqlite3_column_int(st, 2); a.bill_id = sqlite3_column_int(st, 3);
        a.building_id = sqlite3_column_int(st, 4); a.kind = T(5); a.ym = T(6); a.status = T(7); a.label = T(8); a.date = T(9);
        a.due = RoundMoney(sqlite3_column_double(st, 10)); a.paid = RoundMoney(sqlite3_column_double(st, 11)); a.balance = RoundMoney(sqlite3_column_double(st, 12));
        out.push_back(a);
    }
    sqlite3_finalize(st);
    return out;
}
static const char* kViaBuilding =       // the payments on the building's own charges of the month q
    "FROM allocations a JOIN payments m ON m.id = a.payment_id JOIN charges c ON c.id = a.charge_id JOIN users bu ON bu.id = c.user_id "
    "WHERE c.batch_id = q.batch AND c.direction = 'in' AND bu.client_building_id = q.bld AND COALESCE(c.apartment_id,-1) <= 0";
std::vector<DataConn::AptMove> SqliteConn::apartmentMoves(const std::vector<int>& userIds) {
    std::vector<AptMove> out; sqlite3_stmt* st = nullptr;
    const std::string sql =
        "SELECT m.id, c.id, COALESCE(mb.id,-1), COALESCE(o.building_id,-1), o.id, COALESCE(m.receipt_id,-1), m.pay_date, o.kind, COALESCE(mb.ym, substr(o.op_date,1,7)), COALESCE(mb.status,''), "
        "  CASE WHEN o.kind = 'monthly' THEN 'Κοινόχρηστα (μερίδιο)' ELSE COALESCE(NULLIF(TRIM(c.notes),''), sv.label, o.label) END, COALESCE(m.method,''), a.amount, c.amount_due + COALESCE(w.paid,0), "
        "  c.amount_due - COALESCE((SELECT SUM(a2.amount) FROM allocations a2 JOIN payments m2 ON m2.id = a2.payment_id WHERE a2.charge_id = c.id "
        "       AND (m2.pay_date < m.pay_date OR (m2.pay_date = m.pay_date AND a2.id < a.id))), 0), "
        "  EXISTS (SELECT 1 FROM fund_moves f WHERE f.allocation_id = a.id) "
        "FROM allocations a JOIN payments m ON m.id = a.payment_id JOIN charges c ON c.id = a.charge_id JOIN joint_ops o ON o.batch_id = c.batch_id "
        "LEFT JOIN monthly_bills mb ON mb.op_id = o.id LEFT JOIN services sv ON sv.id = c.service_id "
        "LEFT JOIN bill_whole_paid w ON w.bill_id = mb.id AND w.user_id = c.user_id AND w.apartment_id = c.apartment_id "
        "WHERE c.direction = 'in' AND c.user_id IN (" + IdList(userIds) + ") "
        "UNION ALL "                    // what it had given through the building before the month was analysed: on the day the building last paid
        "SELECT -1, -1, q.bill, q.bld, q.op, -1, COALESCE((SELECT MAX(m.pay_date) " + std::string(kViaBuilding) + "), q.made), q.kind, q.ym, q.status, "
        "  'Κοινόχρηστα (μέσω πολυκατοικίας)', '', q.paid, q.share, q.share, EXISTS (SELECT 1 " + kViaBuilding + " AND EXISTS (SELECT 1 FROM fund_moves f WHERE f.allocation_id = a.id)) "
        "FROM (SELECT mb.id AS bill, mb.building_id AS bld, o.id AS op, o.batch_id AS batch, o.kind AS kind, mb.ym AS ym, mb.status AS status, w.paid AS paid, w.share AS share, substr(w.created_at,1,10) AS made "
        "      FROM bill_whole_paid w JOIN monthly_bills mb ON mb.id = w.bill_id JOIN joint_ops o ON o.id = mb.op_id WHERE w.paid > 0.005 AND w.user_id IN (" + IdList(userIds) + ")) q "
        "ORDER BY 7 DESC, 1 DESC";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    auto T = [&](int i) { const unsigned char* t = sqlite3_column_text(st, i); return t ? std::string((const char*)t) : std::string(); };
    while (sqlite3_step(st) == SQLITE_ROW) {
        AptMove a; a.payment_id = sqlite3_column_int(st, 0); a.charge_id = sqlite3_column_int(st, 1); a.bill_id = sqlite3_column_int(st, 2); a.building_id = sqlite3_column_int(st, 3);
        a.op_id = sqlite3_column_int(st, 4); a.receipt_id = sqlite3_column_int(st, 5); a.date = T(6); a.kind = T(7); a.ym = T(8); a.status = T(9); a.label = T(10); a.method = T(11);
        a.paid = RoundMoney(sqlite3_column_double(st, 12)); a.due = RoundMoney(sqlite3_column_double(st, 13)); a.before = RoundMoney(sqlite3_column_double(st, 14));
        a.toFund = sqlite3_column_int(st, 15) != 0;
        out.push_back(a);
    }
    sqlite3_finalize(st);
    return out;
}

std::vector<DataConn::ResidentOwing> SqliteConn::residentOwingsByMonth() {
    std::vector<ResidentOwing> out; sqlite3_stmt* st = nullptr;
    const char* sql =
        "SELECT o.building_id, c.user_id, COALESCE(b.address,''), COALESCE(mb.ym, substr(o.op_date,1,7)) AS ym, "
        "  COALESCE((SELECT r.full_name FROM residents r WHERE r.user_id = c.user_id ORDER BY r.start_date DESC LIMIT 1), u.full_name, ''), COALESCE(a.label,''), "
        "  CASE WHEN o.kind = 'fee' THEN 'us' WHEN mb.status = 'open' THEN 'cost' WHEN mb.status = 'resolved' THEN 'deposit' ELSE 'fund' END AS dest, "
        "  SUM(CAST(ROUND(c.balance*100) AS INTEGER)) "
        "FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id LEFT JOIN monthly_bills mb ON mb.op_id = o.id LEFT JOIN buildings b ON b.id = o.building_id "
        "LEFT JOIN users u ON u.id = c.user_id LEFT JOIN apartments a ON a.id = c.apartment_id "
        "WHERE c.direction = 'in' AND c.status != 'future' AND c.balance > 0.005 AND o.kind <> 'fee' AND o.building_id IN (SELECT building_id FROM managed_buildings WHERE active = 1) "
        "GROUP BY o.building_id, ym, c.user_id, c.apartment_id, dest ORDER BY ym, b.address, a.label";
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    while (sqlite3_step(st) == SQLITE_ROW) {
        ResidentOwing r; r.building_id = sqlite3_column_int(st, 0); r.user_id = sqlite3_column_int(st, 1); r.building = ColText(st, 2); r.ym = ColText(st, 3);
        r.name = ColText(st, 4); r.apartment = ColText(st, 5); r.to = ColText(st, 6); r.owed = FromCents(sqlite3_column_int64(st, 7));
        out.push_back(r);
    }
    sqlite3_finalize(st);
    return out;
}

// What we offered this building: anything it still owes, and anything charged or paid in the last 30 days.
std::vector<DataConn::BillSuggestion> SqliteConn::billSuggestions(int buildingId) {
    std::vector<BillSuggestion> out; sqlite3_stmt* st = nullptr;
    const char* sql =
        "SELECT c.id, COALESCE(s.label,''), c.charge_date, CAST(ROUND(c.amount_due*100) AS INTEGER), CAST(ROUND(c.balance*100) AS INTEGER), c.contract_id IS NOT NULL "
        "FROM charges c JOIN users u ON u.id = c.user_id LEFT JOIN services s ON s.id = c.service_id "
        "WHERE u.client_building_id = ?1 AND c.direction = 'in' AND c.status != 'future' AND (c.balance > 0.005 OR c.charge_date >= date('now','localtime','-30 day') "
        "   OR EXISTS (SELECT 1 FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = c.id AND m.pay_date >= date('now','localtime','-30 day'))) "
        "ORDER BY c.balance > 0.005 DESC, c.charge_date DESC, c.id DESC";
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, buildingId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        BillSuggestion b; b.charge_id = sqlite3_column_int(st, 0); b.label = ColText(st, 1); b.date = ColText(st, 2);
        b.due = FromCents(sqlite3_column_int64(st, 3)); b.owed = FromCents(sqlite3_column_int64(st, 4)); b.contract = sqlite3_column_int(st, 5) != 0;
        out.push_back(b);
    }
    sqlite3_finalize(st);
    return out;
}

double SqliteConn::getDepositMin(int buildingId) {
    double v = 0; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT min_amount FROM deposit_limits WHERE building_id = ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, buildingId);
    if (sqlite3_step(st) == SQLITE_ROW) v = RoundMoney(sqlite3_column_double(st, 0));
    sqlite3_finalize(st);
    return v;
}
bool SqliteConn::setDepositMin(int buildingId, double amount) {
    if (ToCents(amount) < 0) { lastError_ = "Το όριο δεν μπορεί να είναι αρνητικό."; return false; }
    if (getBuildingById(buildingId).id < 0) { lastError_ = "Η πολυκατοικία δεν υπάρχει."; return false; }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO deposit_limits (building_id, min_amount) VALUES (?1, ?2) ON CONFLICT(building_id) DO UPDATE SET min_amount = ?2", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_double(st, 2, RoundMoney(amount));
    const int rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return false; }
    return true;
}

// --- ΣΥΝΕΡΓΑΤΕΣ ΠΟΛΥΚΑΤΟΙΚΙΑΣ & ΣΥΝΤΟΜΕΥΣΕΙΣ ΕΞΟΔΩΝ ------------------------------------------------------------------
// What a building partner is owed / was paid comes from the monthly cost lines that name him: a line of an open cost is owed,
// a line of a paid cost was paid on the day the cost was paid.
static const char* kBuildingPartnerSelect =
    "SELECT p.id, p.building_id, COALESCE(p.source_partner_id,-1), p.active, p.name, COALESCE(p.trade,''), COALESCE(p.address,''), COALESCE(p.phone,''), "
    "  COALESCE(p.email,''), COALESCE(p.afm,''), COALESCE(p.iban,''), COALESCE(p.notes,''), COALESCE(b.address,''), COALESCE(datetime(p.created_at,'localtime'),''), "
    "  (SELECT COUNT(*) FROM monthly_bill_reasons r WHERE r.partner_id = p.id), "
    "  COALESCE((SELECT SUM(MAX(0, CAST(ROUND(r.amount*100) AS INTEGER) - COALESCE((SELECT SUM(CAST(ROUND(lp.amount*100) AS INTEGER)) FROM bill_line_pays lp WHERE lp.reason_id = r.id),0))) FROM monthly_bill_reasons r JOIN monthly_bills mb ON mb.id = r.bill_id WHERE r.partner_id = p.id),0), "
    "  COALESCE((SELECT SUM(MIN(CAST(ROUND(r.amount*100) AS INTEGER), COALESCE((SELECT SUM(CAST(ROUND(lp.amount*100) AS INTEGER)) FROM bill_line_pays lp WHERE lp.reason_id = r.id),0))) FROM monthly_bill_reasons r JOIN monthly_bills mb ON mb.id = r.bill_id WHERE r.partner_id = p.id),0), "
    "  COALESCE((SELECT MAX(lp.pay_date) FROM monthly_bill_reasons r JOIN bill_line_pays lp ON lp.reason_id = r.id WHERE r.partner_id = p.id),''), "
    "  COALESCE(p.extra_json,'') "
    "FROM building_partners p LEFT JOIN buildings b ON b.id = p.building_id ";
static DataConn::BuildingPartner ReadBuildingPartner(sqlite3_stmt* st) {
    DataConn::BuildingPartner p;
    p.id = sqlite3_column_int(st, 0); p.building_id = sqlite3_column_int(st, 1); p.source_partner_id = sqlite3_column_int(st, 2); p.active = sqlite3_column_int(st, 3) != 0;
    p.name = ColText(st, 4); p.trade = ColText(st, 5); p.address = ColText(st, 6); p.phone = ColText(st, 7); p.email = ColText(st, 8); p.afm = ColText(st, 9);
    p.iban = ColText(st, 10); p.notes = ColText(st, 11); p.building = ColText(st, 12); p.created_at = ColText(st, 13); p.lines = sqlite3_column_int(st, 14);
    p.owed = FromCents(sqlite3_column_int64(st, 15)); p.paid = FromCents(sqlite3_column_int64(st, 16)); p.last_paid = ColText(st, 17);
    p.extra_json = ColText(st, 18);
    return p;
}
std::vector<DataConn::BuildingPartner> SqliteConn::getBuildingPartners(int buildingId, bool withInactive) {
    std::vector<BuildingPartner> out; sqlite3_stmt* st = nullptr;
    const std::string sql = std::string(kBuildingPartnerSelect) + "WHERE (?1 < 0 OR p.building_id = ?1) AND (?2 = 1 OR p.active = 1) ORDER BY b.address, fold(p.name), p.id";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_int(st, 2, withInactive ? 1 : 0);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadBuildingPartner(st));
    sqlite3_finalize(st);
    return out;
}
DataConn::BuildingPartner SqliteConn::getBuildingPartner(int id) {
    BuildingPartner p; sqlite3_stmt* st = nullptr;
    const std::string sql = std::string(kBuildingPartnerSelect) + "WHERE p.id = ?1";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return p; }
    sqlite3_bind_int(st, 1, id);
    if (sqlite3_step(st) == SQLITE_ROW) p = ReadBuildingPartner(st);
    sqlite3_finalize(st);
    return p;
}
int SqliteConn::saveBuildingPartner(const BuildingPartner& p) {
    auto blank = [](const std::string& x) { return x.find_first_not_of(" \t") == std::string::npos; };
    if (blank(p.name)) { lastError_ = "Ο συνεργάτης χρειάζεται όνομα."; return -1; }
    int building = p.building_id;
    if (p.id > 0) { BuildingPartner old = getBuildingPartner(p.id); if (old.id < 0) { lastError_ = "Ο συνεργάτης δεν υπάρχει."; return -1; } building = old.building_id; }   // never moves to another building
    if (getBuildingById(building).id < 0) { lastError_ = "Η πολυκατοικία δεν υπάρχει."; return -1; }
    const std::string& iban = p.iban;            // kept as typed: only the name is required, nothing is checked
    sqlite3_stmt* st = nullptr;
    auto opt = [&](int k, const std::string& x) { if (x.empty()) sqlite3_bind_null(st, k); else sqlite3_bind_text(st, k, x.c_str(), -1, SQLITE_TRANSIENT); };
    if (p.id > 0) sqlite3_prepare_v2(db, "UPDATE building_partners SET name=?1, trade=?2, address=?3, phone=?4, email=?5, afm=?6, iban=?7, notes=?8, active=?9, extra_json=?12 WHERE id=?10", -1, &st, nullptr);
    else sqlite3_prepare_v2(db, "INSERT INTO building_partners (name, trade, address, phone, email, afm, iban, notes, active, building_id, source_partner_id, extra_json) VALUES (?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12)", -1, &st, nullptr);
    if (!st) { lastError_ = sqlite3_errmsg(db); return -1; }
    sqlite3_bind_text(st, 1, p.name.c_str(), -1, SQLITE_TRANSIENT);
    opt(2, p.trade); opt(3, p.address); opt(4, p.phone); opt(5, p.email); opt(6, p.afm); opt(7, iban); opt(8, p.notes); opt(12, p.extra_json);
    sqlite3_bind_int(st, 9, p.active ? 1 : 0);
    if (p.id > 0) sqlite3_bind_int(st, 10, p.id);
    else { sqlite3_bind_int(st, 10, building); if (p.source_partner_id > 0) sqlite3_bind_int(st, 11, p.source_partner_id); else sqlite3_bind_null(st, 11); }
    const int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return -1;
    return p.id > 0 ? p.id : (int)sqlite3_last_insert_rowid(db);
}
bool SqliteConn::removeBuildingPartner(int id) {
    BuildingPartner p = getBuildingPartner(id);
    if (p.id < 0) { lastError_ = "Ο συνεργάτης δεν υπάρχει."; return false; }
    if (ToCents(p.owed) > 0) { lastError_ = "Ο συνεργάτης έχει να πάρει " + FormatMoney(p.owed) + " € από κόστος που δεν πληρώθηκε ακόμα."; return false; }
    if (!savepoint("bpremove")) return false;
    const bool ok = executeQuery("UPDATE building_partners SET active = 0 WHERE id = " + std::to_string(id) + ";") &&
                    executeQuery("UPDATE building_expense_shortcuts SET partner_id = NULL WHERE partner_id = " + std::to_string(id) + ";");
    if (!ok) { std::string why = lastError_; rollbackTo("bpremove"); lastError_ = why; return false; }
    return release("bpremove");
}
std::vector<DataConn::BuildingPartnerLine> SqliteConn::getBuildingPartnerLines(int buildingId, int partnerId, int state) {
    std::vector<BuildingPartnerLine> out; sqlite3_stmt* st = nullptr;
    const char* sql =
        "SELECT r.id, mb.id, mb.building_id, r.partner_id, mb.ym, COALESCE(b.address,''), COALESCE(p.name,''), r.reason, CASE WHEN lp.ps IS NOT NULL AND lp.ps >= CAST(ROUND(r.amount*100) AS INTEGER) THEN 'resolved' ELSE 'open' END, COALESCE(lp.pd,''), "
        "  COALESCE(datetime(mb.created_at,'localtime'),''), CAST(ROUND(r.amount*100) AS INTEGER), MIN(COALESCE(lp.ps,0), CAST(ROUND(r.amount*100) AS INTEGER)) "
        "FROM monthly_bill_reasons r JOIN monthly_bills mb ON mb.id = r.bill_id JOIN building_partners p ON p.id = r.partner_id LEFT JOIN buildings b ON b.id = mb.building_id "
        "LEFT JOIN (SELECT reason_id, SUM(CAST(ROUND(amount*100) AS INTEGER)) ps, MAX(pay_date) pd FROM bill_line_pays GROUP BY reason_id) lp ON lp.reason_id = r.id "
        "WHERE r.partner_id IS NOT NULL AND (?1 < 0 OR mb.building_id = ?1) AND (?2 < 0 OR r.partner_id = ?2) "
        "  AND (?3 = 0 OR (?3 = 1 AND COALESCE(lp.ps,0) < CAST(ROUND(r.amount*100) AS INTEGER)) OR (?3 = 2 AND COALESCE(lp.ps,0) >= CAST(ROUND(r.amount*100) AS INTEGER))) "
        "ORDER BY mb.ym DESC, mb.id DESC, r.id";
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_int(st, 2, partnerId); sqlite3_bind_int(st, 3, state);
    while (sqlite3_step(st) == SQLITE_ROW) {
        BuildingPartnerLine l; l.reason_id = sqlite3_column_int(st, 0); l.bill_id = sqlite3_column_int(st, 1); l.building_id = sqlite3_column_int(st, 2); l.partner_id = sqlite3_column_int(st, 3);
        l.ym = ColText(st, 4); l.building = ColText(st, 5); l.partner = ColText(st, 6); l.reason = ColText(st, 7); l.status = ColText(st, 8); l.paid_date = ColText(st, 9);
        l.created_at = ColText(st, 10); l.amount = FromCents(sqlite3_column_int64(st, 11)); l.paid = FromCents(sqlite3_column_int64(st, 12));
        out.push_back(l);
    }
    sqlite3_finalize(st);
    return out;
}
std::vector<DataConn::ExpenseShortcut> SqliteConn::getExpenseShortcuts(int buildingId) {
    std::vector<ExpenseShortcut> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT s.id, s.building_id, COALESCE(s.partner_id,-1), s.sort, s.uses, s.label, COALESCE(p.name,''), COALESCE(s.last_used,''), CAST(ROUND(s.amount*100) AS INTEGER), "
                               "COALESCE(cc.id,-1), COALESCE(cc.label,'') "
                               "FROM building_expense_shortcuts s LEFT JOIN building_partners p ON p.id = s.partner_id AND p.active = 1 LEFT JOIN common_cost_shortcuts cc ON cc.id = s.common_id "
                               "WHERE s.building_id = ? ORDER BY s.sort, s.uses DESC, fold(s.label), s.id", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, buildingId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        ExpenseShortcut x; x.id = sqlite3_column_int(st, 0); x.building_id = sqlite3_column_int(st, 1); x.partner_id = sqlite3_column_int(st, 2); x.sort = sqlite3_column_int(st, 3);
        x.uses = sqlite3_column_int(st, 4); x.label = ColText(st, 5); x.partner = ColText(st, 6); x.last_used = ColText(st, 7); x.amount = FromCents(sqlite3_column_int64(st, 8));
        x.common_id = sqlite3_column_int(st, 9); x.common = ColText(st, 10);
        if (x.partner.empty()) x.partner_id = -1;          // a removed partner: the shortcut stays, without him
        out.push_back(x);
    }
    sqlite3_finalize(st);
    return out;
}
int SqliteConn::saveExpenseShortcut(const ExpenseShortcut& in) {
    if (in.label.find_first_not_of(" \t") == std::string::npos) { lastError_ = "Η συντόμευση χρειάζεται αιτία."; return -1; }
    if (ToCents(in.amount) < 0) { lastError_ = "Η προτεινόμενη τιμή δεν μπορεί να είναι αρνητική."; return -1; }
    int building = in.building_id;
    if (in.id > 0) { sqlite3_stmt* q = nullptr; sqlite3_prepare_v2(db, "SELECT building_id FROM building_expense_shortcuts WHERE id = ?", -1, &q, nullptr); sqlite3_bind_int(q, 1, in.id);
                     building = sqlite3_step(q) == SQLITE_ROW ? sqlite3_column_int(q, 0) : -1; sqlite3_finalize(q);
                     if (building < 0) { lastError_ = "Η συντόμευση δεν υπάρχει."; return -1; } }
    if (getBuildingById(building).id < 0) { lastError_ = "Η πολυκατοικία δεν υπάρχει."; return -1; }
    if (in.partner_id > 0 && getBuildingPartner(in.partner_id).building_id != building) { lastError_ = "Ο συνεργάτης δεν ανήκει σε αυτή την πολυκατοικία."; return -1; }
    sqlite3_stmt* st = nullptr;
    if (in.id > 0) sqlite3_prepare_v2(db, "UPDATE building_expense_shortcuts SET label=?1, amount=?2, partner_id=?3, sort=?4, common_id=?6 WHERE id=?5", -1, &st, nullptr);
    else sqlite3_prepare_v2(db, "INSERT INTO building_expense_shortcuts (label, amount, partner_id, sort, building_id, common_id) VALUES (?1,?2,?3,?4,?5,?6)", -1, &st, nullptr);
    if (!st) { lastError_ = sqlite3_errmsg(db); return -1; }
    sqlite3_bind_text(st, 1, in.label.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_double(st, 2, RoundMoney(in.amount));
    if (in.partner_id > 0) sqlite3_bind_int(st, 3, in.partner_id); else sqlite3_bind_null(st, 3);
    sqlite3_bind_int(st, 4, in.sort); sqlite3_bind_int(st, 5, in.id > 0 ? in.id : building);
    if (in.common_id > 0) sqlite3_bind_int(st, 6, in.common_id); else sqlite3_bind_null(st, 6);
    const int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return -1;
    return in.id > 0 ? in.id : (int)sqlite3_last_insert_rowid(db);
}
std::vector<DataConn::CommonShortcut> SqliteConn::getCommonShortcuts() {
    std::vector<CommonShortcut> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, (std::string("WITH u AS (SELECT r.id AS rid, b.id AS bill_id, b.building_id, b.ym, r.reason, r.amount, r.partner_id, "
    "  COALESCE((SELECT es.common_id FROM building_expense_shortcuts es WHERE es.building_id = b.building_id AND fold(trim(es.label)) = fold(trim(r.reason)) AND es.common_id IS NOT NULL LIMIT 1), "
    "           (SELECT cc.id FROM common_cost_shortcuts cc WHERE cc.active = 1 AND fold(trim(cc.label)) = fold(trim(r.reason)) LIMIT 1)) AS cid "
    "  FROM monthly_bill_reasons r JOIN monthly_bills b ON b.id = r.bill_id) ") +
                               "SELECT c.id, c.sort, c.label, CAST(ROUND(c.amount*100) AS INTEGER), (SELECT COUNT(DISTINCT building_id) FROM building_expense_shortcuts s WHERE s.common_id = c.id), "
                               "(SELECT COUNT(*) FROM u WHERE u.cid = c.id), (SELECT COUNT(DISTINCT building_id) FROM u WHERE u.cid = c.id), "
                               "(SELECT COALESCE(SUM(CAST(ROUND(amount*100) AS INTEGER)), 0) FROM u WHERE u.cid = c.id) "
                               "FROM common_cost_shortcuts c WHERE c.active = 1 ORDER BY c.sort, fold(c.label)").c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    while (sqlite3_step(st) == SQLITE_ROW) { CommonShortcut c; c.id = sqlite3_column_int(st, 0); c.sort = sqlite3_column_int(st, 1); c.label = ColText(st, 2);
        c.amount = FromCents(sqlite3_column_int64(st, 3)); c.buildings = sqlite3_column_int(st, 4); c.uses = sqlite3_column_int(st, 5); c.usedIn = sqlite3_column_int(st, 6);
        c.total = FromCents(sqlite3_column_int64(st, 7)); out.push_back(c); }
    sqlite3_finalize(st); return out;
}
std::vector<DataConn::CommonUse> SqliteConn::getCommonShortcutUses(int id) {
    std::vector<CommonUse> out; sqlite3_stmt* st = nullptr;
    const std::string sql = std::string("WITH u AS (SELECT r.id AS rid, b.id AS bill_id, b.building_id, b.ym, r.reason, r.amount, r.partner_id, "
    "  COALESCE((SELECT es.common_id FROM building_expense_shortcuts es WHERE es.building_id = b.building_id AND fold(trim(es.label)) = fold(trim(r.reason)) AND es.common_id IS NOT NULL LIMIT 1), "
    "           (SELECT cc.id FROM common_cost_shortcuts cc WHERE cc.active = 1 AND fold(trim(cc.label)) = fold(trim(r.reason)) LIMIT 1)) AS cid "
    "  FROM monthly_bill_reasons r JOIN monthly_bills b ON b.id = r.bill_id) ") +
        "SELECT u.bill_id, u.building_id, u.ym, COALESCE(bl.address, ''), u.reason, CAST(ROUND(u.amount*100) AS INTEGER), COALESCE(u.partner_id, -1), COALESCE(bp.name, ''), COALESCE(bp.active, 1) "
        "FROM u LEFT JOIN buildings bl ON bl.id = u.building_id LEFT JOIN building_partners bp ON bp.id = u.partner_id WHERE u.cid = ?1 ORDER BY u.ym DESC, u.rid DESC";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, id);
    while (sqlite3_step(st) == SQLITE_ROW) { CommonUse c; c.bill_id = sqlite3_column_int(st, 0); c.building_id = sqlite3_column_int(st, 1); c.ym = ColText(st, 2); c.building = ColText(st, 3);
        c.reason = ColText(st, 4); c.amount = FromCents(sqlite3_column_int64(st, 5)); c.partner_id = sqlite3_column_int(st, 6); c.partner = ColText(st, 7); c.partnerActive = sqlite3_column_int(st, 8) != 0;
        out.push_back(c); }
    sqlite3_finalize(st); return out;
}
int SqliteConn::saveCommonShortcut(const CommonShortcut& in) {
    const std::string label = in.label.substr(in.label.find_first_not_of(" \t") == std::string::npos ? 0 : in.label.find_first_not_of(" \t"));
    if (label.find_first_not_of(" \t") == std::string::npos) { lastError_ = "Η κοινή συντόμευση χρειάζεται όνομα."; return -1; }
    if (ToCents(in.amount) < 0) { lastError_ = "Η προτεινόμενη τιμή δεν μπορεί να είναι αρνητική."; return -1; }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT id FROM common_cost_shortcuts WHERE active = 1 AND fold(trim(label)) = fold(trim(?1)) AND id != ?2", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, label.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, in.id);
    const bool dup = sqlite3_step(st) == SQLITE_ROW; sqlite3_finalize(st);
    if (dup) { lastError_ = "Υπάρχει ήδη κοινή συντόμευση «" + label + "»."; return -1; }
    if (in.id > 0) sqlite3_prepare_v2(db, "UPDATE common_cost_shortcuts SET label = trim(?1), amount = ?2, sort = ?3 WHERE id = ?4", -1, &st, nullptr);
    else sqlite3_prepare_v2(db, "INSERT INTO common_cost_shortcuts (label, amount, sort) VALUES (trim(?1), ?2, COALESCE((SELECT MAX(sort) + 1 FROM common_cost_shortcuts), 0))", -1, &st, nullptr);
    if (!st) { lastError_ = sqlite3_errmsg(db); return -1; }
    sqlite3_bind_text(st, 1, label.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_double(st, 2, RoundMoney(in.amount));
    if (in.id > 0) { sqlite3_bind_int(st, 3, in.sort); sqlite3_bind_int(st, 4, in.id); }
    const int rc = sqlite3_step(st); if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return -1;
    const int id = in.id > 0 ? in.id : (int)sqlite3_last_insert_rowid(db);
    // every building shortcut of the same name (spelled the same, accents and case aside) now follows it
    if (sqlite3_prepare_v2(db, "UPDATE building_expense_shortcuts SET common_id = ?1 WHERE common_id IS NULL AND fold(trim(label)) = fold(trim(?2))", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, id); sqlite3_bind_text(st, 2, label.c_str(), -1, SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st); }
    return id;
}
std::vector<DataConn::CommonCandidate> SqliteConn::getCommonCandidates() {
    std::vector<CommonCandidate> out; sqlite3_stmt* st = nullptr;
    const char* sql =
        "WITH s AS (SELECT fold(trim(label)) AS k, trim(label) AS label, building_id, amount, id FROM building_expense_shortcuts "
        "           WHERE common_id IS NULL AND fold(trim(label)) NOT IN (SELECT fold(trim(label)) FROM common_cost_shortcuts WHERE active = 1)), "
        "r AS (SELECT fold(trim(r.reason)) AS k, COUNT(*) AS n, SUM(CAST(ROUND(r.amount*100) AS INTEGER)) AS m FROM monthly_bill_reasons r GROUP BY 1) "
        "SELECT (SELECT label FROM s s2 WHERE s2.k = s.k ORDER BY s2.id DESC LIMIT 1), COUNT(DISTINCT s.building_id), COALESCE(r.n, 0), COALESCE(r.m, 0), "
        "  (SELECT CAST(ROUND(amount*100) AS INTEGER) FROM s s2 WHERE s2.k = s.k ORDER BY s2.id DESC LIMIT 1) "
        "FROM s LEFT JOIN r ON r.k = s.k GROUP BY s.k ORDER BY COUNT(DISTINCT s.building_id) DESC, COALESCE(r.n, 0) DESC, s.k";
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    while (sqlite3_step(st) == SQLITE_ROW) { CommonCandidate c; c.label = ColText(st, 0); c.buildings = sqlite3_column_int(st, 1); c.uses = sqlite3_column_int(st, 2);
        c.total = FromCents(sqlite3_column_int64(st, 3)); c.amount = FromCents(sqlite3_column_int64(st, 4)); out.push_back(c); }
    sqlite3_finalize(st); return out;
}
bool SqliteConn::removeCommonShortcut(int id) {         // hidden, not deleted: the buildings' shortcuts that inherited it keep their name
    if (!executeQuery("UPDATE common_cost_shortcuts SET active = 0, label = label || ' #' || id WHERE id = " + std::to_string(id) + " AND active = 1;")) return false;
    if (sqlite3_changes(db) == 0) { lastError_ = "Η κοινή συντόμευση δεν υπάρχει."; return false; }
    executeQuery("UPDATE building_expense_shortcuts SET common_id = NULL WHERE common_id = " + std::to_string(id) + ";");
    return true;
}
bool SqliteConn::removeExpenseShortcut(int id) {
    if (!executeQuery("DELETE FROM building_expense_shortcuts WHERE id = " + std::to_string(id) + ";")) return false;
    if (sqlite3_changes(db) == 0) { lastError_ = "Η συντόμευση δεν υπάρχει."; return false; }
    return true;
}
bool SqliteConn::rememberExpenseShortcuts(int buildingId, const std::vector<BillReason>& reasons) {
    if (getBuildingById(buildingId).id < 0) { lastError_ = "Η πολυκατοικία δεν υπάρχει."; return false; }
    if (!savepoint("shortcuts")) return false;
    for (auto& r : reasons) {
        if (r.reason.find_first_not_of(" \t") == std::string::npos || ToCents(r.amount) <= 0) continue;
        int id = -1; sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT id FROM building_expense_shortcuts WHERE building_id = ? AND fold(trim(label)) = fold(trim(?)) ORDER BY id LIMIT 1", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_text(st, 2, r.reason.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
        const int partner = r.partner_id > 0 && getBuildingPartner(r.partner_id).building_id == buildingId ? r.partner_id : -1;
        if (id > 0) sqlite3_prepare_v2(db, "UPDATE building_expense_shortcuts SET amount = ?1, partner_id = ?2, uses = uses + 1, last_used = date('now','localtime') WHERE id = ?3", -1, &st, nullptr);
        else sqlite3_prepare_v2(db, "INSERT INTO building_expense_shortcuts (amount, partner_id, building_id, label, uses, last_used, sort) "
                                    "VALUES (?1, ?2, ?3, ?4, 1, date('now','localtime'), COALESCE((SELECT MAX(sort) + 1 FROM building_expense_shortcuts WHERE building_id = ?3), 0))", -1, &st, nullptr);
        sqlite3_bind_double(st, 1, RoundMoney(r.amount));
        if (partner > 0) sqlite3_bind_int(st, 2, partner); else sqlite3_bind_null(st, 2);
        sqlite3_bind_int(st, 3, id > 0 ? id : buildingId);
        if (id <= 0) sqlite3_bind_text(st, 4, r.reason.c_str(), -1, SQLITE_TRANSIENT);
        const int rc = sqlite3_step(st); sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); rollbackTo("shortcuts"); return false; }
    }
    return release("shortcuts");
}

std::vector<DataConn::ManageScore> SqliteConn::manageScores(const std::string& fromYm, const std::string& toYm) {
    std::vector<ManageScore> out;
    char thisYm[8]; { const std::time_t t = std::time(nullptr); std::tm tmv{}; localtime_s(&tmv, &t); std::strftime(thisYm, sizeof thisYm, "%Y-%m", &tmv); }
    for (int bid : getManagedBuildings()) {
        ManageScore m; m.building_id = bid; m.address = getBuildingById(bid).address; m.deposit = getFundBalance(bid); m.depositMin = getDepositMin(bid);
        double refillSum = 0; int refillN = 0; long long cost = 0, covered = 0, owedDep = 0, activeOwed = 0, inTime = 0, inTimeDue = 0;
        for (auto& x : getMonthlyBills(bid, "")) {
            if ((!fromYm.empty() && x.ym < fromYm) || (!toYm.empty() && x.ym > toYm)) continue;
            m.bills++; cost += ToCents(x.total);
            if (x.status == "open") {                        // still open: this month's is not late yet
                m.active++; activeOwed += ToCents(x.owed); inTime += ToCents(x.collected); inTimeDue += ToCents(x.collected) + (x.ym < thisYm ? ToCents(x.owed) : 0); continue; }
            inTimeDue += ToCents(x.total); inTime += std::max(0LL, (long long)(ToCents(x.total) - ToCents(x.covered)));
            if (ToCents(x.covered) <= 0) continue;
            m.usedDeposit++; covered += ToCents(x.covered); owedDep += ToCents(x.owed);
            // how long the deposit waited to get it back; still waiting counts as far as today
            sqlite3_stmt* st = nullptr;
            sqlite3_prepare_v2(db, "SELECT julianday(CASE WHEN ?2 > 0 THEN date('now','localtime') ELSE COALESCE((SELECT MAX(p.pay_date) FROM allocations al JOIN payments p ON p.id = al.payment_id "
                                   "JOIN charges c ON c.id = al.charge_id JOIN joint_ops o ON o.batch_id = c.batch_id WHERE o.id = ?1), ?3) END) - julianday(?3)", -1, &st, nullptr);
            sqlite3_bind_int(st, 1, x.op_id); sqlite3_bind_int64(st, 2, ToCents(x.owed)); sqlite3_bind_text(st, 3, x.resolved_date.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(st) == SQLITE_ROW) { refillSum += std::max(0.0, sqlite3_column_double(st, 0)); refillN++; }
            sqlite3_finalize(st);
            if (ToCents(x.owed) <= 0) m.refilled++;
        }
        m.cost = FromCents(cost); m.covered = FromCents(covered); m.owedToDeposit = FromCents(owedDep); m.activeOwed = FromCents(activeOwed); m.inTime = FromCents(inTime); m.inTimeDue = FromCents(inTimeDue);
        if (refillN > 0) m.avgRefillDays = refillSum / refillN;
        {   // money put into the deposit by hand after the first time (residents paying back is not "renewing")
            const char* flt = "building_id = ?1 AND direction = 'in' AND kind IN ('opening','correction') AND allocation_id IS NULL AND payment_id IS NULL AND COALESCE(description,'') NOT LIKE 'Επιστροφή στο αποθεματικό:%'";
            std::string q = std::string("SELECT COALESCE(SUM(CAST(ROUND(amount*100) AS INTEGER)),0) FROM fund_moves WHERE ") + flt + " AND id <> (SELECT MIN(id) FROM fund_moves WHERE " + flt + ")";
            sqlite3_stmt* rs = nullptr;
            if (sqlite3_prepare_v2(db, q.c_str(), -1, &rs, nullptr) == SQLITE_OK) { sqlite3_bind_int(rs, 1, bid); if (sqlite3_step(rs) == SQLITE_ROW) m.renewed = FromCents(sqlite3_column_int64(rs, 0)); }
            sqlite3_finalize(rs);
        }
        // how fast the residents' money came in for these bills, weighted by amount
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT SUM(al.amount * MAX(0, julianday(p.pay_date) - julianday(c.charge_date))), SUM(al.amount) FROM monthly_bills mb JOIN joint_ops o ON o.id = mb.op_id "
                               "JOIN charges c ON c.batch_id = o.batch_id AND c.direction = 'in' JOIN allocations al ON al.charge_id = c.id JOIN payments p ON p.id = al.payment_id "
                               "WHERE mb.building_id = ?1 AND (?2 = '' OR mb.ym >= ?2) AND (?3 = '' OR mb.ym <= ?3)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, bid); sqlite3_bind_text(st, 2, fromYm.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, toYm.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_double(st, 1) > 0.005) m.avgCollectDays = sqlite3_column_double(st, 0) / sqlite3_column_double(st, 1);
        sqlite3_finalize(st);
        out.push_back(m);
    }
    return out;
}

// --- ΣΥΜΒΑΣΕΙΣ ---------------------------------------------------------------------------------------------
// the same day k months later; a day the month does not have becomes its last day
static std::string AddMonthsClamped(const std::string& iso, int k) {
    int y = 0, m = 0, d = 0; std::sscanf(iso.c_str(), "%d-%d-%d", &y, &m, &d);
    int t = y * 12 + (m - 1) + k; y = t / 12; m = t % 12 + 1;
    static const int dm[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int last = dm[m - 1] + ((m == 2 && (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0))) ? 1 : 0);
    char b[16]; std::snprintf(b, sizeof(b), "%04d-%02d-%02d", y, m, std::min(d, last)); return b;
}

std::vector<std::string> SqliteConn::contractDefaultDates(const std::string& start, int months, int installments) {
    std::vector<std::string> out;
    for (int k = 0; k < installments; k++) out.push_back(AddMonthsClamped(start, k * months / std::max(1, installments)));
    return out;
}

int SqliteConn::addContract(const Contract& given, const std::vector<ContractItem>& items) {
    Contract in = given;
    auto refuse = [&](const std::string& why) { lastError_ = why; return -1; };
    User u = getUserById(in.user_id);
    if (u.id <= 0 || u.resident) return refuse("Διαλέξτε πελάτη.");
    int y = 0, mo = 0, d = 0;
    if (in.start_date.size() != 10 || std::sscanf(in.start_date.c_str(), "%d-%d-%d", &y, &mo, &d) != 3) return refuse("Μη έγκυρη ημερομηνία έναρξης.");
    if (in.months < 1 || in.months > 600) return refuse("Μη έγκυρη διάρκεια σύμβασης.");
    if (in.installments < 1 || in.installments > 600) return refuse("Μη έγκυρος αριθμός δόσεων.");
    if (items.empty()) return refuse("Η σύμβαση χρειάζεται τουλάχιστον μία υπηρεσία.");
    long long total = 0, cost = 0;
    for (auto& i : items) {
        if (ToCents(i.amount) < 0 || ToCents(i.cost) < 0) return refuse("Τα ποσά δεν μπορούν να είναι αρνητικά.");
        total += ToCents(i.amount); cost += ToCents(i.cost);
    }
    if (total <= 0) return refuse("Η ετήσια τιμή πρέπει να είναι μεγαλύτερη από 0.");
    if (!savepoint("contract")) return -1;
    auto fail = [&]() { const std::string why = lastError_; rollbackTo("contract"); lastError_ = "Δεν αποθηκεύτηκε τίποτα: " + why; return -1; };
    bool finalSum = false; { const int sumSvc = ensureContractSumService(); for (auto& i : items) if (i.service_id == sumSvc) finalSum = true; }
    if (!finalSum && in.source_type == "service") {          // a contract is always of a package: one given with services only gets a package of its own
        if (in.lines.empty()) for (auto& i : items) { ContractLine l; l.service_id = i.service_id; l.total = i.amount; l.partners.assign(1, in.partner_id); in.lines.push_back(l); }
        in.label = packageNameFor(in.label.empty() ? items.front().label : in.label);
        in.source_id = createPackage(in.label, "", "", in.lines); in.source_type = "package";
        if (in.source_id <= 0) return fail();
    } else if (!finalSum && !in.lines.empty() && !packageHasExactly(in.source_id, in.lines)) { lastError_ = "Οι υπηρεσίες της σύμβασης δεν είναι αυτές του πακέτου."; return fail(); }
    const std::string label = in.label.empty() ? items.front().label : in.label;
    std::string end; {                                 // the day before its months are up
        sqlite3_stmt* e = nullptr; sqlite3_prepare_v2(db, "SELECT date(?, '-1 day')", -1, &e, nullptr);
        const std::string next = AddMonthsClamped(in.start_date, in.months);
        sqlite3_bind_text(e, 1, next.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(e) == SQLITE_ROW) end = ColText(e, 0);
        sqlite3_finalize(e);
    }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO contracts (user_id, source_type, source_id, label, start_date, end_date, total, cost, installments, partner_id, notes, to_be_distributed) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)", -1, &st, nullptr);
    sqlite3_bind_int(st, 12, finalSum ? 1 : 0);
    sqlite3_bind_int(st, 1, in.user_id);
    sqlite3_bind_text(st, 2, in.source_type == "service" ? "service" : "package", -1, SQLITE_STATIC);
    sqlite3_bind_int(st, 3, in.source_id);
    sqlite3_bind_text(st, 4, label.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 5, in.start_date.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 6, end.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 7, FromCents(total)); sqlite3_bind_double(st, 8, FromCents(cost));
    sqlite3_bind_int(st, 9, in.installments);
    if (in.partner_id > 0) sqlite3_bind_int(st, 10, in.partner_id); else sqlite3_bind_null(st, 10);
    sqlite3_bind_text(st, 11, in.notes.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
    const int cid = (int)sqlite3_last_insert_rowid(db);
    for (auto& i : items) {
        sqlite3_prepare_v2(db, "INSERT INTO contract_items (contract_id, service_id, label, amount, cost) VALUES (?,?,?,?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, cid); sqlite3_bind_int(st, 2, i.service_id); sqlite3_bind_text(st, 3, i.label.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_double(st, 4, RoundMoney(i.amount)); sqlite3_bind_double(st, 5, RoundMoney(i.cost));
        rc = sqlite3_step(st); sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
    }
    if (!finalSum && !in.lines.empty()) {          // this contract's own version, as it was set when making it
        if (!writeContractLines(cid, in.lines) || !setContractItems(cid, in.lines)) return fail();
    } else if (!finalSum) {                        // none given: the package's times and partners, this contract's money
        std::map<int, int> qty; for (auto& x : getMasterServiceComponents(in.source_id)) qty[x.id] = std::max(1, x.qty);
        const auto per = getPackagePartners(in.source_id); std::vector<ContractLine> v; const auto prods = getPackageItems(in.source_id);
        for (auto& i : items) {
            ContractLine l; l.service_id = i.service_id; l.qty = qty.count(i.service_id) ? qty[i.service_id] : 1; l.total = i.amount;
            auto pit = per.find(i.service_id); if (pit != per.end()) l.partners = pit->second;
            auto xit = prods.find(i.service_id); if (xit != prods.end()) { l.items = xit->second; l.itemsSet = true; } v.push_back(l);
        }
        if (!writeContractLines(cid, v) || !setContractItems(cid, v)) return fail();
    }
    // the installments: every service's yearly price split exactly over the dates. Only a date still to come is 'future'.
    std::time_t now = std::time(nullptr); std::tm tm{}; localtime_s(&tm, &now); char today[16]; std::strftime(today, sizeof(today), "%Y-%m-%d", &tm);
    std::vector<std::string> dates = in.dates.empty() ? contractDefaultDates(in.start_date, in.months, in.installments) : in.dates;
    std::sort(dates.begin(), dates.end());
    if ((int)dates.size() != in.installments) { lastError_ = "Χρειάζεται μία ημερομηνία για κάθε δόση."; return fail(); }
    for (size_t k = 0; k < dates.size(); k++) {
        int dy = 0, dm = 0, dd = 0;
        if (dates[k].size() != 10 || std::sscanf(dates[k].c_str(), "%d-%d-%d", &dy, &dm, &dd) != 3) { lastError_ = "Μη έγκυρη ημερομηνία δόσης."; return fail(); }
        if (dates[k] < in.start_date || dates[k] > end) { lastError_ = "Η δόση της " + dates[k] + " είναι έξω από τη διάρκεια της σύμβασης."; return fail(); }
        if (k > 0 && dates[k] == dates[k - 1]) { lastError_ = "Δύο δόσεις έχουν την ίδια ημερομηνία: " + dates[k] + "."; return fail(); }
    }
    std::vector<Payment> lines;
    auto addLines = [&](const ContractItem& i, long long cents, const char* dir) {
        const long long each = cents / in.installments, rest = cents - each * in.installments;
        for (int k = 0; k < in.installments && cents > 0; k++) {
            const std::string& date = dates[k];
            long long amt = each + (k < rest ? 1 : 0);
            if (amt <= 0) continue;
            Payment l; l.user_id = in.user_id; l.service_id = i.service_id; l.direction = dir; l.amount_due = FromCents(amt); l.amount_paid = 0; l.balance = FromCents(amt);
            std::sscanf(date.c_str(), "%d-%d-%d", &l.year, &l.month, &l.day);
            l.status = date > today ? "future" : "pending"; l.resolution_date = date > today ? date : "";
            l.apartment_id = 0;
            l.notes = "Σύμβαση: " + label + " · δόση " + std::to_string(k + 1) + "/" + std::to_string(in.installments);
            if (std::string(dir) == "out") l.partner_id = in.partner_id;
            lines.push_back(l);
        }
    };
    for (auto& i : items) addLines(i, ToCents(i.amount), "in");
    for (auto& i : items) addLines(i, ToCents(i.cost), "out");
    int first = addPaymentsWithReceipt(lines, "Σύμβαση: " + label, nullptr);
    if (first < 0) return fail();
    const int batch = getPaymentById(first).batch_id;
    if (!executeQuery("UPDATE charges SET contract_id = " + std::to_string(cid) + " WHERE id = " + std::to_string(first) +
                      (batch > 0 ? " OR batch_id = " + std::to_string(batch) : std::string()) + ";")) return fail();
    if (!release("contract")) return fail();
    return cid;
}

static const char* kContractSelect =
    "SELECT * FROM (SELECT c.id AS id, c.user_id AS uid, COALESCE(u.full_name,'') AS who, c.source_type, c.source_id, c.label AS label, c.start_date AS sd, c.end_date AS ed, "
    "  c.total AS total, c.cost, c.installments, COALESCE(c.partner_id,-1), COALESCE(c.notes,''), COALESCE(datetime(c.created_at,'localtime'),''), "
    "  COALESCE((SELECT SUM(CAST(ROUND(x.amount_paid*100) AS INTEGER)) FROM charges x WHERE x.contract_id = c.id AND x.direction='in'),0) AS coll, "
    "  COALESCE((SELECT SUM(CAST(ROUND(x.balance*100) AS INTEGER)) FROM charges x WHERE x.contract_id = c.id AND x.direction='in' AND x.status != 'future'),0) AS owed, "
    "  COALESCE((SELECT SUM(CAST(ROUND(x.balance*100) AS INTEGER)) FROM charges x WHERE x.contract_id = c.id AND x.direction='in' AND x.status = 'future'),0) AS sched, "
    "  COALESCE((SELECT MIN(x.charge_date) FROM charges x WHERE x.contract_id = c.id AND x.direction='in' AND x.status = 'future' AND x.balance > 0.005),'') AS nextd, "
    "  COALESCE(c.to_be_distributed,0) AS tbd "
    "  FROM contracts c LEFT JOIN users u ON u.id = c.user_id) t ";
static const char* kContractOpen = "((t.ed >= date('now','localtime') AND t.id NOT IN (SELECT contract_id FROM contract_cancels)) OR t.owed > 0 OR t.sched > 0)";
bool SqliteConn::cancelContract(int id, const std::string& reason) {
    if (reason.find_first_not_of(" \t") == std::string::npos) { lastError_ = "Γράψτε την αιτία."; return false; }
    if (getContract(id).id <= 0) { lastError_ = "Η σύμβαση δεν υπάρχει."; return false; }
    if (getContract(id).cancelled) { lastError_ = "Η σύμβαση έχει ήδη ακυρωθεί."; return false; }
    if (!savepoint("ctcancel")) return false;
    const std::string sid = std::to_string(id);
    ArchiveDeletion(db, "charge", id, "Ακύρωση σύμβασης #" + sid + ": μελλοντικές δόσεις", false, TableRowsJson(db, "charges", "contract_id = " + sid + " AND status = 'future' AND id NOT IN (SELECT charge_id FROM allocations)"));
    bool ok = executeQuery("DELETE FROM charges WHERE contract_id = " + sid + " AND status = 'future' AND id NOT IN (SELECT charge_id FROM allocations);") &&
              executeQuery("UPDATE charges SET status = 'pending' WHERE contract_id = " + sid + " AND status = 'future';");      // an installment already part paid is the last one, owed now
    sqlite3_stmt* st = nullptr;
    if (ok && sqlite3_prepare_v2(db, "INSERT INTO contract_cancels (contract_id, reason) VALUES (?,?)", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, id); sqlite3_bind_text(st, 2, reason.c_str(), -1, SQLITE_TRANSIENT);
        ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db);
    } else ok = false;
    sqlite3_finalize(st);
    if (!ok) { rollbackTo("ctcancel"); return false; }
    return release("ctcancel");
}

static DataConn::Contract ReadContract(sqlite3_stmt* st) {
    DataConn::Contract c;
    c.id = sqlite3_column_int(st, 0); c.user_id = sqlite3_column_int(st, 1); c.user_name = ColText(st, 2); c.source_type = ColText(st, 3); c.source_id = sqlite3_column_int(st, 4);
    c.label = ColText(st, 5); c.start_date = ColText(st, 6); c.end_date = ColText(st, 7); c.total = RoundMoney(sqlite3_column_double(st, 8)); c.cost = RoundMoney(sqlite3_column_double(st, 9));
    c.installments = sqlite3_column_int(st, 10); c.partner_id = sqlite3_column_int(st, 11); c.notes = ColText(st, 12); c.created_at = ColText(st, 13);
    {   int sy = 0, sm = 0, sd = 0, ey = 0, em = 0, ed = 0; std::sscanf(c.start_date.c_str(), "%d-%d-%d", &sy, &sm, &sd); std::sscanf(c.end_date.c_str(), "%d-%d-%d", &ey, &em, &ed);
        c.months = (ey * 12 + em) - (sy * 12 + sm) + (ed >= sd ? 1 : 0); }
    { sqlite3_stmt* k = nullptr; sqlite3_prepare_v2(sqlite3_db_handle(st), "SELECT 1 FROM contract_cancels WHERE contract_id = ?", -1, &k, nullptr); sqlite3_bind_int(k, 1, c.id); c.cancelled = sqlite3_step(k) == SQLITE_ROW; sqlite3_finalize(k); }
    c.collected = FromCents(sqlite3_column_int64(st, 14)); c.owedNow = FromCents(sqlite3_column_int64(st, 15)); c.scheduled = FromCents(sqlite3_column_int64(st, 16)); c.next_date = ColText(st, 17);
    c.toDistribute = sqlite3_column_int(st, 18) != 0;
    return c;
}
static std::string ContractWhere(int userId, int state, const std::string& text) {
    std::string w = " WHERE 1=1";
    if (userId > 0) w += " AND t.uid = " + std::to_string(userId);
    if (state == 1) w += std::string(" AND ") + kContractOpen;
    if (state == 2) w += std::string(" AND NOT ") + kContractOpen;
    if (state == 3) w += " AND t.tbd = 1";              // final sums still to be distributed
    if (!text.empty()) w += " AND instr(fold(t.who || ' ' || t.label), fold(?1)) > 0";
    return w;
}
DataConn::Contract SqliteConn::getContract(int id) {
    Contract c; sqlite3_stmt* st = nullptr;
    std::string sql = std::string(kContractSelect) + " WHERE t.id = ?";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return c; }
    sqlite3_bind_int(st, 1, id);
    if (sqlite3_step(st) == SQLITE_ROW) c = ReadContract(st);
    sqlite3_finalize(st);
    if (c.id > 0) { std::time_t now = std::time(nullptr); std::tm tm{}; localtime_s(&tm, &now); char d[16]; std::strftime(d, sizeof(d), "%Y-%m-%d", &tm);
                    sqlite3_stmt* k = nullptr; sqlite3_prepare_v2(db, "SELECT 1 FROM contract_cancels WHERE contract_id = ?", -1, &k, nullptr); sqlite3_bind_int(k, 1, id); c.cancelled = sqlite3_step(k) == SQLITE_ROW; sqlite3_finalize(k);
                    c.open = (c.end_date >= d && !c.cancelled) || ToCents(c.owedNow) > 0 || ToCents(c.scheduled) > 0; }
    return c;
}
std::vector<DataConn::ContractItem> SqliteConn::getContractItems(int id) {
    std::vector<ContractItem> out; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT service_id, label, amount, cost FROM contract_items WHERE contract_id = ? ORDER BY id", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, id);
    while (sqlite3_step(st) == SQLITE_ROW) { ContractItem i; i.service_id = sqlite3_column_int(st, 0); i.label = ColText(st, 1); i.amount = RoundMoney(sqlite3_column_double(st, 2)); i.cost = RoundMoney(sqlite3_column_double(st, 3)); out.push_back(i); }
    sqlite3_finalize(st);
    return out;
}
std::vector<DataConn::ContractInstallment> SqliteConn::getContractInstallments(int id) {
    std::vector<ContractInstallment> out; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT charge_date, id, CAST(ROUND(amount_due*100) AS INTEGER), CAST(ROUND(amount_paid*100) AS INTEGER), CAST(ROUND(balance*100) AS INTEGER), status "
                           "FROM charges WHERE contract_id = ? AND direction = 'in' ORDER BY charge_date, id", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, id);
    long long due = 0, paid = 0, bal = 0;
    auto flush = [&] { if (!out.empty()) { out.back().due = FromCents(due); out.back().paid = FromCents(paid); out.back().balance = FromCents(bal); } due = paid = bal = 0; };
    while (sqlite3_step(st) == SQLITE_ROW) {
        std::string d = ColText(st, 0);
        if (out.empty() || out.back().date != d) { flush(); out.emplace_back(); out.back().date = d; }
        out.back().charges.push_back(sqlite3_column_int(st, 1));
        due += sqlite3_column_int64(st, 2); paid += sqlite3_column_int64(st, 3); bal += sqlite3_column_int64(st, 4);
        if (ColText(st, 5) == "future") out.back().future = true;
    }
    flush();
    sqlite3_finalize(st);
    return out;
}
std::vector<Receipt> SqliteConn::getContractReceipts(int id) {
    std::vector<Receipt> out; sqlite3_stmt* st = nullptr;
    std::string sql = std::string("SELECT ") + kReceiptCols + ", " + ReceiptKindSql("r.id") + " FROM receipts r WHERE r.id IN (SELECT rl.receipt_id FROM receipt_lines rl "
                      "JOIN charges c ON c.id = rl.charge_id WHERE c.contract_id = ?) ORDER BY r.issue_date DESC, r.id DESC";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, id);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadReceipt(st));
    sqlite3_finalize(st);
    return out;
}
std::vector<DataConn::Contract> SqliteConn::pageContracts(int userId, int state, const std::string& text, const SortSpec& sort, int offset, int limit) {
    std::vector<Contract> out; sqlite3_stmt* st = nullptr;
    std::string sql = std::string(kContractSelect) + ContractWhere(userId, state, text) +
        OrderBy(sort, {"fold(t.who)", "fold(t.label)", "t.sd", "t.ed", "t.total", "t.coll", "t.owed", "t.sched", "t.nextd"}, "t.sd, t.id") + " LIMIT ?2 OFFSET ?3";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, text.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) { Contract c = ReadContract(st); out.push_back(c); }
    sqlite3_finalize(st);
    return out;
}
DataConn::ContractTotals SqliteConn::contractTotals(int userId, int state, const std::string& text) {
    ContractTotals r; sqlite3_stmt* st = nullptr;
    std::string sql = "SELECT COUNT(*), COALESCE(SUM(CAST(ROUND(tt.total*100) AS INTEGER)),0), COALESCE(SUM(tt.coll),0), COALESCE(SUM(tt.owed),0), COALESCE(SUM(tt.sched),0) FROM (SELECT t.* FROM (" +
                      std::string(kContractSelect) + ") t" + ContractWhere(userId, state, text) + ") tt";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return r; }
    if (!text.empty()) sqlite3_bind_text(st, 1, text.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) { r.count = sqlite3_column_int(st, 0); r.total = FromCents(sqlite3_column_int64(st, 1)); r.collected = FromCents(sqlite3_column_int64(st, 2)); r.owedNow = FromCents(sqlite3_column_int64(st, 3)); r.scheduled = FromCents(sqlite3_column_int64(st, 4)); }
    sqlite3_finalize(st);
    return r;
}
/* (v58: the partner was in its own table, service_partner; now a column of services)
int SqliteConn::getServicePartner(int serviceId) {
    sqlite3_stmt* st = nullptr; int id = -1;
    if (sqlite3_prepare_v2(db, "SELECT partner_id FROM service_partner WHERE service_id = ?", -1, &st, nullptr) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, serviceId); if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st); return id;
}
bool SqliteConn::setServicePartner(int serviceId, int partnerId) {
    sqlite3_stmt* st = nullptr;
    const char* q = partnerId > 0 ? "INSERT INTO service_partner (service_id, partner_id) VALUES (?1, ?2) ON CONFLICT(service_id) DO UPDATE SET partner_id = excluded.partner_id"
                                  : "DELETE FROM service_partner WHERE service_id = ?1";
    if (sqlite3_prepare_v2(db, q, -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
    sqlite3_bind_int(st, 1, serviceId); if (partnerId > 0) sqlite3_bind_int(st, 2, partnerId);
    const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st); return ok;
}
*/
int SqliteConn::getServicePartner(int serviceId) {
    sqlite3_stmt* st = nullptr; int id = -1;
    if (sqlite3_prepare_v2(db, "SELECT COALESCE(partner_id,-1) FROM services WHERE id = ?", -1, &st, nullptr) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, serviceId); if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st); return id;
}
static bool SetIntCol(sqlite3* db, std::string& err, const char* sql, int id, int v) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) { err = sqlite3_errmsg(db); return false; }
    if (v > 0) sqlite3_bind_int(st, 1, v); else sqlite3_bind_null(st, 1);
    sqlite3_bind_int(st, 2, id);
    const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) err = sqlite3_errmsg(db); sqlite3_finalize(st); return ok;
}
bool SqliteConn::setServicePartner(int serviceId, int partnerId) { return SetIntCol(db, lastError_, "UPDATE services SET partner_id = ?1 WHERE id = ?2", serviceId, partnerId); }
bool SqliteConn::setServiceSettled(int serviceId, bool settled) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "UPDATE services SET settled = ?1 WHERE id = ?2", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
    sqlite3_bind_int(st, 1, settled ? 1 : 0); sqlite3_bind_int(st, 2, serviceId);
    const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st); return ok;
}
int SqliteConn::tagChargesFromServices() {
    if (!executeQuery("UPDATE charges SET partner_id = (SELECT s.partner_id FROM services s WHERE s.id = charges.service_id) WHERE direction = 'in' AND partner_id IS NULL;")) return -1;
    return sqlite3_changes(db);
}
std::vector<DataConn::ClientChargeRow> SqliteConn::partnerTaggedCharges(int partnerId, const std::string& fromDate, const std::string& toDate) {
    return chargeRowsWhere(" AND c.partner_id = " + std::to_string(partnerId), 0, fromDate, toDate, SortSpec{}, 0, 1000000);
}
int SqliteConn::getChargePartner(int chargeId) {
    sqlite3_stmt* st = nullptr; int id = -1;
    if (sqlite3_prepare_v2(db, "SELECT COALESCE(partner_id,-1) FROM charges WHERE id = ?", -1, &st, nullptr) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, chargeId); if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st); return id;
}
bool SqliteConn::setChargePartner(int chargeId, int partnerId) { return SetIntCol(db, lastError_, "UPDATE charges SET partner_id = ?1 WHERE id = ?2", chargeId, partnerId); }
std::vector<std::pair<int, std::string>> SqliteConn::findPartners(const std::string& text, int limit) {
    std::vector<std::pair<int, std::string>> out; sqlite3_stmt* st = nullptr;
    // every attribute counts; no text: the latest used on charges first (then by name)
    const std::string q = "SELECT p.id, p.name FROM partners p LEFT JOIN (SELECT partner_id, MAX(id) AS m FROM charges WHERE partner_id > 0 GROUP BY partner_id) r ON r.partner_id = p.id "
                          "WHERE " + NotHiddenSql("partner", "p.id") +
                          " AND (?1 = '' OR instr(fold(p.name || ' ' || COALESCE(p.trade,'') || ' ' || COALESCE(p.phone,'') || ' ' || COALESCE(p.email,'') || ' ' || COALESCE(p.afm,'') || ' ' || "
                          "COALESCE(p.iban,'') || ' ' || COALESCE(p.notes,'') || ' ' || COALESCE(p.extra_json,'')), fold(?1)) > 0) "
                          "ORDER BY CASE WHEN ?1 = '' THEN (r.m IS NULL) ELSE 0 END, CASE WHEN ?1 = '' THEN -COALESCE(r.m,0) ELSE 0 END, fold(p.name) LIMIT ?2";
    if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, text.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, limit);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back({ sqlite3_column_int(st, 0), ColText(st, 1) });
    sqlite3_finalize(st); return out;
}
static std::string PartnerHitWhere() {
    return " AND (?1 = '' OR instr(fold(p.name || ' ' || COALESCE(p.trade,'') || ' ' || COALESCE(p.phone,'') || ' ' || COALESCE(p.email,'') || ' ' || COALESCE(p.afm,'') || ' ' || "
           "COALESCE(p.iban,'') || ' ' || COALESCE(p.notes,'') || ' ' || COALESCE(p.extra_json,'')), fold(?1)) > 0) ";
}
std::vector<DataConn::PartnerHit> SqliteConn::pagePartnerHits(const std::string& text, int offset, int limit) {
    std::vector<PartnerHit> out; sqlite3_stmt* st = nullptr;
    const std::string q = "SELECT p.id, p.name, COALESCE(p.trade,''), COALESCE(p.phone,''), COALESCE(p.afm,''), COALESCE(p.email,'') FROM partners p "
                          "LEFT JOIN (SELECT partner_id, MAX(id) AS m FROM charges WHERE partner_id > 0 GROUP BY partner_id) r ON r.partner_id = p.id "
                          "WHERE " + NotHiddenSql("partner", "p.id") + PartnerHitWhere() +
                          "ORDER BY CASE WHEN ?1 = '' THEN (r.m IS NULL) ELSE 0 END, CASE WHEN ?1 = '' THEN -COALESCE(r.m,0) ELSE 0 END, fold(p.name), p.id LIMIT ?2 OFFSET ?3";
    if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, text.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) { PartnerHit h; h.id = sqlite3_column_int(st, 0); h.name = ColText(st, 1); h.trade = ColText(st, 2); h.phone = ColText(st, 3); h.afm = ColText(st, 4); h.email = ColText(st, 5); out.push_back(h); }
    sqlite3_finalize(st); return out;
}
int SqliteConn::countPartnerHits(const std::string& text) {
    sqlite3_stmt* st = nullptr; int n = 0;
    const std::string q = "SELECT COUNT(*) FROM partners p WHERE " + NotHiddenSql("partner", "p.id") + PartnerHitWhere();
    if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, text.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st); return n;
}
void SqliteConn::tagOf(Service& s) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT COALESCE(s.partner_id,-1), COALESCE(p.name,''), COALESCE(s.settled,0) FROM services s LEFT JOIN partners p ON p.id = s.partner_id WHERE s.id = ?", -1, &st, nullptr) != SQLITE_OK) return;
    sqlite3_bind_int(st, 1, s.id);
    if (sqlite3_step(st) == SQLITE_ROW) { s.partner_id = sqlite3_column_int(st, 0); s.partner_name = ColText(st, 1); s.settled = sqlite3_column_int(st, 2) != 0; }
    sqlite3_finalize(st);
}
int SqliteConn::ensureContractSumService() {
    sqlite3_stmt* st = nullptr; int id = -1;
    sqlite3_prepare_v2(db, "SELECT id FROM services WHERE label = 'ΣΥΜΒΑΣΗ ΜΕ ΤΕΛΙΚΟ ΠΟΣΟ' ORDER BY id LIMIT 1", -1, &st, nullptr);
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (id > 0) return id;
    Service sv; sv.label = "ΣΥΜΒΑΣΗ ΜΕ ΤΕΛΙΚΟ ΠΟΣΟ"; sv.suggested_price = 1.0;
    sv.extra_notes = "Οι δόσεις των συμβάσεων με τελικό ποσό (χωρίς υπηρεσία ή πακέτο). Κρυφή: δεν χρεώνεται μόνη της.";
    id = addServiceGetId(-1, sv);
    if (id > 0) removeService(id);          // hidden from every list; its charges stay
    return id;
}
std::vector<DataConn::ContractItem> SqliteConn::getContractSplit(int contractId) {
    std::vector<ContractItem> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT x.service_id, COALESCE(s.label,''), x.amount FROM contract_service_split x LEFT JOIN services s ON s.id = x.service_id WHERE x.contract_id = ? ORDER BY x.service_id",
                           -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, contractId);
    while (sqlite3_step(st) == SQLITE_ROW) { ContractItem i; i.service_id = sqlite3_column_int(st, 0); i.label = ColText(st, 1); i.amount = RoundMoney(sqlite3_column_double(st, 2)); out.push_back(i); }
    sqlite3_finalize(st); return out;
}
static std::string VTrimStr(const std::string& x) { const size_t a = x.find_first_not_of(" \t\r\n"); if (a == std::string::npos) return ""; return x.substr(a, x.find_last_not_of(" \t\r\n") - a + 1); }
std::vector<DataConn::ContractLine> SqliteConn::getContractLines(int contractId) {
    std::vector<ContractLine> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT service_id, copy_no, CAST(ROUND(amount*100) AS INTEGER), COALESCE(partner_id,-1) FROM contract_lines WHERE contract_id = ? ORDER BY rowid", -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, contractId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        const int sid = sqlite3_column_int(st, 0);
        if (out.empty() || out.back().service_id != sid) { out.emplace_back(); out.back().service_id = sid; out.back().qty = 0; out.back().total = 0; out.back().unit = FromCents(sqlite3_column_int64(st, 2)); }
        out.back().total = FromCents(ToCents(out.back().total) + sqlite3_column_int64(st, 2)); out.back().qty++; out.back().partners.push_back(sqlite3_column_int(st, 3));
    }
    sqlite3_finalize(st); st = nullptr;
    for (auto& l : out) l.itemsSet = true;               // what it really took from the store, even if nothing
    if (sqlite3_prepare_v2(db, "SELECT m.service_id, m.item_id, i.name, COALESCE(i.code,''), m.qty FROM store_moves m JOIN store_items i ON i.id = m.item_id WHERE m.contract_id = ? AND m.kind = 'use' ORDER BY fold(i.name)", -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, contractId);
    while (sqlite3_step(st) == SQLITE_ROW) for (auto& l : out) if (l.service_id == sqlite3_column_int(st, 0)) {
        LineItem x; x.item_id = sqlite3_column_int(st, 1); x.name = ColText(st, 2); x.code = ColText(st, 3);
        const double q = sqlite3_column_double(st, 4), each = std::round(q / l.qty * 100.0) / 100.0;
        if (std::fabs(each * l.qty - q) < 1e-6) x.each = each; else { x.each = q / l.qty; x.total = q; }
        l.items.push_back(x);
    }
    sqlite3_finalize(st); return out;
}
std::map<int, std::vector<DataConn::LineItem>> SqliteConn::getPackageItems(int packageId) {
    std::map<int, std::vector<LineItem>> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT c.service_id, COALESCE(i.id,-1), COALESCE(i.name,''), COALESCE(i.code,''), COALESCE(x.qty,0), COALESCE(x.final_qty,-1) FROM master_service_components c "
                               "LEFT JOIN package_items x ON x.master_service_id = c.master_service_id AND x.service_id = c.service_id LEFT JOIN store_items i ON i.id = x.item_id AND i.active = 1 "
                               "WHERE c.master_service_id = ? AND c.removed_at IS NULL AND c.items_set = 1 ORDER BY fold(i.name)", -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, packageId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        auto& v = out[sqlite3_column_int(st, 0)]; if (sqlite3_column_int(st, 1) <= 0) continue;
        LineItem x; x.item_id = sqlite3_column_int(st, 1); x.name = ColText(st, 2); x.code = ColText(st, 3); x.each = sqlite3_column_double(st, 4); x.total = sqlite3_column_double(st, 5); v.push_back(x);
    }
    sqlite3_finalize(st); return out;
}
bool SqliteConn::setContractItems(int contractId, const std::vector<ContractLine>& lines) {
    std::map<std::pair<int, int>, double> want;          // (service, product) -> how many
    for (auto& l : lines) {
        std::vector<LineItem> v = l.items;
        if (!l.itemsSet) { v.clear(); for (auto& s : getServiceItems(l.service_id)) { LineItem x; x.item_id = s.item_id; x.each = s.qty; v.push_back(x); } }
        for (auto& x : v) { const double q = std::round(x.qty(std::max(1, l.qty)) * 100.0) / 100.0; if (x.item_id > 0 && l.service_id > 0 && q > 0) want[{l.service_id, x.item_id}] += q; }
    }
    if (!savepoint("ctitems")) return false;
    auto fail = [&] { const std::string why = lastError_.empty() ? std::string(sqlite3_errmsg(db)) : lastError_; rollbackTo("ctitems"); lastError_ = why; return false; };
    const std::string cid = std::to_string(contractId); sqlite3_stmt* st = nullptr; std::string change;
    if (sqlite3_prepare_v2(db, "SELECT id, COALESCE(service_id,-1), item_id, qty FROM store_moves WHERE contract_id = ? AND kind = 'use'", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return fail(); }
    sqlite3_bind_int(st, 1, contractId);
    while (sqlite3_step(st) == SQLITE_ROW) {             // only what differs is touched
        const std::string id = std::to_string(sqlite3_column_int(st, 0)); auto it = want.find({ sqlite3_column_int(st, 1), sqlite3_column_int(st, 2) });
        if (it == want.end()) { change += "DELETE FROM store_moves WHERE id = " + id + ";"; continue; }
        char q[32]; std::snprintf(q, sizeof q, "%.2f", it->second);
        if (std::fabs(it->second - sqlite3_column_double(st, 3)) > 1e-6) change += std::string("UPDATE store_moves SET qty = ") + q + " WHERE id = " + id + ";";
        want.erase(it);
    }
    sqlite3_finalize(st);
    if (!change.empty() && !executeQuery(change)) return fail();
    for (auto& [k, q] : want) {
        if (sqlite3_prepare_v2(db, "INSERT INTO store_moves (item_id, kind, qty, contract_id, service_id, move_date) SELECT ?1, 'use', ?2, c.id, ?3, MIN(c.start_date, date('now','localtime')) FROM contracts c WHERE c.id = ?4", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return fail(); }
        sqlite3_bind_int(st, 1, k.second); sqlite3_bind_double(st, 2, q); sqlite3_bind_int(st, 3, k.first); sqlite3_bind_int(st, 4, contractId);
        const bool ok = sqlite3_step(st) == SQLITE_DONE && sqlite3_changes(db) == 1; if (!ok) lastError_ = "Τα προϊόντα δεν βγήκαν από την αποθήκη: " + std::string(sqlite3_errmsg(db)); sqlite3_finalize(st);
        if (!ok) return fail();
    }
    return release("ctitems");
}
int SqliteConn::planFirstCharge(int planId) {
    sqlite3_stmt* st = nullptr; int id = -1;
    if (sqlite3_prepare_v2(db, "SELECT c.id FROM charges c JOIN payment_plans p ON p.batch_id = c.batch_id WHERE p.id = ? AND c.direction = 'in' ORDER BY c.charge_date, c.id LIMIT 1", -1, &st, nullptr) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, planId); if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st); return id;
}
// A contract's own version of its package: a row for each time a service is done, with its price and partner. The package is not touched.
bool SqliteConn::writeContractLines(int contractId, const std::vector<ContractLine>& lines) {
    for (auto& l : lines) for (int k = 0; k < std::max(1, l.qty); k++) {
        const int pid = k < (int)l.partners.size() ? l.partners[k] : -1; sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO contract_lines (contract_id, service_id, copy_no, amount, partner_id) VALUES (?,?,?,?,?)", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
        sqlite3_bind_int(st, 1, contractId); sqlite3_bind_int(st, 2, l.service_id); sqlite3_bind_int(st, 3, k); sqlite3_bind_double(st, 4, FromCents(l.copyCents(k)));
        if (pid > 0) sqlite3_bind_int(st, 5, pid); else sqlite3_bind_null(st, 5);
        const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (!ok) return false;
    }
    return true;
}
// a package is a group of services, nothing more: the same services = the same package, whatever the times, prices and partners
bool SqliteConn::packageHasExactly(int packageId, const std::vector<ContractLine>& lines) {
    std::set<int> a, b; for (auto& x : getMasterServiceComponents(packageId)) a.insert(x.id); for (auto& l : lines) b.insert(l.service_id);
    return a == b;
}
// the name of the package made for a contract: the contract's own, told apart when it is just the name of a service
std::string SqliteConn::packageNameFor(const std::string& contractLabel) {
    sqlite3_stmt* st = nullptr; bool svc = false;
    if (sqlite3_prepare_v2(db, "SELECT 1 FROM services WHERE label = ?1 LIMIT 1", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, contractLabel.c_str(), -1, SQLITE_TRANSIENT); svc = sqlite3_step(st) == SQLITE_ROW; }
    sqlite3_finalize(st); return svc ? "Πακέτο " + contractLabel : contractLabel;
}
bool SqliteConn::checkPackage(const std::string& name, const std::vector<ContractLine>& lines) {
    if (VTrimStr(name).empty()) { lastError_ = "Δώστε όνομα στο πακέτο."; return false; }
    if (lines.empty()) { lastError_ = "Το πακέτο χρειάζεται τουλάχιστον μία υπηρεσία."; return false; }
    std::set<int> seen;
    for (auto& l : lines) {
        if (l.service_id <= 0) { lastError_ = "Διαλέξτε υπηρεσία σε κάθε γραμμή."; return false; }
        if (!seen.insert(l.service_id).second) { lastError_ = "Η ίδια υπηρεσία δύο φορές: αυξήστε το «πόσες φορές» της."; return false; }
        if (l.cents() < 0) { lastError_ = "Οι τιμές δεν μπορούν να είναι αρνητικές."; return false; }
    }
    return true;
}
// one service of a package and what a contract starts with: times, price each (or the line's final price, when it does not divide), partners
bool SqliteConn::writePackageLine(int packageId, const ContractLine& l) {
    const int qty = std::max(1, l.qty); const long long all = l.cents(), each = all / qty;
    std::vector<int> per = l.partners; per.resize(qty, -1);
    if (!addMasterServiceComponent(packageId, l.service_id) || !setPackageLine(packageId, l.service_id, qty, FromCents(each)) || !setPackagePartners(packageId, l.service_id, per)) return false;
    sqlite3_stmt* st = nullptr;
    if (TableExists(db, "package_items")) {              // (an old database makes packages before it has this table)
        const std::string who = " WHERE master_service_id = " + std::to_string(packageId) + " AND service_id = " + std::to_string(l.service_id);
        if (!executeQuery("DELETE FROM package_items" + who + "; UPDATE master_service_components SET items_set = " + (l.itemsSet ? "1" : "0") + who + " AND removed_at IS NULL AND items_set <> " + (l.itemsSet ? "1" : "0") + ";")) return false;
        std::set<int> seen;
        if (l.itemsSet) for (auto& x : l.items) {
            if (x.item_id <= 0 || !seen.insert(x.item_id).second) continue;
            if (sqlite3_prepare_v2(db, "INSERT INTO package_items (master_service_id, service_id, item_id, qty, final_qty) VALUES (?,?,?,?,?)", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
            sqlite3_bind_int(st, 1, packageId); sqlite3_bind_int(st, 2, l.service_id); sqlite3_bind_int(st, 3, x.item_id); sqlite3_bind_double(st, 4, x.each);
            if (x.total >= 0) sqlite3_bind_double(st, 5, x.total); else sqlite3_bind_null(st, 5);
            const bool in = sqlite3_step(st) == SQLITE_DONE; if (!in) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
            if (!in) return false;
        }
    }
    if (each * qty == all) return true;
    if (sqlite3_prepare_v2(db, "UPDATE master_service_components SET line_price = ?3 WHERE master_service_id = ?1 AND service_id = ?2", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
    sqlite3_bind_int(st, 1, packageId); sqlite3_bind_int(st, 2, l.service_id); sqlite3_bind_double(st, 3, FromCents(all));
    const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st); return ok;
}
int SqliteConn::createPackage(const std::string& name, const std::string& code, const std::string& specialCode, const std::vector<ContractLine>& lines) {
    if (!checkPackage(name, lines) || !savepoint("mkpkg")) return -1;
    auto fail = [&] { const std::string why = lastError_.empty() ? std::string(sqlite3_errmsg(db)) : lastError_; rollbackTo("mkpkg"); lastError_ = why; return -1; };
    const int pkg = addMasterService(VTrimStr(name)); if (pkg <= 0) return fail();
    if (!setPackageCodes(pkg, VTrimStr(code), VTrimStr(specialCode))) return fail();
    for (auto& l : lines) if (!writePackageLine(pkg, l)) return fail();
    if (!release("mkpkg")) return fail();
    return pkg;
}
bool SqliteConn::savePackage(int id, const std::string& nameIn, const std::string& code, const std::string& specialCode, const std::vector<ContractLine>& lines) {
    if (!checkPackage(nameIn, lines)) return false;
    bool active = false; for (auto& m : getMasterServices()) if (m.id == id) active = true;
    if (!active) { lastError_ = "Το πακέτο έχει αποσυρθεί."; return false; }
    if (!savepoint("svpkg")) return false;
    auto fail = [&] { const std::string why = lastError_.empty() ? std::string(sqlite3_errmsg(db)) : lastError_; rollbackTo("svpkg"); lastError_ = "Δεν αποθηκεύτηκε τίποτα: " + why; return false; };
    const std::string old = getPackageLabel(id), name = VTrimStr(nameIn);
    if (old != name) {
        if (!renameMasterService(id, name)) return fail();
        sqlite3_stmt* st = nullptr;                      // the contracts called by the old name are called by the new one
        if (sqlite3_prepare_v2(db, "UPDATE contracts SET label = ?2 WHERE source_type = 'package' AND source_id = ?1 AND label = ?3", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return fail(); }
        sqlite3_bind_int(st, 1, id); sqlite3_bind_text(st, 2, name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, old.c_str(), -1, SQLITE_TRANSIENT);
        const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st); if (!ok) return fail();
    }
    if (!setPackageCodes(id, VTrimStr(code), VTrimStr(specialCode)) || !setPackageFixedPrice(id, -1)) return fail();      // its price is the sum of its lines
    std::set<int> keep; for (auto& l : lines) keep.insert(l.service_id);
    for (auto& x : getMasterServiceComponents(id)) if (!keep.count(x.id) && (!setPackagePartners(id, x.id, {}) || !removeMasterServiceComponent(id, x.id))) return fail();
    for (auto& l : lines) if (!writePackageLine(id, l)) return fail();
    if (!release("svpkg")) return fail();
    return true;
}
// v65: every contract is an implementation of a package. A contract made for one service becomes a package of its own (named
// as the contract), and a package contract without its own lines gets them from its package; final sums stay to be distributed.
void SqliteConn::contractsToPackages() {
    const int sumSvc = ensureContractSumService();
    std::vector<int> ids; { sqlite3_stmt* st = nullptr; sqlite3_prepare_v2(db, "SELECT id FROM contracts ORDER BY id", -1, &st, nullptr);
                            while (sqlite3_step(st) == SQLITE_ROW) ids.push_back(sqlite3_column_int(st, 0)); sqlite3_finalize(st); }
    for (int cid : ids) {
        const Contract c = getContract(cid);
        const auto items = getContractItems(cid);
        bool sum = false; for (auto& i : items) if (i.service_id == sumSvc) sum = true;
        if (sum) continue;
        if (!getContractLines(cid).empty()) continue;
        std::vector<ContractLine> lines;
        int pkg = c.source_type == "package" ? c.source_id : -1;
        std::map<int, int> qty; std::map<int, std::vector<int>> per;
        if (pkg > 0) { for (auto& x : getMasterServiceComponents(pkg)) qty[x.id] = std::max(1, x.qty); per = getPackagePartners(pkg); }
        for (auto& i : items) {
            ContractLine l; l.service_id = i.service_id; l.qty = qty.count(i.service_id) ? qty[i.service_id] : 1;
            l.total = i.amount;
            auto it = per.find(i.service_id); if (it != per.end()) l.partners = it->second;
            l.partners.resize(l.qty, c.partner_id > 0 ? c.partner_id : -1);
            lines.push_back(l);
        }
        if (lines.empty()) continue;
        if (pkg <= 0) {               // one service: its own package, named as the contract
            const std::string name = packageNameFor(c.label.empty() ? "Σύμβαση #" + std::to_string(cid) : c.label);
            pkg = createPackage(name, "", "", lines);
            if (pkg <= 0) continue;
            sqlite3_stmt* st = nullptr;
            sqlite3_prepare_v2(db, "UPDATE contracts SET source_type = 'package', source_id = ?2, label = ?3 WHERE id = ?1", -1, &st, nullptr);
            sqlite3_bind_int(st, 1, cid); sqlite3_bind_int(st, 2, pkg); sqlite3_bind_text(st, 3, name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st);
        }
        writeContractLines(cid, lines);
    }
}
bool SqliteConn::distributeContract(int contractId, int packageId, const std::vector<ContractLine>& lines, const std::string& name,
                                    const std::string& code, const std::string& specialCode) {
    const Contract c = getContract(contractId);
    if (c.id <= 0) { lastError_ = "Η σύμβαση δεν υπάρχει."; return false; }
    const int sumSvc = ensureContractSumService();
    bool sumOnly = false; for (auto& it : getContractItems(contractId)) if (it.service_id == sumSvc) sumOnly = true;
    if (!sumOnly) { lastError_ = "Μόνο μια σύμβαση με τελικό ποσό παίρνει πακέτο αργότερα."; return false; }
    if (lines.empty()) { lastError_ = "Προσθέστε τουλάχιστον μία υπηρεσία."; return false; }
    long long sum = 0; std::set<int> seen;
    for (auto& l : lines) {
        if (l.service_id <= 0) { lastError_ = "Διαλέξτε υπηρεσία σε κάθε γραμμή."; return false; }
        if (!seen.insert(l.service_id).second) { lastError_ = "Η ίδια υπηρεσία δύο φορές: αυξήστε το «πόσες φορές» της."; return false; }
        if (l.qty < 1) { lastError_ = "Κάθε υπηρεσία τουλάχιστον μία φορά."; return false; }
        if (l.cents() < 0) { lastError_ = "Οι τιμές δεν μπορούν να είναι αρνητικές."; return false; }
        sum += l.cents();
    }
    {   sqlite3_stmt* q = nullptr; bool cleared = false;
        if (sqlite3_prepare_v2(db, "SELECT 1 FROM settlement_lines l JOIN charges x ON x.id = l.charge_id WHERE x.contract_id = ? LIMIT 1", -1, &q, nullptr) == SQLITE_OK) { sqlite3_bind_int(q, 1, contractId); cleared = sqlite3_step(q) == SQLITE_ROW; }
        sqlite3_finalize(q);
        if (cleared) { lastError_ = "Δόσεις της σύμβασης έχουν εκκαθαριστεί με συνεργάτη: αναιρέστε πρώτα την εκκαθάριση."; return false; } }
    if (sum != ToCents(c.total)) { lastError_ = "Οι τιμές κάνουν " + FormatMoney(FromCents(sum)) + ", η σύμβαση " + FormatMoney(c.total) + ": πρέπει να είναι ίσα."; return false; }
    if (packageId <= 0 && VTrimStr(name).empty()) { lastError_ = "Δώστε όνομα στο νέο πακέτο."; return false; }
    if (packageId > 0 && !packageHasExactly(packageId, lines)) { lastError_ = "Οι υπηρεσίες δεν είναι αυτές του πακέτου: φτιάξτε νέο πακέτο."; return false; }
    if (!savepoint("ctdist")) return false;
    auto fail = [&] { const std::string why = lastError_; rollbackTo("ctdist"); lastError_ = "Δεν αποθηκεύτηκε τίποτα: " + why; return false; };
    int pkg = packageId;
    if (pkg <= 0) {           // the new package: this contract's version (times, prices, partners), to be charged again as a contract
        pkg = createPackage(name, code, specialCode, lines); if (pkg <= 0) return fail();
    }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "UPDATE contracts SET source_type = 'package', source_id = ?2, to_be_distributed = 0, label = COALESCE((SELECT label FROM master_services WHERE id = ?2), label) WHERE id = ?1", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, contractId); sqlite3_bind_int(st, 2, pkg);
    bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
    if (!ok) return fail();
    if (!executeQuery("DELETE FROM contract_service_split WHERE contract_id = " + std::to_string(contractId) + ";") ||
        !executeQuery("DELETE FROM contract_lines WHERE contract_id = " + std::to_string(contractId) + ";")) return fail();
    std::set<int> partners;
    for (auto& l : lines) {
        std::set<int> mine; for (int k = 0; k < l.qty; k++) { const int p = k < (int)l.partners.size() ? l.partners[k] : -1; if (p > 0) { mine.insert(p); partners.insert(p); } }
        sqlite3_prepare_v2(db, "INSERT INTO contract_service_split (contract_id, service_id, amount, partner_id) VALUES (?,?,?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, contractId); sqlite3_bind_int(st, 2, l.service_id); sqlite3_bind_double(st, 3, FromCents(l.cents()));
        if (mine.size() == 1) sqlite3_bind_int(st, 4, *mine.begin()); else sqlite3_bind_null(st, 4);
        ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (!ok) return fail();
    }
    if (!writeContractLines(contractId, lines) || !setContractItems(contractId, lines)) return fail();
    // the contract's charges carry one partner tag: set when one partner did all the work, cleared when none or several
    {
        const std::string tag = partners.size() != 1 ? std::string("NULL") : std::to_string(*partners.begin());
        if (!executeQuery("UPDATE charges SET partner_id = " + tag + " WHERE contract_id = " + std::to_string(contractId) + " AND direction = 'in';")) return fail();
        const std::string mine = "charge_id IN (SELECT id FROM charges WHERE contract_id = " + std::to_string(contractId) + ")";
        // the jobs by service and partner are brought up to date when they are read (what is typed on one that stays, stays)
        if (!executeQuery("DELETE FROM settle_terms WHERE " + mine + (partners.empty() ? ";" : " AND contract_id IS NULL;"))) return fail();
    }
    return release("ctdist");
}
std::map<int, int> SqliteConn::getContractSplitPartners(int contractId) {
    std::map<int, int> out;
    if (!ColumnExists(db, "contract_service_split", "partner_id")) return out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT service_id, COALESCE(partner_id,-1) FROM contract_service_split WHERE contract_id = ?", -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, contractId);
    while (sqlite3_step(st) == SQLITE_ROW) out[sqlite3_column_int(st, 0)] = sqlite3_column_int(st, 1);
    sqlite3_finalize(st); return out;
}
bool SqliteConn::setContractSplitPartners(int contractId, const std::map<int, int>& svcPartner) {
    if (!ColumnExists(db, "contract_service_split", "partner_id") && !executeQuery("ALTER TABLE contract_service_split ADD COLUMN partner_id INTEGER;")) return false;
    if (!savepoint("ctpart")) return false;
    std::set<int> partners;
    for (auto& [sid, pid] : svcPartner) {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "UPDATE contract_service_split SET partner_id = NULLIF(?3, -1) WHERE contract_id = ?1 AND service_id = ?2", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, contractId); sqlite3_bind_int(st, 2, sid); sqlite3_bind_int(st, 3, pid > 0 ? pid : -1);
        const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (!ok) { rollbackTo("ctpart"); return false; }
        if (pid > 0) partners.insert(pid);
    }
    // the contract's own charges carry one partner tag: set when one partner did the work, cleared when none
    const std::string tag = partners.size() == 1 ? std::to_string(*partners.begin()) : std::string("NULL");
    if (partners.size() <= 1 && !executeQuery("UPDATE charges SET partner_id = " + tag + " WHERE contract_id = " + std::to_string(contractId) + " AND direction = 'in';")) { rollbackTo("ctpart"); return false; }
    return release("ctpart");
}
bool SqliteConn::assignContractServices(int contractId, const std::vector<std::pair<int, double>>& weights, int packageId, const std::string& newPackageName) {
    const Contract c = getContract(contractId);
    if (c.id <= 0) { lastError_ = "Η σύμβαση δεν υπάρχει."; return false; }
    const int sumSvc = ensureContractSumService();
    bool sumOnly = false; for (auto& it : getContractItems(contractId)) if (it.service_id == sumSvc) sumOnly = true;
    if (!sumOnly) { lastError_ = "Μόνο μια σύμβαση με τελικό ποσό παίρνει υπηρεσίες αργότερα."; return false; }
    if (weights.empty()) { lastError_ = "Διαλέξτε τουλάχιστον μία υπηρεσία."; return false; }
    std::vector<double> w; double wsum = 0; for (auto& [sid, x] : weights) { w.push_back(std::max(0.0, x)); wsum += std::max(0.0, x); }
    if (wsum <= 0) for (auto& x : w) x = 1.0;                // no prices: an equal share each
    std::vector<long long> parts(weights.size(), 0);
    {   // the total shared exactly (cents), by weight, the rounding on the first ones
        const long long total = ToCents(c.total); double ws = 0; for (double x : w) ws += x;
        long long given = 0; for (size_t k = 0; k < w.size(); k++) { parts[k] = (long long)std::floor((double)total * w[k] / ws); given += parts[k]; }
        for (size_t k = 0; given < total; k = (k + 1) % w.size()) { parts[k]++; given++; }
    }
    if (!savepoint("ctassign")) return false;
    auto fail = [&] { const std::string why = lastError_; rollbackTo("ctassign"); lastError_ = "Δεν αποθηκεύτηκε τίποτα: " + why; return false; };
    std::string type = "service"; int src = weights.front().first;
    if (packageId > 0) { type = "package"; src = packageId; }
    else {                                                    // a new package of them (even of one: a contract is never a plain service)
        const std::string name = newPackageName.empty() ? "Σύμβαση: " + c.label : newPackageName;
        src = addMasterService(name); if (src <= 0) return fail();
        for (size_t k = 0; k < weights.size(); k++) { if (!addMasterServiceComponent(src, weights[k].first)) return fail(); setPackageLine(src, weights[k].first, 1, FromCents(parts[k])); }
        type = "package";
    }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "UPDATE contracts SET source_type = ?2, source_id = ?3 WHERE id = ?1", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, contractId); sqlite3_bind_text(st, 2, type.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 3, src);
    bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
    if (!ok || !executeQuery("DELETE FROM contract_service_split WHERE contract_id = " + std::to_string(contractId) + ";")) return fail();
    for (size_t k = 0; k < weights.size(); k++) {
        sqlite3_prepare_v2(db, "INSERT INTO contract_service_split (contract_id, service_id, amount) VALUES (?,?,?) ON CONFLICT(contract_id, service_id) DO UPDATE SET amount = amount + excluded.amount", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, contractId); sqlite3_bind_int(st, 2, weights[k].first); sqlite3_bind_double(st, 3, FromCents(parts[k]));
        ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (!ok) return fail();
    }
    return release("ctassign");
}
int SqliteConn::ensureFeeService() {
    executeQuery("UPDATE services SET label = 'ΔΙΑΧΕΙΡΙΣΗ' WHERE label = 'ΑΜΟΙΒΗ ' || 'ΔΙΑΧΕΙΡΙΣΗΣ';");      // its earlier name
    sqlite3_stmt* st = nullptr; int id = -1;
    sqlite3_prepare_v2(db, "SELECT id FROM services WHERE label = 'ΔΙΑΧΕΙΡΙΣΗ' LIMIT 1", -1, &st, nullptr);
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (id > 0) return id;
    Service sv; sv.label = "ΔΙΑΧΕΙΡΙΣΗ"; sv.suggested_price = 1.0; sv.extra_notes = "Η αμοιβή μας για τη διαχείριση: χρεώνεται στην πολυκατοικία ως πελάτη.";
    return addServiceGetId(-1, sv);
}

DataConn::IncomeSplit SqliteConn::incomeSplit(const std::string& fromDate, const std::string& toDate) {
    IncomeSplit r; sqlite3_stmt* st = nullptr;
    const char* in =
        "SELECT COALESCE(SUM(CASE WHEN c.contract_id IS NOT NULL THEN CAST(ROUND(a.amount*100) AS INTEGER) END),0), "
        "       COALESCE(SUM(CASE WHEN (o.kind = 'fee' OR (o.id IS NULL AND c.contract_id IS NULL AND s.label = 'ΔΙΑΧΕΙΡΙΣΗ')) THEN CAST(ROUND(a.amount*100) AS INTEGER) END),0) "
        "FROM allocations a JOIN payments m ON m.id = a.payment_id JOIN charges c ON c.id = a.charge_id LEFT JOIN joint_ops o ON o.batch_id = c.batch_id LEFT JOIN services s ON s.id = c.service_id "
        "WHERE c.direction = 'in' AND (?1 = '' OR m.pay_date >= ?1) AND (?2 = '' OR m.pay_date <= ?2)";
    if (sqlite3_prepare_v2(db, in, -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, toDate.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) { r.contracts = FromCents(sqlite3_column_int64(st, 0)); r.fees = FromCents(sqlite3_column_int64(st, 1)); }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st); st = nullptr;
    const char* open =
        "SELECT COALESCE(SUM(CASE WHEN c.status != 'future' AND c.contract_id IS NULL AND o.id IS NULL AND COALESCE(s.label,'') <> 'ΔΙΑΧΕΙΡΙΣΗ' THEN CAST(ROUND(c.balance*100) AS INTEGER) END),0), "
        "       COALESCE(SUM(CASE WHEN c.status != 'future' AND c.contract_id IS NOT NULL THEN CAST(ROUND(c.balance*100) AS INTEGER) END),0), "
        "       COALESCE(SUM(CASE WHEN c.status = 'future' AND c.contract_id IS NOT NULL THEN CAST(ROUND(c.balance*100) AS INTEGER) END),0), "
        "       COALESCE(SUM(CASE WHEN c.status != 'future' AND (o.kind = 'fee' OR (o.id IS NULL AND c.contract_id IS NULL AND s.label = 'ΔΙΑΧΕΙΡΙΣΗ')) THEN CAST(ROUND(c.balance*100) AS INTEGER) END),0) "
        "FROM charges c LEFT JOIN joint_ops o ON o.batch_id = c.batch_id LEFT JOIN services s ON s.id = c.service_id WHERE c.direction = 'in' AND c.user_id IS NOT NULL AND c.balance > 0.005";
    if (sqlite3_prepare_v2(db, open, -1, &st, nullptr) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) { r.servicesOwed = FromCents(sqlite3_column_int64(st, 0)); r.contractsOwed = FromCents(sqlite3_column_int64(st, 1)); r.contractsScheduled = FromCents(sqlite3_column_int64(st, 2)); r.feesOwed = FromCents(sqlite3_column_int64(st, 3)); }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return r;
}

std::vector<DataConn::ContractOwing> SqliteConn::contractOwings() {
    std::vector<ContractOwing> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT c.user_id, COALESCE(u.full_name,''), SUM(CAST(ROUND(c.balance*100) AS INTEGER)), "
                               "SUM(CASE WHEN julianday('now','localtime') - julianday(c.charge_date) > 30 THEN CAST(ROUND(c.balance*100) AS INTEGER) ELSE 0 END), "
                               "SUM(CASE WHEN c.charge_date < date('now','localtime','start of month') THEN CAST(ROUND(c.balance*100) AS INTEGER) ELSE 0 END), "
                               "COUNT(DISTINCT CASE WHEN c.charge_date < date('now','localtime','start of month') THEN substr(c.charge_date,1,7) END) "
                               "FROM charges c LEFT JOIN users u ON u.id = c.user_id WHERE c.contract_id IS NOT NULL AND c.direction = 'in' AND c.status != 'future' AND c.balance > 0.005 GROUP BY c.user_id",
                           -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    while (sqlite3_step(st) == SQLITE_ROW) { ContractOwing o; o.user_id = sqlite3_column_int(st, 0); o.name = ColText(st, 1); o.owed = FromCents(sqlite3_column_int64(st, 2)); o.late = FromCents(sqlite3_column_int64(st, 3));
                                             o.past = FromCents(sqlite3_column_int64(st, 4)); o.pastMonths = sqlite3_column_int(st, 5); out.push_back(o); }
    sqlite3_finalize(st); st = nullptr;
    // one installment of each contract something is owed on: its latest one that has come due
    if (sqlite3_prepare_v2(db, "SELECT c.user_id, SUM(CAST(ROUND(c.amount_due*100) AS INTEGER)) FROM charges c JOIN ("
                               "  SELECT contract_id AS k, MAX(charge_date) AS d FROM charges WHERE contract_id IS NOT NULL AND direction = 'in' AND status != 'future' "
                               "  GROUP BY contract_id HAVING MAX(balance) > 0.005) x ON x.k = c.contract_id AND x.d = c.charge_date WHERE c.direction = 'in' GROUP BY c.user_id",
                           -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    while (sqlite3_step(st) == SQLITE_ROW) for (auto& o : out) if (o.user_id == sqlite3_column_int(st, 0)) o.monthly = FromCents(sqlite3_column_int64(st, 1));
    sqlite3_finalize(st);
    return out;
}

bool SqliteConn::refreshDueCharges() {
    return executeQuery("UPDATE charges SET status = 'pending' WHERE status = 'future' AND charge_date <= date('now','localtime');");
}

std::vector<DataConn::Contract> SqliteConn::contractTemplates(int limit) {
    std::vector<int> ids; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT MAX(id) FROM contracts GROUP BY source_type, source_id, label, total, installments ORDER BY MAX(id) DESC LIMIT ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, limit);
    while (sqlite3_step(st) == SQLITE_ROW) ids.push_back(sqlite3_column_int(st, 0));
    sqlite3_finalize(st);
    std::vector<Contract> out; for (int id : ids) out.push_back(getContract(id));
    return out;
}

std::vector<std::pair<int, std::string>> SqliteConn::topContractPackages(int limit) {
    std::vector<std::pair<int, std::string>> out;
    std::map<int, int> uses; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT source_id, COUNT(*) FROM contracts WHERE source_type = 'package' GROUP BY source_id", -1, &st, nullptr);
    while (sqlite3_step(st) == SQLITE_ROW) uses[sqlite3_column_int(st, 0)] = sqlite3_column_int(st, 1);
    sqlite3_finalize(st);
    auto all = getMasterServices();
    std::stable_sort(all.begin(), all.end(), [&](const MasterService& a, const MasterService& b) { return uses[a.id] > uses[b.id]; });
    for (auto& m : all) { if ((int)out.size() >= limit) break; out.push_back({m.id, m.label}); }
    return out;
}

// --- ATTACHMENTS ------------------------------------------------------------------------------------------
static std::string LowerExt(const std::string& path) {
    std::string e = std::filesystem::path(path).extension().string();
    for (auto& c : e) c = (char)std::tolower((unsigned char)c);
    return e;
}
static std::string KindOf(const std::string& ext) {
    static const char* img[] = { ".jpg", ".jpeg", ".png", ".bmp", ".gif", ".tga", ".psd", ".pnm", ".ppm" };
    static const char* vid[] = { ".mp4", ".mov", ".m4v", ".avi", ".mkv", ".webm", ".3gp", ".wmv", ".mpg", ".mpeg" };
    for (auto* e : img) if (ext == e) return "image";
    for (auto* e : vid) if (ext == e) return "video";
    if (ext == ".pdf") return "pdf";
    return "other";
}

// SHA-256 of a file, read in 1 MB chunks (videos can be large)
static std::string FileSha256(const std::string& path, long long& size) {
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in) return "";
    Sha256 h; std::vector<char> buf(1 << 20); size = 0;
    while (in) {
        in.read(buf.data(), (std::streamsize)buf.size());
        std::streamsize got = in.gcount();
        if (got <= 0) break;
        h.Update(buf.data(), (size_t)got); size += got;
    }
    return h.HexDigest();
}

int SqliteConn::addAttachment(const std::string& entity, int entityId, const std::string& sourcePath, const std::string& note) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_regular_file(fs::u8path(sourcePath), ec)) { lastError_ = "Το αρχείο δεν βρέθηκε: " + sourcePath; return -1; }
    long long size = 0;
    std::string hash = FileSha256(sourcePath, size);
    if (hash.empty()) { lastError_ = "Το αρχείο δεν διαβάζεται: " + sourcePath; return -1; }
    std::string ext = LowerExt(sourcePath);
    std::string rel = "attachments/" + hash.substr(0, 2) + "/" + hash + ext;
    fs::path base = fs::path(dbPath_).parent_path();
    fs::path dst = base / fs::u8path(rel);
    fs::create_directories(dst.parent_path(), ec);
    if (!fs::exists(dst, ec)) {
        fs::copy_file(fs::u8path(sourcePath), dst, ec);
        if (ec) { lastError_ = "Αποτυχία αντιγραφής του αρχείου: " + ec.message(); return -1; }
    }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO attachments (entity, entity_id, sha256, file_name, kind, size_bytes, stored_path, note) VALUES (?,?,?,?,?,?,?,?)", -1, &st, nullptr);
    std::string name = fs::u8path(sourcePath).filename().u8string();
    std::string kind = KindOf(ext);
    sqlite3_bind_text(st, 1, entity.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 2, entityId);
    sqlite3_bind_text(st, 3, hash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 5, kind.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 6, size);
    sqlite3_bind_text(st, 7, rel.c_str(), -1, SQLITE_TRANSIENT);
    if (note.empty()) sqlite3_bind_null(st, 8); else sqlite3_bind_text(st, 8, note.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? (int)sqlite3_last_insert_rowid(db) : -1;
}

std::vector<Attachment> SqliteConn::getAttachments(const std::string& entity, int entityId, bool includeRemoved) {
    std::vector<Attachment> out;
    sqlite3_stmt* st = nullptr;
    std::string sql = "SELECT id, entity, entity_id, sha256, file_name, kind, size_bytes, stored_path, COALESCE(note,''), "
                      "COALESCE(datetime(created_at,'localtime'),''), COALESCE(datetime(removed_at,'localtime'),''), COALESCE(removed_reason,'') "
                      "FROM attachments WHERE entity = ? AND entity_id = ?";
    if (!includeRemoved) sql += " AND removed_at IS NULL";
    sql += " ORDER BY id";
    sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr);
    sqlite3_bind_text(st, 1, entity.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 2, entityId);
    auto txt = [&](int c) { const unsigned char* t = sqlite3_column_text(st, c); return std::string(t ? (const char*)t : ""); };
    while (sqlite3_step(st) == SQLITE_ROW) {
        Attachment a;
        a.id = sqlite3_column_int(st, 0); a.entity = txt(1); a.entity_id = sqlite3_column_int(st, 2); a.sha256 = txt(3);
        a.file_name = txt(4); a.kind = txt(5); a.size_bytes = sqlite3_column_int64(st, 6); a.stored_path = txt(7);
        a.note = txt(8); a.created_at = txt(9); a.removed_at = txt(10); a.removed_reason = txt(11);
        out.push_back(a);
    }
    sqlite3_finalize(st);
    return out;
}

bool SqliteConn::removeAttachment(int id, const std::string& reason) {
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "UPDATE attachments SET removed_at = datetime('now'), removed_reason = ? WHERE id = ?", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, reason.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 2, id);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE;
}

std::string SqliteConn::attachmentFullPath(const Attachment& a) {
    return (std::filesystem::path(dbPath_).parent_path() / std::filesystem::u8path(a.stored_path)).u8string();
}

// --- ΚΟΙΝΟΧΡΗΣΤΑ: a cost split across a collection of apartments ------------------------------------------
std::vector<JointService> SqliteConn::getJointCatalog(bool includeInactive) {
    std::vector<JointService> out;
    sqlite3_stmt* st = nullptr;
    std::string sql = "SELECT j.id, s.id, s.label, s.extra_notes, s.created_at, j.kind, j.active FROM joint_services j "
                      "JOIN services s ON s.id = j.service_id";
    if (!includeInactive) sql += " WHERE j.active = 1";
    sql += " ORDER BY s.label";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    while (sqlite3_step(st) == SQLITE_ROW) {
        JointService j;
        j.id = sqlite3_column_int(st, 0);
        j.service.id = sqlite3_column_int(st, 1);
        j.service.label = ColText(st, 2); j.service.extra_notes = ColText(st, 3); j.service.created_at = ColText(st, 4);
        j.kind = ColText(st, 5); j.active = sqlite3_column_int(st, 6) != 0;
        out.push_back(j);
    }
    sqlite3_finalize(st);
    for (auto& j : out) { j.service.suggested_price = priceOf(j.service.id); j.service.cost_price = costOf(j.service.id); tagOf(j.service); j.service.code = codeOf(j.service.id); }
    return out;
}

int SqliteConn::addJointService(const Service& s, const std::string& kind) {
    if (s.label.empty()) { lastError_ = "Η κοινόχρηστη υπηρεσία χρειάζεται όνομα."; return -1; }
    Service in = s;
    if (in.suggested_price <= 0.0) in.suggested_price = 0.01;   // services carry a price hint; the real total is asked when charging
    if (!savepoint("joint_svc")) return -1;
    int sid = addServiceGetId(-1, in);
    if (sid < 0) { if (lastError_.empty()) lastError_ = sqlite3_errmsg(db); rollbackTo("joint_svc"); return -1; }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO joint_services (service_id, kind) VALUES (?, ?)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, sid);
    sqlite3_bind_text(st, 2, kind.empty() ? "equal" : kind.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { rollbackTo("joint_svc"); return -1; }
    int id = (int)sqlite3_last_insert_rowid(db);
    if (!release("joint_svc")) { rollbackTo("joint_svc"); return -1; }
    return id;
}

bool SqliteConn::editJointService(int id, const Service& s, const std::string& kind, bool active) {
    int sid = -1;
    {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT service_id FROM joint_services WHERE id = ?", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, id);
        if (sqlite3_step(st) == SQLITE_ROW) sid = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    if (sid < 0) { lastError_ = "Η κοινόχρηστη υπηρεσία δεν υπάρχει."; return false; }
    if (!savepoint("joint_svc_edit")) return false;
    Service in = s;
    if (in.suggested_price <= 0.0) in.suggested_price = 0.01;
    bool ok = editService(sid, in);
    if (ok) {
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "UPDATE joint_services SET kind = ?, active = ? WHERE id = ?", -1, &st, nullptr);
        sqlite3_bind_text(st, 1, kind.empty() ? "equal" : kind.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 2, active ? 1 : 0);
        sqlite3_bind_int(st, 3, id);
        ok = sqlite3_step(st) == SQLITE_DONE;
        if (!ok) lastError_ = sqlite3_errmsg(db);
        sqlite3_finalize(st);
    }
    if (!ok) { rollbackTo("joint_svc_edit"); return false; }
    return release("joint_svc_edit");
}

int SqliteConn::chargeJoint(const JointOp& opIn, const std::vector<JointLine>& lines, const std::vector<JointShare>& shares, double costTotal, int costPartnerId, double costPaid, const Receipt* receipt) {
    JointOp op = opIn;
    long long total = ToCents(op.total);
    // costs per service when every line carries its own, otherwise one cost spread by the lines' totals
    bool perLineCost = !lines.empty(); long long perLineSum = 0;
    for (auto& l : lines) { if (l.cost < 0) perLineCost = false; else perLineSum += ToCents(l.cost); }
    if (perLineCost) costTotal = FromCents(perLineSum);
    bool perLinePaid = perLineCost; long long perLinePaidSum = 0;                      // every line says how much of its cost is paid
    for (auto& l : lines) { if (l.costPaid < 0) perLinePaid = false; else perLinePaidSum += std::min(ToCents(l.costPaid), ToCents(l.cost)); }
    if (perLinePaid) costPaid = FromCents(perLinePaidSum);
    auto refuse = [&](const std::string& why) { lastError_ = why; return -1; };
    if (total <= 0) return refuse("Το ποσό του κοινόχρηστου πρέπει να είναι μεγαλύτερο από 0.");
    if (op.label.empty()) return refuse("Η κοινόχρηστη χρέωση χρειάζεται περιγραφή.");
    if (op.op_date.size() != 10) return refuse("Μη έγκυρη ημερομηνία χρέωσης.");
    long long linesSum = 0;
    for (auto& l : lines) { if (l.service_id <= 0 || ToCents(l.total) < 0) return refuse("Μη έγκυρη γραμμή χρέωσης."); linesSum += ToCents(l.total); }
    if (lines.empty() || linesSum != total) return refuse("Οι γραμμές της χρέωσης δεν αθροίζουν στο σύνολο.");
    long long sharesSum = 0; int nIncluded = 0;
    std::set<std::pair<int,int>> seen;
    const int wholeUser = op.building_id > 0 ? buildingClientId(op.building_id) : -1;      // the building itself, as one payer
    auto isWhole = [&](const JointShare& sh) { return sh.apartment_id <= 0 && wholeUser > 0 && sh.user_id == wholeUser; };
    for (auto& sh : shares) {
        if (sh.apartment_id <= 0 && !isWhole(sh)) return refuse("Κάθε μερίδιο χρειάζεται διαμέρισμα.");
        if (!seen.insert({sh.apartment_id, sh.user_id}).second) return refuse("Το ίδιο διαμέρισμα/ένοικος εμφανίζεται δύο φορές.");
        if (sh.included) {
            if (sh.user_id <= 0) return refuse("Μερίδιο χωρίς ένοικο δεν μπορεί να χρεωθεί.");
            if (ToCents(sh.amount) <= 0) return refuse("Κάθε μερίδιο που χρεώνεται πρέπει να είναι μεγαλύτερο από 0.");
            if (ToCents(sh.paid) < 0 || ToCents(sh.paid) > ToCents(sh.amount)) return refuse("Το ποσό που πληρώθηκε δεν μπορεί να ξεπερνά το μερίδιο.");
            sharesSum += ToCents(sh.amount); nIncluded++;
        } else if (sh.exclude_reason.find_first_not_of(" \t") == std::string::npos) {
            return refuse("Κάθε εξαίρεση χρειάζεται αιτιολογία.");
        }
    }
    if (nIncluded == 0) return refuse("Δεν επιλέχθηκε κανένα διαμέρισμα για χρέωση.");
    if (sharesSum != total)
        return refuse("Τα μερίδια αθροίζουν " + FormatMoney(FromCents(sharesSum)) + " € αντί για " + FormatMoney(op.total) +
                      " €. Το κοινόχρηστο μοιράζεται, δεν πολλαπλασιάζεται.");

    if (ToCents(costTotal) < 0 || (costPaid >= 0 && ToCents(costPaid) > ToCents(costTotal))) return refuse("Το πληρωμένο κόστος δεν μπορεί να ξεπερνά το κόστος.");
    if (!savepoint("joint_charge")) return -1;
    auto fail = [&]() { rollbackTo("joint_charge"); lastError_ = "Δεν αποθηκεύτηκε τίποτα: " + lastError_; return -1; };
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO payment_batches (label) VALUES (?)", -1, &st, nullptr);
    std::string batchLabel = "Κοινόχρηστο: " + op.label;
    sqlite3_bind_text(st, 1, batchLabel.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
    int batchId = (int)sqlite3_last_insert_rowid(db);

    // what it cost us: its own batch, remembered in the operation's params (the operation itself never changes afterwards)
    int costBatch = -1; long long costC = ToCents(costTotal);
    if (costC > 0) {
        sqlite3_prepare_v2(db, "INSERT INTO payment_batches (label) VALUES (?)", -1, &st, nullptr);
        std::string cl = "Κόστος κοινοχρήστου: " + op.label;
        sqlite3_bind_text(st, 1, cl.c_str(), -1, SQLITE_TRANSIENT);
        rc = sqlite3_step(st); sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
        costBatch = (int)sqlite3_last_insert_rowid(db);
        std::string pj = op.params_json.empty() ? "{}" : op.params_json;
        size_t close = pj.find_last_of('}');
        std::string extra = "\"cost_batch\": " + std::to_string(costBatch);
        if (close == std::string::npos) pj = "{" + extra + "}";
        else {
            bool empty = pj.find_first_not_of(" \t\r\n{", 0) == close;
            pj.insert(close, (empty ? "" : ", ") + extra);
        }
        op.params_json = pj;
    }

    sqlite3_prepare_v2(db, "INSERT INTO joint_ops (building_id, source_type, source_id, kind, label, total, op_date, params_json, note, batch_id) "
                           "VALUES (?,?,?,?,?,?,?,?,?,?)", -1, &st, nullptr);
    if (op.building_id > 0) sqlite3_bind_int(st, 1, op.building_id); else sqlite3_bind_null(st, 1);
    sqlite3_bind_text(st, 2, op.source_type.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 3, op.source_id);
    sqlite3_bind_text(st, 4, op.kind.empty() ? "equal" : op.kind.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 5, op.label.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 6, FromCents(total));
    sqlite3_bind_text(st, 7, op.op_date.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 8, op.params_json.empty() ? "{}" : op.params_json.c_str(), -1, SQLITE_TRANSIENT);
    if (op.note.empty()) sqlite3_bind_null(st, 9); else sqlite3_bind_text(st, 9, op.note.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 10, batchId);
    rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
    int opId = (int)sqlite3_last_insert_rowid(db);

    int y = std::atoi(op.op_date.substr(0, 4).c_str()), m = std::atoi(op.op_date.substr(5, 2).c_str()), d = std::atoi(op.op_date.substr(8, 2).c_str());
    for (auto& sh : shares) {
      if (!isWhole(sh)) {          // the building as one has no apartment: only its charges, no joint_shares row
        sqlite3_prepare_v2(db, "INSERT INTO joint_shares (op_id, apartment_id, user_id, amount, included, exclude_reason) VALUES (?,?,?,?,?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, opId);
        sqlite3_bind_int(st, 2, sh.apartment_id);
        if (sh.user_id > 0) sqlite3_bind_int(st, 3, sh.user_id); else sqlite3_bind_null(st, 3);
        sqlite3_bind_double(st, 4, sh.included ? RoundMoney(sh.amount) : 0.0);
        sqlite3_bind_int(st, 5, sh.included ? 1 : 0);
        if (sh.included || sh.exclude_reason.empty()) sqlite3_bind_null(st, 6); else sqlite3_bind_text(st, 6, sh.exclude_reason.c_str(), -1, SQLITE_TRANSIENT);
        rc = sqlite3_step(st); sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
      }
        if (!sh.included) continue;

        // the share is spread over the lines in proportion to their totals, in cents, remainder to the first lines
        long long shareC = ToCents(sh.amount), given = 0;
        std::vector<long long> parts(lines.size());
        for (size_t i = 0; i < lines.size(); i++) { parts[i] = shareC * ToCents(lines[i].total) / total; given += parts[i]; }
        for (size_t i = 0; given < shareC; i = (i + 1) % lines.size())
            if (ToCents(lines[i].total) > 0) { parts[i]++; given++; }
        std::vector<int> cids(lines.size(), -1);
        for (size_t i = 0; i < lines.size(); i++) {
            if (parts[i] <= 0) continue;
            Payment p;
            p.service_id = lines[i].service_id; p.user_id = sh.user_id; p.apartment_id = sh.apartment_id;
            p.year = y; p.month = m; p.day = d;
            p.amount_due = FromCents(parts[i]); p.amount_paid = 0.0;
            p.status = "pending"; p.direction = "in";
            { char pct[32]; std::snprintf(pct, sizeof(pct), "%.1f", total > 0 ? 100.0 * (double)shareC / (double)total : 0.0);
              p.notes = "Κοινόχρηστο: " + op.label + " · μερίδιο " + FormatMoney(sh.amount) + " από " + FormatMoney(op.total) + " (" + pct + "%)"; }
            cids[i] = insertCharge(p, batchId);
            if (cids[i] < 0) return fail();
        }
        // what this resident already paid (0 = owes it all): one payment, spread over the lines in proportion
        long long paidC = ToCents(sh.paid);
        if (paidC > 0) {
            std::vector<long long> pp(lines.size(), 0); long long gv = 0;
            for (size_t i = 0; i < lines.size(); i++) { pp[i] = std::min(parts[i], paidC * parts[i] / shareC); gv += pp[i]; }
            for (size_t i = 0; gv < paidC && i < lines.size() * 2; i++) { size_t k = i % lines.size(); if (pp[k] < parts[k]) { pp[k]++; gv++; } }
            MoneyPayment mp; mp.user_id = sh.user_id; mp.direction = "in"; mp.amount = FromCents(paidC); mp.batch_id = batchId; mp.pay_date = op.op_date;
            if (receipt) { mp.method = receipt->method; mp.reference = receipt->bank_ref; }
            int mid = insertMoney(mp);
            if (mid < 0) return fail();
            for (size_t i = 0; i < lines.size(); i++) {
                if (pp[i] <= 0) continue;
                if (!allocate(mid, cids[i], FromCents(pp[i]))) return fail();
                if (pp[i] == parts[i] && !executeQuery("UPDATE charges SET status = 'paid' WHERE id = " + std::to_string(cids[i]) + ";")) return fail();
            }
            if (receipt) { Receipt rr = *receipt; rr.user_id = sh.user_id; if (issueReceiptInTx(rr, {mid}) < 0) return fail(); }      // one receipt per resident, tied to his payment (after the allocations: they lock)
        }
    }
    const long long costPaidC = costPaid < 0 ? costC : ToCents(costPaid);      // the rest is what we still owe
    if (costC > 0) {                      // one line per charged line, spread by their totals; paid (all, some, none) as given
        std::vector<long long> parts(lines.size());
        long long given = 0;
        if (perLineCost) { for (size_t i = 0; i < lines.size(); i++) parts[i] = ToCents(lines[i].cost); }
        else {
            for (size_t i = 0; i < lines.size(); i++) { parts[i] = costC * ToCents(lines[i].total) / total; given += parts[i]; }
            for (size_t i = 0; given < costC; i = (i + 1) % lines.size()) if (ToCents(lines[i].total) > 0) { parts[i]++; given++; }
        }
        long long payLeft = costPaidC;                                               // what we paid fills the lines in order, the rest we owe
        for (size_t i = 0; i < lines.size(); i++) {
            if (parts[i] <= 0) continue;
            long long paidPart = perLinePaid ? std::min(ToCents(lines[i].costPaid), parts[i]) : std::min(payLeft, parts[i]);
            if (!perLinePaid) payLeft -= paidPart;
            Payment p;
            p.service_id = lines[i].service_id; p.user_id = -1; p.apartment_id = -1;
            p.year = y; p.month = m; p.day = d;
            p.amount_due = FromCents(parts[i]); p.amount_paid = 0.0;
            p.status = paidPart == parts[i] ? "paid" : "pending"; p.direction = "out"; p.partner_id = lines[i].partner > -2 ? lines[i].partner : costPartnerId;
            p.notes = "Κόστος κοινοχρήστου: " + op.label;
            int cid = insertCharge(p, costBatch);
            if (cid < 0) return fail();
            if (paidPart > 0) {
                MoneyPayment mp; mp.user_id = -1; mp.direction = "out"; mp.amount = FromCents(paidPart); mp.batch_id = costBatch;
                mp.pay_date = op.op_date;
                int mid = insertMoney(mp);
                if (mid < 0 || !allocate(mid, cid, FromCents(paidPart))) return fail();
            }
        }
    }
    if (!release("joint_charge")) return fail();
    return opId;
}

double SqliteConn::getJointOpCost(int opId) {
    sqlite3_stmt* st = nullptr; double v = 0.0;
    sqlite3_prepare_v2(db, "SELECT COALESCE(SUM(CAST(ROUND(c.amount_due*100) AS INTEGER)), 0) FROM charges c WHERE c.direction = 'out' AND c.batch_id = "
                           "(SELECT CAST(json_extract(params_json, '$.cost_batch') AS INTEGER) FROM joint_ops WHERE id = ?)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, opId);
    if (sqlite3_step(st) == SQLITE_ROW) v = FromCents(sqlite3_column_int64(st, 0));
    sqlite3_finalize(st);
    return v;
}

static const char* kJointOpCols =
    "o.id, COALESCE(o.building_id, -1), o.source_type, o.source_id, o.kind, o.label, o.total, o.op_date, o.params_json, "
    "COALESCE(o.note,''), o.batch_id, datetime(o.created_at,'localtime'), COALESCE(b.address,''), "
    "(SELECT COUNT(*) FROM joint_shares s WHERE s.op_id = o.id AND s.included = 1), "
    "(SELECT COUNT(*) FROM joint_shares s WHERE s.op_id = o.id AND s.included = 0), "
    "(SELECT COALESCE(SUM(CASE c.direction WHEN 'out' THEN -1 ELSE 1 END * CAST(ROUND(c.amount_paid*100) AS INTEGER)), 0) FROM charges c WHERE c.batch_id = o.batch_id) ";

static JointOp ReadJointOp(sqlite3_stmt* st) {
    JointOp o;
    o.id = sqlite3_column_int(st, 0); o.building_id = sqlite3_column_int(st, 1);
    o.source_type = ColText(st, 2); o.source_id = sqlite3_column_int(st, 3); o.kind = ColText(st, 4);
    o.label = ColText(st, 5); o.total = RoundMoney(sqlite3_column_double(st, 6)); o.op_date = ColText(st, 7);
    o.params_json = ColText(st, 8); o.note = ColText(st, 9); o.batch_id = sqlite3_column_int(st, 10);
    o.created_at = ColText(st, 11); o.building_address = ColText(st, 12);
    o.included = sqlite3_column_int(st, 13); o.excluded = sqlite3_column_int(st, 14);
    o.paid = FromCents(sqlite3_column_int64(st, 15));
    return o;
}

std::vector<JointOp> SqliteConn::getJointOps(int buildingId, int offset, int limit) {
    std::vector<JointOp> out;
    std::string sql = std::string("SELECT ") + kJointOpCols + "FROM joint_ops o LEFT JOIN buildings b ON b.id = o.building_id ";
    if (buildingId > 0) sql += "WHERE o.building_id = ?1 ";
    sql += "ORDER BY o.op_date DESC, o.id DESC LIMIT ?2 OFFSET ?3";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    if (buildingId > 0) sqlite3_bind_int(st, 1, buildingId);
    sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadJointOp(st));
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countJointOps(int buildingId) {
    sqlite3_stmt* st = nullptr; int n = 0;
    sqlite3_prepare_v2(db, buildingId > 0 ? "SELECT COUNT(*) FROM joint_ops WHERE building_id = ?" : "SELECT COUNT(*) FROM joint_ops", -1, &st, nullptr);
    if (buildingId > 0) sqlite3_bind_int(st, 1, buildingId);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

JointOp SqliteConn::getJointOpById(int id) {
    JointOp o;
    std::string sql = std::string("SELECT ") + kJointOpCols + "FROM joint_ops o LEFT JOIN buildings b ON b.id = o.building_id WHERE o.id = ?";
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr);
    sqlite3_bind_int(st, 1, id);
    if (sqlite3_step(st) == SQLITE_ROW) o = ReadJointOp(st);
    sqlite3_finalize(st);
    return o;
}

static const char* kJointShareSql =
    "SELECT s.id, s.op_id, s.apartment_id, COALESCE(s.user_id, -1), s.amount, s.included, COALESCE(s.exclude_reason,''), "
    "       COALESCE(a.label,''), COALESCE(u.full_name,''), "
    "       (SELECT COALESCE(SUM(CASE c.direction WHEN 'out' THEN -1 ELSE 1 END * CAST(ROUND(c.amount_paid*100) AS INTEGER)), 0) FROM charges c "
    "        WHERE c.batch_id = o.batch_id AND c.apartment_id = s.apartment_id AND c.user_id IS s.user_id) "      // and what it had given through the building, before the month was analysed
    "       + COALESCE((SELECT CAST(ROUND(w.paid*100) AS INTEGER) FROM monthly_bills wb JOIN bill_whole_paid w ON w.bill_id = wb.id WHERE wb.op_id = s.op_id AND w.apartment_id = s.apartment_id AND w.user_id = s.user_id), 0) AS paidc, "
    "       o.label, o.op_date, COALESCE(b.address,''), o.total, "
    "       (SELECT COALESCE(SUM(CAST(ROUND(x.balance*100) AS INTEGER)), 0) FROM charges x WHERE x.direction = 'out' "
    "          AND x.batch_id = CAST(json_extract(o.params_json, '$.cost_batch') AS INTEGER)) AS costowc "
    "FROM joint_shares s JOIN joint_ops o ON o.id = s.op_id "
    "LEFT JOIN apartments a ON a.id = s.apartment_id LEFT JOIN users u ON u.id = s.user_id "
    "LEFT JOIN buildings b ON b.id = o.building_id ";

static std::vector<JointShare> ReadJointShares(sqlite3_stmt* st) {
    std::vector<JointShare> out;
    while (sqlite3_step(st) == SQLITE_ROW) {
        JointShare s;
        s.id = sqlite3_column_int(st, 0); s.op_id = sqlite3_column_int(st, 1); s.apartment_id = sqlite3_column_int(st, 2);
        s.user_id = sqlite3_column_int(st, 3); s.amount = RoundMoney(sqlite3_column_double(st, 4));
        s.included = sqlite3_column_int(st, 5) != 0; s.exclude_reason = ColText(st, 6);
        s.apartment_label = ColText(st, 7); s.user_name = ColText(st, 8); s.paid = FromCents(sqlite3_column_int64(st, 9));
        s.op_label = ColText(st, 10); s.op_date = ColText(st, 11); s.building_address = ColText(st, 12);
        s.op_total = RoundMoney(sqlite3_column_double(st, 13)); s.op_cost_owed = FromCents(sqlite3_column_int64(st, 14));
        out.push_back(s);
    }
    sqlite3_finalize(st);
    return out;
}

std::vector<JointShare> SqliteConn::getJointShares(int opId) {
    sqlite3_stmt* st = nullptr;
    std::string sql = std::string(kJointShareSql) + "WHERE s.op_id = ? ORDER BY s.included DESC, a.label, s.id";
    sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr);
    sqlite3_bind_int(st, 1, opId);
    return ReadJointShares(st);
}


std::vector<int> SqliteConn::getJointOpCharges(int opId) {
    std::vector<int> out;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT c.id FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id WHERE o.id = ? ORDER BY c.id", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, opId);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(sqlite3_column_int(st, 0));
    sqlite3_finalize(st);
    return out;
}

// --- INSTALLMENT PLANS -----------------------------------------------------------------------------------------
// ---------------------------------------------------------------------------------------------------------
// Business figures: profit, what is owed, how well clients pay, partners. All read-only except the partners.
// "Joint" charges are the ones in a joint operation's batch (the residents' shares) or in its cost batch.
// ---------------------------------------------------------------------------------------------------------
namespace {
const char* kIsJointCharge =
    "(COALESCE(c.batch_id,-1) IN (SELECT batch_id FROM joint_ops) OR "
    " COALESCE(c.batch_id,-1) IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops "
    "                              WHERE json_extract(params_json,'$.cost_batch') IS NOT NULL))";

// ORDER BY from a SortSpec over `names` (column index -> SQL expression); ties by `fallback`
std::string OrderBy(const SortSpec& sort, const std::vector<std::string>& names, const std::string& fallback) {
    std::string o;
    for (auto& [col, asc] : sort) {
        if (col < 0 || col >= (int)names.size()) continue;
        o += (o.empty() ? " ORDER BY " : ", ") + names[col] + (asc ? " ASC" : " DESC");
    }
    o += (o.empty() ? " ORDER BY " : ", ") + fallback;
    return o;
}
} // namespace


DataConn::HomeFigures SqliteConn::homeFigures(int scope, const std::string& fromDate, const std::string& toDate) {
    HomeFigures h;
    std::string sql = std::string(
        "SELECT TOTAL(CASE WHEN c.direction='in' THEN 1 END), "
        "TOTAL(CASE WHEN c.direction='in'  THEN ") + C("c.amount_due") + " END), "
        "TOTAL(CASE WHEN c.direction='in'  THEN " + C("c.amount_paid") + " END), "
        "TOTAL(CASE WHEN c.direction='in'  AND c.balance > 0.005 THEN " + C("c.balance") + " END), "
        "TOTAL(CASE WHEN c.direction='out' THEN " + C("c.amount_due") + " END), "
        "TOTAL(CASE WHEN c.direction='out' THEN " + C("c.amount_paid") + " END), "
        "TOTAL(CASE WHEN c.direction='in'  AND c.status = 'future' THEN " + C("c.balance") + " END), "
        "TOTAL(CASE WHEN c.direction='out' AND c.status = 'future' THEN " + C("c.balance") + " END) "
        "FROM charges c WHERE " + (scope == 1 ? "" : "NOT ") + kIsJointCharge;
    if (!fromDate.empty()) sql += " AND c.charge_date >= ?1";
    if (!toDate.empty())   sql += std::string(" AND c.charge_date <= ?") + (fromDate.empty() ? "1" : "2");
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return h; }
    int i = 1;
    if (!fromDate.empty()) sqlite3_bind_text(st, i++, fromDate.c_str(), -1, SQLITE_TRANSIENT);
    if (!toDate.empty())   sqlite3_bind_text(st, i++, toDate.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) {
        auto e = [&](int k) { return FromCents((long long)sqlite3_column_double(st, k)); };
        h.charges = (long long)sqlite3_column_double(st, 0);
        h.charged = e(1); h.collected = e(2); h.owed = e(3); h.cost = e(4); h.costPaid = e(5);
        h.scheduledIn = e(6); h.scheduledOut = e(7);
    }
    sqlite3_finalize(st);
    return h;
}

DataConn::CashNow SqliteConn::cashNow() {
    CashNow n;
    PaymentFilter f;
    MoneyTotals t = paymentTotals(f);
    n.moneyIn = t.collected; n.moneyOut = t.paidOut; n.owedIn = t.owedIn; n.owedOut = t.owedOut;
    return n;
}

namespace {
// clients with open charges of their own services
const char* kOwingFrom =
    "FROM charges c JOIN users u ON u.id = c.user_id "
    "WHERE c.direction='in' AND c.balance > 0.005 AND c.status != 'future' AND ";      // a scheduled bill is owed once it falls due
}

std::vector<DataConn::ClientOwing> SqliteConn::pageClientOwings(const std::string& text, const SortSpec& sort, int offset, int limit, bool joint) {
    std::vector<ClientOwing> out;
    std::string sql = std::string("SELECT u.id, u.full_name, SUM(") + C("c.balance") + "), COUNT(*), MIN(c.charge_date) " + kOwingFrom + (joint ? "" : "NOT ") + kIsJointCharge;
    if (!text.empty()) sql += " AND instr(fold(u.full_name), fold(?1)) > 0";
    sql += " GROUP BY u.id" + OrderBy(sort, {"fold(u.full_name)", "SUM(" + C("c.balance") + ")", "COUNT(*)", "MIN(c.charge_date)"}, "fold(u.full_name), u.id") +
           " LIMIT ?" + std::string(text.empty() ? "1" : "2") + " OFFSET ?" + std::string(text.empty() ? "2" : "3");
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    int i = 1;
    if (!text.empty()) sqlite3_bind_text(st, i++, text.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, i++, limit); sqlite3_bind_int(st, i++, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        ClientOwing r;
        r.user_id = sqlite3_column_int(st, 0); r.name = ColText(st, 1);
        r.owing = FromCents(sqlite3_column_int64(st, 2)); r.openCharges = sqlite3_column_int(st, 3); r.oldest = ColText(st, 4);
        out.push_back(r);
    }
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countClientOwings(const std::string& text, double* total, bool joint) {
    std::string sql = std::string("SELECT COUNT(DISTINCT u.id), COALESCE(SUM(") + C("c.balance") + "), 0) " + kOwingFrom + (joint ? "" : "NOT ") + kIsJointCharge;
    if (!text.empty()) sql += " AND instr(fold(u.full_name), fold(?1)) > 0";
    sqlite3_stmt* st = nullptr; int n = 0;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return 0; }
    if (!text.empty()) sqlite3_bind_text(st, 1, text.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) { n = sqlite3_column_int(st, 0); if (total) *total = FromCents(sqlite3_column_int64(st, 1)); }
    sqlite3_finalize(st);
    return n;
}

static std::string PartnerJobSelect();
static DataConn::PartnerJob ReadPartnerJob(sqlite3_stmt* st);

std::vector<DataConn::QualityRow> SqliteConn::clientQuality(int userId, const std::string& fromDate, const std::string& toDate) {
    std::vector<QualityRow> out;
    std::map<int, size_t> at;
    const std::string where = " AND (?1 = 0 OR c.user_id = ?1) AND (?2 = '' OR c.charge_date >= ?2) AND (?3 = '' OR c.charge_date <= ?3) ";
    auto bindAll = [&](sqlite3_stmt* st) { sqlite3_bind_int(st, 1, userId); sqlite3_bind_text(st, 2, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, toDate.c_str(), -1, SQLITE_TRANSIENT); };
    auto rowOf = [&](int uid, const std::string& name) -> QualityRow& {
        auto it = at.find(uid);
        if (it == at.end()) { it = at.emplace(uid, out.size()).first; out.emplace_back(); out.back().user_id = uid; out.back().name = name; }
        return out[it->second];
    };
    std::string sql = std::string(
        "SELECT c.user_id, u.full_name, c.direction, ") + kIsJointCharge + ", " + C("c.amount_due") + ", " + C("c.balance") + ", "
        "(SELECT julianday(MAX(m.pay_date)) - julianday(c.charge_date) FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = c.id), "
        "julianday('now','localtime') - julianday(c.charge_date) "
        "FROM charges c JOIN users u ON u.id = c.user_id WHERE c.status != 'future' AND COALESCE(u.resident, 0) = 0" + where + "ORDER BY c.user_id";   // residents are not rated
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    bindAll(st);
    while (sqlite3_step(st) == SQLITE_ROW) {
        QualityRow& q = rowOf(sqlite3_column_int(st, 0), ColText(st, 1));
        bool isOut = ColText(st, 2) == "out", joint = sqlite3_column_int(st, 3) != 0;
        double due = FromCents(sqlite3_column_int64(st, 4)), bal = FromCents(sqlite3_column_int64(st, 5));
        double days = sqlite3_column_type(st, 6) == SQLITE_NULL ? 0.0 : std::max(0.0, sqlite3_column_double(st, 6));
        double age = std::max(0.0, sqlite3_column_double(st, 7));
        if (isOut) { if (!joint) q.cost += due; continue; }
        bool settled = bal <= 0.005 && due > 0.0;
        double open = std::max(0.0, bal);
        double openW = open * std::exp2(-(age + 30.0) / 30.0);          // unpaid: as if paid 30 days from today
        const bool late = open > 0.005 && age > 30.0;
        if (joint) {
            q.chargesJoint++; q.incomeJoint += due;
            if (late) { q.overdueJoint += open; q.dueJoint += open; }
            if (settled) { q.paidAmtJoint += due; q.daysJoint += due * days; } else q.openJoint += open;
            q.idxDenJoint += open; q.idxNumJoint += openW;
        } else {
            q.chargesClient++; q.income += due;
            if (late) { q.overdueClient += open; q.dueClient += open; }
            if (settled) { q.paidAmtClient += due; q.daysClient += due * days; } else q.openClient += open;
            q.idxDenClient += open; q.idxNumClient += openW;
        }
    }
    sqlite3_finalize(st);
    // every payment made on a charge, with its own amount and delay (the speed index counts all of them)
    sql = std::string("SELECT c.user_id, u.full_name, ") + kIsJointCharge + ", " + C("a.amount") + ", julianday(m.pay_date) - julianday(c.charge_date) "
          "FROM allocations a JOIN charges c ON c.id = a.charge_id JOIN payments m ON m.id = a.payment_id JOIN users u ON u.id = c.user_id "
          "WHERE c.direction = 'in' AND c.status != 'future' AND COALESCE(u.resident, 0) = 0" + where;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    bindAll(st);
    while (sqlite3_step(st) == SQLITE_ROW) {
        QualityRow& q = rowOf(sqlite3_column_int(st, 0), ColText(st, 1));
        double amt = FromCents(sqlite3_column_int64(st, 3)), d = std::max(0.0, sqlite3_column_double(st, 4)), w = amt * std::exp2(-d / 30.0);
        if (sqlite3_column_int(st, 2) != 0) { q.idxDenJoint += amt; q.idxNumJoint += w; q.dueJoint += amt; if (d <= 30.0) q.onTimeJoint += amt; }
        else { q.idxDenClient += amt; q.idxNumClient += w; q.dueClient += amt; if (d <= 30.0) q.onTimeClient += amt; }
    }
    sqlite3_finalize(st);
    return out;
}

// --- one client's own services, one apartment's / client's shares, the money side of one charge -------------------
static void BindText(sqlite3_stmt* st, int i, const std::string& s);
static std::string IdListSql(const std::vector<int>& ids) { std::string s; for (int i : ids) s += (s.empty() ? "" : ",") + std::to_string(i); return s; }

std::vector<DataConn::ClientChargeRow> SqliteConn::pageClientCharges(int userId, const std::string& fromDate, const std::string& toDate, const SortSpec& sort, int offset, int limit, const std::vector<int>& serviceIds) {
    return chargeRowsWhere(serviceIds.empty() ? std::string() : " AND c.service_id IN (" + IdListSql(serviceIds) + ")", userId, fromDate, toDate, sort, offset, limit);
}
std::vector<std::pair<int, std::string>> SqliteConn::recentChargedClients(int limit) {
    std::vector<std::pair<int, std::string>> out; sqlite3_stmt* st = nullptr;
    const char* sql =
        "SELECT c.user_id, MAX(c.charge_date) AS last FROM charges c JOIN users u ON u.id = c.user_id "
        "WHERE c.direction = 'in' AND c.status != 'future' AND COALESCE(u.resident, 0) = 0 "
        "AND NOT EXISTS (SELECT 1 FROM user_deletions d WHERE d.user_id = u.id) "
        "GROUP BY c.user_id ORDER BY last DESC, MAX(c.id) DESC LIMIT ?";
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, limit);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back({ sqlite3_column_int(st, 0), ColText(st, 1) });
    sqlite3_finalize(st);
    return out;
}

std::vector<DataConn::ClientChargeRow> SqliteConn::entityCharges(int serviceId, int packageId, const std::string& fromDate, const std::string& toDate, bool withContracts) {
    std::string cond;          // ids are integers: written into the SQL as numbers, never text
    if (serviceId > 0) {
        cond = " AND c.service_id = " + std::to_string(serviceId) + (withContracts ? "" : " AND c.contract_id IS NULL");
        auto rows = chargeRowsWhere(cond, 0, fromDate, toDate, SortSpec{}, 0, 1000000);
        if (withContracts) {   // final-sum contracts told later they were (partly) for this service: its share of their total and of what came in
            sqlite3_stmt* st = nullptr;
            const char* q = "SELECT ct.id, ct.start_date, COALESCE(u.full_name,''), ct.label, CAST(ROUND(x.amount*100) AS INTEGER), CAST(ROUND(ct.total*100) AS INTEGER), "
                            "  COALESCE((SELECT SUM(CAST(ROUND(y.amount_paid*100) AS INTEGER)) FROM charges y WHERE y.contract_id = ct.id AND y.direction = 'in'),0), "
                            "  COALESCE((SELECT MIN(y.id) FROM charges y WHERE y.contract_id = ct.id AND y.direction = 'in'),-1), COALESCE(s.label,'') "
                            "FROM contract_service_split x JOIN contracts ct ON ct.id = x.contract_id LEFT JOIN users u ON u.id = ct.user_id LEFT JOIN services s ON s.id = x.service_id "
                            "WHERE x.service_id = ?1 AND (?2 = '' OR ct.start_date >= ?2) AND (?3 = '' OR ct.start_date <= ?3)";
            if (sqlite3_prepare_v2(db, q, -1, &st, nullptr) == SQLITE_OK) {
                sqlite3_bind_int(st, 1, serviceId); sqlite3_bind_text(st, 2, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, toDate.c_str(), -1, SQLITE_TRANSIENT);
                while (sqlite3_step(st) == SQLITE_ROW) {
                    ClientChargeRow r; const long long share = sqlite3_column_int64(st, 4), total = sqlite3_column_int64(st, 5), coll = sqlite3_column_int64(st, 6);
                    r.charge_id = sqlite3_column_int(st, 7); r.date = ColText(st, 1); r.client = ColText(st, 2); r.service = ColText(st, 8);
                    r.due = FromCents(share); r.paid = FromCents(total > 0 ? (long long)std::llround((double)coll * (double)share / (double)total) : 0); r.balance = MoneySub(r.due, r.paid);
                    r.status = ToCents(r.balance) <= 0 ? "paid" : "pending"; r.contract = true; r.from = "Μέρος σύμβασης"; r.fromName = ColText(st, 3);
                    rows.push_back(r);
                }
                sqlite3_finalize(st);
            }
        }
        return rows;
    }
    else if (packageId > 0) {
        const std::string pid = std::to_string(packageId);
        cond = " AND ((c.contract_id IS NULL AND c.notes = 'Πακέτο: ' || (SELECT label FROM master_services WHERE id = " + pid + "))" +
               (withContracts ? " OR c.contract_id IN (SELECT id FROM contracts WHERE source_type = 'package' AND source_id = " + pid + ")" : std::string()) + ")";
    } else return {};
    return chargeRowsWhere(cond, 0, fromDate, toDate, SortSpec{}, 0, 1000000);
}
std::vector<DataConn::ClientChargeRow> SqliteConn::chargeRowsWhere(const std::string& cond, int userId, const std::string& fromDate, const std::string& toDate, const SortSpec& sort, int offset, int limit) {
    std::vector<ClientChargeRow> out;
    const std::string sameLines = " c.batch_id IS NOT NULL AND x.batch_id = c.batch_id AND x.direction = 'out' AND x.service_id = c.service_id AND x.user_id IS c.user_id ";
    const std::string cost = "(SELECT COALESCE(SUM(CAST(ROUND(x.amount_due*100) AS INTEGER)), 0) FROM charges x WHERE" + sameLines + ")";
    const std::string costPaid = "(SELECT COALESCE(SUM(CAST(ROUND(x.amount_paid*100) AS INTEGER)), 0) FROM charges x WHERE" + sameLines + ")";
    std::string sql = std::string("SELECT c.id, c.charge_date, COALESCE(s.label,''), c.status, ") + C("c.amount_due") + ", " + C("c.amount_paid") + ", " + C("c.balance") + ", " +
        cost + " AS costc, " + costPaid + " AS costpc, "
        "COALESCE((SELECT o.name FROM offer_uses u JOIN offers o ON o.id = u.offer_id WHERE u.charge_id = c.id LIMIT 1), ''), "
        "COALESCE(cu.full_name, '') AS cname, "
        "COALESCE((SELECT p.name FROM partners p WHERE p.id = c.partner_id), (SELECT group_concat(DISTINCT p.name) FROM charges x JOIN partner_costs pc ON pc.charge_id = x.id JOIN partners p ON p.id = pc.partner_id WHERE" + sameLines + "), '') AS pname, "
        "c.contract_id IS NOT NULL, "
        "CASE WHEN c.contract_id IS NOT NULL THEN 'Μέρος σύμβασης' WHEN c.notes LIKE 'Πακέτο: %' THEN 'Μέρος πακέτου' ELSE 'Υπηρεσία' END, "
        "CASE WHEN c.contract_id IS NOT NULL THEN COALESCE((SELECT ct.label FROM contracts ct WHERE ct.id = c.contract_id), '') "
        "     WHEN c.notes LIKE 'Πακέτο: %' THEN substr(c.notes, length('Πακέτο: ') + 1) ELSE '' END "
        "FROM charges c LEFT JOIN services s ON s.id = c.service_id LEFT JOIN users cu ON cu.id = c.user_id "
        "WHERE (?1 = 0 OR c.user_id = ?1) AND c.direction = 'in' AND NOT " + kIsJointCharge + cond +
        " AND (?4 = '' OR c.charge_date >= ?4) AND (?5 = '' OR c.charge_date <= ?5) " +
        OrderBy(sort, {"c.charge_date", "fold(COALESCE(s.label,''))", "CAST(ROUND(c.amount_due*100) AS INTEGER)", "CAST(ROUND(c.amount_paid*100) AS INTEGER)",
                       "CAST(ROUND(c.balance*100) AS INTEGER)", "costc", "costpc", "(CAST(ROUND(c.amount_due*100) AS INTEGER) - costc)", "fold(cname)", "(costc - costpc)", "fold(pname)"}, "c.charge_date DESC, c.id DESC") +
        " LIMIT ?2 OFFSET ?3";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, userId); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    sqlite3_bind_text(st, 4, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 5, toDate.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        ClientChargeRow r;
        r.charge_id = sqlite3_column_int(st, 0); r.date = ColText(st, 1); r.service = ColText(st, 2); r.status = ColText(st, 3);
        r.due = FromCents(sqlite3_column_int64(st, 4)); r.paid = FromCents(sqlite3_column_int64(st, 5)); r.balance = FromCents(sqlite3_column_int64(st, 6));
        r.cost = FromCents(sqlite3_column_int64(st, 7)); r.costPaid = FromCents(sqlite3_column_int64(st, 8)); r.offerName = ColText(st, 9); r.client = ColText(st, 10); r.partner = ColText(st, 11);
        r.contract = sqlite3_column_int(st, 12) != 0; r.from = ColText(st, 13); r.fromName = ColText(st, 14);
        out.push_back(r);
    }
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countClientCharges(int userId, const std::string& fromDate, const std::string& toDate, const std::vector<int>& serviceIds) {
    std::string sql = std::string("SELECT COUNT(*) FROM charges c WHERE (?1 = 0 OR c.user_id = ?1) AND c.direction = 'in' AND NOT ") + kIsJointCharge +
                      (serviceIds.empty() ? std::string() : " AND c.service_id IN (" + IdListSql(serviceIds) + ")") + " AND (?2 = '' OR c.charge_date >= ?2) AND (?3 = '' OR c.charge_date <= ?3)";
    sqlite3_stmt* st = nullptr; int n = 0;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return 0; }
    sqlite3_bind_int(st, 1, userId); sqlite3_bind_text(st, 2, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, toDate.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

std::vector<DataConn::EntityClientRow> SqliteConn::entityClients(const std::vector<int>& serviceIds, const std::string& fromDate, const std::string& toDate, const SortSpec& sort, int offset, int limit) {
    std::vector<EntityClientRow> out;
    if (serviceIds.empty()) return out;
    const std::string sameLines = " c.batch_id IS NOT NULL AND x.batch_id = c.batch_id AND x.direction = 'out' AND x.service_id = c.service_id AND x.user_id IS c.user_id ";
    std::string sql = std::string("SELECT c.user_id, u.full_name, COUNT(*) AS cnt, COUNT(DISTINCT c.service_id) AS svcs, SUM(") + C("c.amount_due") + ") AS duec, SUM(" + C("c.amount_paid") + ") AS paidc, "
        "SUM(CASE WHEN c.balance > 0.005 THEN " + C("c.balance") + " ELSE 0 END) AS owedc, "
        "SUM((SELECT COALESCE(SUM(CAST(ROUND(x.amount_due*100) AS INTEGER)), 0) FROM charges x WHERE" + sameLines + ")) AS costc, "
        "SUM((SELECT COALESCE(SUM(CAST(ROUND(x.amount_paid*100) AS INTEGER)), 0) FROM charges x WHERE" + sameLines + ")) AS costpc "
        "FROM charges c JOIN users u ON u.id = c.user_id WHERE c.direction = 'in' AND NOT " + kIsJointCharge + " AND c.service_id IN (" + IdListSql(serviceIds) + ") "
        "AND (?3 = '' OR c.charge_date >= ?3) AND (?4 = '' OR c.charge_date <= ?4) GROUP BY c.user_id " +
        OrderBy(sort, {"fold(u.full_name)", "cnt", "svcs", "duec", "paidc", "owedc", "costc", "(duec - costc)"}, "duec DESC, fold(u.full_name)") + " LIMIT ?1 OFFSET ?2";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, limit); sqlite3_bind_int(st, 2, offset); BindText(st, 3, fromDate); BindText(st, 4, toDate);
    while (sqlite3_step(st) == SQLITE_ROW) {
        EntityClientRow r; r.user_id = sqlite3_column_int(st, 0); r.name = ColText(st, 1); r.charges = sqlite3_column_int(st, 2); r.services = sqlite3_column_int(st, 3);
        r.due = FromCents(sqlite3_column_int64(st, 4)); r.paid = FromCents(sqlite3_column_int64(st, 5)); r.balance = FromCents(sqlite3_column_int64(st, 6));
        r.cost = FromCents(sqlite3_column_int64(st, 7)); r.costPaid = FromCents(sqlite3_column_int64(st, 8));
        out.push_back(r);
    }
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countEntityClients(const std::vector<int>& serviceIds, const std::string& fromDate, const std::string& toDate) {
    if (serviceIds.empty()) return 0;
    std::string sql = std::string("SELECT COUNT(DISTINCT c.user_id) FROM charges c WHERE c.direction = 'in' AND NOT ") + kIsJointCharge + " AND c.service_id IN (" + IdListSql(serviceIds) + ") "
                      "AND (?1 = '' OR c.charge_date >= ?1) AND (?2 = '' OR c.charge_date <= ?2)";
    sqlite3_stmt* st = nullptr; int n = 0;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return 0; }
    BindText(st, 1, fromDate); BindText(st, 2, toDate);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

std::vector<DataConn::PartnerStat> SqliteConn::entityPartners(const std::vector<int>& serviceIds, const std::string& fromDate, const std::string& toDate) {
    std::vector<PartnerStat> out;
    if (serviceIds.empty()) return out;
    std::string sql = std::string("SELECT COALESCE(pc.partner_id, -1), COALESCE(p.name, '#-1 Χωρίς συνεργάτη'), COALESCE(p.trade, ''), COUNT(*), SUM(") + C("c.amount_due") + "), SUM(" + C("c.amount_paid") + "), "
        "SUM(CASE WHEN c.balance > 0.005 THEN " + C("c.balance") + " ELSE 0 END), MAX(c.charge_date) "
        "FROM charges c LEFT JOIN partner_costs pc ON pc.charge_id = c.id LEFT JOIN partners p ON p.id = pc.partner_id "
        "WHERE c.direction = 'out' AND c.service_id IN (" + IdListSql(serviceIds) + ") AND (?1 = '' OR c.charge_date >= ?1) AND (?2 = '' OR c.charge_date <= ?2) "
        "GROUP BY COALESCE(pc.partner_id, -1) ORDER BY SUM(" + C("c.amount_due") + ") DESC";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    BindText(st, 1, fromDate); BindText(st, 2, toDate);
    while (sqlite3_step(st) == SQLITE_ROW) {
        PartnerStat s; s.partner_id = sqlite3_column_int(st, 0); s.name = ColText(st, 1); s.trade = ColText(st, 2); s.jobs = sqlite3_column_int(st, 3);
        s.cost = FromCents(sqlite3_column_int64(st, 4)); s.paid = FromCents(sqlite3_column_int64(st, 5)); s.owedNow = FromCents(sqlite3_column_int64(st, 6)); s.lastJob = ColText(st, 7);
        out.push_back(s);
    }
    sqlite3_finalize(st);
    return out;
}

DataConn::HomeFigures SqliteConn::entityFigures(const std::vector<int>& serviceIds, bool joint, const std::string& fromDate, const std::string& toDate) {
    HomeFigures h;
    if (serviceIds.empty()) return h;
    std::string sql = std::string("SELECT TOTAL(CASE WHEN c.direction='in' THEN 1 END), TOTAL(CASE WHEN c.direction='in' THEN ") + C("c.amount_due") + " END), "
        "TOTAL(CASE WHEN c.direction='in' THEN " + C("c.amount_paid") + " END), TOTAL(CASE WHEN c.direction='in' AND c.balance > 0.005 THEN " + C("c.balance") + " END), "
        "TOTAL(CASE WHEN c.direction='out' THEN " + C("c.amount_due") + " END), TOTAL(CASE WHEN c.direction='out' THEN " + C("c.amount_paid") + " END) "
        "FROM charges c WHERE " + (joint ? "" : "NOT ") + kIsJointCharge + " AND c.service_id IN (" + IdListSql(serviceIds) + ") "
        "AND (?1 = '' OR c.charge_date >= ?1) AND (?2 = '' OR c.charge_date <= ?2)";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return h; }
    BindText(st, 1, fromDate); BindText(st, 2, toDate);
    if (sqlite3_step(st) == SQLITE_ROW) {
        auto e = [&](int k) { return FromCents((long long)sqlite3_column_double(st, k)); };
        h.charges = (long long)sqlite3_column_double(st, 0); h.charged = e(1); h.collected = e(2); h.owed = e(3); h.cost = e(4); h.costPaid = e(5);
    }
    sqlite3_finalize(st);
    return h;
}

DataConn::ChargeEconomics SqliteConn::chargeEconomics(int chargeId) {
    ChargeEconomics e;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT direction, COALESCE(batch_id,-1), service_id, COALESCE(user_id,-1), CAST(ROUND(amount_due*100) AS INTEGER), CAST(ROUND(amount_paid*100) AS INTEGER) FROM charges WHERE id = ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, chargeId);
    if (sqlite3_step(st) != SQLITE_ROW) { sqlite3_finalize(st); return e; }
    std::string dir = ColText(st, 0); int batch = sqlite3_column_int(st, 1), svc = sqlite3_column_int(st, 2), user = sqlite3_column_int(st, 3);
    long long dueC = sqlite3_column_int64(st, 4), paidC = sqlite3_column_int64(st, 5);
    sqlite3_finalize(st);
    std::string idList;                       // cost lines (charge ids) that belong to this charge
    auto collect = [&](const std::string& sql, int a, int b, int c) {
        sqlite3_stmt* q = nullptr;
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &q, nullptr) != SQLITE_OK) return;
        sqlite3_bind_int(q, 1, a); if (b != 0) sqlite3_bind_int(q, 2, b); if (c != 0) sqlite3_bind_int(q, 3, c);
        while (sqlite3_step(q) == SQLITE_ROW) idList += (idList.empty() ? "" : ",") + std::to_string(sqlite3_column_int(q, 0));
        sqlite3_finalize(q);
    };
    if (dir == "out") {
        idList = std::to_string(chargeId);
        if (batch > 0) {                                           // the income line of the same action
            sqlite3_prepare_v2(db, "SELECT id, CAST(ROUND(amount_due*100) AS INTEGER), CAST(ROUND(amount_paid*100) AS INTEGER) FROM charges "
                                   "WHERE batch_id = ?1 AND direction = 'in' AND service_id = ?2 AND user_id IS ?3 LIMIT 1", -1, &st, nullptr);
            sqlite3_bind_int(st, 1, batch); sqlite3_bind_int(st, 2, svc); if (user > 0) sqlite3_bind_int(st, 3, user); else sqlite3_bind_null(st, 3);
            if (sqlite3_step(st) == SQLITE_ROW) { e.incomeChargeId = sqlite3_column_int(st, 0); e.incomeDue = FromCents(sqlite3_column_int64(st, 1)); e.incomePaid = FromCents(sqlite3_column_int64(st, 2)); }
            sqlite3_finalize(st);
        }
    } else {
        e.incomeChargeId = chargeId; e.incomeDue = FromCents(dueC); e.incomePaid = FromCents(paidC);
        if (batch > 0) {
            // a joint share: the cost lines of its operation; otherwise the cost lines of the same action and service
            collect("SELECT x.id FROM charges x JOIN joint_ops o ON CAST(json_extract(o.params_json,'$.cost_batch') AS INTEGER) = x.batch_id "
                    "WHERE o.batch_id = ?1 AND x.direction = 'out' ORDER BY x.id", batch, 0, 0);
            if (idList.empty()) {
                sqlite3_stmt* q = nullptr;
                sqlite3_prepare_v2(db, "SELECT id FROM charges WHERE batch_id = ?1 AND direction = 'out' AND service_id = ?2 AND user_id IS ?3 ORDER BY id", -1, &q, nullptr);
                sqlite3_bind_int(q, 1, batch); sqlite3_bind_int(q, 2, svc); if (user > 0) sqlite3_bind_int(q, 3, user); else sqlite3_bind_null(q, 3);
                while (sqlite3_step(q) == SQLITE_ROW) idList += (idList.empty() ? "" : ",") + std::to_string(sqlite3_column_int(q, 0));
                sqlite3_finalize(q);
            }
        }
    }
    if (idList.empty()) return e;
    // the same SELECT as the partner jobs, limited to those lines
    std::string sql = PartnerJobSelect() + " WHERE c.direction = 'out' AND c.id IN (" + idList + ") ORDER BY c.id";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) e.costs.push_back(ReadPartnerJob(st));
        sqlite3_finalize(st);
    }
    return e;
}

std::vector<JointShare> SqliteConn::pageShares(int userId, int apartmentId, const std::string& fromDate, const std::string& toDate, bool onlyOpen, const SortSpec& sort, int offset, int limit) {
    sqlite3_stmt* st = nullptr;
    std::string sql = std::string(kJointShareSql) +
        "WHERE (?1 <= 0 OR s.user_id = ?1) AND (?2 <= 0 OR s.apartment_id = ?2) AND s.included = 1 AND (?3 = '' OR o.op_date >= ?3) AND (?4 = '' OR o.op_date <= ?4) "
        "AND (?5 = 0 OR (CAST(ROUND(s.amount*100) AS INTEGER) - paidc) > 0 OR costowc > 0) " +
        OrderBy(sort, {"o.op_date", "fold(o.label)", "fold(COALESCE(u.full_name,''))", "o.total", "s.amount", "paidc", "(CAST(ROUND(s.amount*100) AS INTEGER) - paidc)"},
                "o.op_date DESC, o.id DESC, s.id") + " LIMIT ?6 OFFSET ?7";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    sqlite3_bind_int(st, 1, userId); sqlite3_bind_int(st, 2, apartmentId);
    sqlite3_bind_text(st, 3, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 4, toDate.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 5, onlyOpen ? 1 : 0); sqlite3_bind_int(st, 6, limit); sqlite3_bind_int(st, 7, offset);
    return ReadJointShares(st);
}

int SqliteConn::countShares(int userId, int apartmentId, const std::string& fromDate, const std::string& toDate, bool onlyOpen) {
    sqlite3_stmt* st = nullptr; int n = 0;
    std::string sql = std::string("SELECT COUNT(*) FROM (") + kJointShareSql +
        "WHERE (?1 <= 0 OR s.user_id = ?1) AND (?2 <= 0 OR s.apartment_id = ?2) AND s.included = 1 AND (?3 = '' OR o.op_date >= ?3) AND (?4 = '' OR o.op_date <= ?4) "
        "AND (?5 = 0 OR (CAST(ROUND(s.amount*100) AS INTEGER) - paidc) > 0 OR costowc > 0))";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return 0; }
    sqlite3_bind_int(st, 1, userId); sqlite3_bind_int(st, 2, apartmentId);
    sqlite3_bind_text(st, 3, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 4, toDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 5, onlyOpen ? 1 : 0);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

// partnerId: 0 = every payment going out, > 0 = that partner, -1 = payments with no partner logged (shown as #-1)
static std::string PartnerJobSelect() {
    return std::string("SELECT c.id, COALESCE(pc.partner_id, -1), COALESCE(p.name, '#-1 Χωρίς συνεργάτη'), c.charge_date, COALESCE(s.label,''), COALESCE(u.full_name,''), c.status, COALESCE(c.notes,''), ") +
        C("c.amount_due") + ", " + C("c.amount_paid") + ", " + C("c.balance") + ", COALESCE(jo.opid, -1), COALESCE(jo.lbl, ''), "
        "CASE WHEN jo.opid IS NOT NULL THEN 'joint' "
        "WHEN c.contract_id IS NOT NULL THEN 'contract_' || (SELECT k.source_type FROM contracts k WHERE k.id = c.contract_id) "
        "WHEN c.batch_id IS NOT NULL AND EXISTS (SELECT 1 FROM charges x WHERE x.batch_id = c.batch_id AND x.notes LIKE 'Πακέτο:%') THEN 'package' ELSE 'service' END AS kindx "
        "FROM charges c LEFT JOIN partner_costs pc ON pc.charge_id = c.id LEFT JOIN partners p ON p.id = pc.partner_id "
        // the joint operation a cost batch belongs to: built once per query (a handful of rows), not looked up per charge
        "LEFT JOIN (SELECT CAST(json_extract(o.params_json,'$.cost_batch') AS INTEGER) AS cb, o.id AS opid, o.label || ' · ' || COALESCE(b.address,'') AS lbl "
        "           FROM joint_ops o LEFT JOIN buildings b ON b.id = o.building_id WHERE json_extract(o.params_json,'$.cost_batch') IS NOT NULL) jo ON jo.cb = c.batch_id "
        "LEFT JOIN services s ON s.id = c.service_id LEFT JOIN users u ON u.id = c.user_id";
}
static DataConn::PartnerJob ReadPartnerJob(sqlite3_stmt* st) {
    DataConn::PartnerJob j;
    j.charge_id = sqlite3_column_int(st, 0); j.partner_id = sqlite3_column_int(st, 1); j.partner = ColText(st, 2); j.date = ColText(st, 3);
    j.service = ColText(st, 4); j.client = ColText(st, 5); j.status = ColText(st, 6); j.notes = ColText(st, 7);
    j.amount = FromCents(sqlite3_column_int64(st, 8)); j.paid = FromCents(sqlite3_column_int64(st, 9)); j.balance = FromCents(sqlite3_column_int64(st, 10));
    j.jointOpId = sqlite3_column_int(st, 11); j.jointLabel = ColText(st, 12); j.kind = ColText(st, 13);
    return j;
}

std::vector<DataConn::PartnerJob> SqliteConn::partnerJobs(int partnerId, const std::string& fromDate, const std::string& toDate, const SortSpec& sort, int offset, int limit, int kind, bool owedOnly, bool noDocOnly) {
    std::vector<PartnerJob> out;
    std::string sql = PartnerJobSelect() + " WHERE c.direction = 'out' AND (?1 = 0 OR COALESCE(pc.partner_id, -1) = ?1) AND (?4 = '' OR c.charge_date >= ?4) AND (?5 = '' OR c.charge_date <= ?5) "
        " AND (?6 = 0 OR (?6 = 1 AND jo.opid IS NULL) OR (?6 = 2 AND jo.opid IS NOT NULL)) "
        + std::string(owedOnly ? " AND c.balance > 0.005 " : "") + std::string(noDocOnly ? " AND EXISTS (SELECT 1 FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = c.id AND m.direction = 'out' AND NOT EXISTS (SELECT 1 FROM partner_docs d WHERE d.payment_id = m.id OR d.charge_id = c.id)) " : "") + OrderBy(sort, {"c.charge_date", "fold(COALESCE(p.name, '#-1'))", "fold(COALESCE(s.label, ''))", "fold(COALESCE(u.full_name, ''))",
                       "CAST(ROUND(c.amount_due*100) AS INTEGER)", "CAST(ROUND(c.amount_paid*100) AS INTEGER)", "CAST(ROUND(c.balance*100) AS INTEGER)", "kindx"},
                      "c.charge_date DESC, c.id DESC") + " LIMIT ?2 OFFSET ?3";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, partnerId); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    sqlite3_bind_text(st, 4, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 5, toDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 6, kind);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadPartnerJob(st));
    sqlite3_finalize(st);
    return out;
}

double SqliteConn::paidWithoutDoc(int chargeId) {
    // a cost has one document for the whole job; until it has one, everything paid on it is "without document"
    sqlite3_stmt* st = nullptr; long long c = 0;
    sqlite3_prepare_v2(db, "SELECT COALESCE(SUM(CAST(ROUND(a.amount*100) AS INTEGER)), 0) FROM allocations a JOIN payments m ON m.id = a.payment_id "
                           "WHERE a.charge_id = ?1 AND m.direction = 'out' AND NOT EXISTS (SELECT 1 FROM partner_docs d WHERE d.charge_id = ?1 OR d.payment_id = m.id)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, chargeId);
    if (sqlite3_step(st) == SQLITE_ROW) c = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return FromCents(c);
}
int SqliteConn::addPartnerDocLater(int chargeId, const std::string& docType, const std::string& number, const std::string& docDate, const std::string& notes) {
    if (docType != "invoice" && docType != "receipt") { lastError_ = "Τιμολόγιο ή απόδειξη."; return -1; }
    Payment c = getPaymentById(chargeId);
    if (c.id <= 0 || c.direction != "out") { lastError_ = "Η γραμμή δεν είναι κόστος που πληρώνουμε."; return -1; }
    if (ToCents(c.balance) > 0) { lastError_ = "Το παραστατικό του συνεργάτη καταχωρίζεται όταν εξοφληθεί όλο το κόστος (υπόλοιπο " + FormatMoney(c.balance) + " €)."; return -1; }
    if (docDate.size() != 10) { lastError_ = "Ορίστε την ημερομηνία του παραστατικού."; return -1; }
    // one document for the whole job, on the payment that settled it
    sqlite3_stmt* st = nullptr; int pid = -1; bool has = false;
    sqlite3_prepare_v2(db, "SELECT EXISTS (SELECT 1 FROM partner_docs d WHERE d.charge_id = ?1), "
                           "(SELECT m.id FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = ?1 AND m.direction = 'out' ORDER BY m.pay_date DESC, m.id DESC LIMIT 1)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, chargeId);
    if (sqlite3_step(st) == SQLITE_ROW) { has = sqlite3_column_int(st, 0); pid = sqlite3_column_type(st, 1) == SQLITE_NULL ? -1 : sqlite3_column_int(st, 1); }
    sqlite3_finalize(st);
    if (has) { lastError_ = "Αυτό το κόστος έχει ήδη παραστατικό."; return -1; }
    if (pid <= 0) { lastError_ = "Δεν υπάρχει πληρωμή σε αυτό το κόστος."; return -1; }
    if (!savepoint("late_doc")) return -1;
    sqlite3_prepare_v2(db, "INSERT INTO partner_docs (payment_id, charge_id, partner_id, doc_type, number, doc_date, amount, notes) VALUES (?,?,(SELECT partner_id FROM partner_costs WHERE charge_id = ?2),?,?,?,?,?)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, pid); sqlite3_bind_int(st, 2, chargeId); sqlite3_bind_text(st, 3, docType.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, number.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 5, docDate.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 6, RoundMoney(c.amount_due)); sqlite3_bind_text(st, 7, notes.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(st); if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { rollbackTo("late_doc"); return -1; }
    if (!release("late_doc")) { rollbackTo("late_doc"); return -1; }
    return 1;
}

int SqliteConn::countPartnerJobs(int partnerId, const std::string& fromDate, const std::string& toDate, int kind, bool owedOnly, bool noDocOnly) {
    sqlite3_stmt* st = nullptr; int n = 0;
    sqlite3_prepare_v2(db, (std::string("SELECT COUNT(*) FROM charges c LEFT JOIN partner_costs pc ON pc.charge_id = c.id "
                           "LEFT JOIN (SELECT CAST(json_extract(o.params_json,'$.cost_batch') AS INTEGER) AS cb, o.id AS opid FROM joint_ops o WHERE json_extract(o.params_json,'$.cost_batch') IS NOT NULL) jo ON jo.cb = c.batch_id "
                           "WHERE c.direction = 'out' AND ")
                           + std::string("")
                           + "(?1 = 0 OR COALESCE(pc.partner_id, -1) = ?1) "
                           "AND (?2 = '' OR c.charge_date >= ?2) AND (?3 = '' OR c.charge_date <= ?3) AND (?4 = 0 OR (?4 = 1 AND jo.opid IS NULL) OR (?4 = 2 AND jo.opid IS NOT NULL))" + (owedOnly ? " AND c.balance > 0.005" : "") + (noDocOnly ? " AND EXISTS (SELECT 1 FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = c.id AND m.direction = 'out' AND NOT EXISTS (SELECT 1 FROM partner_docs d WHERE d.payment_id = m.id OR d.charge_id = c.id)) " : "")).c_str(), -1, &st, nullptr);
    sqlite3_bind_int(st, 4, kind);
    sqlite3_bind_int(st, 1, partnerId); sqlite3_bind_text(st, 2, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, toDate.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

// The lines of each partner: what we owe / paid them (the cost lines), and the client charges that name them (no money of theirs:
// what the client owes is not what we owe the partner). job = 1 for a job they took part in, each job once.
static const char* kPartnerLines =
    "(SELECT c.partner_id AS pid, 1 AS job, 0.0 AS amount_due, 0.0 AS amount_paid, 0.0 AS balance, c.charge_date FROM charges c WHERE c.direction = 'in' AND c.partner_id IS NOT NULL "
    " UNION ALL "
    " SELECT pc.partner_id, NOT EXISTS (SELECT 1 FROM settlement_lines sl WHERE sl.cost_charge_id = c.id) AND NOT EXISTS (SELECT 1 FROM charges i WHERE i.batch_id = c.batch_id AND i.direction = 'in' AND i.partner_id = pc.partner_id), "
    "  c.amount_due, c.amount_paid, c.balance, c.charge_date FROM charges c JOIN partner_costs pc ON pc.charge_id = c.id WHERE c.direction = 'out')";
std::vector<DataConn::PartnerStat> SqliteConn::partnerStats(const std::string& fromDate, const std::string& toDate) {
    std::vector<PartnerStat> out;
    std::string rng = " AND (?1 = '' OR c.charge_date >= ?1) AND (?2 = '' OR c.charge_date <= ?2)";
    std::string sql = "SELECT p.id, p.name, COALESCE(p.trade,''), p.active, "
        "COUNT(CASE WHEN c.job = 1" + rng + " THEN 1 END), "
        "TOTAL(CASE WHEN c.pid IS NOT NULL" + rng + " THEN " + C("c.amount_due") + " END), "
        "TOTAL(CASE WHEN c.pid IS NOT NULL" + rng + " THEN " + C("c.amount_paid") + " END), "
        "TOTAL(CASE WHEN c.balance > 0.005 THEN " + C("c.balance") + " END), MAX(c.charge_date) "
        "FROM partners p LEFT JOIN " + kPartnerLines + " c ON c.pid = p.id "
        "WHERE " + NotHiddenSql("partner", "p.id") + " GROUP BY p.id ORDER BY p.active DESC, fold(p.name)";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, toDate.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        PartnerStat s;
        s.partner_id = sqlite3_column_int(st, 0); s.name = ColText(st, 1); s.trade = ColText(st, 2); s.active = sqlite3_column_int(st, 3) != 0;
        s.jobs = sqlite3_column_int(st, 4);
        s.cost = FromCents((long long)sqlite3_column_double(st, 5)); s.paid = FromCents((long long)sqlite3_column_double(st, 6));
        s.owedNow = FromCents((long long)sqlite3_column_double(st, 7)); s.lastJob = ColText(st, 8);
        out.push_back(s);
    }
    sqlite3_finalize(st);
    // payments going out with no partner logged: one more line, "#-1" (only when there are any)
    sql = "SELECT COUNT(*), COUNT(CASE WHEN 1" + rng + " THEN 1 END), TOTAL(CASE WHEN 1" + rng + " THEN " + C("c.amount_due") + " END), "
          "TOTAL(CASE WHEN 1" + rng + " THEN " + C("c.amount_paid") + " END), TOTAL(CASE WHEN c.balance > 0.005 THEN " + C("c.balance") + " END), MAX(c.charge_date) "
          "FROM charges c LEFT JOIN partner_costs pc ON pc.charge_id = c.id WHERE c.direction = 'out' AND pc.charge_id IS NULL AND NOT EXISTS (SELECT 1 FROM joint_ops jo WHERE jo.batch_id = c.batch_id)";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, toDate.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_int(st, 0) > 0) {
            PartnerStat s; s.partner_id = -1; s.name = "#-1 Χωρίς συνεργάτη"; s.trade = "πληρωμές χωρίς καταχωρημένο συνεργάτη";
            s.jobs = sqlite3_column_int(st, 1); s.cost = FromCents((long long)sqlite3_column_double(st, 2));
            s.paid = FromCents((long long)sqlite3_column_double(st, 3)); s.owedNow = FromCents((long long)sqlite3_column_double(st, 4));
            s.lastJob = ColText(st, 5);
            out.push_back(s);
        }
        sqlite3_finalize(st);
    }
    return out;
}

// --- Συνεργάτες ---
std::vector<Partner> SqliteConn::pagePartners(const std::string& text, bool activeOnly, const SortSpec& sort, int offset, int limit) {
    std::vector<Partner> out;
    std::string sql = "SELECT id, name, COALESCE(trade,''), COALESCE(phone,''), COALESCE(email,''), COALESCE(afm,''), COALESCE(notes,''), active, "
                      "datetime(created_at,'localtime') FROM partners WHERE " + NotHiddenSql("partner", "partners.id");
    if (activeOnly) sql += " AND active = 1";
    // every attribute, the «Επιπλέον» names and values too (kept in extra_json as "name":"value")
    if (!text.empty()) sql += " AND instr(fold(name || ' ' || COALESCE(trade,'') || ' ' || COALESCE(phone,'') || ' ' || COALESCE(email,'') || ' ' || COALESCE(notes,'') || ' ' || "
                              "COALESCE(afm,'') || ' ' || COALESCE(iban,'') || ' ' || COALESCE(extra_json,'')), fold(?1)) > 0";
    sql += OrderBy(sort, {"fold(name)", "fold(COALESCE(trade,''))", "COALESCE(phone,'')", "fold(COALESCE(email,''))", "active"}, "fold(name), id") +
           " LIMIT ?" + std::string(text.empty() ? "1" : "2") + " OFFSET ?" + std::string(text.empty() ? "2" : "3");
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    int i = 1;
    if (!text.empty()) sqlite3_bind_text(st, i++, text.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, i++, limit); sqlite3_bind_int(st, i++, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        Partner p;
        p.id = sqlite3_column_int(st, 0); p.name = ColText(st, 1); p.trade = ColText(st, 2); p.phone = ColText(st, 3);
        p.email = ColText(st, 4); p.afm = ColText(st, 5); p.notes = ColText(st, 6); p.active = sqlite3_column_int(st, 7) != 0;
        p.created_at = ColText(st, 8);
        out.push_back(p);
    }
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countPartners(const std::string& text, bool activeOnly) {
    std::string sql = "SELECT COUNT(*) FROM partners WHERE " + NotHiddenSql("partner", "partners.id");
    if (activeOnly) sql += " AND active = 1";
    // every attribute, the «Επιπλέον» names and values too (kept in extra_json as "name":"value")
    if (!text.empty()) sql += " AND instr(fold(name || ' ' || COALESCE(trade,'') || ' ' || COALESCE(phone,'') || ' ' || COALESCE(email,'') || ' ' || COALESCE(notes,'') || ' ' || "
                              "COALESCE(afm,'') || ' ' || COALESCE(iban,'') || ' ' || COALESCE(extra_json,'')), fold(?1)) > 0";
    sqlite3_stmt* st = nullptr; int n = 0;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return 0; }
    if (!text.empty()) sqlite3_bind_text(st, 1, text.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

int SqliteConn::savePartner(const Partner& p) {
    if (p.name.find_first_not_of(" \t") == std::string::npos) { lastError_ = "Ο συνεργάτης χρειάζεται όνομα."; return -1; }
    sqlite3_stmt* st = nullptr;
    auto opt = [&](int k, const std::string& s) { if (s.empty()) sqlite3_bind_null(st, k); else sqlite3_bind_text(st, k, s.c_str(), -1, SQLITE_TRANSIENT); };
    if (p.id > 0) sqlite3_prepare_v2(db, "UPDATE partners SET name=?1, trade=?2, phone=?3, email=?4, afm=?5, notes=?6, active=?7, iban=?9, extra_json=?10 WHERE id=?8", -1, &st, nullptr);
    else sqlite3_prepare_v2(db, "INSERT INTO partners (name, trade, phone, email, afm, notes, active, iban, extra_json) VALUES (?1,?2,?3,?4,?5,?6,?7,?9,?10)", -1, &st, nullptr);
    if (!st) { lastError_ = sqlite3_errmsg(db); return -1; }
    sqlite3_bind_text(st, 1, p.name.c_str(), -1, SQLITE_TRANSIENT);
    opt(2, p.trade); opt(3, p.phone); opt(4, p.email); opt(5, p.afm); opt(6, p.notes); opt(9, p.iban); opt(10, p.extra_json);
    sqlite3_bind_int(st, 7, p.active ? 1 : 0);
    if (p.id > 0) sqlite3_bind_int(st, 8, p.id);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return -1;
    return p.id > 0 ? p.id : (int)sqlite3_last_insert_rowid(db);
}

Partner SqliteConn::getPartner(int id) {
    Partner p;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT id, name, COALESCE(trade,''), COALESCE(phone,''), COALESCE(email,''), COALESCE(afm,''), COALESCE(notes,''), active, datetime(created_at,'localtime'), COALESCE(iban,''), COALESCE(extra_json,'') FROM partners WHERE id=?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, id);
    if (sqlite3_step(st) == SQLITE_ROW) {
        p.id = sqlite3_column_int(st, 0); p.name = ColText(st, 1); p.trade = ColText(st, 2); p.phone = ColText(st, 3); p.email = ColText(st, 4);
        p.afm = ColText(st, 5); p.notes = ColText(st, 6); p.active = sqlite3_column_int(st, 7) != 0; p.created_at = ColText(st, 8); p.iban = ColText(st, 9); p.extra_json = ColText(st, 10);
    }
    sqlite3_finalize(st);
    return p;
}

bool SqliteConn::removePartner(int id) {
    Partner p = getPartner(id);
    if (p.id < 0) { lastError_ = "Ο συνεργάτης δεν υπάρχει."; return false; }
    ArchiveDeletion(db, "partner", id, p.name, true, TableRowsJson(db, "partners", "id = " + std::to_string(id)));     // hidden: his jobs and payments stay
    return true;
}

std::vector<DataConn::PartnerRow> SqliteConn::pagePartnerRows(const std::string& text, const SortSpec& sort, int offset, int limit) {
    std::vector<PartnerRow> out;
    const std::string owed = "CAST(TOTAL(CASE WHEN c.balance > 0.005 THEN CAST(ROUND(c.balance*100) AS INTEGER) END) AS INTEGER)";
    std::string sql = std::string("SELECT * FROM ("
        "SELECT p.id AS pid, p.name AS pname, COALESCE(p.trade,'') AS ptrade, COALESCE(p.phone,'') AS pphone, COALESCE(p.email,'') AS pemail, COALESCE(p.afm,'') AS pafm, "
        "       COALESCE(p.notes,'') AS pnotes, p.active AS pactive, COUNT(CASE WHEN c.job = 1 THEN 1 END) AS jobs, ") + owed + " AS owedc, COALESCE(MAX(c.charge_date),'') AS lastj, "
        "       COALESCE(datetime(p.created_at,'localtime'),'') AS pcreated "
        "FROM partners p LEFT JOIN " + kPartnerLines + " c ON c.pid = p.id "
        "WHERE " + NotHiddenSql("partner", "p.id") + " GROUP BY p.id "
        "UNION ALL "
        "SELECT -1, '#-1 Χωρίς συνεργάτη', 'πληρωμές χωρίς καταχωρημένο συνεργάτη', '', '', '', '', 1, COUNT(*), " + owed + ", COALESCE(MAX(c.charge_date),''), '' "
        "FROM charges c LEFT JOIN partner_costs pc ON pc.charge_id = c.id WHERE c.direction = 'out' AND pc.charge_id IS NULL AND NOT EXISTS (SELECT 1 FROM joint_ops jo WHERE jo.batch_id = c.batch_id) HAVING COUNT(*) > 0"
        ") WHERE (?1 = '' OR instr(fold(pname || ' ' || ptrade || ' ' || pphone || ' ' || pemail || ' ' || pnotes), fold(?1)) > 0) " +
        OrderBy(sort, {"fold(pname)", "fold(ptrade)", "pphone", "fold(pemail)", "jobs", "owedc", "lastj", "pid", "pid", "pcreated"}, "fold(pname), pid") + " LIMIT ?2 OFFSET ?3";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    BindText(st, 1, text); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        PartnerRow r;
        r.p.id = sqlite3_column_int(st, 0); r.p.name = ColText(st, 1); r.p.trade = ColText(st, 2); r.p.phone = ColText(st, 3); r.p.email = ColText(st, 4);
        r.p.afm = ColText(st, 5); r.p.notes = ColText(st, 6); r.p.active = sqlite3_column_int(st, 7) != 0;
        r.jobs = sqlite3_column_int(st, 8); r.owed = FromCents(sqlite3_column_int64(st, 9)); r.last = ColText(st, 10); r.p.created_at = ColText(st, 11);
        out.push_back(r);
    }
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countPartnerRows(const std::string& text) {
    std::string sql = std::string("SELECT COUNT(*) FROM ("
        "SELECT p.name AS pname, COALESCE(p.trade,'') AS ptrade, COALESCE(p.phone,'') AS pphone, COALESCE(p.email,'') AS pemail, COALESCE(p.notes,'') AS pnotes FROM partners p WHERE ") +
        NotHiddenSql("partner", "p.id") + " UNION ALL "
        "SELECT '#-1 Χωρίς συνεργάτη', 'πληρωμές χωρίς καταχωρημένο συνεργάτη', '', '', '' WHERE EXISTS (SELECT 1 FROM charges c LEFT JOIN partner_costs pc ON pc.charge_id = c.id "
        "WHERE c.direction = 'out' AND pc.charge_id IS NULL AND NOT EXISTS (SELECT 1 FROM joint_ops jo WHERE jo.batch_id = c.batch_id))"
        ") WHERE (?1 = '' OR instr(fold(pname || ' ' || ptrade || ' ' || pphone || ' ' || pemail || ' ' || pnotes), fold(?1)) > 0)";
    sqlite3_stmt* st = nullptr; int n = 0;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return 0; }
    BindText(st, 1, text);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

// --- the archive of deleted things ---
std::vector<DataConn::DeletionRow> SqliteConn::pageDeletions(const std::string& text, const SortSpec& sort, int offset, int limit) {
    std::vector<DeletionRow> out;
    std::string sql = std::string("SELECT id, entity, record_id, COALESCE(label,''), datetime(deleted_at,'localtime'), COALESCE(datetime(restored_at,'localtime'),''), hidden, COALESCE(snapshot_json,'') "
        "FROM record_deletions WHERE (?1 = '' OR instr(fold(entity || ' ' || COALESCE(label,'') || ' ' || COALESCE(snapshot_json,'')), fold(?1)) > 0) ") +
        OrderBy(sort, {"deleted_at", "entity", "fold(COALESCE(label,''))", "(CASE WHEN restored_at IS NOT NULL THEN 2 WHEN hidden = 1 THEN 1 ELSE 0 END)"}, "deleted_at DESC, id DESC") + " LIMIT ?2 OFFSET ?3";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    BindText(st, 1, text); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        DeletionRow r;
        r.id = sqlite3_column_int(st, 0); r.entity = ColText(st, 1); r.record_id = sqlite3_column_int(st, 2); r.label = ColText(st, 3);
        r.deleted_at = ColText(st, 4); r.restored_at = ColText(st, 5); r.hidden = sqlite3_column_int(st, 6) != 0; r.snapshot = ColText(st, 7);
        out.push_back(r);
    }
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countDeletions(const std::string& text) {
    sqlite3_stmt* st = nullptr; int n = 0;
    sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM record_deletions WHERE (?1 = '' OR instr(fold(entity || ' ' || COALESCE(label,'') || ' ' || COALESCE(snapshot_json,'')), fold(?1)) > 0)", -1, &st, nullptr);
    BindText(st, 1, text);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

bool SqliteConn::restoreDeletion(int id) {
    sqlite3_stmt* st = nullptr; std::string entity; int rec = -1, hidden = 0; bool done = false;
    sqlite3_prepare_v2(db, "SELECT entity, record_id, hidden, restored_at IS NOT NULL FROM record_deletions WHERE id = ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, id);
    if (sqlite3_step(st) == SQLITE_ROW) { entity = ColText(st, 0); rec = sqlite3_column_int(st, 1); hidden = sqlite3_column_int(st, 2); done = sqlite3_column_int(st, 3) != 0; }
    sqlite3_finalize(st);
    if (rec < 0 || !hidden || done) { lastError_ = "Δεν μπορεί να επαναφερθεί (το στοιχείο δεν είναι απλώς κρυμμένο ή έχει ήδη επαναφερθεί)."; return false; }
    if (!savepoint("restore_del")) return false;
    bool ok = executeQuery("UPDATE record_deletions SET restored_at = datetime('now') WHERE id = " + std::to_string(id) + ";");
    if (ok && entity == "user") ok = executeQuery("DELETE FROM user_deletions WHERE user_id = " + std::to_string(rec) + ";");
    if (!ok) { rollbackTo("restore_del"); return false; }
    return release("restore_del");
}

int SqliteConn::addInstallmentPlan(const std::vector<Payment>& lines, const std::string& label, int installments,
                                   const std::string& every, const std::string& receiptMode, const Receipt* firstReceipt) {
    if (installments < 2) { lastError_ = "Οι δόσεις πρέπει να είναι τουλάχιστον 2."; return -1; }
    if (lines.size() < 2) { lastError_ = "Το πρόγραμμα δόσεων χρειάζεται τουλάχιστον 2 χρεώσεις."; return -1; }
    long long total = 0; for (auto& l : lines) total += ToCents(l.amount_due);
    if (total <= 0) { lastError_ = "Το ποσό πρέπει να είναι μεγαλύτερο από 0."; return -1; }
    if (!savepoint("plan")) return -1;
    auto fail = [&]() { rollbackTo("plan"); lastError_ = "Δεν αποθηκεύτηκε τίποτα: " + lastError_; return -1; };
    bool each = receiptMode == "each";
    int first = addPaymentsWithReceipt(lines, "Δόσεις: " + label, each ? firstReceipt : nullptr);
    if (first < 0) return fail();
    int batchId = getPaymentById(first).batch_id;
    if (!each && firstReceipt) {          // keep how the first installment was paid; its receipt comes at the end
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "UPDATE payments SET method = ?, reference = NULLIF(?, '') WHERE batch_id = ? AND receipt_id IS NULL", -1, &st, nullptr);
        sqlite3_bind_text(st, 1, firstReceipt->method.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, firstReceipt->bank_ref.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 3, batchId);
        int rc = sqlite3_step(st); sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
    }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO payment_plans (batch_id, installments, every, receipt_mode, total) VALUES (?,?,?,?,?)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, batchId); sqlite3_bind_int(st, 2, installments);
    sqlite3_bind_text(st, 3, every.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, each ? "each" : "end", -1, SQLITE_STATIC);
    sqlite3_bind_double(st, 5, FromCents(total));
    int rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
    int planId = (int)sqlite3_last_insert_rowid(db);
    if (!closePlanIfPaid(batchId)) return fail();
    if (!release("plan")) return fail();
    return planId;
}

// An "end"-mode plan whose installments are all paid gets its ONE receipt now, for all the money paid on it that has
// no receipt yet. Called inside the caller's transaction after money is allocated.
bool SqliteConn::closePlanIfPaid(int batchId) {
    // v40: a plan's one receipt is issued by issueDueReceipts when its last installment is paid (any receipt mode).
    // Its last open installment can also go away (removed) instead of being paid: then the paid ones are handed to the
    // same check, which issues the plan's receipt when the operation is released (nothing happens if it is still open).
    if (batchId > 0) {
        if (getPlanForBatch(batchId).id < 0) return true;
        return executeQuery("INSERT OR IGNORE INTO temp.receipt_due (charge_id) SELECT id FROM charges WHERE batch_id = " + std::to_string(batchId) +
                            " AND direction = 'in' AND status != 'future' AND CAST(ROUND(balance*100) AS INTEGER) <= 0;");
    }
    PaymentPlan plan = getPlanForBatch(batchId);
    if (plan.id < 0 || plan.receipt_mode != "end" || plan.receipt_id > 0) return true;
    sqlite3_stmt* st = nullptr; int open = 0;
    sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM charges WHERE batch_id = ? AND (status = 'future' OR CAST(ROUND(balance*100) AS INTEGER) > 0)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, batchId);
    if (sqlite3_step(st) == SQLITE_ROW) open = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (open > 0) return true;
    std::vector<int> ids; int user = -1; std::string method = "cash", date;
    sqlite3_prepare_v2(db,
        "SELECT DISTINCT m.id, COALESCE(m.user_id,-1), m.method, m.pay_date FROM payments m "
        "JOIN allocations a ON a.payment_id = m.id JOIN charges c ON c.id = a.charge_id "
        "WHERE c.batch_id = ? AND m.direction = 'in' "
        "AND (m.receipt_id IS NULL OR (SELECT status FROM receipts r WHERE r.id = m.receipt_id) = 'void') ORDER BY m.pay_date, m.id", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, batchId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        ids.push_back(sqlite3_column_int(st, 0)); user = sqlite3_column_int(st, 1);
        std::string mth = ColText(st, 2); if (mth != "unspecified" && !mth.empty()) method = mth;
        date = ColText(st, 3);
    }
    sqlite3_finalize(st);
    if (ids.empty()) return true;
    Receipt r; r.user_id = user; r.issue_date = date; r.method = method;
    r.notes = "Εξόφληση σε " + std::to_string(plan.installments) + " δόσεις — " + plan.label;
    return issueReceiptInTx(r, ids) > 0;
}

DataConn::PaymentPlan SqliteConn::getPlanForBatch(int batchId) {
    PaymentPlan p;
    if (batchId <= 0) return p;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db,
        "SELECT pl.id, pl.batch_id, pl.installments, pl.every, pl.receipt_mode, COALESCE(b.label,''), datetime(pl.created_at,'localtime'), pl.total, "
        "  (SELECT COALESCE(SUM(CAST(ROUND(c.amount_paid*100) AS INTEGER)),0) FROM charges c WHERE c.batch_id = pl.batch_id), "
        "  (SELECT COUNT(DISTINCT c.charge_date) FROM charges c WHERE c.batch_id = pl.batch_id AND c.status != 'future' "
        "     AND NOT EXISTS (SELECT 1 FROM charges x WHERE x.batch_id = c.batch_id AND x.charge_date = c.charge_date "
        "                     AND (x.status = 'future' OR CAST(ROUND(x.balance*100) AS INTEGER) > 0))), "
        "  COALESCE((SELECT rl.receipt_id FROM receipt_lines rl JOIN charges c ON c.id = rl.charge_id "
        "            JOIN receipts r ON r.id = rl.receipt_id WHERE c.batch_id = pl.batch_id AND r.status = 'issued' "
        "            ORDER BY rl.receipt_id DESC LIMIT 1), -1) "
        "FROM payment_plans pl LEFT JOIN payment_batches b ON b.id = pl.batch_id WHERE pl.batch_id = ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, batchId);
    if (sqlite3_step(st) == SQLITE_ROW) {
        p.id = sqlite3_column_int(st, 0); p.batch_id = sqlite3_column_int(st, 1); p.installments = sqlite3_column_int(st, 2);
        p.every = ColText(st, 3); p.receipt_mode = ColText(st, 4); p.label = ColText(st, 5); p.created_at = ColText(st, 6);
        p.total = RoundMoney(sqlite3_column_double(st, 7)); p.paid = FromCents(sqlite3_column_int64(st, 8));
        p.paidInstallments = sqlite3_column_int(st, 9); p.receipt_id = sqlite3_column_int(st, 10);
        if (p.label.rfind("Δόσεις: ", 0) == 0) p.label = p.label.substr(std::string("Δόσεις: ").size());
    }
    sqlite3_finalize(st);
    return p;
}



// --- OFFERS ------------------------------------------------------------------------------------------------------
static const char* kOfferCols =
    "o.id, o.name, o.kind, o.value, COALESCE(o.user_id,-1), o.target_type, COALESCE(o.target_id,-1), o.valid_from, o.valid_to, "
    "o.status, COALESCE(o.note,''), COALESCE(o.cancel_reason,''), datetime(o.created_at,'localtime'), "
    "(SELECT COUNT(*) FROM offer_uses u WHERE u.offer_id = o.id), "
    "(SELECT COALESCE(SUM(CAST(ROUND(u.discount*100) AS INTEGER)),0) FROM offer_uses u WHERE u.offer_id = o.id) ";

static std::vector<Offer> ReadOffers(sqlite3_stmt* st) {
    std::vector<Offer> out;
    while (sqlite3_step(st) == SQLITE_ROW) {
        Offer o;
        o.id = sqlite3_column_int(st, 0); o.name = ColText(st, 1); o.kind = ColText(st, 2); o.value = sqlite3_column_double(st, 3);
        o.user_id = sqlite3_column_int(st, 4); o.target_type = ColText(st, 5); o.target_id = sqlite3_column_int(st, 6);
        o.valid_from = ColText(st, 7); o.valid_to = ColText(st, 8); o.status = ColText(st, 9); o.note = ColText(st, 10);
        o.cancel_reason = ColText(st, 11); o.created_at = ColText(st, 12); o.uses = sqlite3_column_int(st, 13);
        o.given = FromCents(sqlite3_column_int64(st, 14));
        out.push_back(o);
    }
    sqlite3_finalize(st);
    return out;
}

std::vector<Offer> SqliteConn::getOffers() {
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, (std::string("SELECT ") + kOfferCols + "FROM offers o ORDER BY o.id DESC").c_str(), -1, &st, nullptr);
    return ReadOffers(st);
}

int SqliteConn::saveOffer(const Offer& in) {
    Offer o = in;
    if (o.name.find_first_not_of(" \t") == std::string::npos) { lastError_ = "Η προσφορά χρειάζεται όνομα."; return -1; }
    if (o.value <= 0 || (o.kind == "percent" && o.value > 100)) { lastError_ = "Μη έγκυρη τιμή έκπτωσης."; return -1; }
    if (o.valid_to < o.valid_from) { lastError_ = "Η λήξη είναι πριν από την έναρξη."; return -1; }
    if (o.kind == "fixed") o.value = RoundMoney(o.value);
    sqlite3_stmt* st = nullptr;
    if (o.id <= 0)
        sqlite3_prepare_v2(db, "INSERT INTO offers (name, kind, value, user_id, target_type, target_id, valid_from, valid_to, note) "
                               "VALUES (?1,?2,?3,?4,?5,?6,?7,?8,?9)", -1, &st, nullptr);
    else
        sqlite3_prepare_v2(db, "UPDATE offers SET name=?1, kind=?2, value=?3, user_id=?4, target_type=?5, target_id=?6, valid_from=?7, "
                               "valid_to=?8, note=?9 WHERE id=?10", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, o.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, o.kind.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 3, o.value);
    if (o.user_id > 0) sqlite3_bind_int(st, 4, o.user_id); else sqlite3_bind_null(st, 4);
    sqlite3_bind_text(st, 5, o.target_type.c_str(), -1, SQLITE_TRANSIENT);
    if (o.target_type != "all" && o.target_id > 0) sqlite3_bind_int(st, 6, o.target_id); else sqlite3_bind_null(st, 6);
    sqlite3_bind_text(st, 7, o.valid_from.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 8, o.valid_to.c_str(), -1, SQLITE_TRANSIENT);
    if (o.note.empty()) sqlite3_bind_null(st, 9); else sqlite3_bind_text(st, 9, o.note.c_str(), -1, SQLITE_TRANSIENT);
    if (o.id > 0) sqlite3_bind_int(st, 10, o.id);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return -1;
    return o.id > 0 ? o.id : (int)sqlite3_last_insert_rowid(db);
}

bool SqliteConn::cancelOffer(int id, const std::string& reason) {
    if (reason.find_first_not_of(" \t") == std::string::npos) { lastError_ = "Η ακύρωση χρειάζεται αιτιολογία."; return false; }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "UPDATE offers SET status = 'cancelled', cancel_reason = ? WHERE id = ? AND status = 'active'", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, reason.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 2, id);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE && sqlite3_changes(db) == 1;
}

std::vector<Offer> SqliteConn::getClientOffers(int userId, const std::string& date) {
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, (std::string("SELECT ") + kOfferCols +
        "FROM offers o WHERE o.status = 'active' AND o.valid_to >= ?1 AND (o.user_id IS NULL OR o.user_id = ?2) "
        "ORDER BY o.valid_to, o.id").c_str(), -1, &st, nullptr);
    sqlite3_bind_text(st, 1, date.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 2, userId);
    return ReadOffers(st);
}
std::vector<Offer> SqliteConn::findOffers(int userId, int serviceId, int packageId, const std::string& date) {
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, (std::string("SELECT ") + kOfferCols +
        "FROM offers o WHERE o.status = 'active' AND o.valid_from <= ?1 AND o.valid_to >= ?1 "
        "AND (o.user_id IS NULL OR o.user_id = ?2) "
        "AND (o.target_type = 'all' OR (o.target_type = 'service' AND o.target_id = ?3) OR (o.target_type = 'package' AND o.target_id = ?4)) "
        "ORDER BY o.user_id IS NULL, o.id").c_str(), -1, &st, nullptr);
    sqlite3_bind_text(st, 1, date.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 2, userId); sqlite3_bind_int(st, 3, serviceId); sqlite3_bind_int(st, 4, packageId);
    return ReadOffers(st);
}

// --- PAGED LOOKUPS -------------------------------------------------------------------------------------------------
// Everything below searches and pages in SQL, so the screens stay instant whatever the number of rows.
static void BindText(sqlite3_stmt* st, int i, const std::string& s) { sqlite3_bind_text(st, i, s.c_str(), -1, SQLITE_TRANSIENT); }

static const char* kBldWhere = " WHERE (?1 = '' OR instr(fold(address || ' ' || COALESCE(area,'') || ' ' || COALESCE(postal_code,'') || ' ' || COALESCE(afm,'')), fold(?1)) > 0) ";
std::vector<Building> SqliteConn::pageBuildings(const std::string& text, int offset, int limit) {
    std::vector<Building> out; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, (std::string("SELECT id, address, area, postal_code, afm, created_at FROM buildings") + kBldWhere +
                            "ORDER BY address, id LIMIT ?2 OFFSET ?3").c_str(), -1, &st, nullptr);
    BindText(st, 1, text); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        Building b; b.id = sqlite3_column_int(st, 0); b.address = ColText(st, 1); b.area = ColText(st, 2);
        b.postal_code = ColText(st, 3); b.afm = ColText(st, 4); b.created_at = ColText(st, 5); out.push_back(b);
    }
    sqlite3_finalize(st); return out;
}
int SqliteConn::countBuildings(const std::string& text) {
    sqlite3_stmt* st = nullptr; int n = 0;
    sqlite3_prepare_v2(db, (std::string("SELECT COUNT(*) FROM buildings") + kBldWhere).c_str(), -1, &st, nullptr);
    BindText(st, 1, text);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st); return n;
}

static const char* kPkgFrom =
    " FROM master_services m LEFT JOIN master_service_components mc ON mc.master_service_id = m.id AND mc.removed_at IS NULL "
    " LEFT JOIN services s ON s.id = mc.service_id LEFT JOIN service_costs sc ON sc.service_id = s.id WHERE m.active = 1 GROUP BY m.id "
    " HAVING (?1 = '' OR words(m.label || ' ' || COALESCE(m.code,'') || ' ' || COALESCE(m.special_code,'') || ' ' || COALESCE(group_concat(s.label || ' ' || COALESCE(s.code,''), ' '), ''), ?1)) ";
std::vector<DataConn::PackageRow> SqliteConn::pagePackages(const std::string& text, const SortSpec& sort, int offset, int limit) {
    std::vector<PackageRow> out; sqlite3_stmt* st = nullptr;
    std::string order = OrderBy(sort, {"fold(m.label)", "n", "tc", "cc", "m.created_at", "fold(COALESCE(m.code,''))", "fold(COALESCE(m.special_code,''))"}, "fold(m.label), m.id");
    std::string sql = std::string("SELECT m.id, m.label, COALESCE(datetime(m.created_at,'localtime'),''), COUNT(s.id) AS n, "
        "COALESCE(CAST(ROUND(m.fixed_price*100) AS INTEGER), SUM(COALESCE(CAST(ROUND(mc.line_price*100) AS INTEGER), CAST(ROUND(COALESCE(mc.unit_price, s.suggested_price)*100) AS INTEGER) * MAX(1, COALESCE(mc.qty,1)))), 0) AS tc, "
        "COALESCE(SUM(CAST(ROUND(sc.cost*100) AS INTEGER) * MAX(1, COALESCE(mc.qty,1))), 0) AS cc, "
        "COALESCE(group_concat(CASE WHEN COALESCE(mc.qty,1) > 1 THEN mc.qty || '× ' ELSE '' END || s.label || ' (' || replace(printf('%.2f', COALESCE(mc.unit_price, s.suggested_price)), '.', ',') || ' €)', ', '), ''), COALESCE(m.code,''), COALESCE(m.special_code,'')") + kPkgFrom +
        order + " LIMIT ?2 OFFSET ?3";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    BindText(st, 1, text); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        PackageRow r; r.pkg.id = sqlite3_column_int(st, 0); r.pkg.label = ColText(st, 1); r.pkg.created_at = ColText(st, 2);
        r.components = sqlite3_column_int(st, 3); r.total = FromCents(sqlite3_column_int64(st, 4)); r.totalCost = FromCents(sqlite3_column_int64(st, 5)); r.parts = ColText(st, 6);
        r.pkg.code = ColText(st, 7); r.pkg.special_code = ColText(st, 8);
        out.push_back(r);
    }
    sqlite3_finalize(st); return out;
}
int SqliteConn::countPackages(const std::string& text) {
    sqlite3_stmt* st = nullptr; int n = 0;
    sqlite3_prepare_v2(db, (std::string("SELECT COUNT(*) FROM (SELECT m.id") + kPkgFrom + ")").c_str(), -1, &st, nullptr);
    BindText(st, 1, text);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st); return n;
}

static const char* kJcWhere = " WHERE (?1 = '' OR instr(fold(s.label || ' ' || COALESCE(s.extra_notes,'')), fold(?1)) > 0) ";
std::vector<JointService> SqliteConn::pageJointCatalog(const std::string& text, int offset, int limit, const SortSpec& sort) {
    const std::string order = OrderBy(sort, {"fold(s.label)", "fold(COALESCE(s.extra_notes,''))", "s.created_at"}, "fold(s.label), j.id");
    std::vector<JointService> out; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, (std::string("SELECT j.id, s.id, s.label, s.extra_notes, COALESCE(datetime(s.created_at,'localtime'),''), j.kind, j.active, s.suggested_price "
                            "FROM joint_services j JOIN services s ON s.id = j.service_id") + kJcWhere +
                            order + " LIMIT ?2 OFFSET ?3").c_str(), -1, &st, nullptr);
    BindText(st, 1, text); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        JointService j; j.id = sqlite3_column_int(st, 0); j.service.id = sqlite3_column_int(st, 1); j.service.label = ColText(st, 2);
        j.service.extra_notes = ColText(st, 3); j.service.created_at = ColText(st, 4); j.kind = ColText(st, 5);
        j.active = sqlite3_column_int(st, 6) != 0; j.service.suggested_price = RoundMoney(sqlite3_column_double(st, 7));
        out.push_back(j);
    }
    sqlite3_finalize(st); return out;
}
int SqliteConn::countJointCatalog(const std::string& text) {
    sqlite3_stmt* st = nullptr; int n = 0;
    sqlite3_prepare_v2(db, (std::string("SELECT COUNT(*) FROM joint_services j JOIN services s ON s.id = j.service_id") + kJcWhere).c_str(), -1, &st, nullptr);
    BindText(st, 1, text);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st); return n;
}

// same columns as kJointOpCols (ReadJointOp), plus sortable aliases
static const char* kJointOpPaged =
    "SELECT o.id, COALESCE(o.building_id, -1), o.source_type, o.source_id, o.kind, o.label, o.total, o.op_date, o.params_json, "
    "COALESCE(o.note,''), o.batch_id, datetime(o.created_at,'localtime'), COALESCE(b.address,'') AS addr, "
    "(SELECT COUNT(*) FROM joint_shares s WHERE s.op_id = o.id AND s.included = 1) AS inc, "
    "(SELECT COUNT(*) FROM joint_shares s WHERE s.op_id = o.id AND s.included = 0) AS exc, "
    "(SELECT COALESCE(SUM(CASE c.direction WHEN 'out' THEN -1 ELSE 1 END * CAST(ROUND(c.amount_paid*100) AS INTEGER)), 0) FROM charges c WHERE c.batch_id = o.batch_id) AS paidc, "
    "CAST(ROUND(o.total*100) AS INTEGER) AS totc, "
    "(SELECT COALESCE(SUM(CAST(ROUND(x.balance*100) AS INTEGER)), 0) FROM charges x WHERE x.direction = 'out' "
    "   AND x.batch_id = CAST(json_extract(o.params_json, '$.cost_batch') AS INTEGER)) AS costowc "
    "FROM joint_ops o LEFT JOIN buildings b ON b.id = o.building_id "
    "WHERE (?1 <= 0 OR o.building_id = ?1) AND (?2 = '' OR instr(fold(o.label || ' ' || COALESCE(b.address,'')), fold(?2)) > 0) ";
std::vector<JointOp> SqliteConn::pageJointOps(int buildingId, const std::string& text, const SortSpec& sort, int offset, int limit, bool onlyOpen,
                                                const std::vector<int>& serviceIds, const std::string& fromDate, const std::string& toDate) {
    static const std::string kCost = "(SELECT COALESCE(SUM(CAST(ROUND(x.amount_due*100) AS INTEGER)),0) FROM charges x WHERE x.direction = 'out' AND x.batch_id = CAST(json_extract(o.params_json, '$.cost_batch') AS INTEGER))";
    std::string order = OrderBy(sort, {"o.op_date", "fold(addr)", "fold(o.label)", kCost, "totc", "MIN(paidc, totc)", "(totc - MIN(paidc, totc))",
                                       "(CASE WHEN totc > 0 THEN MIN(paidc, totc) * 1.0 / totc ELSE 1 END)", "inc", "exc"}, "o.op_date DESC, o.id DESC");
    std::vector<JointOp> out; sqlite3_stmt* st = nullptr;
    std::string svc = serviceIds.empty() ? std::string() : " AND EXISTS (SELECT 1 FROM charges xs WHERE xs.batch_id = o.batch_id AND xs.service_id IN (" + IdListSql(serviceIds) + ")) ";
    std::string sql = std::string(kJointOpPaged) + " AND (?5 = 0 OR (totc - MIN(paidc, totc)) > 0 OR costowc > 0) AND (?6 = '' OR o.op_date >= ?6) AND (?7 = '' OR o.op_date <= ?7) " + svc + order + " LIMIT ?3 OFFSET ?4";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, buildingId); BindText(st, 2, text); sqlite3_bind_int(st, 3, limit); sqlite3_bind_int(st, 4, offset); sqlite3_bind_int(st, 5, onlyOpen ? 1 : 0);
    BindText(st, 6, fromDate); BindText(st, 7, toDate);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadJointOp(st));
    sqlite3_finalize(st); return out;
}
int SqliteConn::countJointOps(int buildingId, const std::string& text, double* total, double* paid, bool onlyOpen,
                              const std::vector<int>& serviceIds, const std::string& fromDate, const std::string& toDate) {
    sqlite3_stmt* st = nullptr; int n = 0;
    std::string sql = std::string("SELECT COUNT(*), COALESCE(SUM(totc),0), COALESCE(SUM(MIN(paidc, totc)),0) FROM (") + kJointOpPaged +
                      " AND (?5 = 0 OR (totc - MIN(paidc, totc)) > 0 OR costowc > 0) AND (?6 = '' OR o.op_date >= ?6) AND (?7 = '' OR o.op_date <= ?7) " +
                      (serviceIds.empty() ? std::string() : " AND EXISTS (SELECT 1 FROM charges xs WHERE xs.batch_id = o.batch_id AND xs.service_id IN (" + IdListSql(serviceIds) + ")) ") + ")";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return 0; }
    sqlite3_bind_int(st, 1, buildingId); BindText(st, 2, text); sqlite3_bind_int(st, 5, onlyOpen ? 1 : 0); BindText(st, 6, fromDate); BindText(st, 7, toDate);
    if (sqlite3_step(st) == SQLITE_ROW) {
        n = sqlite3_column_int(st, 0);
        if (total) *total = FromCents(sqlite3_column_int64(st, 1));
        if (paid) *paid = FromCents(sqlite3_column_int64(st, 2));
    }
    sqlite3_finalize(st); return n;
}

static const char* kBuyersFrom =
    " FROM charges ch JOIN master_service_components mc ON mc.service_id = ch.service_id AND mc.master_service_id = ?1 AND mc.removed_at IS NULL "
    " JOIN users u ON u.id = ch.user_id JOIN services s ON s.id = ch.service_id "
    " GROUP BY ch.user_id "
    " HAVING (?2 = '' OR instr(fold(u.full_name), fold(?2)) > 0) "
    " AND (?3 = 0 OR (?3 = 1 AND COUNT(DISTINCT ch.service_id) = (SELECT COUNT(*) FROM master_service_components x WHERE x.master_service_id = ?1 AND x.removed_at IS NULL)) "
    "            OR (?3 = 2 AND COUNT(DISTINCT ch.service_id) < (SELECT COUNT(*) FROM master_service_components x WHERE x.master_service_id = ?1 AND x.removed_at IS NULL))) ";

std::vector<int> SqliteConn::getManagedBuildings() {
    std::vector<int> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT m.building_id FROM managed_buildings m JOIN buildings b ON b.id = m.building_id "
                               "WHERE m.active = 1 ORDER BY b.address", -1, &st, nullptr) == SQLITE_OK)
        while (sqlite3_step(st) == SQLITE_ROW) out.push_back(sqlite3_column_int(st, 0));
    sqlite3_finalize(st);
    return out;
}

bool SqliteConn::isBuildingManaged(int buildingId) {
    sqlite3_stmt* st = nullptr; bool yes = false;
    if (sqlite3_prepare_v2(db, "SELECT 1 FROM managed_buildings WHERE building_id = ? AND active = 1", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, buildingId);
        yes = sqlite3_step(st) == SQLITE_ROW;
    }
    sqlite3_finalize(st);
    return yes;
}

bool SqliteConn::setBuildingManaged(int buildingId, bool on) {
    if (getBuildingById(buildingId).id < 0) { lastError_ = "Η πολυκατοικία δεν υπάρχει."; return false; }
    std::string sid = std::to_string(buildingId);
    // the row is kept when management ends (history); starting again re-opens it
    return on ? executeQuery("INSERT INTO managed_buildings (building_id) VALUES (" + sid + ") "
                             "ON CONFLICT(building_id) DO UPDATE SET active = 1, ended_at = NULL;")
              : executeQuery("UPDATE managed_buildings SET active = 0, ended_at = datetime('now') WHERE building_id = " + sid + ";");
}

std::vector<User> SqliteConn::getBuildingResidents(int buildingId) {
    std::vector<User> out; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, (std::string(kUserSelect) + "WHERE b.id = ? ORDER BY a.label, u.full_name").c_str(), -1, &st, nullptr);
    sqlite3_bind_int(st, 1, buildingId);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(MapUserRow(st));
    sqlite3_finalize(st); return out;
}

std::map<int, std::vector<int>> SqliteConn::getPackagePartners(int id) {
    std::map<int, std::vector<int>> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT service_id, copy_no, partner_id FROM package_line_partners WHERE master_service_id = ?1 ORDER BY service_id, copy_no", -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, id);
    while (sqlite3_step(st) == SQLITE_ROW) {
        auto& v = out[sqlite3_column_int(st, 0)]; const int k = sqlite3_column_int(st, 1);
        if ((int)v.size() <= k) v.resize(k + 1, -1);
        v[k] = sqlite3_column_int(st, 2);
    }
    sqlite3_finalize(st); return out;
}
bool SqliteConn::setPackagePartners(int id, int sid, const std::vector<int>& per) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "DELETE FROM package_line_partners WHERE master_service_id = ?1 AND service_id = ?2", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
    sqlite3_bind_int(st, 1, id); sqlite3_bind_int(st, 2, sid); bool ok = sqlite3_step(st) == SQLITE_DONE; sqlite3_finalize(st);
    for (int k = 0; ok && k < (int)per.size(); k++) {
        if (per[k] <= 0) continue;
        if (sqlite3_prepare_v2(db, "INSERT INTO package_line_partners (master_service_id, service_id, copy_no, partner_id) VALUES (?1,?2,?3,?4)", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
        sqlite3_bind_int(st, 1, id); sqlite3_bind_int(st, 2, sid); sqlite3_bind_int(st, 3, k); sqlite3_bind_int(st, 4, per[k]);
        ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
    }
    return ok;
}
std::map<int, DataConn::PackagePayout> SqliteConn::getPackagePayouts(int id) {
    std::map<int, PackagePayout> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT service_id, mode, cost, pay_now, pct, vat FROM package_line_payout WHERE master_service_id = ?1", -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, id);
    while (sqlite3_step(st) == SQLITE_ROW) {
        PackagePayout p; p.service_id = sqlite3_column_int(st, 0); p.mode = ColText(st, 1); p.cost = RoundMoney(sqlite3_column_double(st, 2));
        p.payNow = sqlite3_column_int(st, 3) != 0; p.pct = sqlite3_column_double(st, 4); p.vat = sqlite3_column_double(st, 5);
        out[p.service_id] = p;
    }
    sqlite3_finalize(st); return out;
}
bool SqliteConn::setPackagePayout(int id, const PackagePayout& p) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "INSERT INTO package_line_payout (master_service_id, service_id, mode, cost, pay_now, pct, vat) VALUES (?1,?2,?3,?4,?5,?6,?7) "
                               "ON CONFLICT(master_service_id, service_id) DO UPDATE SET mode = excluded.mode, cost = excluded.cost, pay_now = excluded.pay_now, pct = excluded.pct, vat = excluded.vat",
                           -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
    sqlite3_bind_int(st, 1, id); sqlite3_bind_int(st, 2, p.service_id); sqlite3_bind_text(st, 3, p.mode == "settle" ? "settle" : "cost", -1, SQLITE_STATIC);
    sqlite3_bind_double(st, 4, p.cost); sqlite3_bind_int(st, 5, p.payNow ? 1 : 0); sqlite3_bind_double(st, 6, p.pct); sqlite3_bind_double(st, 7, p.vat);
    const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
    return ok;
}
bool SqliteConn::setPackageCodes(int id, const std::string& code, const std::string& specialCode) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "UPDATE master_services SET code = NULLIF(?2,''), special_code = NULLIF(?3,'') WHERE id = ?1", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
    sqlite3_bind_int(st, 1, id); sqlite3_bind_text(st, 2, code.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, specialCode.c_str(), -1, SQLITE_TRANSIENT);
    const bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
    return ok;
}
bool SqliteConn::renameMasterService(int id, const std::string& label) {
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "UPDATE master_services SET label = ? WHERE id = ? AND active = 1", -1, &st, nullptr);
    sqlite3_bind_text(st, 1, label.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, id);
    int rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return false; }
    return true;
}
std::string SqliteConn::getPackageLabel(int pkgId) {
    sqlite3_stmt* st = nullptr; std::string l;
    sqlite3_prepare_v2(db, "SELECT label FROM master_services WHERE id = ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, pkgId);
    if (sqlite3_step(st) == SQLITE_ROW) l = ColText(st, 0);
    sqlite3_finalize(st); return l;
}
JointService SqliteConn::getJointServiceById(int id) {
    JointService j; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT j.id, s.id, s.label, s.extra_notes, s.created_at, j.kind, j.active, s.suggested_price "
                           "FROM joint_services j JOIN services s ON s.id = j.service_id WHERE j.id = ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, id);
    if (sqlite3_step(st) == SQLITE_ROW) {
        j.id = sqlite3_column_int(st, 0); j.service.id = sqlite3_column_int(st, 1); j.service.label = ColText(st, 2);
        j.service.extra_notes = ColText(st, 3); j.service.created_at = ColText(st, 4); j.kind = ColText(st, 5);
        j.active = sqlite3_column_int(st, 6) != 0; j.service.suggested_price = RoundMoney(sqlite3_column_double(st, 7));
    }
    sqlite3_finalize(st); return j;
}

// --- ΤΑΜΕΙΟ: money in and out --------------------------------------------------------------------------
namespace {
// A WHERE clause and its binds, kept side by side so they never get out of step.
struct SqlBinds {
    std::string where = " WHERE 1=1";
    std::vector<std::pair<bool, std::string>> b;      // (is text, value)
    void text(const std::string& c, const std::string& v) { where += c; b.push_back({true, v}); }
    void num(const std::string& c, int v) { where += c; b.push_back({false, std::to_string(v)}); }
    void bind(sqlite3_stmt* st) const {
        for (size_t i = 0; i < b.size(); i++) {
            if (b[i].first) sqlite3_bind_text(st, (int)i + 1, b[i].second.c_str(), -1, SQLITE_TRANSIENT);
            else sqlite3_bind_int(st, (int)i + 1, std::atoi(b[i].second.c_str()));
        }
    }
};
// who: the client for money in; for money out the partner it paid (through its bills), else the client it was for
const char* kMoneyWho =
    "COALESCE(CASE WHEN m.direction = 'out' THEN (SELECT pr.name FROM allocations a JOIN partner_costs pc ON pc.charge_id = a.charge_id "
    "JOIN partners pr ON pr.id = pc.partner_id WHERE a.payment_id = m.id LIMIT 1) END, u.full_name, '')";
SqlBinds MoneyWhere(const DataConn::MoneyQuery& q) {
    SqlBinds w;
    if (!q.fromDate.empty()) w.text(" AND m.pay_date >= ?", q.fromDate);
    if (!q.toDate.empty()) w.text(" AND m.pay_date <= ?", q.toDate);
    if (q.direction == "in" || q.direction == "out") w.text(" AND m.direction = ?", q.direction);
    if (!q.method.empty()) w.text(" AND m.method = ?", q.method);
    {   // money is "receipted" when its own (old-style) receipt or a receipt of a charge it paid is issued
        const std::string has = "(m.receipt_id IN (SELECT id FROM receipts WHERE status = 'issued') OR EXISTS (SELECT 1 FROM allocations ra "
                                "JOIN receipt_lines rl ON rl.charge_id = ra.charge_id JOIN receipts rr ON rr.id = rl.receipt_id WHERE ra.payment_id = m.id AND rr.status = 'issued'))";
        if (q.receipt == 1) w.where += " AND " + has;
        if (q.receipt == 2) w.where += " AND m.direction = 'in' AND NOT " + has;
    }
    if (!q.text.empty()) {
        w.where += std::string(" AND (instr(fold(") + kMoneyWho + "), fold(?)) > 0 OR instr(fold(COALESCE(m.reference,'')), fold(?)) > 0"
                   " OR instr(fold(COALESCE(m.notes,'')), fold(?)) > 0)";
        w.b.push_back({true, q.text}); w.b.push_back({true, q.text}); w.b.push_back({true, q.text});
    }
    return w;
}
}


std::vector<MoneyPayment> SqliteConn::pageMoney(const MoneyQuery& q, int offset, int limit) {
    std::vector<MoneyPayment> out; sqlite3_stmt* st = nullptr;
    SqlBinds w = MoneyWhere(q);
    std::string sql = std::string("SELECT ") + kMoneyCols +
        "COALESCE((SELECT SUM(CAST(ROUND(a.amount*100) AS INTEGER)) FROM allocations a WHERE a.payment_id = m.id), 0) / 100.0, " + kMoneyWho + ", "
        "COALESCE((SELECT group_concat(lbl, ', ') FROM (SELECT DISTINCT s.label AS lbl FROM allocations a JOIN charges c ON c.id = a.charge_id "
        "JOIN services s ON s.id = c.service_id WHERE a.payment_id = m.id LIMIT 4)), '') "
        "FROM payments m LEFT JOIN users u ON u.id = m.user_id" + w.where + " ORDER BY m.pay_date DESC, m.id DESC LIMIT ? OFFSET ?";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    w.bind(st);
    sqlite3_bind_int(st, (int)w.b.size() + 1, limit); sqlite3_bind_int(st, (int)w.b.size() + 2, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        MoneyPayment m;
        m.id = sqlite3_column_int(st, 0); m.user_id = sqlite3_column_int(st, 1); m.pay_date = ColText(st, 2);
        m.amount = RoundMoney(sqlite3_column_double(st, 3)); m.direction = ColText(st, 4); m.method = ColText(st, 5); m.reference = ColText(st, 6);
        m.notes = ColText(st, 7); m.receipt_id = sqlite3_column_int(st, 8); m.batch_id = sqlite3_column_int(st, 9); m.created_at = ColText(st, 10);
        m.allocated = RoundMoney(sqlite3_column_double(st, 11)); m.who = ColText(st, 12); m.what = ColText(st, 13);
        out.push_back(m);
    }
    sqlite3_finalize(st);
    return out;
}

long long SqliteConn::countMoney(const MoneyQuery& q, double* in, double* out) {
    long long n = 0; sqlite3_stmt* st = nullptr;
    SqlBinds w = MoneyWhere(q);
    // oursOnly: a payment may cover a fee and a funding together, so only its fund part is taken off
    const std::string fundPart = !q.oursOnly ? std::string() :
        " - COALESCE((SELECT SUM(CAST(ROUND(fa.amount*100) AS INTEGER)) FROM allocations fa JOIN charges fc ON fc.id = fa.charge_id "
        "WHERE fa.payment_id = m.id AND (fc.batch_id IN (SELECT batch_id FROM joint_ops WHERE kind <> 'fee' AND batch_id IS NOT NULL) "
        "OR fc.batch_id IN (SELECT CAST(json_extract(params_json,'$.cost_batch') AS INTEGER) FROM joint_ops WHERE kind <> 'fee' AND json_extract(params_json,'$.cost_batch') IS NOT NULL))), 0)";
    std::string sql = "SELECT COUNT(*), COALESCE(SUM(CASE WHEN m.direction = 'in' THEN CAST(ROUND(m.amount*100) AS INTEGER)" + fundPart + " END), 0), "
                      "COALESCE(SUM(CASE WHEN m.direction = 'out' THEN CAST(ROUND(m.amount*100) AS INTEGER)" + fundPart + " END), 0) "
                      "FROM payments m LEFT JOIN users u ON u.id = m.user_id" + w.where;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
        w.bind(st);
        if (sqlite3_step(st) == SQLITE_ROW) {
            n = sqlite3_column_int64(st, 0);
            if (in) *in = FromCents(sqlite3_column_int64(st, 1));
            if (out) *out = FromCents(sqlite3_column_int64(st, 2));
        }
    }
    sqlite3_finalize(st);
    return n;
}

// --- ΤΑΜΕΙΟ ΠΟΛΥΚΑΤΟΙΚΙΑΣ ---------------------------------------------------------------------------------
namespace {
const char* kFundBalanceSql =
    "SELECT COALESCE(SUM(CASE WHEN direction = 'in' THEN CAST(ROUND(amount*100) AS INTEGER) ELSE -CAST(ROUND(amount*100) AS INTEGER) END), 0) "
    "FROM fund_moves WHERE building_id = ?";
}

double SqliteConn::getFundBalance(int buildingId) {
    sqlite3_stmt* st = nullptr; long long c = 0;
    if (sqlite3_prepare_v2(db, kFundBalanceSql, -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, buildingId);
        if (sqlite3_step(st) == SQLITE_ROW) c = sqlite3_column_int64(st, 0);
    }
    sqlite3_finalize(st);
    return FromCents(c);
}

DataConn::FundTotals SqliteConn::getFundTotals(int buildingId) {
    FundTotals t; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT direction, kind, SUM(CAST(ROUND(amount*100) AS INTEGER)) FROM fund_moves WHERE building_id = ? GROUP BY direction, kind",
                           -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, buildingId);
        while (sqlite3_step(st) == SQLITE_ROW) {
            std::string dir = ColText(st, 0), kind = ColText(st, 1); long long c = sqlite3_column_int64(st, 2);
            double v = FromCents(c);
            if (dir == "in") t.in = FromCents(ToCents(t.in) + c); else t.out = FromCents(ToCents(t.out) + c);
            if (kind == "contribution") t.contributions = FromCents(ToCents(t.contributions) + (dir == "in" ? c : -c));
            else if (kind == "collection") t.collections = FromCents(ToCents(t.collections) + (dir == "in" ? c : -c));
            else if (kind == "expense") t.expenses = FromCents(ToCents(t.expenses) + (dir == "out" ? c : -c));
            else if (kind == "our_bill") t.ourBills = FromCents(ToCents(t.ourBills) + (dir == "out" ? c : -c));
            (void)v;
        }
    }
    sqlite3_finalize(st);
    return t;
}

int SqliteConn::countFundMoves(int buildingId, bool expensesOnly) {
    sqlite3_stmt* st = nullptr; int n = 0;
    std::string sql = std::string("SELECT COUNT(*) FROM fund_moves WHERE building_id = ?") + (expensesOnly ? " AND direction = 'out' AND kind IN ('expense','our_bill')" : "");
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, buildingId);
        if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    return n;
}

namespace {
// every move of one building with the fund's balance right after it (window over ALL its moves, filtered afterwards)
const char* kFundMovesSql =
    "SELECT * FROM (SELECT f.id, f.building_id, f.move_date, f.direction, f.kind, COALESCE(f.description,''), COALESCE(f.payee,''), "
    "  COALESCE(datetime(f.created_at,'localtime'),''), f.amount, COALESCE(f.user_id,-1), COALESCE(f.apartment_id,-1), COALESCE(f.partner_id,-1), "
    "  COALESCE(f.payment_id,-1), COALESCE(f.charge_id,-1), COALESCE(f.joint_op_id,-1), "
    "  COALESCE(u.full_name, pr.name, f.payee, ''), COALESCE(a.label,''), COALESCE(m.receipt_id,-1), "
    "  SUM(CASE WHEN f.direction = 'in' THEN CAST(ROUND(f.amount*100) AS INTEGER) ELSE -CAST(ROUND(f.amount*100) AS INTEGER) END) "
    "      OVER (ORDER BY f.move_date, f.id ROWS UNBOUNDED PRECEDING), COALESCE(f.note,'') "
    " FROM fund_moves f LEFT JOIN users u ON u.id = f.user_id LEFT JOIN partners pr ON pr.id = f.partner_id "
    " LEFT JOIN apartments a ON a.id = f.apartment_id LEFT JOIN payments m ON m.id = f.payment_id "
    " WHERE f.building_id = ?) ";
DataConn::FundMove ReadFundMove(sqlite3_stmt* st) {
    DataConn::FundMove f;
    f.id = sqlite3_column_int(st, 0); f.building_id = sqlite3_column_int(st, 1); f.date = ColText(st, 2); f.direction = ColText(st, 3);
    f.kind = ColText(st, 4); f.description = ColText(st, 5); f.payee = ColText(st, 6); f.created_at = ColText(st, 7);
    f.amount = RoundMoney(sqlite3_column_double(st, 8)); f.user_id = sqlite3_column_int(st, 9); f.apartment_id = sqlite3_column_int(st, 10);
    f.partner_id = sqlite3_column_int(st, 11); f.payment_id = sqlite3_column_int(st, 12); f.charge_id = sqlite3_column_int(st, 13);
    f.joint_op_id = sqlite3_column_int(st, 14); f.who = ColText(st, 15); f.apartment = ColText(st, 16); f.receipt_id = sqlite3_column_int(st, 17);
    f.balance = FromCents(sqlite3_column_int64(st, 18));
    f.note = ColText(st, 19);
    return f;
}
}

std::vector<DataConn::FundMove> SqliteConn::pageFundMoves(int buildingId, int offset, int limit, bool expensesOnly) {
    std::vector<FundMove> out; sqlite3_stmt* st = nullptr;
    std::string sql = std::string(kFundMovesSql) + (expensesOnly ? "WHERE direction = 'out' AND kind IN ('expense','our_bill') " : "") + "ORDER BY 3 DESC, 1 DESC LIMIT ? OFFSET ?";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadFundMove(st));
    sqlite3_finalize(st);
    fillFundPayers(buildingId, out);
    return out;
}

// «Ποιος» of each move. The moves are never rewritten: a month the building paid as one says «Πολυκατοικία» until it is analysed,
// and then the apartments that had given that money.
void SqliteConn::fillFundPayers(int buildingId, std::vector<FundMove>& moves) {
    const int wholeUser = buildingClientId(buildingId);
    auto aptName = [](const std::string& label) { return label.rfind("Διαμ", 0) == 0 || label.rfind("ΔΙΑΜ", 0) == 0 ? label : "Διαμ. " + label; };
    struct Month { bool whole = false, analysed = false; std::string apts; };
    std::map<int, Month> months; std::map<std::string, std::vector<int>> closedOn; std::map<int, int> ofMove; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT id, COALESCE(whole,0), ym || '|' || COALESCE(resolved_date,'') FROM monthly_bills WHERE building_id = ?", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, buildingId);
        while (sqlite3_step(st) == SQLITE_ROW) { months[sqlite3_column_int(st, 0)].whole = sqlite3_column_int(st, 1) != 0; closedOn[ColText(st, 2)].push_back(sqlite3_column_int(st, 0)); } }
    sqlite3_finalize(st); st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT w.bill_id, COALESCE(a.label,''), w.paid FROM bill_whole_paid w JOIN monthly_bills b ON b.id = w.bill_id LEFT JOIN apartments a ON a.id = w.apartment_id "
                               "WHERE b.building_id = ? ORDER BY w.rowid", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, buildingId);
        while (sqlite3_step(st) == SQLITE_ROW) { Month& m = months[sqlite3_column_int(st, 0)]; m.analysed = true;
            if (ToCents(sqlite3_column_double(st, 2)) > 0) m.apts += (m.apts.empty() ? "" : ", ") + aptName(ColText(st, 1)); } }
    sqlite3_finalize(st); st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT f.id, b.id FROM fund_moves f JOIN charges c ON c.id = f.charge_id JOIN joint_ops o ON o.batch_id = c.batch_id JOIN monthly_bills b ON b.op_id = o.id "
                               "WHERE f.building_id = ?", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, buildingId);
        while (sqlite3_step(st) == SQLITE_ROW) ofMove[sqlite3_column_int(st, 0)] = sqlite3_column_int(st, 1); }
    sqlite3_finalize(st);
    auto asOne = [&](int billId) { auto it = months.find(billId); return it != months.end() && !it->second.apts.empty() ? it->second.apts : std::string("Πολυκατοικία"); };
    for (auto& m : moves) {
        const std::string back = "Επιστροφή στο αποθεματικό: εισπράξεις ";
        if (m.user_id > 0 && m.user_id == wholeUser) m.payer = asOne(ofMove.count(m.id) ? ofMove[m.id] : -1);
        else if (m.apartment_id > 0) m.payer = aptName(m.apartment) + (m.who.empty() ? "" : " · " + m.who);
        else if (m.user_id > 0 || m.partner_id > 0) m.payer = m.who;
        else if (m.direction == "out" && m.kind == "expense" && m.description.rfind("Κάλυψη κόστους ", 0) == 0) m.payer = "Αποθεματικό: κάλυψη εξόδων";
        else if (m.kind == "correction" && m.description.rfind(back, 0) == 0) {      // the month's collections gave the fund its money back
            auto it = closedOn.find(m.description.substr(back.size(), 7) + "|" + m.date);
            const int bill = it != closedOn.end() && it->second.size() == 1 ? it->second[0] : -1;
            m.payer = bill > 0 && (months[bill].whole || months[bill].analysed) ? asOne(bill) : std::string("Εισπράξεις του μήνα");
        }
        else if (m.kind == "correction" && m.description.rfind("Επιστροφή στο αποθεματικό: διόρθωση εξόδων ", 0) == 0) m.payer = "Αποθεματικό: διόρθωση εξόδων";
        else if (m.kind == "opening" || m.kind == "correction") m.payer = m.direction == "in" ? "Ενημέρωση: Προσθήκη" : "Ενημέρωση: Αφαίρεση";
        else m.payer = m.who.empty() ? std::string("Πολυκατοικία") : m.who;
    }
}

// what happened until today (money that moved, what was charged) and, from today on, the contracts (an installment paid
// early is not there any more; the payment is, on its day). Nothing says who owes what.
std::vector<DataConn::CalendarEvent> SqliteConn::getCalendarEvents(const std::string& from, const std::string& to) {
    std::vector<CalendarEvent> out; sqlite3_stmt* st = nullptr;
    const std::string sql = std::string(
        "SELECT m.pay_date AS d, 'pay_in' AS k, ") + kMoneyWho + ", "      // only what comes in: what we pay out has no place in the calendar
        "   COALESCE((SELECT GROUP_CONCAT(DISTINCT COALESCE(NULLIF(o.label,''), s.label)) FROM allocations al JOIN charges c ON c.id = al.charge_id LEFT JOIN services s ON s.id = c.service_id "
        "             LEFT JOIN joint_ops o ON o.batch_id = c.batch_id WHERE al.payment_id = m.id), ''), "
        "   CAST(ROUND(m.amount*100) AS INTEGER), m.id AS ref, m.user_id, 1 AS ord, -1 AS bill, -1 AS bld "
        " FROM payments m LEFT JOIN users u ON u.id = m.user_id WHERE m.direction = 'in' AND m.pay_date BETWEEN ?1 AND ?2 AND m.pay_date <= date('now','localtime') "
        "UNION ALL "          // what was issued together (a month's expenses, a quick charge of many services) is one event
        "SELECT c.charge_date, 'charge', COALESCE(CASE WHEN o.id IS NOT NULL THEN bl.address END, u.full_name, ''), COALESCE(o.label, GROUP_CONCAT(DISTINCT s.label), ''), "
        "   SUM(CAST(ROUND(c.amount_due*100) AS INTEGER)), MIN(c.id), CASE WHEN o.id IS NOT NULL THEN -1 ELSE c.user_id END, 2, COALESCE(MAX(mb.id),-1), COALESCE(MAX(o.building_id),-1) "
        " FROM charges c LEFT JOIN users u ON u.id = c.user_id LEFT JOIN services s ON s.id = c.service_id LEFT JOIN joint_ops o ON o.batch_id = c.batch_id LEFT JOIN buildings bl ON bl.id = o.building_id LEFT JOIN monthly_bills mb ON mb.op_id = o.id "
        " WHERE c.direction = 'in' AND c.charge_date BETWEEN ?1 AND ?2 AND c.charge_date <= date('now','localtime') "
        " GROUP BY c.charge_date, COALESCE(c.batch_id, -c.id), CASE WHEN o.id IS NOT NULL THEN -1 ELSE c.user_id END "
        "UNION ALL "
        "SELECT c.charge_date, 'installment', COALESCE(u.full_name,''), k.label, SUM(CAST(ROUND(c.balance*100) AS INTEGER)), k.id, k.user_id, 3, -1, -1 "      // what is still to be paid
        " FROM charges c JOIN contracts k ON k.id = c.contract_id LEFT JOIN users u ON u.id = k.user_id "
        " WHERE c.direction = 'in' AND c.charge_date BETWEEN ?1 AND ?2 AND c.charge_date > date('now','localtime') AND c.balance > 0.005 GROUP BY c.charge_date, k.id "      // paid early: nothing to come
        "UNION ALL "
        "SELECT x.d, x.k, COALESCE(u.full_name,''), x.label, CAST(ROUND(x.total*100) AS INTEGER), x.id, x.user_id, 4, -1, -1 FROM ("
        "   SELECT id, user_id, label, total, start_date AS d, 'contract_start' AS k FROM contracts UNION ALL SELECT id, user_id, label, total, end_date, 'contract_end' FROM contracts) x "
        " LEFT JOIN users u ON u.id = x.user_id WHERE x.d BETWEEN ?1 AND ?2 AND x.d >= date('now','localtime') AND x.id NOT IN (SELECT contract_id FROM contract_cancels) "
        "ORDER BY d, ord, ref";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, from.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, to.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        CalendarEvent e; e.date = ColText(st, 0); e.kind = ColText(st, 1); e.title = ColText(st, 2); e.detail = ColText(st, 3);
        e.amount = FromCents(sqlite3_column_int64(st, 4)); e.ref_id = sqlite3_column_int(st, 5); e.user_id = sqlite3_column_type(st, 6) == SQLITE_NULL ? -1 : sqlite3_column_int(st, 6);
        e.bill_id = sqlite3_column_int(st, 8); e.building_id = sqlite3_column_int(st, 9);
        out.push_back(e);
    }
    sqlite3_finalize(st);
    return out;
}

DataConn::FundMove SqliteConn::getFundMove(int id) {
    FundMove f; sqlite3_stmt* st = nullptr; int bid = -1;
    if (sqlite3_prepare_v2(db, "SELECT building_id FROM fund_moves WHERE id = ?", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, id); if (sqlite3_step(st) == SQLITE_ROW) bid = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    if (bid < 0) return f;
    if (sqlite3_prepare_v2(db, (std::string(kFundMovesSql) + "WHERE id = ?").c_str(), -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, bid); sqlite3_bind_int(st, 2, id);
        if (sqlite3_step(st) == SQLITE_ROW) f = ReadFundMove(st);
    }
    sqlite3_finalize(st);
    { std::vector<FundMove> one{ f }; fillFundPayers(bid, one); f = one[0]; }
    return f;
}
namespace {
bool FundDateOk(const std::string& d) { int y, m, dd; return d.size() == 10 && std::sscanf(d.c_str(), "%d-%d-%d", &y, &m, &dd) == 3; }
}

int SqliteConn::fundExpense(int buildingId, double amount, const std::string& date, const std::string& description, int partnerId, const std::string& payee,
                            const std::string& note, int jointOpId) {
    if (getBuildingById(buildingId).id < 0) { lastError_ = "Η πολυκατοικία δεν υπάρχει."; return -1; }
    if (ToCents(amount) <= 0) { lastError_ = "Το ποσό πρέπει να είναι μεγαλύτερο από 0."; return -1; }
    if (!FundDateOk(date)) { lastError_ = "Μη έγκυρη ημερομηνία."; return -1; }
    // an expense may take the fund below zero (the screen warns first and asks)
    std::string desc = description; desc.erase(0, desc.find_first_not_of(" \t"));
    if (desc.empty()) { lastError_ = "Γράψτε για τι είναι το έξοδο."; return -1; }
    sqlite3_stmt* st = nullptr;
    if (jointOpId > 0 && getJointOpById(jointOpId).building_id != buildingId) { lastError_ = "Ο επιμερισμός ανήκει σε άλλη πολυκατοικία."; return -1; }
    if (sqlite3_prepare_v2(db, "INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, partner_id, payee, note, joint_op_id) "
                               "VALUES (?,?,'out',?,'expense',?,?,?,?,?)", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return -1; }
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_text(st, 2, date.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 3, RoundMoney(amount)); sqlite3_bind_text(st, 4, desc.c_str(), -1, SQLITE_TRANSIENT);
    if (partnerId > 0) sqlite3_bind_int(st, 5, partnerId); else sqlite3_bind_null(st, 5);
    if (!payee.empty()) sqlite3_bind_text(st, 6, payee.c_str(), -1, SQLITE_TRANSIENT); else sqlite3_bind_null(st, 6);
    if (!note.empty()) sqlite3_bind_text(st, 7, note.c_str(), -1, SQLITE_TRANSIENT); else sqlite3_bind_null(st, 7);
    if (jointOpId > 0) sqlite3_bind_int(st, 8, jointOpId); else sqlite3_bind_null(st, 8);
    bool ok = sqlite3_step(st) == SQLITE_DONE;
    if (!ok) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return ok ? (int)sqlite3_last_insert_rowid(db) : -1;
}

int SqliteConn::fundExpenseShared(int buildingId, double amount, const std::string& date, const std::string& description,
                                  const std::string& note, const std::vector<JointShare>& shares) {
    long long sum = 0;
    for (auto& s : shares) {
        if (ToCents(s.amount) <= 0 || s.user_id <= 0 || s.apartment_id <= 0) { lastError_ = "Κάθε μερίδιο θέλει ένοικο, διαμέρισμα και ποσό."; return -1; }
        sum += ToCents(s.amount);
    }
    if (!shares.empty() && sum != ToCents(amount)) { lastError_ = "Τα μερίδια (" + FormatMoney(FromCents(sum)) + " €) δεν κάνουν το σύνολο (" + FormatMoney(amount) + " €)."; return -1; }
    if (!executeQuery("SAVEPOINT fexp;")) return -1;
    int id = fundExpense(buildingId, amount, date, description, -1, "", note, -1);
    bool ok = id > 0;
    for (size_t i = 0; ok && i < shares.size(); i++) {
        sqlite3_stmt* st = nullptr;
        ok = sqlite3_prepare_v2(db, "INSERT INTO expense_shares (move_id, apartment_id, user_id, amount) VALUES (?,?,?,?)", -1, &st, nullptr) == SQLITE_OK;
        if (ok) {
            sqlite3_bind_int(st, 1, id); sqlite3_bind_int(st, 2, shares[i].apartment_id); sqlite3_bind_int(st, 3, shares[i].user_id);
            sqlite3_bind_double(st, 4, RoundMoney(shares[i].amount));
            ok = sqlite3_step(st) == SQLITE_DONE;
        }
        if (!ok) lastError_ = sqlite3_errmsg(db);
        sqlite3_finalize(st);
    }
    if (!ok) { std::string why = lastError_; executeQuery("ROLLBACK TO fexp; RELEASE fexp;"); lastError_ = why; return -1; }
    executeQuery("RELEASE fexp;");
    return id;
}

std::vector<JointShare> SqliteConn::getExpenseShares(int moveId) {
    std::vector<JointShare> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT e.id, e.apartment_id, e.user_id, e.amount, COALESCE(a.label,''), COALESCE(u.full_name,'') FROM expense_shares e "
                               "LEFT JOIN apartments a ON a.id = e.apartment_id LEFT JOIN users u ON u.id = e.user_id WHERE e.move_id = ? ORDER BY a.label, e.id",
                           -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, moveId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        JointShare s; s.id = sqlite3_column_int(st, 0); s.apartment_id = sqlite3_column_int(st, 1); s.user_id = sqlite3_column_int(st, 2);
        s.amount = RoundMoney(sqlite3_column_double(st, 3)); s.apartment_label = ColText(st, 4); s.user_name = ColText(st, 5); s.included = true;
        out.push_back(s);
    }
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::fundAdjust(int buildingId, double signedAmount, const std::string& date, const std::string& description, bool opening) {
    if (getBuildingById(buildingId).id < 0) { lastError_ = "Η πολυκατοικία δεν υπάρχει."; return -1; }
    long long c = ToCents(signedAmount);
    if (c == 0) { lastError_ = "Το ποσό δεν μπορεί να είναι 0."; return -1; }
    if (!FundDateOk(date)) { lastError_ = "Μη έγκυρη ημερομηνία."; return -1; }
    if (c < 0 && -c > ToCents(getFundBalance(buildingId))) { lastError_ = "Η αφαίρεση θα έκανε το ταμείο αρνητικό (υπάρχουν " + FormatMoney(getFundBalance(buildingId)) + " €)."; return -1; }
    std::string desc = description; desc.erase(0, desc.find_first_not_of(" \t"));
    if (desc.empty()) { lastError_ = "Γράψτε την αιτία."; return -1; }
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description) VALUES (?,?,?,?,?,?)",
                           -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return -1; }
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_text(st, 2, date.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, c > 0 ? "in" : "out", -1, SQLITE_STATIC); sqlite3_bind_double(st, 4, FromCents(c > 0 ? c : -c));
    sqlite3_bind_text(st, 5, opening ? "opening" : "correction", -1, SQLITE_STATIC); sqlite3_bind_text(st, 6, desc.c_str(), -1, SQLITE_TRANSIENT);
    bool ok = sqlite3_step(st) == SQLITE_DONE;
    if (!ok) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return ok ? (int)sqlite3_last_insert_rowid(db) : -1;
}

int SqliteConn::fundPayOurBill(int buildingId, int chargeId, double amount, const std::string& date) {
    Building b = getBuildingById(buildingId);
    if (b.id < 0) { lastError_ = "Η πολυκατοικία δεν υπάρχει."; return -1; }
    Payment c = getPaymentById(chargeId);
    if (c.id < 0) { lastError_ = "Η χρέωση δεν υπάρχει."; return -1; }
    sqlite3_stmt* st = nullptr; int clientId = -1;
    if (sqlite3_prepare_v2(db, "SELECT id FROM users WHERE client_building_id = ?", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, buildingId);
        if (sqlite3_step(st) == SQLITE_ROW) clientId = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    if (clientId <= 0 || c.user_id != clientId || c.direction != "in") { lastError_ = "Από το ταμείο πληρώνονται μόνο οι δικές μας χρεώσεις στην ίδια την πολυκατοικία."; return -1; }
    long long left = ToCents(c.amount_due) - ToCents(c.amount_paid);
    if (ToCents(amount) <= 0 || ToCents(amount) > left) { lastError_ = "Ποσό από 0,01 έως ό,τι μένει στη χρέωση (" + FormatMoney(FromCents(left)) + ")."; return -1; }
    if (!FundDateOk(date)) { lastError_ = "Μη έγκυρη ημερομηνία."; return -1; }
    if (ToCents(amount) > ToCents(getFundBalance(buildingId))) { lastError_ = "Δεν φτάνει το ταμείο: υπάρχουν " + FormatMoney(getFundBalance(buildingId)) + " €. Πρώτα χρηματοδότηση."; return -1; }   // no negative fund (for now)
    if (!savepoint("fund_bill")) return -1;
    auto fail = [&]() { rollbackTo("fund_bill"); lastError_ = "Δεν αποθηκεύτηκε τίποτα: " + lastError_; return -1; };
    MoneyPayment m; m.user_id = clientId; m.pay_date = date; m.amount = RoundMoney(amount); m.direction = "in"; m.method = "other";
    m.reference = "Από το ταμείο της πολυκατοικίας";
    int mid = recordPayment(m, {{-1, chargeId, RoundMoney(amount)}}, nullptr);
    if (mid < 0) return fail();
    std::string desc = getServiceById(c.service_id).label;
    if (sqlite3_prepare_v2(db, "INSERT INTO fund_moves (building_id, move_date, direction, amount, kind, description, payee, payment_id, charge_id) "
                               "VALUES (?,?,'out',?,'our_bill',?,'Εμείς (υπηρεσία μας)',?,?)", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return fail(); }
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_text(st, 2, date.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_double(st, 3, RoundMoney(amount));
    sqlite3_bind_text(st, 4, desc.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 5, mid); sqlite3_bind_int(st, 6, chargeId);
    bool ok = sqlite3_step(st) == SQLITE_DONE;
    if (!ok) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    if (!ok) return fail();
    int id = (int)sqlite3_last_insert_rowid(db);
    if (!release("fund_bill")) return fail();
    return id;
}

// --- ΕΝΟΙΚΟΙ (residents) ------------------------------------------------------------------------------------
namespace {
const char* kResidentCols =
    "SELECT r.id, r.user_id, r.apartment_id, r.full_name, COALESCE(r.phone,''), COALESCE(r.email,''), r.start_date, COALESCE(r.end_date,''), "
    "COALESCE(r.note,''), COALESCE(datetime(r.created_at,'localtime'),''), COALESCE(a.building_id,-1), COALESCE(a.label,''), COALESCE(b.address,''), COALESCE(r.legacy_user_id,-1), COALESCE(r.exit_owed,0) "
    "FROM residents r LEFT JOIN apartments a ON a.id = r.apartment_id LEFT JOIN buildings b ON b.id = a.building_id ";
DataConn::Resident ReadResident(sqlite3_stmt* st) {
    DataConn::Resident r;
    r.id = sqlite3_column_int(st, 0); r.user_id = sqlite3_column_int(st, 1); r.apartment_id = sqlite3_column_int(st, 2);
    r.full_name = ColText(st, 3); r.phone = ColText(st, 4); r.email = ColText(st, 5); r.start_date = ColText(st, 6); r.end_date = ColText(st, 7);
    r.note = ColText(st, 8); r.created_at = ColText(st, 9); r.building_id = sqlite3_column_int(st, 10); r.apartment = ColText(st, 11); r.building = ColText(st, 12);
    r.legacy_user_id = sqlite3_column_int(st, 13); r.exit_owed = RoundMoney(sqlite3_column_double(st, 14));
    return r;
}
std::string TrimR(std::string s) { size_t a = s.find_first_not_of(" \t\r\n"); if (a == std::string::npos) return ""; return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1); }
}

std::vector<DataConn::Resident> SqliteConn::getResidents(int buildingId, bool includeEnded) {
    std::vector<Resident> out; sqlite3_stmt* st = nullptr;
    std::string sql = std::string(kResidentCols) + "WHERE a.building_id = ?" + (includeEnded ? "" : " AND r.end_date IS NULL") + " ORDER BY a.label, r.start_date, r.id";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, buildingId);
        while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadResident(st));
    }
    sqlite3_finalize(st);
    return out;
}

std::vector<DataConn::Resident> SqliteConn::getResidentStays(int userId) {
    std::vector<Resident> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, (std::string(kResidentCols) + "WHERE r.user_id = ? ORDER BY r.start_date DESC, r.id DESC").c_str(), -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, userId);
        while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadResident(st));
    }
    sqlite3_finalize(st);
    return out;
}

DataConn::Resident SqliteConn::getResidentById(int id) {
    Resident r; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, (std::string(kResidentCols) + "WHERE r.id = ?").c_str(), -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, id);
        if (sqlite3_step(st) == SQLITE_ROW) r = ReadResident(st);
    }
    sqlite3_finalize(st);
    return r;
}

int SqliteConn::residentUserFor(int anyUserId) {
    sqlite3_stmt* st = nullptr; int uid = -1;
    if (sqlite3_prepare_v2(db, "SELECT user_id FROM residents WHERE user_id = ?1 OR legacy_user_id = ?1 ORDER BY (user_id = ?1) DESC, start_date DESC LIMIT 1",
                           -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, anyUserId);
        if (sqlite3_step(st) == SQLITE_ROW) uid = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    return uid;
}

int SqliteConn::addResident(const Resident& in, int reuseOf) {
    Resident r = in;
    r.full_name = TrimR(r.full_name);
    // (the name is only information now: the ties go to the apartment)  if (r.full_name.empty()) { lastError_ = "Γράψτε το όνομα του ενοίκου."; return -1; }
    if (r.start_date.size() != 10) { lastError_ = "Μη έγκυρη ημερομηνία έναρξης."; return -1; }
    sqlite3_stmt* st = nullptr; bool aptOk = false;
    std::string aptLabel;
    if (sqlite3_prepare_v2(db, "SELECT label FROM apartments WHERE id = ?", -1, &st, nullptr) == SQLITE_OK) { sqlite3_bind_int(st, 1, r.apartment_id); aptOk = sqlite3_step(st) == SQLITE_ROW; if (aptOk) aptLabel = ColText(st, 0); }
    sqlite3_finalize(st);
    if (!aptOk) { lastError_ = "Το διαμέρισμα δεν υπάρχει."; return -1; }
    if (r.full_name.empty()) r.full_name = "Ένοικος " + aptLabel;      // no name given: the apartment stands for it (the table wants a name)
    int userId = -1;
    if (reuseOf > 0) {
        Resident prev = getResidentById(reuseOf);
        if (prev.id < 0) { lastError_ = "Ο προηγούμενος ένοικος δεν βρέθηκε."; return -1; }
        if (prev.active()) { lastError_ = "Ο ένοικος μένει ήδη - πρώτα η αποχώρηση."; return -1; }
        userId = prev.user_id;
    }
    if (!savepoint("add_resident")) return -1;
    auto fail = [&]() { rollbackTo("add_resident"); lastError_ = "Δεν αποθηκεύτηκε: " + lastError_; return -1; };
    auto bindText = [](sqlite3_stmt* s, int i, const std::string& v) { if (v.empty()) sqlite3_bind_null(s, i); else sqlite3_bind_text(s, i, v.c_str(), -1, SQLITE_TRANSIENT); };
    if (userId <= 0) {
        if (sqlite3_prepare_v2(db, "INSERT INTO users (full_name, phone, email, kind, resident, apartment_id) VALUES (?,?,?,'person',1,?)", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return fail(); }
        sqlite3_bind_text(st, 1, r.full_name.c_str(), -1, SQLITE_TRANSIENT); bindText(st, 2, r.phone); bindText(st, 3, r.email); sqlite3_bind_int(st, 4, r.apartment_id);
        bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (!ok) return fail();
        userId = (int)sqlite3_last_insert_rowid(db);
    } else {
        if (sqlite3_prepare_v2(db, "UPDATE users SET full_name = ?, phone = ?, email = ?, apartment_id = ? WHERE id = ?", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return fail(); }
        sqlite3_bind_text(st, 1, r.full_name.c_str(), -1, SQLITE_TRANSIENT); bindText(st, 2, r.phone); bindText(st, 3, r.email);
        sqlite3_bind_int(st, 4, r.apartment_id); sqlite3_bind_int(st, 5, userId);
        bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
        if (!ok) return fail();
    }
    if (sqlite3_prepare_v2(db, "INSERT INTO residents (user_id, apartment_id, full_name, phone, email, start_date, note) VALUES (?,?,?,?,?,?,?)", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return fail(); }
    sqlite3_bind_int(st, 1, userId); sqlite3_bind_int(st, 2, r.apartment_id); sqlite3_bind_text(st, 3, r.full_name.c_str(), -1, SQLITE_TRANSIENT);
    bindText(st, 4, r.phone); bindText(st, 5, r.email); sqlite3_bind_text(st, 6, r.start_date.c_str(), -1, SQLITE_TRANSIENT); bindText(st, 7, r.note);
    bool ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st);
    if (!ok) return fail();
    int id = (int)sqlite3_last_insert_rowid(db);
    if (!release("add_resident")) return fail();
    return id;
}

bool SqliteConn::endResident(int id, const std::string& endDate) {
    Resident r = getResidentById(id);
    if (r.id < 0) { lastError_ = "Ο ένοικος δεν βρέθηκε."; return false; }
    if (!r.active()) { lastError_ = "Η διαμονή έχει ήδη τελειώσει."; return false; }
    if (endDate.size() != 10 || endDate < r.start_date) { lastError_ = "Η αποχώρηση δεν μπορεί να είναι πριν από την έναρξη (" + r.start_date + ")."; return false; }
    if (!savepoint("end_resident")) return false;
    std::string sid = std::to_string(id), uid = std::to_string(r.user_id);
    // what he still owes this building the day he leaves (on his record and on his old client record, if any)
    std::string owedSql = "(SELECT COALESCE(SUM(CAST(ROUND(c.balance*100) AS INTEGER)), 0) / 100.0 FROM charges c WHERE c.direction = 'in' AND c.balance > 0.005 "
                          "AND c.user_id IN (" + uid + "," + std::to_string(r.legacy_user_id) + ") "
                          "AND c.batch_id IN (SELECT batch_id FROM joint_ops WHERE building_id = " + std::to_string(r.building_id) + "))";
    bool ok = executeQuery("UPDATE residents SET end_date = '" + endDate + "', exit_owed = " + owedSql + " WHERE id = " + sid + ";") &&
              // where his record "lives" now: another stay still open, or nowhere
              executeQuery("UPDATE users SET apartment_id = (SELECT apartment_id FROM residents WHERE user_id = " + uid + " AND end_date IS NULL ORDER BY start_date DESC LIMIT 1) "
                           "WHERE id = " + uid + ";");
    if (!ok || !release("end_resident")) { rollbackTo("end_resident"); return false; }
    return true;
}

bool SqliteConn::editResident(int id, const std::string& name, const std::string& phone, const std::string& email, const std::string& note) {
    Resident r = getResidentById(id);
    if (r.id < 0) { lastError_ = "Ο ένοικος δεν βρέθηκε."; return false; }
    std::string n = TrimR(name);
    // (the name is only information now)  if (n.empty()) { lastError_ = "Γράψτε το όνομα του ενοίκου."; return false; }
    if (n.empty()) {        // the apartment stands for the name (the table wants one)
        sqlite3_stmt* q = nullptr; std::string lbl;
        if (sqlite3_prepare_v2(db, "SELECT label FROM apartments WHERE id = ?", -1, &q, nullptr) == SQLITE_OK) { sqlite3_bind_int(q, 1, r.apartment_id); if (sqlite3_step(q) == SQLITE_ROW) lbl = ColText(q, 0); }
        sqlite3_finalize(q); n = "Ένοικος " + lbl; }
    if (!savepoint("edit_resident")) return false;
    sqlite3_stmt* st = nullptr; bool ok = true;
    for (int pass = 0; pass < 2 && ok; pass++) {
        const char* sql = pass == 0 ? "UPDATE residents SET full_name = ?, phone = ?, email = ?, note = ? WHERE id = ?"
                                    : "UPDATE users SET full_name = ?, phone = ?, email = ? WHERE id = ?";
        ok = sqlite3_prepare_v2(db, sql, -1, &st, nullptr) == SQLITE_OK;
        if (ok) {
            sqlite3_bind_text(st, 1, n.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, phone.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(st, 3, email.c_str(), -1, SQLITE_TRANSIENT);
            if (pass == 0) { sqlite3_bind_text(st, 4, note.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 5, id); }
            else sqlite3_bind_int(st, 4, r.user_id);
            ok = sqlite3_step(st) == SQLITE_DONE;
        }
        if (!ok) lastError_ = sqlite3_errmsg(db);
        sqlite3_finalize(st);
    }
    if (!ok || !release("edit_resident")) { rollbackTo("edit_resident"); return false; }
    return true;
}

std::vector<DataConn::FundMove> SqliteConn::residentFundMoves(int userId) {
    std::vector<FundMove> out; sqlite3_stmt* st = nullptr;
    const char* sql =
        "SELECT f.id, f.building_id, f.move_date, f.direction, f.kind, COALESCE(f.description,''), COALESCE(f.note,''), f.amount, "
        "COALESCE(f.joint_op_id,-1), COALESCE(f.payment_id,-1), COALESCE(m.receipt_id,-1), COALESCE(a.label,''), COALESCE(b.address,'') "
        "FROM fund_moves f LEFT JOIN payments m ON m.id = f.payment_id LEFT JOIN apartments a ON a.id = f.apartment_id "
        "LEFT JOIN buildings b ON b.id = f.building_id WHERE f.user_id = ? ORDER BY f.move_date DESC, f.id DESC";
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, userId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        FundMove f;
        f.id = sqlite3_column_int(st, 0); f.building_id = sqlite3_column_int(st, 1); f.date = ColText(st, 2); f.direction = ColText(st, 3);
        f.kind = ColText(st, 4); f.description = ColText(st, 5); f.note = ColText(st, 6); f.amount = RoundMoney(sqlite3_column_double(st, 7));
        f.joint_op_id = sqlite3_column_int(st, 8); f.payment_id = sqlite3_column_int(st, 9); f.receipt_id = sqlite3_column_int(st, 10);
        f.apartment = ColText(st, 11); f.who = ColText(st, 12); f.user_id = userId;
        out.push_back(f);
    }
    sqlite3_finalize(st);
    return out;
}

// --- ΔΙΑΧΕΙΡΙΣΗ: paged, sorted lists ------------------------------------------------------------------------
namespace {
// A building's fund as actions: the moves of one κοινόχρηστο (a funding, an expense with its split, an old charge)
// together, every other move on its own, plus fundings / fees nobody has paid yet. ?1 = the building.
const char* kFundActionsCte =
    "WITH mv AS (SELECT f.id, f.move_date, f.direction, f.kind, f.amount, f.joint_op_id, "
    "              CASE WHEN f.joint_op_id IS NOT NULL THEN -f.joint_op_id ELSE f.id END AS k FROM fund_moves f WHERE f.building_id = ?1), "
    "agg AS (SELECT k, MIN(move_date) AS d, "
    "        SUM(CASE WHEN direction = 'in'  THEN CAST(ROUND(amount*100) AS INTEGER) ELSE 0 END) AS inc, "
    "        SUM(CASE WHEN direction = 'out' THEN CAST(ROUND(amount*100) AS INTEGER) ELSE 0 END) AS outc, "
    "        MAX(CASE WHEN kind = 'expense' AND direction = 'out' THEN id END) AS em, "
    "        MAX(CASE WHEN joint_op_id IS NULL THEN id END) AS sm, MAX(joint_op_id) AS op FROM mv GROUP BY k), "
    "lone AS (SELECT -o.id AS k, o.op_date AS d, 0 AS inc, 0 AS outc, NULL AS em, NULL AS sm, o.id AS op FROM joint_ops o "
    "         WHERE o.building_id = ?1 AND o.kind IN ('contribution','recharge') AND NOT EXISTS (SELECT 1 FROM fund_moves f WHERE f.joint_op_id = o.id)), "
    "acts AS (SELECT * FROM agg UNION ALL SELECT * FROM lone), "
    "x AS (SELECT a.k, a.inc, a.outc, a.em, a.sm, a.op, COALESCE(o.op_date, a.d) AS dt, COALESCE(o.kind, '') AS okind, "
    "        COALESCE(o.label, (SELECT description FROM fund_moves WHERE id = COALESCE(a.em, a.sm)), '') AS lbl, "
    "        COALESCE(o.note, (SELECT note FROM fund_moves WHERE id = COALESCE(a.em, a.sm)), '') AS nt, "
    "        COALESCE((SELECT kind FROM fund_moves WHERE id = COALESCE(a.em, a.sm)), '') AS mkind, "
    "        COALESCE(CAST(ROUND(o.total*100) AS INTEGER), 0) AS chg, "
    "        COALESCE((SELECT SUM(CAST(ROUND(c.amount_paid*100) AS INTEGER)) FROM charges c WHERE c.batch_id = o.batch_id AND c.direction = 'in'), 0) AS col "
    "      FROM acts a LEFT JOIN joint_ops o ON o.id = a.op), "
    "y AS (SELECT x.*, SUM(inc - outc) OVER (ORDER BY dt, k ROWS UNBOUNDED PRECEDING) AS bal FROM x) ";
const char* kOwedInBuildingSql =   // what a stay (r) still owes the fund of building ?1 (his record and his old client record)
    "(SELECT COALESCE(SUM(CAST(ROUND(c.balance*100) AS INTEGER)), 0) FROM charges c WHERE r.id IS NOT NULL AND c.direction = 'in' AND c.balance > 0.005 "
    "  AND c.user_id IN (r.user_id, COALESCE(r.legacy_user_id, -1)) "
    "  AND c.batch_id IN (SELECT batch_id FROM joint_ops WHERE building_id = ?1 AND kind <> 'fee'))";
}
// an apartment as it is now: its own charges (no resident needed) plus what its current resident owes
const char* kOwedAptNowSql =
    "(SELECT COALESCE(SUM(CAST(ROUND(c.balance*100) AS INTEGER)), 0) FROM charges c WHERE c.direction = 'in' AND c.balance > 0.005 "
    "  AND c.batch_id IN (SELECT batch_id FROM joint_ops WHERE building_id = ?1 AND kind <> 'fee') "
    "  AND ((c.apartment_id = a.id AND (c.user_id IS NULL OR (r.id IS NOT NULL AND c.user_id IN (r.user_id, COALESCE(r.legacy_user_id, -1))))) "
    "       OR (c.apartment_id = a.id AND c.user_id IN (SELECT id FROM users WHERE client_building_id = ?1)) "      // charged while empty: to the building's own card, for this apartment
    "       OR (r.id IS NOT NULL AND c.user_id IN (r.user_id, COALESCE(r.legacy_user_id, -1)))))";
static std::string OwedForOpenMonth(std::string sql) {      // the same, only of the month still active
    const std::string a = "kind <> 'fee'"; const size_t i = sql.find(a);
    return i == std::string::npos ? sql : sql.replace(i, a.size(), "id IN (SELECT op_id FROM monthly_bills WHERE status = 'open')");
}

std::vector<DataConn::FundActionRow> SqliteConn::pageFundActions(int buildingId, const SortSpec& sort, int offset, int limit) {
    std::vector<FundActionRow> out; sqlite3_stmt* st = nullptr;
    std::string sql = std::string(kFundActionsCte) +
        "SELECT COALESCE(op,-1), COALESCE(em, sm, -1), dt, okind, mkind, lbl, nt, inc, outc, bal, chg, MIN(col, chg) FROM y" +
        OrderBy(sort, {"dt", "(okind || mkind)", "fold(lbl)", "fold(nt)", "(bal - (inc - outc))", "(inc - outc)", "bal",
                       "(CASE WHEN chg > 0 THEN 1.0 * col / chg ELSE 2 END)"}, "dt DESC, k DESC") + " LIMIT ?2 OFFSET ?3";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        FundActionRow a;
        a.opId = sqlite3_column_int(st, 0); a.moveId = sqlite3_column_int(st, 1); a.date = ColText(st, 2); a.opKind = ColText(st, 3); a.moveKind = ColText(st, 4);
        a.label = ColText(st, 5); a.note = ColText(st, 6); a.in = FromCents(sqlite3_column_int64(st, 7)); a.out = FromCents(sqlite3_column_int64(st, 8));
        a.balance = FromCents(sqlite3_column_int64(st, 9)); a.charged = FromCents(sqlite3_column_int64(st, 10)); a.collected = FromCents(sqlite3_column_int64(st, 11));
        out.push_back(a);
    }
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countFundActions(int buildingId) {
    sqlite3_stmt* st = nullptr; int n = 0;
    std::string sql = std::string(kFundActionsCte) + "SELECT COUNT(*) FROM y";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) { sqlite3_bind_int(st, 1, buildingId); if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0); }
    else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return n;
}

namespace {
std::string ShareRowsWhere(int opId, const std::vector<int>& userIds) {
    std::string w = "WHERE s.included = 1";
    if (opId > 0) w += " AND s.op_id = " + std::to_string(opId);
    if (!userIds.empty()) { std::string l; for (int u : userIds) l += (l.empty() ? "" : ",") + std::to_string(u); w += " AND s.user_id IN (" + l + ")"; }
    return w;
}
}

std::vector<JointShare> SqliteConn::pageShareRows(int opId, const std::vector<int>& userIds, const SortSpec& sort, int offset, int limit) {
    if (opId <= 0 && userIds.empty()) return {};
    sqlite3_stmt* st = nullptr;
    std::string sql = std::string(kJointShareSql) + ShareRowsWhere(opId, userIds) +
        OrderBy(sort, {"o.op_date", "fold(o.label)", "fold(COALESCE(u.full_name,''))", "a.label", "o.total", "s.amount", "paidc",
                       "(CAST(ROUND(s.amount*100) AS INTEGER) - paidc)"}, "o.op_date DESC, o.id DESC, a.label, s.id") + " LIMIT ?1 OFFSET ?2";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    sqlite3_bind_int(st, 1, limit); sqlite3_bind_int(st, 2, offset);
    return ReadJointShares(st);
}

DataConn::ShareTotals SqliteConn::shareTotals(int opId, const std::vector<int>& userIds) {
    ShareTotals t;
    if (opId <= 0 && userIds.empty()) return t;
    sqlite3_stmt* st = nullptr;
    std::string sql = std::string("SELECT q.kind = 'fee', COALESCE(SUM(CAST(ROUND(q.amount*100) AS INTEGER)), 0), COALESCE(SUM(MIN(q.paidc, CAST(ROUND(q.amount*100) AS INTEGER))), 0) "
                                  "FROM (SELECT s.amount, o.kind, (SELECT COALESCE(SUM(CASE c.direction WHEN 'out' THEN -1 ELSE 1 END * CAST(ROUND(c.amount_paid*100) AS INTEGER)), 0) FROM charges c "
                                  "   WHERE c.batch_id = o.batch_id AND c.apartment_id = s.apartment_id AND c.user_id IS s.user_id) "
                                  "   + COALESCE((SELECT CAST(ROUND(w.paid*100) AS INTEGER) FROM monthly_bills wb JOIN bill_whole_paid w ON w.bill_id = wb.id WHERE wb.op_id = s.op_id AND w.apartment_id = s.apartment_id AND w.user_id = s.user_id), 0) AS paidc "
                                  "   FROM joint_shares s JOIN joint_ops o ON o.id = s.op_id ") + ShareRowsWhere(opId, userIds) + ") q GROUP BY q.kind = 'fee'";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return t; }
    while (sqlite3_step(st) == SQLITE_ROW) {
        bool fee = sqlite3_column_int(st, 0) != 0;
        double c = FromCents(sqlite3_column_int64(st, 1)), p = FromCents(sqlite3_column_int64(st, 2));
        if (fee) { t.feeCharged = c; t.feePaid = p; } else { t.fundCharged = c; t.fundPaid = p; }
    }
    sqlite3_finalize(st);
    return t;
}

int SqliteConn::countShareRows(int opId, const std::vector<int>& userIds) {
    if (opId <= 0 && userIds.empty()) return 0;
    sqlite3_stmt* st = nullptr; int n = 0;
    std::string sql = "SELECT COUNT(*) FROM joint_shares s " + ShareRowsWhere(opId, userIds);
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

namespace {
std::string AptResidentsFrom(bool previous) {
    return previous
        ? std::string(" FROM residents r JOIN apartments a ON a.id = r.apartment_id WHERE a.building_id = ?1 AND r.end_date IS NOT NULL ")
        : std::string(" FROM apartments a LEFT JOIN residents r ON r.apartment_id = a.id AND r.end_date IS NULL WHERE a.building_id = ?1 ");
}
const char* kAptResidentsText =
    "AND (?2 = '' OR instr(fold(a.label || ' ' || COALESCE(r.full_name,'') || ' ' || COALESCE(r.phone,'') || ' ' || COALESCE(r.email,'') || ' ' || COALESCE(a.extra_json,'')), fold(?2)) > 0) ";
}

std::vector<DataConn::AptResidentRow> SqliteConn::pageAptResidents(int buildingId, bool previous, const std::string& text, const SortSpec& sort, int offset, int limit) {
    std::vector<AptResidentRow> out; sqlite3_stmt* st = nullptr;
    std::string sql = std::string("SELECT a.id, a.label, COALESCE(r.id,-1), COALESCE(r.user_id,-1), COALESCE(r.full_name,''), COALESCE(r.phone,''), COALESCE(r.email,''), "
                                  "COALESCE(r.start_date,''), COALESCE(r.end_date,''), COALESCE(r.legacy_user_id,-1), COALESCE(r.exit_owed,0), COALESCE(r.note,''), ") +
        (previous ? kOwedInBuildingSql : kOwedAptNowSql) + " AS owedc, COALESCE(datetime(r.created_at,'localtime'),''), COALESCE(a.extra_json,''), " + OwedForOpenMonth(previous ? kOwedInBuildingSql : kOwedAptNowSql) + " AS monthc" + AptResidentsFrom(previous) + kAptResidentsText +
        OrderBy(sort, {"a.label", "fold(COALESCE(r.full_name,''))", "r.phone", "r.email", "r.start_date", "r.end_date", "owedc", "r.created_at", "fold(COALESCE(a.extra_json,''))", "monthc", "(owedc - monthc)"},
                previous ? "r.end_date DESC, r.id DESC" : "a.label, r.start_date, r.id") + " LIMIT ?3 OFFSET ?4";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_text(st, 2, text.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 3, limit); sqlite3_bind_int(st, 4, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        AptResidentRow row;
        row.apartment_id = sqlite3_column_int(st, 0); row.apartment = ColText(st, 1);
        row.r.id = sqlite3_column_int(st, 2); row.r.user_id = sqlite3_column_int(st, 3); row.r.full_name = ColText(st, 4); row.r.phone = ColText(st, 5);
        row.r.email = ColText(st, 6); row.r.start_date = ColText(st, 7); row.r.end_date = ColText(st, 8); row.r.legacy_user_id = sqlite3_column_int(st, 9);
        row.r.exit_owed = RoundMoney(sqlite3_column_double(st, 10)); row.r.note = ColText(st, 11);
        row.r.apartment_id = row.apartment_id; row.r.apartment = row.apartment; row.r.building_id = buildingId;
        row.owed = FromCents(sqlite3_column_int64(st, 12)); row.r.created_at = ColText(st, 13); row.extra_json = ColText(st, 14); row.owedMonth = FromCents(sqlite3_column_int64(st, 15));
        out.push_back(row);
    }
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countAptResidents(int buildingId, bool previous, const std::string& text) {
    sqlite3_stmt* st = nullptr; int n = 0;
    std::string sql = std::string("SELECT COUNT(*)") + AptResidentsFrom(previous) + kAptResidentsText;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_text(st, 2, text.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    return n;
}

namespace {
const char* kFeesFrom =
    " FROM joint_ops o LEFT JOIN buildings b ON b.id = o.building_id WHERE o.kind = 'fee' AND (?1 = '' OR o.op_date >= ?1) AND (?2 = '' OR o.op_date <= ?2) ";
const char* kFeePaidSql =
    "(SELECT COALESCE(SUM(CAST(ROUND(c.amount_paid*100) AS INTEGER)), 0) FROM charges c WHERE c.batch_id = o.batch_id AND c.direction = 'in')";
}

std::vector<JointOp> SqliteConn::pageFees(const std::string& fromDate, const std::string& toDate, const SortSpec& sort, int offset, int limit) {
    std::vector<int> ids; sqlite3_stmt* st = nullptr;
    std::string sql = std::string("SELECT o.id, ") + kFeePaidSql + " AS paidc" + kFeesFrom +
        OrderBy(sort, {"o.op_date", "fold(COALESCE(b.address,''))", "fold(o.label)", "o.total", "paidc", "(CAST(ROUND(o.total*100) AS INTEGER) - paidc)"},
                "o.op_date DESC, o.id DESC") + " LIMIT ?3 OFFSET ?4";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    sqlite3_bind_text(st, 1, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, toDate.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 3, limit); sqlite3_bind_int(st, 4, offset);
    while (sqlite3_step(st) == SQLITE_ROW) ids.push_back(sqlite3_column_int(st, 0));
    sqlite3_finalize(st);
    std::vector<JointOp> out;
    for (int id : ids) out.push_back(getJointOpById(id));
    return out;
}

int SqliteConn::countFees(const std::string& fromDate, const std::string& toDate, double* charged, double* collected) {
    sqlite3_stmt* st = nullptr; int n = 0;
    std::string sql = std::string("SELECT COUNT(*), COALESCE(SUM(CAST(ROUND(o.total*100) AS INTEGER)), 0), COALESCE(SUM(MIN(") + kFeePaidSql +
                      ", CAST(ROUND(o.total*100) AS INTEGER))), 0)" + kFeesFrom;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, toDate.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) {
            n = sqlite3_column_int(st, 0);
            if (charged) *charged = FromCents(sqlite3_column_int64(st, 1));
            if (collected) *collected = FromCents(sqlite3_column_int64(st, 2));
        }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return n;
}

namespace {
const char* kManagedFrom =
    " FROM managed_buildings m JOIN buildings b ON b.id = m.building_id LEFT JOIN users u ON u.client_building_id = b.id WHERE m.active = 1 "
    "AND (?1 = '' OR instr(fold(b.address || ' ' || COALESCE(b.afm,'') || ' ' || COALESCE(u.phone,'') || ' ' || COALESCE(u.email,'') || ' ' || "
    "                           COALESCE(u.special_code,'') || ' ' || COALESCE(u.id,'')), fold(?1)) > 0) ";
}

std::vector<DataConn::ManagedRow> SqliteConn::pageManagedBuildings(const std::string& text, const SortSpec& sort, int offset, int limit) {
    std::vector<ManagedRow> out; sqlite3_stmt* st = nullptr;
    std::string sql = std::string(
        "SELECT b.id, COALESCE(u.id,-1), b.address, COALESCE(b.afm,''), COALESCE(u.phone,''), COALESCE(u.email,''), COALESCE(u.special_code,''), "
        "(SELECT COUNT(*) FROM apartments WHERE building_id = b.id) AS apts, "
        "(SELECT COALESCE(SUM(CASE WHEN direction = 'in' THEN CAST(ROUND(amount*100) AS INTEGER) ELSE -CAST(ROUND(amount*100) AS INTEGER) END), 0) FROM fund_moves WHERE building_id = b.id) AS fundc, "
        "(SELECT COALESCE(SUM(CAST(ROUND(c.balance*100) AS INTEGER)), 0) FROM charges c WHERE c.direction = 'in' AND c.balance > 0.005 "
        "   AND c.batch_id IN (SELECT batch_id FROM joint_ops WHERE building_id = b.id AND kind <> 'fee')) AS owedc, "
        "(SELECT COALESCE(SUM(CASE WHEN direction = 'in' THEN CAST(ROUND(amount*100) AS INTEGER) ELSE -CAST(ROUND(amount*100) AS INTEGER) END), 0) FROM fund_moves WHERE building_id = b.id AND kind = 'opening') AS openc, "
        "COALESCE((SELECT CAST(ROUND(r.amount*100) AS INTEGER) FROM monthly_bill_reasons r JOIN monthly_bills mb ON mb.id = r.bill_id "
        "          WHERE mb.building_id = b.id AND r.is_fee = 1 ORDER BY mb.ym DESC, mb.id DESC LIMIT 1), -100) AS feec") + kManagedFrom +
        OrderBy(sort, {"u.id", "fold(b.address)", "b.afm", "u.phone", "u.email", "u.special_code", "apts", "fundc", "owedc"}, "fold(b.address)") + " LIMIT ?2 OFFSET ?3";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, text.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset);
    while (sqlite3_step(st) == SQLITE_ROW) {
        ManagedRow r;
        r.building_id = sqlite3_column_int(st, 0); r.user_id = sqlite3_column_int(st, 1); r.address = ColText(st, 2); r.afm = ColText(st, 3);
        r.phone = ColText(st, 4); r.email = ColText(st, 5); r.special_code = ColText(st, 6); r.apartments = sqlite3_column_int(st, 7);
        r.fund = FromCents(sqlite3_column_int64(st, 8)); r.owed = FromCents(sqlite3_column_int64(st, 9));
        r.initialFund = FromCents(sqlite3_column_int64(st, 10)); r.fee = FromCents(sqlite3_column_int64(st, 11));
        out.push_back(r);
    }
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countManagedBuildings(const std::string& text) {
    sqlite3_stmt* st = nullptr; int n = 0;
    std::string sql = std::string("SELECT COUNT(*)") + kManagedFrom;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, text.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    return n;
}

// --- ΔΙΑΧΕΙΡΙΣΗ: one month of a building ------------------------------------------------------------------
// ?2 is the month's first day; its last is date(?2, '+1 month', '-1 day').

DataConn::MonthFund SqliteConn::monthFund(int buildingId, const std::string& ym) {
    MonthFund m; sqlite3_stmt* st = nullptr;
    const std::string s = ym + "-01";
    auto bind = [&] { sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_text(st, 2, s.c_str(), -1, SQLITE_TRANSIENT); };
    // ?2 = the month's first day, ?3-like 'next' = date(?2, '+1 month'): everything strictly before a day
    // the fund before the month and at its end
    const char* bal =
        "SELECT COALESCE(SUM(CASE WHEN move_date < ?2 THEN (CASE direction WHEN 'in' THEN 1 ELSE -1 END) * CAST(ROUND(amount*100) AS INTEGER) END), 0), "
        "       COALESCE(SUM(CASE WHEN move_date < date(?2, '+1 month') THEN (CASE direction WHEN 'in' THEN 1 ELSE -1 END) * CAST(ROUND(amount*100) AS INTEGER) END), 0), "
        "       COALESCE(SUM(CASE WHEN move_date >= ?2 AND move_date < date(?2, '+1 month') AND kind IN ('opening','correction') AND direction = 'in' THEN CAST(ROUND(amount*100) AS INTEGER) END), 0), "
        "       COALESCE(SUM(CASE WHEN move_date >= ?2 AND move_date < date(?2, '+1 month') AND kind IN ('opening','correction') AND direction = 'out' THEN CAST(ROUND(amount*100) AS INTEGER) END), 0) "
        "FROM fund_moves WHERE building_id = ?1";
    if (sqlite3_prepare_v2(db, bal, -1, &st, nullptr) == SQLITE_OK) {
        bind();
        if (sqlite3_step(st) == SQLITE_ROW) {
            m.fundStart = FromCents(sqlite3_column_int64(st, 0)); m.fundEnd = FromCents(sqlite3_column_int64(st, 1));
            m.otherIn = FromCents(sqlite3_column_int64(st, 2)); m.otherOut = FromCents(sqlite3_column_int64(st, 3));
        }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st); st = nullptr;
    // what residents owed (charged before the day, minus what they had paid before it): to the fund, and to us (fees)
    const char* owed =
        "WITH c AS (SELECT o.kind = 'fee' AS fee, o.op_date AS dt, CAST(ROUND(ch.amount_due*100) AS INTEGER) AS due, "
        "     (SELECT COALESCE(SUM(CAST(ROUND(al.amount*100) AS INTEGER)), 0) FROM allocations al JOIN payments p ON p.id = al.payment_id "
        "       WHERE al.charge_id = ch.id AND p.pay_date < ?2) AS pa, "
        "     (SELECT COALESCE(SUM(CAST(ROUND(al.amount*100) AS INTEGER)), 0) FROM allocations al JOIN payments p ON p.id = al.payment_id "
        "       WHERE al.charge_id = ch.id AND p.pay_date < date(?2, '+1 month')) AS pb "
        "   FROM charges ch JOIN joint_ops o ON o.batch_id = ch.batch_id WHERE o.building_id = ?1 AND ch.direction = 'in' AND o.kind <> 'monthly') "
        "SELECT COALESCE(SUM(CASE WHEN NOT fee AND dt < ?2 THEN MAX(due - pa, 0) END), 0), "
        "       COALESCE(SUM(CASE WHEN NOT fee AND dt < date(?2, '+1 month') THEN MAX(due - pb, 0) END), 0), "
        "       COALESCE(SUM(CASE WHEN fee AND dt < ?2 THEN MAX(due - pa, 0) END), 0), "
        "       COALESCE(SUM(CASE WHEN fee AND dt < date(?2, '+1 month') THEN MAX(due - pb, 0) END), 0) FROM c";
    if (sqlite3_prepare_v2(db, owed, -1, &st, nullptr) == SQLITE_OK) {
        bind();
        if (sqlite3_step(st) == SQLITE_ROW) {
            m.owedStart = FromCents(sqlite3_column_int64(st, 0)); m.owedEnd = FromCents(sqlite3_column_int64(st, 1));
            m.feeOwedStart = FromCents(sqlite3_column_int64(st, 2)); m.feeOwedEnd = FromCents(sqlite3_column_int64(st, 3));
        }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st); st = nullptr;
    // the month's items: every expense that left the fund (with its split, if any), every funding and fee charged.
    // charged / paid: what its split charged the residents and what they had paid of it by the month's end
    const char* items =
        "WITH ex AS (SELECT MIN(f.id) AS mid, f.joint_op_id AS op, MIN(f.move_date) AS dt, "
        "              COALESCE(NULLIF(TRIM(o.label), ''), NULLIF(TRIM(MIN(f.description)), ''), '-') AS lbl, SUM(CAST(ROUND(f.amount*100) AS INTEGER)) AS cost "
        "            FROM fund_moves f LEFT JOIN joint_ops o ON o.id = f.joint_op_id "
        "            WHERE f.building_id = ?1 AND f.direction = 'out' AND f.kind IN ('expense','our_bill') "
        "              AND f.move_date >= ?2 AND f.move_date < date(?2, '+1 month') "
        "            GROUP BY COALESCE(-f.joint_op_id, f.id)), "
        "ops AS (SELECT -1 AS mid, o.id AS op, o.op_date AS dt, o.label AS lbl, 0 AS cost FROM joint_ops o "
        "        WHERE o.building_id = ?1 AND o.kind <> 'monthly' AND o.op_date >= ?2 AND o.op_date < date(?2, '+1 month') "
        "          AND NOT EXISTS (SELECT 1 FROM ex WHERE ex.op = o.id)), "
        "it AS (SELECT * FROM ex UNION ALL SELECT * FROM ops) "
        "SELECT it.mid, COALESCE(it.op, -1), it.dt, it.lbl, it.cost, COALESCE(o.kind, ''), "
        "       COALESCE((SELECT SUM(CAST(ROUND(c.amount_due*100) AS INTEGER)) FROM charges c WHERE c.batch_id = o.batch_id AND c.direction = 'in'), 0), "
        "       COALESCE((SELECT SUM(CAST(ROUND(al.amount*100) AS INTEGER)) FROM charges c JOIN allocations al ON al.charge_id = c.id "
        "                 JOIN payments p ON p.id = al.payment_id WHERE c.batch_id = o.batch_id AND c.direction = 'in' AND p.pay_date < date(?2, '+1 month')), 0), "
        "       (SELECT COUNT(*) FROM fund_moves f WHERE f.joint_op_id = it.op AND f.direction = 'out'), "
        "       COALESCE((SELECT SUM(CAST(ROUND(al.amount*100) AS INTEGER)) FROM charges c JOIN allocations al ON al.charge_id = c.id "
        "                 JOIN payments p ON p.id = al.payment_id WHERE c.batch_id = o.batch_id AND c.direction = 'in' AND p.pay_date >= ?2 AND p.pay_date < date(?2, '+1 month')), 0), "
        "       COALESCE((SELECT SUM(CAST(ROUND(e.amount*100) AS INTEGER)) FROM expense_shares e WHERE e.move_id = it.mid), 0) "
        "FROM it LEFT JOIN joint_ops o ON o.id = it.op ORDER BY it.dt, it.op, it.mid";
    if (sqlite3_prepare_v2(db, items, -1, &st, nullptr) == SQLITE_OK) {
        bind();
        while (sqlite3_step(st) == SQLITE_ROW) {
            MonthItem x;
            x.moveId = sqlite3_column_int(st, 0); x.opId = sqlite3_column_int(st, 1); x.date = ColText(st, 2); x.label = ColText(st, 3);
            x.cost = FromCents(sqlite3_column_int64(st, 4));
            std::string ok = ColText(st, 5);
            x.charged = FromCents(sqlite3_column_int64(st, 6)); x.paid = FromCents(std::min(sqlite3_column_int64(st, 6), sqlite3_column_int64(st, 7)));
            bool hasOut = sqlite3_column_int(st, 8) > 0;
            x.paidIn = FromCents(std::min(sqlite3_column_int64(st, 9), sqlite3_column_int64(st, 6))); x.shared = FromCents(sqlite3_column_int64(st, 10));
            if (ok == "contribution") x.kind = "funding";
            else if (ok == "fee") x.kind = "fee";
            else {
                x.kind = "expense";
                if (x.moveId < 0 && hasOut) continue;            // its cost left the fund in another month: shown there
                if (x.moveId < 0 && ToCents(x.cost) == 0) x.cost = x.charged;   // an old κοινόχρηστο without a fund move: its cost is what was split
            }
            m.items.push_back(x);
        }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    // opening balance / corrections: rows of their own
    if (sqlite3_prepare_v2(db, "SELECT id, move_date, COALESCE(description,''), (CASE direction WHEN 'in' THEN 1 ELSE -1 END) * CAST(ROUND(amount*100) AS INTEGER) "
                               "FROM fund_moves WHERE building_id = ?1 AND kind IN ('opening','correction') AND move_date >= ?2 AND move_date < date(?2, '+1 month') ORDER BY move_date, id",
                           -1, &st, nullptr) == SQLITE_OK) {
        bind();
        while (sqlite3_step(st) == SQLITE_ROW) {
            MonthItem x; x.kind = "correction"; x.moveId = sqlite3_column_int(st, 0); x.date = ColText(st, 1); x.label = ColText(st, 2);
            x.cost = FromCents(sqlite3_column_int64(st, 3)); m.items.push_back(x);
        }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st); st = nullptr;
    // paid in the month for what earlier months charged
    if (sqlite3_prepare_v2(db, "SELECT COALESCE(SUM(CASE WHEN o.kind <> 'fee' THEN CAST(ROUND(al.amount*100) AS INTEGER) END), 0), "
                               "       COALESCE(SUM(CASE WHEN o.kind = 'fee' THEN CAST(ROUND(al.amount*100) AS INTEGER) END), 0) "
                               "FROM allocations al JOIN payments p ON p.id = al.payment_id JOIN charges c ON c.id = al.charge_id "
                               "JOIN joint_ops o ON o.batch_id = c.batch_id WHERE o.building_id = ?1 AND c.direction = 'in' AND o.kind <> 'monthly' AND o.op_date < ?2 "
                               "  AND p.pay_date >= ?2 AND p.pay_date < date(?2, '+1 month')", -1, &st, nullptr) == SQLITE_OK) {
        bind();
        if (sqlite3_step(st) == SQLITE_ROW) { m.priorPaidIn = FromCents(sqlite3_column_int64(st, 0)); m.feePriorPaidIn = FromCents(sqlite3_column_int64(st, 1)); }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    // in the order they happened (same day: corrections, expenses, fundings, fees)
    std::stable_sort(m.items.begin(), m.items.end(), [](const MonthItem& a, const MonthItem& b) {
        auto r = [](const std::string& k) { return k == "correction" ? 0 : k == "expense" ? 1 : k == "funding" ? 2 : 3; };
        if (a.date != b.date) return a.date < b.date;
        return r(a.kind) < r(b.kind); });
    return m;
}

DataConn::MonthResidents SqliteConn::monthResidents(int buildingId, const std::string& ym) {
    MonthResidents out; sqlite3_stmt* st = nullptr;
    const std::string s = ym + "-01";
    auto bind = [&] { sqlite3_bind_int(st, 1, buildingId); sqlite3_bind_text(st, 2, s.c_str(), -1, SQLITE_TRANSIENT); };
    // the month's actions: the columns
    const char* opsSql =
        "SELECT id, op_date, kind, label, total FROM joint_ops WHERE building_id = ?1 AND kind <> 'monthly' "
        "AND op_date BETWEEN ?2 AND date(?2, '+1 month', '-1 day') ORDER BY op_date, id";
    if (sqlite3_prepare_v2(db, opsSql, -1, &st, nullptr) == SQLITE_OK) {
        bind();
        while (sqlite3_step(st) == SQLITE_ROW) {
            MonthOp o; o.id = sqlite3_column_int(st, 0); o.date = ColText(st, 1); o.kind = ColText(st, 2); o.label = ColText(st, 3);
            o.total = RoundMoney(sqlite3_column_double(st, 4)); out.ops.push_back(o);
        }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st); st = nullptr;
    // every share up to the month's end, with what was paid of it by then and within the month. A share charged to
    // somebody's old client record belongs to the resident (person) that record became.
    const std::string q =
        "WITH who AS (SELECT DISTINCT r.user_id AS ru, COALESCE(r.legacy_user_id, -1) AS lu, r.apartment_id AS ap "
        "             FROM residents r JOIN apartments a ON a.id = r.apartment_id WHERE a.building_id = ?1), "
        "sh AS (SELECT COALESCE((SELECT w.ru FROM who w WHERE w.ap = s.apartment_id AND s.user_id IN (w.ru, w.lu) LIMIT 1), s.user_id) AS person, "
        "              s.apartment_id AS ap, s.user_id AS uid, o.id AS op, o.op_date AS dt, o.kind AS kind, o.batch_id AS batch, "
        "              CAST(ROUND(s.amount*100) AS INTEGER) AS amt "
        "       FROM joint_shares s JOIN joint_ops o ON o.id = s.op_id "
        "       WHERE o.building_id = ?1 AND o.kind <> 'monthly' AND s.included = 1 AND s.user_id IS NOT NULL AND o.op_date <= date(?2, '+1 month', '-1 day')), "
        "pd AS (SELECT sh.*, "
        "         (SELECT COALESCE(SUM(CAST(ROUND(al.amount*100) AS INTEGER)), 0) FROM charges c JOIN allocations al ON al.charge_id = c.id "
        "          JOIN payments p ON p.id = al.payment_id WHERE c.batch_id = sh.batch AND c.direction = 'in' AND c.apartment_id = sh.ap "
        "          AND c.user_id = sh.uid AND p.pay_date <= date(?2, '+1 month', '-1 day')) AS paidend, "
        "         (SELECT COALESCE(SUM(CAST(ROUND(al.amount*100) AS INTEGER)), 0) FROM charges c JOIN allocations al ON al.charge_id = c.id "
        "          JOIN payments p ON p.id = al.payment_id WHERE c.batch_id = sh.batch AND c.direction = 'in' AND c.apartment_id = sh.ap "
        "          AND c.user_id = sh.uid AND p.pay_date BETWEEN ?2 AND date(?2, '+1 month', '-1 day')) AS paidin FROM sh) "
        "SELECT person, ap, CASE WHEN dt >= ?2 THEN op ELSE -1 END AS col, MAX(CASE kind WHEN 'fee' THEN 1 WHEN 'contribution' THEN 0 ELSE 2 END) AS cls, SUM(amt), SUM(MIN(paidend, amt)), SUM(paidin) FROM pd "
        "GROUP BY person, ap, col, CASE WHEN dt >= ?2 THEN 0 ELSE (CASE kind WHEN 'fee' THEN 1 WHEN 'contribution' THEN 0 ELSE 2 END) END";
    std::map<std::pair<int, int>, MonthPerson> people;
    if (sqlite3_prepare_v2(db, q.c_str(), -1, &st, nullptr) == SQLITE_OK) {
        bind();
        while (sqlite3_step(st) == SQLITE_ROW) {
            int person = sqlite3_column_int(st, 0), ap = sqlite3_column_int(st, 1), op = sqlite3_column_int(st, 2);
            const int cls = sqlite3_column_int(st, 3);          // 0 funding, 1 our fee, 2 an old expense charged on
            const bool fee = cls == 1;
            long long amt = sqlite3_column_int64(st, 4), paid = sqlite3_column_int64(st, 5), paidIn = sqlite3_column_int64(st, 6);
            MonthPerson& p = people[{person, ap}]; p.person = person; p.apartment_id = ap;
            p.paidInMonth = FromCents(ToCents(p.paidInMonth) + paidIn);
            if (op > 0) { MonthCell c; c.person = person; c.apartment_id = ap; c.op = op; c.charged = FromCents(amt); c.paid = FromCents(paid); out.cells.push_back(c); }
            else if (fee) p.prevFee = FromCents(ToCents(p.prevFee) + amt - paid);
            else {
                p.prevFund = FromCents(ToCents(p.prevFund) + amt - paid);
                if (cls == 2) p.prevOld = FromCents(ToCents(p.prevOld) + amt - paid);
            }
        }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st); st = nullptr;
    // the month's expenses, shared for information: his part (nothing to pay, nothing owed)
    {
        const std::string eq =
            "SELECT COALESCE((SELECT r.user_id FROM residents r WHERE r.apartment_id = e.apartment_id AND e.user_id IN (r.user_id, COALESCE(r.legacy_user_id, -1)) LIMIT 1), e.user_id), "
            "       e.apartment_id, f.id, SUM(CAST(ROUND(e.amount*100) AS INTEGER)) FROM expense_shares e JOIN fund_moves f ON f.id = e.move_id "
            "WHERE f.building_id = ?1 AND f.move_date >= ?2 AND f.move_date < date(?2, '+1 month') GROUP BY 1, 2, 3";
        if (sqlite3_prepare_v2(db, eq.c_str(), -1, &st, nullptr) == SQLITE_OK) {
            bind();
            while (sqlite3_step(st) == SQLITE_ROW) {
                MonthCell c; c.person = sqlite3_column_int(st, 0); c.apartment_id = sqlite3_column_int(st, 1); c.op = -sqlite3_column_int(st, 2);
                c.charged = FromCents(sqlite3_column_int64(st, 3)); out.cells.push_back(c);
                MonthPerson& p = people[{c.person, c.apartment_id}]; p.person = c.person; p.apartment_id = c.apartment_id;
            }
        } else lastError_ = sqlite3_errmsg(db);
        sqlite3_finalize(st); st = nullptr;
    }
    // names and stays; everybody who lived there during the month comes in, even with nothing charged
    const char* staySql =
        "SELECT r.user_id, r.apartment_id, r.full_name, a.label, r.start_date, COALESCE(r.end_date, ''), "
        "       (r.start_date <= date(?2, '+1 month', '-1 day') AND (r.end_date IS NULL OR r.end_date >= ?2)) "
        "FROM residents r JOIN apartments a ON a.id = r.apartment_id WHERE a.building_id = ?1 ORDER BY r.start_date, r.id";
    std::set<std::pair<int, int>> lived;
    if (sqlite3_prepare_v2(db, staySql, -1, &st, nullptr) == SQLITE_OK) {
        bind();
        const std::string monthEnd = ym + "-31";
        while (sqlite3_step(st) == SQLITE_ROW) {
            std::pair<int, int> k{sqlite3_column_int(st, 0), sqlite3_column_int(st, 1)};
            bool in = sqlite3_column_int(st, 6) != 0;
            if (in) lived.insert(k);
            auto it = people.find(k);
            if (it == people.end() && !in) continue;
            MonthPerson& p = people[k]; p.person = k.first; p.apartment_id = k.second;
            if (ColText(st, 4) > monthEnd && !p.name.empty()) continue;      // a later stay: the month shows the one it was in
            p.name = ColText(st, 2); p.apartment = ColText(st, 3); p.start = ColText(st, 4); p.end = ColText(st, 5);
        }
    } else lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st); st = nullptr;
    std::set<std::pair<int, int>> withCells;
    for (auto& c : out.cells) withCells.insert({c.person, c.apartment_id});
    for (auto& [k, p] : people) {
        if (p.name.empty()) {                                                // an old record that never became a resident
            if (sqlite3_prepare_v2(db, "SELECT COALESCE((SELECT full_name FROM users WHERE id = ?1), ''), COALESCE((SELECT label FROM apartments WHERE id = ?2), '')",
                                   -1, &st, nullptr) == SQLITE_OK) {
                sqlite3_bind_int(st, 1, k.first); sqlite3_bind_int(st, 2, k.second);
                if (sqlite3_step(st) == SQLITE_ROW) { p.name = ColText(st, 0); p.apartment = ColText(st, 1); }
            }
            sqlite3_finalize(st); st = nullptr;
        }
        bool any = withCells.count(k) || ToCents(p.prevFund) != 0 || ToCents(p.prevFee) != 0 || ToCents(p.paidInMonth) != 0;
        if (any || lived.count(k)) out.people.push_back(p);
    }
    // by apartment; in each, who lives there now first
    std::sort(out.people.begin(), out.people.end(), [](const MonthPerson& a, const MonthPerson& b) {
        if (a.apartment != b.apartment) return a.apartment < b.apartment;
        if (a.end.empty() != b.end.empty()) return a.end.empty();
        return a.start > b.start; });
    return out;
}

std::vector<DataConn::ResidentQualityRow> SqliteConn::residentQuality(const std::string& fromDate, const std::string& toDate) {
    std::vector<ResidentQualityRow> out; std::map<std::pair<int, int>, size_t> at;
    // who: the resident a charge belongs to (his own record, or the old client record he came from)
    const std::string base =
        "WITH ch AS (SELECT c.id, c.charge_date, CAST(ROUND(c.amount_due*100) AS INTEGER) AS due, CAST(ROUND(c.balance*100) AS INTEGER) AS bal, "
        "              o.kind = 'fee' AS fee, o.building_id AS bid, "
        "              COALESCE((SELECT r.user_id FROM residents r WHERE r.apartment_id = c.apartment_id AND c.user_id IN (r.user_id, COALESCE(r.legacy_user_id, -1)) LIMIT 1), "
        "                       CASE WHEN COALESCE(u.resident, 0) = 1 THEN c.user_id END) AS person "
        "       FROM charges c JOIN joint_ops o ON o.batch_id = c.batch_id JOIN users u ON u.id = c.user_id "
        "       WHERE c.direction = 'in' AND c.status != 'future' AND o.kind <> 'fee' AND o.building_id IN (SELECT building_id FROM managed_buildings WHERE active = 1) "
        "         AND (?1 = '' OR c.charge_date >= ?1) AND (?2 = '' OR c.charge_date <= ?2)) ";
    auto rowOf = [&](int bid, int person) -> ResidentQualityRow& {
        auto it = at.find({bid, person});
        if (it == at.end()) { it = at.emplace(std::make_pair(bid, person), out.size()).first; out.emplace_back(); out.back().building_id = bid; out.back().user_id = person; }
        return out[it->second];
    };
    sqlite3_stmt* st = nullptr;
    std::string sql = base + "SELECT bid, person, fee, due, bal, julianday('now','localtime') - julianday(charge_date) FROM ch WHERE person IS NOT NULL";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, toDate.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        ResidentQualityRow& q = rowOf(sqlite3_column_int(st, 0), sqlite3_column_int(st, 1));
        bool fee = sqlite3_column_int(st, 2) != 0;
        double due = FromCents(sqlite3_column_int64(st, 3)), open = std::max(0.0, FromCents(sqlite3_column_int64(st, 4)));
        double age = std::max(0.0, sqlite3_column_double(st, 5));
        (fee ? q.feeCharged : q.fundCharged) += due; (fee ? q.feeOpen : q.fundOpen) += open;
        if (open > 0.005 && age > 30.0) { (fee ? q.feeOverdue : q.fundOverdue) += open; q.due += open; }
        q.idxDen += open; q.idxNum += open * std::exp2(-(age + 30.0) / 30.0);        // unpaid: as if paid 30 days from today
        q.delayNum += open * age; q.delayDen += open;
    }
    sqlite3_finalize(st); st = nullptr;
    sql = base + "SELECT ch.bid, ch.person, CAST(ROUND(a.amount*100) AS INTEGER), julianday(m.pay_date) - julianday(ch.charge_date) "
                 "FROM ch JOIN allocations a ON a.charge_id = ch.id JOIN payments m ON m.id = a.payment_id WHERE ch.person IS NOT NULL";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, toDate.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        ResidentQualityRow& q = rowOf(sqlite3_column_int(st, 0), sqlite3_column_int(st, 1));
        double amt = FromCents(sqlite3_column_int64(st, 2)), d = std::max(0.0, sqlite3_column_double(st, 3));
        q.idxDen += amt; q.idxNum += amt * std::exp2(-d / 30.0);
        q.due += amt; if (d <= 30.0) q.onTime += amt;
        q.delayNum += amt * d; q.delayDen += amt;
    }
    sqlite3_finalize(st); st = nullptr;
    // names: his latest stay in that building
    for (auto& q : out) {
        if (sqlite3_prepare_v2(db, "SELECT r.full_name, a.label, r.end_date IS NULL, COALESCE(b.address,'') FROM residents r JOIN apartments a ON a.id = r.apartment_id "
                                   "LEFT JOIN buildings b ON b.id = a.building_id WHERE r.user_id = ?1 AND a.building_id = ?2 ORDER BY r.start_date DESC, r.id DESC LIMIT 1",
                               -1, &st, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(st, 1, q.user_id); sqlite3_bind_int(st, 2, q.building_id);
            if (sqlite3_step(st) == SQLITE_ROW) { q.name = ColText(st, 0); q.apartment = ColText(st, 1); q.active = sqlite3_column_int(st, 2) != 0; q.building = ColText(st, 3); }
        }
        sqlite3_finalize(st); st = nullptr;
        if (q.building.empty()) q.building = getBuildingById(q.building_id).address;
        if (q.name.empty()) q.name = getUserById(q.user_id).full_name;
    }
    return out;
}

std::vector<DataConn::CubeHit> SqliteConn::cubeCellHits(int mode, int userId, int serviceId, const std::string& serviceName, const std::string& from, const std::string& to, int limit, int sources) {
    if (mode >= 10) return {};      // partners / buildings: the cube and its tables only
    std::vector<CubeHit> out;
    const std::string isPkg = "(c.notes LIKE 'Πακέτο: %' OR (c.batch_id IS NOT NULL AND (SELECT COUNT(DISTINCT x.service_id) FROM charges x WHERE x.batch_id = c.batch_id AND x.direction = 'in') > 1))";
    const std::string srcSql = (sources & 3) == 3 ? std::string("1") : (sources & 1) ? "NOT " + isPkg : (sources & 2) ? isPkg : std::string("0");
    if (mode == 1 && !(sources & 1)) { auto v = cubeCellHits(2, userId, 0, "", from, to, limit); std::vector<CubeHit> o;      // only as contracts
        for (auto& h : v) if (h.svc >= kCubePackageBase && (serviceName.empty() || h.label.find(serviceName) != std::string::npos)) o.push_back(h); return o; }
    std::string sql;
    const std::string cents = "CAST(ROUND(c.amount_due*100) AS INTEGER)", centsPaid = "CAST(ROUND(c.amount_paid*100) AS INTEGER)";
    if (mode == 1)
        sql = "SELECT MIN(c.id), MIN(c.charge_date), CASE WHEN c.notes LIKE 'Πακέτο: %' THEN substr(c.notes, 9) WHEN pb.label LIKE 'Πακέτο: %' THEN substr(pb.label, 9) ELSE COALESCE(NULLIF(pb.label, ''), 'Πακέτο') END AS nm, "
              "COALESCE(u.full_name,''), SUM(" + cents + "), SUM(" + centsPaid + "), 0, c.user_id, 0 FROM charges c LEFT JOIN payment_batches pb ON pb.id = c.batch_id LEFT JOIN users u ON u.id = c.user_id "
              "WHERE c.direction = 'in' AND c.status != 'future' AND c.user_id IS NOT NULL AND c.contract_id IS NULL AND " OURS_SQL
              " AND (c.notes LIKE 'Πακέτο: %' OR (c.batch_id IS NOT NULL AND (SELECT COUNT(DISTINCT x.service_id) FROM charges x WHERE x.batch_id = c.batch_id AND x.direction = 'in') > 1))"
              " AND c.charge_date >= ?1 AND c.charge_date <= ?2 AND (?3 = 0 OR c.user_id = ?3) GROUP BY COALESCE(c.batch_id, -c.id) HAVING (?4 = '' OR nm = ?4) ORDER BY 2 DESC LIMIT ?5";
    else if (mode == 2)
        sql = "SELECT k.id, MIN(c.charge_date), k.label, COALESCE(u.full_name,''), SUM(" + cents + "), SUM(" + centsPaid + "), 1, c.user_id, (CASE k.source_type WHEN 'service' THEN k.source_id ELSE " + std::to_string(kCubePackageBase) + " + k.source_id END) FROM charges c JOIN contracts k ON k.id = c.contract_id LEFT JOIN users u ON u.id = c.user_id "
              "WHERE c.direction = 'in' AND c.status != 'future' AND c.user_id IS NOT NULL AND c.charge_date >= ?1 AND c.charge_date <= ?2 AND (?3 = 0 OR c.user_id = ?3) "
              "AND (?6 = 0 OR (CASE k.source_type WHEN 'service' THEN k.source_id ELSE " + std::to_string(kCubePackageBase) + " + k.source_id END) = ?6) GROUP BY k.id ORDER BY 2 DESC LIMIT ?5";
    else
        sql = "SELECT c.id, c.charge_date, COALESCE(s.label,''), COALESCE(u.full_name,''), " + cents + ", " + centsPaid + ", 0, c.user_id, " + CanonSvcSql("c.service_id") + " FROM charges c LEFT JOIN services s ON s.id = c.service_id LEFT JOIN users u ON u.id = c.user_id "
              "WHERE c.direction = 'in' AND c.status != 'future' AND c.user_id IS NOT NULL AND c.service_id IS NOT NULL AND c.contract_id IS NULL AND " + srcSql + " AND " OURS_SQL
              " AND c.charge_date >= ?1 AND c.charge_date <= ?2 AND (?3 = 0 OR c.user_id = ?3) AND (?6 = 0 OR " + CanonSvcSql("c.service_id") + " = ?6) ORDER BY c.charge_date DESC, c.id DESC LIMIT ?5";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, from.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, to.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 3, userId); sqlite3_bind_int(st, 5, limit); sqlite3_bind_int(st, 6, serviceId);
    if (mode == 1) sqlite3_bind_text(st, 4, serviceName.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        CubeHit h; h.id = sqlite3_column_int(st, 0); h.date = ColText(st, 1); h.label = ColText(st, 2); h.client = ColText(st, 3);
        h.due = FromCents(sqlite3_column_int64(st, 4)); h.paid = FromCents(sqlite3_column_int64(st, 5)); h.kind = sqlite3_column_int(st, 6); h.user_id = sqlite3_column_int(st, 7); h.svc = sqlite3_column_int(st, 8);
        out.push_back(h);
    }
    sqlite3_finalize(st);
    if ((mode == 0 && (sources & 4)) || (mode == 1 && (sources & 2))) {      // the contracts' installments: one entry per contract (opens it)
        for (auto& h : cubeCellHits(2, userId, mode == 0 ? serviceId : 0, "", from, to, limit))
            if (mode == 0 ? true : (h.svc >= kCubePackageBase && (serviceName.empty() || h.label.find(serviceName) != std::string::npos))) out.push_back(h);
    }
    return out;
}


// =====================================================================================================================
// ΑΠΟΘΗΚΗ (store): items bought from partners, used up by services. Quantities are plain numbers (pieces, litres...).
// =====================================================================================================================
static std::string StoreQtyText(double q) {
    char b[32]; std::snprintf(b, sizeof b, "%.2f", q);
    std::string s = b; while (!s.empty() && s.back() == '0') s.pop_back(); if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

static const char* kStoreItemCols =
    "i.id, i.name, COALESCE(i.code,''), i.suggested_cost, COALESCE(i.notes,''), "
    "COALESCE((SELECT group_concat(p.name, ', ') FROM store_item_partners sp JOIN partners p ON p.id = sp.partner_id WHERE sp.item_id = i.id),''), "
    "COALESCE((SELECT SUM(qty) FROM store_moves m WHERE m.item_id = i.id AND m.kind = 'in'),0), "
    "COALESCE((SELECT SUM(qty) FROM store_moves m WHERE m.item_id = i.id AND m.kind = 'use'),0), "
    "COALESCE((SELECT MAX(move_date) FROM store_moves m WHERE m.item_id = i.id),''), "
    "COALESCE((SELECT SUM(CAST(ROUND(total*100) AS INTEGER)) FROM store_moves m WHERE m.item_id = i.id AND m.kind = 'in'),0), "
    "i.min_stock, i.active, "
    "COALESCE((SELECT group_concat(x, ', ') FROM (SELECT s.label || CASE WHEN si.qty != 1 THEN ' ×' || REPLACE(RTRIM(RTRIM(printf('%.2f', si.qty), '0'), '.'), '.', ',') ELSE '' END AS x "
    "          FROM service_items si JOIN services s ON s.id = si.service_id WHERE si.item_id = i.id ORDER BY s.label)),'') ";
// the stock of item i (bought - used), for WHERE / ORDER BY
static const char* kStoreStockSql =
    "(COALESCE((SELECT SUM(qty) FROM store_moves m WHERE m.item_id = i.id AND m.kind = 'in'),0) - "
    " COALESCE((SELECT SUM(qty) FROM store_moves m WHERE m.item_id = i.id AND m.kind = 'use'),0))";

static DataConn::StoreItem ReadStoreItem(sqlite3_stmt* st) {
    DataConn::StoreItem it;
    it.id = sqlite3_column_int(st, 0); it.name = ColText(st, 1); it.code = ColText(st, 2); it.suggested_cost = RoundMoney(sqlite3_column_double(st, 3));
    it.notes = ColText(st, 4); it.partners = ColText(st, 5); it.bought = sqlite3_column_double(st, 6); it.used = sqlite3_column_double(st, 7);
    it.stock = it.bought - it.used; it.last_move = ColText(st, 8); it.spent = FromCents(sqlite3_column_int64(st, 9));
    it.min_stock = sqlite3_column_double(st, 10); it.active = sqlite3_column_int(st, 11) != 0; it.services = ColText(st, 12);
    return it;
}

int SqliteConn::saveStoreItem(const StoreItem& in) {
    std::string name = in.name; while (!name.empty() && std::isspace((unsigned char)name.back())) name.pop_back();
    if (name.empty()) { lastError_ = "Το προϊόν χρειάζεται όνομα."; return -1; }
    if (!savepoint("store_item")) return -1;
    auto fail = [&]() { rollbackTo("store_item"); return -1; };
    sqlite3_stmt* st = nullptr;
    if (in.min_stock < 0) { lastError_ = "Το όριο ειδοποίησης δεν μπορεί να είναι αρνητικό."; return fail(); }
    sqlite3_prepare_v2(db, in.id > 0 ? "UPDATE store_items SET name=?1, code=NULLIF(?2,''), suggested_cost=?3, notes=NULLIF(?4,''), min_stock=?6 WHERE id=?5"
                                     : "INSERT INTO store_items (name, code, suggested_cost, notes, min_stock) VALUES (?1, NULLIF(?2,''), ?3, NULLIF(?4,''), ?6)", -1, &st, nullptr);
    sqlite3_bind_double(st, 6, in.min_stock);
    sqlite3_bind_text(st, 1, name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, in.code.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 3, RoundMoney(in.suggested_cost)); sqlite3_bind_text(st, 4, in.notes.c_str(), -1, SQLITE_TRANSIENT);
    if (in.id > 0) sqlite3_bind_int(st, 5, in.id);
    int rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
    int id = in.id > 0 ? in.id : (int)sqlite3_last_insert_rowid(db);
    if (!executeQuery("DELETE FROM store_item_partners WHERE item_id = " + std::to_string(id) + ";")) return fail();
    for (int pid : std::set<int>(in.partner_ids.begin(), in.partner_ids.end())) {
        if (pid <= 0) continue;
        if (!executeQuery("INSERT INTO store_item_partners (item_id, partner_id) VALUES (" + std::to_string(id) + "," + std::to_string(pid) + ");")) return fail();
    }
    if (!release("store_item")) return fail();
    return id;
}

DataConn::StoreItem SqliteConn::getStoreItem(int id) {
    StoreItem it; sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, (std::string("SELECT ") + kStoreItemCols + "FROM store_items i WHERE i.id = ?").c_str(), -1, &st, nullptr);
    sqlite3_bind_int(st, 1, id);
    if (sqlite3_step(st) == SQLITE_ROW) it = ReadStoreItem(st);
    sqlite3_finalize(st);
    if (it.id > 0) {
        sqlite3_prepare_v2(db, "SELECT partner_id FROM store_item_partners WHERE item_id = ? ORDER BY partner_id", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, id);
        while (sqlite3_step(st) == SQLITE_ROW) it.partner_ids.push_back(sqlite3_column_int(st, 0));
        sqlite3_finalize(st);
    }
    return it;
}

static const char* kStoreWhere =
    " WHERE i.active = ?4 AND (?1 = '' OR instr(fold(i.name || ' ' || COALESCE(i.code,'') || ' ' || COALESCE(i.notes,'') || ' ' || "
    "COALESCE((SELECT group_concat(p.name, ' ') FROM store_item_partners sp JOIN partners p ON p.id = sp.partner_id WHERE sp.item_id = i.id),'')), fold(?1)) > 0)";

static std::string StoreLowSql() { return std::string("(") + kStoreStockSql + " < i.min_stock - 1e-9)"; }
std::vector<DataConn::StoreItem> SqliteConn::pageStoreItems(const std::string& query, int offset, int limit, bool lowOnly, bool deleted) {
    std::vector<StoreItem> out; sqlite3_stmt* st = nullptr;
    const std::string sql = std::string("SELECT ") + kStoreItemCols + "FROM store_items i" + kStoreWhere + (lowOnly ? " AND " + StoreLowSql() : std::string()) +
                            " ORDER BY " + StoreLowSql() + " DESC, fold(i.name), i.id LIMIT ?2 OFFSET ?3";      // what runs low first
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_text(st, 1, query.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, limit); sqlite3_bind_int(st, 3, offset); sqlite3_bind_int(st, 4, deleted ? 0 : 1);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back(ReadStoreItem(st));
    sqlite3_finalize(st);
    return out;
}

int SqliteConn::countStoreItems(const std::string& query, bool lowOnly, bool deleted) {
    int n = 0; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, (std::string("SELECT COUNT(*) FROM store_items i") + kStoreWhere + (lowOnly ? " AND " + StoreLowSql() : std::string())).c_str(), -1, &st, nullptr) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, query.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 4, deleted ? 0 : 1);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}

bool SqliteConn::removeStoreItem(int id) {
    if (getStoreItem(id).id <= 0) { lastError_ = "Το προϊόν δεν υπάρχει."; return false; }
    return executeQuery("UPDATE store_items SET active = 0 WHERE id = " + std::to_string(id) + ";");
}
bool SqliteConn::restoreStoreItem(int id) {
    if (getStoreItem(id).id <= 0) { lastError_ = "Το προϊόν δεν υπάρχει."; return false; }
    return executeQuery("UPDATE store_items SET active = 1 WHERE id = " + std::to_string(id) + ";");
}

std::vector<DataConn::StoreLink> SqliteConn::storeItemLinks(int itemId, bool services) {
    std::vector<StoreLink> out; sqlite3_stmt* st = nullptr;
    const char* sql = services
        ? "WITH u AS (SELECT COALESCE(c.service_id, m.service_id) AS id, m.qty, m.move_date FROM store_moves m LEFT JOIN charges c ON c.id = m.charge_id WHERE m.item_id = ?1 AND m.kind = 'use' AND COALESCE(c.service_id, m.service_id) IS NOT NULL), "
          "     ids AS (SELECT service_id AS id FROM service_items WHERE item_id = ?1 UNION SELECT id FROM u) "
          "SELECT ids.id, COALESCE(s.label,'#' || ids.id), EXISTS (SELECT 1 FROM service_items si WHERE si.item_id = ?1 AND si.service_id = ids.id), "
          "  COALESCE((SELECT qty FROM service_items si WHERE si.item_id = ?1 AND si.service_id = ids.id),0), "
          "  COALESCE((SELECT SUM(qty) FROM u WHERE u.id = ids.id),0), 0, (SELECT COUNT(*) FROM u WHERE u.id = ids.id), COALESCE((SELECT MAX(move_date) FROM u WHERE u.id = ids.id),'') "
          "FROM ids LEFT JOIN services s ON s.id = ids.id"
        : "WITH b AS (SELECT partner_id AS id, qty, total, move_date FROM store_moves WHERE item_id = ?1 AND kind = 'in' AND partner_id IS NOT NULL), "
          "     ids AS (SELECT partner_id AS id FROM store_item_partners WHERE item_id = ?1 UNION SELECT id FROM b) "
          "SELECT ids.id, COALESCE(p.name,'#' || ids.id), EXISTS (SELECT 1 FROM store_item_partners sp WHERE sp.item_id = ?1 AND sp.partner_id = ids.id), 0, "
          "  COALESCE((SELECT SUM(qty) FROM b WHERE b.id = ids.id),0), COALESCE((SELECT SUM(CAST(ROUND(total*100) AS INTEGER)) FROM b WHERE b.id = ids.id),0), "
          "  (SELECT COUNT(*) FROM b WHERE b.id = ids.id), COALESCE((SELECT MAX(move_date) FROM b WHERE b.id = ids.id),'') "
          "FROM ids LEFT JOIN partners p ON p.id = ids.id";
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, itemId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        StoreLink l; l.id = sqlite3_column_int(st, 0); l.name = ColText(st, 1); l.current = sqlite3_column_int(st, 2) != 0;
        l.qtyPerUse = sqlite3_column_double(st, 3); l.qty = sqlite3_column_double(st, 4); l.money = FromCents(sqlite3_column_int64(st, 5));
        l.moves = sqlite3_column_int(st, 6); l.last = ColText(st, 7);
        out.push_back(l);
    }
    sqlite3_finalize(st);
    // today's ties first, then the old ones; within each the busiest first
    std::stable_sort(out.begin(), out.end(), [](const StoreLink& a, const StoreLink& b) { if (a.current != b.current) return a.current; if (a.moves != b.moves) return a.moves > b.moves; return a.name < b.name; });
    return out;
}

int SqliteConn::addStorePurchase(int itemId, double qty, double unitCost, double total, int partnerId, const std::string& date,
                                 const std::string& notes, bool paidNow, const std::string& method,
                                 const std::string& docType, const std::string& docNo, const std::string& docDate) {
    StoreItem it = getStoreItem(itemId);
    if (it.id <= 0) { lastError_ = "Το προϊόν δεν υπάρχει."; return -1; }
    if (date.size() != 10) { lastError_ = "Μη έγκυρη ημερομηνία."; return -1; }
    total = RoundMoney(total);
    if (!savepoint("store_buy")) return -1;
    auto fail = [&]() { rollbackTo("store_buy"); lastError_ = "Δεν αποθηκεύτηκε τίποτα: " + lastError_; return -1; };
    int chargeId = -1;
    if (ToCents(total) > 0) {
        // what we paid for the store: a paid-out line on the store's own catalog service (the only money we pay now);
        // the supplier, if any, is information on it
        int svc = -1; sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "SELECT id FROM services WHERE code = 'STORE' ORDER BY id LIMIT 1", -1, &st, nullptr);
        if (sqlite3_step(st) == SQLITE_ROW) svc = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
        if (svc <= 0) {
            Service s; s.label = "Αγορές αποθήκης"; s.code = "STORE"; s.extra_notes = "Αγορές προϊόντων για την αποθήκη";
            svc = addServiceGetId(-1, s);
            if (svc <= 0) return fail();
        }
        Payment co; co.user_id = -1; co.service_id = svc; co.direction = "out"; co.partner_id = partnerId; co.apartment_id = 0;
        std::sscanf(date.c_str(), "%d-%d-%d", &co.year, &co.month, &co.day);
        co.amount_due = total; co.amount_paid = (paidNow && docType.empty()) ? total : 0.0; co.balance = MoneySub(co.amount_due, co.amount_paid);
        co.status = "paid";
        co.notes = "Αποθήκη: " + it.name + " x " + StoreQtyText(qty) + (notes.empty() ? "" : " - " + notes);
        chargeId = addPaymentsWithReceipt({co}, "", nullptr);
        if (chargeId <= 0) return fail();
        if (paidNow && !docType.empty() && !payOutWithDoc(chargeId, total, date, method.empty() ? "cash" : method, docType, docNo, docDate.empty() ? date : docDate, ""))
            return fail();
    }
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO store_moves (item_id, kind, qty, unit_cost, total, partner_id, charge_id, move_date, notes) VALUES (?,'in',?,?,?,?,?,?,NULLIF(?,''))", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, itemId); sqlite3_bind_double(st, 2, qty); sqlite3_bind_double(st, 3, RoundMoney(unitCost)); sqlite3_bind_double(st, 4, total);
    if (partnerId > 0) sqlite3_bind_int(st, 5, partnerId); else sqlite3_bind_null(st, 5);
    if (chargeId > 0) sqlite3_bind_int(st, 6, chargeId); else sqlite3_bind_null(st, 6);
    sqlite3_bind_text(st, 7, date.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 8, notes.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); return fail(); }
    int mid = (int)sqlite3_last_insert_rowid(db);
    if (partnerId > 0 && !executeQuery("INSERT OR IGNORE INTO store_item_partners (item_id, partner_id) VALUES (" + std::to_string(itemId) + "," + std::to_string(partnerId) + ");"))
        return fail();
    if (!release("store_buy")) return fail();
    return mid;
}

std::vector<DataConn::StoreMove> SqliteConn::getStoreMoves(int itemId, int limit) {
    std::vector<StoreMove> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db,
        "SELECT m.id, m.item_id, COALESCE(m.partner_id,-1), COALESCE(m.charge_id,-1), m.kind, m.move_date, COALESCE(p.name,''), "
        "  CASE WHEN m.kind = 'use' THEN COALESCE(s.label,'') ELSE '' END, CASE WHEN m.kind = 'use' THEN COALESCE(u.full_name,'') ELSE '' END, "
        "  COALESCE(m.notes,''), m.qty, m.unit_cost, m.total, CASE WHEN m.kind = 'use' THEN COALESCE(c.service_id,m.service_id,-1) ELSE -1 END, CASE WHEN m.kind = 'use' THEN COALESCE(c.user_id,k.user_id,-1) ELSE -1 END, "
        "  COALESCE(k.id,-1), COALESCE(k.label,'') "
        "FROM store_moves m LEFT JOIN partners p ON p.id = m.partner_id LEFT JOIN charges c ON c.id = m.charge_id LEFT JOIN contracts k ON k.id = m.contract_id "
        "LEFT JOIN services s ON s.id = COALESCE(c.service_id, m.service_id) LEFT JOIN users u ON u.id = COALESCE(c.user_id, k.user_id) "
        "WHERE m.item_id = ? ORDER BY m.move_date DESC, m.id DESC LIMIT ?", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, itemId); sqlite3_bind_int(st, 2, limit);
    while (sqlite3_step(st) == SQLITE_ROW) {
        StoreMove m; m.id = sqlite3_column_int(st, 0); m.item_id = sqlite3_column_int(st, 1); m.partner_id = sqlite3_column_int(st, 2); m.charge_id = sqlite3_column_int(st, 3);
        m.kind = ColText(st, 4); m.date = ColText(st, 5); m.partner = ColText(st, 6); m.service = ColText(st, 7); m.client = ColText(st, 8); m.notes = ColText(st, 9);
        m.qty = sqlite3_column_double(st, 10); m.unit_cost = RoundMoney(sqlite3_column_double(st, 11)); m.total = RoundMoney(sqlite3_column_double(st, 12));
        m.service_id = sqlite3_column_int(st, 13); m.user_id = sqlite3_column_int(st, 14); m.contract_id = sqlite3_column_int(st, 15); m.contract = ColText(st, 16);
        out.push_back(m);
    }
    sqlite3_finalize(st);
    return out;
}

std::vector<DataConn::StoreMonth> SqliteConn::storeMonths(int itemId) {
    std::vector<StoreMonth> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db,
        "SELECT substr(move_date,1,7) AS ym, SUM(CASE WHEN kind='in' THEN qty ELSE 0 END), SUM(CASE WHEN kind='use' THEN qty ELSE 0 END), "
        "  SUM(CASE WHEN kind='in' THEN CAST(ROUND(total*100) AS INTEGER) ELSE 0 END) "
        "FROM store_moves WHERE item_id = ? GROUP BY ym ORDER BY ym DESC", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, itemId);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back({ ColText(st, 0), sqlite3_column_double(st, 1), sqlite3_column_double(st, 2), FromCents(sqlite3_column_int64(st, 3)) });
    sqlite3_finalize(st);
    return out;
}

std::vector<DataConn::ServiceItem> SqliteConn::getServiceItems(int serviceId) {
    std::vector<ServiceItem> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT si.item_id, i.name, COALESCE(i.code,''), si.qty, i.suggested_cost FROM service_items si JOIN store_items i ON i.id = si.item_id "
                               "WHERE si.service_id = ? AND i.active = 1 ORDER BY fold(i.name)", -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, serviceId);
    while (sqlite3_step(st) == SQLITE_ROW) out.push_back({ sqlite3_column_int(st, 0), ColText(st, 1), ColText(st, 2), sqlite3_column_double(st, 3), RoundMoney(sqlite3_column_double(st, 4)) });
    sqlite3_finalize(st);
    return out;
}

bool SqliteConn::setServiceItems(int serviceId, const std::vector<ServiceItem>& items) {
    if (!savepoint("svc_items")) return false;
    if (!executeQuery("DELETE FROM service_items WHERE service_id = " + std::to_string(serviceId) + ";")) { rollbackTo("svc_items"); return false; }
    std::set<int> seen;
    for (auto& x : items) {
        if (x.item_id <= 0 || !seen.insert(x.item_id).second) continue;
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "INSERT INTO service_items (service_id, item_id, qty) VALUES (?,?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, serviceId); sqlite3_bind_int(st, 2, x.item_id); sqlite3_bind_double(st, 3, x.qty);
        int rc = sqlite3_step(st); sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); rollbackTo("svc_items"); return false; }
    }
    if (!release("svc_items")) { rollbackTo("svc_items"); return false; }
    return true;
}

bool SqliteConn::logStoreUse(int chargeId, const std::vector<ServiceItem>& used, const std::string& date) {
    if (!savepoint("store_use")) return false;
    for (auto& x : used) {
        if (x.item_id <= 0 || x.qty == 0.0) continue;
        sqlite3_stmt* st = nullptr;
        sqlite3_prepare_v2(db, "INSERT INTO store_moves (item_id, kind, qty, charge_id, move_date) VALUES (?,'use',?,?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, x.item_id); sqlite3_bind_double(st, 2, x.qty);
        if (chargeId > 0) sqlite3_bind_int(st, 3, chargeId); else sqlite3_bind_null(st, 3);
        sqlite3_bind_text(st, 4, date.c_str(), -1, SQLITE_TRANSIENT);
        int rc = sqlite3_step(st); sqlite3_finalize(st);
        if (rc != SQLITE_DONE) { lastError_ = sqlite3_errmsg(db); rollbackTo("store_use"); return false; }
    }
    if (!release("store_use")) { rollbackTo("store_use"); return false; }
    return true;
}

// ---- the lists' sums over every page (see DataConn.h): one SUM query each, the same filters as the list's own query ----
namespace {
// runs `sql` (one row of SUMs); cents columns (mask bit set) come back as euros
std::vector<double> RunSums(sqlite3* db, sqlite3_stmt* st, int n, unsigned centsMask) {
    std::vector<double> v(n, 0.0);
    if (st && sqlite3_step(st) == SQLITE_ROW)
        for (int i = 0; i < n; i++) { const double x = sqlite3_column_double(st, i); v[i] = (centsMask >> i & 1u) ? FromCents((long long)std::llround(x)) : x; }
    sqlite3_finalize(st); (void)db;
    return v;
}
}
std::vector<double> SqliteConn::sumShares(int userId, int apartmentId, const std::string& fromDate, const std::string& toDate, bool onlyOpen) {
    std::string sql = std::string("SELECT TOTAL(sc), TOTAL(MIN(paidc, sc)), TOTAL(sc - MIN(paidc, sc)) FROM (SELECT CAST(ROUND(q.amount*100) AS INTEGER) AS sc, q.paidc FROM (") + kJointShareSql +
        "WHERE (?1 <= 0 OR s.user_id = ?1) AND (?2 <= 0 OR s.apartment_id = ?2) AND s.included = 1 AND (?3 = '' OR o.op_date >= ?3) AND (?4 = '' OR o.op_date <= ?4) "
        "AND (?5 = 0 OR (CAST(ROUND(s.amount*100) AS INTEGER) - paidc) > 0 OR costowc > 0)) q)";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    sqlite3_bind_int(st, 1, userId); sqlite3_bind_int(st, 2, apartmentId); BindText(st, 3, fromDate); BindText(st, 4, toDate); sqlite3_bind_int(st, 5, onlyOpen ? 1 : 0);
    return RunSums(db, st, 3, 7u);
}
std::vector<double> SqliteConn::sumShareRows(int opId, const std::vector<int>& userIds) {
    if (opId <= 0 && userIds.empty()) return { 0, 0, 0 };
    std::string sql = std::string("SELECT TOTAL(sc), TOTAL(MIN(paidc, sc)), TOTAL(sc - MIN(paidc, sc)) FROM (SELECT CAST(ROUND(q.amount*100) AS INTEGER) AS sc, q.paidc FROM (") +
        kJointShareSql + ShareRowsWhere(opId, userIds) + ") q)";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    return RunSums(db, st, 3, 7u);
}
std::vector<double> SqliteConn::sumPartnerJobs(int partnerId, const std::string& fromDate, const std::string& toDate, int kind, bool owedOnly, bool noDocOnly) {
    std::string sql = std::string("SELECT TOTAL(") + C("c.amount_due") + "), TOTAL(" + C("c.amount_paid") + "), TOTAL(" + C("c.balance") + ") "
        "FROM charges c LEFT JOIN partner_costs pc ON pc.charge_id = c.id "
        "LEFT JOIN (SELECT CAST(json_extract(o.params_json,'$.cost_batch') AS INTEGER) AS cb, o.id AS opid FROM joint_ops o WHERE json_extract(o.params_json,'$.cost_batch') IS NOT NULL) jo ON jo.cb = c.batch_id "
        "WHERE c.direction = 'out' AND (?1 = 0 OR COALESCE(pc.partner_id, -1) = ?1) AND (?2 = '' OR c.charge_date >= ?2) AND (?3 = '' OR c.charge_date <= ?3) "
        "AND (?4 = 0 OR (?4 = 1 AND jo.opid IS NULL) OR (?4 = 2 AND jo.opid IS NOT NULL))" + std::string(owedOnly ? " AND c.balance > 0.005" : "") +
        std::string(noDocOnly ? " AND EXISTS (SELECT 1 FROM allocations a JOIN payments m ON m.id = a.payment_id WHERE a.charge_id = c.id AND m.direction = 'out' AND NOT EXISTS (SELECT 1 FROM partner_docs d WHERE d.payment_id = m.id OR d.charge_id = c.id))" : "");
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    sqlite3_bind_int(st, 1, partnerId); BindText(st, 2, fromDate); BindText(st, 3, toDate); sqlite3_bind_int(st, 4, kind);
    return RunSums(db, st, 3, 7u);
}
namespace {
const char* kSameCostLines = " c.batch_id IS NOT NULL AND x.batch_id = c.batch_id AND x.direction = 'out' AND x.service_id = c.service_id AND x.user_id IS c.user_id ";
std::string CostOf(const char* col) { return std::string("(SELECT COALESCE(SUM(CAST(ROUND(x.") + col + "*100) AS INTEGER)), 0) FROM charges x WHERE" + kSameCostLines + ")"; }
}
std::vector<double> SqliteConn::sumEntityClients(const std::vector<int>& serviceIds, const std::string& fromDate, const std::string& toDate) {
    if (serviceIds.empty()) return { 0, 0, 0, 0, 0, 0 };
    std::string sql = std::string("SELECT COUNT(*), TOTAL(") + C("c.amount_due") + "), TOTAL(" + C("c.amount_paid") + "), TOTAL(CASE WHEN c.balance > 0.005 THEN " + C("c.balance") + " ELSE 0 END), "
        "TOTAL(" + CostOf("amount_due") + "), TOTAL(" + C("c.amount_due") + " - " + CostOf("amount_due") + ") "
        "FROM charges c WHERE c.direction = 'in' AND NOT " + kIsJointCharge + " AND c.service_id IN (" + IdListSql(serviceIds) + ") "
        "AND (?1 = '' OR c.charge_date >= ?1) AND (?2 = '' OR c.charge_date <= ?2)";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    BindText(st, 1, fromDate); BindText(st, 2, toDate);
    return RunSums(db, st, 6, 0x3Eu);
}
std::vector<double> SqliteConn::sumClientCharges(int userId, const std::string& fromDate, const std::string& toDate, const std::vector<int>& serviceIds) {
    std::string sql = std::string("SELECT TOTAL(") + C("c.amount_due") + "), TOTAL(" + C("c.amount_paid") + "), TOTAL(" + C("c.balance") + "), TOTAL(" + CostOf("amount_due") + "), TOTAL(" +
        CostOf("amount_paid") + "), TOTAL(" + C("c.amount_due") + " - " + CostOf("amount_due") + ") FROM charges c WHERE (?1 = 0 OR c.user_id = ?1) AND c.direction = 'in' AND NOT " + kIsJointCharge +
        (serviceIds.empty() ? std::string() : " AND c.service_id IN (" + IdListSql(serviceIds) + ")") + " AND (?2 = '' OR c.charge_date >= ?2) AND (?3 = '' OR c.charge_date <= ?3)";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    sqlite3_bind_int(st, 1, userId); BindText(st, 2, fromDate); BindText(st, 3, toDate);
    return RunSums(db, st, 6, 0x3Fu);
}
std::vector<double> SqliteConn::sumStoreItems(const std::string& query, bool lowOnly, bool deleted) {
    std::string sql = std::string("SELECT TOTAL((SELECT SUM(qty) FROM store_moves m WHERE m.item_id = i.id AND m.kind = 'in')), "
        "TOTAL((SELECT SUM(qty) FROM store_moves m WHERE m.item_id = i.id AND m.kind = 'use')), TOTAL(") + kStoreStockSql + "), "
        "TOTAL((SELECT SUM(CAST(ROUND(total*100) AS INTEGER)) FROM store_moves m WHERE m.item_id = i.id AND m.kind = 'in')) "
        "FROM store_items i" + kStoreWhere + (lowOnly ? " AND " + StoreLowSql() : std::string());
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    BindText(st, 1, query); sqlite3_bind_int(st, 4, deleted ? 0 : 1);
    return RunSums(db, st, 4, 8u);
}
std::vector<double> SqliteConn::sumPartnerRows(const std::string& text) {
    const std::string owed = "CAST(TOTAL(CASE WHEN c.balance > 0.005 THEN CAST(ROUND(c.balance*100) AS INTEGER) END) AS INTEGER)";
    std::string sql = std::string("SELECT TOTAL(jobs), TOTAL(owedc) FROM ("
        "SELECT p.name AS pname, COALESCE(p.trade,'') AS ptrade, COALESCE(p.phone,'') AS pphone, COALESCE(p.email,'') AS pemail, COALESCE(p.notes,'') AS pnotes, COUNT(CASE WHEN c.job = 1 THEN 1 END) AS jobs, ") + owed + " AS owedc "
        "FROM partners p LEFT JOIN " + kPartnerLines + " c ON c.pid = p.id "
        "WHERE " + NotHiddenSql("partner", "p.id") + " GROUP BY p.id "
        "UNION ALL "
        "SELECT '#-1 Χωρίς συνεργάτη', 'πληρωμές χωρίς καταχωρημένο συνεργάτη', '', '', '', COUNT(*), " + owed + " "
        "FROM charges c LEFT JOIN partner_costs pc ON pc.charge_id = c.id WHERE c.direction = 'out' AND pc.charge_id IS NULL AND NOT EXISTS (SELECT 1 FROM joint_ops jo WHERE jo.batch_id = c.batch_id) HAVING COUNT(*) > 0"
        ") WHERE (?1 = '' OR instr(fold(pname || ' ' || ptrade || ' ' || pphone || ' ' || pemail || ' ' || pnotes), fold(?1)) > 0)";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    BindText(st, 1, text);
    return RunSums(db, st, 2, 2u);
}
std::vector<double> SqliteConn::sumPackages(const std::string& text) {
    std::string sql = std::string("SELECT TOTAL(n), TOTAL(tc), TOTAL(cc) FROM (SELECT COUNT(s.id) AS n, COALESCE(CAST(ROUND(m.fixed_price*100) AS INTEGER), SUM(COALESCE(CAST(ROUND(mc.line_price*100) AS INTEGER), CAST(ROUND(COALESCE(mc.unit_price, s.suggested_price)*100) AS INTEGER) * MAX(1, COALESCE(mc.qty,1)))), 0) AS tc, "
        "COALESCE(SUM(CAST(ROUND(sc.cost*100) AS INTEGER) * MAX(1, COALESCE(mc.qty,1))), 0) AS cc") + kPkgFrom + ")";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    BindText(st, 1, text);
    return RunSums(db, st, 3, 6u);
}
std::vector<double> SqliteConn::sumAptResidents(int buildingId, bool previous, const std::string& text) {
    std::string sql = std::string("SELECT TOTAL(") + (previous ? kOwedInBuildingSql : kOwedAptNowSql) + "), TOTAL(" + OwedForOpenMonth(previous ? kOwedInBuildingSql : kOwedAptNowSql) + ")" + AptResidentsFrom(previous) + kAptResidentsText;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return {}; }
    sqlite3_bind_int(st, 1, buildingId); BindText(st, 2, text);
    return RunSums(db, st, 2, 3u);
}

// =====================================================================================================================
// Εκκαθάριση με συνεργάτη (v45). See DataConn.h and src/Settle.h.
// =====================================================================================================================
#include "Settle.h"

bool SqliteConn::getServiceSplit(int serviceId, double& partnerPct, double& vatRate) {
    partnerPct = -1; vatRate = 24;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT partner_pct, vat_rate FROM service_split WHERE service_id = ?", -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int(st, 1, serviceId);
    bool found = sqlite3_step(st) == SQLITE_ROW;
    if (found) { partnerPct = sqlite3_column_double(st, 0); vatRate = sqlite3_column_double(st, 1); }
    sqlite3_finalize(st);
    return found;
}

bool SqliteConn::setServiceSplit(int serviceId, double partnerPct, double vatRate) {
    sqlite3_stmt* st = nullptr;
    if (partnerPct < 0) sqlite3_prepare_v2(db, "DELETE FROM service_split WHERE service_id = ?1", -1, &st, nullptr);
    else sqlite3_prepare_v2(db, "INSERT INTO service_split (service_id, partner_pct, vat_rate) VALUES (?1, ?2, ?3) "
                                "ON CONFLICT(service_id) DO UPDATE SET partner_pct = ?2, vat_rate = ?3", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, serviceId);
    if (partnerPct >= 0) { sqlite3_bind_double(st, 2, partnerPct); sqlite3_bind_double(st, 3, vatRate); }
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE;
}

static const int kContractJobs = 1000000000;      // the jobs of contracts have ids above this; a plain job has its charge's id
static std::vector<DataConn::SettleCost> ReadSettleCosts(sqlite3* db, int jobId) {
    std::vector<DataConn::SettleCost> out;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT id, reason, amount, stage, COALESCE(item_id,-1) FROM settle_costs WHERE job_id = ? ORDER BY id", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, jobId);
    while (sqlite3_step(st) == SQLITE_ROW)
        out.push_back({ sqlite3_column_int(st, 0), ColText(st, 1), RoundMoney(sqlite3_column_double(st, 2)), ColText(st, 3), sqlite3_column_int(st, 4) });
    sqlite3_finalize(st);
    return out;
}
// The products a job took from the store, for the user to deduct if they want (no price: what it is worth here is theirs to say).
// A contract's product is used every time its service is done: a partner is offered the pieces of the times they did.
static std::vector<DataConn::SettleOffer> ReadSettleOffers(sqlite3* db, const DataConn::SettleTerms& t) {
    std::vector<DataConn::SettleOffer> out;
    sqlite3_stmt* st = nullptr;
    const char* sql = t.contract_id > 0
        ? "SELECT m.item_id, i.name, SUM(m.qty) * (SELECT COUNT(*) FROM contract_lines l WHERE l.contract_id = ?1 AND l.service_id = ?2 AND l.partner_id = ?3) "
          "  / MAX(1, (SELECT COUNT(*) FROM contract_lines l WHERE l.contract_id = ?1 AND l.service_id = ?2)) "
          "FROM store_moves m JOIN store_items i ON i.id = m.item_id WHERE m.kind = 'use' AND m.contract_id = ?1 AND m.service_id = ?2 GROUP BY m.item_id ORDER BY fold(i.name)"
        : "SELECT m.item_id, i.name, SUM(m.qty) FROM store_moves m JOIN store_items i ON i.id = m.item_id WHERE m.kind = 'use' AND m.charge_id = ?1 GROUP BY m.item_id ORDER BY fold(i.name)";
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int(st, 1, t.contract_id > 0 ? t.contract_id : t.charge_id);
    if (t.contract_id > 0) { sqlite3_bind_int(st, 2, t.service_id); sqlite3_bind_int(st, 3, t.partner_id); }
    while (sqlite3_step(st) == SQLITE_ROW) if (const double q = std::round(sqlite3_column_double(st, 2) * 100.0) / 100.0; q > 0)
        out.push_back({ sqlite3_column_int(st, 0), ColText(st, 1) + " x " + StoreQtyText(q) });
    sqlite3_finalize(st);
    return out;
}

DataConn::SettleTerms SqliteConn::getSettleTerms(int jobId) {
    SettleTerms t;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT charge_id, partner_id, partner_pct, vat_rate, COALESCE(contract_id,-1), COALESCE(service_id,-1) FROM settle_terms WHERE id = ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, jobId);
    if (sqlite3_step(st) == SQLITE_ROW) {
        t.job_id = jobId; t.charge_id = sqlite3_column_int(st, 0); t.partner_id = sqlite3_column_int(st, 1); t.partner_pct = sqlite3_column_double(st, 2); t.vat_rate = sqlite3_column_double(st, 3);
        t.contract_id = sqlite3_column_int(st, 4); t.service_id = sqlite3_column_int(st, 5);
    }
    sqlite3_finalize(st);
    if (t.job_id > 0) { t.costs = ReadSettleCosts(db, jobId); t.offers = ReadSettleOffers(db, t); }
    return t;
}

// a contract that says which partner did what, and whose partners were not already paid the old way (a cost line of its own)
static const char* kContractWithPartners =
    "(SELECT k.id FROM contracts k WHERE EXISTS (SELECT 1 FROM contract_lines l WHERE l.contract_id = k.id AND l.partner_id > 0) "
    " AND NOT EXISTS (SELECT 1 FROM charges o WHERE o.contract_id = k.id AND o.direction = 'out'))";
// a contract that is over: something was paid and nothing is owed or still to come (paid in full, or cancelled and squared)
static const char* kContractOver =
    "(SELECT o.contract_id FROM charges o WHERE o.direction = 'in' AND o.contract_id IS NOT NULL GROUP BY o.contract_id "
    " HAVING SUM(o.status = 'future' OR CAST(ROUND(o.balance*100) AS INTEGER) > 0) = 0 AND SUM(CAST(ROUND(o.amount_paid*100) AS INTEGER)) > 0)";
// THE rule of «ready for clearance», one for every job (c: its charge): the client paid it and owes nothing for it; a contract's
// services get ready together, when the contract is over.
static const std::string kJobReady = std::string("(c.status != 'future' AND CAST(ROUND(c.balance*100) AS INTEGER) <= 0 AND CAST(ROUND(c.amount_due*100) AS INTEGER) > 0 "
    "AND (c.contract_id IS NULL OR c.contract_id IN ") + kContractOver + "))";
// of a contract's job (t; c: its charge): what came in for the charges it is shared from, as a part of 1
static const std::string kPartPaid = "(SELECT TOTAL(x.amount_paid) / MAX(0.01, TOTAL(x.amount_due)) FROM charges x WHERE x.contract_id = t.contract_id AND x.service_id = c.service_id AND x.direction = 'in')";
bool SqliteConn::contractPartsKnown(int chargeId) {
    sqlite3_stmt* st = nullptr; bool yes = false;
    if (sqlite3_prepare_v2(db, (std::string("SELECT 1 FROM charges c WHERE c.id = ? AND c.contract_id IN ") + kContractWithPartners).c_str(), -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, chargeId); yes = sqlite3_step(st) == SQLITE_ROW; }
    sqlite3_finalize(st); return yes;
}

// A job's partner, split and cost lines, all-or-nothing. The cost lines are replaced (the triggers refuse it once settled).
bool SqliteConn::setSettleTerms(const SettleTerms& t) {
    if (t.partner_id <= 0) { lastError_ = "Επιλέξτε τον συνεργάτη της δουλειάς."; return false; }
    if (t.partner_pct < 0 || t.partner_pct > 100) { lastError_ = "Το ποσοστό του συνεργάτη πρέπει να είναι από 0 έως 100."; return false; }
    if (t.vat_rate < 0 || t.vat_rate > 100) { lastError_ = "Ο ΦΠΑ πρέπει να είναι από 0 έως 100."; return false; }
    for (auto& c : t.costs) {
        if (ToCents(c.amount) <= 0) { lastError_ = "Κάθε κράτηση χρειάζεται ποσό μεγαλύτερο από 0."; return false; }
        if (c.stage != "before_vat" && c.stage != "before_split" && c.stage != "after_split") { lastError_ = "Άγνωστο σημείο κράτησης: " + c.stage; return false; }
    }
    const int job = t.job_id > 0 ? t.job_id : t.charge_id;
    const SettleTerms was = getSettleTerms(job);
    if (was.job_id < 0) {      // a new plain job
        Payment c = getPaymentById(job);
        if (c.id <= 0 || c.direction != "in") { lastError_ = "Η χρέωση δεν υπάρχει (ή δεν είναι χρέωση πελάτη)."; return false; }
        if (contractPartsKnown(job)) { lastError_ = "Οι συνεργάτες μιας σύμβασης ορίζονται στη σύμβαση, όχι σε μία δόση."; return false; }
    } else if (was.contract_id > 0 && was.partner_id != t.partner_id) { lastError_ = "Ο συνεργάτης ορίζεται στη σύμβαση, όχι εδώ."; return false; }
    if (!savepoint("settle_terms")) return false;
    auto fail = [&] { const std::string why = lastError_; rollbackTo("settle_terms"); lastError_ = why; return false; };
    auto run = [&](sqlite3_stmt* st) { const bool ok = st && sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); sqlite3_finalize(st); return ok; };
    sqlite3_stmt* st = nullptr;
    if (was.job_id < 0) sqlite3_prepare_v2(db, "INSERT INTO settle_terms (id, charge_id, partner_id, partner_pct, vat_rate) VALUES (?1, ?1, ?2, ?3, ?4)", -1, &st, nullptr);
    else sqlite3_prepare_v2(db, "UPDATE settle_terms SET partner_id = ?2, partner_pct = ?3, vat_rate = ?4 WHERE id = ?1 AND (partner_id IS NOT ?2 OR partner_pct IS NOT ?3 OR vat_rate IS NOT ?4)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, job); sqlite3_bind_int(st, 2, t.partner_id);
    sqlite3_bind_double(st, 3, t.partner_pct); sqlite3_bind_double(st, 4, t.vat_rate);
    if (!run(st)) return fail();
    if (was.job_id > 0 && was.partner_id != t.partner_id &&      // another partner did it: the charge's name follows
        !executeQuery("UPDATE charges SET partner_id = " + std::to_string(t.partner_id) + " WHERE id = " + std::to_string(was.charge_id) + " AND partner_id IS NOT NULL;")) return fail();
    // the cost lines: replaced only when they differ (an unchanged list leaves no trace in the audit log)
    auto old = ReadSettleCosts(db, job);
    bool same = old.size() == t.costs.size();
    for (size_t i = 0; same && i < old.size(); i++)
        same = old[i].reason == t.costs[i].reason && ToCents(old[i].amount) == ToCents(t.costs[i].amount) && old[i].stage == t.costs[i].stage && old[i].item_id == t.costs[i].item_id;
    if (!same) {
        sqlite3_prepare_v2(db, "DELETE FROM settle_costs WHERE job_id = ?", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, job);
        if (!run(st)) return fail();
        for (auto& c : t.costs) {
            sqlite3_prepare_v2(db, "INSERT INTO settle_costs (job_id, reason, amount, stage, item_id) VALUES (?,?,?,?,?)", -1, &st, nullptr);
            sqlite3_bind_int(st, 1, job); sqlite3_bind_text(st, 2, c.reason.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_double(st, 3, RoundMoney(c.amount)); sqlite3_bind_text(st, 4, c.stage.c_str(), -1, SQLITE_TRANSIENT);
            if (c.item_id > 0) sqlite3_bind_int(st, 5, c.item_id); else sqlite3_bind_null(st, 5);
            if (!run(st)) return fail();
        }
    }
    return release("settle_terms");
}

// What waits for an Εκκαθάριση, brought up to date (only what differs is written). partnerId -1: every partner.
//  1. a charge that names a partner and whose service is not «εκκαθαρισμένη»: a job over all of it, with the service's suggested
//     split (none: 0%, ΦΠΑ 24%). Its terms, once written, are its own.
//  2. a contract that says who did what (from the start, or distributed later, even after it was paid): a job for each of its
//     services and partners, over their part of its charges, not ready until the contract is over. Cancelled, its charges are what was collected. A service with charges of its own is shared among those who did it; a charge of the whole contract among all its
//     services, by their prices. What names no partner stays ours.
void SqliteConn::prepareSettleTerms(int partnerId) {
    if (!savepoint("settle_prep")) return;
    bool ok = true;
    auto each = [&](const std::string& sql, auto f) {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); ok = false; return; }
        while (sqlite3_step(st) == SQLITE_ROW) f(st);
        sqlite3_finalize(st);
    };
    const std::string one = partnerId > 0 ? std::to_string(partnerId) : std::string();
    ok = executeQuery("INSERT OR IGNORE INTO settle_terms (id, charge_id, partner_id, partner_pct, vat_rate) "
                      "SELECT c.id, c.id, c.partner_id, COALESCE(sp.partner_pct, 0), COALESCE(sp.vat_rate, 24) FROM charges c "
                      "JOIN services s ON s.id = c.service_id LEFT JOIN service_split sp ON sp.service_id = c.service_id "
                      "WHERE c.direction = 'in' AND c.partner_id > 0 " + (one.empty() ? "" : "AND c.partner_id = " + one + " ") + "AND COALESCE(s.settled, 0) = 0 "
                      "AND CAST(ROUND(c.amount_due*100) AS INTEGER) > 0 AND (c.contract_id IS NULL OR c.contract_id NOT IN " + kContractWithPartners + ") "
                      "AND NOT EXISTS (SELECT 1 FROM settle_terms t WHERE t.id = c.id);");

    struct Line { int svc; long long cents; int partner; };
    struct Split { double pct = 0, vat = 24; bool settled = false; };
    struct Pool { long long money = 0; int last = -1; };             // the charges of one service (0: of the whole contract)
    struct Contr { std::vector<Line> lines; std::map<int, Pool> pools; };
    struct Job { long long cents = 0; int charge = -1; };
    struct Now { int id = -1, charge = -1; long long cents = 0; bool cleared = false; };
    using Who = std::pair<int, int>;                                 // (service, partner)
    std::map<int, Contr> cs; std::map<int, Split> split; std::map<int, std::map<Who, Now>> have; int lastId = kContractJobs;
    if (ok) each(std::string("SELECT l.contract_id, l.service_id, CAST(ROUND(l.amount*100) AS INTEGER), COALESCE(l.partner_id,-1) FROM contract_lines l WHERE l.contract_id IN ") + kContractWithPartners + (one.empty() ? "" : " AND l.contract_id IN (SELECT contract_id FROM contract_lines WHERE partner_id = " + one + ")") + " ORDER BY l.contract_id, l.rowid",
                 [&](sqlite3_stmt* st) { cs[sqlite3_column_int(st, 0)].lines.push_back({ sqlite3_column_int(st, 1), sqlite3_column_int64(st, 2), sqlite3_column_int(st, 3) }); });
    if (ok && !cs.empty()) {
        each("SELECT s.id, COALESCE(p.partner_pct,0), COALESCE(p.vat_rate,24), COALESCE(s.settled,0) FROM services s LEFT JOIN service_split p ON p.service_id = s.id",
             [&](sqlite3_stmt* st) { split[sqlite3_column_int(st, 0)] = { sqlite3_column_double(st, 1), sqlite3_column_double(st, 2), sqlite3_column_int(st, 3) != 0 }; });
        for (auto& [cid, c] : cs) for (auto& l : c.lines) if (split[l.svc].settled) l.partner = -1;      // an «εκκαθαρισμένη» service has nothing to clear
        each("SELECT id, contract_id, service_id, CAST(ROUND(amount_due*100) AS INTEGER) FROM charges WHERE direction = 'in' AND contract_id IN (SELECT DISTINCT contract_id FROM contract_lines WHERE partner_id > 0) ORDER BY contract_id, charge_date, id",
             [&](sqlite3_stmt* st) { auto it = cs.find(sqlite3_column_int(st, 1)); if (it == cs.end() || sqlite3_column_int64(st, 3) <= 0) return;
                 const int svc = sqlite3_column_int(st, 2); bool own = false; for (auto& l : it->second.lines) if (l.svc == svc) own = true;
                 Pool& p = it->second.pools[own ? svc : 0]; p.money += sqlite3_column_int64(st, 3); p.last = sqlite3_column_int(st, 0); });
        each("SELECT t.id, t.contract_id, t.service_id, t.partner_id, t.charge_id, CAST(ROUND(COALESCE(t.part,0)*100) AS INTEGER), EXISTS (SELECT 1 FROM settlement_lines l WHERE l.job_id = t.id) FROM settle_terms t WHERE t.contract_id IS NOT NULL",
             [&](sqlite3_stmt* st) { lastId = std::max(lastId, sqlite3_column_int(st, 0));
                 have[sqlite3_column_int(st, 1)][{ sqlite3_column_int(st, 2), sqlite3_column_int(st, 3) }] = { sqlite3_column_int(st, 0), sqlite3_column_int(st, 4), sqlite3_column_int64(st, 5), sqlite3_column_int(st, 6) != 0 }; });
        for (auto& [cid, c] : cs) {
            std::map<Who, Job> jobs;
            for (auto& [svc, pool] : c.pools) {
                std::map<Who, long long> parts; long long all = 0, done = 0;
                for (auto& l : c.lines) if (!svc || l.svc == svc) { all += l.cents; if (l.partner > 0) parts[{ l.svc, l.partner }] += l.cents; }
                if (all <= 0) continue;                          // no prices to share by
                auto upTo = [&](long long share) { return std::llround((double)pool.money * (double)share / (double)all); };      // shared to the cent: the parts never pass the money
                for (auto& [who, cents] : parts) { Job& j = jobs[who]; j.cents += upTo(done + cents) - upTo(done); j.charge = std::max(j.charge, pool.last); done += cents; }
            }
            for (auto& [who, j] : jobs) {
                if (j.cents <= 0) continue;
                auto& mine = have[cid]; auto it = mine.find(who);
                if (it != mine.end() && (it->second.cleared || (it->second.cents == j.cents && it->second.charge == j.charge))) continue;
                sqlite3_stmt* st = nullptr;
                if (it != mine.end()) sqlite3_prepare_v2(db, "UPDATE settle_terms SET charge_id = ?2, part = ?3 WHERE id = ?1", -1, &st, nullptr);
                else sqlite3_prepare_v2(db, "INSERT INTO settle_terms (id, charge_id, part, contract_id, service_id, partner_id, partner_pct, vat_rate) VALUES (?1,?2,?3,?4,?5,?6,?7,?8)", -1, &st, nullptr);
                sqlite3_bind_int(st, 1, it != mine.end() ? it->second.id : ++lastId); sqlite3_bind_int(st, 2, j.charge); sqlite3_bind_double(st, 3, FromCents(j.cents));
                if (it == mine.end()) { const Split& p = split[who.first]; sqlite3_bind_int(st, 4, cid); sqlite3_bind_int(st, 5, who.first); sqlite3_bind_int(st, 6, who.second);
                    sqlite3_bind_double(st, 7, p.pct); sqlite3_bind_double(st, 8, p.vat); }
                if (ok) { ok = sqlite3_step(st) == SQLITE_DONE; if (!ok) lastError_ = sqlite3_errmsg(db); }
                sqlite3_finalize(st);
            }
            for (auto& [who, n] : have[cid]) if (!n.cleared && (!jobs.count(who) || jobs[who].cents <= 0))        // no longer theirs
                ok = ok && executeQuery("DELETE FROM settle_terms WHERE id = " + std::to_string(n.id) + ";");
        }
    }
    if (!ok || !release("settle_prep")) { const std::string why = lastError_; rollbackTo("settle_prep"); lastError_ = why; }
}

std::vector<DataConn::SettleRow> SqliteConn::settleRows(int partnerId, bool includeSettled) {
    prepareSettleTerms(partnerId);
    std::vector<SettleRow> out;
    sqlite3_stmt* st = nullptr;
    const std::string sql = std::string(
        "SELECT c.id, COALESCE(c.user_id,-1), s.id, COALESCE(c.contract_id,-1), COALESCE(sl.settlement_id,-1), "
        "       COALESCE(s.label,''), COALESCE(u.full_name,''), c.charge_date, COALESCE(CASE WHEN t.contract_id IS NULL THEN c.completed_on ELSE (SELECT MAX(x.completed_on) FROM charges x WHERE x.contract_id = t.contract_id AND x.direction = 'in') END,''), COALESCE(se.settle_date,''), c.status, "
        "       COALESCE(t.part, c.amount_due), CASE WHEN t.contract_id IS NULL THEN c.amount_paid ELSE ROUND(t.part * " + kPartPaid + ", 2) END, "
        "       CASE WHEN c.contract_id IS NULL THEN c.balance ELSE (SELECT TOTAL(x.balance) FROM charges x WHERE x.contract_id = c.contract_id AND x.direction = 'in') END, t.partner_pct, t.vat_rate, COALESCE(c.notes,''), "
        "       EXISTS (SELECT 1 FROM payment_plans pl WHERE pl.batch_id = c.batch_id), COALESCE(b.label,''), "
        "       (SELECT COUNT(*) FROM charges x WHERE x.batch_id = c.batch_id AND c.batch_id IS NOT NULL), t.id, " + kJobReady + " "
        "FROM settle_terms t JOIN charges c ON c.id = t.charge_id "
        "LEFT JOIN services s ON s.id = COALESCE(t.service_id, c.service_id) LEFT JOIN users u ON u.id = c.user_id "
        "LEFT JOIN payment_batches b ON b.id = c.batch_id "
        "LEFT JOIN settlement_lines sl ON sl.job_id = t.id LEFT JOIN settlements se ON se.id = sl.settlement_id "
        "WHERE t.partner_id = ? ") + (includeSettled ? "" : "AND sl.id IS NULL ") + "ORDER BY c.charge_date, c.id, t.id";
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, partnerId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        SettleRow r;
        r.charge_id = sqlite3_column_int(st, 0); r.user_id = sqlite3_column_int(st, 1); r.service_id = sqlite3_column_int(st, 2);
        r.contract_id = sqlite3_column_int(st, 3); r.settlement_id = sqlite3_column_int(st, 4);
        r.service = ColText(st, 5); r.client = ColText(st, 6); r.charge_date = ColText(st, 7); r.paid_on = ColText(st, 8);
        r.settled_on = ColText(st, 9); r.status = ColText(st, 10);
        r.gross = RoundMoney(sqlite3_column_double(st, 11)); r.paid = RoundMoney(sqlite3_column_double(st, 12)); r.balance = RoundMoney(sqlite3_column_double(st, 13));
        r.partner_pct = sqlite3_column_double(st, 14); r.vat_rate = sqlite3_column_double(st, 15);
        const std::string notes = ColText(st, 16), batchLabel = ColText(st, 18);
        const bool plan = sqlite3_column_int(st, 17) != 0; const int inBatch = sqlite3_column_int(st, 19);
        // why this job exists: on its own, part of a package, an installment of a contract or of a plan
        if (r.contract_id > 0) { r.kind = "contract"; r.kindLabel = "Σύμβαση #" + std::to_string(r.contract_id); }
        else if (plan) { r.kind = "plan"; r.kindLabel = "Δόσεις" + (batchLabel.empty() ? std::string() : ": " + batchLabel); }
        else if (notes.rfind("Πακέτο: ", 0) == 0 || inBatch > 1) { r.kind = "package"; r.kindLabel = notes.rfind("Πακέτο: ", 0) == 0 ? notes : (batchLabel.empty() ? "Πακέτο" : "Πακέτο: " + batchLabel); }
        else { r.kind = "service"; r.kindLabel = "Μεμονωμένη"; }
        r.fullyPaid = sqlite3_column_int(st, 21) != 0;
        r.job_id = sqlite3_column_int(st, 20);
        { const SettleTerms t = getSettleTerms(r.job_id); r.costs = t.costs; r.offers = t.offers; }
        for (auto& c : r.costs) (c.stage == "before_vat" ? r.ded_before_vat : c.stage == "after_split" ? r.ded_after_split : r.ded_before_split) += c.amount;
        out.push_back(r);
    }
    sqlite3_finalize(st);
    return out;
}

// One Εκκαθάριση over these jobs (all of this partner's, paid in full, not settled before): its lines with their numbers,
// and what we owe him put in the books (one paid-out line per job, of the same client and service). All or nothing.
int SqliteConn::applySettlement(int partnerId, const std::vector<int>& jobIds, const std::string& settleDate, const std::string& cutoffRule, const std::string& notes) {
    if (jobIds.empty()) { lastError_ = "Επιλέξτε τουλάχιστον μία δουλειά για εκκαθάριση."; return -1; }
    if (cutoffRule != "charge" && cutoffRule != "paid") { lastError_ = "Άγνωστη ημερομηνία αποκοπής: " + cutoffRule; return -1; }
    std::map<int, SettleRow> mine;
    for (auto& r : settleRows(partnerId, true)) mine[r.job_id] = r;
    std::vector<SettleRow> jobs;
    for (int id : jobIds) {
        auto it = mine.find(id);
        if (it == mine.end()) { lastError_ = "Μια δουλειά δεν είναι (ή δεν είναι πια) αυτού του συνεργάτη για εκκαθάριση."; return -1; }
        if (it->second.settlement_id > 0) { lastError_ = "Η χρέωση #" + std::to_string(it->second.charge_id) + " έχει ήδη εκκαθαριστεί."; return -1; }
        if (!it->second.fullyPaid) { lastError_ = "Η χρέωση #" + std::to_string(it->second.charge_id) + " δεν έχει εξοφληθεί από τον πελάτη: εκκαθαρίζονται μόνο εξοφλημένες."; return -1; }
        {   const SettleRow& x = it->second; const SettleNumbers n = ComputeSettle(x.gross, x.partner_pct, x.vat_rate, x.ded_before_vat, x.ded_before_split, x.ded_after_split);
            if (n.base < 0) { lastError_ = it->second.service + " (" + it->second.client + "): οι κρατήσεις είναι περισσότερες από το ποσό που μοιράζεται."; return -1; } }
        jobs.push_back(it->second);
    }
    if (!savepoint("settle")) return -1;
    auto fail = [&]() { rollbackTo("settle"); lastError_ = "Δεν έγινε η εκκαθάριση: " + lastError_; return -1; };
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO settlements (partner_id, settle_date, cutoff_rule, notes) VALUES (?,?,?,?)", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, partnerId); sqlite3_bind_text(st, 2, settleDate.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, cutoffRule.c_str(), -1, SQLITE_TRANSIENT);
    if (notes.empty()) sqlite3_bind_null(st, 4); else sqlite3_bind_text(st, 4, notes.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return fail();
    const int sid = (int)sqlite3_last_insert_rowid(db);
    // what we owe him: one paid-out line per job (same client and service), owed until paid as any partner cost
    std::vector<Payment> owe; std::vector<SettleNumbers> nums;
    for (auto& j : jobs) {
        SettleNumbers n = ComputeSettle(j.gross, j.partner_pct, j.vat_rate, j.ded_before_vat, j.ded_before_split, j.ded_after_split);
        nums.push_back(n);
        if (n.payable <= 0) continue;
        Payment p; p.user_id = j.user_id; p.service_id = j.service_id; p.direction = "out"; p.status = "pending"; p.partner_id = partnerId;
        std::sscanf(settleDate.c_str(), "%d-%d-%d", &p.year, &p.month, &p.day);
        p.amount_due = FromCents(n.payable); p.amount_paid = 0; p.apartment_id = 0;
        p.notes = "Εκκαθάριση #" + std::to_string(sid) + ": " + j.service;
        owe.push_back(p);
    }
    int firstOwed = -1;
    if (!owe.empty()) { firstOwed = addPaymentsWithReceipt(owe, "Εκκαθάριση #" + std::to_string(sid), nullptr); if (firstOwed < 0) return fail(); }
    int k = 0;
    for (size_t i = 0; i < jobs.size(); i++) {
        const SettleRow& j = jobs[i]; const SettleNumbers& n = nums[i];
        const std::string cut = cutoffRule == "paid" && !j.paid_on.empty() ? j.paid_on : j.charge_date;
        sqlite3_prepare_v2(db, "INSERT INTO settlement_lines (settlement_id, charge_id, cutoff_date, partner_pct, vat_rate, gross, net, vat, ded_before_split, ded_after_split, ded_before_vat, "
                               "partner_share, partner_vat, payable, our_profit, cost_charge_id, partner_id, job_id) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)", -1, &st, nullptr);
        sqlite3_bind_int(st, 1, sid); sqlite3_bind_int(st, 2, j.charge_id); sqlite3_bind_text(st, 3, cut.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_double(st, 4, j.partner_pct); sqlite3_bind_double(st, 5, j.vat_rate);
        sqlite3_bind_double(st, 6, FromCents(n.gross)); sqlite3_bind_double(st, 7, FromCents(n.net)); sqlite3_bind_double(st, 8, FromCents(n.vat));
        sqlite3_bind_double(st, 9, RoundMoney(j.ded_before_split)); sqlite3_bind_double(st, 10, RoundMoney(j.ded_after_split)); sqlite3_bind_double(st, 11, RoundMoney(j.ded_before_vat));
        sqlite3_bind_double(st, 12, FromCents(n.partnerShare)); sqlite3_bind_double(st, 13, FromCents(n.partnerVat));
        sqlite3_bind_double(st, 14, FromCents(n.payable)); sqlite3_bind_double(st, 15, FromCents(n.ourProfit));
        if (n.payable > 0) sqlite3_bind_int(st, 16, firstOwed + k++); else sqlite3_bind_null(st, 16);
        sqlite3_bind_int(st, 17, partnerId); sqlite3_bind_int(st, 18, j.job_id);
        rc = sqlite3_step(st);
        if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
        sqlite3_finalize(st);
        if (rc != SQLITE_DONE) return fail();
    }
    if (!release("settle")) return fail();
    return sid;
}

std::vector<DataConn::SettlementLine> SqliteConn::getSettlementLines(int settlementId) {
    std::vector<SettlementLine> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT l.charge_id, COALESCE(l.cost_charge_id,-1), COALESCE(s.label,''), COALESCE(u.full_name,''), COALESCE(c.charge_date,''), l.cutoff_date, "
                               "  CASE WHEN t.contract_id IS NULL THEN COALESCE(c.amount_due,0) ELSE (SELECT TOTAL(x.amount_due) FROM charges x WHERE x.contract_id = t.contract_id AND x.service_id = c.service_id AND x.direction = 'in') END, "
                               "  CASE WHEN t.contract_id IS NULL THEN COALESCE(c.amount_paid,0) ELSE (SELECT TOTAL(x.amount_paid) FROM charges x WHERE x.contract_id = t.contract_id AND x.service_id = c.service_id AND x.direction = 'in') END, l.gross, l.net, l.vat, l.ded_before_vat, l.ded_before_split, l.ded_after_split, "
                               "  l.partner_pct, l.vat_rate, l.partner_share, l.partner_vat, l.payable, l.our_profit "
                               "FROM settlement_lines l LEFT JOIN settle_terms t ON t.id = l.job_id LEFT JOIN charges c ON c.id = l.charge_id LEFT JOIN services s ON s.id = COALESCE(t.service_id, c.service_id) "
                               "LEFT JOIN users u ON u.id = c.user_id WHERE l.settlement_id = ? ORDER BY c.charge_date, l.id", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, settlementId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        SettlementLine l; l.charge_id = sqlite3_column_int(st, 0); l.cost_charge_id = sqlite3_column_int(st, 1); l.service = ColText(st, 2); l.client = ColText(st, 3);
        l.charge_date = ColText(st, 4); l.cutoff_date = ColText(st, 5);
        double* f[] = { &l.charged, &l.client_paid, &l.gross, &l.net, &l.vat, &l.ded_before_vat, &l.ded_before_split, &l.ded_after_split, &l.partner_pct, &l.vat_rate,
                        &l.partner_share, &l.partner_vat, &l.payable, &l.our_profit };
        for (int k = 0; k < 14; k++) *f[k] = RoundMoney(sqlite3_column_double(st, 6 + k));
        out.push_back(l);
    }
    sqlite3_finalize(st);
    return out;
}
std::map<int, std::pair<int, std::string>> SqliteConn::settledCostLines(int partnerId) {
    std::map<int, std::pair<int, std::string>> out; sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT l.cost_charge_id, se.id, se.settle_date FROM settlement_lines l JOIN settlements se ON se.id = l.settlement_id "
                               "WHERE l.cost_charge_id IS NOT NULL AND (?1 <= 0 OR se.partner_id = ?1)", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return out; }
    sqlite3_bind_int(st, 1, partnerId);
    while (sqlite3_step(st) == SQLITE_ROW) out[sqlite3_column_int(st, 0)] = { sqlite3_column_int(st, 1), ColText(st, 2) };
    sqlite3_finalize(st);
    return out;
}
std::vector<DataConn::Settlement> SqliteConn::getSettlements(int partnerId) {
    std::vector<Settlement> out;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT se.id, se.partner_id, se.settle_date, se.cutoff_rule, se.status, COALESCE(datetime(se.created_at,'localtime'),''), "
                           "COALESCE(datetime(se.closed_at,'localtime'),''), COALESCE(se.notes,''), COUNT(l.id), "
                           "COALESCE(SUM(CAST(ROUND(l.gross*100) AS INTEGER)),0), COALESCE(SUM(CAST(ROUND(l.vat*100) AS INTEGER)),0), "
                           "COALESCE(SUM(CAST(ROUND(l.payable*100) AS INTEGER)),0), COALESCE(SUM(CAST(ROUND(l.our_profit*100) AS INTEGER)),0) "
                           "FROM settlements se LEFT JOIN settlement_lines l ON l.settlement_id = se.id WHERE se.partner_id = ? "
                           "GROUP BY se.id ORDER BY se.settle_date DESC, se.id DESC", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, partnerId);
    while (sqlite3_step(st) == SQLITE_ROW) {
        Settlement s;
        s.id = sqlite3_column_int(st, 0); s.partner_id = sqlite3_column_int(st, 1); s.settle_date = ColText(st, 2); s.cutoff_rule = ColText(st, 3);
        s.status = ColText(st, 4); s.created_at = ColText(st, 5); s.closed_at = ColText(st, 6); s.notes = ColText(st, 7); s.lines = sqlite3_column_int(st, 8);
        s.gross = FromCents(sqlite3_column_int64(st, 9)); s.vat = FromCents(sqlite3_column_int64(st, 10));
        s.payable = FromCents(sqlite3_column_int64(st, 11)); s.profit = FromCents(sqlite3_column_int64(st, 12));
        out.push_back(s);
    }
    sqlite3_finalize(st);
    return out;
}

std::map<int, std::pair<int, int>> SqliteConn::settleOpenCounts() {
    prepareSettleTerms(-1);
    std::map<int, std::pair<int, int>> out;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, ("SELECT t.partner_id, SUM(" + kJobReady + "), SUM(NOT " + kJobReady + ") FROM settle_terms t JOIN charges c ON c.id = t.charge_id "
                           "WHERE NOT EXISTS (SELECT 1 FROM settlement_lines l WHERE l.job_id = t.id) GROUP BY t.partner_id").c_str(), -1, &st, nullptr);
    while (sqlite3_step(st) == SQLITE_ROW) out[sqlite3_column_int(st, 0)] = { sqlite3_column_int(st, 1), sqlite3_column_int(st, 2) };
    sqlite3_finalize(st);
    return out;
}

DataConn::SettleTotals SqliteConn::settleTotals(const std::string& fromDate, const std::string& toDate) {
    prepareSettleTerms(-1);
    SettleTotals t;
    sqlite3_stmt* st = nullptr;
    auto C = [](const char* col) { return std::string("COALESCE(SUM(CAST(ROUND(l.") + col + "*100) AS INTEGER)),0)"; };
    std::string sql = "SELECT COUNT(l.id), " + C("gross") + "," + C("vat") + "," + C("partner_vat") + "," + C("partner_share") + "," +
                      C("payable") + "," + C("our_profit") + "," + C("ded_before_vat") + "+" + C("ded_before_split") + "+" + C("ded_after_split") + " FROM settlement_lines l JOIN settlements se ON se.id = l.settlement_id "
                      "WHERE (?1 = '' OR se.settle_date >= ?1) AND (?2 = '' OR se.settle_date <= ?2)";
    sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr);
    sqlite3_bind_text(st, 1, fromDate.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, toDate.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) {
        t.settled = sqlite3_column_int(st, 0);
        t.gross = FromCents(sqlite3_column_int64(st, 1)); t.vat = FromCents(sqlite3_column_int64(st, 2));
        t.partnerVat = FromCents(sqlite3_column_int64(st, 3)); t.partnerShare = FromCents(sqlite3_column_int64(st, 4));
        t.payable = FromCents(sqlite3_column_int64(st, 5)); t.profit = FromCents(sqlite3_column_int64(st, 6));
        t.vatToState = FromCents(sqlite3_column_int64(st, 2) - sqlite3_column_int64(st, 3));
        t.deductions = FromCents(sqlite3_column_int64(st, 7));
    }
    sqlite3_finalize(st);
    sqlite3_prepare_v2(db, (std::string("SELECT COUNT(c.id), COALESCE(SUM(CAST(ROUND(COALESCE(t.part, c.amount_due)*100) AS INTEGER)),0), "
                           "COALESCE(SUM(CAST(ROUND(CASE WHEN t.contract_id IS NULL THEN c.amount_paid ELSE t.part * ") + kPartPaid + " END*100) AS INTEGER)),0) "
                           "FROM settle_terms t JOIN charges c ON c.id = t.charge_id "
                           "WHERE NOT EXISTS (SELECT 1 FROM settlement_lines l WHERE l.job_id = t.id)").c_str(), -1, &st, nullptr);
    if (sqlite3_step(st) == SQLITE_ROW) {
        t.waiting = sqlite3_column_int(st, 0);
        t.waitingGross = FromCents(sqlite3_column_int64(st, 1)); t.waitingPaid = FromCents(sqlite3_column_int64(st, 2));
    }
    sqlite3_finalize(st);
    return t;
}

// The other way round: allowed while the Εκκαθάριση is not closed and nothing of what it owed was paid. The log keeps all of it.
bool SqliteConn::undoSettlement(int id) {
    const std::string sid = std::to_string(id); sqlite3_stmt* st = nullptr; std::string status; bool paid = false; std::vector<std::string> costs;
    if (sqlite3_prepare_v2(db, "SELECT se.status, COALESCE(l.cost_charge_id,-1), COALESCE(c.amount_paid,0) > 0.005 FROM settlements se LEFT JOIN settlement_lines l ON l.settlement_id = se.id "
                               "LEFT JOIN charges c ON c.id = l.cost_charge_id WHERE se.id = ?", -1, &st, nullptr) != SQLITE_OK) { lastError_ = sqlite3_errmsg(db); return false; }
    sqlite3_bind_int(st, 1, id);
    while (sqlite3_step(st) == SQLITE_ROW) { status = ColText(st, 0); if (sqlite3_column_int(st, 1) > 0) costs.push_back(std::to_string(sqlite3_column_int(st, 1))); if (sqlite3_column_int(st, 2)) paid = true; }
    sqlite3_finalize(st);
    if (status.empty()) { lastError_ = "Η εκκαθάριση δεν υπάρχει."; return false; }
    if (status == "closed") { lastError_ = "Η εκκαθάριση έχει κλείσει οριστικά: δεν αναιρείται."; return false; }
    if (paid) { lastError_ = "Ο συνεργάτης έχει ήδη πληρωθεί για αυτή την εκκαθάριση: διαγράψτε πρώτα την πληρωμή του."; return false; }
    if (!savepoint("settle_undo")) return false;
    const std::string oldReason = auditReason_; auditReason_ = "Αναίρεση εκκαθάρισης #" + sid;
    bool ok = executeQuery("DELETE FROM settlement_lines WHERE settlement_id = " + sid + ";");
    for (auto& c : costs) ok = ok && executeQuery("DELETE FROM partner_costs WHERE charge_id = " + c + "; DELETE FROM charges WHERE id = " + c + ";");
    ok = ok && executeQuery("DELETE FROM settlements WHERE id = " + sid + ";") && release("settle_undo");
    auditReason_ = oldReason;
    if (!ok) { const std::string why = lastError_; rollbackTo("settle_undo"); lastError_ = "Δεν έγινε η αναίρεση: " + why; }
    return ok;
}

bool SqliteConn::closeSettlement(int id) {
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "UPDATE settlements SET status = 'closed', closed_at = datetime('now') WHERE id = ?", -1, &st, nullptr);
    sqlite3_bind_int(st, 1, id);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_DONE) lastError_ = sqlite3_errmsg(db);
    sqlite3_finalize(st);
    if (rc == SQLITE_DONE && sqlite3_changes(db) == 0) { lastError_ = "Η εκκαθάριση δεν υπάρχει."; return false; }
    return rc == SQLITE_DONE;
}

#include "Rewind.inc"
