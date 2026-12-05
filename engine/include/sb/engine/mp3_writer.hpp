#pragma once
// MP3 through Windows Media Foundation (the MP3 encoder ships with Windows 10/11). Other systems: nullptr.
#include <memory>

#include "sb/audio_file.hpp"

namespace sb::engine {
std::unique_ptr<AudioFileWriter> make_mp3_writer(int kbps);
}
