#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

#include "sb/mixer.hpp"
#include "sb/recorder.hpp"

namespace sb::engine {

struct RecordingConfig {
    enum class Source { bus, inputs, composite };
    Source source = Source::bus;
    std::vector<int> armed;
    int bus = 0, channels = 2, preroll_seconds = 0;
    bool multitrack = false;
};

// One cassette take and its optional input files. The control thread owns the plan and all file
// operations. The mix thread only writes to preallocated buffers and publishes the start boundary.
class RecordingCapture {
public:
    using WriterFactory = std::function<std::unique_ptr<AudioFileWriter>()>;
    RecordingCapture();
    ~RecordingCapture();
    void configure(const RecordingConfig& config, const MixerLayout& layout);
    bool start(const std::filesystem::path& base_file, std::unique_ptr<AudioFileWriter> preview_writer,
               const WriterFactory& stem_writer, SampleFormat format, std::string& error);
    void stop();
    bool recording() const { return primary_.recording(); }
    const Recorder& primary() const { return primary_; }
    const std::vector<std::filesystem::path>& files() const { return files_; }
    double preroll_seconds() const;
    void capture(const Mixer& mixer, const float* const* strips, float* const* buses, int frames);

private:
    struct Plan;
    void pause_capture();

    Recorder primary_;
    std::unique_ptr<Plan> plan_;
    std::atomic<Plan*> active_plan_{nullptr};
    std::atomic<int> in_capture_{0};
    std::vector<std::filesystem::path> files_;
};

}  // namespace sb::engine
