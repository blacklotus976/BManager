#pragma once
#include "Money.h"
#include "models/User.h"
#include "models/Building.h"
#include "models/Service.h"
#include "models/MasterService.h"
#include "models/Joint.h"
#include "models/Partner.h"
#include "models/Offer.h"
#include "models/Payment.h"
#include "models/Note.h"
#include "models/Receipt.h"
#include <map>
#include <set>
#include "models/MoneyPayment.h"
#include "models/Attachment.h"
#include <vector>
#include <string>
#include <utility>

// Column-header sort for the paged lists: (column number, ascending) pairs, most important first.
// Column numbers are each table's own; unknown ones are ignored; empty = the default order.
using SortSpec = std::vector<std::pair<int, bool>>;

class DataConn {
public:
    virtual ~DataConn() = default;

    // --- Users ---
    virtual std::vector<User> searchUsers(const std::string& query, int offset, int limit) = 0;
    // Advanced multi-field search (Αναζήτηση tab): every non-empty field in `criteria`
    // becomes an AND-ed LIKE clause; empty fields are not filtered on.
    // idQuery is a free-text substring match against CAST(id AS TEXT), so "half-written ids"
    // (e.g. "5" matching id=5, 15, 52) work the same way as every other text field.
    virtual std::vector<User> advancedSearchUsers(const User& criteria, const std::string& idQuery = "") = 0;
    virtual bool addUser(const User& user) = 0;
    virtual bool editUser(int id, const User& user) = 0;
    // "Deleting" a client takes him out of every list, closes his stay in his apartment and records when -- his charges,
    // payments and receipts stay (they are the books). userDeletedAt: "" while he is active.
    virtual bool removeUser(int id) = 0;
    virtual std::string userDeletedAt(int id) = 0;
    virtual User getUserById(int id) = 0;

    // --- Buildings & apartments ---
    // A building exists on its own, regardless of who lives in it: address, area,
    // ΤΚ and the building's own ΑΦΜ, plus a list of apartments (real rows, so
    // vacant ones are visible). A client points at ONE apartment via
    // User::apartment_id -- that is the only place "where they live" is stored.
    // User::address/area/postal_code/apartment/building_id are derived by JOIN.
    //
    // Removal semantics (FK cascades are NOT enforced in this app, so these do the
    // cleanup by hand): removing an apartment leaves its residents unassigned
    // (apartment_id = NULL, nobody is deleted); removing a building removes its
    // apartments and unassigns their residents.
    virtual std::vector<Building> getBuildings() = 0;
    virtual Building getBuildingById(int id) = 0;
    virtual int addBuilding(const Building& building) = 0;          // new id, or -1
    virtual bool editBuilding(int id, const Building& building) = 0;
    virtual bool removeBuilding(int id) = 0;
    virtual std::vector<Apartment> getApartmentsForBuilding(int buildingId) = 0;
    virtual int addApartment(int buildingId, const std::string& label) = 0;  // new id, or -1
    virtual bool editApartment(int id, const std::string& label) = 0;
    virtual bool setApartmentExtra(int id, const std::string& extraJson) { (void)id; (void)extraJson; return false; }     // its «Επιπλέον στοιχεία»
    virtual bool removeApartment(int id) = 0;

    // --- Apartment history ---
    // Residencies record who lived in which apartment and when (oldest first). Moving a client
    // (editUser with a different apartment) closes the old stay and opens the new one by itself.
    virtual std::vector<Residency> getResidencies(int apartmentId) = 0;
    virtual std::vector<Residency> getUserResidencies(int userId) = 0;
    // Replaces a client's whole history (used by the demo data / imports); also re-derives the
    // apartment snapshot of that client's payments from the new dates.
    virtual bool setResidencyHistory(int userId, const std::vector<Residency>& history) = 0;
    virtual std::vector<Payment> getPaymentsForApartment(int apartmentId) = 0;
    // The apartment a client lived in on that date (residency history; falls back to their current
    // apartment), -1 = none. This is the automatic apartment a new payment is recorded against.
    virtual int getApartmentOnDate(int userId, int y, int m, int d) = 0;
    // The last database error nobody has looked at yet ("" = none); the UI shows it as a banner.
    virtual std::string takeLastError() = 0;
    // Every error the app shows is also appended to <db folder>/logs/errors.csv (time, source, message).
    virtual std::string errorLogPath() = 0;

    // --- Services ---
    // A `services` row is a generic, reusable catalog entry (e.g. "Πετρέλαιο",
    // "Καθαριότητα") created ONCE, never duplicated per-user. Which user(s) it
    // applies to lives in service_users -- one row = single owner, several rows
    // = joint/shared. Periodicity/recurrence concepts were removed per the
    // client: the app logs/registers payments (including scheduling ahead as
    // future payments); it is not the app's job to automate anything periodical.
    virtual std::vector<Service> searchServices(const std::string& query, int offset, int limit) = 0;
    virtual std::vector<Service> advancedSearchServices(const std::string& label, const std::string& extra_notes,
                                                          const std::string& idQuery = "") = 0;
    virtual bool addService(int userId, const Service& service) = 0;
    // Same insert as addService, but returns the new service id (-1 on failure) so callers
    // can chain more service_users rows onto it (multi-owner creation).
    virtual int addServiceGetId(int userId, const Service& service) = 0;
    virtual bool editService(int id, const Service& service) = 0;
    virtual bool removeService(int id) = 0;
    virtual Service getServiceById(int id) = 0;
    virtual std::vector<Service> getServicesForUser(int userId) = 0;
    virtual std::vector<User> getUsersForService(int serviceId) = 0;
    virtual bool addServiceUser(int serviceId, int userId) = 0;

    // --- Master Services (named packages grouping several real, independent
    // services) ---
    // A package is purely an organizational/viewing grouping on top of services
    // that already work exactly as they do now -- payments never change, they
    // still attach to one real (component) service + one user via the existing
    // service_id/user_id/service_users mechanism. No new payment dimension.
    virtual std::vector<MasterService> getMasterServices() = 0;
    virtual std::vector<Service> getMasterServiceComponents(int masterServiceId) = 0;
    virtual int addMasterService(const std::string& label) = 0;
    virtual bool addMasterServiceComponent(int masterServiceId, int serviceId) = 0;
    virtual bool removeMasterServiceComponent(int masterServiceId, int serviceId) = 0;
    // a package line: how many times, and its own price of one (< 0 = the service's price)
    virtual bool setPackageLine(int masterServiceId, int serviceId, int qty, double unitPrice) { (void)masterServiceId; (void)serviceId; (void)qty; (void)unitPrice; return false; }
    // the package's own final price (< 0 = the sum of its lines); the lines are scaled to it
    virtual bool setPackageFixedPrice(int masterServiceId, double price) { (void)masterServiceId; (void)price; return false; }
    // who does each copy of a service in a package: one partner per copy (-1 = nobody), in order; the same partner twice = he does both
    virtual std::map<int, std::vector<int>> getPackagePartners(int masterServiceId) { (void)masterServiceId; return {}; }
    virtual bool setPackagePartners(int masterServiceId, int serviceId, const std::vector<int>& perCopy) { (void)masterServiceId; (void)serviceId; (void)perCopy; return false; }
    // how the partner of each service of a package gets paid, remembered with the package and filled in when it is charged:
    // mode "cost" = our cost written with the charge (cost < 0: the service's own; payNow: paid to him at once, else owed),
    // mode "settle" = no cost now, an Εκκαθάριση later with his % and the ΦΠΑ
    struct PackagePayout { int service_id = -1; std::string mode = "cost"; double cost = -1; bool payNow = true; double pct = -1, vat = 24; };
    virtual std::map<int, PackagePayout> getPackagePayouts(int masterServiceId) { (void)masterServiceId; return {}; }
    virtual bool setPackagePayout(int masterServiceId, const PackagePayout& p) { (void)masterServiceId; (void)p; return false; }
    virtual bool setPackageCodes(int masterServiceId, const std::string& code, const std::string& specialCode) { (void)masterServiceId; (void)code; (void)specialCode; return false; }
    virtual double getPackageFixedPrice(int masterServiceId) { (void)masterServiceId; return -1; }
    virtual bool removeMasterService(int id) = 0;          // retires it (kept for history, hidden from lists)
    virtual bool renameMasterService(int id, const std::string& label) = 0;
    struct MasterServiceSummary {
        MasterService masterService;
        std::vector<Service> components;
        std::vector<std::vector<User>> componentRosters; // roster per component, via getUsersForService
    };
    virtual std::vector<MasterServiceSummary> getMasterServiceSummaries() = 0;

    // --- Payments ---
    virtual bool addPayment(const Payment& payment) = 0;
    // Several payments created together as ONE action (e.g. charging a package: one payment per
    // component service). All or nothing, in one transaction; they share a new batch id, which is what
    // later allows them -- and only them -- to be put on one shared receipt. Returns the batch id or -1.
    virtual int addPaymentBatch(const std::vector<Payment>& payments, const std::string& label) = 0;
    virtual bool editPayment(int id, const Payment& payment) = 0;
    // We pay (part of) what we owe on a paid-out cost line: one new payment out on payDate, allocated to that line (never more than its balance).
    virtual bool payOutCharge(int chargeId, double amount, const std::string& payDate) = 0;
    virtual bool removePayment(int id) = 0;
    virtual Payment getPaymentById(int id) = 0;
    virtual std::vector<Payment> getPaymentsForService(int serviceId) = 0;
    virtual std::vector<Payment> getPaymentsForUser(int userId) = 0;
    virtual std::vector<Payment> getFuturePayments() = 0;
    virtual std::vector<Payment> getRecentPayments(int limit) = 0;
    // All payments, unfiltered. Not used by any screen (they query with findPayments/paymentTotals);
    // kept for exports and tests.
    virtual std::vector<Payment> getAllPayments() = 0;
    // Advanced payment search (Αναζήτηση tab): payment's own fields plus owner-name /
    // service-label substring match via JOIN against users/services. Any empty string
    // param is not filtered on. year/month/day, idQuery, serviceIdQuery and userIdQuery are
    // all free-text substring matches against the stringified column (LIKE, not exact
    // equality) so half-written numbers behave like half-written text everywhere.
        // Advanced payment search (Αναζήτηση tab): payment's own fields plus owner-name /
    // service-label substring match via JOIN against users/services. Any empty string
    // param is not filtered on. year/month/day, idQuery, serviceIdQuery and userIdQuery are
    // all free-text substring matches against the stringified column (LIKE, not exact
    // equality) so half-written numbers behave like half-written text everywhere.
    virtual std::vector<Payment> advancedSearchPayments(const std::string& year, const std::string& month, const std::string& day,
                                                          const std::string& amount_due_query, const std::string& amount_paid_query,
                                                          const std::string& status, const std::string& direction,
                                                          const std::string& notes, const std::string& resolution_date,
                                                          const std::string& userName, const std::string& serviceLabel,
                                                          const std::string& idQuery = "", const std::string& serviceIdQuery = "",
                                                          const std::string& userIdQuery = "") = 0;

    // --- Bills (charges) and money (payments) ---
    // The `Payment` struct used by the screens is a CHARGE line (what is owed), with amount_paid / balance
    // maintained by the database from the money allocated to it. Money itself is a MoneyPayment.
    //
    // Records money and what it settles, optionally with its receipt, all-or-nothing. Allocations may be fewer
    // than the amount (the rest is the client's credit). Returns the new payment id or -1.
    virtual int recordPayment(const MoneyPayment& money, const std::vector<Allocation>& allocations, const Receipt* receipt) = 0;
    // several payments at once (each apartment its own): all of them or none
    virtual bool recordPayments(const std::vector<std::pair<MoneyPayment, std::vector<Allocation>>>& list) { (void)list; return false; }
    virtual std::vector<MoneyPayment> getMoneyForUser(int userId) = 0;
    virtual std::vector<MoneyPayment> getRecentMoney(int limit) = 0;                    // newest entered first                 // newest first
    virtual std::vector<MoneyPayment> getMoneyForCharge(int chargeId) = 0;             // .allocated = the part for this charge
    virtual std::vector<Allocation> getAllocationsForMoney(int paymentId) = 0;
    virtual std::vector<Payment> getOpenCharges(int userId) = 0;                       // resolved, balance > 0, oldest first
    virtual double getClientCredit(int userId) = 0;                                    // money in not yet allocated
    // Receipt for money already recorded (payment ids, not charge ids). Same rules as issueReceipt.
    virtual int issueReceiptForMoney(const Receipt& r, const std::vector<int>& moneyIds) = 0;

