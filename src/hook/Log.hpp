#pragma once
#include <filesystem>
#include <string>

// Starts the log file, replacing the last session's.
void openLog( const std::filesystem::path& path );

// Writes one line with the time since the log opened, from any thread.
void logLine( const std::string& line );
