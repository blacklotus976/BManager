// The one way a screen opens another screen's window: these Open…() functions (each defined with its window).
#pragma once
#include "AppCore.h"

// ---- screens/Buildings.cpp -----------------------------------------------------------------------------------
void OpenResidentLedger(int uid);

// ---- screens/Charges.cpp -------------------------------------------------------------------------------------
void OpenAddPayment();
void OpenPackageCharge(int pkgId);
void OpenChargeService(int serviceId);
void OpenClientCharge(int userId);
void OpenQuickCharge(int userId, int kind, int id);   // Χρέωση with the client (kind -1) or the service (0) / package (1) filled in
void OpenResolvePayment(const Payment& p);
void OpenPayOut(const DataConn::PartnerJob& j);

// ---- screens/Clients.cpp -------------------------------------------------------------------------------------
void OpenAddUser();
void OpenEditUser(const User& u);
void OpenUserProfile(int id);
void OpenBuildingEdit(int bid);           // a building's details (from its management page; the end of managing is in there)

// ---- screens/Contracts.cpp -----------------------------------------------------------------------------------
void OpenContractView(int id);

// ---- screens/Joint.cpp ---------------------------------------------------------------------------------------
void OpenJointCharge(int buildingId, int sourceType = 0, int sourceId = -1);
void OpenJointChargeFor(int sourceType, int sourceId, const std::string& label);
void OpenGenericJointCharge(int buildingId);
void OpenJointView(int id);

// ---- screens/Ledger.cpp --------------------------------------------------------------------------------------
void OpenPaymentView(int id);
void OpenReceiptView(int id);
void OpenRecordPaymentFor(const Payment& p);

// ---- screens/Management.cpp ----------------------------------------------------------------------------------
void OpenResident(int anyUserId);
void OpenMgmtAction(int bid, int key);

// ---- screens/ManagementBills.cpp -----------------------------------------------------------------------------
void OpenBuildingPartnerCard(int id);
void OpenBillWindow(const DataConn::MonthlyBill& b);
void OpenBillWindowById(int billId, int buildingId, const std::string& ym);

// ---- screens/Notes.cpp ---------------------------------------------------------------------------------------
void OpenAddNote();
void OpenEditNote(const Note& n);

// ---- screens/Partners.cpp ------------------------------------------------------------------------------------
void OpenPartnerProfile(int id);
void OpenOffersPage();
void OpenNoteFromSearch(const Note& n);

// ---- screens/Services.cpp ------------------------------------------------------------------------------------
void OpenPackageView(int id);
void OpenServiceDetail(int id);

// ---- screens/Storage.cpp -------------------------------------------------------------------------------------
void OpenStoreCard(int id);
