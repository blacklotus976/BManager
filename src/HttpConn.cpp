#include "HttpConn.h"
#include <nlohmann/json.hpp>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#endif

using json = nlohmann::json;

// ---- the models as JSON: the field names are the C++ ones (the backend uses the same snake_case names) ----
static json ToJson(const User& u) {
    return {{"id", u.id}, {"full_name", u.full_name}, {"phone", u.phone}, {"special_code", u.special_code}, {"code", u.code},
            {"extra_json", u.extra_json}, {"manager_name", u.manager_name}, {"created_at", u.created_at}, {"apartment_id", u.apartment_id},
            {"kind", u.kind}, {"email", u.email}, {"afm", u.afm}, {"client_building_id", u.client_building_id}, {"resident", u.resident},
            {"address", u.address}, {"area", u.area}, {"postal_code", u.postal_code}, {"building_id", u.building_id}, {"apartment", u.apartment}};
}
static User UserFrom(const json& j) {
    User u;
    u.id = j.value("id", -1); u.full_name = j.value("full_name", ""); u.phone = j.value("phone", ""); u.special_code = j.value("special_code", "");
    u.code = j.value("code", ""); u.extra_json = j.value("extra_json", ""); u.manager_name = j.value("manager_name", "");
    u.created_at = j.value("created_at", ""); u.apartment_id = j.value("apartment_id", -1); u.kind = j.value("kind", "person");
    u.email = j.value("email", ""); u.afm = j.value("afm", ""); u.client_building_id = j.value("client_building_id", -1);
    u.resident = j.value("resident", false); u.address = j.value("address", ""); u.area = j.value("area", "");
    u.postal_code = j.value("postal_code", ""); u.building_id = j.value("building_id", -1); u.apartment = j.value("apartment", "");
    return u;
}
static json ToJson(const Building& b) {
    return {{"id", b.id}, {"address", b.address}, {"area", b.area}, {"postal_code", b.postal_code}, {"afm", b.afm}, {"created_at", b.created_at}};
}
static Building BuildingFrom(const json& j) {
    Building b;
    b.id = j.value("id", -1); b.address = j.value("address", ""); b.area = j.value("area", ""); b.postal_code = j.value("postal_code", "");
    b.afm = j.value("afm", ""); b.created_at = j.value("created_at", "");
    return b;
}
static Apartment ApartmentFrom(const json& j) {
    Apartment a; a.id = j.value("id", -1); a.building_id = j.value("building_id", -1); a.label = j.value("label", ""); return a;
}
template <class T, class F> static std::vector<T> ListFrom(const std::string& body, F from) {
    std::vector<T> out;
    json j = json::parse(body, nullptr, false);
    if (j.is_array()) for (auto& e : j) out.push_back(from(e));
    return out;
}

// %-encodes a value for a URL query (UTF-8 bytes)
static std::string UrlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

#ifdef _WIN32
static std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

