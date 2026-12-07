using System.ComponentModel.DataAnnotations.Schema;

namespace BManager.Api.Data.Entities;

// Rows exactly as the C++ app's schema stores them (src/SqliteConn.cpp creates and migrates it).
// Only the columns the ported endpoints use are mapped; the rest keep their database defaults.

[Table("users")]
public class UserRow
{
    [Column("id")] public int Id { get; set; }
    [Column("full_name")] public string FullName { get; set; } = "";
    [Column("phone")] public string? Phone { get; set; }
    [Column("created_at")] public string? CreatedAt { get; set; }
    [Column("special_code")] public string? SpecialCode { get; set; }
    [Column("apartment_id")] public int? ApartmentId { get; set; }
    [Column("kind")] public string Kind { get; set; } = "person";
    [Column("email")] public string? Email { get; set; }
    [Column("afm")] public string? Afm { get; set; }
    [Column("client_building_id")] public int? ClientBuildingId { get; set; }
    [Column("resident")] public int Resident { get; set; }
    [Column("code")] public string? Code { get; set; }
    [Column("extra_json")] public string? ExtraJson { get; set; }
    [Column("manager_name")] public string? ManagerName { get; set; }
    [Column("own_address")] public string? OwnAddress { get; set; }
    [Column("own_area")] public string? OwnArea { get; set; }
    [Column("own_postal_code")] public string? OwnPostalCode { get; set; }
}

[Table("user_deletions")]
public class UserDeletionRow
{
    [Column("user_id")] public int UserId { get; set; }
    [Column("deleted_at")] public string? DeletedAt { get; set; }
    [Column("note")] public string? Note { get; set; }
}

// Who lived in which apartment and when (to_date NULL = still there).
[Table("residencies")]
public class ResidencyRow
{
    [Column("id")] public int Id { get; set; }
    [Column("user_id")] public int UserId { get; set; }
    [Column("apartment_id")] public int ApartmentId { get; set; }
    [Column("from_date")] public string FromDate { get; set; } = "";
    [Column("to_date")] public string? ToDate { get; set; }
}

// A stay of a resident (Διαχείριση) in an apartment of a managed building.
[Table("residents")]
public class ResidentRow
{
    [Column("id")] public int Id { get; set; }
    [Column("user_id")] public int UserId { get; set; }
    [Column("apartment_id")] public int ApartmentId { get; set; }
    [Column("full_name")] public string FullName { get; set; } = "";
    [Column("phone")] public string? Phone { get; set; }
    [Column("email")] public string? Email { get; set; }
    [Column("start_date")] public string StartDate { get; set; } = "";
    [Column("end_date")] public string? EndDate { get; set; }
    [Column("note")] public string? Note { get; set; }
    [Column("created_at")] public string? CreatedAt { get; set; }
    [Column("legacy_user_id")] public int? LegacyUserId { get; set; }
    [Column("exit_owed")] public double? ExitOwed { get; set; }
}

// Login accounts of the backend (admin / worker / client). Owned by the backend, not by the C++ schema.
[Table("app_accounts")]
public class AccountRow
{
    [Column("id")] public int Id { get; set; }
    [Column("username")] public string Username { get; set; } = "";
    [Column("password_hash")] public string PasswordHash { get; set; } = "";
    [Column("role")] public string Role { get; set; } = "worker";
    [Column("active")] public int Active { get; set; } = 1;
    [Column("created_at")] public string? CreatedAt { get; set; }
    [Column("last_login_at")] public string? LastLoginAt { get; set; }
}
