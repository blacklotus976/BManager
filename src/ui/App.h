#pragma once
#include <string>
class DataConn;

// Entry point for the ImGui shell. Owns the GLFW/OpenGL window and the main loop.
// conn: the database file (SqliteConn). With config.ini data_mode=server the app starts the .NET server in front of it
// and asks for a login first (Settings -> "Σύνδεση δεδομένων" switches at any time).
int RunApp(DataConn* conn, const std::string& dbPath);
