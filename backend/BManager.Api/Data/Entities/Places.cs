using System.ComponentModel.DataAnnotations.Schema;

namespace BManager.Api.Data.Entities;

[Table("buildings")]
public class BuildingRow
{
    [Column("id")] public int Id { get; set; }
    [Column("address")] public string Address { get; set; } = "";
    [Column("area")] public string? Area { get; set; }
    [Column("postal_code")] public string? PostalCode { get; set; }
    [Column("afm")] public string? Afm { get; set; }
    [Column("created_at")] public string? CreatedAt { get; set; }
}

[Table("apartments")]
public class ApartmentRow
{
    [Column("id")] public int Id { get; set; }
    [Column("building_id")] public int BuildingId { get; set; }
    [Column("label")] public string Label { get; set; } = "";
}

// A building we manage (Διαχείριση). Read-only here: it only blocks removing the building.
[Table("managed_buildings")]
public class ManagedBuildingRow
{
    [Column("building_id")] public int BuildingId { get; set; }
}
