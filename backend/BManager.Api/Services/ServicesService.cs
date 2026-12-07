using BManager.Api.Contracts;
using BManager.Api.Data;
using BManager.Api.Data.Entities;
using Microsoft.EntityFrameworkCore;

namespace BManager.Api.Services;

// The services catalog and packages. Port of SqliteConn's "SERVICES" and "MASTER SERVICES" sections.
// Like the C++ code, each statement stands on its own (no all-or-nothing around addServiceGetId / editService):
// a service whose roster row fails is still created, exactly as it is in the office app.
public sealed class ServicesService(BManagerDb db, Tx tx, Clock clock)
{
    public string Error { get; private set; } = "";

    private static double RoundMoney(double eur) => Math.Round(eur * 100.0, MidpointRounding.AwayFromZero) / 100.0;   // llround(eur*100)/100

    // price, code and cost come with every service (priceOf / codeOf / costOf in the C++ app)
    private IQueryable<ServiceDto> Dtos(IQueryable<ServiceRow> rows, bool localCreatedAt = false) =>
        from s in rows
        join c0 in db.ServiceCosts on s.Id equals c0.ServiceId into cj
        from c in cj.DefaultIfEmpty()
        select new ServiceDto
        {
            Id = s.Id, Label = s.Label, ExtraNotes = s.ExtraNotes ?? "", CreatedAt = s.CreatedAt ?? "",
            SuggestedPrice = s.SuggestedPrice ?? 0.0, Code = s.Code ?? "", CostPrice = c == null ? 0.0 : c.Cost,
        };

    private static List<ServiceDto> Finish(List<ServiceDto> list)
    {
        foreach (var s in list) s.CostPrice = RoundMoney(s.CostPrice);
        return list;
    }

    private IQueryable<ServiceRow> NotHidden(IQueryable<ServiceRow> q) =>
        q.Where(s => !db.RecordDeletions.Any(d => d.Entity == "service" && d.RecordId == s.Id && d.Hidden == 1 && d.RestoredAt == null));

    public async Task<List<ServiceDto>> SearchServices(string query, int offset, int limit)
    {
        var p = "%" + query + "%";
        var rows = NotHidden(db.Services.AsNoTracking()).Where(s => EF.Functions.Like(s.Label, p) || EF.Functions.Like(s.ExtraNotes!, p)).OrderBy(s => s.Id).Skip(offset);
        if (limit >= 0) rows = rows.Take(limit);
        return Finish(await Dtos(rows).ToListAsync());
    }

    // Not filtered by hidden, like the C++ query.
    public async Task<List<ServiceDto>> AdvancedSearchServices(string label, string extraNotes, string idQuery)
    {
        var q = db.Services.AsNoTracking();
        if (idQuery != "") q = q.Where(s => EF.Functions.Like(BManagerDb.SqlLower(s.Id.ToString()), "%" + BManagerDb.SqlLower(idQuery) + "%"));
        if (label != "") q = q.Where(s => EF.Functions.Like(BManagerDb.SqlLower(s.Label), "%" + BManagerDb.SqlLower(label) + "%"));
        if (extraNotes != "") q = q.Where(s => EF.Functions.Like(BManagerDb.SqlLower(s.ExtraNotes), "%" + BManagerDb.SqlLower(extraNotes) + "%"));
        return Finish(await Dtos(q.OrderBy(s => s.Label).ThenBy(s => s.Id).Take(2000)).ToListAsync());
    }

    public async Task<ServiceDto> GetServiceById(int id) =>
        Finish(await Dtos(db.Services.AsNoTracking().Where(s => s.Id == id)).ToListAsync()).FirstOrDefault() ?? new ServiceDto();

    // In the order they were put on the client's roster (the C++ query walks service_users by its user_id index,
    // which keeps equal keys in rowid order).
    public async Task<List<ServiceDto>> GetServicesForUser(int userId)
    {
        var order = await db.Database.SqlQuery<int>($"SELECT service_id AS \"Value\" FROM service_users WHERE user_id = {userId} ORDER BY rowid").ToListAsync();
        var byId = Finish(await Dtos(db.Services.AsNoTracking().Where(s => order.Contains(s.Id))).ToListAsync()).ToDictionary(s => s.Id);
        return order.Where(byId.ContainsKey).Select(id => byId[id]).ToList();
    }

