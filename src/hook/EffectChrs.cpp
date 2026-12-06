#include "EffectChrs.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "Patch.hpp"
#include <intrin.h>
#include <array>
#include <cstdint>
#include <format>

namespace
{
  // Lists chrs of a kind: (kind, count out) -> chr ids, 0xff after the last. Magic effect DLLs
  // reach it through their own copy of the game's function table, so the function itself is hooked.
  constexpr uintptr_t LIST_CHRS = 0x7b6c50;
  // push ebp; mov ebp,esp; mov eax,[ebp+8]
  constexpr std::array<uint8_t, 6> LIST_CHRS_START{ 0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08 };
  using list_chrs_t = uint8_t*( __cdecl* )( int, int* );
  list_chrs_t original_list_chrs = nullptr;
  // A chr's model, or none (0x795080), as the effects look it up.
  constexpr uintptr_t CHR_MODEL = 0x795080;
  using chr_model_t = void*( __cdecl* )( int );
  constexpr uint8_t NO_CHR = 0xff;

  // For an effect DLL, leaves out chrs without a model, which it would pass on as a null model.
  uint8_t* __cdecl listChrsHook( int kind, int* count )
  {
    bool from_effect = disassembledAddress( reinterpret_cast<uintptr_t>( _ReturnAddress() ) ) == 0;
    int listed = 0;
    uint8_t* chrs = original_list_chrs( kind, &listed );
    int kept = 0;
    for (int i = 0; i < listed; i++)
    {
      if (!from_effect || gameFunction<chr_model_t>( CHR_MODEL )( chrs[ i ] ) != nullptr)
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
  original_list_chrs = detour( LIST_CHRS, LIST_CHRS_START, LIST_CHRS_START.size(), &listChrsHook );
  logLine( "effect chrs installed" );
}
