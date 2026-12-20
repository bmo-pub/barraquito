#pragma once

// rapidyaml under private names, so that a program can link its own rapidyaml next to Barraquito.
// The only file that includes ryml_all.hpp.
#define c4 bq_c4
#define ryml bq_ryml
#define fast_float bq_fast_float

#include <ryml_all.hpp>
