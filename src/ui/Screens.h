// What the screens share besides Open.h: the types they pass around, and each screen's functions (and the little
// state) another screen uses, grouped by the file that defines them.
#pragma once
#include "AppCore.h"
#include "Pickers.h"
#include "ListView.h"
#include "Open.h"

// ---------------------------------------------------------------------------
// BUILDINGS SCREEN ("Πολυκατοικίες") -- buildings are REAL stored entities
// (address, area, ΤΚ, building ΑΦΜ) with their own list of apartments. A client
// only points at the apartment they live in (users.apartment_id), so a building
// exists whether or not anyone lives in it, and vacant apartments are visible.
// Left pane = building index; right pane = building info + per-apartment table.
// ---------------------------------------------------------------------------
struct Money4 { double collected = 0.0, paidOut = 0.0, owedIn = 0.0, owedOut = 0.0; };

// Money is counted where it happened: by the apartment stored on each charge. A resident's row shows only what
// they did IN THIS apartment; what earlier residents did there is a separate row. So every charge is counted
// exactly once, in one apartment of one building (a client who moved is never counted in two buildings).
struct AptAgg {
    Apartment apt;
    std::vector<int> userIndices;    // residents, indices into g_app.users
    std::vector<Money4> residentMoney;   // parallel to userIndices: their charges at this apartment
    std::vector<int> formerUserIds;      // earlier residents who have charges here
    Money4 former;                       // their charges here
    double collected = 0.0, paidOut = 0.0, owedIn = 0.0, owedOut = 0.0;   // whole apartment
};

struct BuildingAgg {
    Building b;
    std::string displayName;
    std::vector<AptAgg> apts;
    int residents = 0;
    int active = 0;                  // apartments with at least one resident
    int totalApts = 0;               // ALL apartments, occupied or vacant
    double collected = 0.0;          // Εισπράχθηκαν (in, resolved, amount_paid)
    double paidOut   = 0.0;          // Πληρώθηκαν (out, resolved, amount_paid)
    double owedIn    = 0.0;          // Οφείλονται να εισπραχθούν (in, resolved, balance>0)
    double owedOut   = 0.0;          // Οφείλονται να πληρωθούν (out, resolved, balance>0)
};

// A client's extra details: a flat JSON object of strings, kept readable (Greek stays Greek) so it can be searched.
using ExtraList = std::vector<std::pair<std::string, std::string>>;

struct ExtraRow { TextBuf k, v; };

// ---------------------------------------------------------------------------
// Πελάτες table columns. Logical IDs are stable across frames so the user's
// display order survives the Αναδιάταξη Κολονών toggle (which only controls
// whether dragging is allowed -- the order itself is our own in-memory state,
// never written to the DB). Στοιχεία κατοικίας truly hides/readds the four
// residence columns by omitting them from TableSetupColumn, and the row body
// writes every cell through a logical->display lookup, so nothing shifts
// when columns come and go.
// ---------------------------------------------------------------------------
enum UserColId {
    UCOL_ID = 0, UCOL_ADDR, UCOL_APT, UCOL_NAME, UCOL_PHONE,
    UCOL_AREA, UCOL_TK, UCOL_SPECIAL, UCOL_KIND, UCOL_EMAIL, UCOL_AFM, UCOL_CODE, UCOL_EXTRA, UCOL_MANAGER, UCOL_CREATED,
    UCOL_COUNT
};

// ---- receipts (shared by every charge dialog) ----
struct ReceiptForm { bool issue = false; int method = 0; TextBuf paper, bank, rf; std::string date; };

void OpenRecordPaymentWhere(int userId, const std::function<bool(const Payment&)>& keep, bool tickAll = true);

struct ProfileState {
    std::string sFrom, sTo;                         // the statistics' dates
    std::string from, to;                           // the services table's dates
    std::string jfrom, jto;                         // the joint shares table's own dates
    Pager owed, owedJ, offers;
    int selCharge = -1;                             // the service line whose payments are shown on the right
    ListModel<DataConn::ClientChargeRow> charges;
    ListModel<JointShare> shares;
    QualityView quality;
};

