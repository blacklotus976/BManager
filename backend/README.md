# BManager backend (.NET 9, EF Core, SQLite)

The office app's data behind an HTTP API, so the C++ app (and later the client website) talk to one server
instead of opening the database file. Ported so far (82 of 298 DataConn methods), each proven by the parity test:

- **Users** (clients): search, advanced search, add, edit, remove, get
- **Buildings & apartments**
- **Apartment history** (residencies, apartment on a date) and **Ένοικοι** (residents: add, end, edit, lists)
- **Services** (the catalog, a client's services, a service's roster) and **Πακέτα** (packages and their components)
- **Payments and money**: charge lines (add, batch, edit, remove, pay out a cost, lists, advanced search), money with
  its allocations, a client's credit, and the **receipts that issue themselves** when a charge is paid in full (numbering
  per series, RF code, how it was paid, one receipt per installment plan). `Tx` issues them before the operation commits,
  exactly where `SqliteConn::release` does.

The payment and money lists use the C++ app's own column list as one fixed SQL text through EF's raw query with
parameters, so values come back formatted exactly as SQLite formats them (e.g. the advanced search compares
`CAST(amount_due AS TEXT)`). Writes go through EF entities.

- **Διαχείριση: managed buildings and monthly expenses** (`MonthlyService`): the managed buildings list (initial and current
  fund, our fee from the latest month), a month's expenses (add with the forced fee line, one active month per building,
  the whole building as one, lines, shares), the correction of an active month (money moved to other shares or given back),
  paying it (what was not collected comes out of the Αποθεματικό) and cancelling a mistake. Its SQL is the C++ text with
  parameters, so the statements and the audit log are the same.

Not yet: `residentFundMoves` (it comes with the building fund, Ταμείο πολυκατοικίας), and everything else. In the app those go straight to the database file (the `HttpConn` fallback).

## Using it from the app

The app always opens the database file itself (`SqliteConn`), and that is the **default**. Ρυθμίσεις -> **Σύνδεση
δεδομένων** switches at once, without a restart:

- «Μέσω server (.NET)»: the app starts the server on its own database file (on this PC: `server_host` 127.0.0.1), shows
  «Ο server ξεκινά...» and then a login; nothing is shown before the login. Calls the server does not have yet still go to
  the file (the `HttpConn` fallback), with the logged-in name as "who".
- «Απευθείας στη βάση (C++)»: the server is stopped and the app works on the file as before.
- The choice is remembered in `config.ini` (`data_mode=direct|server`); the server also stops when the app closes, however
  it closes (a kill-on-close job). If it cannot start, the app stays on the file and Settings says why.
- «Ρυθμίσεις server»: `server_host`, `server_port` (5080), `server_dll` (empty = the developer build in
  `backend/BManager.Api/bin/Release/net9.0`, which is `dotnet build -c Release` of this solution). Its log:
  `logs/server.log` next to the database.

Accounts and roles:
- First start (no account yet): the app asks for the first admin's name and password (`/api/auth/setup`: only when there are
  no accounts, and only from the server's own PC).
- Ρυθμίσεις shows who is logged in and the role; an admin sees **Λογαριασμοί** (make admin / worker / client accounts,
  disable one) and the **demo role switch** (admin / worker / client: a token that acts as that role; the server allows it
  only to an account that really is admin, and the audit log records e.g. `admin@api as worker`).
- The screens do not change by role yet (the role matrix is still to be decided). The server already checks the role:
  only an admin lists or makes accounts.

## Run it

```powershell
cd backend
dotnet user-secrets --project BManager.Api set "Jwt:Secret" "<48+ random characters>"
dotnet user-secrets --project BManager.Api set "Bootstrap:AdminPassword" "<first admin password>"   # once; remove after the first start
$env:BMANAGER_Backend__DbPath = "C:\path\to\data.db"      # a database the C++ app made (it must be migrated by the app first)
dotnet run --project BManager.Api --urls http://127.0.0.1:5080
```

Swagger (Development only): `http://127.0.0.1:5080/swagger`. `POST /api/auth/login {"username","password"}` gives a
token; send it as `Authorization: Bearer <token>`. `GET /health` needs no token.

On a server, settings come from environment variables (`BMANAGER_Jwt__Secret`, `BMANAGER_Backend__DbPath`, ...).
Outside Development the server refuses to start without a real `Jwt:Secret`.

## Parity test (backend must answer exactly like SqliteConn)

```powershell
dotnet build backend\BManager.Backend.sln -c Release
cmake --build build --config Release --target parity_test
build\Release\parity_test.exe backend\BManager.Api\bin\Release\net9.0\BManager.Api.dll
```

It seeds a database with the C++ app, copies it, runs the same scenario through `SqliteConn` and through
`HttpConn` -> backend, and compares every answer and every row of every table (audit log included; only the
"who" differs). It also checks the login basics: a wrong password, no token, setup refused once an admin exists, the
admin's role switch (as worker: no accounts; back to admin), a worker cannot switch to admin, a disabled account is
locked out at once. The role matrix itself is not tested yet (there is none yet).

The app's side has a UI script that uses synthetic input only: the first admin, a worker account, the role switch, a
service made through the server, and the switch in Settings (database -> server with a login -> database):
`tests/ui/run_server.ps1 <PM_uitest.exe> tests/ui/scripts/08_server_login.txt <work folder> -Watch` (-Watch prints when the
server goes up and down; `-Direct` runs any script on the file instead, to compare the two modes).

## Porting the next area

1. Map the tables it touches in `Data/Entities/` (only the columns it uses).
2. Port the `SqliteConn` methods into a service, same order of statements (the audit log must match), all writes
   inside `tx.Run(...)`, `MarkChanged` for exactly the columns the C++ `UPDATE` sets.
3. A controller with one endpoint per method.
4. In `src/HttpConn.h/.cpp` write those methods, then `python tools/gen_httpconn_stubs.py` (the rest keep going to the
   database file through the fallback).
5. Add the calls to the scenario in `tests/parity_test.cpp` and run it.

## Security checklist (do not skip)

- [x] Passwords are only stored as salted PBKDF2 hashes (ASP.NET Identity `PasswordHasher`), never as text.
- [x] Login says the same thing for a wrong name, a wrong password and a disabled account.
- [x] The account's role and active state are read from the database on every request (disabling works at once).
- [ ] JWT secret, admin password and connection details: user-secrets / environment only, **never in git**.
- [ ] HTTPS in front of it before it leaves this PC (a reverse proxy or Kestrel with a real certificate).
- [ ] The role matrix: which role may call which endpoint (`[RequireRole("admin")]`), and the scores kept from workers on the server.
- [ ] Rate-limit `/api/auth/login`.
- [ ] The Raw SQL console in Ρυθμίσεις can read `app_accounts` (password hashes): hide it from workers with the role matrix.
- [x] The first-admin setup works only while no account exists and only from the server's own PC.
- [ ] Backups of the database file.
