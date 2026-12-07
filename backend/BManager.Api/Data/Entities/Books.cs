using System.ComponentModel.DataAnnotations.Schema;

namespace BManager.Api.Data.Entities;

// The books: charges (what is owed), payments (money that moved), allocations (which money pays which charge) and
// receipts. Balances, statuses and refusals are kept by the database's triggers; the backend only writes rows.

[Table("charges")]
public class ChargeRow
{
    [Column("id")] public int Id { get; set; }
    [Column("service_id")] public int ServiceId { get; set; }
    [Column("user_id")] public int? UserId { get; set; }
    [Column("apartment_id")] public int? ApartmentId { get; set; }
    [Column("charge_date")] public string ChargeDate { get; set; } = "";
    [Column("amount_due")] public double AmountDue { get; set; }
    [Column("amount_paid")] public double AmountPaid { get; set; }
    [Column("balance")] public double Balance { get; set; }
    [Column("status")] public string Status { get; set; } = "paid";
    [Column("direction")] public string Direction { get; set; } = "in";
    [Column("notes")] public string? Notes { get; set; }
    [Column("resolution_date")] public string? ResolutionDate { get; set; }
    [Column("resolved_at")] public string? ResolvedAt { get; set; }
    [Column("created_at")] public string CreatedAt { get; set; } = "";
    [Column("batch_id")] public int? BatchId { get; set; }
    [Column("contract_id")] public int? ContractId { get; set; }
}

[Table("payments")]
public class MoneyRow
{
    [Column("id")] public int Id { get; set; }
    [Column("user_id")] public int? UserId { get; set; }
    [Column("pay_date")] public string PayDate { get; set; } = "";
    [Column("amount")] public double Amount { get; set; }
    [Column("direction")] public string Direction { get; set; } = "in";
    [Column("method")] public string Method { get; set; } = "unspecified";
    [Column("reference")] public string? Reference { get; set; }
    [Column("notes")] public string? Notes { get; set; }
    [Column("receipt_id")] public int? ReceiptId { get; set; }
    [Column("batch_id")] public int? BatchId { get; set; }
    [Column("created_at")] public string CreatedAt { get; set; } = "";
}

[Table("allocations")]
public class AllocationRow
{
    [Column("id")] public int Id { get; set; }
    [Column("payment_id")] public int PaymentId { get; set; }
    [Column("charge_id")] public int ChargeId { get; set; }
    [Column("amount")] public double Amount { get; set; }
    [Column("created_at")] public string? CreatedAt { get; set; }
}

[Table("payment_batches")]
public class PaymentBatchRow
{
    [Column("id")] public int Id { get; set; }
    [Column("label")] public string? Label { get; set; }
    [Column("created_at")] public string? CreatedAt { get; set; }
}

// Installment plans (δόσεις): read here only to know a batch is one.
[Table("payment_plans")]
public class PaymentPlanRow
{
    [Column("id")] public int Id { get; set; }
    [Column("batch_id")] public int BatchId { get; set; }
    [Column("installments")] public int Installments { get; set; }
}

[Table("partner_costs")]
public class PartnerCostRow
{
    [Column("charge_id")] public int ChargeId { get; set; }
    [Column("partner_id")] public int PartnerId { get; set; }
}

[Table("offer_uses")]
public class OfferUseRow
{
    [Column("id")] public int Id { get; set; }
    [Column("offer_id")] public int OfferId { get; set; }
    [Column("charge_id")] public int ChargeId { get; set; }
    [Column("list_price")] public double ListPrice { get; set; }
    [Column("discount")] public double Discount { get; set; }
    [Column("created_at")] public string? CreatedAt { get; set; }
}

[Table("receipts")]
public class ReceiptRow
{
    [Column("id")] public int Id { get; set; }
    [Column("series")] public string Series { get; set; } = "A";
    [Column("number")] public int Number { get; set; }
    [Column("issue_date")] public string IssueDate { get; set; } = "";
    [Column("user_id")] public int? UserId { get; set; }
    [Column("building_id")] public int? BuildingId { get; set; }
    [Column("total")] public double Total { get; set; }
    [Column("method")] public string Method { get; set; } = "cash";
    [Column("rf_code")] public string? RfCode { get; set; }
    [Column("paper_ref")] public string? PaperRef { get; set; }
    [Column("bank_ref")] public string? BankRef { get; set; }
    [Column("notes")] public string? Notes { get; set; }
    [Column("status")] public string Status { get; set; } = "issued";
    [Column("created_at")] public string? CreatedAt { get; set; }
}

[Table("receipt_lines")]
public class ReceiptLineRow
{
    [Column("id")] public int Id { get; set; }
    [Column("receipt_id")] public int ReceiptId { get; set; }
    [Column("charge_id")] public int ChargeId { get; set; }
    [Column("service_id")] public int? ServiceId { get; set; }
    [Column("charge_date")] public string? ChargeDate { get; set; }
    [Column("label")] public string? Label { get; set; }
    [Column("amount")] public double Amount { get; set; }
}

[Table("joint_ops")]
public class JointOpRow
{
    [Column("id")] public int Id { get; set; }
    [Column("building_id")] public int? BuildingId { get; set; }
    [Column("batch_id")] public int BatchId { get; set; }
    [Column("kind")] public string? Kind { get; set; }
}

[Table("fund_moves")]
public class FundMoveRow
{
    [Column("id")] public int Id { get; set; }
    [Column("building_id")] public int BuildingId { get; set; }
}

// Every deletion is recorded with a snapshot of what was removed (hidden = 1: the row stays, the lists skip it).
[Table("record_deletions")]
public class RecordDeletionRow
{
    [Column("id")] public int Id { get; set; }
    [Column("entity")] public string Entity { get; set; } = "";
    [Column("record_id")] public int RecordId { get; set; }
    [Column("label")] public string? Label { get; set; }
    [Column("deleted_at")] public string? DeletedAt { get; set; }
    [Column("hidden")] public int Hidden { get; set; }
    [Column("restored_at")] public string? RestoredAt { get; set; }
    [Column("snapshot_json")] public string? SnapshotJson { get; set; }
}
