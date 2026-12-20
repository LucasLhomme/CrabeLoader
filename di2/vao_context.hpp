#pragma once
#include "mod_catalog.hpp"
#include <cstdint>
void installDi2VaoContext(const std::filesystem::path& game,Di2ModLog log);
extern thread_local unsigned di2VaoRequest;
