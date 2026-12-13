using BManager.Api.Configuration;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.Options;

namespace BManager.Api.Data;

// All-or-nothing operations, nested like the C++ app's savepoint()/release()/rollbackTo(): the outermost call opens a
// transaction, inner calls a savepoint. Before the outermost one commits, the charges it paid in full get their
// receipts (SqliteConn::release -> issueDueReceipts), inside the same transaction.
public sealed class Tx(BManagerDb db, IServiceProvider services)
{
    // Why the last Run failed, when the database refused it (a trigger's RAISE, a CHECK...). Like sqlite3_errmsg.
    public string Error { get; private set; } = "";

    // body returns false = undo everything it did (and say why through the service's error).
    public async Task<bool> Run(string name, Func<Task<bool>> body)
    {
        Error = "";
        try { return await RunInner(name, body); }
        catch (ReceiptRefused ex)
        {
            Error = ex.Message;
            db.ChangeTracker.Clear();
            return false;
        }
        catch (Exception ex) when (DbMessage(ex) is { } msg)
        {
            Error = msg;
            db.ChangeTracker.Clear();
            return false;
        }
    }

    // The database's own message (what sqlite3_errmsg says), or null when the exception did not come from SQLite.
    public static string? DbMessage(Exception ex)
    {
        for (Exception? e = ex; e != null; e = e.InnerException)
            if (e is Microsoft.Data.Sqlite.SqliteException se)
            {
                var m = se.Message;                                   // "SQLite Error 19: 'the message'."
                int a = m.IndexOf('\''), b = m.LastIndexOf('\'');
                return a >= 0 && b > a ? m[(a + 1)..b] : m;
            }
        return null;
    }

    private async Task<bool> RunInner(string name, Func<Task<bool>> body)
    {
        await db.Database.OpenConnectionAsync();      // one connection for the whole request: savepoints and the temp watch list live on it
        bool outer = db.Database.CurrentTransaction is null;
        var tx = outer ? await db.Database.BeginTransactionAsync() : db.Database.CurrentTransaction!;
        if (!outer) await tx.CreateSavepointAsync(name);
        try
        {
            if (!await body()) { await Undo(tx, outer, name); return false; }
            if (outer)
            {
                await IssueDueReceipts();
                await tx.CommitAsync();
                await tx.DisposeAsync();
            }
            else await tx.ReleaseSavepointAsync(name);
            return true;
        }
        catch
        {
            await Undo(tx, outer, name);
            throw;
        }
    }

    private static async Task Undo(Microsoft.EntityFrameworkCore.Storage.IDbContextTransaction tx, bool outer, string name)
    {
        if (outer) { await tx.RollbackAsync(); await tx.DisposeAsync(); }
        else await tx.RollbackToSavepointAsync(name);
    }

    private async Task IssueDueReceipts()
    {
        var receipts = services.GetRequiredService<Services.ReceiptsService>();
        if (!await receipts.IssueDueReceipts()) throw new ReceiptRefused(receipts.Error);
    }
}

// A receipt that had to be issued before commit could not be: the whole operation is undone with its reason.
public sealed class ReceiptRefused(string why) : Exception(why);

// What "now" and "today" are for the books: the office's time zone, wherever the server runs
// (the C++ app uses its PC's local time: date('now','localtime')).
public sealed class Clock(IOptions<BackendOptions> options)
{
    private readonly TimeZoneInfo _zone = TimeZoneInfo.FindSystemTimeZoneById(options.Value.TimeZone);

    public DateTime Now => TimeZoneInfo.ConvertTimeFromUtc(DateTime.UtcNow, _zone);
    public string Today => Now.ToString("yyyy-MM-dd");

    private static readonly string[] Formats =
        ["yyyy-MM-dd HH:mm:ss", "yyyy-MM-dd HH:mm:ss.FFF", "yyyy-MM-dd HH:mm", "yyyy-MM-ddTHH:mm:ss", "yyyy-MM-ddTHH:mm:ss.FFF", "yyyy-MM-dd"];

    public string UtcNow => DateTime.UtcNow.ToString("yyyy-MM-dd HH:mm:ss");     // datetime('now')

    // SQLite's datetime(x, 'utc') for a local time the app sent; null when it is not a date (SQLite gives NULL too).
    public string? UtcFromLocal(string? local)
    {
        if (string.IsNullOrEmpty(local)) return null;
        if (!DateTime.TryParseExact(local, Formats, System.Globalization.CultureInfo.InvariantCulture, System.Globalization.DateTimeStyles.None, out var t))
            return null;
        return TimeZoneInfo.ConvertTimeToUtc(DateTime.SpecifyKind(t, DateTimeKind.Unspecified), _zone).ToString("yyyy-MM-dd HH:mm:ss");
    }

    // SQLite's datetime(x, 'localtime') for a UTC timestamp the database stored; "" when it is not a date.
    public string LocalFromUtc(string? utc)
    {
        if (string.IsNullOrEmpty(utc)) return "";
        if (!DateTime.TryParseExact(utc, Formats, System.Globalization.CultureInfo.InvariantCulture,
                System.Globalization.DateTimeStyles.AdjustToUniversal | System.Globalization.DateTimeStyles.AssumeUniversal, out var t))
            return "";
        return TimeZoneInfo.ConvertTimeFromUtc(DateTime.SpecifyKind(t, DateTimeKind.Utc), _zone).ToString("yyyy-MM-dd HH:mm:ss");
    }
}

// JSON snapshots of rows, taken by SQLite itself (json_object over every column), byte for byte what the C++ app
// stores in record_deletions. Table names come only from this fixed list; values are always parameters.
public static class Snapshots
{
    private static readonly HashSet<string> Tables = ["users", "buildings", "apartments", "residencies", "services", "charges", "allocations", "payments", "monthly_bills", "monthly_bill_reasons", "joint_shares"];

    public static async Task<string> RowsJson(BManagerDb db, string table, string where, params object[] args)
    {
        if (!Tables.Contains(table)) throw new ArgumentException("not a snapshot table", nameof(table));
        var cols = await db.Database.SqlQueryRaw<string>("SELECT name AS \"Value\" FROM pragma_table_info({0})", table).ToListAsync();
        if (cols.Count == 0) return "[]";
        var obj = string.Join(", ", cols.Select(c => $"'{c}', \"{c}\""));
        var sql = $"SELECT COALESCE(json_group_array(json_object({obj})), '[]') AS \"Value\" FROM {table} WHERE {where}";
        return (await db.Database.SqlQueryRaw<string>(sql, args).ToListAsync()).FirstOrDefault() ?? "[]";
    }
}
