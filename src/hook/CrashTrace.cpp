#include "CrashTrace.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include <windows.h>
#include <atomic>
#include <format>
#include <optional>
#include <stdexcept>
#include <string>

namespace
{
  constexpr size_t MAX_FRAMES = 16;
  // The animation lookup that faults on a swapped monster: 0x862c60(player, request) calls 0x862cc0.
  constexpr uintptr_t ANIMATION_LOOKUP_FAULT = 0x862cd5;
  constexpr uintptr_t ANIMATION_RECORDS = 0x1325ba0;
  constexpr uintptr_t ANIMATION_RECORD_SIZE = 0x238;
  constexpr uintptr_t RECORD_TABLE = 0x1f8;
  constexpr uintptr_t RECORD_SECOND_TABLE = 0x1fc;
  constexpr uint32_t DUMPED_RECORDS = 6;
  constexpr uint32_t DUMPED_TABLE_ENTRIES = 12;
  constexpr uint32_t DUMPED_REQUEST_WORDS = 0x14;
  // Channel words: +0x3c from request +0x10, +0x3e entry from +0x12, +0x40 record from +0x14.
  constexpr uintptr_t CHANNEL_RECORD = 0x40;
  // Battle chrs: 0x1f actors of 0xf90 bytes from [0x11334d4]; each starts with its model object.
  constexpr uintptr_t ACTORS = 0x11334d4;
  constexpr uint32_t ACTOR_COUNT = 0x1f;
  constexpr uintptr_t ACTOR_SIZE = 0xf90;

  std::atomic<bool> logged = false;

  // A fault handler must not fault; reads go through SEH.
  bool tryRead( uintptr_t address, uint32_t& value )
  {
    __try
    {
      value = *reinterpret_cast<const volatile uint32_t*>( address );
      return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
      return false;
    }
  }

  std::optional<uint32_t> readWord( uintptr_t address )
  {
    uint32_t value = 0;
    if (!tryRead( address, value ))
      return std::nullopt;
    return value;
  }

  std::string words( uintptr_t address, uint32_t count )
  {
    std::string text = std::format( "{:x}:", address );
    for (uint32_t i = 0; i < count; i++)
    {
      std::optional<uint32_t> word = readWord( address + i * 4 );
      text += word ? std::format( " {:08x}", *word ) : std::string( " ????????" );
    }
    return text;
  }

  // Outside FFX.exe: the module and offset, or the bare address when no module holds it.
  std::string codeAddress( uintptr_t live )
  {
    uintptr_t disassembled = disassembledAddress( live );
    if (disassembled != 0)
      return std::format( "{:x}", disassembled );
    HMODULE module = nullptr;
    char name[ MAX_PATH ] = {};
    DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    if (!GetModuleHandleExA( flags, reinterpret_cast<LPCSTR>( live ), &module ) ||
        GetModuleFileNameA( module, name, MAX_PATH ) == 0)
      return std::format( "?{:x}", live );
    std::string path = name;
    return std::format( "{}+{:x}", path.substr( path.find_last_of( '\\' ) + 1 ),
                        live - reinterpret_cast<uintptr_t>( module ) );
  }

  void logActorModels()
  {
    std::optional<uint32_t> actors = readWord( gameAddress( ACTORS ) );
    if (!actors || *actors == 0)
      return;
    std::string text = "crash: chr models";
    for (uint32_t chr = 0; chr < ACTOR_COUNT; chr++)
    {
      std::optional<uint32_t> model = readWord( *actors + chr * ACTOR_SIZE );
      text += model ? std::format( " {:x}:{:x}", chr, *model ) : std::format( " {:x}:?", chr );
    }
    logLine( text );
  }

  void logFrames( uintptr_t ebp )
  {
    for (size_t i = 0; i < MAX_FRAMES && ebp != 0; i++)
    {
      std::optional<uint32_t> next = readWord( ebp );
      std::optional<uint32_t> ret = readWord( ebp + 4 );
      if (!next || !ret)
        return;
      logLine( std::format( "crash: frame {} ret {} args {}", i, codeAddress( *ret ), words( ebp + 8, 4 ) ) );
      ebp = *next;
    }
  }

