using BManager.Api.Contracts;
using BManager.Api.Services;
using Microsoft.AspNetCore.Mvc;

namespace BManager.Api.Controllers;

// The books: charge lines ("payments" in the app), money, allocations, receipts for money. One endpoint per DataConn
// method (src/DataConn.h, "Payments" and "Bills (charges) and money").
[ApiController]
[Route("api")]
public sealed class MoneyController(MoneyService money) : ControllerBase
{
    // --- charge lines ---
    [HttpGet("charges/{id:int}")]
    public async Task<ActionResult<PaymentDto>> Get(int id)
    {
        var p = await money.GetPaymentById(id);
        return p.Id < 0 ? NotFound(new ErrorResult("Η χρέωση δεν βρέθηκε.")) : p;
    }

    [HttpGet("charges")]
    public Task<List<PaymentDto>> All() => money.GetAllPayments();

    [HttpGet("charges/future")]
    public Task<List<PaymentDto>> Future() => money.GetFuturePayments();

    [HttpGet("charges/recent")]
    public Task<List<PaymentDto>> Recent([FromQuery] int limit = 50) => money.GetRecentPayments(limit);

    [HttpPost("charges/search")]
    public Task<List<PaymentDto>> Search(PaymentSearchBody q) => money.AdvancedSearchPayments(q);

    [HttpGet("services/{id:int}/charges")]
    public Task<List<PaymentDto>> OfService(int id) => money.GetPaymentsForService(id);

    [HttpGet("users/{id:int}/charges")]
    public Task<List<PaymentDto>> OfUser(int id) => money.GetPaymentsForUser(id);

    [HttpGet("users/{id:int}/open-charges")]
    public Task<List<PaymentDto>> Open(int id) => money.GetOpenCharges(id);

    [HttpGet("apartments/{id:int}/charges")]
    public Task<List<PaymentDto>> OfApartment(int id) => money.GetPaymentsForApartment(id);

    [HttpPost("charges")]
    public async Task<IActionResult> Add(PaymentDto p) => Answer(await money.AddPayment(p));

    // the batch id (0 = one line, so no batch)
    [HttpPost("charges/batch")]
    public async Task<IActionResult> AddBatch(PaymentBatchBody body)
    {
        int id = await money.AddPaymentBatch(body.Payments ?? [], body.Label ?? "");
        return id >= 0 ? Ok(new IdResult(id)) : BadRequest(new ErrorResult(money.Error));
    }

    [HttpPut("charges/{id:int}")]
    public async Task<IActionResult> Edit(int id, PaymentDto p) => Answer(await money.EditPayment(id, p));

    [HttpDelete("charges/{id:int}")]
    public async Task<IActionResult> Remove(int id) => Answer(await money.RemovePayment(id));

    [HttpPost("charges/{id:int}/pay-out")]
    public async Task<IActionResult> PayOut(int id, PayOutBody body) => Answer(await money.PayOutCharge(id, body.Amount, body.PayDate ?? ""));

    // --- money ---
    [HttpPost("money")]
    public async Task<IActionResult> Record(RecordMoneyBody body)
    {
        int id = await money.RecordPayment(body.Money ?? new MoneyDto(), body.Allocations ?? [], body.Receipt);
        return id > 0 ? Ok(new IdResult(id)) : BadRequest(new ErrorResult(money.Error));
    }

    [HttpGet("users/{id:int}/money")]
    public Task<List<MoneyDto>> MoneyOfUser(int id) => money.GetMoneyForUser(id);

    [HttpGet("money/recent")]
    public Task<List<MoneyDto>> RecentMoney([FromQuery] int limit = 50) => money.GetRecentMoney(limit);

    [HttpGet("charges/{id:int}/money")]
    public Task<List<MoneyDto>> MoneyOfCharge(int id) => money.GetMoneyForCharge(id);

    [HttpGet("money/{id:int}/allocations")]
    public Task<List<AllocationDto>> Allocations(int id) => money.GetAllocationsForMoney(id);

    [HttpGet("users/{id:int}/credit")]
    public async Task<ValueResult> Credit(int id) => new(await money.GetClientCredit(id));

    [HttpPost("money/receipt")]
    public async Task<IActionResult> ReceiptForMoney(ReceiptForMoneyBody body)
    {
        int id = await money.IssueReceiptForMoney(body.Receipt ?? new ReceiptDto(), body.MoneyIds ?? []);
        return id > 0 ? Ok(new IdResult(id)) : BadRequest(new ErrorResult(money.Error));
    }

    private IActionResult Answer(bool ok) => ok ? Ok(new DoneResult(true)) : BadRequest(new ErrorResult(money.Error));
}
