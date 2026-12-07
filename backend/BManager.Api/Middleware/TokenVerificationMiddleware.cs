using System.Security.Claims;
using BManager.Api.Configuration;
using BManager.Api.Contracts;
using BManager.Api.Data;
using BManager.Api.Services;
using Microsoft.AspNetCore.Authorization;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.Options;
using Microsoft.IdentityModel.JsonWebTokens;

namespace BManager.Api.Middleware;

// Puts a role limit on a controller or one endpoint: [RequireRole("admin")]. No attribute = any logged-in account.
[AttributeUsage(AttributeTargets.Class | AttributeTargets.Method, AllowMultiple = false)]
public sealed class RequireRoleAttribute(params string[] roles) : Attribute
{
    public string[] Roles { get; } = roles;
}

// Every request needs "Authorization: Bearer <token>", except endpoints marked [AllowAnonymous] (login, health).
// The token must be signed by us, not expired, and its account must still exist and be active (checked in the
// database each time, so disabling a worker locks him out at once). Then the endpoint's [RequireRole] is checked.
// Runs after routing, so it knows which endpoint was hit and reads its attributes: no path-prefix lists to keep up.
public sealed class TokenVerificationMiddleware(RequestDelegate next, IOptions<JwtOptions> jwt)
{
    public async Task InvokeAsync(HttpContext ctx, BManagerDb db, AuditScope audit)
    {
        var endpoint = ctx.GetEndpoint();
        if (endpoint is null || endpoint.Metadata.GetMetadata<IAllowAnonymous>() is not null) { await next(ctx); return; }

        var header = ctx.Request.Headers.Authorization.ToString();
        if (!header.StartsWith("Bearer ", StringComparison.OrdinalIgnoreCase)) { await Deny(ctx, 401, "Log in first (missing token)."); return; }

        var result = await new JsonWebTokenHandler().ValidateTokenAsync(header["Bearer ".Length..].Trim(), AuthService.ValidationParameters(jwt.Value));
        if (!result.IsValid) { await Deny(ctx, 401, "The token is not valid or has expired. Log in again."); return; }

        var identity = result.ClaimsIdentity;
        if (!int.TryParse(identity.FindFirst("sub")?.Value, out var accountId)) { await Deny(ctx, 401, "The token has no account."); return; }
        var acc = await db.Accounts.AsNoTracking().FirstOrDefaultAsync(a => a.Id == accountId);
        if (acc is null || acc.Active != 1) { await Deny(ctx, 401, "This account is disabled."); return; }

        // the role is taken from the database, not trusted from the token, so a role change applies at once. The one
        // exception is the demo switch: an admin's token may say "act as worker/client", and then that role applies.
        var role = acc.Role;
        var actAs = identity.FindFirst("act_as")?.Value;
        if (actAs is not null && acc.Role == "admin" && AuthService.Roles.Contains(actAs)) role = actAs;
        var need = endpoint.Metadata.GetMetadata<RequireRoleAttribute>();
        if (need is not null && !need.Roles.Contains(role)) { await Deny(ctx, 403, "Your role cannot do this."); return; }

        ctx.User = new ClaimsPrincipal(new ClaimsIdentity(
            [new Claim("sub", acc.Id.ToString()), new Claim("name", acc.Username), new Claim("role", role), new Claim("real_role", acc.Role)], "jwt", "name", "role"));
        audit.Actor = acc.Username + "@api" + (role != acc.Role ? " as " + role : "");    // what the audit log records as "who"
        audit.Reason = Uri.UnescapeDataString(ctx.Request.Headers["X-Audit-Reason"].ToString());   // and "why", when the app gives one
        await next(ctx);
    }

    private static async Task Deny(HttpContext ctx, int status, string why)
    {
        ctx.Response.StatusCode = status;
        await ctx.Response.WriteAsJsonAsync(new ErrorResult(why));
    }
}
