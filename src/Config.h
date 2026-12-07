#pragma once
#include <string>
#include <utility>
#include <vector>

// Persists the configured DB path to config.ini next to the exe. Declared here
// so both main.cpp (reads it at startup) and the Settings UI (writes it when
// the user picks a new location) share one implementation.
void WriteConfiguredDbPath(const std::string& path);
// Settings: switch between the full database and the empty one (empty.db, same schema) -- writes config.ini and starts the app again;
// the caller then closes this instance. Returns false when the new instance could not be started.
// which: "main" (the full one), "empty" (empty.db) or "fruits" (fruits.db, the greengrocer's).
bool SwitchDatabaseAndRelaunch(const std::string& currentDbPath, const std::string& which);
// is this database file (empty.db, fruits.db) next to the program?
bool DatabaseFileExists(const std::string& name);
// Any config.ini value as stored ("" = not set), and setting several at once (the other lines are kept; "" removes a key).
std::string ReadConfigSetting(const std::string& key);
void WriteConfigSettings(const std::vector<std::pair<std::string, std::string>>& values);
// The folder of the program (ends with a slash; "" if unknown).
std::string AppFolder();
// Starts this program again (the caller then closes this instance). false = it could not be started.
bool RelaunchApp();
