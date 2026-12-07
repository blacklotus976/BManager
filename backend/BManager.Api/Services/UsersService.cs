using BManager.Api.Contracts;
using BManager.Api.Data;
using BManager.Api.Data.Entities;
using Microsoft.EntityFrameworkCore;

namespace BManager.Api.Services;

// Clients. Port of SqliteConn's "USERS" section: same searches, same rules, same results.
// Where a client is: his own address (own_*), else his apartment's building; a building client's are its building's.
public sealed class UsersService(BManagerDb db, Tx tx, Clock clock, BuildingsService buildings, ResidentsService residents)
{
    public string Error { get; private set; } = "";

    // One client as the lists see him (kUserSelect in the C++ app).
    private sealed class UserView
    {
        public UserRow U { get; set; } = null!;
        public string? AptLabel { get; set; }
        public int? BuildingId { get; set; }
        public string Address { get; set; } = "";
        public string Area { get; set; } = "";
        public string PostalCode { get; set; } = "";
    }

    private IQueryable<UserView> View() =>
        from u in db.Users.AsNoTracking()
        join a0 in db.Apartments on u.ApartmentId equals (int?)a0.Id into aj
        from a in aj.DefaultIfEmpty()
        join b0 in db.Buildings on (int?)a.BuildingId equals (int?)b0.Id into bj
        from b in bj.DefaultIfEmpty()
        join cb0 in db.Buildings on u.ClientBuildingId equals (int?)cb0.Id into cbj
        from cb in cbj.DefaultIfEmpty()
        select new UserView
        {
            U = u,
            AptLabel = a.Label,
            BuildingId = (int?)b.Id ?? (int?)cb.Id,
            Address = u.Kind == "building" ? (cb.Address ?? "") : (u.OwnAddress != null && u.OwnAddress != "" ? u.OwnAddress! : (b.Address ?? "")),
            Area = u.Kind == "building" ? (cb.Area ?? "") : (u.OwnArea != null && u.OwnArea != "" ? u.OwnArea! : (b.Area ?? "")),
            PostalCode = u.Kind == "building" ? (cb.PostalCode ?? "") : (u.OwnPostalCode != null && u.OwnPostalCode != "" ? u.OwnPostalCode! : (b.PostalCode ?? "")),
        };

    private IQueryable<UserView> Listed() => View().Where(v => !db.UserDeletions.Any(d => d.UserId == v.U.Id));

    // Free text over what identifies a client and where he lives.
    public async Task<List<UserDto>> SearchUsers(string query, int offset, int limit)
    {
        var p = "%" + query + "%";
        var q = Listed().Where(v => EF.Functions.Like(v.U.FullName, p) || EF.Functions.Like(v.U.Phone!, p) || EF.Functions.Like(v.U.SpecialCode!, p) ||
                                    EF.Functions.Like(v.AptLabel!, p) || EF.Functions.Like(v.Address, p) || EF.Functions.Like(v.Area, p) ||
                                    EF.Functions.Like(v.PostalCode, p))
                        .OrderBy(v => v.U.Id).Skip(Math.Max(0, offset));
        if (limit >= 0) q = q.Take(limit);                    // SQLite: a negative LIMIT means no limit
        return (await q.ToListAsync()).Select(ToDto).ToList();
    }

    // Αναζήτηση tab: each non-empty field is one AND-ed, case-insensitive (ASCII, like SQLite's lower()) substring match.
    public async Task<List<UserDto>> AdvancedSearchUsers(UserDto c, string idQuery)
    {
        var q = Listed();
        if (idQuery != "") q = q.Where(v => EF.Functions.Like(BManagerDb.SqlLower(v.U.Id.ToString()), "%" + BManagerDb.SqlLower(idQuery) + "%"));
        if (c.FullName != "") q = q.Where(v => EF.Functions.Like(BManagerDb.SqlLower(v.U.FullName), "%" + BManagerDb.SqlLower(c.FullName) + "%"));
        if (c.Phone != "") q = q.Where(v => EF.Functions.Like(BManagerDb.SqlLower(v.U.Phone), "%" + BManagerDb.SqlLower(c.Phone) + "%"));
        if (c.Address != "") q = q.Where(v => EF.Functions.Like(BManagerDb.SqlLower(v.Address), "%" + BManagerDb.SqlLower(c.Address) + "%"));
        if (c.Area != "") q = q.Where(v => EF.Functions.Like(BManagerDb.SqlLower(v.Area), "%" + BManagerDb.SqlLower(c.Area) + "%"));
        if (c.PostalCode != "") q = q.Where(v => EF.Functions.Like(BManagerDb.SqlLower(v.PostalCode), "%" + BManagerDb.SqlLower(c.PostalCode) + "%"));
        if (c.Apartment != "") q = q.Where(v => EF.Functions.Like(BManagerDb.SqlLower(v.AptLabel), "%" + BManagerDb.SqlLower(c.Apartment) + "%"));
        if (c.SpecialCode != "") q = q.Where(v => EF.Functions.Like(BManagerDb.SqlLower(v.U.SpecialCode), "%" + BManagerDb.SqlLower(c.SpecialCode) + "%"));
        return (await q.OrderBy(v => v.U.FullName).ThenBy(v => v.U.Id).Take(2000).ToListAsync()).Select(ToDto).ToList();
    }

