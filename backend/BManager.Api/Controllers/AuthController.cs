using BManager.Api.Contracts;
using BManager.Api.Middleware;
using BManager.Api.Services;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;

namespace BManager.Api.Controllers;

[ApiController]
[Route("api/auth")]
public sealed class AuthController(AuthService auth) : ControllerBase
{
    // One answer for a wrong name, a wrong password and a disabled account, so nobody can probe which names exist.
    [AllowAnonymous]
    [HttpPost("login")]
    public async Task<IActionResult> Login(LoginBody body)
    {
        var r = await auth.Login(body.Username ?? "", body.Password ?? "");
        return r is null ? Unauthorized(new ErrorResult("Wrong username or password.")) : Ok(r);
    }

    [RequireRole("admin")]
    [HttpPost("accounts")]
    public async Task<IActionResult> CreateAccount(NewAccountBody body)
    {
        var (id, error) = await auth.CreateAccount(body.Username ?? "", body.Password ?? "", body.Role ?? "");
        return id > 0 ? Ok(new IdResult(id)) : BadRequest(new ErrorResult(error));
    }

    [RequireRole("admin")]
    [HttpGet("accounts")]
    public Task<List<AccountDto>> Accounts() => auth.Accounts();

    // Disabling locks the account out at once (the middleware reads "active" on every request).
    [RequireRole("admin")]
    [HttpPut("accounts/{id:int}/active")]
    public async Task<IActionResult> SetActive(int id, ActiveBody body)
    {
        var error = await auth.SetActive(id, body.Active, AccountId());
        return error == "" ? Ok(new DoneResult(true)) : BadRequest(new ErrorResult(error));
    }

    // Demo role switch (no [RequireRole]: an admin acting as a worker must be able to switch back). The service
    // checks the account's real role in the database.
    [HttpPost("act-as")]
    public async Task<IActionResult> ActAs(ActAsBody body)
    {
        var r = await auth.ActAs(AccountId(), body.Role ?? "");
        return r is null ? StatusCode(403, new ErrorResult("Only an admin account can switch roles.")) : Ok(r);
    }

    // First start: no account exists yet. Only then, and only from this PC, the first admin can be made here.
    [AllowAnonymous]
    [HttpGet("setup")]
    public async Task<object> SetupNeeded() => new { needed = !await auth.AnyAccount() };

    [AllowAnonymous]
    [HttpPost("setup")]
    public async Task<IActionResult> Setup(SetupBody body)
    {
        var ip = HttpContext.Connection.RemoteIpAddress;
        if (ip is null || !System.Net.IPAddress.IsLoopback(ip)) return StatusCode(403, new ErrorResult("The first admin can only be made on the server's own PC."));
        if (await auth.AnyAccount()) return StatusCode(409, new ErrorResult("Accounts exist already: log in."));
        var (id, error) = await auth.CreateAccount(body.Username ?? "", body.Password ?? "", "admin");
        return id > 0 ? Ok(new IdResult(id)) : BadRequest(new ErrorResult(error));
    }

    // Who the token belongs to (the C++ app shows it and hides what the role cannot use).
    [HttpGet("me")]
    public object Me() => new { username = User.FindFirst("name")?.Value, role = User.FindFirst("role")?.Value, real_role = User.FindFirst("real_role")?.Value };

    private int AccountId() => int.TryParse(User.FindFirst("sub")?.Value, out var id) ? id : -1;
}

[ApiController]
public sealed class HealthController : ControllerBase
{
    [AllowAnonymous]
    [HttpGet("health")]
    public object Health() => new { ok = true };
}
