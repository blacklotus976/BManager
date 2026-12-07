using BManager.Api.Contracts;
using BManager.Api.Services;
using Microsoft.AspNetCore.Mvc;

namespace BManager.Api.Controllers;

// Who lives where: apartment history (residencies) and residents (Ένοικοι). One endpoint per DataConn method
// (src/DataConn.h, "Apartment history" and "Ένοικοι").
[ApiController]
[Route("api")]
public sealed class ResidentsController(ResidentsService residents) : ControllerBase
{
    [HttpGet("apartments/{id:int}/residencies")]
    public Task<List<ResidencyDto>> ApartmentResidencies(int id) => residents.GetResidencies(id);

    [HttpGet("users/{id:int}/residencies")]
    public Task<List<ResidencyDto>> UserResidencies(int id) => residents.GetUserResidencies(id);

    [HttpPut("users/{id:int}/residencies")]
    public async Task<IActionResult> SetHistory(int id, List<ResidencyDto> history) => Answer(await residents.SetResidencyHistory(id, history));

    // y / m / d as numbers, like getApartmentOnDate(userId, y, m, d); -1 = no apartment
    [HttpGet("users/{id:int}/apartment-on")]
    public async Task<IdResult> ApartmentOn(int id, [FromQuery] int y, [FromQuery] int m, [FromQuery] int d) => new(await residents.ApartmentAt(id, y, m, d));

    [HttpGet("buildings/{id:int}/residents")]
    public Task<List<ResidentDto>> BuildingResidents(int id, [FromQuery(Name = "include_ended")] bool includeEnded = false) => residents.GetResidents(id, includeEnded);

    [HttpGet("users/{id:int}/resident-stays")]
    public Task<List<ResidentDto>> Stays(int id) => residents.GetResidentStays(id);

    [HttpGet("users/{id:int}/resident-user")]
    public async Task<IdResult> ResidentUser(int id) => new(await residents.ResidentUserFor(id));

    [HttpGet("residents/{id:int}")]
    public async Task<ActionResult<ResidentDto>> Get(int id)
    {
        var r = await residents.GetResidentById(id);
        return r.Id < 0 ? NotFound(new ErrorResult("Ο ένοικος δεν βρέθηκε.")) : r;
    }

    [HttpPost("residents")]
    public async Task<IActionResult> Add(ResidentDto r, [FromQuery(Name = "reuse_of")] int reuseOf = -1)
    {
        int id = await residents.AddResident(r, reuseOf);
        return id > 0 ? Ok(new IdResult(id)) : BadRequest(new ErrorResult(residents.Error));
    }

    [HttpPost("residents/{id:int}/end")]
    public async Task<IActionResult> End(int id, EndStayBody body) => Answer(await residents.EndResident(id, body.EndDate));

    [HttpPut("residents/{id:int}")]
    public async Task<IActionResult> Edit(int id, ResidentEditBody b) => Answer(await residents.EditResident(id, b.FullName, b.Phone, b.Email, b.Note));

    private IActionResult Answer(bool ok) => ok ? Ok(new DoneResult(true)) : BadRequest(new ErrorResult(residents.Error));
}
