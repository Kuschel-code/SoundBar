#include "sb/engine/midi_io.hpp"

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

#include <chrono>

namespace sb::engine {

#ifdef _WIN32
namespace {
std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n > 0 ? n - 1 : 0), '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}
void CALLBACK midi_in_proc(HMIDIIN, UINT msg, DWORD_PTR instance, DWORD_PTR p1, DWORD_PTR) {
    if (msg != MIM_DATA) return;
    auto* io = reinterpret_cast<MidiIo*>(instance);
    MidiMessage m;
    m.status = static_cast<std::uint8_t>(p1 & 0xFF);
    m.data1 = static_cast<std::uint8_t>((p1 >> 8) & 0x7F);
    m.data2 = static_cast<std::uint8_t>((p1 >> 16) & 0x7F);
    if (m.status >= 0x80 && m.status < 0xF0) io->push(m);
}
}  // namespace

struct MidiIo::Impl {
    HMIDIIN in = nullptr;
    HMIDIOUT out = nullptr;
};

std::vector<std::string> MidiIo::inputs() {
    std::vector<std::string> v;
    for (UINT i = 0; i < midiInGetNumDevs(); ++i) {
        MIDIINCAPSW caps{};
        if (midiInGetDevCapsW(i, &caps, sizeof caps) == MMSYSERR_NOERROR) v.push_back(narrow(caps.szPname));
    }
    return v;
}

std::vector<std::string> MidiIo::outputs() {
    std::vector<std::string> v;
    for (UINT i = 0; i < midiOutGetNumDevs(); ++i) {
        MIDIOUTCAPSW caps{};
        if (midiOutGetDevCapsW(i, &caps, sizeof caps) == MMSYSERR_NOERROR) v.push_back(narrow(caps.szPname));
    }
    return v;
}
#else
struct MidiIo::Impl {};
std::vector<std::string> MidiIo::inputs() { return {}; }
std::vector<std::string> MidiIo::outputs() { return {}; }
#endif

MidiIo::MidiIo() : impl_(std::make_unique<Impl>()) {}
MidiIo::~MidiIo() { close(); }

std::string MidiIo::open(const std::string& in_name, const std::string& out_name, Handler on_message) {
    close();
    handler_ = std::move(on_message);
    std::string err;
#ifdef _WIN32
    const auto ins = inputs();
    for (UINT i = 0; i < ins.size(); ++i) {
        if (in_name.empty() || ins[i] != in_name) continue;
        if (midiInOpen(&impl_->in, i, reinterpret_cast<DWORD_PTR>(&midi_in_proc), reinterpret_cast<DWORD_PTR>(this), CALLBACK_FUNCTION) ==
            MMSYSERR_NOERROR)
            midiInStart(impl_->in);
        else
            err += "MIDI input " + in_name + " could not be opened; ";
    }
    if (!in_name.empty() && impl_->in == nullptr && err.empty()) err += "MIDI input " + in_name + " not found; ";
    const auto outs = outputs();
    for (UINT i = 0; i < outs.size(); ++i) {
        if (out_name.empty() || outs[i] != out_name) continue;
        if (midiOutOpen(&impl_->out, i, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) err += "MIDI output " + out_name + " could not be opened; ";
    }
#else
    if (!in_name.empty() || !out_name.empty()) err = "MIDI is available on Windows only";
#endif
    running_.store(true);
    thread_ = std::thread([this] {
        MidiMessage m;
        while (running_.load()) {
            bool any = false;
            while (queue_.pop(m)) {
                any = true;
                if (handler_) handler_(m);
            }
            if (!any) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    return err;
}

void MidiIo::close() {
#ifdef _WIN32
    if (impl_ && impl_->in != nullptr) {
        midiInStop(impl_->in);
        midiInClose(impl_->in);
        impl_->in = nullptr;
    }
    if (impl_ && impl_->out != nullptr) {
        midiOutClose(impl_->out);
        impl_->out = nullptr;
    }
#endif
    running_.store(false);
    if (thread_.joinable()) thread_.join();
}

void MidiIo::send(const MidiMessage& m) {
#ifdef _WIN32
    if (impl_->out != nullptr) midiOutShortMsg(impl_->out, static_cast<DWORD>(m.status | (m.data1 << 8) | (m.data2 << 16)));
#else
    (void)m;
#endif
}

bool MidiIo::input_open() const {
#ifdef _WIN32
    return impl_->in != nullptr;
#else
    return false;
#endif
}

}  // namespace sb::engine
