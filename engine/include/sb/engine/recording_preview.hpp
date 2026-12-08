#pragma once

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sb/audio_file.hpp"

namespace sb::engine {

// The browser plays a stereo PCM copy of the last take. The export can use any recorder format.
struct RecordingPreview {
    std::filesystem::path file;
    std::string id;
    std::vector<int> waveform;  // published with ready, normalized peak per time bucket
    std::atomic<bool> ready{false};
    ~RecordingPreview();
};

std::shared_ptr<RecordingPreview> create_recording_preview();
std::unique_ptr<AudioFileWriter> preview_writer(std::unique_ptr<AudioFileWriter> output,
                                                std::shared_ptr<RecordingPreview> preview);

}  // namespace sb::engine