    public async Task<UserDto> GetUserById(int id)
    {
        var v = await View().FirstOrDefaultAsync(x => x.U.Id == id);
        return v is null ? new UserDto() : ToDto(v);
    }

    public async Task<string> UserDeletedAt(int id)
    {
        var d = await db.UserDeletions.AsNoTracking().FirstOrDefaultAsync(x => x.UserId == id);
        return d is null ? "" : clock.LocalFromUtc(d.DeletedAt);
    }

    public async Task<bool> AddUser(UserDto u)
    {
        if (u.Kind == "building")      // a building client: create the building; its client row follows (trigger)
        {
            bool okB = await tx.Run("add_bclient", async () =>
            {
                var b = new BuildingDto { Address = u.Address != "" ? u.Address : u.FullName, Afm = u.Afm, Area = u.Area, PostalCode = u.PostalCode };
                int bid = await buildings.AddBuilding(b);
                if (bid <= 0) { Error = buildings.Error; return false; }
                foreach (var row in await db.Users.Where(x => x.ClientBuildingId == bid).ToListAsync())
                {
                    row.Phone = u.Phone; row.Email = u.Email; row.SpecialCode = u.SpecialCode; row.Code = u.Code; row.ExtraJson = u.ExtraJson;
                    row.ManagerName = u.ManagerName; row.FullName = u.FullName != "" ? u.FullName : b.Address;
                    db.MarkChanged(row, nameof(row.Phone), nameof(row.Email), nameof(row.SpecialCode), nameof(row.Code), nameof(row.ExtraJson),
                                   nameof(row.ManagerName), nameof(row.FullName));
                }
                await Save();
                return true;
            });
            if (!okB && Error == "") Error = tx.Error;
            return okB;
        }
        bool ok = await tx.Run("add_user", async () =>
        {
            var row = new UserRow
            {
                FullName = u.FullName, Phone = u.Phone, SpecialCode = u.SpecialCode, ApartmentId = u.ApartmentId < 0 ? null : u.ApartmentId,
                Kind = u.Kind == "business" ? "business" : "person",   // building clients come only with their building
                Email = u.Email, Afm = u.Afm, Code = u.Code, ExtraJson = u.ExtraJson, ManagerName = u.ManagerName,
                OwnAddress = u.Address, OwnArea = u.Area, OwnPostalCode = u.PostalCode,
            };
            db.Users.Add(row);
            await Save();
            if (u.ApartmentId > 0) { db.Residencies.Add(new ResidencyRow { UserId = row.Id, ApartmentId = u.ApartmentId, FromDate = clock.Today }); await Save(); }
            return true;
        });
        if (!ok) Error = tx.Error;
        return ok;
    }

