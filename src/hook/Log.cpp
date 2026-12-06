#include "Log.hpp"
#include <chrono>
#include <fstream>
#include <mutex>

namespace
{
  std::mutex log_mutex;
  std::ofstream log_file;
  std::chrono::steady_clock::time_point log_start;
}

void openLog( const std::filesystem::path& path )
{
  std::lock_guard lock( log_mutex );
  log_file.open( path, std::ios::out | std::ios::trunc );
  log_start = std::chrono::steady_clock::now();
}

void logLine( const std::string& line )
{
  std::lock_guard lock( log_mutex );
  if (!log_file.is_open())
    return;
  auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>( std::chrono::steady_clock::now() - log_start );
  log_file << elapsed.count() << " " << line << std::endl;
}
