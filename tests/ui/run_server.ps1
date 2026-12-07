# Runs a UI script with the data going through the .NET server (Settings -> "Μέσω server"), on a fresh copy of empty.db.
#   powershell -File tests\ui\run_server.ps1 <PM_uitest.exe> <script> <work folder> [<BManager.Api.dll>]
# The app starts the server itself on the test database (port 5093) and stops it when the script ends.
param([string]$Exe, [string]$Script, [string]$Work,
      [string]$Dll = (Join-Path $PSScriptRoot "..\..\backend\BManager.Api\bin\Release\net9.0\BManager.Api.dll"),
      [switch]$Direct,     # -Direct: the same run straight on the file, to compare the two modes (login steps then fail)
      [switch]$Watch)      # -Watch: while it runs, note each time the server starts / stops answering (port 5093)
$ErrorActionPreference = "Stop"
$Script = (Resolve-Path $Script).Path; $Dll = (Resolve-Path $Dll).Path
New-Item -ItemType Directory -Force $Work | Out-Null
$Work = (Resolve-Path $Work).Path
Copy-Item $Exe (Join-Path $Work "PM_uitest.exe") -Force
Get-ChildItem $Work -Filter "test.db*" | Remove-Item -Force
foreach ($d in "backups", "logs") { if (Test-Path (Join-Path $Work $d)) { Remove-Item -Recurse -Force (Join-Path $Work $d) } }
Copy-Item (Join-Path $PSScriptRoot "..\..\release_db\empty.db") (Join-Path $Work "test.db")      # a copy: empty.db itself is never opened
$mode = if ($Direct) { "direct" } else { "server" }
Set-Content -Encoding ascii (Join-Path $Work "config.ini") "db_path=test.db`ndata_mode=$mode`nserver_host=127.0.0.1`nserver_port=5093`nserver_dll=$Dll"
$out = Join-Path $Work ("out\" + [IO.Path]::GetFileNameWithoutExtension($Script))
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
New-Item -ItemType Directory -Force $out | Out-Null
$env:BM_UI_SCRIPT = $Script; $env:BM_UI_OUT = $out; $env:BM_UI_EXPORT_DIR = $out; $env:BM_TEST_PAGE = "12"
$app = Start-Process -FilePath (Join-Path $Work "PM_uitest.exe") -WorkingDirectory $Work -PassThru
$was = $null; $t0 = Get-Date
while (-not $app.HasExited) {
    if ($Watch) {
        $up = $false
        try { $up = (Invoke-WebRequest -UseBasicParsing -TimeoutSec 1 "http://127.0.0.1:5093/health").StatusCode -eq 200 } catch {}
        if ($up -ne $was) { "server {0} at {1:N1} s" -f $(if ($up) { "UP  " } else { "DOWN" }), ((Get-Date) - $t0).TotalSeconds; $was = $up }
    }
    Start-Sleep -Milliseconds 300
}
if ($Watch) {
    Start-Sleep -Milliseconds 500
    $up = $false; try { $up = (Invoke-WebRequest -UseBasicParsing -TimeoutSec 1 "http://127.0.0.1:5093/health").StatusCode -eq 200 } catch {}
    "after the app closed: server {0}" -f $(if ($up) { "STILL UP" } else { "down" })
}
Select-String -Path (Join-Path $out "uitest.log") -Pattern "FAIL|DONE|SERVER-" | ForEach-Object { $_.Line }
