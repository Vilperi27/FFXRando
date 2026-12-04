#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include "Vbf.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <wx/mstream.h>
#include <wx/zstream.h>

#pragma comment( lib, "bcrypt.lib" )

namespace
{
  constexpr uint64_t BLOCK_SIZE = 0x10000;
  constexpr size_t TRAILER_SIZE = 16;
  constexpr size_t ENTRY_SIZE = 0x20;
  constexpr size_t NAME_HASH_SIZE = 16;
  constexpr char BACKUP_MAGIC[ 8 ] = { 'F', 'F', 'X', 'R', 'B', 'A', 'K', '1' };

  using md5_t = std::array<char, 16>;

  // Original state of a patched VBF; restoring it only rewrites the header and trims the end.
  struct vbf_backup_t
  {
    uint64_t original_size = 0;
    std::vector<char> header;
    md5_t trailer{};
    md5_t last_patch_md5{};
  };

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

  template <typename T>
  void writeLe( std::vector<char>& bytes, size_t offset, T value )
  {
    for (size_t i = 0; i < sizeof( T ); i++)
      bytes[ offset + i ] = static_cast< char >( ( value >> ( 8 * i ) ) & 0xFF );
  }

  uint64_t blockCount( uint64_t size )
  {
    return ( size + BLOCK_SIZE - 1 ) / BLOCK_SIZE;
  }

  md5_t md5( const std::vector<char>& data )
  {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    md5_t digest{};
    bool ok = BCRYPT_SUCCESS( BCryptOpenAlgorithmProvider( &algorithm, BCRYPT_MD5_ALGORITHM, nullptr, 0 ) ) &&
      BCRYPT_SUCCESS( BCryptCreateHash( algorithm, &hash, nullptr, 0, nullptr, 0, 0 ) ) &&
      BCRYPT_SUCCESS( BCryptHashData( hash, reinterpret_cast< PUCHAR >( const_cast< char* >( data.data() ) ), static_cast< ULONG >( data.size() ), 0 ) ) &&
      BCRYPT_SUCCESS( BCryptFinishHash( hash, reinterpret_cast< PUCHAR >( digest.data() ), static_cast< ULONG >( digest.size() ), 0 ) );
    if (hash)
      BCryptDestroyHash( hash );
    if (algorithm)
      BCryptCloseAlgorithmProvider( algorithm, 0 );
    if (!ok)
      throw std::runtime_error( "Windows could not compute an MD5 hash" );
    return digest;
  }

  std::fstream openVbf( const std::string& vbf_path, std::ios::openmode mode )
  {
    std::fstream file( vbf_path, mode | std::ios::binary );
    if (!file)
      throw std::runtime_error( "Could not open " + vbf_path + ". Close the game if it is running, and check the path." );
    return file;
  }

  void readAt( std::fstream& file, uint64_t offset, char* out, size_t size, const std::string& what )
  {
    file.seekg( static_cast< std::streamoff >( offset ) );
    file.read( out, static_cast< std::streamsize >( size ) );
    if (!file)
      throw std::runtime_error( "Could not read " + what + " from the VBF" );
  }

  void writeAt( std::fstream& file, uint64_t offset, const char* data, size_t size, const std::string& what )
  {
    file.seekp( static_cast< std::streamoff >( offset ) );
    file.write( data, static_cast< std::streamsize >( size ) );
    if (!file)
      throw std::runtime_error( "Could not write " + what + " to the VBF" );
  }

  struct vbf_current_t
  {
    uint64_t size = 0;
    std::vector<char> header;
    md5_t trailer{};
  };

