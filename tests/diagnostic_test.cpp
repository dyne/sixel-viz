#include "gallery.hpp"

#include <array>
#include <stdexcept>

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::array files{std::filesystem::path{argv[1]}};
  const si::SixelSink sink{
    [](std::span<const char>) -> std::size_t {
      throw std::runtime_error("write failed\ndetail\there");
    },
    [] { return true; }
  };
  return si::display_gallery(files, si::default_cell_size, sink);
}
