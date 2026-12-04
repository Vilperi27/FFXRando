#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// Virtuos Big File (FFX_Data.vbf): reading, and patching in place by appending replaced files.
// Layout follows topher-au/VBFTool, checked against the Steam release of FFX/X-2 HD.

struct vbf_entry_t
{
  uint32_t block_list_start;
  uint32_t unknown;
  uint64_t original_size;
  uint64_t data_offset;
  uint64_t name_offset;
};

struct vbf_header_t
{
  std::vector<char> bytes;
  std::vector<vbf_entry_t> entries;
  std::unordered_map<std::string, size_t> index_by_name;
  size_t entries_offset;
  size_t block_table_offset;

  explicit vbf_header_t( std::vector<char> header_bytes );

  size_t indexOf( const std::string& name ) const;
  uint32_t storedBlockSize( uint64_t block ) const;
  void setStoredBlockSize( uint64_t block, uint16_t value );
  void writeEntry( size_t index, const vbf_entry_t& entry );
};

using vbf_file_list_t = std::vector<std::pair<std::string, std::vector<char>>>;

namespace vbf
{
  std::string backupPath( const std::string& vbf_path );
  // Header of the unmodified archive: from FFXRando's backup if it patched the file, else from the file.
  vbf_header_t readOriginalHeader( const std::string& vbf_path );
  // Writes every archived file whose name starts with one of the prefixes under out_root.
  size_t extract( const std::string& vbf_path, const std::vector<std::string>& prefixes, const std::string& out_root );
  // Restores the original, then appends the given files and points their entries at the new data.
  void install( const std::string& vbf_path, const vbf_file_list_t& files );
  // Undoes install(). Returns false when FFXRando never patched this file.
  bool restore( const std::string& vbf_path );
  std::string normalizePath( const std::string& path );
}
