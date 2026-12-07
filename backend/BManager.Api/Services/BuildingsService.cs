using BManager.Api.Contracts;
using BManager.Api.Data;
using BManager.Api.Data.Entities;
using Microsoft.EntityFrameworkCore;

namespace BManager.Api.Services;

// Buildings and their apartments. Port of SqliteConn's "BUILDINGS & APARTMENTS" section: same rules, same results.
// A building exists on its own; clients point at one apartment. Removing an apartment or a building unassigns its
// residents (nobody is deleted) and records the removal with a snapshot of what was removed.
public sealed class BuildingsService(BManagerDb db, Tx tx)
{
    public string Error { get; private set; } = "";

    public async Task<List<BuildingDto>> GetBuildings() =>
        (await db.Buildings.AsNoTracking().OrderBy(b => b.Address).ThenBy(b => b.Area).ThenBy(b => b.Id).ToListAsync()).Select(ToDto).ToList();

    public async Task<BuildingDto> GetBuildingById(int id)
    {
        var b = await db.Buildings.AsNoTracking().FirstOrDefaultAsync(x => x.Id == id);
        return b is null ? new BuildingDto() : ToDto(b);
    }

    // The new building's id, or -1. Its client row (kind 'building') is created by a trigger.
    public async Task<int> AddBuilding(BuildingDto b)
    {
        var row = new BuildingRow { Address = b.Address, Area = b.Area, PostalCode = b.PostalCode, Afm = b.Afm };
        int id = -1;
        bool ok = await tx.Run("add_building", async () =>
        {
            db.Buildings.Add(row);
            await Save();
            id = row.Id;
            return true;
        });
        if (!ok) { Error = tx.Error; return -1; }
        return id;
    }

    public async Task<bool> EditBuilding(int id, BuildingDto b)
    {
        var ok = await tx.Run("edit_building", async () =>
        {
            var row = await db.Buildings.FirstOrDefaultAsync(x => x.Id == id);
            if (row is null) return true;                     // like UPDATE ... WHERE id = ?: nothing to change is not an error
            row.Address = b.Address; row.Area = b.Area; row.PostalCode = b.PostalCode; row.Afm = b.Afm;
            db.MarkChanged(row, nameof(row.Address), nameof(row.Area), nameof(row.PostalCode), nameof(row.Afm));
            await Save();
            return true;
        });
        if (!ok) Error = tx.Error;
        return ok;
    }

    public async Task<bool> RemoveBuilding(int id)
    {
        var old = await GetBuildingById(id);
        bool managed = await db.ManagedBuildings.AnyAsync(m => m.BuildingId == id) || await db.FundMoves.AnyAsync(f => f.BuildingId == id);
        if (managed) { Error = "Η πολυκατοικία έχει διαχείριση ή κινήσεις αποθεματικού και δεν διαγράφεται."; return false; }

        var snap = "{\"building\":" + await Snapshots.RowsJson(db, "buildings", "id = {0}", id) +
                   ",\"apartments\":" + await Snapshots.RowsJson(db, "apartments", "building_id = {0}", id) +
                   ",\"residencies\":" + await Snapshots.RowsJson(db, "residencies", "apartment_id IN (SELECT id FROM apartments WHERE building_id = {0})", id) + "}";
        var apts = db.Apartments.Where(a => a.BuildingId == id).Select(a => a.Id);
        bool ok = await tx.Run("rm_building", async () =>
        {
            await db.Users.Where(u => u.ApartmentId != null && apts.Contains(u.ApartmentId.Value)).ExecuteUpdateAsync(s => s.SetProperty(u => u.ApartmentId, (int?)null));
            await db.Residencies.Where(r => apts.Contains(r.ApartmentId)).ExecuteDeleteAsync();
            await db.Apartments.Where(a => a.BuildingId == id).ExecuteDeleteAsync();
            // its client stays in the books (its charges point at it) but leaves the lists, like a deleted client
            var clients = await db.Users.Where(u => u.ClientBuildingId == id && !db.UserDeletions.Any(d => d.UserId == u.Id))
                                        .OrderBy(u => u.Id).Select(u => u.Id).ToListAsync();
            foreach (var uid in clients) { db.UserDeletions.Add(new UserDeletionRow { UserId = uid, Note = "η πολυκατοικία διαγράφηκε" }); await Save(); }
            await db.Users.Where(u => u.ClientBuildingId == id).ExecuteUpdateAsync(s => s.SetProperty(u => u.ClientBuildingId, (int?)null));
            await db.Buildings.Where(b => b.Id == id).ExecuteDeleteAsync();
            return true;
        });
        if (!ok) { Error = tx.Error; return false; }
        await ArchiveDeletion(db, "building", id, old.Address, false, snap);
        return true;
    }

