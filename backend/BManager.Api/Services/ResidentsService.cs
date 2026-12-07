using BManager.Api.Contracts;
using BManager.Api.Data;
using BManager.Api.Data.Entities;
using Microsoft.EntityFrameworkCore;

namespace BManager.Api.Services;

// Who lives where. Port of SqliteConn's "APARTMENT HISTORY" (residencies: the stays of clients) and the residents
// (Ένοικοι, Διαχείριση: stays of people in managed buildings, never clients) sections.
public sealed class ResidentsService(BManagerDb db, Tx tx, Clock clock)
{
    public string Error { get; private set; } = "";

    // ---------------- apartment history (residencies) ----------------

    public Task<List<ResidencyDto>> GetResidencies(int apartmentId) => Residencies(db.Residencies.Where(r => r.ApartmentId == apartmentId));
    public Task<List<ResidencyDto>> GetUserResidencies(int userId) => Residencies(db.Residencies.Where(r => r.UserId == userId));

    private static async Task<List<ResidencyDto>> Residencies(IQueryable<ResidencyRow> q) =>
        await q.AsNoTracking().OrderBy(r => r.FromDate).ThenBy(r => r.Id)
               .Select(r => new ResidencyDto { Id = r.Id, UserId = r.UserId, ApartmentId = r.ApartmentId, FromDate = r.FromDate, ToDate = r.ToDate ?? "" })
               .ToListAsync();

    // Replaces a client's whole history; his current apartment follows the open stay, and his charges take the
    // apartment he lived in on their date (except those on an issued receipt: the receipt shows where they were).
    public async Task<bool> SetResidencyHistory(int userId, List<ResidencyDto> history)
    {
        bool ok = await tx.Run("set_history", async () =>
        {
            await db.Residencies.Where(r => r.UserId == userId).ExecuteDeleteAsync();
            int currentApt = -1;
            foreach (var r in history)
            {
                db.Residencies.Add(new ResidencyRow
                {
                    UserId = userId, ApartmentId = r.ApartmentId, FromDate = r.FromDate == "" ? "1970-01-01" : r.FromDate, ToDate = r.ToDate == "" ? null : r.ToDate,
                });
                await Save();
                if (r.ToDate == "") currentApt = r.ApartmentId;
            }
            int? apt = currentApt > 0 ? currentApt : null;
            await db.Users.Where(u => u.Id == userId).ExecuteUpdateAsync(s => s.SetProperty(u => u.ApartmentId, apt));
            await db.Charges
                .Where(c => c.UserId == userId &&
                            !db.ReceiptLines.Any(rl => rl.ChargeId == c.Id && db.Receipts.Any(rc => rc.Id == rl.ReceiptId && rc.Status == "issued")))
                .ExecuteUpdateAsync(s => s.SetProperty(c => c.ApartmentId, c =>
                    db.Residencies.Where(r => r.UserId == c.UserId && string.Compare(r.FromDate, c.ChargeDate) <= 0 &&
                                              (r.ToDate == null || string.Compare(r.ToDate, c.ChargeDate) >= 0))
                                  .OrderByDescending(r => r.FromDate).ThenByDescending(r => r.Id)
                                  .Select(r => (int?)r.ApartmentId).FirstOrDefault() ?? c.ApartmentId));
            return true;
        });
        if (!ok) Error = tx.Error;
        return ok;
    }

    // The apartment a client lived in on that date: the stay covering it; before his first stay, the first one's;
    // between stays or after the last, none (-1); with no history at all, where he lives now.
    public async Task<int> ApartmentAt(int userId, int y, int m, int d)
    {
        if (userId <= 0) return -1;
        string date = $"{y:0000}-{m:00}-{d:00}";
        int apt = await db.Residencies.AsNoTracking()
            .Where(r => r.UserId == userId && string.Compare(r.FromDate, date) <= 0 && (r.ToDate == null || string.Compare(r.ToDate, date) >= 0))
            .OrderByDescending(r => r.FromDate).ThenByDescending(r => r.Id).Select(r => r.ApartmentId).FirstOrDefaultAsync();
        if (apt > 0) return apt;
        var first = await db.Residencies.AsNoTracking().Where(r => r.UserId == userId).OrderBy(r => r.FromDate).ThenBy(r => r.Id)
                            .Select(r => new { r.ApartmentId, r.FromDate }).FirstOrDefaultAsync();
        if (first != null) return string.CompareOrdinal(date, first.FromDate) < 0 ? first.ApartmentId : -1;
        return await db.Users.AsNoTracking().Where(u => u.Id == userId).Select(u => u.ApartmentId).FirstOrDefaultAsync() ?? -1;
    }

