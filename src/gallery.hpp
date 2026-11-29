#pragma once

#include "sixel.hpp"
#include "terminal.hpp"

#include <filesystem>
#include <span>
#include <string_view>

namespace si {

void report_diagnostic(std::string_view message);

int display_gallery(std::span<const std::filesystem::path> paths,
                    Dimensions cell_size, const SixelSink& sink);
int display_interactive_gallery(std::span<const std::filesystem::path> paths,
                                Dimensions cell_size, bool force_sixel);

}
