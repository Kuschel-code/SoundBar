#include "sb/audio_file.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>

#include "sb/utf8.hpp"

namespace sb {
namespace {

void put16(std::vector<unsigned char>& b, std::uint32_t v) {
    b.push_back(static_cast<unsigned char>(v & 0xff));
    b.push_back(static_cast<unsigned char>((v >> 8) & 0xff));
}
void put32(std::vector<unsigned char>& b, std::uint32_t v) {
    put16(b, v & 0xffff);
    put16(b, v >> 16);
}
void put_be16(std::vector<unsigned char>& b, std::uint32_t v) {
    b.push_back(static_cast<unsigned char>((v >> 8) & 0xff));
    b.push_back(static_cast<unsigned char>(v & 0xff));
}
void put_be32(std::vector<unsigned char>& b, std::uint32_t v) {
    put_be16(b, v >> 16);
    put_be16(b, v & 0xffff);
}
void put_tag(std::vector<unsigned char>& b, const char* t) { b.insert(b.end(), t, t + 4); }

int bytes_per_sample(SampleFormat f) { return f == SampleFormat::pcm16 ? 2 : f == SampleFormat::pcm24 ? 3 : 4; }

std::FILE* open_file(const std::filesystem::path& p) {
#ifdef _WIN32
    return _wfopen(p.c_str(), L"wb+");
#else
    return std::fopen(p.c_str(), "wb+");
#endif
}

std::FILE* create(const std::filesystem::path& file, std::string& error) {
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
    std::FILE* f = open_file(file);
    if (f == nullptr) error = "cannot create " + path_to_utf8(file);
    return f;
}

std::int32_t to_int(float v, int bits) {
    const double c = std::clamp(static_cast<double>(v), -1.0, 1.0);
    const double scale = bits == 16 ? 32767.0 : 8388607.0;
    return static_cast<std::int32_t>(std::lrint(c * scale));
}

void patch(std::FILE* f, long pos, const std::vector<unsigned char>& v) {
    std::fseek(f, pos, SEEK_SET);
    std::fwrite(v.data(), 1, v.size(), f);
}

}  // namespace

SampleFormat sample_format_from(const std::string& bits) {
    if (bits == "16") return SampleFormat::pcm16;
    if (bits == "32f" || bits == "32") return SampleFormat::float32;
    return SampleFormat::pcm24;
}

// ─── WAV / BWF ───────────────────────────────────────────────────────────────

bool WavWriter::open(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error) {
    close();
    f_ = create(file, error);
    if (f_ == nullptr) return false;
    channels_ = std::max(1, channels);
    fmt_ = fmt;
    frames_ = 0;
    const int bps = bytes_per_sample(fmt);
    std::vector<unsigned char> h;
    put_tag(h, "RIFF");
    put32(h, 0);  // patched on close
    put_tag(h, "WAVE");
    if (bwf_) {
        // Broadcast Wave "bext" (EBU Tech 3285 v2): description, originator, date/time; the rest zero.
        std::vector<unsigned char> bext(602, 0);
        const char* desc = "SoundBar recording";
        std::memcpy(bext.data(), desc, std::strlen(desc));
        std::memcpy(bext.data() + 256, "SoundBar", 8);
        const std::time_t now = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        char date[11], time[9];
        std::strftime(date, sizeof date, "%Y-%m-%d", &tm);
        std::strftime(time, sizeof time, "%H:%M:%S", &tm);
        std::memcpy(bext.data() + 320, date, 10);
        std::memcpy(bext.data() + 330, time, 8);
        bext[346] = 2;  // version 2
        put_tag(h, "bext");
        put32(h, static_cast<std::uint32_t>(bext.size()));
        h.insert(h.end(), bext.begin(), bext.end());
    }
    put_tag(h, "fmt ");
    put32(h, 16);
    put16(h, fmt == SampleFormat::float32 ? 3 : 1);
    put16(h, static_cast<std::uint32_t>(channels_));
    put32(h, static_cast<std::uint32_t>(sample_rate));
    put32(h, static_cast<std::uint32_t>(sample_rate * channels_ * bps));
    put16(h, static_cast<std::uint32_t>(channels_ * bps));
    put16(h, static_cast<std::uint32_t>(bps * 8));
    put_tag(h, "data");
    data_size_pos_ = static_cast<long>(h.size());
    put32(h, 0);  // patched on close
    std::fwrite(h.data(), 1, h.size(), f_);
    return true;
}

void WavWriter::write(const float* x, std::size_t frames) {
    if (f_ == nullptr || frames == 0) return;
    const std::size_t n = frames * static_cast<std::size_t>(channels_);
    const int bps = bytes_per_sample(fmt_);
    buf_.resize(n * static_cast<std::size_t>(bps));
    unsigned char* o = buf_.data();
    for (std::size_t i = 0; i < n; ++i) {
        if (fmt_ == SampleFormat::float32) {
            std::memcpy(o, &x[i], 4);
            o += 4;
        } else if (fmt_ == SampleFormat::pcm16) {
            const auto s = to_int(x[i], 16);
            o[0] = static_cast<unsigned char>(s & 0xff);
            o[1] = static_cast<unsigned char>((s >> 8) & 0xff);
            o += 2;
        } else {
            const auto s = to_int(x[i], 24);
            o[0] = static_cast<unsigned char>(s & 0xff);
            o[1] = static_cast<unsigned char>((s >> 8) & 0xff);
            o[2] = static_cast<unsigned char>((s >> 16) & 0xff);
            o += 3;
        }
    }
    std::fwrite(buf_.data(), 1, buf_.size(), f_);
    frames_ += frames;
}

void WavWriter::close() {
    if (f_ == nullptr) return;
    const std::uint64_t data = frames_ * static_cast<std::uint64_t>(channels_) * static_cast<std::uint64_t>(bytes_per_sample(fmt_));
    const auto header = static_cast<std::uint32_t>(data_size_pos_ + 4 - 8);
    const auto data32 = static_cast<std::uint32_t>(std::min<std::uint64_t>(data, 0xFFFFFFFFull - header));
    std::vector<unsigned char> v;
    put32(v, data32 + header);
    patch(f_, 4, v);
    v.clear();
    put32(v, data32);
    patch(f_, data_size_pos_, v);
    std::fclose(f_);
    f_ = nullptr;
}

// ─── AIFF ────────────────────────────────────────────────────────────────────

bool AiffWriter::open(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error) {
    close();
    f_ = create(file, error);
    if (f_ == nullptr) return false;
    channels_ = std::max(1, channels);
    bytes_ = fmt == SampleFormat::pcm16 ? 2 : 3;
    frames_ = 0;
    std::vector<unsigned char> h;
    put_tag(h, "FORM");
    put_be32(h, 0);  // patched
    put_tag(h, "AIFF");
    put_tag(h, "COMM");
    put_be32(h, 18);
    put_be16(h, static_cast<std::uint32_t>(channels_));
    put_be32(h, 0);  // frames, patched
    put_be16(h, static_cast<std::uint32_t>(bytes_ * 8));
    // 80-bit IEEE extended sample rate
    const auto rate = static_cast<std::uint64_t>(sample_rate);
    int e = 63;
    while (e > 0 && ((rate >> e) & 1) == 0) --e;
    put_be16(h, static_cast<std::uint32_t>(16383 + e));
    const std::uint64_t mant = rate << (63 - e);
    put_be32(h, static_cast<std::uint32_t>(mant >> 32));
    put_be32(h, static_cast<std::uint32_t>(mant & 0xffffffff));
    put_tag(h, "SSND");
    put_be32(h, 0);  // patched
    put_be32(h, 0);  // offset
    put_be32(h, 0);  // block size
    std::fwrite(h.data(), 1, h.size(), f_);
    return true;
}

void AiffWriter::write(const float* x, std::size_t frames) {
    if (f_ == nullptr || frames == 0) return;
    const std::size_t n = frames * static_cast<std::size_t>(channels_);
    buf_.resize(n * static_cast<std::size_t>(bytes_));
    unsigned char* o = buf_.data();
    for (std::size_t i = 0; i < n; ++i) {
        const auto s = to_int(x[i], bytes_ * 8);
        if (bytes_ == 2) {
            o[0] = static_cast<unsigned char>((s >> 8) & 0xff);
            o[1] = static_cast<unsigned char>(s & 0xff);
        } else {
            o[0] = static_cast<unsigned char>((s >> 16) & 0xff);
            o[1] = static_cast<unsigned char>((s >> 8) & 0xff);
            o[2] = static_cast<unsigned char>(s & 0xff);
        }
        o += bytes_;
    }
    std::fwrite(buf_.data(), 1, buf_.size(), f_);
    frames_ += frames;
}

void AiffWriter::close() {
    if (f_ == nullptr) return;
    const std::uint64_t data = frames_ * static_cast<std::uint64_t>(channels_) * static_cast<std::uint64_t>(bytes_);
    const auto data32 = static_cast<std::uint32_t>(std::min<std::uint64_t>(data, 0xFFFFFF00ull));
    std::vector<unsigned char> v;
    put_be32(v, data32 + 46);  // FORM size: 4 (AIFF) + 26 (COMM) + 16 (SSND header) + data
    patch(f_, 4, v);
    v.clear();
    put_be32(v, static_cast<std::uint32_t>(std::min<std::uint64_t>(frames_, 0xFFFFFFFFull)));
    patch(f_, 22, v);
    v.clear();
    put_be32(v, data32 + 8);
    patch(f_, 42, v);
    std::fclose(f_);
    f_ = nullptr;
}

// ─── MD5 ─────────────────────────────────────────────────────────────────────

Md5::Md5() : h_{0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u}, buf_{} {}

void Md5::block(const unsigned char* p) {
    static const std::uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1,
        0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453,
        0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942,
        0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05,
        0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d,
        0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    static const int R[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
                              4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
    std::uint32_t m[16];
    for (int i = 0; i < 16; ++i)
        m[i] = static_cast<std::uint32_t>(p[4 * i]) | (static_cast<std::uint32_t>(p[4 * i + 1]) << 8) |
               (static_cast<std::uint32_t>(p[4 * i + 2]) << 16) | (static_cast<std::uint32_t>(p[4 * i + 3]) << 24);
    std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3];
    for (int i = 0; i < 64; ++i) {
        std::uint32_t f;
        int g;
        if (i < 16) f = (b & c) | (~b & d), g = i;
        else if (i < 32) f = (d & b) | (~d & c), g = (5 * i + 1) % 16;
        else if (i < 48) f = b ^ c ^ d, g = (3 * i + 5) % 16;
        else f = c ^ (b | ~d), g = (7 * i) % 16;
        const std::uint32_t t = d;
        d = c;
        c = b;
        const std::uint32_t x = a + f + K[i] + m[g];
        b = b + ((x << R[i]) | (x >> (32 - R[i])));
        a = t;
    }
    h_[0] += a;
    h_[1] += b;
    h_[2] += c;
    h_[3] += d;
}

void Md5::update(const unsigned char* data, std::size_t size) {
    len_ += size;
    while (size > 0) {
        const std::size_t n = std::min(size, sizeof buf_ - fill_);
        std::memcpy(buf_ + fill_, data, n);
        fill_ += n;
        data += n;
        size -= n;
        if (fill_ == sizeof buf_) {
            block(buf_);
            fill_ = 0;
        }
    }
}

std::array<unsigned char, 16> Md5::finish() {
    const std::uint64_t bits = len_ * 8;
    const unsigned char one = 0x80, zero = 0;
    update(&one, 1);
    while (fill_ != 56) update(&zero, 1);
    unsigned char l[8];
    for (int i = 0; i < 8; ++i) l[i] = static_cast<unsigned char>(bits >> (8 * i));
    update(l, 8);
    std::array<unsigned char, 16> out{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) out[static_cast<std::size_t>(4 * i + j)] = static_cast<unsigned char>(h_[i] >> (8 * j));
    return out;
}

// ─── FLAC ────────────────────────────────────────────────────────────────────
namespace {

class BitWriter {
public:
    std::vector<unsigned char> out;
    void put(std::uint32_t v, int n) {
        if (n == 0) return;
        acc_ = (acc_ << n) | (n == 32 ? v : (v & ((1u << n) - 1)));
        bits_ += n;
        while (bits_ >= 8) {
            out.push_back(static_cast<unsigned char>(acc_ >> (bits_ - 8)));
            bits_ -= 8;
        }
        acc_ &= (1ull << bits_) - 1;
    }
    void put_signed(std::int32_t v, int n) { put(static_cast<std::uint32_t>(v), n); }
    void unary(std::uint32_t q) {
        while (q >= 32) {
            put(0, 32);
            q -= 32;
        }
        put(1, static_cast<int>(q) + 1);
    }
    void align() {
        if (bits_ > 0) put(0, 8 - bits_);
    }

private:
    std::uint64_t acc_ = 0;
    int bits_ = 0;
};

std::uint8_t crc8(const unsigned char* p, std::size_t n) {
    std::uint8_t c = 0;
    for (std::size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int b = 0; b < 8; ++b) c = static_cast<std::uint8_t>((c & 0x80) ? (c << 1) ^ 0x07 : (c << 1));
    }
    return c;
}

std::uint16_t crc16(const unsigned char* p, std::size_t n) {
    std::uint16_t c = 0;
    for (std::size_t i = 0; i < n; ++i) {
        c ^= static_cast<std::uint16_t>(p[i] << 8);
        for (int b = 0; b < 8; ++b) c = static_cast<std::uint16_t>((c & 0x8000) ? (c << 1) ^ 0x8005 : (c << 1));
    }
    return c;
}

std::uint32_t zigzag(std::int64_t r) { return static_cast<std::uint32_t>(r >= 0 ? 2 * r : -2 * r - 1); }

struct Residual {
    int order = 0;     // partition order
    bool rice2 = false;
    std::vector<int> params;
    std::uint64_t bits = ~0ull;
};

// Best partition order and Rice parameters for the residual of a predictor of `pred` order.
Residual plan_residual(const std::vector<std::int64_t>& res, int n, int pred) {
    Residual best;
    for (int o = 0; o <= 8; ++o) {
        const int parts = 1 << o;
        if (n % parts != 0 || (n >> o) <= pred) break;
        Residual r;
        r.order = o;
        r.bits = 6;
        int start = 0;
        for (int p = 0; p < parts; ++p) {
            const int count = (n >> o) - (p == 0 ? pred : 0);
            std::uint64_t sum = 0;
            for (int i = 0; i < count; ++i) sum += zigzag(res[static_cast<std::size_t>(start + i)]);
            start += count;
            int bestk = 0;
            std::uint64_t bestb = ~0ull;
            for (int k = 0; k <= 30; ++k) {
                // estimate: unary part sum(u >> k) ≈ sum >> k, plus k + 1 bits per sample
                const std::uint64_t b = (sum >> k) + static_cast<std::uint64_t>(count) * static_cast<std::uint64_t>(k + 1);
                if (b < bestb) bestb = b, bestk = k;
            }
            r.params.push_back(bestk);
            r.bits += bestb;
        }
        r.rice2 = *std::max_element(r.params.begin(), r.params.end()) > 14;
        r.bits += static_cast<std::uint64_t>(parts) * (r.rice2 ? 5 : 4);
        if (r.bits < best.bits) best = r;
    }
    return best;
}

void write_residual(BitWriter& w, const std::vector<std::int64_t>& res, int n, int pred, const Residual& r) {
    w.put(r.rice2 ? 1 : 0, 2);
    w.put(static_cast<std::uint32_t>(r.order), 4);
    std::size_t idx = 0;
    const int parts = 1 << r.order;
    for (int p = 0; p < parts; ++p) {
        const int k = r.params[static_cast<std::size_t>(p)];
        w.put(static_cast<std::uint32_t>(k), r.rice2 ? 5 : 4);
        const int count = (n >> r.order) - (p == 0 ? pred : 0);
        for (int i = 0; i < count; ++i) {
            // Exact encoding (the plan used an estimate)
            const std::uint32_t u = zigzag(res[idx++]);
            w.unary(u >> k);
            if (k > 0) w.put(u & ((k == 32 ? 0 : (1u << k)) - 1u), k);
        }
    }
}

void encode_subframe(BitWriter& w, const std::int32_t* x, int n, int bps) {
    bool constant = true;
    for (int i = 1; i < n && constant; ++i) constant = x[i] == x[0];
    if (constant) {
        w.put(0, 1);
        w.put(0x00, 6);
        w.put(0, 1);
        w.put_signed(x[0], bps);
        return;
    }
    int best_order = -1;
    Residual best_plan;
    std::vector<std::int64_t> best_res, res(static_cast<std::size_t>(n));
    std::uint64_t best_bits = static_cast<std::uint64_t>(n) * static_cast<std::uint64_t>(bps);  // verbatim
    for (int order = 0; order <= 4 && order < n; ++order) {
        for (int i = order; i < n; ++i) {
            const std::int64_t a = x[i];
            std::int64_t e = a;
            if (order == 1) e = a - x[i - 1];
            else if (order == 2) e = a - 2ll * x[i - 1] + x[i - 2];
            else if (order == 3) e = a - 3ll * x[i - 1] + 3ll * x[i - 2] - x[i - 3];
            else if (order == 4) e = a - 4ll * x[i - 1] + 6ll * x[i - 2] - 4ll * x[i - 3] + x[i - 4];
            res[static_cast<std::size_t>(i - order)] = e;
        }
        // Residuals must fit in 32 bit signed for decoders.
        bool fits = true;
        for (int i = 0; i < n - order && fits; ++i) fits = res[static_cast<std::size_t>(i)] > -(1ll << 30) && res[static_cast<std::size_t>(i)] < (1ll << 30);
        if (!fits) continue;
        const Residual plan = plan_residual(res, n, order);
        if (plan.params.empty()) continue;
        const std::uint64_t bits = plan.bits + static_cast<std::uint64_t>(order) * static_cast<std::uint64_t>(bps);
        if (bits < best_bits) {
            best_bits = bits;
            best_order = order;
            best_plan = plan;
            best_res.assign(res.begin(), res.begin() + (n - order));
        }
    }
    if (best_order < 0) {
        w.put(0, 1);
        w.put(0x01, 6);
        w.put(0, 1);
        for (int i = 0; i < n; ++i) w.put_signed(x[i], bps);
        return;
    }
    w.put(0, 1);
    w.put(static_cast<std::uint32_t>(0x08 | best_order), 6);
    w.put(0, 1);
    for (int i = 0; i < best_order; ++i) w.put_signed(x[i], bps);
    write_residual(w, best_res, n, best_order, best_plan);
}

void put_utf8(BitWriter& w, std::uint64_t v) {
    if (v < 0x80) {
        w.put(static_cast<std::uint32_t>(v), 8);
        return;
    }
    int bytes = 2;
    while (bytes < 7 && v >= (1ull << (5 * bytes + 1))) ++bytes;
    const int first_bits = 7 - bytes;
    w.put((0xFFu << (8 - bytes)) & 0xFF | static_cast<std::uint32_t>(v >> (6 * (bytes - 1))), 8);
    (void)first_bits;
    for (int i = bytes - 2; i >= 0; --i) w.put(0x80 | static_cast<std::uint32_t>((v >> (6 * i)) & 0x3F), 8);
}

}  // namespace

