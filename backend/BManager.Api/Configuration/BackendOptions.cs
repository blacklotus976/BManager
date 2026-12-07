namespace BManager.Api.Configuration;

// Everything the backend reads from configuration. Non-secret values sit in appsettings.json; the secret ones
// (Jwt:Secret, Bootstrap:AdminPassword) come from user-secrets on a developer PC or environment variables on a
// server (BMANAGER_Jwt__Secret=...), never from a file in git.
public sealed class BackendOptions
{
    public string DbPath { get; set; } = "";              // the SQLite file the C++ app created (its schema owner)
    public string TimeZone { get; set; } = "Europe/Athens"; // what "today" and 'localtime' mean, wherever the server runs
}

public sealed class JwtOptions
{
    public string Issuer { get; set; } = "bmanager-api";
    public string Audience { get; set; } = "bmanager-clients";
    public string Secret { get; set; } = "";               // HMAC-SHA256 key, at least 32 bytes
    public int ExpiryMinutes { get; set; } = 480;
}

public sealed class BootstrapOptions
{
    // When the accounts table is empty and this is set, an "admin" account is created with it (hashed) on start-up.
    // Set it once, start, log in, then remove it.
    public string AdminPassword { get; set; } = "";
}
