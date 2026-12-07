using System.ComponentModel.DataAnnotations.Schema;

namespace BManager.Api.Data.Entities;

// The services catalog: a service is created once and shared; service_users says whose it is.

[Table("services")]
public class ServiceRow
{
    [Column("id")] public int Id { get; set; }
    [Column("label")] public string Label { get; set; } = "";
    [Column("extra_notes")] public string? ExtraNotes { get; set; }
    [Column("created_at")] public string? CreatedAt { get; set; }
    [Column("suggested_price")] public double? SuggestedPrice { get; set; }
    [Column("code")] public string? Code { get; set; }
}

[Table("service_users")]
public class ServiceUserRow
{
    [Column("service_id")] public int ServiceId { get; set; }
    [Column("user_id")] public int UserId { get; set; }
}

// What a service costs us by default (no row = not set).
[Table("service_costs")]
public class ServiceCostRow
{
    [Column("service_id")] public int ServiceId { get; set; }
    [Column("cost")] public double Cost { get; set; }
}

// A package (Πακέτο): a named group of services. Retired, never deleted.
[Table("master_services")]
public class MasterServiceRow
{
    [Column("id")] public int Id { get; set; }
    [Column("label")] public string Label { get; set; } = "";
    [Column("created_at")] public string? CreatedAt { get; set; }
    [Column("active")] public int Active { get; set; } = 1;
    [Column("retired_at")] public string? RetiredAt { get; set; }
}

[Table("master_service_components")]
public class MasterServiceComponentRow
{
    [Column("master_service_id")] public int MasterServiceId { get; set; }
    [Column("service_id")] public int ServiceId { get; set; }
    [Column("removed_at")] public string? RemovedAt { get; set; }
}