    // ---------------- residents (Ένοικοι) ----------------

    private sealed class StayView
    {
        public ResidentRow R { get; set; } = null!;
        public int? BuildingId { get; set; }
        public string? Apartment { get; set; }
        public string? Building { get; set; }
    }

    private IQueryable<StayView> Stays() =>
        from r in db.Residents.AsNoTracking()
        join a0 in db.Apartments on r.ApartmentId equals a0.Id into aj
        from a in aj.DefaultIfEmpty()
        join b0 in db.Buildings on (int?)a.BuildingId equals (int?)b0.Id into bj
        from b in bj.DefaultIfEmpty()
        select new StayView { R = r, BuildingId = (int?)a.BuildingId, Apartment = a.Label, Building = b.Address };

    // a building's residents (now, or everyone who ever lived there), by apartment then start
    public async Task<List<ResidentDto>> GetResidents(int buildingId, bool includeEnded)
    {
        var q = Stays().Where(s => s.BuildingId == buildingId);
        if (!includeEnded) q = q.Where(s => s.R.EndDate == null);
        return (await q.OrderBy(s => s.Apartment).ThenBy(s => s.R.StartDate).ThenBy(s => s.R.Id).ToListAsync()).Select(ToDto).ToList();
    }

    public async Task<List<ResidentDto>> GetResidentStays(int userId) =>
        (await Stays().Where(s => s.R.UserId == userId).OrderByDescending(s => s.R.StartDate).ThenByDescending(s => s.R.Id).ToListAsync()).Select(ToDto).ToList();

    public async Task<ResidentDto> GetResidentById(int id)
    {
        var s = await Stays().FirstOrDefaultAsync(x => x.R.Id == id);
        return s is null ? new ResidentDto() : ToDto(s);
    }

    // the resident behind any record that carries his money (his own, or his old client record); -1 = none
    public async Task<int> ResidentUserFor(int anyUserId) =>
        await db.Residents.AsNoTracking().Where(r => r.UserId == anyUserId || r.LegacyUserId == anyUserId)
                .OrderByDescending(r => r.UserId == anyUserId ? 1 : 0).ThenByDescending(r => r.StartDate)
                .Select(r => (int?)r.UserId).FirstOrDefaultAsync() ?? -1;

    // A new stay; reuseOf > 0 = the same person again (his record keeps his history). The stay id, or -1.
    public async Task<int> AddResident(ResidentDto input, int reuseOf)
    {
        string name = TrimR(input.FullName);
        if (name == "") { Error = "Γράψτε το όνομα του ενοίκου."; return -1; }
        if (input.StartDate.Length != 10) { Error = "Μη έγκυρη ημερομηνία έναρξης."; return -1; }
        if (!await db.Apartments.AnyAsync(a => a.Id == input.ApartmentId)) { Error = "Το διαμέρισμα δεν υπάρχει."; return -1; }
        int userId = -1;
        if (reuseOf > 0)
        {
            var prev = await GetResidentById(reuseOf);
            if (prev.Id < 0) { Error = "Ο προηγούμενος ένοικος δεν βρέθηκε."; return -1; }
            if (prev.EndDate == "") { Error = "Ο ένοικος μένει ήδη - πρώτα η αποχώρηση."; return -1; }
            userId = prev.UserId;
        }
        string? Nul(string v) => v == "" ? null : v;
        int stayId = -1;
        bool ok = await tx.Run("add_resident", async () =>
        {
            if (userId <= 0)
            {
                var u = new UserRow { FullName = name, Phone = Nul(input.Phone), Email = Nul(input.Email), Kind = "person", Resident = 1, ApartmentId = input.ApartmentId };
                db.Users.Add(u);
                await Save();
                userId = u.Id;
            }
            else
            {
                var u = await db.Users.FirstAsync(x => x.Id == userId);
                u.FullName = name; u.Phone = Nul(input.Phone); u.Email = Nul(input.Email); u.ApartmentId = input.ApartmentId;
                db.MarkChanged(u, nameof(u.FullName), nameof(u.Phone), nameof(u.Email), nameof(u.ApartmentId));
                await Save();
            }
            var stay = new ResidentRow
            {
                UserId = userId, ApartmentId = input.ApartmentId, FullName = name, Phone = Nul(input.Phone), Email = Nul(input.Email),
                StartDate = input.StartDate, Note = Nul(input.Note),
            };
            db.Residents.Add(stay);
            await Save();
            stayId = stay.Id;
            return true;
        });
        if (!ok) { Error = "Δεν αποθηκεύτηκε: " + tx.Error; return -1; }
        return stayId;
    }