    // The new service's id, or -1. userId < 0: an independent service (no roster row).
    public async Task<int> AddService(int userId, ServiceDto s)
    {
        double price = RoundMoney(s.SuggestedPrice);
        if (price < 0.0) { Error = ""; return -1; }                      // the price is only a suggestion: 0 = none
        var row = new ServiceRow { Label = s.Label, ExtraNotes = s.ExtraNotes, SuggestedPrice = price, Code = s.Code };
        if (!await tx.Run("add_service", async () => { db.Services.Add(row); await Save(); return true; })) { Error = tx.Error; return -1; }
        if (s.CostPrice > 0.0) await SetServiceCost(row.Id, s.CostPrice);
        if (userId >= 0 && !await AddServiceUser(row.Id, userId)) return -1;
        return row.Id;
    }

    // INSERT OR IGNORE: already on the roster is fine; an unknown service or client is refused (foreign key).
    public async Task<bool> AddServiceUser(int serviceId, int userId)
    {
        bool ok = await tx.Run("add_service_user", async () =>
        {
            if (await db.ServiceUsers.AnyAsync(x => x.ServiceId == serviceId && x.UserId == userId)) return true;
            db.ServiceUsers.Add(new ServiceUserRow { ServiceId = serviceId, UserId = userId });
            await Save();
            return true;
        });
        Error = "";                       // the C++ app gives no reason (an unknown service or client: foreign key)
        return ok;
    }

    public async Task<bool> EditService(int id, ServiceDto s)
    {
        double price = RoundMoney(s.SuggestedPrice);
        if (price < 0.0) { Error = ""; return false; }
        bool ok = await tx.Run("edit_service", async () =>
        {
            var row = await db.Services.FirstOrDefaultAsync(x => x.Id == id);
            if (row is null) return true;                                // UPDATE ... WHERE id = ?: nothing to change is not an error
            row.Label = s.Label; row.ExtraNotes = s.ExtraNotes; row.SuggestedPrice = price; row.Code = s.Code;
            db.MarkChanged(row, nameof(row.Label), nameof(row.ExtraNotes), nameof(row.SuggestedPrice), nameof(row.Code));
            await Save();
            return true;
        });
        if (!ok) { Error = tx.Error; return false; }
        await SetServiceCost(id, s.CostPrice);                           // the C++ app answers true whatever this does
        return true;
    }

    // cost <= 0 removes it; otherwise insert or update (INSERT ... ON CONFLICT DO UPDATE)
    private async Task<bool> SetServiceCost(int serviceId, double cost)
    {
        cost = RoundMoney(cost);
        bool ok = await tx.Run("set_service_cost", async () =>
        {
            if (cost <= 0.0) { await db.ServiceCosts.Where(c => c.ServiceId == serviceId).ExecuteDeleteAsync(); return true; }
            var row = await db.ServiceCosts.FirstOrDefaultAsync(c => c.ServiceId == serviceId);
            if (row is null) db.ServiceCosts.Add(new ServiceCostRow { ServiceId = serviceId, Cost = cost });
            else { row.Cost = cost; db.MarkChanged(row, nameof(row.Cost)); }
            await Save();
            return true;
        });
        if (!ok) Error = tx.Error;
        return ok;
    }

    // Hidden, never deleted: the row and every charge of it stay.
    public async Task<bool> RemoveService(int id)
    {
        var s = await GetServiceById(id);
        if (s.Id < 0) { Error = "Η υπηρεσία δεν υπάρχει."; return false; }
        await BuildingsService.ArchiveDeletion(db, "service", id, s.Label, true, await Snapshots.RowsJson(db, "services", "id = {0}", id));
        return true;
    }

