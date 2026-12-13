namespace BManager.Api.Contracts;

// What goes over the wire. Field for field the C++ models (src/models/*.h); JSON names are snake_case
// (full_name, postal_code...) so they read the same on both sides.

public sealed class UserDto
{
    public int Id { get; set; } = -1;
    public string FullName { get; set; } = "";
    public string Phone { get; set; } = "";
    public string SpecialCode { get; set; } = "";
    public string Code { get; set; } = "";
    public string ExtraJson { get; set; } = "";
    public string ManagerName { get; set; } = "";
    public string CreatedAt { get; set; } = "";
    public int ApartmentId { get; set; } = -1;
    public string Kind { get; set; } = "person";
    public string Email { get; set; } = "";
    public string Afm { get; set; } = "";
    public int ClientBuildingId { get; set; } = -1;
    public bool Resident { get; set; }
    public string Address { get; set; } = "";
    public string Area { get; set; } = "";
    public string PostalCode { get; set; } = "";
    public int BuildingId { get; set; } = -1;      // derived, read-only
    public string Apartment { get; set; } = "";    // derived, read-only
}

public sealed class AdvancedUserSearch
{
    public UserDto Criteria { get; set; } = new();
    public string IdQuery { get; set; } = "";
}

public sealed class BuildingDto
{
    public int Id { get; set; } = -1;
    public string Address { get; set; } = "";
    public string Area { get; set; } = "";
    public string PostalCode { get; set; } = "";
    public string Afm { get; set; } = "";
    public string CreatedAt { get; set; } = "";
}

public sealed class ApartmentDto
{
    public int Id { get; set; } = -1;
    public int BuildingId { get; set; } = -1;
    public string Label { get; set; } = "";
}

// Who lived in which apartment and when (models/Building.h Residency). to_date "" = still there.
public sealed class ResidencyDto
{
    public int Id { get; set; } = -1;
    public int UserId { get; set; } = -1;
    public int ApartmentId { get; set; } = -1;
    public string FromDate { get; set; } = "";
    public string ToDate { get; set; } = "";
}

// A resident's stay (DataConn::Resident). building_id, apartment, building are read-only.
public sealed class ResidentDto
{
    public int Id { get; set; } = -1;
    public int UserId { get; set; } = -1;
    public int ApartmentId { get; set; } = -1;
    public string FullName { get; set; } = "";
    public string Phone { get; set; } = "";
    public string Email { get; set; } = "";
    public string StartDate { get; set; } = "";
    public string EndDate { get; set; } = "";
    public string Note { get; set; } = "";
    public string CreatedAt { get; set; } = "";
    public int BuildingId { get; set; } = -1;
    public string Apartment { get; set; } = "";
    public string Building { get; set; } = "";
    public int LegacyUserId { get; set; } = -1;
    public double ExitOwed { get; set; }
}

public sealed record EndStayBody(string EndDate);
public sealed record ResidentEditBody(string FullName, string Phone, string Email, string Note);
public sealed record LabelBody(string Label);
public sealed record IdResult(int Id);
public sealed record DoneResult(bool Ok);
public sealed record TextResult(string Value);
public sealed record ErrorResult(string Error);

public sealed record LoginBody(string Username, string Password);
public sealed record LoginResult(string Token, string Role, string Username, string ExpiresAt);
public sealed record NewAccountBody(string Username, string Password, string Role);
public sealed record ActAsBody(string Role);
public sealed record ActiveBody(bool Active);
public sealed record SetupBody(string Username, string Password);
public sealed record AccountDto(int Id, string Username, string Role, bool Active, string CreatedAt, string? LastLoginAt);

// --- Services catalog and packages ---
public sealed class ServiceDto
{
    public int Id { get; set; } = -1;
    public string Label { get; set; } = "";
    public string Code { get; set; } = "";
    public string ExtraNotes { get; set; } = "";
    public string CreatedAt { get; set; } = "";
    public double SuggestedPrice { get; set; }
    public double CostPrice { get; set; }
}

public sealed record ServiceSearchBody(string Label, string ExtraNotes, string IdQuery);

public sealed class MasterServiceDto
{
    public int Id { get; set; } = -1;
    public string Label { get; set; } = "";
    public string CreatedAt { get; set; } = "";
}

public sealed class MasterServiceSummaryDto
{
    public MasterServiceDto MasterService { get; set; } = new();
    public List<ServiceDto> Components { get; set; } = [];
    public List<List<UserDto>> ComponentRosters { get; set; } = [];
}

// --- The books: a charge line (Payment in the C++ app), money (MoneyPayment), allocations, receipts ---
public sealed class PaymentDto
{
    public int Id { get; set; } = -1;
    public int ServiceId { get; set; } = -1;
    public int UserId { get; set; } = -1;
    public int Year { get; set; }
    public int Month { get; set; }
    public int Day { get; set; } = 1;
    public double AmountDue { get; set; }
    public double AmountPaid { get; set; }
    public double Balance { get; set; }
    public string Status { get; set; } = "";
    public string Notes { get; set; } = "";
    public string Direction { get; set; } = "in";
    public string ResolutionDate { get; set; } = "";
    public string ResolvedAt { get; set; } = "";
    public int ApartmentId { get; set; } = -1;
    public string CreatedAt { get; set; } = "";
    public int ReceiptId { get; set; } = -1;          // read-only
    public int BatchId { get; set; } = -1;            // read-only
    public int JointOpId { get; set; } = -1;          // read-only
    public int ContractId { get; set; } = -1;         // read-only
    public int UsedOfferId { get; set; } = -1;        // read-only
    public string UsedOfferName { get; set; } = "";
    public double UsedListPrice { get; set; }
    public double UsedDiscount { get; set; }
    public int PartnerId { get; set; } = -1;          // write-only (a paid-out line's partner)
    public int OfferId { get; set; } = -1;            // write-only (the offer claimed)
    public double ListPrice { get; set; }             // write-only
}

