#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

// Virtuos Big File (FFX_Data.vbf), read only.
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
  size_t block_table_offset;

  explicit vbf_header_t( std::vector<char> header_bytes );

  uint32_t storedBlockSize( uint64_t block ) const;
};

namespace vbf
{
  // Writes every archived file whose name is wanted under out_root.
  size_t extract( const std::string& vbf_path, const std::function<bool( const std::string& )>& wanted,
                  const std::string& out_root );
  std::string normalizePath( const std::string& path );
}
