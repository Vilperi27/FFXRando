#pragma once
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "Data.hpp"
#include "Vbf.hpp"

// Connects the randomizer to the game: input/ comes from FFX_Data.vbf, and output/ goes to the
// External File Loader's data/mods folder next to it.

static const std::string VBF_PATH_SETTING_FILE = "ffxrando_vbf_path.txt";
// Lists the files FFXRando put in data/mods, so that it only ever removes its own.
static const std::string MOD_FILE_LIST = "ffxrando_files.txt";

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

// Archive files the randomizer reads from input/: its folders, and the monster models' fp textures.
inline bool isRandomizerInput( const std::string& name )
{
  std::vector<std::string> folders{ MONSTER_FOLDER, BATTLE_KERNEL_FOLDER, BTL_FOLDER, ABMAP_FOLDER, FILE_SIZE_TABLE, FILE_NAME_TABLE };
  for (const auto& locale : LOCALIZATIONS)
    folders.push_back( locale.second );
  for (const auto& folder : folders)
    if (name.rfind( vbf::normalizePath( folder ), 0 ) == 0)
      return true;
  return name.rfind( MONSTER_MODEL_FOLDER, 0 ) == 0 && name.find( MONSTER_FP_TEXTURE_FOLDER ) != std::string::npos;
}

inline std::filesystem::path modsFolder( const std::string& vbf_path )
{
  return std::filesystem::path( vbf_path ).parent_path() / "mods";
}

// Removes the files of the last install. Returns false when there are none.
inline bool uninstallMod( const std::string& vbf_path )
{
  std::filesystem::path mods = modsFolder( vbf_path );
  std::ifstream list( mods / MOD_FILE_LIST );
  if (!list)
    return false;
  std::string name;
  while (std::getline( list, name ))
  {
    std::filesystem::path file = mods / name;
    std::filesystem::remove( file );
    for (std::filesystem::path folder = file.parent_path(); folder != mods; folder = folder.parent_path())
      if (std::filesystem::exists( folder ) && std::filesystem::is_empty( folder ))
        std::filesystem::remove( folder );
  }
  list.close();
  std::filesystem::remove( mods / MOD_FILE_LIST );
  return true;
}

// Replaces the last install with the files in output/.
inline void installMod( const std::string& vbf_path )
{
  std::filesystem::path game = std::filesystem::path( vbf_path ).parent_path().parent_path();
  if (!std::filesystem::exists( game / "modules" / "ff10-file-loader.dll" ))
    throw std::runtime_error( "The External File Loader is not installed in " + game.string() + "." );
  uninstallMod( vbf_path );
  if (!std::filesystem::exists( OUTPUT_FOLDER ))
    return;

  std::filesystem::path mods = modsFolder( vbf_path );
  std::vector<std::string> names;
  for (const auto& entry : std::filesystem::recursive_directory_iterator( OUTPUT_FOLDER ))
  {
    if (!entry.is_regular_file())
      continue;
    names.push_back( std::filesystem::relative( entry.path(), OUTPUT_FOLDER ).generic_string() );
    if (std::filesystem::exists( mods / names.back() ))
      throw std::runtime_error( ( mods / names.back() ).string() + " belongs to another mod. Remove that mod, or the files you copied by hand." );
  }

  // Written first, so that a copy that fails halfway can still be removed.
  std::filesystem::create_directories( mods );
  std::ofstream list( mods / MOD_FILE_LIST );
  for (const std::string& name : names)
    list << name << "\n";
  list.close();
  if (!list)
    throw std::runtime_error( "Could not write " + ( mods / MOD_FILE_LIST ).string() );
  for (const std::string& name : names)
  {
    std::filesystem::create_directories( ( mods / name ).parent_path() );
    std::filesystem::copy_file( OUTPUT_FOLDER + name, mods / name );
  }
}
