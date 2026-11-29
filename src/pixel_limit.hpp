#pragma once

#include <cstddef>
#include <stdexcept>

namespace si {

// Applies to one decoded frame or output raster, including aspect-ratio scaling.
inline constexpr std::size_t max_frame_pixels = 64'000'000;

inline void check_pixel_limit(std::size_t width, std::size_t height) {
  if (height && width > max_frame_pixels / height) {
    throw std::runtime_error("image exceeds the 64 megapixel limit");
  }
}

}