bool FlacWriter::open(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error) {
    close();
    if (channels < 1 || channels > 8) {
        error = "FLAC supports 1 to 8 channels";
        return false;
    }
    f_ = create(file, error);
    if (f_ == nullptr) return false;
    channels_ = channels;
    bps_ = fmt == SampleFormat::pcm16 ? 16 : 24;
    rate_ = sample_rate;
    frames_ = frame_no_ = 0;
    min_frame_ = 0xFFFFFF;
    max_frame_ = 0;
    pending_.clear();
    md5_ = Md5();
    std::vector<unsigned char> h(42, 0);  // "fLaC" + block header + STREAMINFO (rewritten on close)
    std::memcpy(h.data(), "fLaC", 4);
    std::fwrite(h.data(), 1, h.size(), f_);
    return true;
}

void FlacWriter::write(const float* x, std::size_t frames) {
    if (f_ == nullptr) return;
    const std::size_t n = frames * static_cast<std::size_t>(channels_);
    const int bytes = bps_ / 8;
    std::vector<unsigned char> le;
    le.reserve(n * static_cast<std::size_t>(bytes));
    for (std::size_t i = 0; i < n; ++i) {
        const std::int32_t s = to_int(x[i], bps_);
        pending_.push_back(s);
        for (int b = 0; b < bytes; ++b) le.push_back(static_cast<unsigned char>((static_cast<std::uint32_t>(s) >> (8 * b)) & 0xff));
    }
    md5_.update(le.data(), le.size());
    frames_ += frames;
    while (pending_.size() >= static_cast<std::size_t>(kBlock * channels_)) encode_frame(kBlock);
}

