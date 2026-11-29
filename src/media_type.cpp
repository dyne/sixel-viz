#include "media_type.hpp"

#include <magic.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace si {
namespace {

namespace fs = std::filesystem;

fs::path executable_path() {
#ifdef _WIN32
  // Use the wide API so the release can be installed under a Unicode path.
  std::wstring path(32768, L'\0');
  const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  if (!length || length >= path.size()) return {};
  path.resize(length);
  return path;
#elif defined(__APPLE__)
  std::uint32_t size = 0;
  if (_NSGetExecutablePath(nullptr, &size) != -1 || size == 0) return {};
  std::vector<char> path(size);
  if (_NSGetExecutablePath(path.data(), &size) != 0) return {};
  std::error_code error;
  const auto resolved = fs::canonical(path.data(), error);
  return error ? fs::path(path.data()) : resolved;
#elif defined(__linux__)
  std::error_code error;
  return fs::read_symlink("/proc/self/exe", error);
#else
  return {};
#endif
}

class MediaMagic {
public:
  MediaMagic() : handle_(magic_open(MAGIC_MIME_TYPE | MAGIC_ERROR), magic_close) {
    if (!handle_) throw std::runtime_error("could not initialize libmagic");
    const auto executable = executable_path();
    if (!executable.empty()) {
      std::ifstream file(executable.parent_path() / "si-magic.mgc", std::ios::binary | std::ios::ate);
      if (file) {
        const auto size = static_cast<std::streamoff>(file.tellg());
        if (size <= 0 || static_cast<std::uintmax_t>(size) > database_.max_size() ||
            size > std::numeric_limits<std::streamsize>::max()) {
          throw std::runtime_error("invalid bundled libmagic database size");
        }
        database_.resize(static_cast<std::size_t>(size));
        if (!file.seekg(0) || !file.read(database_.data(), static_cast<std::streamsize>(size))) {
          throw std::runtime_error("could not read bundled libmagic database");
        }
        void* buffer = database_.data();
        auto length = database_.size();
        if (magic_load_buffers(handle_.get(), &buffer, &length, 1) != 0) {
          throw_error("could not load bundled libmagic database");
        }
        return;
      }
    }
    if (magic_load(handle_.get(), nullptr) != 0) throw_error("could not load libmagic database");
  }

  std::string_view mime_type(std::span<const unsigned char> bytes) {
    const char* mime = magic_buffer(handle_.get(), bytes.data(), bytes.size());
    if (!mime) throw_error("could not detect media type");
    return mime;
  }

private:
  [[noreturn]] void throw_error(std::string message) const {
    if (const char* detail = magic_error(handle_.get())) message += ": " + std::string(detail);
    throw std::runtime_error(message);
  }

  // libmagic needs the loaded bytes until magic_close().
  std::vector<char> database_;
  std::unique_ptr<magic_set, decltype(&magic_close)> handle_;
};

bool annex_b_h264(std::span<const unsigned char> bytes) {
  // Older databases classify some raw Annex B streams as octet-stream.
  // Require both a sequence and a picture parameter set in the file header.
  bool saw_sequence = false;
  for (std::size_t i = 0; i + 3 < bytes.size(); ++i) {
    if (bytes[i] != 0 || bytes[i + 1] != 0 || bytes[i + 2] != 1) continue;
    const auto nal = bytes[i + 3];
    if ((nal & 0x80) || !(nal & 0x60)) continue;
    if ((nal & 0x1f) == 7) saw_sequence = true;
    if (saw_sequence && (nal & 0x1f) == 8) return true;
  }
  return false;
}

}

void check_media_type(std::istream& input) {
  std::array<unsigned char, 64 * 1024> header;
  input.read(reinterpret_cast<char*>(header.data()), header.size());
  const auto count = input.gcount();
  if (input.bad() || (input.fail() && !input.eof())) throw std::runtime_error("could not read media header");
  input.clear();
  if (!input.seekg(0)) throw std::runtime_error("could not rewind media input");

  static thread_local MediaMagic magic;
  const auto bytes = std::span(header.data(), static_cast<std::size_t>(count));
  const auto mime = magic.mime_type(bytes);
  // These container types can carry video even when their MIME type is generic.
  if (mime.starts_with("image/") || mime.starts_with("video/") ||
      mime == "application/ogg" || mime == "application/mxf" || mime == "application/vnd.ms-asf" ||
      (mime == "application/octet-stream" && annex_b_h264(bytes))) {
    return;
  }
  throw std::runtime_error("unsupported media type " + std::string(mime) + " (expected an image or video)");
}

}
