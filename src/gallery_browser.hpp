#pragma once

#include "sixel.hpp"
#include "terminal.hpp"

#include <filesystem>
#include <span>

namespace si {

using ThumbnailRenderer = void (*)(const std::filesystem::path&, Dimensions, const SixelSink&);

void browse_gallery(std::span<const std::filesystem::path> paths, Dimensions cell_size,
                    bool force_sixel, ThumbnailRenderer render);

}