HttpConn::HttpConn(const std::string& host, int port, bool https) : host_(Wide(host)), port_(port), https_(https) {
    session_ = WinHttpOpen(L"BManager/2", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
}
HttpConn::~HttpConn() { if (session_) WinHttpCloseHandle(session_); }

HttpConn::Resp HttpConn::call(const wchar_t* verb, const std::string& path, const std::string& body) {
    Resp r;
    if (!session_) { lastError_ = "HTTP is not available."; return r; }
    HINTERNET con = WinHttpConnect(session_, host_.c_str(), (INTERNET_PORT)port_, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, verb, Wide(path).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             https_ ? WINHTTP_FLAG_SECURE : 0) : nullptr;
    std::wstring headers = L"Content-Type: application/json; charset=utf-8\r\nAccept: application/json\r\n";
    if (!token_.empty()) headers += L"Authorization: Bearer " + Wide(token_) + L"\r\n";
    if (!reason_.empty()) headers += L"X-Audit-Reason: " + Wide(UrlEncode(reason_)) + L"\r\n";   // headers are ASCII: %-encoded UTF-8
    bool sent = req && WinHttpSendRequest(req, headers.c_str(), (DWORD)-1L, body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(),
                                          (DWORD)body.size(), (DWORD)body.size(), 0) && WinHttpReceiveResponse(req, nullptr);
    if (sent) {
        DWORD status = 0, size = sizeof(status);
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
        r.status = (int)status;
        for (DWORD avail = 0; WinHttpQueryDataAvailable(req, &avail) && avail > 0;) {
            std::string chunk(avail, '\0'); DWORD got = 0;
            if (!WinHttpReadData(req, chunk.data(), avail, &got) || got == 0) break;
            r.body.append(chunk.data(), got);
        }
    } else lastError_ = "Ο διακομιστής δεν απαντά (σφάλμα " + std::to_string(GetLastError()) + ").";
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (r.status >= 200 && r.status < 300 && std::wstring(verb) != L"GET" && path.rfind("/api/auth/", 0) != 0) serverWrites_++;
    if (r.status >= 400) {
        json j = json::parse(r.body, nullptr, false);
        lastError_ = j.is_object() && j.contains("error") ? j["error"].get<std::string>() : "HTTP " + std::to_string(r.status);
    }
    return r;
}
#else
HttpConn::HttpConn(const std::string&, int port, bool https) : port_(port), https_(https) {}
HttpConn::~HttpConn() {}
HttpConn::Resp HttpConn::call(const wchar_t*, const std::string&, const std::string&) { lastError_ = "HttpConn: Windows only for now."; return {}; }
#endif

bool HttpConn::okCall(const wchar_t* verb, const std::string& path, const std::string& body) {
    Resp r = call(verb, path, body);
    return r.status >= 200 && r.status < 300;
}

bool HttpConn::login(const std::string& username, const std::string& password) {
    token_.clear();
    Resp r = call(L"POST", "/api/auth/login", json{{"username", username}, {"password", password}}.dump());
    if (r.status != 200) return false;
    json j = json::parse(r.body, nullptr, false);
    if (!j.is_object()) { lastError_ = "Bad answer from the server."; return false; }
    token_ = j.value("token", ""); role_ = j.value("role", ""); username_ = j.value("username", username); realRole_ = role_;
    return !token_.empty();
}

int HttpConn::portedCount() { return HTTPCONN_PORTED; }

bool HttpConn::healthy() {
    std::string keep; keep.swap(lastError_);
    bool ok = call(L"GET", "/health").status == 200;
    lastError_.swap(keep);
    return ok;
}

bool HttpConn::actAs(const std::string& role) {
    Resp r = call(L"POST", "/api/auth/act-as", json{{"role", role}}.dump());
    if (r.status != 200) return false;
    json j = json::parse(r.body, nullptr, false);
    if (!j.is_object() || j.value("token", "").empty()) { lastError_ = "Bad answer from the server."; return false; }
    token_ = j.value("token", ""); role_ = j.value("role", "");
    return true;
}

bool HttpConn::setupNeeded() {
    Resp r = call(L"GET", "/api/auth/setup");
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() && j.value("needed", false);
}

bool HttpConn::setupFirstAdmin(const std::string& username, const std::string& password) {
    if (!okCall(L"POST", "/api/auth/setup", json{{"username", username}, {"password", password}}.dump())) return false;
    return login(username, password);
}

bool HttpConn::createAccount(const std::string& username, const std::string& password, const std::string& role) {
    return okCall(L"POST", "/api/auth/accounts", json{{"username", username}, {"password", password}, {"role", role}}.dump());
}

std::vector<HttpConn::Account> HttpConn::accounts() {
    Resp r = call(L"GET", "/api/auth/accounts");
    return r.status == 200 ? ListFrom<Account>(r.body, [](const json& j) {
        Account a; a.id = j.value("id", -1); a.username = j.value("username", ""); a.role = j.value("role", "");
        a.active = j.value("active", true); a.created_at = j.value("created_at", "");
        a.last_login_at = j.contains("last_login_at") && j["last_login_at"].is_string() ? j["last_login_at"].get<std::string>() : "";
        return a; }) : std::vector<Account>{};
}

bool HttpConn::setAccountActive(int id, bool active) {
    return okCall(L"PUT", "/api/auth/accounts/" + std::to_string(id) + "/active", json{{"active", active}}.dump());
}

// --- Users ---
std::vector<User> HttpConn::searchUsers(const std::string& query, int offset, int limit) {
    Resp r = call(L"GET", "/api/users/search?q=" + UrlEncode(query) + "&offset=" + std::to_string(offset) + "&limit=" + std::to_string(limit));
    return r.status == 200 ? ListFrom<User>(r.body, UserFrom) : std::vector<User>{};
}
std::vector<User> HttpConn::advancedSearchUsers(const User& criteria, const std::string& idQuery) {
    Resp r = call(L"POST", "/api/users/advanced-search", json{{"criteria", ToJson(criteria)}, {"id_query", idQuery}}.dump());
    return r.status == 200 ? ListFrom<User>(r.body, UserFrom) : std::vector<User>{};
}
bool HttpConn::addUser(const User& user) { return okCall(L"POST", "/api/users", ToJson(user).dump()); }
bool HttpConn::editUser(int id, const User& user) { return okCall(L"PUT", "/api/users/" + std::to_string(id), ToJson(user).dump()); }
bool HttpConn::removeUser(int id) { return okCall(L"DELETE", "/api/users/" + std::to_string(id)); }
std::string HttpConn::userDeletedAt(int id) {
    Resp r = call(L"GET", "/api/users/" + std::to_string(id) + "/deleted-at");
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("value", "") : "";
}
User HttpConn::getUserById(int id) {
    Resp r = call(L"GET", "/api/users/" + std::to_string(id));
    if (r.status == 404) lastError_.clear();               // "no such client" is an empty User, as SqliteConn answers
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? UserFrom(j) : User{};
}

// --- Buildings & apartments ---
std::vector<Building> HttpConn::getBuildings() {
    Resp r = call(L"GET", "/api/buildings");
    return r.status == 200 ? ListFrom<Building>(r.body, BuildingFrom) : std::vector<Building>{};
}
Building HttpConn::getBuildingById(int id) {
    Resp r = call(L"GET", "/api/buildings/" + std::to_string(id));
    if (r.status == 404) lastError_.clear();
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? BuildingFrom(j) : Building{};
}
int HttpConn::addBuilding(const Building& b) {
    Resp r = call(L"POST", "/api/buildings", ToJson(b).dump());
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("id", -1) : -1;
}
bool HttpConn::editBuilding(int id, const Building& b) { return okCall(L"PUT", "/api/buildings/" + std::to_string(id), ToJson(b).dump()); }
bool HttpConn::removeBuilding(int id) { return okCall(L"DELETE", "/api/buildings/" + std::to_string(id)); }
std::vector<Apartment> HttpConn::getApartmentsForBuilding(int buildingId) {
    Resp r = call(L"GET", "/api/buildings/" + std::to_string(buildingId) + "/apartments");
    return r.status == 200 ? ListFrom<Apartment>(r.body, ApartmentFrom) : std::vector<Apartment>{};
}
int HttpConn::addApartment(int buildingId, const std::string& label) {
    Resp r = call(L"POST", "/api/buildings/" + std::to_string(buildingId) + "/apartments", json{{"label", label}}.dump());
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("id", -1) : -1;
}
bool HttpConn::editApartment(int id, const std::string& label) { return okCall(L"PUT", "/api/apartments/" + std::to_string(id), json{{"label", label}}.dump()); }
bool HttpConn::removeApartment(int id) { return okCall(L"DELETE", "/api/apartments/" + std::to_string(id)); }

// --- Apartment history ---
static json ToJson(const Residency& r) {
    return {{"id", r.id}, {"user_id", r.user_id}, {"apartment_id", r.apartment_id}, {"from_date", r.from_date}, {"to_date", r.to_date}};
}
static Residency ResidencyFrom(const json& j) {
    Residency r; r.id = j.value("id", -1); r.user_id = j.value("user_id", -1); r.apartment_id = j.value("apartment_id", -1);
    r.from_date = j.value("from_date", ""); r.to_date = j.value("to_date", ""); return r;
}
std::vector<Residency> HttpConn::getResidencies(int apartmentId) {
    Resp r = call(L"GET", "/api/apartments/" + std::to_string(apartmentId) + "/residencies");
    return r.status == 200 ? ListFrom<Residency>(r.body, ResidencyFrom) : std::vector<Residency>{};
}
std::vector<Residency> HttpConn::getUserResidencies(int userId) {
    Resp r = call(L"GET", "/api/users/" + std::to_string(userId) + "/residencies");
    return r.status == 200 ? ListFrom<Residency>(r.body, ResidencyFrom) : std::vector<Residency>{};
}
bool HttpConn::setResidencyHistory(int userId, const std::vector<Residency>& history) {
    json a = json::array(); for (auto& h : history) a.push_back(ToJson(h));
    return okCall(L"PUT", "/api/users/" + std::to_string(userId) + "/residencies", a.dump());
}
int HttpConn::getApartmentOnDate(int userId, int y, int m, int d) {
    Resp r = call(L"GET", "/api/users/" + std::to_string(userId) + "/apartment-on?y=" + std::to_string(y) + "&m=" + std::to_string(m) + "&d=" + std::to_string(d));
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("id", -1) : -1;
}

// --- Ένοικοι (residents) ---
static json ToJson(const DataConn::Resident& r) {
    return {{"id", r.id}, {"user_id", r.user_id}, {"apartment_id", r.apartment_id}, {"full_name", r.full_name}, {"phone", r.phone}, {"email", r.email},
            {"start_date", r.start_date}, {"end_date", r.end_date}, {"note", r.note}, {"created_at", r.created_at}, {"building_id", r.building_id},
            {"apartment", r.apartment}, {"building", r.building}, {"legacy_user_id", r.legacy_user_id}, {"exit_owed", r.exit_owed}};
}
static DataConn::Resident ResidentFrom(const json& j) {
    DataConn::Resident r;
    r.id = j.value("id", -1); r.user_id = j.value("user_id", -1); r.apartment_id = j.value("apartment_id", -1); r.full_name = j.value("full_name", "");
    r.phone = j.value("phone", ""); r.email = j.value("email", ""); r.start_date = j.value("start_date", ""); r.end_date = j.value("end_date", "");
    r.note = j.value("note", ""); r.created_at = j.value("created_at", ""); r.building_id = j.value("building_id", -1);
    r.apartment = j.value("apartment", ""); r.building = j.value("building", ""); r.legacy_user_id = j.value("legacy_user_id", -1);
    r.exit_owed = j.value("exit_owed", 0.0);
    return r;
}
std::vector<DataConn::Resident> HttpConn::getResidents(int buildingId, bool includeEnded) {
    Resp r = call(L"GET", "/api/buildings/" + std::to_string(buildingId) + "/residents?include_ended=" + (includeEnded ? "true" : "false"));
    return r.status == 200 ? ListFrom<Resident>(r.body, ResidentFrom) : std::vector<Resident>{};
}
std::vector<DataConn::Resident> HttpConn::getResidentStays(int userId) {
    Resp r = call(L"GET", "/api/users/" + std::to_string(userId) + "/resident-stays");
    return r.status == 200 ? ListFrom<Resident>(r.body, ResidentFrom) : std::vector<Resident>{};
}
DataConn::Resident HttpConn::getResidentById(int id) {
    Resp r = call(L"GET", "/api/residents/" + std::to_string(id));
    if (r.status == 404) lastError_.clear();
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? ResidentFrom(j) : Resident{};
}
int HttpConn::residentUserFor(int anyUserId) {
    Resp r = call(L"GET", "/api/users/" + std::to_string(anyUserId) + "/resident-user");
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("id", -1) : -1;
}
int HttpConn::addResident(const Resident& res, int reuseOf) {
    Resp r = call(L"POST", "/api/residents?reuse_of=" + std::to_string(reuseOf), ToJson(res).dump());
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("id", -1) : -1;
}
bool HttpConn::endResident(int id, const std::string& endDate) {
    return okCall(L"POST", "/api/residents/" + std::to_string(id) + "/end", json{{"end_date", endDate}}.dump());
}
bool HttpConn::editResident(int id, const std::string& name, const std::string& phone, const std::string& email, const std::string& note) {
    return okCall(L"PUT", "/api/residents/" + std::to_string(id), json{{"full_name", name}, {"phone", phone}, {"email", email}, {"note", note}}.dump());
}

// --- Services & packages ---
static json ToJson(const Service& s) {
    return {{"id", s.id}, {"label", s.label}, {"code", s.code}, {"extra_notes", s.extra_notes}, {"created_at", s.created_at},
            {"suggested_price", s.suggested_price}, {"cost_price", s.cost_price}};
}
static Service ServiceFrom(const json& j) {
    Service s; s.id = j.value("id", -1); s.label = j.value("label", ""); s.code = j.value("code", ""); s.extra_notes = j.value("extra_notes", "");
    s.created_at = j.value("created_at", ""); s.suggested_price = j.value("suggested_price", 0.0); s.cost_price = j.value("cost_price", 0.0);
    return s;
}
static MasterService MasterServiceFrom(const json& j) {
    MasterService m; m.id = j.value("id", -1); m.label = j.value("label", ""); m.created_at = j.value("created_at", ""); return m;
}
std::vector<Service> HttpConn::searchServices(const std::string& query, int offset, int limit) {
    Resp r = call(L"GET", "/api/services/search?q=" + UrlEncode(query) + "&offset=" + std::to_string(offset) + "&limit=" + std::to_string(limit));
    return r.status == 200 ? ListFrom<Service>(r.body, ServiceFrom) : std::vector<Service>{};
}
std::vector<Service> HttpConn::advancedSearchServices(const std::string& label, const std::string& extra_notes, const std::string& idQuery) {
    Resp r = call(L"POST", "/api/services/advanced-search", json{{"label", label}, {"extra_notes", extra_notes}, {"id_query", idQuery}}.dump());
    return r.status == 200 ? ListFrom<Service>(r.body, ServiceFrom) : std::vector<Service>{};
}
bool HttpConn::addService(int userId, const Service& service) { return addServiceGetId(userId, service) >= 0; }
int HttpConn::addServiceGetId(int userId, const Service& service) {
    Resp r = call(L"POST", "/api/services?user_id=" + std::to_string(userId), ToJson(service).dump());
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("id", -1) : -1;
}
bool HttpConn::editService(int id, const Service& service) { return okCall(L"PUT", "/api/services/" + std::to_string(id), ToJson(service).dump()); }
bool HttpConn::removeService(int id) { return okCall(L"DELETE", "/api/services/" + std::to_string(id)); }
Service HttpConn::getServiceById(int id) {
    Resp r = call(L"GET", "/api/services/" + std::to_string(id));
    if (r.status == 404) lastError_.clear();
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? ServiceFrom(j) : Service{};
}
std::vector<Service> HttpConn::getServicesForUser(int userId) {
    Resp r = call(L"GET", "/api/users/" + std::to_string(userId) + "/services");
    return r.status == 200 ? ListFrom<Service>(r.body, ServiceFrom) : std::vector<Service>{};
}
std::vector<User> HttpConn::getUsersForService(int serviceId) {
    Resp r = call(L"GET", "/api/services/" + std::to_string(serviceId) + "/users");
    return r.status == 200 ? ListFrom<User>(r.body, UserFrom) : std::vector<User>{};
}
bool HttpConn::addServiceUser(int serviceId, int userId) {
    return okCall(L"POST", "/api/services/" + std::to_string(serviceId) + "/users/" + std::to_string(userId));
}
std::vector<MasterService> HttpConn::getMasterServices() {
    Resp r = call(L"GET", "/api/packages");
    return r.status == 200 ? ListFrom<MasterService>(r.body, MasterServiceFrom) : std::vector<MasterService>{};
}
std::vector<Service> HttpConn::getMasterServiceComponents(int masterServiceId) {
    Resp r = call(L"GET", "/api/packages/" + std::to_string(masterServiceId) + "/components");
    return r.status == 200 ? ListFrom<Service>(r.body, ServiceFrom) : std::vector<Service>{};
}
int HttpConn::addMasterService(const std::string& label) {
    Resp r = call(L"POST", "/api/packages", json{{"label", label}}.dump());
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("id", -1) : -1;
}
bool HttpConn::addMasterServiceComponent(int masterServiceId, int serviceId) {
    return okCall(L"POST", "/api/packages/" + std::to_string(masterServiceId) + "/components/" + std::to_string(serviceId));
}
bool HttpConn::removeMasterServiceComponent(int masterServiceId, int serviceId) {
    return okCall(L"DELETE", "/api/packages/" + std::to_string(masterServiceId) + "/components/" + std::to_string(serviceId));
}
bool HttpConn::removeMasterService(int id) { return okCall(L"DELETE", "/api/packages/" + std::to_string(id)); }
bool HttpConn::renameMasterService(int id, const std::string& label) { return okCall(L"PUT", "/api/packages/" + std::to_string(id), json{{"label", label}}.dump()); }
std::vector<DataConn::MasterServiceSummary> HttpConn::getMasterServiceSummaries() {
    Resp r = call(L"GET", "/api/packages/summaries");
    std::vector<MasterServiceSummary> out;
    json j = json::parse(r.body, nullptr, false);
    if (r.status != 200 || !j.is_array()) return out;
    for (auto& e : j) {
        MasterServiceSummary m;
        if (e.contains("master_service")) m.masterService = MasterServiceFrom(e["master_service"]);
        if (e.contains("components")) for (auto& c : e["components"]) m.components.push_back(ServiceFrom(c));
        if (e.contains("component_rosters")) for (auto& roster : e["component_rosters"]) {
            std::vector<User> us; for (auto& u : roster) us.push_back(UserFrom(u)); m.componentRosters.push_back(us);
        }
        out.push_back(m);
    }
    return out;
}

// --- Payments (charge lines) and money ---
static json ToJson(const Payment& p) {
    return {{"id", p.id}, {"service_id", p.service_id}, {"user_id", p.user_id}, {"year", p.year}, {"month", p.month}, {"day", p.day},
            {"amount_due", p.amount_due}, {"amount_paid", p.amount_paid}, {"balance", p.balance}, {"status", p.status}, {"notes", p.notes},
            {"direction", p.direction}, {"resolution_date", p.resolution_date}, {"resolved_at", p.resolved_at}, {"apartment_id", p.apartment_id},
            {"created_at", p.created_at}, {"receipt_id", p.receipt_id}, {"batch_id", p.batch_id}, {"joint_op_id", p.joint_op_id},
            {"contract_id", p.contract_id}, {"used_offer_id", p.used_offer_id}, {"used_offer_name", p.used_offer_name},
            {"used_list_price", p.used_list_price}, {"used_discount", p.used_discount}, {"partner_id", p.partner_id},
            {"offer_id", p.offer_id}, {"list_price", p.list_price}};
}
static Payment PaymentFrom(const json& j) {
    Payment p;
    p.id = j.value("id", -1); p.service_id = j.value("service_id", -1); p.user_id = j.value("user_id", -1);
    p.year = j.value("year", 0); p.month = j.value("month", 0); p.day = j.value("day", 1);
    p.amount_due = j.value("amount_due", 0.0); p.amount_paid = j.value("amount_paid", 0.0); p.balance = j.value("balance", 0.0);
    p.status = j.value("status", ""); p.notes = j.value("notes", ""); p.direction = j.value("direction", "in");
    p.resolution_date = j.value("resolution_date", ""); p.resolved_at = j.value("resolved_at", ""); p.apartment_id = j.value("apartment_id", -1);
    p.created_at = j.value("created_at", ""); p.receipt_id = j.value("receipt_id", -1); p.batch_id = j.value("batch_id", -1);
    p.joint_op_id = j.value("joint_op_id", -1); p.contract_id = j.value("contract_id", -1); p.used_offer_id = j.value("used_offer_id", -1);
    p.used_offer_name = j.value("used_offer_name", ""); p.used_list_price = j.value("used_list_price", 0.0); p.used_discount = j.value("used_discount", 0.0);
    return p;
}
static json ToJson(const MoneyPayment& m) {
    return {{"id", m.id}, {"user_id", m.user_id}, {"pay_date", m.pay_date}, {"amount", m.amount}, {"direction", m.direction}, {"method", m.method},
            {"reference", m.reference}, {"notes", m.notes}, {"receipt_id", m.receipt_id}, {"batch_id", m.batch_id}, {"created_at", m.created_at},
            {"allocated", m.allocated}, {"who", m.who}, {"what", m.what}};
}
static MoneyPayment MoneyFrom(const json& j) {
    MoneyPayment m;
    m.id = j.value("id", -1); m.user_id = j.value("user_id", -1); m.pay_date = j.value("pay_date", ""); m.amount = j.value("amount", 0.0);
    m.direction = j.value("direction", "in"); m.method = j.value("method", "unspecified"); m.reference = j.value("reference", "");
    m.notes = j.value("notes", ""); m.receipt_id = j.value("receipt_id", -1); m.batch_id = j.value("batch_id", -1);
    m.created_at = j.value("created_at", ""); m.allocated = j.value("allocated", 0.0); m.who = j.value("who", ""); m.what = j.value("what", "");
    return m;
}
static json ToJson(const Receipt& r) {
    return {{"id", r.id}, {"series", r.series}, {"number", r.number}, {"issue_date", r.issue_date}, {"user_id", r.user_id}, {"building_id", r.building_id},
            {"total", r.total}, {"method", r.method}, {"rf_code", r.rf_code}, {"paper_ref", r.paper_ref}, {"bank_ref", r.bank_ref}, {"notes", r.notes},
            {"status", r.status}, {"void_reason", r.void_reason}, {"voided_at", r.voided_at}, {"created_at", r.created_at}, {"kind", r.kind}};
}
static int IdOf(const HttpConn::Resp& r) {
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("id", -1) : -1;
}
std::vector<Payment> HttpConn::payments(const std::string& path) {
    Resp r = call(L"GET", path);
    return r.status == 200 ? ListFrom<Payment>(r.body, PaymentFrom) : std::vector<Payment>{};
}
std::vector<MoneyPayment> HttpConn::money(const std::string& path) {
    Resp r = call(L"GET", path);
    return r.status == 200 ? ListFrom<MoneyPayment>(r.body, MoneyFrom) : std::vector<MoneyPayment>{};
}
bool HttpConn::addPayment(const Payment& p) { return okCall(L"POST", "/api/charges", ToJson(p).dump()); }
int HttpConn::addPaymentBatch(const std::vector<Payment>& lines, const std::string& label) {
    json a = json::array(); for (auto& p : lines) a.push_back(ToJson(p));
    Resp r = call(L"POST", "/api/charges/batch", json{{"payments", a}, {"label", label}}.dump());
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("id", -1) : -1;
}
bool HttpConn::editPayment(int id, const Payment& p) { return okCall(L"PUT", "/api/charges/" + std::to_string(id), ToJson(p).dump()); }
bool HttpConn::payOutCharge(int chargeId, double amount, const std::string& payDate) {
    return okCall(L"POST", "/api/charges/" + std::to_string(chargeId) + "/pay-out", json{{"amount", amount}, {"pay_date", payDate}}.dump());
}
bool HttpConn::removePayment(int id) { return okCall(L"DELETE", "/api/charges/" + std::to_string(id)); }
Payment HttpConn::getPaymentById(int id) {
    Resp r = call(L"GET", "/api/charges/" + std::to_string(id));
    if (r.status == 404) lastError_.clear();
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? PaymentFrom(j) : Payment{};
}
std::vector<Payment> HttpConn::getPaymentsForService(int id) { return payments("/api/services/" + std::to_string(id) + "/charges"); }
std::vector<Payment> HttpConn::getPaymentsForUser(int id) { return payments("/api/users/" + std::to_string(id) + "/charges"); }
std::vector<Payment> HttpConn::getPaymentsForApartment(int id) { return payments("/api/apartments/" + std::to_string(id) + "/charges"); }
std::vector<Payment> HttpConn::getFuturePayments() { return payments("/api/charges/future"); }
std::vector<Payment> HttpConn::getRecentPayments(int limit) { return payments("/api/charges/recent?limit=" + std::to_string(limit)); }
std::vector<Payment> HttpConn::getAllPayments() { return payments("/api/charges"); }
std::vector<Payment> HttpConn::getOpenCharges(int userId) { return payments("/api/users/" + std::to_string(userId) + "/open-charges"); }
std::vector<Payment> HttpConn::advancedSearchPayments(const std::string& year, const std::string& month, const std::string& day,
                                                      const std::string& amount_due_query, const std::string& amount_paid_query,
                                                      const std::string& status, const std::string& direction,
                                                      const std::string& notes, const std::string& resolution_date,
                                                      const std::string& userName, const std::string& serviceLabel,
                                                      const std::string& idQuery, const std::string& serviceIdQuery,
                                                      const std::string& userIdQuery) {
    json q = {{"year", year}, {"month", month}, {"day", day}, {"amount_due_query", amount_due_query}, {"amount_paid_query", amount_paid_query},
              {"status", status}, {"direction", direction}, {"notes", notes}, {"resolution_date", resolution_date}, {"user_name", userName},
              {"service_label", serviceLabel}, {"id_query", idQuery}, {"service_id_query", serviceIdQuery}, {"user_id_query", userIdQuery}};
    Resp r = call(L"POST", "/api/charges/search", q.dump());
    return r.status == 200 ? ListFrom<Payment>(r.body, PaymentFrom) : std::vector<Payment>{};
}
int HttpConn::recordPayment(const MoneyPayment& m, const std::vector<Allocation>& allocations, const Receipt* receipt) {
    json a = json::array();
    for (auto& x : allocations) a.push_back({{"payment_id", x.payment_id}, {"charge_id", x.charge_id}, {"amount", x.amount}});
    return IdOf(call(L"POST", "/api/money", json{{"money", ToJson(m)}, {"allocations", a}, {"receipt", receipt ? ToJson(*receipt) : json(nullptr)}}.dump()));
}
std::vector<MoneyPayment> HttpConn::getMoneyForUser(int userId) { return money("/api/users/" + std::to_string(userId) + "/money"); }
std::vector<MoneyPayment> HttpConn::getRecentMoney(int limit) { return money("/api/money/recent?limit=" + std::to_string(limit)); }
std::vector<MoneyPayment> HttpConn::getMoneyForCharge(int chargeId) { return money("/api/charges/" + std::to_string(chargeId) + "/money"); }
std::vector<Allocation> HttpConn::getAllocationsForMoney(int paymentId) {
    Resp r = call(L"GET", "/api/money/" + std::to_string(paymentId) + "/allocations");
    return r.status == 200 ? ListFrom<Allocation>(r.body, [](const json& j) {
        return Allocation{j.value("payment_id", -1), j.value("charge_id", -1), j.value("amount", 0.0)}; }) : std::vector<Allocation>{};
}
double HttpConn::getClientCredit(int userId) {
    Resp r = call(L"GET", "/api/users/" + std::to_string(userId) + "/credit");
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("value", 0.0) : 0.0;
}
int HttpConn::issueReceiptForMoney(const Receipt& rc, const std::vector<int>& moneyIds) {
    return IdOf(call(L"POST", "/api/money/receipt", json{{"receipt", ToJson(rc)}, {"money_ids", moneyIds}}.dump()));
}

// ---- Διαχείριση: the buildings we manage and their monthly expenses ----
static json ToJson(const DataConn::BillReason& r) {
    return {{"reason", r.reason}, {"amount", r.amount}, {"partner_id", r.partner_id}, {"partner", r.partner}, {"is_fee", r.is_fee}};
}
static json ToJson(const JointShare& s) {
    return {{"apartment_id", s.apartment_id}, {"user_id", s.user_id}, {"amount", s.amount}, {"included", s.included},
            {"exclude_reason", s.exclude_reason}, {"paid", s.paid}};
}
static json BillBody(const std::string& ym, const std::string& note, const std::vector<DataConn::BillReason>& reasons, const std::vector<JointShare>& shares) {
    json r = json::array(), s = json::array();
    for (auto& x : reasons) r.push_back(ToJson(x));
    for (auto& x : shares) s.push_back(ToJson(x));
    return {{"ym", ym}, {"note", note}, {"reasons", r}, {"shares", s}};
}
std::vector<DataConn::ManagedRow> HttpConn::pageManagedBuildings(const std::string& text, const SortSpec& sort, int offset, int limit) {
    json so = json::array(); for (auto& [col, asc] : sort) so.push_back({{"col", col}, {"asc", asc}});
    Resp r = call(L"POST", "/api/managed/page", json{{"text", text}, {"sort", so}, {"offset", offset}, {"limit", limit}}.dump());
    return r.status == 200 ? ListFrom<ManagedRow>(r.body, [](const json& j) {
        ManagedRow m; m.building_id = j.value("building_id", -1); m.user_id = j.value("user_id", -1); m.address = j.value("address", "");
        m.afm = j.value("afm", ""); m.phone = j.value("phone", ""); m.email = j.value("email", ""); m.special_code = j.value("special_code", "");
        m.apartments = j.value("apartments", 0); m.fund = j.value("fund", 0.0); m.owed = j.value("owed", 0.0);
        m.initialFund = j.value("initial_fund", 0.0); m.fee = j.value("fee", -1.0); return m; }) : std::vector<ManagedRow>{};
}
int HttpConn::countManagedBuildings(const std::string& text) {
    Resp r = call(L"GET", "/api/managed/count?text=" + UrlEncode(text));
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? (int)j.value("value", 0.0) : 0;
}
int HttpConn::buildingClientId(int buildingId) {
    Resp r = call(L"GET", "/api/buildings/" + std::to_string(buildingId) + "/client");
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("id", -1) : -1;
}
int HttpConn::addMonthlyBill(int buildingId, const std::string& ym, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& shares) {
    return IdOf(call(L"POST", "/api/buildings/" + std::to_string(buildingId) + "/monthly-bills", BillBody(ym, note, reasons, shares).dump()));
}
std::vector<DataConn::MonthlyBill> HttpConn::getMonthlyBills(int buildingId, const std::string& ym, bool openOnly) {
    Resp r = call(L"GET", "/api/buildings/" + std::to_string(buildingId) + "/monthly-bills?ym=" + UrlEncode(ym) + "&open_only=" + (openOnly ? "true" : "false"));
    return r.status == 200 ? ListFrom<MonthlyBill>(r.body, [](const json& j) {
        MonthlyBill b; b.id = j.value("id", -1); b.building_id = j.value("building_id", -1); b.op_id = j.value("op_id", -1); b.ym = j.value("ym", "");
        b.status = j.value("status", "open"); b.resolved_date = j.value("resolved_date", ""); b.note = j.value("note", ""); b.created_at = j.value("created_at", "");
        b.total = j.value("total", 0.0); b.covered = j.value("covered", 0.0); b.collected = j.value("collected", 0.0); b.owed = j.value("owed", 0.0);
        b.whole = j.value("whole", false); return b; }) : std::vector<MonthlyBill>{};
}
std::vector<DataConn::BillReason> HttpConn::getBillReasons(int billId) {
    Resp r = call(L"GET", "/api/monthly-bills/" + std::to_string(billId) + "/reasons");
    return r.status == 200 ? ListFrom<BillReason>(r.body, [](const json& j) {
        BillReason x; x.reason = j.value("reason", ""); x.amount = j.value("amount", 0.0); x.partner_id = j.value("partner_id", -1);
        x.partner = j.value("partner", ""); x.is_fee = j.value("is_fee", false); return x; }) : std::vector<BillReason>{};
}
std::vector<DataConn::BillShare> HttpConn::getBillShares(int billId) {
    Resp r = call(L"GET", "/api/monthly-bills/" + std::to_string(billId) + "/shares");
    return r.status == 200 ? ListFrom<BillShare>(r.body, [](const json& j) {
        BillShare s; s.user_id = j.value("user_id", -1); s.apartment_id = j.value("apartment_id", -1); s.name = j.value("name", "");
        s.apartment = j.value("apartment", ""); s.amount = j.value("amount", 0.0); s.paid = j.value("paid", 0.0); s.balance = j.value("balance", 0.0);
        if (j.contains("charges") && j["charges"].is_array()) for (auto& c : j["charges"]) s.charges.push_back(c.get<int>());
        return s; }) : std::vector<BillShare>{};
}
bool HttpConn::resolveMonthlyBill(int billId, const std::string& date) {
    return okCall(L"POST", "/api/monthly-bills/" + std::to_string(billId) + "/resolve", json{{"date", date}}.dump());
}
bool HttpConn::cancelMonthlyBill(int billId) { return okCall(L"DELETE", "/api/monthly-bills/" + std::to_string(billId)); }
bool HttpConn::editMonthlyBill(int billId, const std::string& note, const std::vector<BillReason>& reasons, const std::vector<JointShare>& shares, double* returned) {
    if (returned) *returned = 0;
    Resp r = call(L"PUT", "/api/monthly-bills/" + std::to_string(billId), BillBody("", note, reasons, shares).dump());
    if (r.status != 200) return false;
    json j = json::parse(r.body, nullptr, false);
    if (returned && j.is_object()) *returned = j.value("returned", 0.0);
    return true;
}
double HttpConn::lastBillFee(int buildingId) {
    Resp r = call(L"GET", "/api/buildings/" + std::to_string(buildingId) + "/last-fee");
    json j = json::parse(r.body, nullptr, false);
    return r.status == 200 && j.is_object() ? j.value("value", -1.0) : -1.0;
}
