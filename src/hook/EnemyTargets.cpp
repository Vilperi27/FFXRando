#include "EnemyTargets.hpp"
#include "CallMenu.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "Patch.hpp"
#include <array>
#include <bit>
#include <cstdint>
#include <format>
#include <random>

namespace
{
  // Queues a script's command: (self chr, command, target chr mask, -, -). Targets out of battle
  // or dead are dropped; being untargetable does not matter. Monster scripts' perform-command
  // functions (0x700B and kin) call it.
  constexpr uintptr_t QUEUE_COMMAND = 0x7ac9c0;
  // push ebp; mov ebp,esp; sub esp,0x10
  constexpr std::array<uint8_t, 6> QUEUE_COMMAND_START{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10 };
  using queue_command_t = int( __cdecl* )( int, int, uint32_t, int, int );
  queue_command_t original_queue_command = nullptr;

  constexpr uintptr_t ACTOR_OF_CHR = 0x794020;
  using actor_of_t = const uint8_t*( __cdecl* )( int );
  constexpr size_t ACTOR_IN_BATTLE = 0xdc8;
  constexpr size_t ACTOR_DEAD = 0xdcc;
  constexpr int PARTY_CHRS = 0x12;
  constexpr uint32_t PARTY_MASK = ( 1u << PARTY_CHRS ) - 1;
  constexpr int FIRST_MONSTER_CHR = 0x14;
  constexpr int MONSTER_CHRS = 8;

  int livingPartyCount()
  {
    int count = 0;
    for (int chr = 0; chr < PARTY_CHRS; chr++)
    {
      const uint8_t* actor = gameFunction<actor_of_t>( ACTOR_OF_CHR )( chr );
      if (actor[ ACTOR_IN_BATTLE ] != 0 && actor[ ACTOR_DEAD ] == 0)
        count++;
    }
    return count;
  }

  // The fiend counts as one more party member for a single-target attack.
  bool fiendTakesIt()
  {
    static std::minstd_rand random{ std::random_device{}() };
    int choices = livingPartyCount() + 1;
    return std::uniform_int_distribution<int>( 0, choices - 1 )( random ) == 0;
  }

  uint32_t retarget( int self, uint32_t targets, int fiend )
  {
    if (targets == 0 || ( targets & ~PARTY_MASK ) != 0)
      return targets;
    uint32_t fiend_bit = 1u << fiend;
    if (std::popcount( targets ) > 1)
      return targets | fiend_bit;
    if (fiendTakesIt())
    {
      logLine( std::format( "enemy {:#x} attacks the fiend {:#x} instead of {:#x}", self, fiend, targets ) );
      return fiend_bit;
    }
    return targets;
  }

  // The script's perform-command (0x700B) handler: (worker, -, stack). It returns 0 when the chr
  // cannot act (0x7b24a0) or the battle blocks commands.
  constexpr uintptr_t PERFORM_COMMAND = 0x7a44b0;
  // push ebp; mov ebp,esp; push ecx; push ebx; push esi
  constexpr std::array<uint8_t, 6> PERFORM_COMMAND_START{ 0x55, 0x8B, 0xEC, 0x51, 0x53, 0x56 };
  using perform_command_t = int( __cdecl* )( uint8_t*, int, int );
  perform_command_t original_perform_command = nullptr;
  constexpr size_t WORKER_CHR = 0xc0;

  int __cdecl performCommandHook( uint8_t* worker, int unused, int stack )
  {
    int chr = worker[ WORKER_CHR ];
    int result = original_perform_command( worker, unused, stack );
    if (fightingAllyChr() < 0 || chr == 0xff)
      return result;
    logLine( std::format( "perform: chr {:#x} -> {}", chr, result ) );
    return result;
  }

  int __cdecl queueCommandHook( int self, int command, uint32_t targets, int a4, int a5 )
  {
    int chr = self & 0xff;
    bool by_monster = chr >= FIRST_MONSTER_CHR && chr < FIRST_MONSTER_CHR + MONSTER_CHRS;
    int fiend = fightingAllyChr();
    if (by_monster && fiend >= 0 && chr != fiend)
      targets = retarget( chr, targets, fiend );
    int result = original_queue_command( self, command, targets, a4, a5 );
    // Logged while a fiend fights, to show whose command a stalled battle waits on.
    if (fiend >= 0)
      logLine( std::format( "queue: chr {:#x} command {:#x} targets {:#x} -> {}", chr, command & 0xffff,
                            targets, result ) );
    return result;
  }
}

void installEnemyTargets()
{
  original_queue_command =
    detour( QUEUE_COMMAND, QUEUE_COMMAND_START, QUEUE_COMMAND_START.size(), &queueCommandHook );
  original_perform_command =
    detour( PERFORM_COMMAND, PERFORM_COMMAND_START, PERFORM_COMMAND_START.size(), &performCommandHook );
  logLine( "enemy targets installed" );
}
