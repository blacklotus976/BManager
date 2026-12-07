using BManager.Api.Contracts;
using BManager.Api.Services;
using Microsoft.AspNetCore.Mvc;

namespace BManager.Api.Controllers;

// The services catalog and packages (Πακέτα). One endpoint per DataConn method (src/DataConn.h, "Services" and
// "Master Services").
[ApiController]
[Route("api")]
public sealed class ServicesController(ServicesService services, UsersService users) : ControllerBase
{
    [HttpGet("services/search")]
    public Task<List<ServiceDto>> Search([FromQuery] string q = "", [FromQuery] int offset = 0, [FromQuery] int limit = 50) =>
        services.SearchServices(q, offset, limit);

    [HttpPost("services/advanced-search")]
    public Task<List<ServiceDto>> AdvancedSearch(ServiceSearchBody body) => services.AdvancedSearchServices(body.Label, body.ExtraNotes, body.IdQuery);

    [HttpGet("services/{id:int}")]
    public async Task<ActionResult<ServiceDto>> Get(int id)
    {
        var s = await services.GetServiceById(id);
        return s.Id < 0 ? NotFound(new ErrorResult("Η υπηρεσία δεν υπάρχει.")) : s;
    }

    // user_id < 0 (or none): a service of nobody yet
    [HttpPost("services")]
    public async Task<IActionResult> Add(ServiceDto s, [FromQuery(Name = "user_id")] int userId = -1)
    {
        int id = await services.AddService(userId, s);
        return id >= 0 ? Ok(new IdResult(id)) : BadRequest(new ErrorResult(services.Error));
    }

    [HttpPut("services/{id:int}")]
    public async Task<IActionResult> Edit(int id, ServiceDto s) => Answer(await services.EditService(id, s));

    [HttpDelete("services/{id:int}")]
    public async Task<IActionResult> Remove(int id) => Answer(await services.RemoveService(id));

    [HttpGet("users/{id:int}/services")]
    public Task<List<ServiceDto>> OfUser(int id) => services.GetServicesForUser(id);

    [HttpGet("services/{id:int}/users")]
    public Task<List<UserDto>> Roster(int id) => users.GetUsersForService(id);

    [HttpPost("services/{id:int}/users/{userId:int}")]
    public async Task<IActionResult> AddToRoster(int id, int userId) => Answer(await services.AddServiceUser(id, userId));

    // --- packages ---
    [HttpGet("packages")]
    public Task<List<MasterServiceDto>> Packages() => services.GetMasterServices();

    [HttpGet("packages/summaries")]
    public Task<List<MasterServiceSummaryDto>> Summaries() => services.GetMasterServiceSummaries(users);

    [HttpGet("packages/{id:int}/components")]
    public Task<List<ServiceDto>> Components(int id) => services.GetMasterServiceComponents(id);

    [HttpPost("packages")]
    public async Task<IActionResult> AddPackage(LabelBody body)
    {
        int id = await services.AddMasterService(body.Label);
        return id >= 0 ? Ok(new IdResult(id)) : BadRequest(new ErrorResult(services.Error));
    }

    [HttpPut("packages/{id:int}")]
    public async Task<IActionResult> Rename(int id, LabelBody body) => Answer(await services.RenameMasterService(id, body.Label));

    [HttpDelete("packages/{id:int}")]
    public async Task<IActionResult> RemovePackage(int id) => Answer(await services.RemoveMasterService(id));

    [HttpPost("packages/{id:int}/components/{serviceId:int}")]
    public async Task<IActionResult> AddComponent(int id, int serviceId) => Answer(await services.AddMasterServiceComponent(id, serviceId));

    [HttpDelete("packages/{id:int}/components/{serviceId:int}")]
    public async Task<IActionResult> RemoveComponent(int id, int serviceId) => Answer(await services.RemoveMasterServiceComponent(id, serviceId));

    private IActionResult Answer(bool ok) => ok ? Ok(new DoneResult(true)) : BadRequest(new ErrorResult(services.Error));
}
