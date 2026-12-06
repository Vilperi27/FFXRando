#include "Patch.hpp"
#include "Game.hpp"
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <format>
#include <stdexcept>

namespace
{
  constexpr size_t JUMP_SIZE = 5;
  constexpr uint8_t OPCODE_JMP_REL32 = 0xE9;
  constexpr uint8_t OPCODE_NOP = 0x90;

  void writeJump( uint8_t* from, const void* to )
  {
    auto offset = static_cast<int32_t>( reinterpret_cast<intptr_t>( to ) - reinterpret_cast<intptr_t>( from + JUMP_SIZE ) );
    from[ 0 ] = OPCODE_JMP_REL32;
    std::memcpy( from + 1, &offset, sizeof( offset ) );
  }
}

void* detour( uintptr_t disassembled, std::span<const uint8_t> expected, size_t stolen, void* hook )
{
  auto* target = reinterpret_cast<uint8_t*>( gameAddress( disassembled ) );
  if (stolen < JUMP_SIZE || expected.size() > stolen)
    throw std::runtime_error( std::format( "detour at {:#x} must steal 5 or more bytes, all checked ones", disassembled ) );
  if (!std::equal( expected.begin(), expected.end(), target ))
    throw std::runtime_error( std::format( "unexpected code at {:#x}: another FFX.exe version or mod?", disassembled ) );

  auto* trampoline = static_cast<uint8_t*>(
    VirtualAlloc( nullptr, stolen + JUMP_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE ) );
  if (trampoline == nullptr)
    throw std::runtime_error( std::format( "cannot allocate a trampoline for {:#x}", disassembled ) );
  std::memcpy( trampoline, target, stolen );
  writeJump( trampoline + stolen, target + stolen );

  DWORD protection = 0;
  if (!VirtualProtect( target, stolen, PAGE_EXECUTE_READWRITE, &protection ))
    throw std::runtime_error( std::format( "cannot unprotect the code at {:#x}", disassembled ) );
  writeJump( target, hook );
  std::fill( target + JUMP_SIZE, target + stolen, OPCODE_NOP );
  VirtualProtect( target, stolen, protection, &protection );
  FlushInstructionCache( GetCurrentProcess(), target, stolen );
  return trampoline;
}