    // --- Attachments (photos, videos, PDFs, ...) ---
    // Copies the file into the attachments folder (by content hash) and records it. Returns the id or -1.
    virtual int addAttachment(const std::string& entity, int entityId, const std::string& sourcePath, const std::string& note) = 0;
    virtual std::vector<Attachment> getAttachments(const std::string& entity, int entityId, bool includeRemoved = false) = 0;
    virtual bool removeAttachment(int id, const std::string& reason) = 0;   // hides it; refused for receipts
    virtual std::string attachmentFullPath(const Attachment& a) = 0;          // absolute path of the stored copy

    // --- Receipts search (Αποδείξεις screen) ---
    // Conditions over what a receipt covers, combined with ALL (AND) or ANY (OR); each can be negated (NOT).
    struct ReceiptCond {
        enum Field { Client, Service, Package, Building, Method } field = Client;
        int id = -1;              // client / service / package / building id
        std::string text;         // method code for Method
        bool negate = false;
    };
    struct ReceiptQuery {
        std::vector<ReceiptCond> conds;
        bool matchAll = true;
        std::string fromDate, toDate;     // issue date, inclusive
        int status = 0;                   // 0 all, 1 issued, 2 void
        std::string number;               // substring of "A-123" / paper / bank reference / RF
        std::string text;                 // free text: number fields above OR the client's name (accent-insensitive)
        std::string kind;                 // "" all, "joint" only, "personal" only
        SortSpec sort;                    // 0 number, 1 date, 2 client, 3 method, 4 references, 5 total, 6 status, 7 kind (personal / joint); empty = newest first
    };
    virtual std::vector<Receipt> searchReceipts(const ReceiptQuery& q, int offset, int limit) = 0;   // newest first
    virtual long long countReceipts(const ReceiptQuery& q, double* total = nullptr) = 0;
    struct ReceiptLine { Payment charge; double amount = 0.0; };      // what a receipt pays, per charge
    virtual std::vector<ReceiptLine> getReceiptLines(int receiptId) = 0;
    virtual std::vector<MoneyPayment> getReceiptMoney(int receiptId) = 0;

    // --- Receipts (N payments -> 1 receipt) ---
    // issueReceipt links the given payments to one new receipt and returns its id (-1 + takeLastError()
    // on refusal). Rules: at least one payment; each one exists, is resolved (not 'future'), is a
    // collection (direction 'in') and is not already on an ISSUED receipt. total = sum of their
    // amount_paid (in cents) and must be > 0. number is the next one in r.series. rf_code is kept if
    // given (must be a valid RF) or generated from series+number. Everything happens in one transaction.
    // Once issued, the DB itself refuses to change/delete those payments' amounts, client, service or
    // receipt link, and refuses any edit of the receipt except voiding it.
    virtual int issueReceipt(const Receipt& r, const std::vector<int>& paymentIds) = 0;
    // Records payments (one, or several as one batch) AND, if `receipt` is given, their receipt -- all in one
    // transaction: either everything is saved or nothing. Returns the first new payment id, -1 on failure.
    virtual int addPaymentsWithReceipt(const std::vector<Payment>& payments, const std::string& batchLabel,
                                       const Receipt* receipt, bool receiptPerLine = false) = 0;
    // The number the next receipt of a series will get (for showing "θα εκδοθεί Α-124").
    virtual int nextReceiptNumber(const std::string& series) = 0;
    // Edits a payment (e.g. resolving a future one) and issues its receipt in the same transaction.
    virtual bool editPaymentWithReceipt(int id, const Payment& payment, const Receipt& receipt) = 0;
    // Voids an issued receipt (reason required). Its payments become free to edit or re-receipt;
    // they keep pointing at the voided receipt until they are put on a new one, so history stays.
    virtual bool voidReceipt(int id, const std::string& reason) = 0;
    virtual Receipt getReceiptById(int id) = 0;
    virtual std::vector<Receipt> getReceipts(int offset, int limit) = 0;   // newest first
    virtual std::vector<Receipt> getReceiptsForUser(int userId) = 0;
    virtual std::vector<int> getReceiptPaymentIds(int receiptId) = 0;
    virtual int getReceiptIdForPayment(int paymentId) = 0;                 // -1 = none

    // --- Ταμείο: every movement of money, in and out ---
    struct MoneyQuery {
        std::string fromDate, toDate;     // pay date, inclusive
        std::string direction;            // "", in, out
        std::string method;               // "" = any
        std::string text;                 // client / partner name, reference, notes
        int receipt = 0;                  // 0 any, 1 with an issued receipt, 2 incoming money without one
        bool oursOnly = false;            // countMoney: leave out what went into or out of the buildings' funds
    };
    virtual std::vector<MoneyPayment> pageMoney(const MoneyQuery& q, int offset, int limit) = 0;     // newest first
    virtual long long countMoney(const MoneyQuery& q, double* in = nullptr, double* out = nullptr) = 0;

    // --- Payment queries & totals in SQL (screens never load every payment into memory) ---
    struct PaymentFilter {
        std::string fromDate, toDate;        // inclusive ISO dates, "" = open
        int userId = -1, serviceId = -1, apartmentId = -1;
        std::string direction;               // "", "in", "out"
        int status = 0;                      // 0 all, 1 resolved (not 'future'), 2 future
        int owed = 0;                        // 0 any, 1 settled (resolved, balance <= 0), 2 still owed (resolved, balance > 0)
        bool missingReceipt = false;         // money came in for it but no issued receipt covers that money
        int partnerId = -1;                  // cost bills paid to this partner
        SortSpec sort;                       // findPayments only, empty = its PayOrder. columns: 0 date, 1 client, 2 service,
                                             // 3 amount, 4 paid, 5 still owed, 6 status (several keys allowed)
        double minDue = 0.0, maxDue = 0.0;   // amount_due bounds, 0 = none
        int joint = 0;                       // 0 any, 1 only shares of joint charges (κοινόχρηστα), 2 only the client's own charges
                                             // (4 of those: not from contracts, 7: only from contracts)
        int jointOpId = -1;                  // only the lines of this joint charge
        bool requireUser = false;            // only charges with a client (excludes joint-cost lines with user_id=NULL)
        bool oursOnly = false;               // leave out the buildings' fund lines (fundings, old shares and their costs); fees stay
        // Accent/case-insensitive substring filters (same matching as the search screen). `text` matches any of
        // client, service, notes, status, date, client's building address.
        std::string text, clientText, serviceText, notesText, buildingText;
    };
    // Sums in exact cents. "Resolved" = status != 'future'.
    struct MoneyTotals {
        long long count = 0;
        double collected = 0, paidOut = 0;      // resolved: amount_paid by direction
        double owedIn = 0, owedOut = 0;         // resolved: positive balance by direction
        double futureIn = 0, futureOut = 0;     // future: amount_due by direction
        double dueAll = 0, paidAll = 0;         // every matching row
    };
    enum class PayGroup { User, Service, Apartment, Day, UserService, ApartmentUser };   // ApartmentUser key: "apt|user"
    struct GroupedTotals { std::string key; MoneyTotals t; };   // key: id ("12"), date, or "user|service"
    enum class PayOrder { DateDesc, DateAsc, ResolutionDesc };
    virtual std::vector<Payment> findPayments(const PaymentFilter& f, PayOrder order, int offset, int limit) = 0;
    virtual long long countPaymentsWhere(const PaymentFilter& f) = 0;
    virtual MoneyTotals paymentTotals(const PaymentFilter& f) = 0;
    virtual std::vector<GroupedTotals> paymentTotalsBy(PayGroup group, const PaymentFilter& f) = 0;
    // Changes whenever this connection writes anything. Screens cache what they computed against it, so
    // an unchanged screen costs nothing per frame.
    virtual long long dataVersion() = 0;
    virtual std::string firstChargeDate() = 0;     // the oldest charge's date (yyyy-mm-dd), "" when there is none

    // --- Paged "phone book" pickers (dashboard filters) -------------------
    // These fetch only one page of rows at a time -- the dashboard pickers
    // never load the full users/services table just to render a filter row.
    //
    // pickerUsers:
    //   letterFilter  "" = all rows; "Α" = only names whose first char is Α
    //                 (uses LIKE '<letter>%'). Matches how the rest of the app
    //                 treats Greek text -- caller passes the exact letter form
    //                 that appears in stored data).
    //   nameSearch    substring match anywhere in full_name (LOWER-matched).
    //   reverseSort   true = Z→A, false = A→Z.
    // letters: set of starting-letter prefixes to include (OR-ed together).
    //          Empty = no letter filtering (all users).
    //          e.g. {"Α","Π"} matches names starting with Α or Π.
    virtual std::vector<User> pickerUsers(const std::vector<std::string>& letters,
                                           const std::string& nameSearch,
                                           int offset, int limit,
                                           bool reverseSort) = 0;
    virtual int pickerUsersCount(const std::vector<std::string>& letters,
                                  const std::string& nameSearch) = 0;

    // pickerServices: name substring match, always alphabetical by label.
    virtual std::vector<Service> pickerServices(const std::string& nameSearch,
                                                 int offset, int limit) = 0;
    virtual int pickerServicesCount(const std::string& nameSearch) = 0;

    // --- Audit trust ---
    // Every insert/update/delete on business tables is recorded by DATABASE TRIGGERS (not by app code),
    // as JSON snapshots, with who did it (actor) and an optional reason, in an append-only, hash-chained
    // audit_log. The actor defaults to "<os user>@<machine>"; set it to the logged-in user once logins
    // exist. The reason applies to every write until it is set again ("" = none).
    virtual void setAuditActor(const std::string& actor) = 0;
    virtual void setAuditReason(const std::string& reason) = 0;
    struct AuditCheck {
        bool ok = true;
        long long entries = 0;
        std::vector<std::string> problems;   // human-readable, Greek
    };
    // Full integrity check: audit triggers present and unmodified, hash chain unbroken, every current row
    // equal to its last audited snapshot (catches edits made with the triggers removed), daily anchors match.
    virtual AuditCheck verifyAuditLog() = 0;

    // --- Timeline / Audit ---
    // category: "business" for normal-app-flow CRUD on users/services/payments/service_users,
    // "db" for the raw SQL console (and anything else that isn't a business action).
    virtual std::vector<std::string> getTimelineActions(const std::string& dateFilter, int offset, int limit,
                                                          const std::string& category = "", bool friendly = false) = 0;
    virtual void logAction(const std::string& table, int recordId, const std::string& action, const std::string& oldData, const std::string& newData, const std::string& category = "db") = 0;
    // The business rows of the audit log, newest first (local time): what each write changed, as written by the triggers.
    // beforeId > 0: only rows older than that one (the next page); from / to (YYYY-MM-DD, local) narrow the days.
    struct AuditRow {
        long long id = 0; std::string at, actor, table, action, oldData, newData, reason; int recordId = -1;
    };
    virtual std::vector<AuditRow> auditRows(long long beforeId, int limit, const std::string& from = "", const std::string& to = "") = 0;

    // --- Metrics ---

    // --- Notes (standalone scratchpad, not tied to users/services/payments) ---
    virtual std::vector<Note> getAllNotes() = 0;
    virtual bool addNote(const Note& note) = 0;
    virtual bool editNote(int id, const Note& note) = 0;
    virtual bool removeNote(int id) = 0;
    // --- The calendar: until today what happened (payments and charges), from today on the contracts (installments, start, end).
    // What anybody owes is never here. The notes' reminders are added by the screen. Both days included. ---
    struct CalendarEvent { std::string date, kind, title, detail; double amount = 0.0; int ref_id = -1, user_id = -1, bill_id = -1, building_id = -1; };    // bill_id / building_id: a charge that is a building's month
                           // kind: pay_in, charge, installment, contract_start, contract_end; ref_id: the payment / charge / contract
    virtual std::vector<CalendarEvent> getCalendarEvents(const std::string& from, const std::string& to) { (void)from; (void)to; return {}; }

