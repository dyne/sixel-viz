#pragma once

#include <iosfwd>

namespace si {

// Inspect the file contents and rewind the same stream for the decoder.
void check_media_type(std::istream& input);

}
