#include "Game.hpp"
#include <windows.h>
#include <psapi.h>
#include <stdexcept>

namespace
{
  uintptr_t module_base = 0;
  uintptr_t module_size = 0;
}

void initGameModule()
{
  HMODULE game = GetModuleHandleW( nullptr );
  MODULEINFO info{};
  if (game == nullptr || !GetModuleInformation( GetCurrentProcess(), game, &info, sizeof( info ) ))
    throw std::runtime_error( "cannot read the FFX.exe module information" );
  module_base = reinterpret_cast<uintptr_t>( info.lpBaseOfDll );
  module_size = info.SizeOfImage;
}

uintptr_t gameAddress( uintptr_t disassembled )
{
  return module_base + ( disassembled - FFX_IMAGE_BASE );
}

uintptr_t disassembledAddress( uintptr_t live )
{
  if (live < module_base || live >= module_base + module_size)
    return 0;
  return live - module_base + FFX_IMAGE_BASE;
}