    // --- Backup ---
    virtual bool exportAllTablesToCSV(const std::string& folder) = 0;
    // --- Going back in time (Rewind.inc). afterId: an entry of the audit log; «as things were right after it». What changed since
    // comes in groups that do not depend on each other; only the chosen ones go back, all or nothing, and that is logged too. ---
    struct RewindPart { std::string table; int added = 0, removed = 0, changed = 0; };
    struct RewindGroup { std::string key, kind, title, first, last; int added = 0, removed = 0, changed = 0; std::vector<RewindPart> parts; };   // kind: building | user | store | partners | catalog | notes
    struct RewindResult { bool ok = false; std::string error; int removed = 0, restored = 0, changed = 0; std::vector<std::pair<std::string, std::string>> kept; };   // kept: table, name (still needed by the rest)
    virtual std::vector<RewindGroup> rewindGroups(long long /*afterId*/) { return {}; }
    virtual RewindResult rewindTo(long long /*afterId*/, const std::vector<std::string>& /*keys*/, bool /*tryOnly*/, const std::string& /*reason*/) { return {}; }
    // --- Backups: the copies of this database, and one of them (or any file) made the open database (then start again) ---
    struct BackupInfo { std::string path, name, lastChange; long long bytes = 0; int version = 0, clients = 0, charges = 0; bool ok = false; };
    virtual std::vector<BackupInfo> listBackups() { return {}; }
    virtual BackupInfo inspectBackup(const std::string& /*path*/) { return {}; }
    virtual bool restoreBackup(const std::string& /*path*/, std::string& /*safetyCopy*/) { return false; }

    // --- Raw View (paginated) ---
    virtual std::vector<std::vector<std::string>> getPaginatedData(const std::string& table, int offset, int limit) = 0;
    virtual std::vector<std::string> getTableColumns(const std::string& table) = 0;
    virtual int getRowCount(const std::string& table) = 0;

    struct JointServiceSummary {
        Service service;
        std::vector<User> users;
        std::vector<double> userTotalPaid;   // per user, total paid for this service (any direction)
        std::vector<double> userTotalDue;    // per user, total due for this service (any direction)
        double totalDue, totalPaid;
        // Direction-aware net, e.g. a bill paid on the clients' behalf (direction='out')
        // then collected back from them (direction='in') -- what should trend to zero.
        std::vector<double> userNet;         // per user: paidOut - collected
        double totalNet = 0.0;
    };
    virtual std::vector<JointServiceSummary> getJointServices() = 0;   // legacy: services shared by several clients

    // --- Installment plans (δόσεις) ---
    // A charge (a service, or a package's services) split into N installments every month/week. All lines are one
    // batch; installments not paid yet are 'future' charges with their due date as resolution date.
    // receiptMode "end": ONE receipt, issued automatically when the last installment is paid, covering all the money
    // of the plan (a receipt can only be for money received). "each": every installment gets its own receipt.
    struct PaymentPlan {
        int id = -1, batch_id = -1, installments = 0;
        std::string every, receipt_mode, label, created_at;
        double total = 0.0, paid = 0.0;
        int paidInstallments = 0;          // installments with nothing left to pay
        int receipt_id = -1;               // "end" mode: the receipt once issued
    };
    // lines: every charge of every installment, already dated (see the dialog). firstReceipt: receipt for money paid
    // now, used in "each" mode (in "end" mode only its method is kept on the money). Returns the plan id or -1.
    virtual int addInstallmentPlan(const std::vector<Payment>& lines, const std::string& label, int installments,
                                   const std::string& every, const std::string& receiptMode, const Receipt* firstReceipt) = 0;
    virtual PaymentPlan getPlanForBatch(int batchId) = 0;           // id -1 = the batch is not a plan

    // --- Paged lookups (everything assumes millions of rows: search + offset/limit in SQL) ---
    // text is matched accent/case-insensitively; sortCol/asc pick the ORDER BY.
    virtual std::vector<Building> pageBuildings(const std::string& text, int offset, int limit) = 0;   // address, area, ΤΚ, ΑΦΜ
    virtual int countBuildings(const std::string& text) = 0;
    struct PackageRow { MasterService pkg; int components = 0; double total = 0.0, totalCost = 0.0; std::string parts; };   // parts: "Α (10,00), Β (5,00)"
    // sort columns: 0 name, 1 services count, 2 total price, 3 total cost to us
    virtual std::vector<PackageRow> pagePackages(const std::string& text, const SortSpec& sort, int offset, int limit) = 0;   // sort columns: 0 name, 1 services, 2 total (several keys allowed)
    virtual int countPackages(const std::string& text) = 0;
    virtual std::vector<JointService> pageJointCatalog(const std::string& text, int offset, int limit, const SortSpec& sort = {}) = 0;   // sort columns: 0 name, 1 notes
    virtual int countJointCatalog(const std::string& text) = 0;
    // Joint charges, newest first by default. sortCol: 0 date, 1 building, 2 label, 3 kind, 4 total, 5 paid, 6 remaining,
    // 7 completion %, 8 charged, 9 excluded. text: label / building address. totals (optional): sum of total / paid.
    virtual std::vector<JointOp> pageJointOps(int buildingId, const std::string& text, const SortSpec& sort, int offset, int limit, bool onlyOpen = false,
                                              const std::vector<int>& serviceIds = {}, const std::string& fromDate = "", const std::string& toDate = "") = 0;
    virtual int countJointOps(int buildingId, const std::string& text, double* total = nullptr, double* paid = nullptr, bool onlyOpen = false,
                              const std::vector<int>& serviceIds = {}, const std::string& fromDate = "", const std::string& toDate = "") = 0;   // onlyOpen: not fully collected yet
    // Clients who bought services of a package. show: 0 all, 1 whole package, 2 part. sortCol: 0 name, 1 services, 3 charged,
    // 4 paid, 5 remaining.
    struct PackageBuyer { int user_id = -1; std::string name, parts; int count = 0; double due = 0, paid = 0; };
    // The clients living now in a building's apartments (for charging a building).
    virtual std::vector<User> getBuildingResidents(int buildingId) = 0;
    // Διαχείριση: the buildings we manage as their διαχειριστής (active ones, by address). Only these get κοινόχρηστα.
    virtual std::vector<int> getManagedBuildings() = 0;
    virtual bool isBuildingManaged(int buildingId) = 0;
    virtual bool setBuildingManaged(int buildingId, bool on) = 0;     // ending keeps the history; starting again re-opens it

    // --- Ταμείο πολυκατοικίας: the building's own money (ledger, only added to) ---
    // kind: contribution (εισφορά ενοίκου), collection (ένοικος πλήρωσε μερίδιο κοινοχρήστου), expense (έξοδο κτιρίου),
    // our_bill (πληρωμή λογαριασμού μας από το ταμείο), opening (αρχικό υπόλοιπο), correction (διόρθωση / αναίρεση).
    // Moves of money on κοινόχρηστα are written by the database itself; the calls below add the rest.
    struct FundMove {
        int id = -1, building_id = -1;
        std::string date, direction, kind, description, payee, created_at;
        std::string note;           // our comment: what we did and why
        double amount = 0;
        int user_id = -1, apartment_id = -1, partner_id = -1, payment_id = -1, charge_id = -1, joint_op_id = -1;
        // read-only
        std::string who;            // resident / partner / payee
        std::string apartment;      // the apartment's label
        // «Ποιος»: our own update (added / taken out), the apartment that paid, or the building that paid as one; once that
        // month is analysed into the apartments, the apartments that had given the money. Worked out on reading, never stored.
        std::string payer;
        int receipt_id = -1;        // the receipt of the payment, if any
        double balance = 0;         // the fund right after this move
    };
    // --- Ένοικοι (residents): a stay of a person in an apartment of a building we manage. Never a client. ---
    struct Resident {
        int id = -1, user_id = -1, apartment_id = -1;
        std::string full_name, phone, email, start_date, end_date, note, created_at;
        // read-only
        int building_id = -1; std::string apartment, building;
        int legacy_user_id = -1;       // his old client record carrying κοινόχρηστα from before residents were separate
        double exit_owed = 0;          // what he still owed the day he left
        bool active() const { return end_date.empty(); }
    };
    // a building's residents (current ones, or everyone who ever lived there), by apartment then start
    virtual std::vector<Resident> getResidents(int buildingId, bool includeEnded) = 0;
    virtual std::vector<Resident> getResidentStays(int userId) = 0;          // every stay of one accounting record, newest first
    virtual Resident getResidentById(int id) = 0;
    // the resident behind any record that carries his money (his own, or his old client record): his accounting user, -1 = none
    virtual int residentUserFor(int anyUserId) = 0;
    // A new stay. reuseOf > 0: the same person again (his previous stay's record keeps his history). Returns the stay id.
    virtual int addResident(const Resident& r, int reuseOf = -1) = 0;
    virtual bool endResident(int id, const std::string& endDate) = 0;        // moved out / stopped
    virtual bool editResident(int id, const std::string& name, const std::string& phone, const std::string& email, const std::string& note) = 0;
    // what one resident put into / took from his building's fund, newest first
    virtual std::vector<FundMove> residentFundMoves(int userId) = 0;

    // --- Διαχείριση lists: one page at a time, sorted in the database (several keys allowed) ---
    // The fund as ACTIONS (a funding, an expense, our fee, an opening balance...), each with what it moved and the fund after it.
    struct FundActionRow {
        int opId = -1, moveId = -1;
        std::string date, opKind, moveKind, label, note;
        double in = 0, out = 0, balance = 0;      // in / out of the fund, the fund after it
        double charged = 0, collected = 0;        // what residents were charged for it and paid so far
    };
    // sort: 0 date, 1 kind, 2 reason, 3 comment, 4 fund before, 5 amount, 6 fund after, 7 completion
    virtual std::vector<FundActionRow> pageFundActions(int buildingId, const SortSpec& sort, int offset, int limit) = 0;
    virtual int countFundActions(int buildingId) = 0;
    // Shares of one action (opId > 0) or of some people (userIds), each with paid (paidc) and the action's total.
    // sort: 0 date, 1 reason, 2 resident, 3 apartment, 4 action total, 5 share, 6 paid, 7 owed
    virtual std::vector<JointShare> pageShareRows(int opId, const std::vector<int>& userIds, const SortSpec& sort, int offset, int limit) = 0;
    virtual int countShareRows(int opId, const std::vector<int>& userIds) = 0;
    // their sums, split: the fund's (fundings, expenses) and our management fees
    struct ShareTotals { double fundCharged = 0, fundPaid = 0, feeCharged = 0, feePaid = 0; };
    virtual ShareTotals shareTotals(int opId, const std::vector<int>& userIds) = 0;
    // Apartments with their CURRENT residents (empty ones too), or the PREVIOUS residents of the building.
    // sort: 0 apartment, 1 name, 2 phone, 3 email, 4 from, 5 until, 6 owes now
    struct AptResidentRow { int apartment_id = -1; std::string apartment; Resident r; double owed = 0, owedMonth = 0; std::string extra_json; };      // owedMonth: of it, for the month still active (the rest is owed to the fund)      // extra_json: the apartment's
    virtual std::vector<AptResidentRow> pageAptResidents(int buildingId, bool previous, const std::string& text, const SortSpec& sort, int offset, int limit) = 0;
    virtual int countAptResidents(int buildingId, bool previous, const std::string& text) = 0;
    // Our management fees (every building). sort: 0 date, 1 building, 2 reason, 3 charged, 4 collected, 5 left
    virtual std::vector<JointOp> pageFees(const std::string& fromDate, const std::string& toDate, const SortSpec& sort, int offset, int limit) = 0;
    virtual int countFees(const std::string& fromDate, const std::string& toDate, double* charged = nullptr, double* collected = nullptr) = 0;
    // The buildings we manage with their client details and their fund.
    // sort: 0 code, 1 address, 2 ΑΦΜ, 3 phone, 4 email, 5 special code, 6 apartments, 7 fund, 8 residents owe
    struct ManagedRow { int building_id = -1, user_id = -1; std::string address, afm, phone, email, special_code; int apartments = 0; double fund = 0, owed = 0;
                        double initialFund = 0;   // the «Αρχικό υπόλοιπο» moves (what the fund had when we took the building)
                        double fee = -1; };       // our payment in its latest month (-1 = none logged yet)
    virtual std::vector<ManagedRow> pageManagedBuildings(const std::string& text, const SortSpec& sort, int offset, int limit) = 0;
    virtual int countManagedBuildings(const std::string& text) = 0;

