using System.Security.Cryptography;
using System.Text.Json;
using BManager.Api.Configuration;
using BManager.Api.Data;
using BManager.Api.Middleware;
using BManager.Api.Services;
using Microsoft.Data.Sqlite;
using Microsoft.EntityFrameworkCore;

var builder = WebApplication.CreateBuilder(args);
builder.Configuration.AddEnvironmentVariables("BMANAGER_");   // BMANAGER_Jwt__Secret, BMANAGER_Backend__DbPath, ...

builder.Services.Configure<BackendOptions>(builder.Configuration.GetSection("Backend"));
builder.Services.Configure<JwtOptions>(builder.Configuration.GetSection("Jwt"));
builder.Services.Configure<BootstrapOptions>(builder.Configuration.GetSection("Bootstrap"));

var dbPath = builder.Configuration["Backend:DbPath"];
if (string.IsNullOrWhiteSpace(dbPath) || !File.Exists(dbPath))
    throw new InvalidOperationException($"Backend:DbPath must point at the C++ app's database file (got '{dbPath}').");

// The signing key never lives in a file in git. On a developer PC without one, a random key is made for this run
// (every token dies when the server restarts).
var secret = builder.Configuration["Jwt:Secret"];
if (string.IsNullOrEmpty(secret) || secret.Length < 32)
{
    if (!builder.Environment.IsDevelopment()) throw new InvalidOperationException("Jwt:Secret (32+ characters) is required outside Development.");
    builder.Services.PostConfigure<JwtOptions>(o => o.Secret = Convert.ToBase64String(RandomNumberGenerator.GetBytes(48)));
}

// Same connection as the C++ app (SqliteConn's constructor): every REFERENCES enforced, its own SQL functions on
// every connection.
var connectionString = new SqliteConnectionStringBuilder { DataSource = dbPath, ForeignKeys = true, Mode = SqliteOpenMode.ReadWrite }.ToString();
builder.Services.AddScoped<AuditScope>();
builder.Services.AddDbContext<BManagerDb>((sp, o) => o.UseSqlite(connectionString).AddInterceptors(new SqlFunctionsInterceptor(sp.GetRequiredService<AuditScope>())));
builder.Services.AddScoped<Tx>();
builder.Services.AddSingleton<Clock>();
builder.Services.AddScoped<AuthService>();
builder.Services.AddScoped<UsersService>();
builder.Services.AddScoped<BuildingsService>();
builder.Services.AddScoped<ResidentsService>();
builder.Services.AddScoped<ServicesService>();
builder.Services.AddScoped<ReceiptsService>();
builder.Services.AddScoped<MoneyService>();
builder.Services.AddScoped<MonthlyService>();

builder.Services.AddControllers().AddJsonOptions(o =>
{
    o.JsonSerializerOptions.PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower;
    o.JsonSerializerOptions.DictionaryKeyPolicy = JsonNamingPolicy.SnakeCaseLower;
});
builder.Services.ConfigureHttpJsonOptions(o => o.SerializerOptions.PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower);
builder.Services.AddEndpointsApiExplorer();
builder.Services.AddSwaggerGen();

var app = builder.Build();

using (var scope = app.Services.CreateScope())
{
    var db = scope.ServiceProvider.GetRequiredService<BManagerDb>();
    await AuthService.EnsureAccountsTable(db);
    var boot = builder.Configuration["Bootstrap:AdminPassword"];
    if (!string.IsNullOrEmpty(boot) && !await db.Accounts.AnyAsync())
    {
        var (id, error) = await scope.ServiceProvider.GetRequiredService<AuthService>().CreateAccount("admin", boot, "admin");
        app.Logger.LogWarning(id > 0 ? "Created the first account 'admin'. Remove Bootstrap:AdminPassword now." : "Could not create the first admin: {Error}", error);
    }
}

app.UseMiddleware<DontCrashMiddleware>();
if (app.Environment.IsDevelopment())
{
    app.UseSwagger();
    app.UseSwaggerUI();
}
app.UseRouting();
app.UseMiddleware<TokenVerificationMiddleware>();
app.MapControllers();

app.Run();
