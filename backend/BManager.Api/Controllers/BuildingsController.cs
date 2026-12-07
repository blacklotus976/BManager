using BManager.Api.Contracts;
using BManager.Api.Services;
using Microsoft.AspNetCore.Mvc;

namespace BManager.Api.Controllers;

// Buildings and apartments. One endpoint per DataConn method (src/DataConn.h, "Buildings & apartments").
[ApiController]
[Route("api")]
public sealed class BuildingsController(BuildingsService buildings) : ControllerBase
{
    [HttpGet("buildings")]
    public async Task<List<BuildingDto>> List() => await buildings.GetBuildings();

    [HttpGet("buildings/{id:int}")]
    public async Task<ActionResult<BuildingDto>> Get(int id)
    {
        var b = await buildings.GetBuildingById(id);
        return b.Id < 0 ? NotFound(new ErrorResult("Η πολυκατοικία δεν υπάρχει.")) : b;
    }

    [HttpPost("buildings")]
    public async Task<IActionResult> Add(BuildingDto b) => NewId(await buildings.AddBuilding(b));

    [HttpPut("buildings/{id:int}")]
    public async Task<IActionResult> Edit(int id, BuildingDto b) => Answer(await buildings.EditBuilding(id, b));

    [HttpDelete("buildings/{id:int}")]
    public async Task<IActionResult> Remove(int id) => Answer(await buildings.RemoveBuilding(id));

    [HttpGet("buildings/{id:int}/apartments")]
    public async Task<List<ApartmentDto>> Apartments(int id) => await buildings.GetApartmentsForBuilding(id);

    [HttpPost("buildings/{id:int}/apartments")]
    public async Task<IActionResult> AddApartment(int id, LabelBody body) => NewId(await buildings.AddApartment(id, body.Label));

    [HttpPut("apartments/{id:int}")]
    public async Task<IActionResult> EditApartment(int id, LabelBody body) => Answer(await buildings.EditApartment(id, body.Label));

    [HttpDelete("apartments/{id:int}")]
    public async Task<IActionResult> RemoveApartment(int id) => Answer(await buildings.RemoveApartment(id));

    private IActionResult Answer(bool ok) => ok ? Ok(new DoneResult(true)) : BadRequest(new ErrorResult(buildings.Error));
    private IActionResult NewId(int id) => id > 0 ? Ok(new IdResult(id)) : BadRequest(new ErrorResult(buildings.Error));
}
