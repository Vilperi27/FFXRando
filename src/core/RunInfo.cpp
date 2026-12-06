#include "RunInfo.hpp"
#include <array>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace
{
  const std::string RUN_INFO_FILE = "ffxrando_run.txt";

  using option_t = std::pair<const char*, bool options_pack_t::*>;

  constexpr std::array OPTIONS{
    option_t{ "randomize_enemy_drops", &options_pack_t::randomize_enemy_drops },
    option_t{ "randomize_enemy_steals", &options_pack_t::randomize_enemy_steals },
    option_t{ "randomize_enemy_bribes", &options_pack_t::randomize_enemy_bribes },
    option_t{ "randomize_enemy_gear_drops", &options_pack_t::randomize_enemy_gear_drops },
    option_t{ "randomize_enemy_stats", &options_pack_t::randomize_enemy_stats },
    option_t{ "randomize_enemy_stats_defensive", &options_pack_t::randomize_enemy_stats_defensive },
    option_t{ "randomize_enemy_stats_shuffle", &options_pack_t::randomize_enemy_stats_shuffle },
    option_t{ "randomize_item_shops", &options_pack_t::randomize_item_shops },
    option_t{ "randomize_gear_shops", &options_pack_t::randomize_gear_shops },
    option_t{ "randomize_item_shop_prices", &options_pack_t::randomize_item_shop_prices },
    option_t{ "randomize_gear_shop_prices", &options_pack_t::randomize_gear_shop_prices },
    option_t{ "ensure_shops_sell_spheres", &options_pack_t::ensure_shops_sell_spheres },
    option_t{ "randomize_field_items", &options_pack_t::randomize_field_items },
    option_t{ "randomize_gear_abilities", &options_pack_t::randomize_gear_abilities },
    option_t{ "randomize_weapon_crit", &options_pack_t::randomize_weapon_crit },
    option_t{ "randomize_weapon_attack_power", &options_pack_t::randomize_weapon_attack_power },
    option_t{ "randomize_weapon_damage_formula", &options_pack_t::randomize_weapon_damage_formula },
    option_t{ "randomize_player_stats", &options_pack_t::randomize_player_stats },
    option_t{ "randomize_aeon_stat_scaling", &options_pack_t::randomize_aeon_stat_scaling },
    option_t{ "randomize_aeon_base_stats", &options_pack_t::randomize_aeon_base_stats },
    option_t{ "shuffle_player_stats", &options_pack_t::shuffle_player_stats },
    option_t{ "shuffle_aeon_stat_scaling", &options_pack_t::shuffle_aeon_stat_scaling },
    option_t{ "shuffle_aeon_base_stats", &options_pack_t::shuffle_aeon_base_stats },
    option_t{ "poison_is_deadly", &options_pack_t::poison_is_deadly },
    option_t{ "randomize_starting_overdrive_mode",
              &options_pack_t::randomize_starting_overdrive_mode },
    option_t{ "randomize_enemy_elemental_affinities",
              &options_pack_t::randomize_enemy_elemental_affinities },
    option_t{ "randomize_enemy_abilities", &options_pack_t::randomize_enemy_abilities },
    option_t{ "enemies_use_items", &options_pack_t::enemies_use_items },
    option_t{ "enemies_summon", &options_pack_t::enemies_summon },
    option_t{ "necromancy", &options_pack_t::necromancy },
    option_t{ "randomize_encounters", &options_pack_t::randomize_encounters },
    option_t{ "shuffle_sphere_grid", &options_pack_t::shuffle_sphere_grid },
    option_t{ "randomize_sphere_grid_true", &options_pack_t::randomize_sphere_grid_true },
    option_t{ "randomize_sphere_grid", &options_pack_t::randomize_sphere_grid },
    option_t{ "empty_sphere_grid", &options_pack_t::empty_sphere_grid },
    option_t{ "fill_sphere_grid", &options_pack_t::fill_sphere_grid },
    option_t{ "remove_sphere_grid_locks", &options_pack_t::remove_sphere_grid_locks },
    option_t{ "upgrade_sphere_nodes", &options_pack_t::upgrade_sphere_nodes },
    option_t{ "downgrade_sphere_nodes", &options_pack_t::downgrade_sphere_nodes },
    option_t{ "swap_random_stats", &options_pack_t::swap_random_stats },
    option_t{ "scale_encounter_stats", &options_pack_t::scale_encounter_stats },
    option_t{ "randomize_key_items", &options_pack_t::randomize_key_items },
    option_t{ "randomize_celestials", &options_pack_t::randomize_celestials },
    option_t{ "randomize_brotherhood", &options_pack_t::randomize_brotherhood },
    option_t{ "randomize_customization_items", &options_pack_t::randomize_customization_items },
    option_t{ "randomize_aeon_stat_items", &options_pack_t::randomize_aeon_stat_items },
    option_t{ "keep_things_sane", &options_pack_t::keep_things_sane },
    option_t{ "fahrenheit", &options_pack_t::fahrenheit },
  };
}

void writeRunInfo( const options_pack_t& options )
{
  std::ofstream out( OUTPUT_FOLDER + RUN_INFO_FILE, std::ios::trunc );
  out << NAME << " " << VERSION << ", built " << __DATE__ << " " << __TIME__ << "\n";
  out << "seed: " << options.seed_text << " (" << options.seed << ")\n";
  out << "options on:";
  for (const auto& [ name, flag ] : OPTIONS)
    if (options.*flag)
      out << " " << name;
  out << "\n";
  out.close();
  if (!out)
    throw std::runtime_error( "could not write " + OUTPUT_FOLDER + RUN_INFO_FILE );
}
