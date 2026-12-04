#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "BytesHelper.hpp"
#include "Data.hpp"
#include "Vbf.hpp"

// Connects the randomizer's input/ and output/ folders to the game's FFX_Data.vbf.

static const std::string VBF_PATH_SETTING_FILE = "ffxrando_vbf_path.txt";
static const std::string VBF_FFX_PS2_PREFIX = "ffx_ps2/";

inline std::string loadVbfPathSetting()
{
  std::ifstream in( VBF_PATH_SETTING_FILE );
  std::string path;
  std::getline( in, path );
  return path;
}

inline void saveVbfPathSetting( const std::string& path )
{
  std::ofstream out( VBF_PATH_SETTING_FILE, std::ios::trunc );
  out << path << "\n";
}

// Archive folders and files the randomizer reads from input/.
inline std::vector<std::string> randomizerInputPrefixes()
{
  std::vector<std::string> folders{ MONSTER_FOLDER, BATTLE_KERNEL_FOLDER, BTL_FOLDER, ABMAP_FOLDER, FILE_SIZE_TABLE, FILE_NAME_TABLE };
  for (const auto& locale : LOCALIZATIONS)
    folders.push_back( locale.second );

  std::vector<std::string> prefixes;
  for (const auto& folder : folders)
    prefixes.push_back( vbf::normalizePath( folder ) );
  return prefixes;
}

// Every randomized game file in output/, keyed by its path inside the VBF.
inline vbf_file_list_t collectOutputFiles()
{
  vbf_file_list_t files;
  if (!std::filesystem::exists( OUTPUT_FOLDER ))
    return files;

  std::string fahrenheit_prefix = vbf::normalizePath( FAHRENHEIT_PREFIX );
  for (const auto& entry : std::filesystem::recursive_directory_iterator( OUTPUT_FOLDER ))
  {
    if (!entry.is_regular_file())
      continue;
    std::string name = std::filesystem::relative( entry.path(), OUTPUT_FOLDER ).generic_string();
    if (name.rfind( fahrenheit_prefix, 0 ) == 0)
      name = name.substr( fahrenheit_prefix.size() );
    // Skips non-game files such as the Fahrenheit manifest.
    if (name.rfind( VBF_FFX_PS2_PREFIX, 0 ) != 0)
      continue;
    files.emplace_back( name, bytes_mapper_t::fileToBytes( entry.path().string() ) );
  }
  return files;
}
