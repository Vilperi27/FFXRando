#pragma once
#include <filesystem>
#include <string>

// Starts the log file; the last session's log is kept as <name>.previous.log.
void openLog( const std::filesystem::path& path );

// Writes one line with the time since the log opened, from any thread.
void logLine( const std::string& line );
