#pragma once
#include "DataConn.h"
#include <string>

// DataConn over the .NET backend (backend/BManager.Api): the same calls the screens make on SqliteConn, sent as
// HTTPS/HTTP requests with the login token. Methods not ported to the backend yet (the generated HttpConnStubs.inc)
// go to the fallback connection when one is set (the database file itself, while the port is under way), else they
// answer with an empty value and the error "not on the server yet".
// Windows only for now (WinHTTP, part of Windows: nothing to install).
class HttpConn : public DataConn {
public:
    HttpConn(const std::string& host, int port, bool https = false);
    ~HttpConn() override;

    // Logs in; every later call carries the token. false = wrong name / password, or no server (see takeLastError).
    bool login(const std::string& username, const std::string& password);
    const std::string& role() const { return role_; }
    const std::string& username() const { return username_; }
    const std::string& realRole() const { return realRole_; }     // the account's own role (role() may be a demo switch)
    bool loggedIn() const { return !token_.empty(); }
    void logout() { token_.clear(); role_.clear(); realRole_.clear(); username_.clear(); }
    // Demo role switch: an admin's token acting as another role ("" or "admin" = back to admin). The server only
    // allows it to an account that really is admin.
    bool actAs(const std::string& role);
    // First start of a server with no accounts: creates the first admin (the server allows it only from this PC).
    bool setupNeeded();
    bool setupFirstAdmin(const std::string& username, const std::string& password);
    // Admin only: a new login (role admin / worker / client).
    bool createAccount(const std::string& username, const std::string& password, const std::string& role);
    struct Account { int id = -1; std::string username, role, created_at, last_login_at; bool active = true; };
    std::vector<Account> accounts();
    bool setAccountActive(int id, bool active);
    bool healthy();                               // GET /health answers

    // Methods not on the server yet go here (not owned). nullptr = they fail with "not on the server yet".
    void setFallback(DataConn* fallback) { fallback_ = fallback; }
    static int portedCount();                     // how many DataConn methods this class sends to the server

    // --- Users ---
    std::vector<User> searchUsers(const std::string& query, int offset, int limit) override;
    std::vector<User> advancedSearchUsers(const User& criteria, const std::string& idQuery) override;
    bool addUser(const User& user) override;
    bool editUser(int id, const User& user) override;
    bool removeUser(int id) override;
    std::string userDeletedAt(int id) override;
    User getUserById(int id) override;

    // --- Buildings & apartments ---
    std::vector<Building> getBuildings() override;
    Building getBuildingById(int id) override;
    int addBuilding(const Building& building) override;
    bool editBuilding(int id, const Building& building) override;
    bool removeBuilding(int id) override;
    std::vector<Apartment> getApartmentsForBuilding(int buildingId) override;
    int addApartment(int buildingId, const std::string& label) override;
    bool editApartment(int id, const std::string& label) override;
    bool removeApartment(int id) override;

    // --- Apartment history ---
    std::vector<Residency> getResidencies(int apartmentId) override;
    std::vector<Residency> getUserResidencies(int userId) override;
    bool setResidencyHistory(int userId, const std::vector<Residency>& history) override;
    int getApartmentOnDate(int userId, int y, int m, int d) override;

    // --- Ένοικοι (residents) ---
    std::vector<Resident> getResidents(int buildingId, bool includeEnded) override;
    std::vector<Resident> getResidentStays(int userId) override;
    Resident getResidentById(int id) override;
    int residentUserFor(int anyUserId) override;
    int addResident(const Resident& r, int reuseOf) override;
    bool endResident(int id, const std::string& endDate) override;
    bool editResident(int id, const std::string& name, const std::string& phone, const std::string& email, const std::string& note) override;

    // --- Services & packages ---
    std::vector<Service> searchServices(const std::string& query, int offset, int limit) override;
    std::vector<Service> advancedSearchServices(const std::string& label, const std::string& extra_notes, const std::string& idQuery) override;
    bool addService(int userId, const Service& service) override;
    int addServiceGetId(int userId, const Service& service) override;
    bool editService(int id, const Service& service) override;
    bool removeService(int id) override;
    Service getServiceById(int id) override;
    std::vector<Service> getServicesForUser(int userId) override;
    std::vector<User> getUsersForService(int serviceId) override;
    bool addServiceUser(int serviceId, int userId) override;
    std::vector<MasterService> getMasterServices() override;
    std::vector<Service> getMasterServiceComponents(int masterServiceId) override;
    int addMasterService(const std::string& label) override;
    bool addMasterServiceComponent(int masterServiceId, int serviceId) override;
    bool removeMasterServiceComponent(int masterServiceId, int serviceId) override;
    bool removeMasterService(int id) override;
    bool renameMasterService(int id, const std::string& label) override;
    std::vector<MasterServiceSummary> getMasterServiceSummaries() override;