    // ---- one month of a building ('YYYY-MM'), exact to the day: the fund's month and each resident's month ----
    // The fund: what it had and what residents owed it at the month's start and end (owed: charged before the day minus
    // paid before it), and the month's items: each expense with its cost (and its split, if any), each funding, each of
    // our fees (ours: never in the fund), with what was charged and what had been paid of it by the month's end.
    struct MonthItem {                                               // kind: expense | funding | fee | correction
        int opId = -1, moveId = -1; std::string date, kind, label;
        double cost = 0;                                             // expense: what it cost the fund; correction: signed amount
        double shared = 0;                                           // expense: how much of it was shared among residents (information)
        double charged = 0, paid = 0, paidIn = 0;                    // charged to residents; paid of it by the month's end / within the month
    };
    struct MonthFund {
        double fundStart = 0, owedStart = 0, fundEnd = 0, owedEnd = 0;   // the fund, and what residents owed it
        double feeOwedStart = 0, feeOwedEnd = 0;                         // what residents owed us (fees)
        double otherIn = 0, otherOut = 0;                                // opening balance / corrections in the month
        double priorPaidIn = 0, feePriorPaidIn = 0;                      // paid in the month for what earlier months charged (fund / our fees)
        std::vector<MonthItem> items;                                    // expenses, then fundings, then fees
    };
    virtual MonthFund monthFund(int buildingId, const std::string& ym) = 0;
    // The residents: every action of the month as a column; per resident and apartment his share of each and what he had
    // paid of it by the month's end; what he still owed from earlier months at the month's end; what he paid in the month.
    struct MonthOp { int id = -1; std::string date, kind, label; double total = 0; };
    struct MonthPerson {
        int person = -1, apartment_id = -1;                        // person = his accounting record (resident user)
        std::string name, apartment, start, end;                   // his stay in that apartment
        double prevFund = 0, prevFee = 0, paidInMonth = 0;
        double prevOld = 0;            // of prevFund: old expenses charged on to the residents before expenses stopped being charged
    };
    struct MonthCell { int person = -1, apartment_id = -1, op = -1; double charged = 0, paid = 0; };
    struct MonthResidents { std::vector<MonthOp> ops; std::vector<MonthPerson> people; std::vector<MonthCell> cells; };
    virtual MonthResidents monthResidents(int buildingId, const std::string& ym) = 0;

    virtual double getFundBalance(int buildingId) = 0;
    struct FundTotals { double in = 0, out = 0, contributions = 0, collections = 0, expenses = 0, ourBills = 0; };
    virtual FundTotals getFundTotals(int buildingId) = 0;
    // newest first, with the balance after each; expensesOnly: only what went out for the building (expenses, our bills)
    virtual std::vector<FundMove> pageFundMoves(int buildingId, int offset, int limit, bool expensesOnly = false) = 0;
    virtual int countFundMoves(int buildingId, bool expensesOnly = false) = 0;
    virtual FundMove getFundMove(int id) = 0;              // with the balance after it
    // Money out of the fund that is not a κοινόχρηστο's cost (ΔΕΗ, a repair...): to a partner and/or a named payee.
    // description = the reason (short), note = our comment. jointOpId: the κοινόχρηστο that charges this expense on to
    // the residents (their shares come back into the fund as they pay), -1 = paid from the fund only.
    virtual int fundExpense(int buildingId, double amount, const std::string& date, const std::string& description, int partnerId, const std::string& payee,
                            const std::string& note = "", int jointOpId = -1) = 0;
    // An expense with its split among the residents: for information only (whose part it was), nobody comes to owe.
    // Shares (apartment, user, amount) must add up to the amount; none = not split. Together or not at all.
    virtual int fundExpenseShared(int buildingId, double amount, const std::string& date, const std::string& description,
                                  const std::string& note, const std::vector<JointShare>& shares) = 0;
    virtual std::vector<JointShare> getExpenseShares(int moveId) = 0;
    // Opening balance or a correction: a signed amount (+ in, - out), reason required.
    virtual int fundAdjust(int buildingId, double signedAmount, const std::string& date, const std::string& description, bool opening) = 0;
    // Pays (all or part of) one of OUR bills to the building's client from the building's fund: money in for us on that
    // bill (payment, no receipt to a resident) and the same amount out of the fund, together or not at all.
    virtual int fundPayOurBill(int buildingId, int chargeId, double amount, const std::string& date) = 0;
    virtual std::string getPackageLabel(int pkgId) = 0;                 // "" if none
    virtual JointService getJointServiceById(int id) = 0;               // id -1 if none

    // --- Offers (προσφορές) ---
    virtual std::vector<Offer> getOffers() = 0;                                    // all, newest first, with uses
    virtual int saveOffer(const Offer& o) = 0;                                     // insert (id -1) or update; id or -1
    virtual bool cancelOffer(int id, const std::string& reason) = 0;               // reason required
    // active offers that fit a charge: the client (or everyone), the service or package (or all), and the date
    // active offers for a client (his own and the ones for everyone) that have not ended by `date`, soonest end first
    virtual std::vector<Offer> getClientOffers(int userId, const std::string& date) = 0;
    virtual std::vector<Offer> findOffers(int userId, int serviceId, int packageId, const std::string& date) = 0;

    // --- Report queries ---
    struct MethodTotal { std::string method; long long count = 0; double total = 0.0, receipted = 0.0; };
    // money received (direction in) between two dates (inclusive, "" = open), per payment method
    struct DebtRow { int user_id = -1; double upTo30 = 0, upTo90 = 0, over90 = 0, total = 0; std::string oldest; };
    // what each client still owes (resolved, collections, balance > 0) by age of the charge on `asOf`

    // --- Κοινόχρηστα: a cost split across a collection of apartments (see models/Joint.h) ---
    virtual std::vector<JointService> getJointCatalog(bool includeInactive = false) = 0;
    virtual int addJointService(const Service& s, const std::string& kind) = 0;            // new id or -1
    virtual bool editJointService(int id, const Service& s, const std::string& kind, bool active) = 0;
    // Saves the operation, its shares (included and excluded) and one charge per included share and line,
    // all or nothing. Refused unless: total > 0, the lines add up to the total, at least one share is
    // included, included shares have a client and a positive amount and add up to the total exactly (cents),
    // and every excluded share has a reason. Returns the new operation id, -1 + takeLastError() otherwise.
    // costTotal > 0: what the job cost US (paid out at once). It is recorded as paid-out lines in a batch of its own,
    // whose id is kept in the operation's params ("cost_batch"); the lines are spread over `lines` by their totals.
    virtual int chargeJoint(const JointOp& op, const std::vector<JointLine>& lines, const std::vector<JointShare>& shares,
                            double costTotal = 0.0, int costPartnerId = -1, double costPaid = -1.0, const Receipt* receipt = nullptr) = 0;
    virtual double getJointOpCost(int opId) = 0;     // what the operation cost us (0 = not recorded)
    virtual std::vector<JointOp> getJointOps(int buildingId, int offset, int limit) = 0;    // buildingId -1 = all, newest first
    virtual int countJointOps(int buildingId) = 0;
    virtual JointOp getJointOpById(int id) = 0;
    virtual std::vector<JointShare> getJointShares(int opId) = 0;
    virtual std::vector<int> getJointOpCharges(int opId) = 0;
    // A client's (userId) or an apartment's (apartmentId) shares across all joint charges, newest first,
    // excluded ones too. Pass -1 for the side you don't filter on.


