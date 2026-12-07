using System.Security.Claims;
using System.Text;
using BManager.Api.Configuration;
using BManager.Api.Contracts;
using BManager.Api.Data;
using BManager.Api.Data.Entities;
using Microsoft.AspNetCore.Identity;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.Options;
using Microsoft.IdentityModel.JsonWebTokens;
using Microsoft.IdentityModel.Tokens;

namespace BManager.Api.Services;

// Login accounts and their tokens. Passwords are never stored: only a salted PBKDF2 hash (ASP.NET Identity's
// PasswordHasher, 100k iterations, its format carries salt and settings). A token says who you are, your role and
// that your account was active; the token middleware checks the account is still active on every request.
public sealed class AuthService(BManagerDb db, IOptions<JwtOptions> jwt)
{
    public static readonly string[] Roles = ["admin", "worker", "client"];
    private static readonly PasswordHasher<AccountRow> Hasher = new();

    // The accounts table belongs to the backend (the C++ schema does not know it). A fixed statement, no input in it.
    public static async Task EnsureAccountsTable(BManagerDb db) =>
        await db.Database.ExecuteSqlRawAsync(
            "CREATE TABLE IF NOT EXISTS app_accounts (" +
            " id INTEGER PRIMARY KEY AUTOINCREMENT," +
            " username TEXT NOT NULL UNIQUE COLLATE NOCASE CHECK (TRIM(username) <> '')," +
            " password_hash TEXT NOT NULL," +
            " role TEXT NOT NULL CHECK (role IN ('admin','worker','client'))," +
            " active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0,1))," +
            " created_at TEXT NOT NULL DEFAULT (datetime('now'))," +
            " last_login_at TEXT)");

    public async Task<LoginResult?> Login(string username, string password)
    {
        var acc = await db.Accounts.FirstOrDefaultAsync(a => a.Username == username);
        if (acc is null)
        {
            Hasher.HashPassword(new AccountRow(), password);           // same time spent whether the name exists or not
            return null;
        }
        var check = Hasher.VerifyHashedPassword(acc, acc.PasswordHash, password);
        if (check == PasswordVerificationResult.Failed || acc.Active != 1) return null;
        if (check == PasswordVerificationResult.SuccessRehashNeeded) acc.PasswordHash = Hasher.HashPassword(acc, password);
        acc.LastLoginAt = DateTime.UtcNow.ToString("yyyy-MM-dd HH:mm:ss");
        await db.SaveChangesAsync();
        db.ChangeTracker.Clear();
        var expires = DateTime.UtcNow.AddMinutes(jwt.Value.ExpiryMinutes);
        return new LoginResult(IssueToken(acc, expires), acc.Role, acc.Username, expires.ToString("yyyy-MM-ddTHH:mm:ssZ"));
    }

    public Task<bool> AnyAccount() => db.Accounts.AnyAsync();

    public async Task<(int id, string error)> CreateAccount(string username, string password, string role)
    {
        username = username.Trim();
        if (username == "") return (-1, "Username is empty.");
        if (!Roles.Contains(role)) return (-1, "Unknown role.");
        if (password.Length < 10) return (-1, "The password must have at least 10 characters.");
        if (await db.Accounts.AnyAsync(a => a.Username == username)) return (-1, "That username is taken.");
        var acc = new AccountRow { Username = username, Role = role, Active = 1 };
        acc.PasswordHash = Hasher.HashPassword(acc, password);
        db.Accounts.Add(acc);
        await db.SaveChangesAsync();
        db.ChangeTracker.Clear();
        return (acc.Id, "");
    }

    // Demo role switch: a token for an admin account that acts as another role. Only an account whose role in the
    // database is admin gets one; the middleware checks that again on every request. "admin" = back to normal.
    public async Task<LoginResult?> ActAs(int accountId, string role)
    {
        var acc = await db.Accounts.AsNoTracking().FirstOrDefaultAsync(a => a.Id == accountId);
        if (acc is null || acc.Active != 1 || acc.Role != "admin" || !Roles.Contains(role)) return null;
        var expires = DateTime.UtcNow.AddMinutes(jwt.Value.ExpiryMinutes);
        return new LoginResult(IssueToken(acc, expires, role == "admin" ? null : role), role, acc.Username, expires.ToString("yyyy-MM-ddTHH:mm:ssZ"));
    }

    public async Task<List<AccountDto>> Accounts() =>
        await db.Accounts.AsNoTracking().OrderBy(a => a.Id)
                .Select(a => new AccountDto(a.Id, a.Username, a.Role, a.Active == 1, a.CreatedAt ?? "", a.LastLoginAt)).ToListAsync();

    public async Task<string> SetActive(int id, bool active, int byAccountId)
    {
        if (id == byAccountId && !active) return "You cannot disable your own account.";
        int n = await db.Accounts.Where(a => a.Id == id).ExecuteUpdateAsync(u => u.SetProperty(a => a.Active, active ? 1 : 0));
        return n == 1 ? "" : "No such account.";
    }

    private string IssueToken(AccountRow acc, DateTime expiresUtc, string? actAs = null)
    {
        var o = jwt.Value;
        return new JsonWebTokenHandler().CreateToken(new SecurityTokenDescriptor
        {
            Issuer = o.Issuer,
            Audience = o.Audience,
            Expires = expiresUtc,
            Subject = new ClaimsIdentity([
                new Claim("sub", acc.Id.ToString()),
                new Claim("name", acc.Username),
                new Claim("role", acc.Role),
                new Claim("active", acc.Active == 1 ? "true" : "false"),
                .. (actAs is null ? Array.Empty<Claim>() : [new Claim("act_as", actAs)]),
            ]),
            SigningCredentials = new SigningCredentials(SigningKey(o), SecurityAlgorithms.HmacSha256),
        });
    }

    public static SymmetricSecurityKey SigningKey(JwtOptions o) => new(Encoding.UTF8.GetBytes(o.Secret));

    public static TokenValidationParameters ValidationParameters(JwtOptions o) => new()
    {
        ValidIssuer = o.Issuer,
        ValidAudience = o.Audience,
        IssuerSigningKey = SigningKey(o),
        ValidAlgorithms = [SecurityAlgorithms.HmacSha256],
        ClockSkew = TimeSpan.FromSeconds(30),
        NameClaimType = "name",
        RoleClaimType = "role",
    };
}
