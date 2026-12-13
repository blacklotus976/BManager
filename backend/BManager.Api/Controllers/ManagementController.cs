using BManager.Api.Contracts;
using BManager.Api.Services;
using Microsoft.AspNetCore.Mvc;

namespace BManager.Api.Controllers;

// Διαχείριση: the buildings we manage and their monthly expenses. One endpoint per DataConn method
// (src/DataConn.h: pageManagedBuildings / countManagedBuildings and the "Μηνιαία έξοδα" calls).
[ApiController]
[Route("api")]
public sealed class ManagementController(MonthlyService monthly) : ControllerBase
{
    [HttpPost("managed/page")]
    public Task<List<ManagedRowDto>> Page(ManagedPageBody body) => monthly.PageManagedBuildings(body.Text ?? "", body.Sort ?? [], body.Offset, body.Limit);

    [HttpGet("managed/count")]
    public async Task<ValueResult> Count([FromQuery] string? text) => new(await monthly.CountManagedBuildings(text ?? ""));

    [HttpGet("buildings/{id:int}/client")]
    public async Task<IdResult> Client(int id) => new(await monthly.BuildingClientId(id));

    [HttpGet("buildings/{id:int}/monthly-bills")]
    public Task<List<MonthlyBillDto>> Bills(int id, [FromQuery] string? ym, [FromQuery] bool open_only = false) => monthly.GetMonthlyBills(id, ym ?? "", open_only);

    [HttpPost("buildings/{id:int}/monthly-bills")]
    public async Task<IActionResult> Add(int id, MonthlyBillBody body)
    {
        int bid = await monthly.AddMonthlyBill(id, body.Ym ?? "", body.Note ?? "", body.Reasons ?? [], body.Shares ?? []);
        return bid > 0 ? Ok(new IdResult(bid)) : BadRequest(new ErrorResult(monthly.Error));
    }

    [HttpGet("buildings/{id:int}/last-fee")]
    public async Task<ValueResult> LastFee(int id) => new(await monthly.LastBillFee(id));

    [HttpGet("monthly-bills/{id:int}/reasons")]
    public Task<List<BillReasonDto>> Reasons(int id) => monthly.GetBillReasons(id);

    [HttpGet("monthly-bills/{id:int}/shares")]
    public Task<List<BillShareDto>> Shares(int id) => monthly.GetBillShares(id);

    [HttpPut("monthly-bills/{id:int}")]
    public async Task<IActionResult> Edit(int id, MonthlyBillBody body)
    {
        var (ok, back) = await monthly.EditMonthlyBill(id, body.Note ?? "", body.Reasons ?? [], body.Shares ?? []);
        return ok ? Ok(new EditBillResult(true, back)) : BadRequest(new ErrorResult(monthly.Error));
    }

    [HttpPost("monthly-bills/{id:int}/resolve")]
    public async Task<IActionResult> Resolve(int id, ResolveBillBody body) =>
        await monthly.ResolveMonthlyBill(id, body.Date ?? "") ? Ok(new DoneResult(true)) : BadRequest(new ErrorResult(monthly.Error));

    [HttpDelete("monthly-bills/{id:int}")]
    public async Task<IActionResult> Cancel(int id) =>
        await monthly.CancelMonthlyBill(id) ? Ok(new DoneResult(true)) : BadRequest(new ErrorResult(monthly.Error));
}