    // --- What things cost US (service default cost, per-charge cost lines) and the profit figures ---
    // A charge may come with a cost: a paid-out line (direction "out") of the same client and service, recorded in the
    // same action. Profit = what we charge - what it cost us. Everything is before taxes.
    virtual double getServiceCost(int serviceId) = 0;                   // default cost, 0 = not set
    virtual bool setServiceCost(int serviceId, double cost) = 0;        // 0 clears it
    // the partner who does a service (-1 none): the service is tied to him; what he is owed comes later (Εκκαθάριση)
    virtual int getServicePartner(int serviceId) { (void)serviceId; return -1; }
    virtual bool setServicePartner(int serviceId, int partnerId) { (void)serviceId; (void)partnerId; return false; }
    virtual bool setServiceSettled(int serviceId, bool settled) { (void)serviceId; (void)settled; return false; }
    // the partner a charge names (-1 none): only a tag now, we owe him nothing from it
    virtual int getChargePartner(int chargeId) { (void)chargeId; return -1; }
    virtual bool setChargePartner(int chargeId, int partnerId) { (void)chargeId; (void)partnerId; return false; }
    // partners by name for a search box (never the whole list): at most `limit`
    virtual std::vector<std::pair<int, std::string>> findPartners(const std::string& text, int limit) { (void)text; (void)limit; return {}; }
    // the same search a page at a time (a picker never loads every partner): what a line shows of each
    struct PartnerHit { int id = -1; std::string name, trade, phone, afm, email; };
    virtual std::vector<PartnerHit> pagePartnerHits(const std::string& text, int offset, int limit) { (void)text; (void)offset; (void)limit; return {}; }
    virtual int countPartnerHits(const std::string& text) { (void)text; return 0; }
    // Money relations with the business partners: what we paid / still owe each of them for the jobs of our costs.
    // jobs/cost/paid are limited to the dates (charge dates, "" = open); owedNow is everything still unpaid, any date.
    struct PartnerStat { int partner_id = -1; std::string name, trade, lastJob; bool active = true; int jobs = 0; double cost = 0, paid = 0, owedNow = 0; };
    virtual std::vector<PartnerStat> partnerStats(const std::string& fromDate, const std::string& toDate) = 0;
    // Every cost line paid to a partner (partnerId <= 0 = all partners), newest first. A cost of a joint charge carries
    // the joint operation it belongs to (jointOpId / jointLabel); a cost of a client's service carries the client.
    struct PartnerJob {
        int charge_id = -1, partner_id = -1; std::string partner, date, service, client, status, notes;
        double amount = 0, paid = 0, balance = 0;
        int jointOpId = -1; std::string jointLabel;
        std::string kind;                 // "joint" | "package" | "service": what the cost belonged to
    };
    // sort columns: 0 date, 1 partner, 2 service, 3 for whom, 4 amount, 5 paid, 6 still owed, 7 kind (several keys allowed)
    // kind: 0 all, 1 the clients' own services (and packages), 2 joint charges
    virtual std::vector<PartnerJob> partnerJobs(int partnerId, const std::string& fromDate, const std::string& toDate, const SortSpec& sort, int offset, int limit, int kind = 0, bool owedOnly = false, bool noDocOnly = false) = 0;
    virtual int countPartnerJobs(int partnerId, const std::string& fromDate = "", const std::string& toDate = "", int kind = 0, bool owedOnly = false, bool noDocOnly = false) = 0;
    // A client's own services (not their parts of joint charges), one row per charge, with what they paid and what it cost us.
    // sort columns: 0 date, 1 service, 2 charged, 3 paid, 4 owed, 5 our cost, 6 paid on our cost, 7 profit (several keys allowed)
    struct ClientChargeRow {
        int charge_id = -1; std::string date, service, status, offerName, client, partner;
        double due = 0, paid = 0, balance = 0, cost = 0, costPaid = 0;
        bool contract = false;           // an installment of a contract (Σύμβαση)
        std::string from, fromName;      // «Υπηρεσία» / «Μέρος πακέτου» / «Μέρος σύμβασης», and that package's or contract's name
        double profit() const { return due - cost; }
    };
    // every charge that names this partner (newest first): what he took part in
    virtual std::vector<ClientChargeRow> partnerTaggedCharges(int partnerId, const std::string& fromDate, const std::string& toDate) { (void)partnerId; (void)fromDate; (void)toDate; return {}; }
    // userId 0 = every client; serviceIds limits to those services (a service, or the services of a package)
    virtual std::vector<ClientChargeRow> pageClientCharges(int userId, const std::string& fromDate, const std::string& toDate, const SortSpec& sort, int offset, int limit, const std::vector<int>& serviceIds = {}) = 0;
    virtual int countClientCharges(int userId, const std::string& fromDate, const std::string& toDate, const std::vector<int>& serviceIds = {}) = 0;
    // What one service (serviceId > 0) or one package (packageId > 0) brought in: a service's every charge, a package's sales
    // (its lines, «Πακέτο: ...»). withContracts: also the installments of contracts made for it (a contract for a package,
    // or any contract that includes the service).
    // The clients charged most recently (by the date of their latest charge that is due, not counting what is only scheduled):
    // (client id, that date), newest first. Residents and former clients are left out.
    virtual std::vector<std::pair<int, std::string>> recentChargedClients(int limit) = 0;
    // The charges "of a period" for the home page: dated in it, or that received money in it (paid early or late)
    virtual std::vector<ClientChargeRow> entityCharges(int serviceId, int packageId, const std::string& fromDate, const std::string& toDate, bool withContracts) = 0;
    // The money side of one charge: what it brought in and what it cost us, paid to whom (a service can have several cost lines).
    // For a client's service: its cost lines (same action, same service); for a joint share: the operation's cost lines;
    // for a cost line: itself and the income line it belongs to.
    struct ChargeEconomics { int incomeChargeId = -1; double incomeDue = 0, incomePaid = 0; std::vector<PartnerJob> costs; double costDue() const { double s = 0; for (auto& c : costs) s += c.amount; return s; } double costPaid() const { double s = 0; for (auto& c : costs) s += c.paid; return s; } };
    virtual ChargeEconomics chargeEconomics(int chargeId) = 0;
    // Shares of joint charges of one client (userId > 0) or one apartment (apartmentId > 0), by charge date. onlyOpen: shares
    // still owed by the resident OR with a cost we still owe -- completed ones are not listed. sort columns: 0 date, 1 charge,
    // 2 resident, 3 building total, 4 share, 5 paid, 6 owed.
    virtual std::vector<JointShare> pageShares(int userId, int apartmentId, const std::string& fromDate, const std::string& toDate, bool onlyOpen, const SortSpec& sort, int offset, int limit) = 0;
    virtual int countShares(int userId, int apartmentId, const std::string& fromDate, const std::string& toDate, bool onlyOpen) = 0;
    // The viewer of a service / package: its clients (own, not joint charges), what it brought and cost, and who we paid for it.
    // sort columns: 0 client, 1 charges, 2 services, 3 charged, 4 paid, 5 owed, 6 our cost, 7 profit
    struct EntityClientRow { int user_id = -1; std::string name; int charges = 0, services = 0; double due = 0, paid = 0, balance = 0, cost = 0, costPaid = 0; double profit() const { return due - cost; } };
    virtual std::vector<EntityClientRow> entityClients(const std::vector<int>& serviceIds, const std::string& fromDate, const std::string& toDate, const SortSpec& sort, int offset, int limit) = 0;
    virtual int countEntityClients(const std::vector<int>& serviceIds, const std::string& fromDate, const std::string& toDate) = 0;
    virtual std::vector<PartnerStat> entityPartners(const std::vector<int>& serviceIds, const std::string& fromDate, const std::string& toDate) = 0;
    struct HomeFigures;
    struct HomeFigures {
        long long charges = 0;                  // income charges in the range
        double charged = 0, collected = 0;      // income: charged / already received
        double owed = 0;                        // income still owed (balance of those charges)
        double cost = 0, costPaid = 0;          // cost lines (paid-out charges): cost / already paid
        // of the above: what is still open on scheduled bills (status 'future', not due yet). Owed NOW = owed - scheduledIn
        double scheduledIn = 0, scheduledOut = 0;
        double profit() const { return charged - cost; }          // before anything is collected
        double cashProfit() const { return collected - costPaid; }
    };
    // scope 0 = the clients' own services, 1 = the buildings (joint charges); dates are charge dates, inclusive, "" = open.
    virtual HomeFigures homeFigures(int scope, const std::string& fromDate, const std::string& toDate) = 0;
    struct CashNow {                            // the whole business, not limited by dates
        double moneyIn = 0, moneyOut = 0;       // money actually received / paid out
        double owedIn = 0, owedOut = 0;         // still to receive / still to pay
        double net() const { return moneyIn - moneyOut; }
        double expected() const { return net() + owedIn - owedOut; }
    };
    virtual CashNow cashNow() = 0;
    // charged / collected / owed and our cost for some services, for the joint charges (joint = true) or the clients' own
    virtual HomeFigures entityFigures(const std::vector<int>& serviceIds, bool joint, const std::string& fromDate, const std::string& toDate) = 0;
    // Clients with open charges of their OWN services (joint shares are the building's business). sort columns:
    // 0 name, 1 owing, 2 open charges, 3 oldest charge.
    struct ClientOwing { int user_id = -1; std::string name; double owing = 0; int openCharges = 0; std::string oldest; };
    virtual std::vector<ClientOwing> pageClientOwings(const std::string& text, const SortSpec& sort, int offset, int limit, bool joint = false) = 0;
    virtual int countClientOwings(const std::string& text, double* total = nullptr, bool joint = false) = 0;
    // How well each client pays and what we make on them (Προσφορές). One row per client with any resolved charge.
    // *Client = their own services, *Joint = their shares of joint charges (κοινόχρηστα). Days are charge date -> date the
    // charge was fully paid, weighted by the amount; a charge not fully paid does not count toward the days.
    struct QualityRow {
        int user_id = -1; std::string name;
        double income = 0, cost = 0;                  // own services: charged, and what it cost us
        double paidAmtClient = 0, daysClient = 0;     // fully paid own charges: amount, amount-weighted sum of days
        double paidAmtJoint = 0, daysJoint = 0;       // same for joint shares
        double openClient = 0, openJoint = 0;         // still owed
        double overdueClient = 0, overdueJoint = 0;   // of that, charged more than 30 days ago (late)
        // the payment score, plain: of every euro that should have been paid by now (paid, or open for more than 30 days),
        // how many were paid within 30 days of the charge. score = 100 * onTime / due
        double onTimeClient = 0, dueClient = 0, onTimeJoint = 0, dueJoint = 0;
        static double OnTime(double onTime, double due) { return due > 0.005 ? 100.0 * onTime / due : -1.0; }
        double incomeJoint = 0;                       // what they were charged as their parts of joint charges
        // Payment speed index, 0-100, per block: every payment made on a charge counts with its OWN amount and delay
        // (weight 2^(-days/30): paid at once = 1, after a month = 1/2...), and what is still unpaid counts as if it were
        // paid 30 days from today. index = 100 * sum(amount * weight) / sum(amount), over ALL payments, not an average of averages.
        double idxNumClient = 0, idxDenClient = 0, idxNumJoint = 0, idxDenJoint = 0;
        static double Index(double num, double den) { return den > 0.005 ? 100.0 * num / den : -1.0; }   // -1 = nothing to rate
        int chargesClient = 0, chargesJoint = 0;
    };
    // userId 0 = every client; dates (charge dates, inclusive, "" = open) limit what is rated
    virtual std::vector<QualityRow> clientQuality(int userId = 0, const std::string& fromDate = "", const std::string& toDate = "") = 0;
    // The residents of the buildings we manage, rated like clients: per resident and building, what he was charged for
    // the fund (fundings, old charged expenses) and in our fees, what is still open, and the same payment speed index.
    // A share charged to his old client record counts as his.
    struct ResidentQualityRow {
        int building_id = -1, user_id = -1; std::string name, building, apartment; bool active = false;
        double fundCharged = 0, fundOpen = 0, feeCharged = 0, feeOpen = 0, idxNum = 0, idxDen = 0;
        double fundOverdue = 0, feeOverdue = 0;       // open and charged more than 30 days ago (late)
        double delayNum = 0, delayDen = 0;            // days late weighted by amount: paid (when paid), unpaid (so far)
        double AvgDelay() const { return delayDen > 0.005 ? delayNum / delayDen : -1.0; }
        double onTime = 0, due = 0;                   // the payment score, as for clients: 100 * onTime / due
    };
    virtual std::vector<ResidentQualityRow> residentQuality(const std::string& fromDate = "", const std::string& toDate = "") = 0;

    // --- Συνεργάτες (people who do jobs) ---
    // sort columns: 0 name, 1 trade, 2 phone, 3 email, 4 active
    virtual std::vector<Partner> pagePartners(const std::string& text, bool activeOnly, const SortSpec& sort, int offset, int limit) = 0;
    virtual int countPartners(const std::string& text, bool activeOnly) = 0;
    virtual int savePartner(const Partner& p) = 0;        // insert (id -1) or update; the id, or -1 (+ takeLastError())
    virtual bool removePartner(int id) = 0;               // hides the partner (his jobs stay); see the archive
    struct PartnerRow { Partner p; int jobs = 0; double owed = 0; std::string last; };
    // Partners with their figures, one page at a time (the "#-1" line for payments with no partner included).
    // sort columns: 0 name, 1 trade, 2 phone, 3 email, 4 jobs, 5 owed now, 6 last job
    virtual std::vector<PartnerRow> pagePartnerRows(const std::string& text, const SortSpec& sort, int offset, int limit) = 0;
    virtual int countPartnerRows(const std::string& text) = 0;

    // --- Εκκαθάριση με συνεργάτη: a job charged «χωρίς κόστος τώρα» is tied to a partner with a split (his %, the ΦΠΑ) and
    //     cost lines; nothing is owed to him until an Εκκαθάριση over the jobs the clients paid in full (see src/Settle.h).
    //     Applying it puts what we owe him in the books (one paid-out line per job, paid as any partner cost); closing
    //     it freezes it for good. The other way (the cost paid to the partner when charging) stays as it is.
    // a deduction (κράτηση): products, our workers, fees... applied at one of three places (src/Settle.h)
    struct SettleCost { int id = -1; std::string reason; double amount = 0; std::string stage = "before_split"; int item_id = -1; };   // before_vat | before_split | after_split; item_id: the store's product it stands for
    struct SettleOffer { int item_id = -1; std::string label; };      // a product the job took from the store («Υγρό x 3»): only suggested, it has no price here
    struct SettleTerms { int charge_id = -1, partner_id = -1; double partner_pct = 0, vat_rate = 24;
                         int job_id = -1, contract_id = -1, service_id = -1;   // the job (a plain one has its charge's id); contract_id > 0: one service of a contract that is over
                         std::vector<SettleCost> costs; std::vector<SettleOffer> offers; };
    struct SettleRow {
        int job_id = -1, charge_id = -1, user_id = -1, service_id = -1, contract_id = -1, settlement_id = -1;
        std::string service, client, kind, kindLabel;     // kind: service | package | contract | plan (installments)
        std::string charge_date, paid_on, settled_on, status;
        double gross = 0, paid = 0, balance = 0, partner_pct = 0, vat_rate = 24, ded_before_vat = 0, ded_before_split = 0, ded_after_split = 0;
        bool fullyPaid = false;
        std::vector<SettleCost> costs;
        std::vector<SettleOffer> offers;
    };
    // the products a job took that no deduction stands for yet
    static std::vector<SettleOffer> settleOffersLeft(const std::vector<SettleOffer>& offers, const std::vector<SettleCost>& costs) {
        std::vector<SettleOffer> left; for (auto& o : offers) { bool in = false; for (auto& c : costs) in = in || c.item_id == o.item_id; if (!in) left.push_back(o); } return left; }
    struct Settlement { int id = -1, partner_id = -1, lines = 0; std::string settle_date, cutoff_rule, status, created_at, closed_at, notes;
                        double gross = 0, vat = 0, payable = 0, profit = 0; };
    // suggested split of a service (pct < 0: none set)
    virtual bool getServiceSplit(int serviceId, double& partnerPct, double& vatRate) = 0;
    virtual bool setServiceSplit(int serviceId, double partnerPct, double vatRate) = 0;     // pct < 0 removes it
    virtual bool setSettleTerms(const SettleTerms& t) = 0;        // a charge's partner, split and deductions (refused once settled)
    virtual SettleTerms getSettleTerms(int jobId) = 0;           // job_id -1: there is none
    // the jobs tied to this partner (settled ones too when asked), oldest first
    virtual std::vector<SettleRow> settleRows(int partnerId, bool includeSettled) = 0;
    // cutoffRule "charge" (the charge's date) or "paid" (the day it was paid in full). The new Εκκαθάριση's id, or -1.
    virtual int applySettlement(int partnerId, const std::vector<int>& jobIds, const std::string& settleDate, const std::string& cutoffRule, const std::string& notes) = 0;
    virtual std::vector<Settlement> getSettlements(int partnerId) = 0;
    // one Εκκαθάριση line by line: the job as it was (service, client, charge, what the client paid) and how it was split
    struct SettlementLine { int charge_id = -1, cost_charge_id = -1; std::string service, client, charge_date, cutoff_date;
                            double charged = 0, client_paid = 0, gross = 0, net = 0, vat = 0, ded_before_vat = 0, ded_before_split = 0, ded_after_split = 0,
                                   partner_pct = 0, vat_rate = 0, partner_share = 0, partner_vat = 0, payable = 0, our_profit = 0; };
    virtual std::vector<SettlementLine> getSettlementLines(int settlementId) { (void)settlementId; return {}; }
    // the partner's cost lines that an Εκκαθάριση put in the books: cost charge id -> (Εκκαθάριση id, its date)
    virtual std::map<int, std::pair<int, std::string>> settledCostLines(int partnerId) { (void)partnerId; return {}; }
    // the main screen: jobs settled in [from, to] (by settle date; empty = all) split into ΦΠΑ / partner / our profit,
    // and the jobs still waiting for their Εκκαθάριση (tied to a partner, not settled; any date)
    struct SettleTotals { int settled = 0, waiting = 0;
                          double gross = 0, vat = 0, partnerVat = 0, vatToState = 0, partnerShare = 0, payable = 0, profit = 0, deductions = 0,
                                 waitingGross = 0, waitingPaid = 0; };
    virtual SettleTotals settleTotals(const std::string& fromDate, const std::string& toDate) = 0;
    // per partner: jobs not settled yet: first = ready (the client paid in full), second = the client still owes
    virtual std::map<int, std::pair<int, int>> settleOpenCounts() = 0;
    // takes a wrong Εκκαθάριση back: what we owed for it leaves the books and its jobs wait again. Not once closed or paid (even in part).
    virtual bool undoSettlement(int id) { (void)id; return false; }
    virtual bool closeSettlement(int id) = 0;                     // for good: its lines and their jobs' terms never change again