void FlacWriter::encode_frame(int n) {
    BitWriter w;
    w.put(0x3FFE, 14);  // sync
    w.put(0, 1);
    w.put(0, 1);  // fixed block size
    w.put(n == kBlock ? 12u : 7u, 4);
    w.put(0, 4);  // sample rate from STREAMINFO
    w.put(static_cast<std::uint32_t>(channels_ - 1), 4);
    w.put(0, 3);  // sample size from STREAMINFO
    w.put(0, 1);
    put_utf8(w, frame_no_);
    if (n != kBlock) w.put(static_cast<std::uint32_t>(n - 1), 16);
    w.put(crc8(w.out.data(), w.out.size()), 8);
    std::vector<std::int32_t> ch(static_cast<std::size_t>(n));
    for (int c = 0; c < channels_; ++c) {
        for (int i = 0; i < n; ++i) ch[static_cast<std::size_t>(i)] = pending_[static_cast<std::size_t>(i * channels_ + c)];
        encode_subframe(w, ch.data(), n, bps_);
    }
    w.align();
    const std::uint16_t crc = crc16(w.out.data(), w.out.size());
    w.put(crc, 16);
    std::fwrite(w.out.data(), 1, w.out.size(), f_);
    const auto size = static_cast<std::uint32_t>(w.out.size());
    min_frame_ = std::min(min_frame_, size);
    max_frame_ = std::max(max_frame_, size);
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(n * channels_));
    ++frame_no_;
}