// A client's own services, one charge per line: what they were charged and paid, what it cost us and what we paid for it.
enum { CC_DATE, CC_SVC, CC_DUE, CC_PAID, CC_OWED, CC_COST, CC_COSTPAID, CC_PROFIT, CC_COUNT };

static const ListColDef kClientChargeCols[CC_COUNT] = {
    { "Ημ/νία", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },       { "Υπηρεσία", ImGuiTableColumnFlags_WidthFixed, 260.0f, true },
    { "Χρεώθηκε", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },     { "Εισπράξεις", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
    { "Οφειλές", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },      { "Κόστος", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },
    { "Πληρωμές", ImGuiTableColumnFlags_WidthFixed, 100.0f, true },    { "Κέρδος", ImGuiTableColumnFlags_WidthFixed, 100.0f, true } };
void OpenRecordPayment(int userId);
void OpenRecordPaymentApartment(int buildingId, int apartmentId);
void OpenRecordPaymentBills(const std::map<int, std::set<int>>& byUser, const std::string& payer);      // user -> his bills


// =====================================================================================================
// NAVIGATION -- a thin bar of icons along the top; hovering an icon says what it is.
// Icons are drawn as shapes (no icon font needed), so they look the same on every machine.
// =====================================================================================================
enum Page { PAGE_HOME, PAGE_CLIENTS, PAGE_BUILDINGS, PAGE_APARTMENTS, PAGE_SERVICES, PAGE_JOINT, PAGE_PACKAGES,
            PAGE_LEDGER, PAGE_OFFERS, PAGE_SEARCH, PAGE_NOTES, PAGE_PARTNERS, PAGE_SETTINGS, PAGE_DASHBOARD, PAGE_SCORING, PAGE_CONTRACTS, PAGE_HISTORY, PAGE_QUICKCHARGE, PAGE_STORAGE, PAGE_STORY };

float NavBarH();
bool NavCompact();                                  // the menu: icons only (true) or icons with their names
void SetNavCompact(bool on);
bool WinterDecor();                                 // the winter decorations (Santa hat, lights on the bar); ui_prefs.ini
void SetWinterDecor(bool on);
void SetTextScale(float s);
void TextScaleKeys();                               // Ctrl + / Ctrl - / Ctrl 0                                   // the navigation bar's height (it follows the size of the letters)

// The cost lines paid to one partner, with the payments of a line shown while hovering it.
enum { PJ_DATE, PJ_PARTNER, PJ_SERVICE, PJ_FOR, PJ_AMOUNT, PJ_PAID, PJ_STATUS, PJ_KIND, PJ_ACT, PJ_COUNT };

// =====================================================================================================
// Αξιολόγηση: the categories every score ends in (the scores: src/Score.h)
// =====================================================================================================
enum { SC_GOOD = 0, SC_OWES = 1, SC_LATE = 2, SC_BAD = 3, SC_N = 4 };

// the one rule for everybody. loss: a client costing us more than he brings / a building's fund below zero
struct ScVerdict { int lv = SC_GOOD; std::string why; };

// ---- Nav.cpp -------------------------------------------------------------------------------------------------
void JumpToLedger(int what);
std::string ExportTitle();
void DrawNavBar();

// ---- screens/Buildings.cpp -----------------------------------------------------------------------------------
const std::vector<BuildingAgg>& BuildBuildings();
void DrawBuildingDialogs();
int BuildingClientId(int buildingId);
void DrawApartmentsScreen();

// ---- screens/Backup.cpp --------------------------------------------------------------------------------------
void ExportEverything();                // the whole database in one Excel
void OpenBackupsWindow();
void DrawBackupsWindow();

// ---- screens/Charges.cpp -------------------------------------------------------------------------------------
extern const char* const kReceiptMethodCodes[7];      // receipt payment methods: codes and names (read-only)
extern const char* const kReceiptMethodNames[7];
std::string ReceiptMethodName(const std::string& code);
bool DrawReceiptForm(const char* id, ReceiptForm& f, double total, int payments, bool perPayment = false);
Receipt ReceiptFromForm(const ReceiptForm& f, int userId);
std::string AddPeriodIso(const std::string& date, int k, int every);
void DrawPaymentDialog();
void DrawPackageChargeDialog();
void DrawClientChargeDialog();
void DrawResolveDialog();
void StartEditPayment(const Payment& p);
void DrawRecordPaymentDialog();
void DrawPayOutDialog();

// ---- screens/Clients.cpp -------------------------------------------------------------------------------------
std::string ExtraToJson(const ExtraList& v);
ExtraList ExtraFromJson(const std::string& j);
std::string ExtraText(const std::string& j);
void DrawUsersScreen();
std::string PayFilterKey(const DataConn::PaymentFilter& f);
void DrawSharesTable(const char* id, ListModel<JointShare>& m, int userId, int aptId, const std::string& from, const std::string& to, bool onlyOpen, float height);
void DrawLineGraphs(const char* id, const std::vector<DataConn::ClientChargeRow>& rows, const std::string& from, const std::string& to, bool partner = false);
void CardContractsSwitch(const std::string& id, bool sameLine = true);
// A card's body in three tabs: «Επισκόπηση» (overview(), then what is open), «Κινήσεις» (every charge: a service of its own,
// part of a package or part of a contract, in one list), «Στατιστικά» (tiles, profit split, graphs).
// A card's details: a framed two-column box (label: value) with «Επεξεργασία» at its top right (onEdit; none = no button).
void DrawDetailsBox(const char* id, const char* title, const std::vector<std::pair<std::string, std::string>>& rows, const std::function<void()>& onEdit);
void DrawAnalysis(const std::string& id, int userId, const std::vector<int>& svc, bool forClient, int pkgId = 0, const std::function<void()>& overview = {});
void DrawUserProfileWindow();

// ---- screens/Contracts.cpp -----------------------------------------------------------------------------------
void CollectInstallments(int userId, const std::vector<DataConn::ContractInstallment>& parts);
void DrawContractViewWindows();
void OpenContractForPackage(int pkgId);
// one service of a package or of a contract: its times, price and partners
struct CtLine {
    int sid = -1, qty = 1; double unit = 0, tot = 0; bool byTot = false; std::vector<int> part;      // byTot: its final price was given, not the price each time
    std::vector<DataConn::LineItem> items; bool itemsSet = false;      // its store products; not set = the service's own, × times
    long long cents() const { return byTot ? ToCents(tot) : ToCents(unit) * (long long)qty; }
};
std::vector<CtLine> CtOfPackage(int id);                                        // what the package starts a contract with
std::vector<DataConn::ContractLine> CtOut(const std::vector<CtLine>& v);
bool CtEditLines(const char* id, std::vector<CtLine>& lines, long long& sum);   // the editor; false = a line is not complete
std::string CtProducts(const std::vector<CtLine>& lines);                       // «Φίλτρο ×2, Αλάτι ×1», all the services together
std::map<int, double> CtNeed(const std::vector<CtLine>& lines);                 // product -> how many
std::vector<std::string> StockShort(const std::map<int, double>& need, const std::map<int, double>& have = {});      // Storage.cpp
void DrawContractsScreen();

// ---- screens/Dashboard.cpp -----------------------------------------------------------------------------------
void DrawDashboardScreen();

// ---- screens/History.cpp -------------------------------------------------------------------------------------
void DrawHistoryScreen();

// ---- screens/Home.cpp ----------------------------------------------------------------------------------------
void DrawOwedWindow();
void DrawHomeOwings(const char* id, bool joint, float height);
void DrawHomeScreen();

// ---- screens/Joint.cpp ---------------------------------------------------------------------------------------
int GenericJointServiceId();
void DrawJointChargeDialog();
void DrawJointViewWindow();
void DrawJointOpsTable(int buildingId, const char* id);

// ---- screens/Ledger.cpp --------------------------------------------------------------------------------------
void DrawPaymentsScreen(int jointFilter = 0);
void DrawPayOwnerPickPopup();
void DrawPaymentViewWindow();
std::string ReceiptNo(const Receipt& r);
void DrawReceiptsScreen(const char* kindFilter = "");
void DrawReceiptViewWindow();
void DrawBillsPartners();
void DrawBillsScreen();

// ---- screens/Management.cpp ----------------------------------------------------------------------------------
void DrawResidentLedgerWindow();
void DrawResidentCard();
void DrawManagementScreen();

// ---- screens/ManagementBills.cpp -----------------------------------------------------------------------------
void DrawBuildingPartnerCard();
void DrawBuildingPartnersTab(int bid);
void DrawExpenseShortcutsTab(int bid);
void DrawBuildingPartnersLedger(const char* id, int defaultState);
void DrawNewBillPopup(int bid, int editBillId = -1);
void OpenCalendarEvent(const DataConn::CalendarEvent& e);      // the card behind a calendar entry: the charge, the building's month, the contract, the client
int* QuickChargeCols();                                        // what the quick charge's table shows under who / what / partner / products (4 bit sets), kept in ui_prefs.ini
void DrawBillShares(const char* id, const std::vector<DataConn::BillShare>& shares, const DataConn::MonthlyBill* collect = nullptr);     // collect: that month, with «Είσπραξη» on every row that owes
void DrawBillReasons(const char* id, const std::vector<DataConn::BillReason>& reasons, bool paid = false, const std::string& paidDate = "", int billId = -1);
// «Πληρωμή»: the window that pays some (or all) of a month's lines; reasonId > 0 starts with only that line ticked
void OpenPayBillLines(int billId, int reasonId = -1);
void OpenCollectShare(const DataConn::MonthlyBill& b, const DataConn::BillShare& s);       // how much the building, or one apartment, paid of a month's expenses
// a month's two bars: what the residents paid of it, and what of it we paid
void DrawBillBars(const DataConn::MonthlyBill& b);
void DrawBillWindows();

// ---- screens/Notes.cpp ---------------------------------------------------------------------------------------
void DrawNoteDialog();
void DrawHomeCalendar(float height);      // the calendar and the notes' board: both on the home page
void DrawHomeNotes();
void HomeJumpToNotes();
// a month's shares as the apartments stand: when it was analysed later, each one's whole share and what it had paid through the building
std::vector<DataConn::BillShare> BillSharesView(const DataConn::MonthlyBill& b);

// ---- screens/Offers.cpp --------------------------------------------------------------------------------------
std::string OfferValueText(const Offer& o);
std::string OfferTargetText(const Offer& o);
std::string OfferStateText(const Offer& o, ImVec4& col);
void DrawOfferDialog();
void DrawQuality(const char* id, QualityView& v, int onlyUser, float height);
std::string ClientCategoryText(bool loss, double pay, double owes);
void ClientCategoryCell(bool loss, double pay, double owes);
void DrawOffersScreen();
void DrawClientRanking();
void PresetOfferClaim(int offerId);     // the next offer box that lists it applies it by itself (picked before, in Χρέωση)
bool DrawOfferClaim(const char* id, int userId, int serviceId, int packageId, const std::string& date, double listTotal, int& offerId, const std::function<void(double)>& onApply, const std::function<void()>& onRemove);

// ---- screens/Partners.cpp ------------------------------------------------------------------------------------
void DrawPartnerDocs(int partnerId);
SortSpec PartnerJobSort(const SortSpec& s);
std::string PartnerJobText(const DataConn::PartnerJob& j, int c);
void DrawPartnerJobsTable(const char* id, const std::vector<DataConn::PartnerJob>& jobs, bool showPartner, float height, ListView& g);
void DrawPartnerJobsModel(const char* id, int partnerId, int kind, const std::string& from, const std::string& to, ListModel<DataConn::PartnerJob>& m, bool showPartner, float height);
void DrawPartnersScreen();

// ---- screens/QuickCharge.cpp ---------------------------------------------------------------------------------
void DrawQuickChargePage();

// ---- screens/Scoring.cpp -------------------------------------------------------------------------------------
void ScScore(double v);
void DrawProfileVerdicts(int userId);      // a client card: category sign + name + why + score (a managed building: also its management)
ScVerdict FundVerdict(const DataConn::ManageScore& m);
void DrawScoringScreen();

// ---- screens/Search.cpp --------------------------------------------------------------------------------------
void SqText(const std::string& text, const std::vector<std::string>& needles);
void DrawSearchScreen();

// ---- screens/Services.cpp ------------------------------------------------------------------------------------
std::string SuggestedMoney(double v);
void DrawServiceDialog();
void DrawServicesScreen();
void DrawMasterServicesScreen();
void DrawServiceDetailWindow();
void DrawPackageViewWindow();

// ---- screens/Settings.cpp ------------------------------------------------------------------------------------
void DrawNodeGraphOverlay();
void DrawAuditLogWindow();
void DrawErrorLogWindow();
void DrawSettingsScreen();

// ---- screens/Storage.cpp -------------------------------------------------------------------------------------
bool PickStoreItem(const char* id, DataConn::ServiceItem& out);
void DrawItemQtyList(std::vector<DataConn::ServiceItem>& items, bool removable);
void DrawStorePurchase();
void DrawStorageScreen();

// ---- what the screens ask of each other (the state itself stays private in its file) --------------------------------------
// navigation (Nav.cpp)
int CurrentPage();
void GoToPage(int page);
int LedgerJump();                                   // a jump into Χρεώσεις from the home page: 1 what clients owe, 2 what we owe
void LedgerJumpFrame();                             // (it lasts a few frames)
float TextScale();
void PresetTextScale(float s);                      // (from ui_prefs.ini, before the window exists)
// charging and collecting (screens/Charges.cpp)
void OpenRecordPaymentFor(int userId, const std::map<int, double>& left, const std::set<int>& future);
void OpenAddPaymentFor(int userId, int serviceId);
void OpenClientChargeWith(int userId, int serviceId, int pkgId);
// buildings and Διαχείριση (screens/Buildings.cpp, screens/Management.cpp)
void GoToApartment(int aptId);
bool TakeApartmentGoto(int& aptId, int& buildingId);
void SelectBuildingApartment(int aptId);
void OpenAptDialog(int buildingId, int aptId, const std::string& label);
const std::string& AptSaveError();
void ClearAptSaveError();
int AptPeriodPref(); bool AptGroupPref(); void SetAptPrefs(int period, bool group);
void OpenManagedBuilding(int bid);
void DrawWholeSplitWindow();
void OpenWholeMonthSplit(int bid, int billId);     // the building on «Ως πολυκατοικία», with that month's analysis open
void OpenBuildingWholeMonths(int bid);     // the building, on «Ως πολυκατοικία» (months to split)
void OpenResidentCard(int uid);
// clients, services, payments (their lists: column order and sort are kept in ui_prefs.ini)
void OpenAddUserKind(int kind);
bool UsersShowResidencePref(); void SetUsersShowResidencePref(bool on);
ListView& UsersList();
ListView& ServicesList();
ListView& PaymentsList();
ProfileState& ProfileStateOf(int key);
// the store
void OpenStoreBuy(int id);
// Ιστορικό ενεργειών (screens/Story.cpp)
void DrawStoryScreen();

// ---- Εκκαθάριση με συνεργάτη: a job's terms (Charges.cpp), shown when charging «χωρίς κόστος τώρα» and in the partner's
//      Εκκαθάριση δουλειών. DrawSettleTermsForm: false while something is missing; gross > 0 shows the Εκκαθάριση preview.
struct SettleCostForm { TextBuf reason, amount; int bearer = 1, item = -1; };       // where the deduction applies: 0 before ΦΠΑ, 1 before the split, 2 after it
extern const char* const kDedStageNames[3];
extern const char* const kDedStageCodes[3];
// offers: the products the job took from the store, suggested in a list (picked, it becomes a deduction whose amount the user types)
bool DrawDeductionsList(std::vector<SettleCostForm>& costs, double& beforeVat, double& beforeSplit, double& afterSplit, const std::vector<DataConn::SettleOffer>& offers = {});
std::vector<DataConn::SettleCost> SettleCostsFromForm(const std::vector<SettleCostForm>& costs);
void DrawAttention();        // a small yellow triangle with «!», on the line
bool DrawSettleTermsForm(const char* id, int& partner, TextBuf& pct, TextBuf& vat, std::vector<SettleCostForm>& costs, double gross, const std::vector<DataConn::SettleOffer>& offers = {});
DataConn::SettleTerms SettleTermsFromForm(int chargeId, int partner, const TextBuf& pct, const TextBuf& vat, const std::vector<SettleCostForm>& costs);
void SettleFormFromTerms(const DataConn::SettleTerms& t, int& partner, TextBuf& pct, TextBuf& vat, std::vector<SettleCostForm>& costs);
std::string FormatPct(double v);        // 60 -> "60", 12.5 -> "12,5"