    // --- Payments (charge lines) and money ---
    bool addPayment(const Payment& payment) override;
    int addPaymentBatch(const std::vector<Payment>& payments, const std::string& label) override;
    bool editPayment(int id, const Payment& payment) override;
    bool payOutCharge(int chargeId, double amount, const std::string& payDate) override;
    bool removePayment(int id) override;
    Payment getPaymentById(int id) override;
    std::vector<Payment> getPaymentsForService(int serviceId) override;
    std::vector<Payment> getPaymentsForUser(int userId) override;
    std::vector<Payment> getPaymentsForApartment(int apartmentId) override;
    std::vector<Payment> getFuturePayments() override;
    std::vector<Payment> getRecentPayments(int limit) override;
    std::vector<Payment> getAllPayments() override;
    std::vector<Payment> advancedSearchPayments(const std::string& year, const std::string& month, const std::string& day,
                                                const std::string& amount_due_query, const std::string& amount_paid_query,
                                                const std::string& status, const std::string& direction,
                                                const std::string& notes, const std::string& resolution_date,
                                                const std::string& userName, const std::string& serviceLabel,
                                                const std::string& idQuery, const std::string& serviceIdQuery,
                                                const std::string& userIdQuery) override;
    int recordPayment(const MoneyPayment& money, const std::vector<Allocation>& allocations, const Receipt* receipt) override;
    std::vector<MoneyPayment> getMoneyForUser(int userId) override;
    std::vector<MoneyPayment> getRecentMoney(int limit) override;
    std::vector<MoneyPayment> getMoneyForCharge(int chargeId) override;
    std::vector<Allocation> getAllocationsForMoney(int paymentId) override;
    std::vector<Payment> getOpenCharges(int userId) override;
    double getClientCredit(int userId) override;
    int issueReceiptForMoney(const Receipt& r, const std::vector<int>& moneyIds) override;

    // --- Διαχείριση: the buildings we manage and their monthly expenses ---
    std::vector<ManagedRow> pageManagedBuildings(const std::string& text, const SortSpec& sort, int offset, int limit) override;
    int countManagedBuildings(const std::string& text) override;
    int buildingClientId(int buildingId) override;
    int addMonthlyBill(int buildingId, const std::string& ym, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& shares) override;
    std::vector<MonthlyBill> getMonthlyBills(int buildingId, const std::string& ym, bool openOnly) override;
    std::vector<BillReason> getBillReasons(int billId) override;
    std::vector<BillShare> getBillShares(int billId) override;
    bool resolveMonthlyBill(int billId, const std::string& date) override;
    bool cancelMonthlyBill(int billId) override;
    bool editMonthlyBill(int billId, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& shares, double* returned) override;
    double lastBillFee(int buildingId) override;

    std::string takeLastError() override {
        std::string e; e.swap(lastError_);
        if (e.empty() && fallback_) e = fallback_->takeLastError();
        return e;
    }
    std::string errorLogPath() override { return fallback_ ? fallback_->errorLogPath() : ""; }
    // The screens reload when this changes: the fallback's own writes plus every write the server accepted (the
    // fallback's connection does not see the server's writes in its own count).
    long long dataVersion() override { return (fallback_ ? fallback_->dataVersion() : 0) + serverWrites_; }
    // the server takes "who" from the login token; the fallback (direct file) is told who is logged in
    void setAuditActor(const std::string& actor) override { if (fallback_) fallback_->setAuditActor(actor); }
    void setAuditReason(const std::string& reason) override { reason_ = reason; if (fallback_) fallback_->setAuditReason(reason); }   // sent with every call (X-Audit-Reason)

#include "HttpConnStubs.inc"

private:
public:
    struct Resp { int status = 0; std::string body; };
private:
    Resp call(const wchar_t* verb, const std::string& path, const std::string& body = "");
    bool okCall(const wchar_t* verb, const std::string& path, const std::string& body = "");   // 2xx, else lastError_
    std::vector<Payment> payments(const std::string& path);
    std::vector<MoneyPayment> money(const std::string& path);
    void notPorted(const char* method) { lastError_ = std::string("Not on the server yet: ") + method; }
    DataConn* fallback_ = nullptr;

    void* session_ = nullptr;      // HINTERNET
    std::wstring host_;
    int port_ = 0;
    bool https_ = false;
    std::string token_, role_, realRole_, username_, lastError_, reason_;
    long long serverWrites_ = 0;
};