  void logAnimationRecords()
  {
    for (uint32_t record = 0; record < DUMPED_RECORDS; record++)
    {
      uintptr_t base = gameAddress( ANIMATION_RECORDS ) + record * ANIMATION_RECORD_SIZE;
      logLine( std::format( "crash: record {} head {}", record, words( base, 8 ) ) );
      std::optional<uint32_t> table = readWord( base + RECORD_TABLE );
      std::optional<uint32_t> second = readWord( base + RECORD_SECOND_TABLE );
      if (table && *table != 0)
        logLine( std::format( "crash: record {} table {}", record, words( *table, DUMPED_TABLE_ENTRIES ) ) );
      if (second && *second != 0)
        logLine( std::format( "crash: record {} second {}", record, words( *second, DUMPED_TABLE_ENTRIES ) ) );
    }
  }

  void logRecord( uint32_t record )
  {
    uintptr_t base = gameAddress( ANIMATION_RECORDS ) + record * ANIMATION_RECORD_SIZE;
    std::optional<uint32_t> table = readWord( base + RECORD_TABLE );
    logLine( std::format( "crash: requested record {} head {}", record, words( base, 8 ) ) );
    if (table && *table != 0)
      logLine( std::format( "crash: requested record {} table {}", record, words( *table, DUMPED_TABLE_ENTRIES ) ) );
  }

  // ebp is 0x862cc0's frame, called by 0x8690a0(player, request), which reuses its request slot;
  // the request survives as its caller's edi, saved at [frame - 0xc]. edi is the channel it filled.
  void logAnimationLookup( uintptr_t ebp, uintptr_t channel )
  {
    std::optional<uint32_t> caller = readWord( ebp );
    if (!caller)
      return;
    std::optional<uint32_t> player = readWord( *caller + 8 );
    std::optional<uint32_t> request = readWord( *caller - 0xc );
    if (player)
      logLine( std::format( "crash: player {}", words( *player, DUMPED_REQUEST_WORDS ) ) );
    if (request)
      logLine( std::format( "crash: request {}", words( *request, DUMPED_REQUEST_WORDS ) ) );
    logLine( std::format( "crash: channel {}", words( channel + 0x30, 8 ) ) );
    std::optional<uint32_t> record = readWord( channel + CHANNEL_RECORD );
    if (record)
      logRecord( *record & 0xffff );
    logAnimationRecords();
  }

  bool isCrash( DWORD code )
  {
    return code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_INT_DIVIDE_BY_ZERO ||
           code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_PRIV_INSTRUCTION;
  }

  // A fault in FFX.exe, or a call from FFX.exe to a bad address, whose return address is on the stack.
  bool isGameFault( const CONTEXT& c )
  {
    if (disassembledAddress( c.Eip ) != 0)
      return true;
    std::optional<uint32_t> caller = readWord( c.Esp );
    return caller && disassembledAddress( *caller ) != 0;
  }

  LONG CALLBACK onException( EXCEPTION_POINTERS* info )
  {
    const EXCEPTION_RECORD* record = info->ExceptionRecord;
    const CONTEXT& c = *info->ContextRecord;
    if (!isCrash( record->ExceptionCode ) || !isGameFault( c ) || logged.exchange( true ))
      return EXCEPTION_CONTINUE_SEARCH;
    uintptr_t eip = c.Eip;
    std::optional<uint32_t> caller = readWord( c.Esp );
    logLine( std::format( "crash: code {:x} at {} (eip {:x}, [esp] {}) reading {:x}; eax={:x} ebx={:x} ecx={:x} "
                          "edx={:x} esi={:x} edi={:x}",
                          record->ExceptionCode, codeAddress( eip ), eip, caller ? codeAddress( *caller ) : "?",
                          record->NumberParameters > 1 ? record->ExceptionInformation[1] : 0, c.Eax, c.Ebx, c.Ecx,
                          c.Edx, c.Esi, c.Edi ) );
    if (disassembledAddress( eip ) == ANIMATION_LOOKUP_FAULT)
      logAnimationLookup( c.Ebp, c.Edi );
    logFrames( c.Ebp );
    logActorModels();
    return EXCEPTION_CONTINUE_SEARCH;
  }
}

void installCrashTrace()
{
  if (AddVectoredExceptionHandler( 1, &onException ) == nullptr)
    throw std::runtime_error( "cannot add the crash handler" );
  logLine( "crash trace installed" );
}
