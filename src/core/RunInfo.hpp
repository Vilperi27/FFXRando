#pragma once
#include "Data.hpp"

// Lists the build, seed and options in output/ffxrando_run.txt; the hook copies it into its log.
void writeRunInfo( const options_pack_t& options );