    // A stay ends: what he still owes the building that day is noted on it.
    public async Task<bool> EndResident(int id, string endDate)
    {
        var r = await GetResidentById(id);
        if (r.Id < 0) { Error = "Ο ένοικος δεν βρέθηκε."; return false; }
        if (r.EndDate != "") { Error = "Η διαμονή έχει ήδη τελειώσει."; return false; }
        if (endDate.Length != 10 || string.CompareOrdinal(endDate, r.StartDate) < 0)
        { Error = "Η αποχώρηση δεν μπορεί να είναι πριν από την έναρξη (" + r.StartDate + ")."; return false; }
        bool ok = await tx.Run("end_resident", async () =>
        {
            var batches = db.JointOps.Where(o => o.BuildingId == r.BuildingId).Select(o => (int?)o.BatchId);
            var balances = await db.Charges.Where(c => c.Direction == "in" && c.Balance > 0.005 && (c.UserId == r.UserId || c.UserId == r.LegacyUserId) &&
                                                       batches.Contains(c.BatchId))
                                           .Select(c => c.Balance).ToListAsync();
            double owed = balances.Sum(x => (long)Math.Round(x * 100, MidpointRounding.AwayFromZero)) / 100.0;
            var stay = await db.Residents.FirstAsync(x => x.Id == id);
            stay.EndDate = endDate; stay.ExitOwed = owed;
            db.MarkChanged(stay, nameof(stay.EndDate), nameof(stay.ExitOwed));
            await Save();
            // where his record "lives" now: another stay still open, or nowhere
            var open = await db.Residents.Where(x => x.UserId == r.UserId && x.EndDate == null).OrderByDescending(x => x.StartDate)
                               .Select(x => (int?)x.ApartmentId).FirstOrDefaultAsync();
            await db.Users.Where(u => u.Id == r.UserId).ExecuteUpdateAsync(s => s.SetProperty(u => u.ApartmentId, open));
            return true;
        });
        if (!ok) Error = tx.Error;
        return ok;
    }

    public async Task<bool> EditResident(int id, string name, string phone, string email, string note)
    {
        var r = await GetResidentById(id);
        if (r.Id < 0) { Error = "Ο ένοικος δεν βρέθηκε."; return false; }
        string n = TrimR(name);
        if (n == "") { Error = "Γράψτε το όνομα του ενοίκου."; return false; }
        bool ok = await tx.Run("edit_resident", async () =>
        {
            var stay = await db.Residents.FirstAsync(x => x.Id == id);
            stay.FullName = n; stay.Phone = phone; stay.Email = email; stay.Note = note;
            db.MarkChanged(stay, nameof(stay.FullName), nameof(stay.Phone), nameof(stay.Email), nameof(stay.Note));
            await Save();
            var u = await db.Users.FirstOrDefaultAsync(x => x.Id == r.UserId);
            if (u != null)
            {
                u.FullName = n; u.Phone = phone; u.Email = email;
                db.MarkChanged(u, nameof(u.FullName), nameof(u.Phone), nameof(u.Email));
                await Save();
            }
            return true;
        });
        if (!ok) Error = tx.Error;
        return ok;
    }

    private static string TrimR(string s) => s.Trim(' ', '\t', '\r', '\n');

    private async Task Save() { await db.SaveChangesAsync(); db.ChangeTracker.Clear(); }

    private ResidentDto ToDto(StayView s) => new()
    {
        Id = s.R.Id, UserId = s.R.UserId, ApartmentId = s.R.ApartmentId, FullName = s.R.FullName, Phone = s.R.Phone ?? "", Email = s.R.Email ?? "",
        StartDate = s.R.StartDate, EndDate = s.R.EndDate ?? "", Note = s.R.Note ?? "", CreatedAt = clock.LocalFromUtc(s.R.CreatedAt),
        BuildingId = s.BuildingId ?? -1, Apartment = s.Apartment ?? "", Building = s.Building ?? "", LegacyUserId = s.R.LegacyUserId ?? -1,
        ExitOwed = s.R.ExitOwed ?? 0,
    };
}
