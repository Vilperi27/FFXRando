#pragma once
#include <cstdint>

// FFX.exe is built for this base; addresses here match a disassembly of the file.
constexpr uintptr_t FFX_IMAGE_BASE = 0x400000;

// Records the running FFX.exe's load address and size; the game is relocated at load.
void initGameModule();

// The live address of an FFX.exe address as disassembled.
uintptr_t gameAddress( uintptr_t disassembled );

// The disassembled address of a live one, or 0 outside FFX.exe.
uintptr_t disassembledAddress( uintptr_t live );

// An FFX.exe function at its disassembled address.
template <typename Function>
Function gameFunction( uintptr_t disassembled )
{
  return reinterpret_cast<Function>( gameAddress( disassembled ) );
}
