#include "EffectChrs.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include <windows.h>
#include <cstdint>
#include <format>
#include <stdexcept>

namespace
{
  // Magic effect DLLs call the game through a table at 0xc64ce8; its entry 0x480 lists chrs of a
  // kind: (kind, count out) -> 0x1f chr ids, 0xff after the last.
  constexpr uintptr_t LIST_CHRS_ENTRY = 0xc64ce8 + 0x480;
  constexpr uintptr_t LIST_CHRS = 0x7b6c50;
  using list_chrs_t = uint8_t*( __cdecl* )( int, int* );
  // A chr's model, or none (0x795080), as the effects look it up.
  constexpr uintptr_t CHR_MODEL = 0x795080;
  using chr_model_t = void*( __cdecl* )( int );
  constexpr uint8_t NO_CHR = 0xff;

  uint8_t* __cdecl listChrsHook( int kind, int* count )
  {
    int listed = 0;
    uint8_t* chrs = gameFunction<list_chrs_t>( LIST_CHRS )( kind, &listed );
    int kept = 0;
    for (int i = 0; i < listed; i++)
    {
      if (gameFunction<chr_model_t>( CHR_MODEL )( chrs[ i ] ) != nullptr)
        chrs[ kept++ ] = chrs[ i ];
      else
        logLine( std::format( "effect chrs: left chr {:#x} without a model out of kind {}", chrs[ i ],
                              kind ) );
    }
    for (int i = kept; i < listed; i++)
      chrs[ i ] = NO_CHR;
    if (count != nullptr)
      *count = kept;
    return chrs;
  }
}

void installEffectChrs()
{
  auto* entry = reinterpret_cast<uintptr_t*>( gameAddress( LIST_CHRS_ENTRY ) );
  if (*entry != gameAddress( LIST_CHRS ))
    throw std::runtime_error(
      std::format( "effect chr list entry holds {:x}, not the game's list", *entry ) );
  DWORD protection = 0;
  if (!VirtualProtect( entry, sizeof( *entry ), PAGE_READWRITE, &protection ))
    throw std::runtime_error( "cannot unprotect the effect chr list entry" );
  *entry = reinterpret_cast<uintptr_t>( &listChrsHook );
  VirtualProtect( entry, sizeof( *entry ), protection, &protection );
  logLine( "effect chrs installed" );
}
