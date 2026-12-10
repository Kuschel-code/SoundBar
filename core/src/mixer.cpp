#include "sb/mixer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "sb/rt.hpp"

namespace sb {

namespace {
constexpr std::uint64_t kLoading = std::numeric_limits<std::uint64_t>::max();

template <typename T>
std::unique_ptr<std::atomic<T>[]> atomics(std::size_t n, T v) {
    auto a = std::make_unique<std::atomic<T>[]>(n);
    for (std::size_t i = 0; i < n; ++i) a[i].store(v, std::memory_order_relaxed);
    return a;
}
}  // namespace

struct StripState {
    int channels = 2;
    std::atomic<float> gain_db{0.0f};
    std::atomic<bool> removed{false};
    std::atomic<bool> mute{false}, solo{false}, mono{false};
    std::unique_ptr<std::atomic<bool>[]> route;       // per bus
    std::unique_ptr<std::atomic<float>[]> layer_db;   // per bus
    std::unique_ptr<std::atomic<bool>[]> layer_post;  // per bus
    std::unique_ptr<PeakMeter[]> meters;              // per channel
    PeakMeter input_peak, pre_fader_peak;
    dsp::StripDspParams dsp;
    // Mix-thread state
    dsp::StripChain chain;
    LinearSmoother fader;
    std::vector<LinearSmoother> sends;  // per bus: route × layer
    std::vector<float> pre, post;       // max_block × channels
};

struct BusState {
    int channels = 2;
    std::atomic<float> gain_db{0.0f};
    std::atomic<bool> removed{false};
    std::atomic<bool> mute{false};
    std::atomic<int> mono{0};
    std::unique_ptr<PeakMeter[]> meters;
    dsp::BusDspParams dsp;
    dsp::BusChain chain;
    LinearSmoother fader;
    std::vector<float> sum;  // max_block × channels
};

struct Mixer::Program {
    std::uint64_t generation = 0;
    int max_block = 1024;
    int ramp = 480;
    dsp::FxParams fx;
    dsp::Reverb reverb;
    dsp::MultiTap delay;
    dsp::MultibandComp mbcomp;
    std::vector<float> rev_in, dly_in, rev_out, dly_out;  // max_block × 2
    std::array<std::atomic<int>, 64> composite{};
    std::atomic<bool> composite_post{false};
    std::vector<std::pair<std::size_t, int>> input_channels;
    std::vector<std::unique_ptr<StripState>> strips;
    std::vector<std::unique_ptr<BusState>> buses;
};

Mixer::Mixer() = default;
Mixer::~Mixer() = default;

void Mixer::configure(const MixerLayout& layout) {
    std::lock_guard<std::mutex> lock(control_mutex_);
    auto p = std::make_unique<Program>();
    p->generation = ++generation_;
    p->max_block = std::clamp(layout.max_block, 16, 1 << 16);
    p->ramp = std::max(0, static_cast<int>(std::lround(layout.sample_rate * layout.smooth_ms / 1000.0)));
    const std::size_t nb = layout.bus_channels.size();
    const Program* old = owned_.get();
    if (old != nullptr) p->fx.copy_from(old->fx);
    p->reverb.prepare(layout.sample_rate);
    p->delay.prepare(layout.sample_rate);
    p->mbcomp.prepare(layout.sample_rate);
    for (auto* v : {&p->rev_in, &p->dly_in, &p->rev_out, &p->dly_out}) v->assign(static_cast<std::size_t>(p->max_block * 2), 0.0f);

    for (std::size_t b = 0; b < nb; ++b) {
        auto bs = std::make_unique<BusState>();
        bs->channels = std::clamp(layout.bus_channels[b], 1, 64);
        bs->meters = std::make_unique<PeakMeter[]>(static_cast<std::size_t>(bs->channels));
        bs->sum.assign(static_cast<std::size_t>(p->max_block * bs->channels), 0.0f);
        bs->dsp.eq.link.store(false);
        if (old != nullptr && b < old->buses.size()) {
            const BusState& o = *old->buses[b];
            bs->gain_db.store(o.gain_db.load());
            bs->removed.store(o.removed.load());
            bs->mute.store(o.mute.load());
            bs->mono.store(o.mono.load());
            bs->dsp.copy_from(o.dsp);
        }
        bs->chain.prepare(layout.sample_rate, bs->channels, 1000.0);
        const float g = bs->mute.load() ? 0.0f : db_to_gain(bs->gain_db.load());
        bs->fader.reset(g);
        p->buses.push_back(std::move(bs));
    }
    for (std::size_t s = 0; s < layout.strip_channels.size(); ++s) {
        auto st = std::make_unique<StripState>();
        st->channels = std::clamp(layout.strip_channels[s], 1, 64);
        st->route = atomics<bool>(nb, false);
        st->layer_db = atomics<float>(nb, 0.0f);
        st->layer_post = atomics<bool>(nb, true);
        st->meters = std::make_unique<PeakMeter[]>(static_cast<std::size_t>(st->channels));
        st->pre.assign(static_cast<std::size_t>(p->max_block * st->channels), 0.0f);
        st->post.assign(st->pre.size(), 0.0f);
        st->sends.resize(nb);
        if (old != nullptr && s < old->strips.size()) {
            const StripState& o = *old->strips[s];
            st->gain_db.store(o.gain_db.load());
            st->removed.store(o.removed.load());
            st->mute.store(o.mute.load());
            st->solo.store(o.solo.load());
            st->mono.store(o.mono.load());
            for (std::size_t b = 0; b < nb && b < old->buses.size(); ++b) {
                st->route[b].store(o.route[b].load());
                st->layer_db[b].store(o.layer_db[b].load());
                st->layer_post[b].store(o.layer_post[b].load());
            }
            st->dsp.copy_from(o.dsp);
        }
        st->chain.prepare(layout.sample_rate, st->channels);
        st->fader.reset(st->mute.load() ? 0.0f : db_to_gain(st->gain_db.load()));
        for (std::size_t b = 0; b < nb; ++b)
            st->sends[b].reset(st->route[b].load() ? db_to_gain(st->layer_db[b].load()) : 0.0f);
        for (int c = 0; c < st->channels; ++c) p->input_channels.emplace_back(s, c);
        p->strips.push_back(std::move(st));
    }

    layout_ = layout;
    Program* raw = p.get();
    current_.store(raw, std::memory_order_release);
    if (owned_) retired_.push_back(std::move(owned_));
    owned_ = std::move(p);
}

void Mixer::collect_garbage() {
    std::lock_guard<std::mutex> lock(control_mutex_);
    const std::uint64_t active = rt_active_.load(std::memory_order_acquire);
    if (active == kLoading) return;
    retired_.erase(std::remove_if(retired_.begin(), retired_.end(),
                                  [&](const std::unique_ptr<Program>& p) { return p->generation != active; }),
                   retired_.end());
}

namespace {
void apply_composite(const Mixer::Program& p, float* output, int frames, int channels) {
    const bool post = p.composite_post.load(std::memory_order_relaxed);
    for (int c = 0; c < channels && c < static_cast<int>(p.composite.size()); ++c) {
        const int from = p.composite[static_cast<std::size_t>(c)].load(std::memory_order_relaxed);
        if (from <= 0 || static_cast<std::size_t>(from) > p.input_channels.size()) continue;
        const auto [strip, channel] = p.input_channels[static_cast<std::size_t>(from - 1)];
        const auto& input = *p.strips[strip];
        const float* samples = post ? input.post.data() : input.pre.data();
        for (int i = 0; i < frames; ++i) output[i * channels + c] = samples[i * input.channels + channel];
    }
}
}  // namespace

void Mixer::patch_composite(float* interleaved, int frames, int channels) const {
    // The engine prepares structural changes with its audio devices stopped.
    if (const auto* p = current()) apply_composite(*p, interleaved, std::min(frames, p->max_block), channels);
}

void Mixer::set_composite_source(int channel, int source) {
    if (auto* p = current(); p && channel >= 0 && channel < static_cast<int>(p->composite.size()))
        p->composite[static_cast<std::size_t>(channel)].store(source, std::memory_order_relaxed);
}

void Mixer::set_composite_post(bool post) {
    if (auto* p = current()) p->composite_post.store(post, std::memory_order_relaxed);
}

void Mixer::process(const float* const* strip_in, float* const* bus_out, int frames, const StripInsert* insert) {
    rt_active_.store(kLoading, std::memory_order_seq_cst);
    Program* p = current_.load(std::memory_order_seq_cst);
    if (p == nullptr) {
        rt_active_.store(0, std::memory_order_release);
        return;
    }
    rt_active_.store(p->generation, std::memory_order_seq_cst);

    const std::size_t nb = p->buses.size();
    const int ovr = ramp_override_.load(std::memory_order_relaxed);
    const int ramp = ovr >= 0 ? ovr : p->ramp;  // a scene crossfade stretches all level changes
    bool any_solo = false;
    for (const auto& s : p->strips) any_solo = any_solo || (!s->removed.load(std::memory_order_relaxed) && s->solo.load(std::memory_order_relaxed));

    bool fx_used = false, ext_used = false;
    for (const auto& s : p->strips) {
        fx_used = fx_used || s->dsp.send_reverb.load(std::memory_order_relaxed) > 0 || s->dsp.send_delay.load(std::memory_order_relaxed) > 0;
        ext_used = ext_used || s->dsp.send_ext[0].load(std::memory_order_relaxed) > 0 || s->dsp.send_ext[1].load(std::memory_order_relaxed) > 0;
    }
    for (int x = 0; x < 2; ++x)
        if (ext_send_[static_cast<std::size_t>(x)].size() < static_cast<std::size_t>(2 * p->max_block))
            ext_send_[static_cast<std::size_t>(x)].assign(static_cast<std::size_t>(2 * p->max_block), 0.0f);  // first call only

    int done = 0;
    while (done < frames) {
        const int n = std::min(frames - done, p->max_block);
        for (auto& b : p->buses) std::fill(b->sum.begin(), b->sum.begin() + static_cast<std::ptrdiff_t>(n * b->channels), 0.0f);
        if (fx_used) {
            std::fill(p->rev_in.begin(), p->rev_in.begin() + 2 * n, 0.0f);
            std::fill(p->dly_in.begin(), p->dly_in.begin() + 2 * n, 0.0f);
        }
        for (auto& e : ext_send_) std::fill(e.begin(), e.begin() + 2 * n, 0.0f);

        for (std::size_t si = 0; si < p->strips.size(); ++si) {
            StripState& s = *p->strips[si];
            const int ch = s.channels;
            if (s.removed.load(std::memory_order_relaxed)) {
                std::fill_n(s.pre.data(), n * ch, 0.0f);
                std::fill_n(s.post.data(), n * ch, 0.0f);
                continue;
            }
            const float* in = strip_in != nullptr ? strip_in[si] : nullptr;
            const bool audible = !s.mute.load(std::memory_order_relaxed) && (!any_solo || s.solo.load(std::memory_order_relaxed));
            s.fader.set_target(audible ? db_to_gain(s.gain_db.load(std::memory_order_relaxed)) : 0.0f, ramp);
            bool any_send = false;
            for (std::size_t b = 0; b < nb; ++b) {
                const bool on = s.route[b].load(std::memory_order_relaxed);
                s.sends[b].set_target(on ? db_to_gain(s.layer_db[b].load(std::memory_order_relaxed)) : 0.0f, ramp);
                any_send = any_send || on || !s.sends[b].settled() || s.sends[b].current() != 0.0f;
            }
            const bool mono = s.mono.load(std::memory_order_relaxed) && ch >= 2;

            // Pre-fader signal (input, optional mono sum) and post-fader signal with meters.
            float* pre = s.pre.data();
            float* post = s.post.data();
            if (in == nullptr) {
                std::fill(pre, pre + n * ch, 0.0f);
            } else {
                std::memcpy(pre, in + static_cast<std::ptrdiff_t>(done) * ch, static_cast<std::size_t>(n * ch) * sizeof(float));
                float peak = 0.0f;
                for (int i = 0; i < n * ch; ++i) peak = std::max(peak, std::fabs(pre[i]));
                s.input_peak.update(peak);
            }
            if (mono)
                for (int i = 0; i < n; ++i) {
                    float* f = pre + i * ch;
                    const float m = 0.5f * (f[0] + f[1]);
                    f[0] = f[1] = m;
                }
            float duck_trigger = -144.0f;
            if (s.dsp.tools.duck_on.load(std::memory_order_relaxed)) {
                const int src = s.dsp.tools.duck_source.load(std::memory_order_relaxed);
                if (src >= 0 && src < static_cast<int>(p->strips.size()) && src != static_cast<int>(si))
                    duck_trigger = p->strips[static_cast<std::size_t>(src)]->chain.level_db();
            }
            if (insert) insert->process(insert->context, si, false, pre, n, ch);
            s.chain.pre_fader(s.dsp, pre, n, ch, duck_trigger);
            if (insert) insert->process(insert->context, si, true, pre, n, ch);
            float pre_peak = 0.0f;
            for (int i = 0; i < n; ++i) {
                const float g = s.fader.next();
                for (int c = 0; c < ch; ++c) {
                    const float sample = pre[i * ch + c];
                    pre_peak = std::max(pre_peak, std::fabs(sample));
                    post[i * ch + c] = sample * g;
                }
            }
            s.pre_fader_peak.update(pre_peak);
            s.chain.post_fader(s.dsp, post, n, ch);
            if (fx_used) {
                // FX sends: 0 … 10 → linear 0 … 1 into the stereo effect inputs.
                const float sr = s.dsp.send_reverb.load(std::memory_order_relaxed) / 10.0f;
                const float sd = s.dsp.send_delay.load(std::memory_order_relaxed) / 10.0f;
                const float* rsrc = s.dsp.post_reverb.load(std::memory_order_relaxed) ? post : pre;
                const float* dsrc = s.dsp.post_delay.load(std::memory_order_relaxed) ? post : pre;
                for (int i = 0; i < n; ++i) {
                    const int r = ch > 1 ? 1 : 0;
                    if (sr > 0) {
                        p->rev_in[static_cast<std::size_t>(2 * i)] += rsrc[i * ch] * sr;
                        p->rev_in[static_cast<std::size_t>(2 * i + 1)] += rsrc[i * ch + r] * sr;
                    }
                    if (sd > 0) {
                        p->dly_in[static_cast<std::size_t>(2 * i)] += dsrc[i * ch] * sd;
                        p->dly_in[static_cast<std::size_t>(2 * i + 1)] += dsrc[i * ch + r] * sd;
                    }
                }
            }
            if (ext_used)
                for (std::size_t x = 0; x < 2; ++x) {
                    const float g = s.dsp.send_ext[x].load(std::memory_order_relaxed) / 10.0f;
                    if (g <= 0) continue;
                    const float* src = s.dsp.post_ext[x].load(std::memory_order_relaxed) ? post : pre;
                    float* e = ext_send_[x].data();
                    const int r = ch > 1 ? 1 : 0;
                    for (int i = 0; i < n; ++i) {
                        e[2 * i] += src[i * ch] * g;
                        e[2 * i + 1] += src[i * ch + r] * g;
                    }
                }
            for (int c = 0; c < ch; ++c) {
                float peak = 0;
                for (int i = 0; i < n; ++i) peak = std::max(peak, std::fabs(post[i * ch + c]));
                s.meters[static_cast<std::size_t>(c)].update(peak);
            }
            if (!any_send) continue;

            for (std::size_t b = 0; b < nb; ++b) {
                LinearSmoother& send = s.sends[b];
                if (send.settled() && send.current() == 0.0f) continue;
                BusState& bus = *p->buses[b];
                const int bch = bus.channels;
                const float* src = s.layer_post[b].load(std::memory_order_relaxed) ? post : pre;
                float* dst = bus.sum.data();
                for (int i = 0; i < n; ++i) {
                    const float g = send.next();
                    const float* f = src + i * ch;
                    float* o = dst + i * bch;
                    if (ch == 1) {
                        o[0] += f[0] * g;
                        if (bch > 1) o[1] += f[0] * g;
                    } else {
                        const int m = std::min(ch, bch);
                        for (int c = 0; c < m; ++c) o[c] += f[c] * g;
                    }
                }
            }
        }

        if (fx_used) {
            p->reverb.process(p->fx, p->rev_in.data(), p->rev_out.data(), n);
            if (p->fx.dly_mode.load(std::memory_order_relaxed) == 1) p->mbcomp.process(p->fx, p->dly_in.data(), p->dly_out.data(), n);
            else p->delay.process(p->fx, p->dly_in.data(), p->dly_out.data(), n);
        }
        for (std::size_t bi = 0; bi < nb; ++bi) {
            BusState& bus = *p->buses[bi];
            const int bch = bus.channels;
            if (bus.removed.load(std::memory_order_relaxed)) {
                if (bus_out && bus_out[bi]) std::fill_n(bus_out[bi] + static_cast<std::ptrdiff_t>(done) * bch, n * bch, 0.0f);
                continue;
            }
            if (fx_used) {
                const float rr = bus.dsp.ret_reverb.load(std::memory_order_relaxed) / 10.0f;
                const float rd = bus.dsp.ret_delay.load(std::memory_order_relaxed) / 10.0f;
                if (rr > 0 || rd > 0)
                    for (int i = 0; i < n; ++i) {
                        float* f = bus.sum.data() + i * bch;
                        const float l = p->rev_out[static_cast<std::size_t>(2 * i)] * rr + p->dly_out[static_cast<std::size_t>(2 * i)] * rd;
                        const float r = p->rev_out[static_cast<std::size_t>(2 * i + 1)] * rr + p->dly_out[static_cast<std::size_t>(2 * i + 1)] * rd;
                        f[0] += l;
                        if (bch > 1) f[1] += r;
                    }
            }
            for (std::size_t x = 0; x < 2; ++x) {
                const float g = bus.dsp.ret_ext[x].load(std::memory_order_relaxed) / 10.0f;
                const int avail = std::min(ext_ret_frames_[x] - done, n);
                if (g <= 0 || avail <= 0) continue;
                const float* e = ext_ret_[x].data() + 2 * done;
                for (int i = 0; i < avail; ++i) {
                    float* f = bus.sum.data() + i * bch;
                    f[0] += e[2 * i] * g;
                    if (bch > 1) f[1] += e[2 * i + 1] * g;
                }
            }
            if (bus.dsp.mode.load(std::memory_order_relaxed) == static_cast<int>(dsp::BusMode::composite))
                apply_composite(*p, bus.sum.data(), n, bch);
            bus.fader.set_target(bus.mute.load(std::memory_order_relaxed) ? 0.0f : db_to_gain(bus.gain_db.load(std::memory_order_relaxed)), ramp);
            const int mono = bus.mono.load(std::memory_order_relaxed);
            float* sum = bus.sum.data();
            for (int i = 0; i < n; ++i) {
                const float g = bus.fader.next();
                float* f = sum + i * bch;
                if (bch >= 2 && mono == static_cast<int>(BusMono::mono)) {
                    const float m = 0.5f * (f[0] + f[1]);
                    f[0] = f[1] = m;
                } else if (bch >= 2 && mono == static_cast<int>(BusMono::swap)) {
                    std::swap(f[0], f[1]);
                }
                for (int c = 0; c < bch; ++c) f[c] *= g;
            }
            bus.chain.process(bus.dsp, sum, n, bch);
            for (int c = 0; c < bch; ++c) {
                float peak = 0;
                for (int i = 0; i < n; ++i) peak = std::max(peak, std::fabs(sum[i * bch + c]));
                bus.meters[static_cast<std::size_t>(c)].update(peak);
            }
            if (bus_out != nullptr && bus_out[bi] != nullptr)
                std::memcpy(bus_out[bi] + static_cast<std::ptrdiff_t>(done) * bch, sum, static_cast<std::size_t>(n * bch) * sizeof(float));
        }
        done += n;
    }
    rt_active_.store(0, std::memory_order_release);
}

namespace {
template <typename F>
void with_strip(Mixer::Program* p, int s, F f) {
    if (p != nullptr && s >= 0 && static_cast<std::size_t>(s) < p->strips.size()) f(*p->strips[static_cast<std::size_t>(s)]);
}
template <typename F>
void with_bus(Mixer::Program* p, int b, F f) {
    if (p != nullptr && b >= 0 && static_cast<std::size_t>(b) < p->buses.size()) f(*p->buses[static_cast<std::size_t>(b)]);
}
}  // namespace

void Mixer::set_strip_removed(int s, bool removed) { with_strip(current(), s, [&](StripState& x) { x.removed.store(removed); }); }
void Mixer::set_bus_removed(int b, bool removed) { if (b != 0) with_bus(current(), b, [&](BusState& x) { x.removed.store(removed); }); }

void Mixer::set_strip_gain(int s, float db) { with_strip(current(), s, [&](StripState& x) { x.gain_db.store(db); }); }
void Mixer::set_strip_mute(int s, bool on) { with_strip(current(), s, [&](StripState& x) { x.mute.store(on); }); }
void Mixer::set_strip_solo(int s, bool on) { with_strip(current(), s, [&](StripState& x) { x.solo.store(on); }); }
void Mixer::set_ext_return(int slot, const float* stereo, int frames) {
    if (slot < 0 || slot > 1) return;
    auto& r = ext_ret_[static_cast<std::size_t>(slot)];
    if (r.size() < static_cast<std::size_t>(2 * frames)) r.resize(static_cast<std::size_t>(2 * frames));  // grows once per size
    if (stereo != nullptr) std::memcpy(r.data(), stereo, static_cast<std::size_t>(2 * frames) * sizeof(float));
    ext_ret_frames_[static_cast<std::size_t>(slot)] = stereo != nullptr ? frames : 0;
}

void Mixer::set_strip_mono(int s, bool on) { with_strip(current(), s, [&](StripState& x) { x.mono.store(on); }); }
void Mixer::set_route(int s, int b, bool on) {
    Program* p = current();
    if (p == nullptr || b < 0 || static_cast<std::size_t>(b) >= p->buses.size()) return;
    with_strip(p, s, [&](StripState& x) { x.route[static_cast<std::size_t>(b)].store(on); });
}
void Mixer::set_layer(int s, int b, float db) {
    Program* p = current();
    if (p == nullptr || b < 0 || static_cast<std::size_t>(b) >= p->buses.size()) return;
    with_strip(p, s, [&](StripState& x) { x.layer_db[static_cast<std::size_t>(b)].store(db); });
}
void Mixer::set_layer_post(int s, int b, bool post) {
    Program* p = current();
    if (p == nullptr || b < 0 || static_cast<std::size_t>(b) >= p->buses.size()) return;
    with_strip(p, s, [&](StripState& x) { x.layer_post[static_cast<std::size_t>(b)].store(post); });
}
void Mixer::set_bus_gain(int b, float db) { with_bus(current(), b, [&](BusState& x) { x.gain_db.store(db); }); }
void Mixer::set_bus_mute(int b, bool on) { with_bus(current(), b, [&](BusState& x) { x.mute.store(on); }); }
void Mixer::set_bus_mono(int b, BusMono mode) { with_bus(current(), b, [&](BusState& x) { x.mono.store(static_cast<int>(mode)); }); }

dsp::StripDspParams* Mixer::strip_dsp(int s) {
    dsp::StripDspParams* r = nullptr;
    with_strip(current(), s, [&](StripState& x) { r = &x.dsp; });
    return r;
}
dsp::BusDspParams* Mixer::bus_dsp(int b) {
    dsp::BusDspParams* r = nullptr;
    with_bus(current(), b, [&](BusState& x) { r = &x.dsp; });
    return r;
}
dsp::FxParams* Mixer::fx() {
    Program* p = current();
    return p != nullptr ? &p->fx : nullptr;
}

float Mixer::strip_gain_reduction_db(int s) {
    float r = 0;
    with_strip(current(), s, [&](StripState& x) { r = x.chain.comp().gain_reduction_db(); });
    return r;
}

float Mixer::strip_lufs(int s, bool short_term) {
    float r = -144.0f;
    with_strip(current(), s, [&](StripState& x) { r = short_term ? x.chain.lufs_short_term() : x.chain.lufs_momentary(); });
    return r;
}

float Mixer::bus_lufs(int b, bool short_term) {
    float r = -144.0f;
    with_bus(current(), b, [&](BusState& x) { r = short_term ? x.chain.lufs_short_term() : x.chain.lufs_momentary(); });
    return r;
}

float Mixer::take_strip_peak(int s, int ch) {
    float v = 0;
    with_strip(current(), s, [&](StripState& x) {
        if (ch >= 0 && ch < x.channels) v = x.meters[static_cast<std::size_t>(ch)].take();
    });
    return v;
}
float Mixer::take_strip_input_peak(int s) {
    float peak = 0.0f;
    with_strip(current(), s, [&](StripState& strip) { peak = strip.input_peak.take(); });
    return peak;
}
float Mixer::take_strip_pre_fader_peak(int s) {
    float peak = 0.0f;
    with_strip(current(), s, [&](StripState& strip) { peak = strip.pre_fader_peak.take(); });
    return peak;
}
float Mixer::take_bus_peak(int b, int ch) {
    float v = 0;
    with_bus(current(), b, [&](BusState& x) {
        if (ch >= 0 && ch < x.channels) v = x.meters[static_cast<std::size_t>(ch)].take();
    });
    return v;
}

}  // namespace sb