  vbf_current_t readCurrent( const std::string& vbf_path )
  {
    vbf_current_t current;
    current.size = std::filesystem::file_size( vbf_path );
    std::fstream file = openVbf( vbf_path, std::ios::in );
    std::vector<char> start( 8 );
    readAt( file, 0, start.data(), start.size(), "the file signature" );
    if (std::string( start.data(), 4 ) != "SRYK")
      throw std::runtime_error( vbf_path + " is not a VBF archive (missing SRYK signature)" );
    uint32_t header_length = readLe<uint32_t>( start, 4 );
    if (header_length + TRAILER_SIZE > current.size)
      throw std::runtime_error( vbf_path + " is truncated" );
    current.header.resize( header_length );
    readAt( file, 0, current.header.data(), header_length, "the header" );
    readAt( file, current.size - TRAILER_SIZE, current.trailer.data(), TRAILER_SIZE, "the header checksum" );
    return current;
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

  std::vector<char> readEntry( std::fstream& file, const vbf_header_t& header, const vbf_entry_t& entry )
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

  void saveBackup( const std::string& vbf_path, const vbf_backup_t& backup )
  {
    std::string path = vbf::backupPath( vbf_path );
    std::ofstream out( path, std::ios::binary | std::ios::trunc );
    std::vector<char> fields( 12 );
    writeLe<uint64_t>( fields, 0, backup.original_size );
    writeLe<uint32_t>( fields, 8, static_cast< uint32_t >( backup.header.size() ) );
    out.write( BACKUP_MAGIC, sizeof( BACKUP_MAGIC ) );
    out.write( fields.data(), fields.size() );
    out.write( backup.header.data(), backup.header.size() );
    out.write( backup.trailer.data(), backup.trailer.size() );
    out.write( backup.last_patch_md5.data(), backup.last_patch_md5.size() );
    if (!out)
      throw std::runtime_error( "Could not write the VBF backup " + path );
  }

  bool loadBackup( const std::string& vbf_path, vbf_backup_t& backup )
  {
    std::string path = vbf::backupPath( vbf_path );
    if (!std::filesystem::exists( path ))
      return false;
    std::ifstream in( path, std::ios::binary );
    std::vector<char> bytes( ( std::istreambuf_iterator<char>( in ) ), std::istreambuf_iterator<char>() );
    if (bytes.size() < 20 || !std::equal( BACKUP_MAGIC, BACKUP_MAGIC + 8, bytes.begin() ))
      throw std::runtime_error( path + " is not an FFXRando VBF backup" );
    backup.original_size = readLe<uint64_t>( bytes, 8 );
    uint32_t header_length = readLe<uint32_t>( bytes, 16 );
    if (bytes.size() != 20 + header_length + 2 * TRAILER_SIZE)
      throw std::runtime_error( path + " is damaged" );
    backup.header.assign( bytes.begin() + 20, bytes.begin() + 20 + header_length );
    std::copy_n( bytes.begin() + 20 + header_length, TRAILER_SIZE, backup.trailer.begin() );
    std::copy_n( bytes.begin() + 20 + header_length + TRAILER_SIZE, TRAILER_SIZE, backup.last_patch_md5.begin() );
    return true;
  }

  void checkMatchesBackup( const std::string& vbf_path, const vbf_backup_t& backup, const vbf_current_t& current )
  {
    bool pristine = current.size == backup.original_size && current.header == backup.header && current.trailer == backup.trailer;
    bool our_patch = md5( current.header ) == backup.last_patch_md5 && md5( current.header ) == current.trailer;
    if (pristine || our_patch)
      return;
    throw std::runtime_error(
      vbf_path + " has changed since FFXRando backed it up, for example after a game update. "
      "Verify the game files in Steam, delete " + vbf::backupPath( vbf_path ) + ", then try again." );
  }

  void writeOriginalState( const std::string& vbf_path, vbf_backup_t& backup )
  {
    std::filesystem::resize_file( vbf_path, backup.original_size );
    std::fstream file = openVbf( vbf_path, std::ios::in | std::ios::out );
    writeAt( file, 0, backup.header.data(), backup.header.size(), "the original header" );
    writeAt( file, backup.original_size - TRAILER_SIZE, backup.trailer.data(), TRAILER_SIZE, "the original checksum" );
    file.close();
    backup.last_patch_md5 = {};
    saveBackup( vbf_path, backup );
  }

  void restoreFromBackup( const std::string& vbf_path, vbf_backup_t& backup )
  {
    checkMatchesBackup( vbf_path, backup, readCurrent( vbf_path ) );
    writeOriginalState( vbf_path, backup );
  }

  // Leaves the VBF in its original state and returns the backup describing that state.
  vbf_backup_t prepareForPatch( const std::string& vbf_path )
  {
    vbf_backup_t backup;
    if (loadBackup( vbf_path, backup ))
    {
      restoreFromBackup( vbf_path, backup );
      return backup;
    }
    vbf_current_t current = readCurrent( vbf_path );
    if (md5( current.header ) != current.trailer)
      throw std::runtime_error( vbf_path + " has an invalid header checksum. Verify the game files in Steam." );
    backup.original_size = current.size;
    backup.header = std::move( current.header );
    backup.trailer = current.trailer;
    saveBackup( vbf_path, backup );
    return backup;
  }

  void checkReplaceable( const vbf_header_t& header, const vbf_file_list_t& files )
  {
    for (const auto& [name, data] : files)
    {
      const vbf_entry_t& entry = header.entries[ header.indexOf( name ) ];
      if (blockCount( data.size() ) != blockCount( entry.original_size ))
        throw std::runtime_error( name + " changed from " + std::to_string( entry.original_size ) + " to " +
                                  std::to_string( data.size() ) + " bytes, which in-place VBF patching cannot store" );
    }
  }

  // Appends one file as uncompressed blocks and points its entry at them. Returns the new end offset.
  uint64_t appendFile( std::fstream& file, vbf_header_t& header, size_t index, const std::vector<char>& data, uint64_t offset )
  {
    vbf_entry_t entry = header.entries[ index ];
    writeAt( file, offset, data.data(), data.size(), "a replaced file" );
    uint64_t blocks = blockCount( data.size() );
    for (uint64_t i = 0; i < blocks; i++)
    {
      uint64_t stored = std::min<uint64_t>( BLOCK_SIZE, data.size() - i * BLOCK_SIZE );
      // A stored size equal to the block's real size marks it raw; 0 stands for a full 64 KiB block.
      header.setStoredBlockSize( entry.block_list_start + i, static_cast< uint16_t >( stored == BLOCK_SIZE ? 0 : stored ) );
    }
    entry.original_size = data.size();
    entry.data_offset = offset;
    header.writeEntry( index, entry );
    return offset + data.size();
  }
}

vbf_header_t::vbf_header_t( std::vector<char> header_bytes )
  : bytes( std::move( header_bytes ) ), entries(), index_by_name(), entries_offset( 0 ), block_table_offset( 0 )
{
  uint64_t count = readLe<uint64_t>( bytes, 8 );
  entries_offset = 0x10 + count * NAME_HASH_SIZE;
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

size_t vbf_header_t::indexOf( const std::string& name ) const
{
  auto found = index_by_name.find( name );
  if (found == index_by_name.end())
    throw std::runtime_error( name + " is not in the VBF" );
  return found->second;
}

uint32_t vbf_header_t::storedBlockSize( uint64_t block ) const
{
  uint16_t value = readLe<uint16_t>( bytes, block_table_offset + block * 2 );
  return value == 0 ? static_cast< uint32_t >( BLOCK_SIZE ) : value;
}

void vbf_header_t::setStoredBlockSize( uint64_t block, uint16_t value )
{
  writeLe<uint16_t>( bytes, block_table_offset + block * 2, value );
}

void vbf_header_t::writeEntry( size_t index, const vbf_entry_t& entry )
{
  size_t at = entries_offset + index * ENTRY_SIZE;
  writeLe<uint32_t>( bytes, at, entry.block_list_start );
  writeLe<uint32_t>( bytes, at + 4, entry.unknown );
  writeLe<uint64_t>( bytes, at + 8, entry.original_size );
  writeLe<uint64_t>( bytes, at + 16, entry.data_offset );
  writeLe<uint64_t>( bytes, at + 24, entry.name_offset );
  entries[ index ] = entry;
}

std::string vbf::backupPath( const std::string& vbf_path )
{
  return vbf_path + ".ffxrando-backup";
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

vbf_header_t vbf::readOriginalHeader( const std::string& vbf_path )
{
  vbf_backup_t backup;
  if (loadBackup( vbf_path, backup ))
    return vbf_header_t( std::move( backup.header ) );
  vbf_current_t current = readCurrent( vbf_path );
  if (md5( current.header ) != current.trailer)
    throw std::runtime_error( vbf_path + " has an invalid header checksum. Verify the game files in Steam." );
  return vbf_header_t( std::move( current.header ) );
}

size_t vbf::extract( const std::string& vbf_path, const std::vector<std::string>& prefixes, const std::string& out_root )
{
  vbf_header_t header = readOriginalHeader( vbf_path );
  std::fstream file = openVbf( vbf_path, std::ios::in );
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

void vbf::install( const std::string& vbf_path, const vbf_file_list_t& files )
{
  // Validate against the original header before touching the file.
  checkReplaceable( readOriginalHeader( vbf_path ), files );
  vbf_backup_t backup = prepareForPatch( vbf_path );
  vbf_header_t header( backup.header );

  md5_t checksum{};
  try
  {
    std::fstream file = openVbf( vbf_path, std::ios::in | std::ios::out );
    uint64_t offset = backup.original_size - TRAILER_SIZE;
    for (const auto& [name, data] : files)
      offset = appendFile( file, header, header.indexOf( name ), data, offset );

    checksum = md5( header.bytes );
    writeAt( file, 0, header.bytes.data(), header.bytes.size(), "the patched header" );
    writeAt( file, offset, checksum.data(), checksum.size(), "the patched checksum" );
    file.close();
    if (!file)
      throw std::runtime_error( "Could not finish writing " + vbf_path );
  }
  catch (const std::exception&)
  {
    // A half-written patch would leave the VBF unusable, so put the original back before reporting.
    writeOriginalState( vbf_path, backup );
    throw;
  }

  backup.last_patch_md5 = checksum;
  saveBackup( vbf_path, backup );
}

bool vbf::restore( const std::string& vbf_path )
{
  vbf_backup_t backup;
  if (!loadBackup( vbf_path, backup ))
    return false;
  restoreFromBackup( vbf_path, backup );
  return true;
}