    // --- Deleted things. Nothing is ever lost: a deleted service / partner / note / client is only HIDDEN (the row stays);
    // a deleted charge / building / apartment is removed from the live tables but its full record is kept here as JSON.
    // Both show up in the archive, searchable, e.g. for tax questions about the past.
    struct DeletionRow { int id = -1; std::string entity, label, deleted_at, restored_at, snapshot; int record_id = -1; bool hidden = false; };
    // sort columns: 0 date, 1 kind, 2 title, 3 status
    virtual std::vector<DeletionRow> pageDeletions(const std::string& text, const SortSpec& sort, int offset, int limit) = 0;
    virtual int countDeletions(const std::string& text) = 0;
    virtual bool restoreDeletion(int id) = 0;             // only for hidden ones (the row still exists)
    virtual Partner getPartner(int id) = 0;               // id < 0 when it does not exist

    // --- Raw SQL console (Settings screen power-user feature) ---
    virtual bool executeRawQuery(const std::string& sql, std::vector<std::string>& outColumns,
                                  std::vector<std::vector<std::string>>& outRows, std::string& outError) = 0;

    // --- Paged list queries (list-view pagers; SQL-level offset/limit) ---
    // sort = the list's column-header sort (several keys allowed). It is applied in SQL so it
    // spans every page.
    // These back the Clients / Services / Payments list tabs so the UI only
    // ever holds ONE page in RAM, regardless of table size. Each pageX takes
    // an offset + limit and returns exactly that slice; each countX returns
    // the total for the same filter set so the pager can display "X-Y of Z".
    //
    // pageUsers scope: 0 = all fields, 1 = full_name only, 2 = special_code only,
    //                  3 = phone only, 4 = building address only. `letters` is
    //                  the multi-select Greek-letter name filter (empty = none).
    // --- Συμβάσεις: a client's fixed yearly price for a service or a package, paid in installments. The services are
    // COPIED into the contract, so changing the catalog later changes nothing here. Its installments are ordinary
    // charges (charges.contract_id): scheduled ('future') until their date, then owed, paid with the usual payments and
    // receipts, and counted in every total like any other charge.
    struct ContractItem { int service_id = -1; std::string label; double amount = 0.0, cost = 0.0; };      // yearly price and cost
    // one service of a contract's package as this contract has it: how many times, the price each time, the partner each time
    // (total: the line's money when it was given as a final price, not as times × price; -1 = times × price)
    // a store product of a service line: so many each time, or a final quantity for all its times (total; -1 = each × times)
    struct LineItem { int item_id = -1; std::string name, code; double each = 1.0, total = -1.0; double qty(int times) const { return total >= 0 ? total : each * times; } };
    struct ContractLine {
        int service_id = -1; int qty = 1; double unit = 0.0; std::vector<int> partners; double total = -1.0;
        std::vector<LineItem> items; bool itemsSet = false;      // its products; not set = the service's own, × times
        long long cents() const { return total >= 0 ? ToCents(total) : ToCents(unit) * (long long)qty; }
        long long copyCents(int k) const { const long long all = cents(), each = all / (qty > 0 ? qty : 1); return k + 1 < qty ? each : all - each * (qty - 1); }      // the k-th time; the odd cents on the last
    };
    struct Contract {
        int id = -1, user_id = -1, source_id = -1, installments = 12, batch_id = -1, partner_id = -1;
        int months = 12;                   // how long it runs
        std::vector<std::string> dates;    // when creating: the installments' own dates (one each); empty = evenly over the months
        std::string user_name, source_type = "package", label, start_date, end_date, notes, created_at, next_date;
        double total = 0.0, cost = 0.0, collected = 0.0, owedNow = 0.0, scheduled = 0.0;
        bool open = true;                  // still running, or something is still unpaid
        bool cancelled = false;
        bool toDistribute = false;         // made with a final sum only: its services (a package) not told yet
        std::vector<ContractLine> lines;   // when creating from a package: this contract's version (times, price and partner each time)
    };
    struct ContractInstallment { std::string date; std::vector<int> charges; double due = 0.0, paid = 0.0, balance = 0.0; bool future = false; };
    struct ContractTotals { int count = 0; double total = 0.0, collected = 0.0, owedNow = 0.0, scheduled = 0.0; };
    virtual std::vector<std::string> contractDefaultDates(const std::string& start, int months, int installments) = 0;
    virtual int addContract(const Contract& c, const std::vector<ContractItem>& items) = 0;      // -1 + takeLastError()
    virtual Contract getContract(int id) = 0;
    virtual std::vector<ContractItem> getContractItems(int id) = 0;
    virtual std::vector<ContractInstallment> getContractInstallments(int id) = 0;
    virtual std::vector<Receipt> getContractReceipts(int id) = 0;
    // userId 0 = everybody. state: 0 all, 1 open, 2 finished. sort columns: 0 client, 1 label, 2 start, 3 end, 4 total, 5 collected, 6 owed, 7 scheduled, 8 next date
    virtual std::vector<Contract> pageContracts(int userId, int state, const std::string& text, const SortSpec& sort, int offset, int limit) = 0;
    virtual ContractTotals contractTotals(int userId, int state, const std::string& text) = 0;
    // Where our own money comes from. Collected by the date it came in (""=open); owed = what is due today, every date.
    struct IncomeSplit { double contracts = 0, fees = 0, servicesOwed = 0, contractsOwed = 0, contractsScheduled = 0, feesOwed = 0; };
    // Our fee for managing is an ordinary service charged to the building as a client; this finds or makes that service.
    virtual int ensureFeeService() = 0;
    // Ends a contract now: the installments still to come and unpaid go away; what already fell due stays owed.
    virtual bool cancelContract(int id, const std::string& reason) = 0;
    // A contract for a final sum only («—»: no service, no package): its installments go on a hidden service of its own.
    // Later it can be told what it was for (one service, a package, or several services: a package is made from them);
    // the money never changes: its total and what was collected are shared out to each service by price (contract_service_split),
    // and each service's card counts its share.
    virtual int ensureContractSumService() { return -1; }
    virtual std::vector<ContractItem> getContractSplit(int contractId) { (void)contractId; return {}; }
    // weights: service -> its price (the share follows it). packageId > 0: the contract is for that package; else one service =
    // that service, several = a new package named newPackageName.
    virtual bool assignContractServices(int contractId, const std::vector<std::pair<int, double>>& weights, int packageId, const std::string& newPackageName) {
        (void)contractId; (void)weights; (void)packageId; (void)newPackageName; return false; }
    // a final-sum contract gets its package: packageId > 0 an existing one, else a new one made of the lines (name, code, special
    // code). The lines' prices (times x each) must make the contract's total exactly. Kept per time in contract_lines.
    // a final-sum contract takes its package's name too; done again later, the new package, prices, partners and name replace the old
    virtual bool distributeContract(int contractId, int packageId, const std::vector<ContractLine>& lines, const std::string& name,
                                    const std::string& code, const std::string& specialCode) {
        (void)contractId; (void)packageId; (void)lines; (void)name; (void)code; (void)specialCode; return false; }
    virtual std::vector<ContractLine> getContractLines(int contractId) { (void)contractId; return {}; }
    // service -> the products a package has for it. Only the services whose products were set there; the others use the service's own
    virtual std::map<int, std::vector<LineItem>> getPackageItems(int packageId) { (void)packageId; return {}; }
    // what a contract takes out of the store, all its times together: taken once, when it is made. Changed later, the stock follows
    virtual bool setContractItems(int contractId, const std::vector<ContractLine>& lines) { (void)contractId; (void)lines; return false; }
    virtual int planFirstCharge(int planId) { (void)planId; return -1; }      // the first instalment of a plan
    // a package (the blueprint of contracts): its services, how many times each, the price each time, the partner each time
    virtual int createPackage(const std::string& name, const std::string& code, const std::string& specialCode, const std::vector<ContractLine>& lines) {
        (void)name; (void)code; (void)specialCode; (void)lines; return -1; }
    // the whole package in one go, all or nothing: name, codes, services and what each starts with (times, price, partners). A contract
    // already made keeps its own; only the package's new name is taken along
    virtual bool savePackage(int id, const std::string& name, const std::string& code, const std::string& specialCode, const std::vector<ContractLine>& lines) {
        (void)id; (void)name; (void)code; (void)specialCode; (void)lines; return false; }
    // the partner who did each service of a contract's split (-1: none); the contract's charges are tagged with him when it is one
    virtual std::map<int, int> getContractSplitPartners(int contractId) { (void)contractId; return {}; }
    virtual bool setContractSplitPartners(int contractId, const std::map<int, int>& svcPartner) { (void)contractId; (void)svcPartner; return false; }
    virtual IncomeSplit incomeSplit(const std::string& fromDate, const std::string& toDate) = 0;
    struct ContractOwing { int user_id = -1; std::string name; double owed = 0, late = 0;       // late: charged 30+ days ago
        double past = 0; int pastMonths = 0;                 // of what is owed: from the months before this one, and how many months
        double monthly = 0; };                               // one installment of the contracts he owes on (each one's latest)
    virtual std::vector<ContractOwing> contractOwings() = 0;
    virtual std::vector<Contract> contractTemplates(int limit) = 0;     // the different contracts made so far, newest first (shortcuts for a new one)
    virtual bool refreshDueCharges() = 0;                               // scheduled charges whose date has come become owed
    virtual std::vector<std::pair<int, std::string>> topContractPackages(int limit) = 0;         // most used first, then the rest

