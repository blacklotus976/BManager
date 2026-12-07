using BManager.Api.Data.Entities;
using Microsoft.EntityFrameworkCore;

namespace BManager.Api.Data;

// The one EF Core context over the C++ app's SQLite file. The C++ app owns the schema (tables, migrations and the
// triggers that keep balances and write the audit log); the backend only reads and writes rows, so every rule the
// triggers enforce applies to the backend too.
public sealed class BManagerDb(DbContextOptions<BManagerDb> options) : DbContext(options)
{
    public DbSet<UserRow> Users => Set<UserRow>();
    public DbSet<UserDeletionRow> UserDeletions => Set<UserDeletionRow>();
    public DbSet<ResidencyRow> Residencies => Set<ResidencyRow>();
    public DbSet<ResidentRow> Residents => Set<ResidentRow>();
    public DbSet<BuildingRow> Buildings => Set<BuildingRow>();
    public DbSet<ApartmentRow> Apartments => Set<ApartmentRow>();
    public DbSet<ManagedBuildingRow> ManagedBuildings => Set<ManagedBuildingRow>();
    public DbSet<ChargeRow> Charges => Set<ChargeRow>();
    public DbSet<JointOpRow> JointOps => Set<JointOpRow>();
    public DbSet<FundMoveRow> FundMoves => Set<FundMoveRow>();
    public DbSet<RecordDeletionRow> RecordDeletions => Set<RecordDeletionRow>();
    public DbSet<ReceiptRow> Receipts => Set<ReceiptRow>();
    public DbSet<ReceiptLineRow> ReceiptLines => Set<ReceiptLineRow>();
    public DbSet<AccountRow> Accounts => Set<AccountRow>();
    public DbSet<MoneyRow> Money => Set<MoneyRow>();
    public DbSet<AllocationRow> Allocations => Set<AllocationRow>();
    public DbSet<PaymentBatchRow> PaymentBatches => Set<PaymentBatchRow>();
    public DbSet<PaymentPlanRow> PaymentPlans => Set<PaymentPlanRow>();
    public DbSet<PartnerCostRow> PartnerCosts => Set<PartnerCostRow>();
    public DbSet<OfferUseRow> OfferUses => Set<OfferUseRow>();
    public DbSet<ServiceRow> Services => Set<ServiceRow>();
    public DbSet<ServiceUserRow> ServiceUsers => Set<ServiceUserRow>();
    public DbSet<ServiceCostRow> ServiceCosts => Set<ServiceCostRow>();
    public DbSet<MasterServiceRow> MasterServices => Set<MasterServiceRow>();
    public DbSet<MasterServiceComponentRow> MasterServiceComponents => Set<MasterServiceComponentRow>();

    // SQLite's own lower() (ASCII only, like the C++ app's searches). Mapped so EF runs it in SQL instead of
    // lowering the search text with .NET's Unicode rules, which would find different rows.
    public static string SqlLower(string? s) => throw new InvalidOperationException("SQL only");

    protected override void OnModelCreating(ModelBuilder b)
    {
        b.HasDbFunction(typeof(BManagerDb).GetMethod(nameof(SqlLower))!).HasName("lower").IsBuiltIn();

        // Every table has triggers (audit log, balances), so EF must not read inserted values back with RETURNING.
        foreach (var e in b.Model.GetEntityTypes())
            b.Entity(e.ClrType).ToTable(t => t.HasTrigger("audit"));

        b.Entity<UserDeletionRow>().HasKey(x => x.UserId);
        b.Entity<UserDeletionRow>().Property(x => x.UserId).ValueGeneratedNever();
        b.Entity<ManagedBuildingRow>().HasKey(x => x.BuildingId);
        b.Entity<PartnerCostRow>().HasKey(x => x.ChargeId);
        b.Entity<PartnerCostRow>().Property(x => x.ChargeId).ValueGeneratedNever();
        b.Entity<ServiceUserRow>().HasKey(x => new { x.ServiceId, x.UserId });
        b.Entity<ServiceCostRow>().HasKey(x => x.ServiceId);
        b.Entity<ServiceCostRow>().Property(x => x.ServiceId).ValueGeneratedNever();
        b.Entity<MasterServiceComponentRow>().HasKey(x => new { x.MasterServiceId, x.ServiceId });

        // columns the database fills in by its DEFAULT
        b.Entity<UserRow>().Property(x => x.CreatedAt).ValueGeneratedOnAdd();
        b.Entity<BuildingRow>().Property(x => x.CreatedAt).ValueGeneratedOnAdd();
        b.Entity<UserDeletionRow>().Property(x => x.DeletedAt).ValueGeneratedOnAdd();
        b.Entity<RecordDeletionRow>().Property(x => x.DeletedAt).ValueGeneratedOnAdd();
        b.Entity<AccountRow>().Property(x => x.CreatedAt).ValueGeneratedOnAdd();
        b.Entity<ResidentRow>().Property(x => x.CreatedAt).ValueGeneratedOnAdd();
        b.Entity<ServiceRow>().Property(x => x.CreatedAt).ValueGeneratedOnAdd();
        b.Entity<AllocationRow>().Property(x => x.CreatedAt).ValueGeneratedOnAdd();
        b.Entity<PaymentBatchRow>().Property(x => x.CreatedAt).ValueGeneratedOnAdd();
        b.Entity<OfferUseRow>().Property(x => x.CreatedAt).ValueGeneratedOnAdd();
        b.Entity<ReceiptRow>().Property(x => x.CreatedAt).ValueGeneratedOnAdd();
        b.Entity<MasterServiceRow>().Property(x => x.CreatedAt).ValueGeneratedOnAdd();
    }

    // Marks only the named columns as changed, so an UPDATE writes exactly the columns the C++ app writes
    // (an "AFTER UPDATE OF col" trigger fires on the columns named in SET, even when the value is the same).
    public void MarkChanged<T>(T row, params string[] properties) where T : class
    {
        var entry = Entry(row);
        foreach (var p in properties) entry.Property(p).IsModified = true;
    }
}