    // --- packages ---
    public async Task<List<MasterServiceDto>> GetMasterServices() =>
        await db.MasterServices.AsNoTracking().Where(m => m.Active == 1).OrderBy(m => m.Label).ThenBy(m => m.Id)
                .Select(m => new MasterServiceDto { Id = m.Id, Label = m.Label }).ToListAsync();     // created_at is not read, as in the C++ app

    public async Task<List<ServiceDto>> GetMasterServiceComponents(int masterServiceId)
    {
        var rows = db.Services.AsNoTracking()
            .Where(s => db.MasterServiceComponents.Any(c => c.ServiceId == s.Id && c.MasterServiceId == masterServiceId && c.RemovedAt == null))
            .OrderBy(s => s.Label).ThenBy(s => s.Id);
        var list = Finish(await Dtos(rows).ToListAsync());
        foreach (var s in list) s.CreatedAt = clock.LocalFromUtc(s.CreatedAt);
        return list;
    }

    public async Task<int> AddMasterService(string label)
    {
        var row = new MasterServiceRow { Label = label };
        if (!await tx.Run("add_package", async () => { db.MasterServices.Add(row); await Save(); return true; })) { Error = tx.Error; return -1; }
        return row.Id;
    }

    // Adding back a removed component brings it back (ON CONFLICT ... SET removed_at = NULL).
    public async Task<bool> AddMasterServiceComponent(int masterServiceId, int serviceId)
    {
        bool ok = await tx.Run("add_component", async () =>
        {
            var row = await db.MasterServiceComponents.FirstOrDefaultAsync(c => c.MasterServiceId == masterServiceId && c.ServiceId == serviceId);
            if (row is null) db.MasterServiceComponents.Add(new MasterServiceComponentRow { MasterServiceId = masterServiceId, ServiceId = serviceId });
            else if (row.RemovedAt != null) { row.RemovedAt = null; db.MarkChanged(row, nameof(row.RemovedAt)); }
            else return true;
            await Save();
            return true;
        });
        Error = "";                       // the C++ app gives no reason (an unknown package or service: foreign key)
        return ok;
    }

    public async Task<bool> RemoveMasterServiceComponent(int masterServiceId, int serviceId)
    {
        var now = UtcNow();
        return await Update("rm_component", () => db.MasterServiceComponents
            .Where(c => c.MasterServiceId == masterServiceId && c.ServiceId == serviceId && c.RemovedAt == null)
            .ExecuteUpdateAsync(u => u.SetProperty(c => c.RemovedAt, now)));
    }

    // retired, never deleted: charges made from it and its old contents stay explainable
    public async Task<bool> RemoveMasterService(int id)
    {
        var now = UtcNow();
        return await Update("rm_package", () => db.MasterServices.Where(m => m.Id == id && m.Active == 1)
            .ExecuteUpdateAsync(u => u.SetProperty(m => m.Active, 0).SetProperty(m => m.RetiredAt, now)));
    }

    public async Task<bool> RenameMasterService(int id, string label) =>
        await Update("rename_package", () => db.MasterServices.Where(m => m.Id == id && m.Active == 1).ExecuteUpdateAsync(u => u.SetProperty(m => m.Label, label)));

    public async Task<List<MasterServiceSummaryDto>> GetMasterServiceSummaries(UsersService users)
    {
        var list = new List<MasterServiceSummaryDto>();
        foreach (var m in await GetMasterServices())
        {
            var sum = new MasterServiceSummaryDto { MasterService = m, Components = await GetMasterServiceComponents(m.Id) };
            foreach (var c in sum.Components) sum.ComponentRosters.Add(await users.GetUsersForService(c.Id));
            list.Add(sum);
        }
        return list;
    }

    private async Task<bool> Update(string name, Func<Task<int>> statement)
    {
        bool ok = await tx.Run(name, async () => { await statement(); return true; });
        Error = ok ? "" : tx.Error;
        return ok;
    }

    private static string UtcNow() => DateTime.UtcNow.ToString("yyyy-MM-dd HH:mm:ss");    // datetime('now')

    private async Task Save() { await db.SaveChangesAsync(); db.ChangeTracker.Clear(); }
}
