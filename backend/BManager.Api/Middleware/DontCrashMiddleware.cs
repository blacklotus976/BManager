using System.Diagnostics;
using BManager.Api.Contracts;

namespace BManager.Api.Middleware;

// First in the pipeline: times every request and turns any exception nobody handled into a clean 500 with a trace
// id. The details (stack trace, SQL) go to the server log only, never to the caller.
public sealed class DontCrashMiddleware(RequestDelegate next, ILogger<DontCrashMiddleware> log)
{
    public async Task InvokeAsync(HttpContext ctx)
    {
        var sw = Stopwatch.StartNew();
        try
        {
            await next(ctx);
            log.LogInformation("{Method} {Path} -> {Status} in {Ms} ms", ctx.Request.Method, ctx.Request.Path, ctx.Response.StatusCode, sw.ElapsedMilliseconds);
        }
        catch (Exception ex)
        {
            log.LogError(ex, "{Method} {Path} failed after {Ms} ms (trace {Trace})", ctx.Request.Method, ctx.Request.Path, sw.ElapsedMilliseconds, ctx.TraceIdentifier);
            if (ctx.Response.HasStarted) throw;
            ctx.Response.Clear();
            ctx.Response.StatusCode = ex is NotSupportedException ? StatusCodes.Status501NotImplemented : StatusCodes.Status500InternalServerError;
            var msg = ex is NotSupportedException ? ex.Message : "Something went wrong on the server.";
            await ctx.Response.WriteAsJsonAsync(new ErrorResult($"{msg} (trace {ctx.TraceIdentifier})"));
        }
    }
}