    // --- Μηνιαία έξοδα of a managed building. Logged once a month from the manager's other program: the total, why, and each
    // resident's part. The residents owe at once (ordinary charges, payments, receipts). What they pay is held for this bill, it
    // does not touch the Αποθεματικό (the building's deposit = fund_moves). Resolving means the cost got paid: if not all of
    // it was collected, the rest comes out of the Αποθεματικό, the bill is closed, and what residents still owe from then on
    // goes back into the Αποθεματικό when they pay.
    // partner_id: one of the building's own partners (building_partners) the line is owed to, -1 = none
    // is_fee: our own payment for managing (Αμοιβή διαχείρισης). The screen always gives a month one such line; the last one
    // logged is what the buildings list shows as what we get paid.
    struct BillReason { std::string reason; double amount = 0.0; int partner_id = -1; std::string partner; bool is_fee = false;
                        int id = -1; bool paid = false; std::string paid_date; double from_fund = 0.0;
                        double paid_amt = 0.0; };   // paid: the whole line was paid (in one go or in parts); paid_amt: how much of it so far
    struct MonthlyBill {
        int id = -1, building_id = -1, op_id = -1;
        std::string ym, status = "open", resolved_date, note, created_at;
        double total = 0.0, covered = 0.0, collected = 0.0, owed = 0.0;
        double paid = 0.0;                // the lines paid so far (a month is paid line by line; resolved when every line is)
        double from_fund = 0.0;           // of what was paid, how much came from the Αποθεματικό
        bool whole = false;               // charged to the whole building as one (no split to the residents): one share, the building itself
        // logged on the whole building and analysed later into the apartments: in how many, and how much the building had
        // already paid when it was analysed (the rest of `collected` came from the apartments after)
        bool analysed = false; int analysed_parts = 0; double building_paid = 0.0;
    };
    struct BillShare { int user_id = -1, apartment_id = -1; std::string name, apartment; std::vector<int> charges; double amount = 0.0, paid = 0.0, balance = 0.0; };
    // shares empty = the whole building as one: a single charge on the building's own client (users.client_building_id), no
    // split to the residents. Each month chooses for itself.
    virtual int addMonthlyBill(int buildingId, const std::string& ym, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& shares) = 0;
    virtual int buildingClientId(int buildingId) = 0;        // the users row that stands for the building (-1 none)
    // A month logged on the whole building, split later into the apartments: each apartment's share, and of what was already
    // collected on the building, how much counts as paid by it (together exactly what was collected). The building keeps only
    // what it collected; each apartment owes its share less what it paid. The month then counts as split (whole = 0).
    struct WholeSplit { int apartment_id = -1, user_id = -1; double share = 0.0, paid = 0.0; };
    virtual bool splitWholeBill(int billId, const std::vector<WholeSplit>& parts) { (void)billId; (void)parts; return false; }
    virtual std::vector<WholeSplit> getWholeBillPaid(int billId) { (void)billId; return {}; }      // who paid what, once split
    // ym "" = every month; openOnly: not resolved, or resolved with residents still owing
    virtual std::vector<MonthlyBill> getMonthlyBills(int buildingId, const std::string& ym, bool openOnly = false) = 0;
    virtual std::vector<BillReason> getBillReasons(int billId) = 0;
    virtual std::vector<BillShare> getBillShares(int billId) = 0;
    virtual bool resolveMonthlyBill(int billId, const std::string& date) = 0;       // pays every line still unpaid
    // Pays some lines of an open month: from what the residents paid for it first, the rest from the Αποθεματικό. The other
    // lines stay to be paid. When the last line is paid the month is resolved.
    virtual bool payBillLines(int billId, const std::vector<int>& reasonIds, const std::string& date) { (void)billId; (void)reasonIds; (void)date; return false; }
    // pay lines of a month's cost, each by an amount (part of a line is fine: the rest stays owed); the month's collections first, then the Αποθεματικό
    virtual bool payBillAmounts(int billId, const std::vector<std::pair<int, double>>& amounts, const std::string& date) { (void)billId; (void)amounts; (void)date; return false; }
    virtual double billCollectedUnspent(int billId) { (void)billId; return 0; }       // what the residents paid for the month and no line has used yet
    virtual bool cancelMonthlyBill(int billId) = 0;      // a logged mistake: only while nothing was collected and it is not paid; it leaves no debts
    // A building has one active (open) month at a time: a new one is refused until the active one is paid.
    // Corrects the active month: new lines and new shares (same rules as adding). What was paid stays: a bigger share owes the
    // difference, a smaller one owes less. If money would have to go back to someone, nothing changes and *returned = -1:
    // redoMonthlyBill then does it from the start: the month's collections and line payments are taken out, the Αποθεματικό
    // gets back what it gave, and the new shares are owed in full.
    virtual bool editMonthlyBill(int billId, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& shares, double* returned = nullptr) = 0;
    virtual bool redoMonthlyBill(int billId, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& shares) { (void)billId; (void)note; (void)reasons; (void)shares; return false; }
    virtual double lastBillFee(int buildingId) = 0;      // the fee line of the building's latest month, -1 = never logged one
    // What residents owe today, by building and by the month it belongs to. to: "cost" an unpaid month's cost, "deposit" the
    // Αποθεματικό that covered it, "fund" an older funding, "us" our fee.
    struct ResidentOwing { int building_id = -1, user_id = -1; std::string building, ym, name, apartment, to; double owed = 0.0; };
    virtual std::vector<ResidentOwing> residentOwingsByMonth() = 0;
    // An apartment's card: every charge of its expenses (kind 'monthly' with its month and whether the month is still open, or a
    // funding / older charge), and every payment on them, split: still the open month's money, or gone to the fund.
    struct AptCharge { int charge_id = -1, user_id = -1, op_id = -1, bill_id = -1, building_id = -1; std::string kind, ym, status, label, date; double due = 0, paid = 0, balance = 0; };
    virtual std::vector<AptCharge> apartmentCharges(const std::vector<int>& userIds) { (void)userIds; return {}; }
    struct AptMove { int payment_id = -1, charge_id = -1, bill_id = -1, building_id = -1, op_id = -1, receipt_id = -1; std::string date, kind, ym, status, label, method;
                     double paid = 0, due = 0, before = 0; bool toFund = false; };    // before: what the charge still owed before this payment
    virtual std::vector<AptMove> apartmentMoves(const std::vector<int>& userIds) { (void)userIds; return {}; }
    // A managed building judged as managed (never its bills as our client): how much the deposit gets used and how fast it refills.
    struct ManageScore {
        int building_id = -1, bills = 0, active = 0, usedDeposit = 0, refilled = 0; std::string address;
        double deposit = 0, cost = 0, covered = 0, owedToDeposit = 0, activeOwed = 0;
        double renewed = 0;                                  // added to the deposit after the first time
        double depositMin = 0;                               // the level it should stay above, 0 = none
        double avgRefillDays = -1, avgCollectDays = -1;      // -1 = nothing to measure yet
        double inTime = 0, inTimeDue = 0;                    // months' expenses paid by the residents themselves before the fund had to, of all that should have been
    };
    // The level a building's Αποθεματικό should stay above (0 = none set). Below it the building is marked as a problem.
    virtual double getDepositMin(int buildingId) = 0;
    virtual bool setDepositMin(int buildingId, double amount) = 0;
    // suggestions for a new monthly cost: what the building still owes us, and what we offered it in the last 30 days
    struct BillSuggestion { int charge_id = -1; std::string label, date; double due = 0, owed = 0; bool contract = false; };
    virtual std::vector<BillSuggestion> billSuggestions(int buildingId) = 0;

    // --- A managed building's own partners: whoever the building pays (ΔΕΗ, the cleaner, the lift company...). They are not our
    // partners: what they are owed comes from the building's monthly costs (a cost line can name one), and they are paid when that
    // month's cost is paid. owed = lines of costs still open, paid = lines of costs already paid.
    struct BuildingPartner {
        int id = -1, building_id = -1, source_partner_id = -1; bool active = true;
        std::string name, trade, address, phone, email, afm, iban, notes, building, created_at;
        std::string extra_json;           // the office's own details, name -> value (like a client's «Επιπλέον στοιχεία»)
        int lines = 0; double owed = 0, paid = 0; std::string last_paid;
    };
    virtual std::vector<BuildingPartner> getBuildingPartners(int buildingId, bool withInactive = false) = 0;   // buildingId -1 = every building
    virtual BuildingPartner getBuildingPartner(int id) = 0;                     // id < 0 when it does not exist
    virtual int saveBuildingPartner(const BuildingPartner& p) = 0;              // insert (id -1) or update; the id, or -1 (+ takeLastError())
    virtual bool removeBuildingPartner(int id) = 0;                             // hidden from the lists; the lines that name him stay
    // one line of a monthly cost that names a building partner: owed while the cost is open, paid on the day the cost was paid
    struct BuildingPartnerLine {
        int reason_id = -1, bill_id = -1, building_id = -1, partner_id = -1;
        std::string ym, building, partner, reason, status, paid_date, created_at; double amount = 0, paid = 0;     // paid: so far (a line can be paid in parts)
    };
    virtual std::vector<BuildingPartnerLine> getBuildingPartnerLines(int buildingId, int partnerId, int state) = 0;   // -1 = all; state 0 all, 1 owed, 2 paid
    // shortcuts for logging a building's monthly costs: a reason, the suggested price (the last one used) and its partner
    // a cost every managed building may have (ΔΕΗ, Αμοιβή, Κηπουρός…): a name and a suggested price, no partner; a building's own
    // shortcut can inherit it (and give its own partner), so the months can be compared across buildings
    struct CommonShortcut { int id = -1, sort = 0, buildings = 0, uses = 0, usedIn = 0; std::string label; double amount = 0, total = 0; };
    // one month's expense line that stands for a common shortcut (by the building's shortcut, or by the same name)
    struct CommonUse { int bill_id = -1, building_id = -1, partner_id = -1; bool partnerActive = true; std::string ym, building, reason, partner; double amount = 0; };
    virtual std::vector<CommonUse> getCommonShortcutUses(int id) { (void)id; return {}; }
    // a building shortcut name that is not a common one yet: in how many buildings, how often used, how much, the latest price
    struct CommonCandidate { std::string label; int buildings = 0, uses = 0; double total = 0, amount = 0; };
    virtual std::vector<CommonCandidate> getCommonCandidates() { return {}; }
    virtual std::vector<CommonShortcut> getCommonShortcuts() { return {}; }
    virtual int saveCommonShortcut(const CommonShortcut& c) { (void)c; return -1; }     // insert (id -1) or update
    virtual bool removeCommonShortcut(int id) { (void)id; return false; }
    struct ExpenseShortcut { int common_id = -1; std::string common; int id = -1, building_id = -1, partner_id = -1, sort = 0, uses = 0; std::string label, partner, last_used; double amount = 0; };
    virtual std::vector<ExpenseShortcut> getExpenseShortcuts(int buildingId) = 0;
    virtual int saveExpenseShortcut(const ExpenseShortcut& s) = 0;              // insert (id -1) or update
    virtual bool removeExpenseShortcut(int id) = 0;
    // after logging a month: every line becomes (or refreshes) a shortcut with that price and partner, matched by its reason
    virtual bool rememberExpenseShortcuts(int buildingId, const std::vector<BillReason>& reasons) = 0;
    // Τιμολόγια: the document a partner gave us for what we paid (type "invoice" or "receipt")
    struct PartnerDoc { int id = -1, payment_id = -1, partner_id = -1, charge_id = -1; std::string partner, type, number, date, notes, pay_date, method, what; double amount = 0; };
    virtual bool payOutWithDoc(int chargeId, double amount, const std::string& payDate, const std::string& method, const std::string& docType, const std::string& number, const std::string& docDate, const std::string& notes) = 0;
    virtual std::vector<PartnerDoc> getPartnerDocs(int partnerId, const std::string& from, const std::string& to) = 0;
    // a cost already paid (all or part) whose payments came without the partner's document: what of it has none yet,
    // and adding that document later (one per such payment, each for the amount that payment paid)
    virtual double paidWithoutDoc(int chargeId) = 0;
    virtual int addPartnerDocLater(int chargeId, const std::string& docType, const std::string& number, const std::string& docDate, const std::string& notes) = 0;
    // what each client was charged, by kind; and each service / package / contract with what it earned and cost
    struct ClientMix { int user_id = -1; double services = 0, packages = 0, contracts = 0; };
    virtual std::vector<ClientMix> clientMix(const std::string& from, const std::string& to) = 0;
    struct ProfitRow { std::string kind, label; int lines = 0, clients = 0; double charged = 0, cost = 0, collected = 0, owed = 0, costPaid = 0, costOwed = 0, avgDays = -1; };
    virtual std::vector<ProfitRow> profitAnalysis(const std::string& from, const std::string& to) = 0;
    // Αξιολόγηση (src/Score.h). by: 0 clients by their services, 1 clients by their contracts, 2 services, 3 contracts by package (without those
    // made with a final price only, not distributed yet).
    // since: charges from that date on ("" = all); what is owed counts whatever its date.
    struct ScoreRow {
        int id = -1; std::string name;                     // the client; a service / package: its name only (id of one of its contracts)
        double kept = 0, cleared = 0, waiting = 0;         // what stayed with us of the money that came in = our part of cleared jobs + what came in and is not cleared
        double owed = 0, late = 0; int oldestDays = 0;     // owed now; of it, for more than 30 days; days of the oldest
        int jobs = 0, clients = 0;                         // charges (contracts: how many contracts), and to how many clients
        // the scores. profit: a client's, all he brought; a service's / contract's, what each time brings. clear: how little is owed of what
        // was charged; delay: how late the money comes; often: how many times charged (made); both: profit and often as one
        double profit = 0, clear = 100, delay = -1, often = 0, both = 0;
    };
    virtual std::vector<ScoreRow> scoreRows(int by, const std::string& from, const std::string& to) = 0;

