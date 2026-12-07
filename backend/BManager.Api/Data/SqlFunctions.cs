using System.Data.Common;
using System.Security.Cryptography;
using System.Text;
using Microsoft.Data.Sqlite;
using Microsoft.EntityFrameworkCore.Diagnostics;

namespace BManager.Api.Data;

// Who is acting and why, for this request. The audit triggers read them through app_actor() / app_reason().
public sealed class AuditScope
{
    public string Actor { get; set; } = "api@unknown";
    public string Reason { get; set; } = "";
}

// The SQL functions the C++ app registers on its connection (SqliteConn::registerSqlFunctions). The schema's
// triggers and views call them, so every connection the backend opens must have them too, with the same results.
// It also sets up the connection-local watch list of charges paid in full (SqliteConn::setupReceiptWatch).
public sealed class SqlFunctionsInterceptor(AuditScope audit) : DbConnectionInterceptor
{
    public override void ConnectionOpened(DbConnection connection, ConnectionEndEventData eventData) => Register(connection);

    public override Task ConnectionOpenedAsync(DbConnection connection, ConnectionEndEventData eventData, CancellationToken ct = default)
    {
        Register(connection);
        return Task.CompletedTask;
    }

    private void Register(DbConnection connection)
    {
        var c = (SqliteConnection)connection;
        c.CreateFunction("audit_hash", (string? t) => Sha256Hex(t ?? ""), isDeterministic: true);
        c.CreateFunction("fold", (string? t) => FoldGreek(t ?? ""), isDeterministic: true);
        c.CreateFunction("heat", (double? r) => (long)Heat(r ?? 0), isDeterministic: true);
        c.CreateFunction("app_actor", () => audit.Actor);
        c.CreateFunction("app_reason", () => audit.Reason);
        using var cmd = c.CreateCommand();
        cmd.CommandText =
            "CREATE TEMP TABLE IF NOT EXISTS receipt_due (charge_id INTEGER PRIMARY KEY);" +
            "CREATE TEMP TRIGGER IF NOT EXISTS trg_receipt_due AFTER UPDATE OF balance ON main.charges " +
            "WHEN NEW.direction = 'in' AND CAST(ROUND(NEW.balance*100) AS INTEGER) <= 0 AND CAST(ROUND(NEW.amount_due*100) AS INTEGER) > 0 " +
            "BEGIN INSERT OR IGNORE INTO receipt_due (charge_id) VALUES (NEW.id); END;";
        cmd.ExecuteNonQuery();
    }

    public static string Sha256Hex(string s) => Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(s)));

    // src/TextFold.h FoldGreek: ASCII lowercased, Greek uppercased without tonos / dialytika, final ς -> Σ.
    public static string FoldGreek(string s)
    {
        var sb = new StringBuilder(s.Length);
        foreach (char ch in s)
        {
            int cp = ch;
            if (cp < 0x80) { sb.Append(cp is >= 'A' and <= 'Z' ? (char)(cp + 32) : ch); continue; }
            int m = cp;
            if (cp is >= 0x3B1 and <= 0x3C9) m = cp == 0x3C2 ? 0x3A3 : cp - 0x20;
            else m = cp switch
            {
                0x386 or 0x3AC => 0x391,
                0x388 or 0x3AD => 0x395,
                0x389 or 0x3AE => 0x397,
                0x38A or 0x3AF or 0x3AA or 0x3CA or 0x390 => 0x399,
                0x38C or 0x3CC => 0x39F,
                0x38E or 0x3CD or 0x3AB or 0x3CB or 0x3B0 => 0x3A5,
                0x38F or 0x3CE => 0x3A9,
                _ => cp,
            };
            sb.Append((char)m);
        }
        return sb.ToString();
    }

    // DataConn::Heat: thermal colour of a 0..1 position, packed like IM_COL32.
    public static uint Heat(double r)
    {
        if (r < 0) r = 0; if (r > 1) r = 1;
        float[,] k = { { 0.15f, 0.25f, 0.95f }, { 0.10f, 0.75f, 0.95f }, { 0.30f, 0.90f, 0.35f }, { 1.00f, 0.85f, 0.15f }, { 0.95f, 0.15f, 0.10f } };
        double x = r * 4.0; int i = (int)x; if (i > 3) i = 3; float f = (float)(x - i);
        uint C(int j) => (uint)((k[i, j] + (k[i + 1, j] - k[i, j]) * f) * 255.0f + 0.5f);
        return C(0) | (C(1) << 8) | (C(2) << 16) | (255u << 24);
    }
}
