#include "Vbf.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <wx/mstream.h>
#include <wx/zstream.h>

namespace
{
  constexpr uint64_t BLOCK_SIZE = 0x10000;
  constexpr size_t ENTRY_SIZE = 0x20;
  constexpr size_t NAME_HASH_SIZE = 16;

  template <typename T>
  T readLe( const std::vector<char>& bytes, size_t offset )
  {
    if (offset + sizeof( T ) > bytes.size())
      throw std::runtime_error( "VBF header is truncated at offset " + std::to_string( offset ) );
    T value = 0;
    for (size_t i = 0; i < sizeof( T ); i++)
      value |= static_cast< T >( static_cast< uint8_t >( bytes[ offset + i ] ) ) << ( 8 * i );
    return value;
  }

  uint64_t blockCount( uint64_t size )
  {
    return ( size + BLOCK_SIZE - 1 ) / BLOCK_SIZE;
  }

  std::ifstream openVbf( const std::string& vbf_path )
  {
    std::ifstream file( vbf_path, std::ios::binary );
    if (!file)
      throw std::runtime_error( "Could not open " + vbf_path + ". Check the path." );
    return file;
  }

  void readAt( std::ifstream& file, uint64_t offset, char* out, size_t size, const std::string& what )
  {
    file.seekg( static_cast< std::streamoff >( offset ) );
    file.read( out, static_cast< std::streamsize >( size ) );
    if (!file)
      throw std::runtime_error( "Could not read " + what + " from the VBF" );
  }

  vbf_header_t readHeader( std::ifstream& file, const std::string& vbf_path )
  {
    std::vector<char> start( 8 );
    readAt( file, 0, start.data(), start.size(), "the file signature" );
    if (std::string( start.data(), 4 ) != "SRYK")
      throw std::runtime_error( vbf_path + " is not a VBF archive (missing SRYK signature)" );
    std::vector<char> header( readLe<uint32_t>( start, 4 ) );
    readAt( file, 0, header.data(), header.size(), "the header" );
    return vbf_header_t( std::move( header ) );
  }

  std::vector<char> inflateBlock( const char* data, size_t size, size_t expected )
  {
    // Compressed blocks are a 2-byte zlib header followed by raw deflate data.
    if (size < 2)
      throw std::runtime_error( "VBF block is too small to be compressed" );
    wxMemoryInputStream compressed( data + 2, size - 2 );
    wxZlibInputStream inflater( compressed, wxZLIB_NO_HEADER );
    std::vector<char> out( expected );
    inflater.Read( out.data(), expected );
    if (inflater.LastRead() != expected)
      throw std::runtime_error( "VBF block did not decompress to the expected size" );
    return out;
  }

  std::vector<char> readEntry( std::ifstream& file, const vbf_header_t& header, const vbf_entry_t& entry )
  {
    std::vector<char> out;
    out.reserve( entry.original_size );
    std::vector<char> stored;
    uint64_t offset = entry.data_offset;
    uint64_t blocks = blockCount( entry.original_size );
    for (uint64_t i = 0; i < blocks; i++)
    {
      uint64_t expected = std::min( BLOCK_SIZE, entry.original_size - i * BLOCK_SIZE );
      uint32_t stored_size = header.storedBlockSize( entry.block_list_start + i );
      stored.resize( stored_size );
      readAt( file, offset, stored.data(), stored_size, "file data" );
      offset += stored_size;
      if (stored_size == expected)
      {
        out.insert( out.end(), stored.begin(), stored.end() );
        continue;
      }
      std::vector<char> block = inflateBlock( stored.data(), stored_size, static_cast< size_t >( expected ) );
      out.insert( out.end(), block.begin(), block.end() );
    }
    return out;
  }
}

vbf_header_t::vbf_header_t( std::vector<char> header_bytes )
  : bytes( std::move( header_bytes ) ), entries(), index_by_name(), block_table_offset( 0 )
{
  uint64_t count = readLe<uint64_t>( bytes, 8 );
  size_t entries_offset = 0x10 + count * NAME_HASH_SIZE;
  size_t names_offset = entries_offset + count * ENTRY_SIZE;
  uint32_t names_size = readLe<uint32_t>( bytes, names_offset );
  block_table_offset = names_offset + names_size;
  if (block_table_offset > bytes.size())
    throw std::runtime_error( "VBF name table runs past the header" );

  entries.reserve( count );
  for (uint64_t i = 0; i < count; i++)
  {
    size_t at = entries_offset + i * ENTRY_SIZE;
    vbf_entry_t entry{ readLe<uint32_t>( bytes, at ), readLe<uint32_t>( bytes, at + 4 ), readLe<uint64_t>( bytes, at + 8 ),
                       readLe<uint64_t>( bytes, at + 16 ), readLe<uint64_t>( bytes, at + 24 ) };
    size_t name_start = names_offset + 4 + entry.name_offset;
    auto name_end = std::find( bytes.begin() + name_start, bytes.begin() + block_table_offset, '\0' );
    index_by_name.emplace( std::string( bytes.begin() + name_start, name_end ), entries.size() );
    entries.push_back( entry );
  }
}

uint32_t vbf_header_t::storedBlockSize( uint64_t block ) const
{
  uint16_t value = readLe<uint16_t>( bytes, block_table_offset + block * 2 );
  return value == 0 ? static_cast< uint32_t >( BLOCK_SIZE ) : value;
}

std::string vbf::normalizePath( const std::string& path )
{
  std::string out;
  for (char c : path)
  {
    char normalized = c == '\\' ? '/' : c;
    if (normalized == '/' && ( out.empty() || out.back() == '/' ))
      continue;
    out.push_back( normalized );
  }
  return out;
}

size_t vbf::extract( const std::string& vbf_path, const std::vector<std::string>& prefixes, const std::string& out_root )
{
  std::ifstream file = openVbf( vbf_path );
  vbf_header_t header = readHeader( file, vbf_path );
  size_t extracted = 0;
  for (const auto& [name, index] : header.index_by_name)
  {
    bool wanted = std::any_of( prefixes.begin(), prefixes.end(),
                               [ &name ]( const std::string& prefix ) { return name.rfind( prefix, 0 ) == 0; } );
    if (!wanted)
      continue;
    std::vector<char> data = readEntry( file, header, header.entries[ index ] );
    std::filesystem::path target = std::filesystem::path( out_root ) / name;
    std::filesystem::create_directories( target.parent_path() );
    std::ofstream out( target, std::ios::binary | std::ios::trunc );
    out.write( data.data(), static_cast< std::streamsize >( data.size() ) );
    if (!out)
      throw std::runtime_error( "Could not write " + target.string() );
    extracted++;
  }
  return extracted;
}