    // History & analytics cube: what we charged our own clients, per client x service x time step.
    // Only the cells with activity are returned (the cube is mostly empty). heat_* is the cell's colour,
    // worked out in the database by heat(cume_dist()) -- the same thermal scale as Heat() below.
    struct CubeCell { int user_id = -1, service_id = -1, t = 0, qty = 0; double money = 0; unsigned heat_money = 0, heat_qty = 0; float rank_money = 0, rank_qty = 0; };
    struct CubeKey  { int id = -1; std::string name, code, special, address, area, postal, phone; double money = 0; int qty = 0; };
    struct CubeData { std::vector<CubeCell> cells; std::vector<CubeKey> users, services; std::vector<std::string> buckets; };
    // unit: 0 day, 1 week, 2 month, 3 quarter, 4 year. mode: what runs on the second axis -- 0 services (every service line, also
    // inside packages and contracts), 1 packages (one sale = one package charge), 2 contracts (by what the contract is for: a
    // service or a package; qty = contracts with an installment in that step). Every client and every catalog entry is listed,
    // even with nothing in the period, so the reversed view can show what does not sell.
    virtual CubeData historyCube(const std::string& from, const std::string& to, int unit, int mode = 0, int sources = 7) = 0;   // sources: services 1 standalone, 2 in packages, 4 in contracts; packages 1 standalone, 2 as contracts
    // What is behind one cell of the cube's tables: the charges (mode 0), package sales (1) or contracts (2) of that client / service in that period.
    // userId / serviceId 0 = any (a summed cell); serviceName: a package's name in mode 1. kind 0 = a charge (id = the first of the sale), 1 = a contract.
    struct CubeHit { int kind = 0, id = -1, user_id = 0, svc = 0; std::string date, label, client; double due = 0, paid = 0; };
    virtual std::vector<CubeHit> cubeCellHits(int mode, int userId, int serviceId, const std::string& serviceName, const std::string& from, const std::string& to, int limit, int sources = 7) = 0;
    // thermal colour for a 0..1 position (0 = least, blue -> cyan -> yellow -> red = most), packed like IM_COL32
    static unsigned Heat(double r) {
        if (r < 0) r = 0; if (r > 1) r = 1;
        static const float k[5][3] = { {0.15f, 0.25f, 0.95f}, {0.10f, 0.75f, 0.95f}, {0.30f, 0.90f, 0.35f}, {1.00f, 0.85f, 0.15f}, {0.95f, 0.15f, 0.10f} };
        const double x = r * 4.0; int i = (int)x; if (i > 3) i = 3; const float f = (float)(x - i);
        auto c = [&](int j) { return (unsigned)((k[i][j] + (k[i + 1][j] - k[i][j]) * f) * 255.0f + 0.5f); };
        return c(0) | (c(1) << 8) | (c(2) << 16) | (255u << 24);
    }
    virtual std::vector<ManageScore> manageScores(const std::string& fromYm, const std::string& toYm) = 0;

    // Column filters of a list (spreadsheet style): per column, the values picked and / or a text it must contain.
    struct ColFilters {
        std::map<int, std::set<std::string>> in;
        std::map<int, std::string> text;
        bool active(int col) const { return (in.count(col) && !in.at(col).empty()) || (text.count(col) && !text.at(col).empty()); }
        bool any() const { for (auto& k : in) if (!k.second.empty()) return true; for (auto& k : text) if (!k.second.empty()) return true; return false; }
    };
    virtual std::vector<User> pageUsers(const std::string& query, int scope,
                                         const std::vector<std::string>& letters,
                                         int offset, int limit, const SortSpec& sort = {}, int kinds = 7, const ColFilters* cf = nullptr) = 0;
    // The distinct values of one client-list column with how many clients have each, under all the other filters.
    virtual std::vector<std::pair<std::string, int>> distinctUserValues(int col, const std::string& search, const std::string& query, int scope,
                                         const std::vector<std::string>& letters, int kinds, const ColFilters* cf, int limit) = 0;
    // kinds: which clients, as bits: 1 people, 2 buildings, 4 businesses (7 = all)
    virtual int countUsers(const std::string& query, int scope,
                            const std::vector<std::string>& letters, int kinds = 7, const ColFilters* cf = nullptr) = 0;

    // Services: only single-owner services (joint ones live on their own tab).
    // query does a label/notes substring match.
    virtual std::vector<Service> pageServices(const std::string& query, int offset, int limit,
                                               const SortSpec& sort = {}) = 0;
    virtual int countServices(const std::string& query) = 0;

    // Payments: full filter set at SQL level (dates as YYYY-MM-DD strings,
    // userId/serviceId -1 = no filter, status "" | "future" | "resolved",
    // direction "" | "in" | "out").
    // missingReceiptOnly: only lines whose incoming money has no issued receipt.
    virtual std::vector<Payment> pagePayments(const std::string& startDate, const std::string& endDate,
                                               int userId, int serviceId,
                                               const std::string& status, const std::string& direction,
                                               int offset, int limit, const SortSpec& sort = {},
                                               bool missingReceiptOnly = false, int joint = 0) = 0;
    // the list's sums over every page, from the database (same filters as countPayments): {SUM(amount_due), SUM(amount_paid)}
    virtual std::pair<double, double> sumPayments(const std::string& startDate, const std::string& endDate,
                               int userId, int serviceId,
                               const std::string& status, const std::string& direction,
                               bool missingReceiptOnly = false, int joint = 0) = 0;
    virtual int countPayments(const std::string& startDate, const std::string& endDate,
                               int userId, int serviceId,
                               const std::string& status, const std::string& direction,
                               bool missingReceiptOnly = false, int joint = 0) = 0;


    // ---- Αποθήκη (store): items bought from partners and used up by services ----
    struct StoreItem {
        int id = -1;
        std::string name, code, notes;
        double suggested_cost = 0.0;           // suggested cost per piece (only a suggestion when buying)
        double min_stock = 0.0;                // warn when the stock falls below this
        bool active = true;                    // false: deleted (kept, listed under «Παλιά προϊόντα», can come back)
        bool low() const { return stock < min_stock - 1e-9; }      // (with no limit: only when it went below zero)
        std::vector<int> partner_ids;          // its suppliers (usually one)
        std::string partners;                  // their names, for lists
        std::string services;                  // the services that use it today, for lists ("ΣΥΝΤΗΡΗΣΗ ×2, ΚΑΘΑΡΙΣΜΟΣ")
        double bought = 0.0, used = 0.0, stock = 0.0;
        double spent = 0.0;                    // what all its purchases cost us
        std::string last_move;                 // date of the latest purchase or use
    };
    struct StoreMove {
        int id = -1, item_id = -1, partner_id = -1, charge_id = -1;
        int service_id = -1, user_id = -1;     // a use: the service charged and its client
        int contract_id = -1; std::string contract;      // a use by a contract (it has no charge_id then)
        std::string kind;                      // "in" bought, "use" used by a service charge
        std::string date, partner, service, client, notes;
        double qty = 0.0, unit_cost = 0.0, total = 0.0;
    };
    struct StoreMonth { std::string month; double bought = 0.0, used = 0.0, spent = 0.0; };
    struct ServiceItem { int item_id = -1; std::string name, code; double qty = 1.0; double unit_cost = 0.0; };   // unit_cost: the item's suggested cost, shown only (never charged)
    virtual int saveStoreItem(const StoreItem& item) = 0;                     // new (id < 0) or edit; returns the id
    virtual StoreItem getStoreItem(int id) = 0;
    // lowOnly: just the items below their warning limit; the low ones always come first
    virtual std::vector<StoreItem> pageStoreItems(const std::string& query, int offset, int limit, bool lowOnly = false, bool deleted = false) = 0;
    virtual int countStoreItems(const std::string& query, bool lowOnly = false, bool deleted = false) = 0;
    // ---- a list's sums over EVERY page, straight from the database (same filters as its page / count query): only the
    // totals travel, in the order written next to each. Money in euros, counts and quantities as numbers.
    virtual std::vector<double> sumShares(int userId, int apartmentId, const std::string& fromDate, const std::string& toDate, bool onlyOpen) = 0;   // share, paid, owed
    virtual std::vector<double> sumShareRows(int opId, const std::vector<int>& userIds) = 0;                                                       // share, paid, owed
    virtual std::vector<double> sumPartnerJobs(int partnerId, const std::string& fromDate, const std::string& toDate, int kind, bool owedOnly, bool noDocOnly) = 0;  // amount, paid, balance
    virtual std::vector<double> sumEntityClients(const std::vector<int>& serviceIds, const std::string& fromDate, const std::string& toDate) = 0;   // charges, due, paid, owed, cost, profit
    virtual std::vector<double> sumClientCharges(int userId, const std::string& fromDate, const std::string& toDate, const std::vector<int>& serviceIds) = 0;  // due, paid, owed, cost, cost paid, profit
    virtual std::vector<double> sumStoreItems(const std::string& query, bool lowOnly, bool deleted) = 0;                                          // bought, used, stock, spent
    virtual std::vector<double> sumPartnerRows(const std::string& text) = 0;                                                                     // jobs, owed
    virtual std::vector<double> sumPackages(const std::string& text) = 0;                                                                        // services, total, cost
    virtual std::vector<double> sumAptResidents(int buildingId, bool previous, const std::string& text) = 0;                                     // owed
    // deleting a product only hides it (its moves and history stay); it comes back with restoreStoreItem
    virtual bool removeStoreItem(int id) = 0;
    virtual bool restoreStoreItem(int id) = 0;
    // the services (services = true) or the suppliers a product is tied to: today's ties and every one seen in its moves,
    // with what went through each (used / bought, money for purchases, how many moves, the latest)
    struct StoreLink { int id = -1; std::string name; bool current = false; double qtyPerUse = 0.0, qty = 0.0, money = 0.0; int moves = 0; std::string last; };
    virtual std::vector<StoreLink> storeItemLinks(int itemId, bool services) = 0;
    // a purchase: qty pieces for `total`; with a partner it is also a cost owed to him (paid now with his document, if given)
    virtual int addStorePurchase(int itemId, double qty, double unitCost, double total, int partnerId, const std::string& date,
                                 const std::string& notes, bool paidNow, const std::string& method,
                                 const std::string& docType, const std::string& docNo, const std::string& docDate) = 0;
    virtual std::vector<StoreMove> getStoreMoves(int itemId, int limit) = 0;
    virtual std::vector<StoreMonth> storeMonths(int itemId) = 0;
    virtual std::vector<ServiceItem> getServiceItems(int serviceId) = 0;
    virtual bool setServiceItems(int serviceId, const std::vector<ServiceItem>& items) = 0;
    // what a service charge used from the store (logged against the charge; no money)
    virtual bool logStoreUse(int chargeId, const std::vector<ServiceItem>& used, const std::string& date) = 0;
    // A correction from «Ιστορικό ενεργειών»: one charge (ours to a client, or our cost to a partner) gets a new amount and a
    // new paid sum, together or not at all; owed = due - paid follows. More paid = a new payment on the charge's date;
    // less = trims the money that paid only this charge (not money with an issued receipt). The reason goes in the audit log,
    // so the before and the after stay in the history. Works on contract months and building shares too.
    virtual bool reviseCharge(int chargeId, double newDue, double newPaid, const std::string& reason) = 0;
    virtual int jointOpOfCharge(int chargeId) = 0;     // the κοινόχρηστο a charge (a resident's share or its cost) belongs to, -1 = none
};
