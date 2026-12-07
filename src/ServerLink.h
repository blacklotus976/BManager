#pragma once
#include <memory>
#include <string>
class DataConn;
class HttpConn;

// The .NET server (backend/BManager.Api) as a child of this app. Settings -> "Σύνδεση δεδομένων" switches between the
// database file (SqliteConn, the default) and the server; switching to the server starts it on the app's own database
// file (when it is on this PC and not running yet) and switching back stops it. It also stops when the app closes,
// however the app ends (a kill-on-close job).
//
// config.ini: server_host (127.0.0.1), server_port (5080), server_dll (BManager.Api.dll; relative = from the exe's
// folder; empty = the developer build next to build\Release).
namespace serverlink {

struct Settings { std::string host = "127.0.0.1"; int port = 5080; std::string dll; };
Settings Load();

// Starts the server when needed and waits until it answers (up to ~20 s). Safe on a worker thread: it touches only
// its own HttpConn and the server process. nullptr + why when there is no server to talk to.
std::unique_ptr<HttpConn> Connect(const Settings& s, const std::string& dbPath, std::string& why);

// Stops the server this app started (nothing when it was started by someone else).
void Stop();
bool Running();          // a server started by this app is alive

}  // namespace serverlink