void FlacWriter::close() {
    if (f_ == nullptr) return;
    if (!pending_.empty()) encode_frame(static_cast<int>(pending_.size() / static_cast<std::size_t>(channels_)));
    BitWriter w;
    w.put(1, 1);    // last metadata block
    w.put(0, 7);    // STREAMINFO
    w.put(34, 24);
    w.put(kBlock, 16);
    w.put(kBlock, 16);
    w.put(min_frame_ == 0xFFFFFF ? 0 : min_frame_, 24);
    w.put(max_frame_, 24);
    w.put(static_cast<std::uint32_t>(rate_), 20);
    w.put(static_cast<std::uint32_t>(channels_ - 1), 3);
    w.put(static_cast<std::uint32_t>(bps_ - 1), 5);
    w.put(static_cast<std::uint32_t>(frames_ >> 32) & 0xF, 4);
    w.put(static_cast<std::uint32_t>(frames_ & 0xFFFFFFFF), 32);
    for (unsigned char b : md5_.finish()) w.put(b, 8);
    patch(f_, 4, w.out);
    std::fclose(f_);
    f_ = nullptr;
}

std::unique_ptr<AudioFileWriter> make_audio_writer(const std::string& format) {
    if (format == "wav" || format.empty()) return std::make_unique<WavWriter>(false);
    if (format == "bwf") return std::make_unique<WavWriter>(true);
    if (format == "aiff") return std::make_unique<AiffWriter>();
    if (format == "flac") return std::make_unique<FlacWriter>();
    return nullptr;
}

}  // namespace sb