    public async Task<bool> EditUser(int id, UserDto u)
    {
        var old = await GetUserById(id);
        // the kind of a building client never changes (it belongs to its building); a person can become a business
        string kind = old.Kind == "building" ? "building" : (u.Kind == "business" ? "business" : "person");
        string name = u.FullName;
        bool ok = await tx.Run("edit_user", async () =>
        {
            if (kind == "building" && old.ClientBuildingId > 0)   // its address (= its name), area, ΤΚ and ΑΦΜ are the building's
            {
                var b = await buildings.GetBuildingById(old.ClientBuildingId);
                string addr = u.Address != "" ? u.Address : b.Address;
                if (b.Id > 0 && (b.Address != addr || b.Afm != u.Afm || b.Area != u.Area || b.PostalCode != u.PostalCode))
                {
                    b.Address = addr; b.Afm = u.Afm; b.Area = u.Area; b.PostalCode = u.PostalCode;
                    await buildings.EditBuilding(b.Id, b);
                }
                if (name == "" || name == old.Address) name = addr;   // no name of its own: called by its building's address
            }
            var row = await db.Users.FirstOrDefaultAsync(x => x.Id == id);
            if (row is not null)
            {
                bool own = kind != "building";                    // a building's are kept on the building
                row.FullName = name; row.Phone = u.Phone; row.SpecialCode = u.SpecialCode;
                row.ApartmentId = kind == "building" || u.ApartmentId < 0 ? null : u.ApartmentId;
                row.Kind = kind; row.Email = u.Email; row.Afm = u.Afm; row.Code = u.Code; row.ExtraJson = u.ExtraJson; row.ManagerName = u.ManagerName;
                row.OwnAddress = own ? u.Address : ""; row.OwnArea = own ? u.Area : ""; row.OwnPostalCode = own ? u.PostalCode : "";
                db.MarkChanged(row, nameof(row.FullName), nameof(row.Phone), nameof(row.SpecialCode), nameof(row.ApartmentId), nameof(row.Kind),
                               nameof(row.Email), nameof(row.Afm), nameof(row.Code), nameof(row.ExtraJson), nameof(row.ManagerName),
                               nameof(row.OwnAddress), nameof(row.OwnArea), nameof(row.OwnPostalCode));
                await Save();
            }
            if (old.ApartmentId != u.ApartmentId)                 // moved: close the old stay, open the new one
            {
                var today = clock.Today;
                await db.Residencies.Where(r => r.UserId == id && r.ToDate == null).ExecuteUpdateAsync(s => s.SetProperty(r => r.ToDate, today));
                if (u.ApartmentId > 0) { db.Residencies.Add(new ResidencyRow { UserId = id, ApartmentId = u.ApartmentId, FromDate = today }); await Save(); }
            }
            return true;
        });
        if (!ok) Error = tx.Error;
        return ok;
    }

    // "Deleting" a client takes him out of every list and ends his stay; his charges, payments and receipts stay.
    public async Task<bool> RemoveUser(int id)
    {
        if (await UserDeletedAt(id) != "") return true;
        if ((await GetUserById(id)).Id < 0) { Error = "Ο πελάτης δεν υπάρχει."; return false; }
        bool ok = await tx.Run("rm_user", async () =>
        {
            var stays = await db.Residents.AsNoTracking().Where(r => r.UserId == id).OrderByDescending(r => r.StartDate).ThenByDescending(r => r.Id).ToListAsync();
            foreach (var stay in stays)                       // a resident moves to the past residents, with what he owes noted
                if (stay.EndDate == null && !await residents.EndResident(stay.Id, clock.Today)) { Error = residents.Error; return false; }
            var today = clock.Today;
            await db.Residencies.Where(r => r.UserId == id && r.ToDate == null).ExecuteUpdateAsync(s => s.SetProperty(r => r.ToDate, today));
            await db.Users.Where(u => u.Id == id).ExecuteUpdateAsync(s => s.SetProperty(u => u.ApartmentId, (int?)null));
            db.UserDeletions.Add(new UserDeletionRow { UserId = id });
            await Save();
            var snap = await Snapshots.RowsJson(db, "users", "id = {0}", id);
            await BuildingsService.ArchiveDeletion(db, "user", id, (await GetUserById(id)).FullName, true, snap);
            return true;
        });
        if (!ok && Error == "") Error = tx.Error;
        return ok;
    }

    // The roster of a service (deleted clients included, like the C++ query), by name.
    public async Task<List<UserDto>> GetUsersForService(int serviceId)
    {
        var q = from v in View()
                join su in db.ServiceUsers on v.U.Id equals su.UserId
                where su.ServiceId == serviceId
                orderby v.U.FullName, v.U.Id
                select v;
        return (await q.ToListAsync()).Select(ToDto).ToList();
    }

    private async Task Save() { await db.SaveChangesAsync(); db.ChangeTracker.Clear(); }

    private UserDto ToDto(UserView v) => new()
    {
        Id = v.U.Id, FullName = v.U.FullName, Phone = v.U.Phone ?? "", SpecialCode = v.U.SpecialCode ?? "", CreatedAt = clock.LocalFromUtc(v.U.CreatedAt),
        ApartmentId = v.U.ApartmentId ?? -1, Apartment = v.AptLabel ?? "", BuildingId = v.BuildingId ?? -1,
        Address = v.Address, Area = v.Area, PostalCode = v.PostalCode, Kind = v.U.Kind ?? "person", Email = v.U.Email ?? "", Afm = v.U.Afm ?? "",
        ClientBuildingId = v.U.ClientBuildingId ?? -1, Resident = v.U.Resident != 0, Code = v.U.Code ?? "", ExtraJson = v.U.ExtraJson ?? "",
        ManagerName = v.U.ManagerName ?? "",
    };
}
