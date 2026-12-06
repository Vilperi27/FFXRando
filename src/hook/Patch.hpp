#pragma once
#include <cstdint>
#include <span>

// Sends calls of the FFX.exe function at a disassembled address to hook, after checking that it
// starts with the expected bytes. The first `stolen` bytes move to a trampoline that runs the
// original function: whole instructions, at least 5 bytes, without relative addresses. Absolute
// addresses in them are relocated in memory, so expected may stop before them. Throws on mismatch.
void* detour( uintptr_t disassembled, std::span<const uint8_t> expected, size_t stolen, void* hook );

template <typename Function>
Function detour( uintptr_t disassembled, std::span<const uint8_t> expected, size_t stolen, Function hook )
{
  return reinterpret_cast<Function>( detour( disassembled, expected, stolen, reinterpret_cast<void*>( hook ) ) );
}
