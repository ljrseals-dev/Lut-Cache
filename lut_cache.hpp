// lut_cache.hpp - content-addressed 3D LUT cache. Header-only C++17, CPU only.
// NOT thread-safe. Call load_or_get() at scene/asset load (not per frame) and
// keep the pointer; it stays valid until clear() or destruction.
// Returns nullptr on a missing or malformed file, or a size mismatch.
// Standard containers may still throw (e.g. std::bad_alloc).
#pragma once
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <locale>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ue::lut {
namespace detail {

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

inline std::string sha256_hex(std::string_view in) {
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                     0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::string m(in);
    m.push_back(char(0x80));
    while (m.size() % 64 != 56) m.push_back('\0');
    const uint64_t bits = uint64_t(in.size()) * 8;
    for (int s = 56; s >= 0; s -= 8) m.push_back(char((bits >> s) & 0xff));
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[64], v[8];
        for (int i = 0; i < 16; ++i) {
            w[i] = 0;
            for (int j = 0; j < 4; ++j) w[i] = (w[i] << 8) | uint8_t(m[off + i*4 + j]);
        }
        for (int i = 16; i < 64; ++i)
            w[i] = w[i-16] + w[i-7]
                 + (rotr(w[i-15],7) ^ rotr(w[i-15],18) ^ (w[i-15] >> 3))
                 + (rotr(w[i-2],17) ^ rotr(w[i-2],19) ^ (w[i-2] >> 10));
        for (int i = 0; i < 8; ++i) v[i] = h[i];
        for (int i = 0; i < 64; ++i) {
            uint32_t t1 = v[7] + (rotr(v[4],6) ^ rotr(v[4],11) ^ rotr(v[4],25))
                        + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
            uint32_t t2 = (rotr(v[0],2) ^ rotr(v[0],13) ^ rotr(v[0],22))
                        + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            for (int j = 7; j > 0; --j) v[j] = v[j-1];
            v[4] += t1;
            v[0] = t1 + t2;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    }
    std::string out;
    for (uint32_t word : h)
        for (int s = 28; s >= 0; s -= 4) out.push_back("0123456789abcdef"[(word >> s) & 0xf]);
    return out;
}

// Exactly three numbers, nothing after them.
inline bool three(std::istringstream& s, float (&v)[3]) {
    if (!(s >> v[0] >> v[1] >> v[2])) return false;
    std::string extra;
    return !(s >> extra);
}

} // namespace detail

enum class InterpMode : uint8_t { Trilinear = 0, Tetrahedral = 1 };

struct LutData {
    int size = 0;
    InterpMode interp = InterpMode::Trilinear;
    float domain_min[3] = {0.f, 0.f, 0.f};
    float domain_max[3] = {1.f, 1.f, 1.f};
    std::vector<float> table;
    std::string source_hash;   // SHA-256 of the file bytes
};

struct GpuLutHandle {
    void* ptr = nullptr;
    explicit operator bool() const { return ptr != nullptr; }
};

class LutCache {
public:
    const LutData* load_or_get(const std::string& path, int expected_size = 0,
                               InterpMode interp = InterpMode::Trilinear) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return nullptr;
        const std::string text{std::istreambuf_iterator<char>(f),
                               std::istreambuf_iterator<char>()};
        const Key key{detail::sha256_hex(text), interp};
        auto it = cache_.find(key);
        if (it == cache_.end()) {
            LutData d;
            if (!parse(text, d)) return nullptr;
            d.interp = interp;
            d.source_hash = key.first;
            it = cache_.emplace(key, std::move(d)).first;
        }
        if (expected_size > 0 && it->second.size != expected_size) return nullptr;
        return &it->second;
    }
    std::size_t size() const { return cache_.size(); }
    void clear() { cache_.clear(); }
    GpuLutHandle gpu_handle(const LutData&) const { return {}; }

private:
    using Key = std::pair<std::string, InterpMode>;
    std::map<Key, LutData> cache_;

    static bool parse(const std::string& text, LutData& d) {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream s(line);
            s.imbue(std::locale::classic());
            std::string word;
            if (!(s >> word) || word[0] == '#' || word == "TITLE") continue;
            if (word == "LUT_3D_SIZE") {
                std::string extra;
                if (d.size || !(s >> d.size) || (s >> extra) || d.size < 2 || d.size > 256)
                    return false;
            } else if (word == "DOMAIN_MIN") {
                if (!detail::three(s, d.domain_min)) return false;
            } else if (word == "DOMAIN_MAX") {
                if (!detail::three(s, d.domain_max)) return false;
            } else {
                s.clear();
                s.seekg(0);
                float v[3];
                if (!detail::three(s, v)) return false;
                d.table.insert(d.table.end(), v, v + 3);
            }
        }
        for (int i = 0; i < 3; ++i)
            if (!(d.domain_max[i] > d.domain_min[i])) return false;
        const std::size_t n = std::size_t(d.size);
        return n != 0 && d.table.size() == n * n * n * 3;
    }
};

} // namespace ue::lut