    public async Task<List<ApartmentDto>> GetApartmentsForBuilding(int buildingId) =>
        await db.Apartments.AsNoTracking().Where(a => a.BuildingId == buildingId).OrderBy(a => a.Id)
                .Select(a => new ApartmentDto { Id = a.Id, BuildingId = a.BuildingId, Label = a.Label }).ToListAsync();

    public async Task<int> AddApartment(int buildingId, string label)
    {
        var row = new ApartmentRow { BuildingId = buildingId, Label = label };
        int id = -1;
        bool ok = await tx.Run("add_apartment", async () => { db.Apartments.Add(row); await Save(); id = row.Id; return true; });
        if (!ok) { Error = tx.Error; return -1; }
        return id;
    }

    public async Task<bool> EditApartment(int id, string label)
    {
        bool ok = await tx.Run("edit_apartment", async () =>
        {
            var row = await db.Apartments.FirstOrDefaultAsync(a => a.Id == id);
            if (row is null) return true;
            row.Label = label;
            db.MarkChanged(row, nameof(row.Label));
            await Save();
            return true;
        });
        if (!ok) Error = tx.Error;
        return ok;
    }

    // Residents are unassigned, not deleted.
    public async Task<bool> RemoveApartment(int id)
    {
        var snap = "{\"apartment\":" + await Snapshots.RowsJson(db, "apartments", "id = {0}", id) +
                   ",\"residencies\":" + await Snapshots.RowsJson(db, "residencies", "apartment_id = {0}", id) + "}";
        var label = await (from a in db.Apartments
                           where a.Id == id
                           join b0 in db.Buildings on a.BuildingId equals b0.Id into bj
                           from b in bj.DefaultIfEmpty()
                           select (b.Address ?? "") + " - " + a.Label).FirstOrDefaultAsync() ?? "";
        bool ok = await tx.Run("rm_apartment", async () =>
        {
            await db.Users.Where(u => u.ApartmentId == id).ExecuteUpdateAsync(s => s.SetProperty(u => u.ApartmentId, (int?)null));
            await db.Residencies.Where(r => r.ApartmentId == id).ExecuteDeleteAsync();
            await db.Apartments.Where(a => a.Id == id).ExecuteDeleteAsync();
            return true;
        });
        if (!ok) { Error = tx.Error; return false; }
        await ArchiveDeletion(db, "apartment", id, label, false, snap);
        return true;
    }

    // Records a deletion. hidden = true: the row stays in its table and the lists skip it; false: it was removed
    // and the snapshot is what is left of it.
    public static async Task ArchiveDeletion(BManagerDb db, string entity, int recordId, string label, bool hidden, string snapshot)
    {
        db.RecordDeletions.Add(new RecordDeletionRow { Entity = entity, RecordId = recordId, Label = label, Hidden = hidden ? 1 : 0, SnapshotJson = snapshot });
        await db.SaveChangesAsync();
        db.ChangeTracker.Clear();
    }

    private async Task Save() { await db.SaveChangesAsync(); db.ChangeTracker.Clear(); }

    private static BuildingDto ToDto(BuildingRow b) => new()
    {
        Id = b.Id, Address = b.Address, Area = b.Area ?? "", PostalCode = b.PostalCode ?? "", Afm = b.Afm ?? "", CreatedAt = b.CreatedAt ?? "",
    };
}
