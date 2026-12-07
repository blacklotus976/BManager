using BManager.Api.Contracts;
using BManager.Api.Services;
using Microsoft.AspNetCore.Mvc;

namespace BManager.Api.Controllers;

// Clients. One endpoint per DataConn method (src/DataConn.h, "Users"); the service holds the rules.
// A refused change answers 400 with { error }, like the C++ app's lastError.
[ApiController]
[Route("api/users")]
public sealed class UsersController(UsersService users) : ControllerBase
{
    [HttpGet("search")]
    public async Task<List<UserDto>> Search([FromQuery] string q = "", [FromQuery] int offset = 0, [FromQuery] int limit = 50) =>
        await users.SearchUsers(q, offset, limit);

    [HttpPost("advanced-search")]
    public async Task<List<UserDto>> AdvancedSearch(AdvancedUserSearch body) => await users.AdvancedSearchUsers(body.Criteria, body.IdQuery);

    [HttpGet("{id:int}")]
    public async Task<ActionResult<UserDto>> Get(int id)
    {
        var u = await users.GetUserById(id);
        return u.Id < 0 ? NotFound(new ErrorResult("Ο πελάτης δεν υπάρχει.")) : u;
    }

    [HttpGet("{id:int}/deleted-at")]
    public async Task<TextResult> DeletedAt(int id) => new(await users.UserDeletedAt(id));

    [HttpPost]
    public async Task<IActionResult> Add(UserDto u) => Answer(await users.AddUser(u));

    [HttpPut("{id:int}")]
    public async Task<IActionResult> Edit(int id, UserDto u) => Answer(await users.EditUser(id, u));

    [HttpDelete("{id:int}")]
    public async Task<IActionResult> Remove(int id) => Answer(await users.RemoveUser(id));

    private IActionResult Answer(bool ok) => ok ? Ok(new DoneResult(true)) : BadRequest(new ErrorResult(users.Error));
}