public sealed class MoneyDto
{
    public int Id { get; set; } = -1;
    public int UserId { get; set; } = -1;
    public string PayDate { get; set; } = "";
    public double Amount { get; set; }
    public string Direction { get; set; } = "in";
    public string Method { get; set; } = "unspecified";
    public string Reference { get; set; } = "";
    public string Notes { get; set; } = "";
    public int ReceiptId { get; set; } = -1;
    public int BatchId { get; set; } = -1;
    public string CreatedAt { get; set; } = "";
    public double Allocated { get; set; }
    public string Who { get; set; } = "";
    public string What { get; set; } = "";
}

public sealed class AllocationDto
{
    public int PaymentId { get; set; } = -1;
    public int ChargeId { get; set; } = -1;
    public double Amount { get; set; }
}

public sealed class ReceiptDto
{
    public int Id { get; set; } = -1;
    public string Series { get; set; } = "A";
    public int Number { get; set; }
    public string IssueDate { get; set; } = "";
    public int UserId { get; set; } = -1;
    public int BuildingId { get; set; } = -1;
    public double Total { get; set; }
    public string Method { get; set; } = "cash";
    public string RfCode { get; set; } = "";
    public string PaperRef { get; set; } = "";
    public string BankRef { get; set; } = "";
    public string Notes { get; set; } = "";
    public string Status { get; set; } = "issued";
    public string VoidReason { get; set; } = "";
    public string VoidedAt { get; set; } = "";
    public string CreatedAt { get; set; } = "";
    public string Kind { get; set; } = "personal";
}

public sealed record PaymentBatchBody(List<PaymentDto> Payments, string Label);
public sealed record PayOutBody(double Amount, string PayDate);
public sealed record RecordMoneyBody(MoneyDto Money, List<AllocationDto> Allocations, ReceiptDto? Receipt);
public sealed record ReceiptForMoneyBody(ReceiptDto Receipt, List<int> MoneyIds);
public sealed record ValueResult(double Value);
public sealed class PaymentSearchBody
{
    public string Year { get; set; } = "";
    public string Month { get; set; } = "";
    public string Day { get; set; } = "";
    public string AmountDueQuery { get; set; } = "";
    public string AmountPaidQuery { get; set; } = "";
    public string Status { get; set; } = "";
    public string Direction { get; set; } = "";
    public string Notes { get; set; } = "";
    public string ResolutionDate { get; set; } = "";
    public string UserName { get; set; } = "";
    public string ServiceLabel { get; set; } = "";
    public string IdQuery { get; set; } = "";
    public string ServiceIdQuery { get; set; } = "";
    public string UserIdQuery { get; set; } = "";
}

// --- Διαχείριση: the buildings we manage and their monthly expenses (src/DataConn.h ManagedRow, BillReason, MonthlyBill, BillShare) ---
public sealed class SortKey
{
    public int Col { get; set; }
    public bool Asc { get; set; } = true;
}

public sealed class ManagedRowDto
{
    public int BuildingId { get; set; } = -1;
    public int UserId { get; set; } = -1;
    public string Address { get; set; } = "";
    public string Afm { get; set; } = "";
    public string Phone { get; set; } = "";
    public string Email { get; set; } = "";
    public string SpecialCode { get; set; } = "";
    public int Apartments { get; set; }
    public double Fund { get; set; }
    public double Owed { get; set; }
    public double InitialFund { get; set; }
    public double Fee { get; set; } = -1;
}

public sealed class BillReasonDto
{
    public string Reason { get; set; } = "";
    public double Amount { get; set; }
    public int PartnerId { get; set; } = -1;
    public string Partner { get; set; } = "";
    public bool IsFee { get; set; }
}

public sealed class MonthlyBillDto
{
    public int Id { get; set; } = -1;
    public int BuildingId { get; set; } = -1;
    public int OpId { get; set; } = -1;
    public string Ym { get; set; } = "";
    public string Status { get; set; } = "open";
    public string ResolvedDate { get; set; } = "";
    public string Note { get; set; } = "";
    public string CreatedAt { get; set; } = "";
    public double Total { get; set; }
    public double Covered { get; set; }
    public double Collected { get; set; }
    public double Owed { get; set; }
    public bool Whole { get; set; }
}

public sealed class BillShareDto
{
    public int UserId { get; set; } = -1;
    public int ApartmentId { get; set; } = -1;
    public string Name { get; set; } = "";
    public string Apartment { get; set; } = "";
    public List<int> Charges { get; set; } = [];
    public double Amount { get; set; }
    public double Paid { get; set; }
    public double Balance { get; set; }
}

// a share of a joint charge as the screen sends it (src/models/Joint.h JointShare, the fields a charge uses)
public sealed class JointShareDto
{
    public int ApartmentId { get; set; } = -1;
    public int UserId { get; set; } = -1;
    public double Amount { get; set; }
    public bool Included { get; set; } = true;
    public string ExcludeReason { get; set; } = "";
    public double Paid { get; set; }
}

public sealed class ManagedPageBody
{
    public string Text { get; set; } = "";
    public List<SortKey> Sort { get; set; } = [];
    public int Offset { get; set; }
    public int Limit { get; set; } = 50;
}

public sealed class MonthlyBillBody
{
    public string Ym { get; set; } = "";
    public string Note { get; set; } = "";
    public List<BillReasonDto> Reasons { get; set; } = [];
    public List<JointShareDto> Shares { get; set; } = [];
}

public sealed record ResolveBillBody(string Date);
public sealed record EditBillResult(bool Done, double Returned);
