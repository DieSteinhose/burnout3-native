// The port's .sav and the PS2 / PCSX2 save formats (src/native/save_formats.h). Our own code; the formats as the PS2
// memory card filesystem and the common PS2 save tools define them [C: read back from images built in
// tests/test_save_formats.cpp; locally, not in the repo, on a PCSX2 Mcd001.ps2 and a uLaunchELF .psu of the same save].
#include "save_formats.h"
#include "b3port/fileio.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>

namespace b3native::save {
namespace {

namespace fs = std::filesystem;

constexpr char kSavMagic[8] = {'B', '3', 'P', 'S', 'A', 'V', 'E', '1'};
constexpr std::uint32_t kSavVersion = 1;

constexpr std::uint16_t kExists = 0x8000, kFile = 0x0010, kDir = 0x0020;
constexpr std::size_t kEntry = 512;

std::uint16_t g16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | p[1] << 8); }
std::uint32_t g32(const std::uint8_t* p) {
    return std::uint32_t{p[0]} | std::uint32_t{p[1]} << 8 | std::uint32_t{p[2]} << 16 | std::uint32_t{p[3]} << 24;
}
void p16(Bytes& b, std::uint16_t v) { b.push_back(static_cast<std::uint8_t>(v)); b.push_back(static_cast<std::uint8_t>(v >> 8)); }
void p32(Bytes& b, std::uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i))); }

CardTimestamp get_time(const std::uint8_t* p) {
    CardTimestamp t;
    t.second = p[1];
    t.minute = p[2];
    t.hour = p[3];
    t.day = p[4];
    t.month = p[5];
    t.year = g16(p + 6);
    return t;
}
void put_time(Bytes& b, const CardTimestamp& t) {
    b.push_back(0);
    b.push_back(t.second);
    b.push_back(t.minute);
    b.push_back(t.hour);
    b.push_back(t.day);
    b.push_back(t.month);
    p16(b, t.year);
}

// A directory entry's name: up to 32 bytes, NUL-terminated.
std::string entry_name(const std::uint8_t* e) {
    std::string n;
    for (std::size_t i = 64; i < 96 && e[i]; ++i) n.push_back(static_cast<char>(e[i]));
    return n;
}

bool usable_name(const std::string& n) {
    return !n.empty() && n.size() <= 31 && n != "." && n != ".." && n.find('/') == std::string::npos &&
           n.find('\\') == std::string::npos && n.find('\0') == std::string::npos;
}

template <class T>
std::optional<T> fail(std::string* error, const std::string& what) {
    if (error) *error = what;
    return std::nullopt;
}

std::optional<Bytes> read_file(const fs::path& p, std::string* error) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return fail<Bytes>(error, "cannot open " + p.string());
    Bytes out((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) return fail<Bytes>(error, "cannot read " + p.string());
    return out;
}

// A cursor over the .sav payload.
struct In {
    const std::uint8_t* p;
    std::size_t n, i = 0;
    bool ok = true;
    bool need(std::size_t k) { if (n - i < k) ok = false; return ok; }
    std::uint16_t u16() { if (!need(2)) return 0; const auto v = g16(p + i); i += 2; return v; }
    std::uint32_t u32() { if (!need(4)) return 0; const auto v = g32(p + i); i += 4; return v; }
    CardTimestamp time() { if (!need(8)) return {}; const auto t = get_time(p + i); i += 8; return t; }
    std::string name() {
        if (!need(1)) return {};
        const std::size_t len = p[i++];
        if (!need(len)) return {};
        std::string s(reinterpret_cast<const char*>(p + i), len);
        i += len;
        return s;
    }
};

void put_name(Bytes& b, const std::string& n) {
    b.push_back(static_cast<std::uint8_t>(n.size()));
    b.insert(b.end(), n.begin(), n.end());
}

// ---- the card filesystem reader ----
class CardReader {
public:
    CardReader(const std::uint8_t* b, std::size_t n) : b_(b), n_(n) {}

    std::optional<Directories> read(std::string* error) {
        static constexpr char kMagic[] = "Sony PS2 Memory Card Format ";
        if (n_ < 512 || std::memcmp(b_, kMagic, sizeof kMagic - 1) != 0) return fail<Directories>(error, "no PS2 memory card superblock");
        page_ = g16(b_ + 40);
        ppc_ = g16(b_ + 42);
        clusters_ = g32(b_ + 48);
        alloc_off_ = g32(b_ + 52);
        alloc_end_ = g32(b_ + 56);
        root_ = g32(b_ + 60);
        if (page_ != 512 || ppc_ == 0 || ppc_ > 16 || clusters_ == 0 || clusters_ > (1u << 22))
            return fail<Directories>(error, "unsupported card geometry");
        const std::size_t pages = std::size_t{clusters_} * ppc_;
        // the per-page spare area (16 bytes for 512-byte pages) present when the image is that much larger
        if (n_ >= pages * (page_ + 16)) stride_ = page_ + 16;
        else if (n_ >= pages * page_) stride_ = page_;
        else return fail<Directories>(error, "card image shorter than its superblock's " + std::to_string(pages) + " pages");
        csize_ = std::size_t{page_} * ppc_;
        for (int i = 0; i < 32; ++i) ifc_[i] = g32(b_ + 80 + 4 * i);

        std::vector<Bytes> root_entries;
        if (!read_dir(root_, root_entries, error)) return std::nullopt;
        Directories out;
        for (std::size_t i = 2; i < root_entries.size(); ++i) {
            const std::uint8_t* e = root_entries[i].data();
            const std::uint16_t mode = g16(e);
            if (!(mode & kExists) || !(mode & kDir)) continue;
            CardSaveDirectory d;
            d.name = entry_name(e);
            if (!usable_name(d.name)) continue;
            d.mode = mode;
            d.created = get_time(e + 8);
            d.modified = get_time(e + 24);
            std::vector<Bytes> entries;
            if (!read_dir(g32(e + 16), entries, error, g32(e + 4))) return std::nullopt;
            for (std::size_t k = 2; k < entries.size(); ++k) {
                const std::uint8_t* f = entries[k].data();
                const std::uint16_t fm = g16(f);
                if (!(fm & kExists) || !(fm & kFile)) continue;
                CardFile file;
                file.name = entry_name(f);
                if (!usable_name(file.name)) continue;
                file.mode = fm;
                file.created = get_time(f + 8);
                file.modified = get_time(f + 24);
                const std::uint32_t len = g32(f + 4);
                if (len) {
                    auto data = read_chain(g32(f + 16), len, error);
                    if (!data) return std::nullopt;
                    file.content = std::move(*data);
                }
                d.files.push_back(std::move(file));
            }
            out.push_back(std::move(d));
        }
        return out;
    }

private:
    // Absolute cluster c's bytes; false when outside the image.
    bool cluster(std::uint32_t c, std::uint8_t* out) const {
        for (std::uint32_t k = 0; k < ppc_; ++k) {
            const std::size_t o = (std::size_t{c} * ppc_ + k) * stride_;
            if (c >= clusters_ || o + page_ > n_) return false;
            std::memcpy(out + std::size_t{k} * page_, b_ + o, page_);
        }
        return true;
    }
    // FAT entry of allocatable cluster n (through the indirect FAT list).
    std::optional<std::uint32_t> fat(std::uint32_t n) const {
        const std::size_t epc = csize_ / 4;
        const std::size_t fat_index = n / epc, ind = fat_index / epc;
        if (ind >= 32) return std::nullopt;
        Bytes buf(csize_);
        if (!cluster(ifc_[ind], buf.data())) return std::nullopt;
        const std::uint32_t fat_cluster = g32(buf.data() + 4 * (fat_index % epc));
        if (!cluster(fat_cluster, buf.data())) return std::nullopt;
        return g32(buf.data() + 4 * (n % epc));
    }
    // `len` bytes along the chain from allocatable cluster `first`.
    std::optional<Bytes> read_chain(std::uint32_t first, std::size_t len, std::string* error) const {
        // fsrobust: a length no chain on this image can hold (a corrupt entry: up to 4 GB) fails before the reserve
        if (len > n_ || len > std::size_t{clusters_} * csize_)
            return fail<Bytes>(error, "card image: a file longer than the card");
        Bytes out;
        out.reserve(len + csize_);
        Bytes buf(csize_);
        std::uint32_t c = first;
        for (std::size_t steps = 0; out.size() < len; ++steps) {
            if (steps > clusters_ || c >= clusters_ || !cluster(c + alloc_off_, buf.data()))
                return fail<Bytes>(error, "card image: a cluster chain leaves the card");
            out.insert(out.end(), buf.begin(), buf.end());
            if (out.size() >= len) break;
            const auto next = fat(c);
            if (!next || *next == 0xFFFFFFFFu || !(*next & 0x80000000u))
                return fail<Bytes>(error, "card image: a cluster chain ends before its file");
            c = *next & 0x7FFFFFFFu;
        }
        out.resize(len);
        return out;
    }
    // A directory's entries (the count from its "." entry, unless given by the parent's entry).
    bool read_dir(std::uint32_t first, std::vector<Bytes>& out, std::string* error, std::uint32_t count = 0) const {
        auto head = read_chain(first, kEntry, error);
        if (!head) return false;
        if (!count) count = g32(head->data() + 4);
        if (count < 2 || count > 4096) {
            if (error) *error = "card image: a directory of " + std::to_string(count) + " entries";
            return false;
        }
        auto all = read_chain(first, std::size_t{count} * kEntry, error);
        if (!all) return false;
        for (std::uint32_t i = 0; i < count; ++i) out.emplace_back(all->begin() + i * kEntry, all->begin() + (i + 1) * kEntry);
        return true;
    }

    const std::uint8_t* b_;
    std::size_t n_;
    std::uint32_t page_ = 0, ppc_ = 0, clusters_ = 0, alloc_off_ = 0, alloc_end_ = 0, root_ = 0;
    std::size_t stride_ = 0, csize_ = 0;
    std::uint32_t ifc_[32] = {};
};

// ---- LZARI (Okumura, 1989), the decoder ----
class Lzari {
public:
    static constexpr int N = 4096, F = 60, THRESHOLD = 2, N_CHAR = 256 - THRESHOLD + F;
    static constexpr std::uint32_t M = 15, Q1 = 1u << M, Q2 = 2 * Q1, Q3 = 3 * Q1, Q4 = 4 * Q1, MAX_CUM = Q1 - 1;

    Lzari(const std::uint8_t* in, std::size_t size) : in_(in), size_(size) {
        sym_cum_[N_CHAR] = 0;
        for (int sym = N_CHAR; sym >= 1; --sym) {
            sym_to_char_[sym] = sym - 1;
            sym_freq_[sym] = 1;
            sym_cum_[sym - 1] = sym_cum_[sym] + sym_freq_[sym];
        }
        sym_freq_[0] = 0;
        pos_cum_[N] = 0;
        for (int i = N; i >= 1; --i) pos_cum_[i - 1] = pos_cum_[i] + 10000 / (i + 200);
        for (std::uint32_t i = 0; i < M + 2; ++i) value_ = 2 * value_ + bit();
    }

    std::optional<Bytes> decode(std::size_t out_size) {
        Bytes out;
        out.reserve(out_size);
        std::array<std::uint8_t, N> text{};
        std::fill(text.begin(), text.begin() + (N - F), static_cast<std::uint8_t>(' '));
        int r = N - F;
        while (out.size() < out_size) {
            const int c = decode_char();
            if (c < 256) {
                out.push_back(static_cast<std::uint8_t>(c));
                text[r++] = static_cast<std::uint8_t>(c);
                r &= N - 1;
            } else {
                const int i = (r - decode_position() - 1) & (N - 1);
                const int j = c - 255 + THRESHOLD;
                for (int k = 0; k < j && out.size() < out_size; ++k) {
                    const std::uint8_t b = text[(i + k) & (N - 1)];
                    out.push_back(b);
                    text[r++] = b;
                    r &= N - 1;
                }
            }
            if (overrun_ > 64) return std::nullopt;   // far past the input: not this format
        }
        return out;
    }

private:
    int bit() {
        if (byte_ >= size_) { ++overrun_; return 0; }
        const int b = (in_[byte_] >> (7 - bitpos_)) & 1;
        if (++bitpos_ == 8) { bitpos_ = 0; ++byte_; }
        return b;
    }
    void update(int sym) {
        if (sym_cum_[0] >= MAX_CUM) {
            std::uint32_t c = 0;
            for (int i = N_CHAR; i > 0; --i) {
                sym_cum_[i] = c;
                c += (sym_freq_[i] = (sym_freq_[i] + 1) >> 1);
            }
            sym_cum_[0] = c;
        }
        int i = sym;
        while (sym_freq_[i] == sym_freq_[i - 1]) --i;
        if (i < sym) std::swap(sym_to_char_[i], sym_to_char_[sym]);
        ++sym_freq_[i];
        while (--i >= 0) ++sym_cum_[i];
    }
    void normalise() {
        for (;;) {
            if (low_ >= Q2) { value_ -= Q2; low_ -= Q2; high_ -= Q2; }
            else if (low_ >= Q1 && high_ <= Q3) { value_ -= Q1; low_ -= Q1; high_ -= Q1; }
            else if (high_ > Q2) break;
            low_ += low_;
            high_ += high_;
            value_ = 2 * value_ + bit();
        }
    }
    int decode_char() {
        const std::uint64_t range = high_ - low_;
        const std::uint64_t x = ((std::uint64_t{value_} - low_ + 1) * sym_cum_[0] - 1) / range;
        int i = 1, j = N_CHAR;
        while (i < j) {
            const int k = (i + j) / 2;
            if (sym_cum_[k] > x) i = k + 1; else j = k;
        }
        const int sym = i;
        high_ = static_cast<std::uint32_t>(low_ + range * sym_cum_[sym - 1] / sym_cum_[0]);
        low_ += static_cast<std::uint32_t>(range * sym_cum_[sym] / sym_cum_[0]);
        normalise();
        const int ch = sym_to_char_[sym];
        update(sym);
        return ch;
    }
    int decode_position() {
        const std::uint64_t range = high_ - low_;
        const std::uint64_t x = ((std::uint64_t{value_} - low_ + 1) * pos_cum_[0] - 1) / range;
        int i = 1, j = N;
        while (i < j) {
            const int k = (i + j) / 2;
            if (pos_cum_[k] > x) i = k + 1; else j = k;
        }
        const int pos = i - 1;
        high_ = static_cast<std::uint32_t>(low_ + range * pos_cum_[pos] / pos_cum_[0]);
        low_ += static_cast<std::uint32_t>(range * pos_cum_[pos + 1] / pos_cum_[0]);
        normalise();
        return pos;
    }

    const std::uint8_t* in_;
    std::size_t size_, byte_ = 0, overrun_ = 0;
    int bitpos_ = 0;
    std::uint32_t low_ = 0, high_ = Q4, value_ = 0;
    std::array<int, N_CHAR + 1> sym_to_char_{};
    std::array<std::uint32_t, N_CHAR + 1> sym_freq_{}, sym_cum_{};
    std::array<std::uint32_t, N + 1> pos_cum_{};
};

std::string lower_ext(const fs::path& p) {
    std::string e = p.extension().string();
    for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e;
}

}  // namespace

std::uint32_t crc32(const std::uint8_t* data, std::size_t size, std::uint32_t crc) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    crc = ~crc;
    for (std::size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

// ---- .sav ----
Bytes write_sav(const Directories& dirs) {
    Bytes payload;
    p32(payload, static_cast<std::uint32_t>(dirs.size()));
    for (const auto& d : dirs) {
        put_name(payload, d.name);
        p16(payload, d.mode);
        put_time(payload, d.created);
        put_time(payload, d.modified);
        p32(payload, static_cast<std::uint32_t>(d.files.size()));
        for (const auto& f : d.files) {
            put_name(payload, f.name);
            p16(payload, f.mode);
            put_time(payload, f.created);
            put_time(payload, f.modified);
            p32(payload, static_cast<std::uint32_t>(f.content.size()));
            payload.insert(payload.end(), f.content.begin(), f.content.end());
        }
    }
    Bytes out(kSavMagic, kSavMagic + 8);
    p32(out, kSavVersion);
    p32(out, static_cast<std::uint32_t>(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    p32(out, crc32(out.data(), out.size()));
    return out;
}

std::optional<Directories> read_sav(const Bytes& b, std::string* error) {
    if (b.size() < 20 || std::memcmp(b.data(), kSavMagic, 8) != 0) return fail<Directories>(error, "not a .sav file");
    const std::uint32_t version = g32(b.data() + 8), size = g32(b.data() + 12);
    if (version != kSavVersion) return fail<Directories>(error, ".sav version " + std::to_string(version) + " (this build reads 1)");
    if (size > b.size() - 20) return fail<Directories>(error, ".sav truncated");
    if (crc32(b.data(), 16 + std::size_t{size}) != g32(b.data() + 16 + size)) return fail<Directories>(error, ".sav checksum mismatch");
    In in{b.data() + 16, size};
    Directories out;
    const std::uint32_t nd = in.u32();
    for (std::uint32_t d = 0; in.ok && d < nd && d < 1024; ++d) {
        CardSaveDirectory dir;
        dir.name = in.name();
        dir.mode = in.u16();
        dir.created = in.time();
        dir.modified = in.time();
        const std::uint32_t nf = in.u32();
        for (std::uint32_t f = 0; in.ok && f < nf && f < 4096; ++f) {
            CardFile file;
            file.name = in.name();
            file.mode = in.u16();
            file.created = in.time();
            file.modified = in.time();
            const std::uint32_t len = in.u32();
            if (!in.need(len)) break;
            file.content.assign(in.p + in.i, in.p + in.i + len);
            in.i += len;
            if (!usable_name(file.name)) return fail<Directories>(error, ".sav: a bad file name");
            dir.files.push_back(std::move(file));
        }
        if (!usable_name(dir.name)) return fail<Directories>(error, ".sav: a bad directory name");
        out.push_back(std::move(dir));
    }
    if (!in.ok || in.i != size) return fail<Directories>(error, ".sav payload malformed");
    return out;
}

std::optional<Directories> read_sav_file(const fs::path& p, std::string* error) {
    auto b = read_file(p, error);
    if (!b) return std::nullopt;
    std::string why;
    auto d = read_sav(*b, &why);
    if (!d) return fail<Directories>(error, p.string() + ": " + why);
    return d;
}

bool write_sav_file(const fs::path& p, const Directories& dirs, std::string* error) {
    const Bytes bytes = write_sav(dirs);
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    // fsrobust: p.tmp written, flushed to the disk and checked, then one atomic replace; p is never removed first, so a
    // failed write (disk full, read-only, a sync client's lock) leaves the old save as it was
    return b3io::replace_file(p, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), error);
}

// ---- card images ----
std::optional<Directories> read_card_image(const std::uint8_t* bytes, std::size_t size, std::string* error) {
    return CardReader(bytes, size).read(error);
}

// ---- .psu: the directory's entry, ".", "..", then each file's entry and its bytes padded to 1024 ----
std::optional<CardSaveDirectory> read_psu(const Bytes& b, std::string* error) {
    if (b.size() < 3 * kEntry) return fail<CardSaveDirectory>(error, "not a .psu (too short)");
    const std::uint8_t* d = b.data();
    const std::uint16_t mode = g16(d);
    if (!(mode & kDir) || !(g16(d + kEntry) & kDir) || !(g16(d + 2 * kEntry) & kDir) || entry_name(d + kEntry) != "." ||
        entry_name(d + 2 * kEntry) != "..")
        return fail<CardSaveDirectory>(error, "not a .psu (no directory header)");
    const std::uint32_t count = g32(d + 4);
    if (count < 2 || count > 4096) return fail<CardSaveDirectory>(error, ".psu: a directory of " + std::to_string(count) + " entries");
    CardSaveDirectory out;
    out.name = entry_name(d);
    if (!usable_name(out.name)) return fail<CardSaveDirectory>(error, ".psu: a bad directory name");
    out.mode = mode;
    out.created = get_time(d + 8);
    out.modified = get_time(d + 24);
    std::size_t o = 3 * kEntry;
    for (std::uint32_t i = 2; i < count; ++i) {
        if (b.size() - o < kEntry) return fail<CardSaveDirectory>(error, ".psu truncated");
        const std::uint8_t* e = b.data() + o;
        o += kEntry;
        const std::uint16_t fm = g16(e);
        if (!(fm & kFile)) return fail<CardSaveDirectory>(error, ".psu: a subdirectory (not supported)");
        const std::uint32_t len = g32(e + 4);
        const std::size_t padded = (std::size_t{len} + 1023) / 1024 * 1024;
        if (b.size() - o < len) return fail<CardSaveDirectory>(error, ".psu truncated");
        CardFile f;
        f.name = entry_name(e);
        if (!usable_name(f.name)) return fail<CardSaveDirectory>(error, ".psu: a bad file name");
        f.mode = fm;
        f.created = get_time(e + 8);
        f.modified = get_time(e + 24);
        f.content.assign(b.begin() + o, b.begin() + o + len);
        o += std::min(padded, b.size() - o);
        out.files.push_back(std::move(f));
    }
    return out;
}

std::optional<CardSaveDirectory> read_xps(const Bytes& b, std::string* error) {
    const std::size_t n = b.size();
    if (n < 21 || g32(b.data()) != 13 || std::memcmp(b.data() + 4, "SharkPortSave", 13) != 0)
        return fail<CardSaveDirectory>(error, "not a SharkPort / X-Port save");
    std::size_t o = 21;   // (after the magic a u32, 0 in every file seen)
    for (int s = 0; s < 3; ++s) {   // title, date, comment
        if (n - o < 4 || n - o - 4 < g32(b.data() + o)) return fail<CardSaveDirectory>(error, ".xps truncated (its header)");
        o += 4 + g32(b.data() + o);
    }
    if (n - o < 4) return fail<CardSaveDirectory>(error, ".xps truncated");
    o += 4;   // (the size of the rest)
    auto entry = [&](std::size_t at, std::string& name, std::uint32_t& size, std::uint16_t& mode, CardTimestamp& c, CardTimestamp& m,
                     std::size_t& hdr) {
        if (n - at < 98) return false;
        const std::uint8_t* e = b.data() + at;
        hdr = g16(e);
        if (hdr < 98 || n - at < hdr) return false;
        name.assign(reinterpret_cast<const char*>(e + 2), strnlen(reinterpret_cast<const char*>(e + 2), 64));
        size = g32(e + 66);
        mode = static_cast<std::uint16_t>(e[78] << 8 | e[79]);   // (big endian)
        c = get_time(e + 82);
        m = get_time(e + 90);
        return true;
    };
    CardSaveDirectory out;
    std::uint32_t count = 0;
    std::size_t hdr = 0;
    if (!entry(o, out.name, count, out.mode, out.created, out.modified, hdr)) return fail<CardSaveDirectory>(error, ".xps: no folder entry");
    if (!usable_name(out.name)) return fail<CardSaveDirectory>(error, ".xps: a bad folder name");
    if (count < 2 || count > 4096) return fail<CardSaveDirectory>(error, ".xps: a folder of " + std::to_string(count) + " entries");
    if (!(out.mode & kDir)) out.mode = kModeDirectory;
    o += hdr;
    for (std::uint32_t i = 2; i < count; ++i) {   // ("." and ".." have no entries of their own)
        CardFile f;
        std::uint32_t size = 0;
        if (!entry(o, f.name, size, f.mode, f.created, f.modified, hdr)) return fail<CardSaveDirectory>(error, ".xps truncated (an entry)");
        if (!usable_name(f.name)) return fail<CardSaveDirectory>(error, ".xps: a bad file name");
        if (n - o - hdr < size) return fail<CardSaveDirectory>(error, ".xps truncated (" + f.name + ")");
        if (!(f.mode & kFile)) f.mode = kModeFile;
        f.content.assign(b.begin() + static_cast<std::ptrdiff_t>(o + hdr), b.begin() + static_cast<std::ptrdiff_t>(o + hdr + size));
        o += hdr + size;
        out.files.push_back(std::move(f));
    }
    return out;
}

Bytes write_psu(const CardSaveDirectory& dir) {
    auto entry = [](Bytes& b, std::uint16_t mode, std::uint32_t len, const CardTimestamp& c, const CardTimestamp& m,
                    const std::string& name) {
        const std::size_t at = b.size();
        b.resize(at + kEntry, 0);
        std::uint8_t* e = b.data() + at;
        e[0] = static_cast<std::uint8_t>(mode);
        e[1] = static_cast<std::uint8_t>(mode >> 8);
        for (int i = 0; i < 4; ++i) e[4 + i] = static_cast<std::uint8_t>(len >> (8 * i));
        Bytes t;
        put_time(t, c);
        put_time(t, m);
        std::memcpy(e + 8, t.data(), 8);
        std::memcpy(e + 24, t.data() + 8, 8);
        std::memcpy(e + 64, name.data(), std::min<std::size_t>(name.size(), 31));
    };
    Bytes b;
    const std::uint16_t dmode = static_cast<std::uint16_t>(dir.mode | kExists | kDir);
    entry(b, dmode, static_cast<std::uint32_t>(dir.files.size() + 2), dir.created, dir.modified, dir.name);
    entry(b, dmode, 0, dir.created, dir.modified, ".");
    entry(b, dmode, 0, dir.created, dir.modified, "..");
    for (const auto& f : dir.files) {
        entry(b, static_cast<std::uint16_t>(f.mode | kExists | kFile), static_cast<std::uint32_t>(f.content.size()), f.created,
              f.modified, f.name);
        b.insert(b.end(), f.content.begin(), f.content.end());
        b.resize(b.size() + ((f.content.size() + 1023) / 1024 * 1024 - f.content.size()), 0);
    }
    return b;
}

// ---- .max: "Ps2PowerSave", CRC, directory name (32), title (32), compressed size + 4, file count, unpacked size;
// the LZARI stream unpacks to per file {u32 size, name (32), bytes, padded so the next record + 8 is 16-aligned} ----
std::optional<Bytes> lzari_decode(const std::uint8_t* in, std::size_t size, std::size_t out_size) {
    return Lzari(in, size).decode(out_size);
}

std::optional<CardSaveDirectory> read_max(const Bytes& b, std::string* error) {
    if (b.size() < 0x5C || std::memcmp(b.data(), "Ps2PowerSave", 12) != 0) return fail<CardSaveDirectory>(error, "not a .max");
    const std::uint32_t clen = g32(b.data() + 80), count = g32(b.data() + 84), length = g32(b.data() + 88);
    if (count > 4096 || length > (64u << 20)) return fail<CardSaveDirectory>(error, ".max: implausible header");
    // some writers store the unpacked size where the packed one belongs: then the stream is the rest of the file
    const std::size_t avail = b.size() - 0x5C;
    const std::size_t packed = clen == length || clen < 4 ? avail : std::min<std::size_t>(clen - 4, avail);
    auto s = lzari_decode(b.data() + 0x5C, packed, length);
    if (!s) return fail<CardSaveDirectory>(error, ".max: the compressed data ends early");
    return read_max_files(*s, count,
                          std::string(reinterpret_cast<const char*>(b.data() + 16), strnlen(reinterpret_cast<const char*>(b.data() + 16), 32)),
                          error);
}

std::optional<CardSaveDirectory> read_max_files(const Bytes& unpacked, std::uint32_t count, const std::string& name, std::string* error) {
    const Bytes* s = &unpacked;
    CardSaveDirectory out;
    out.name = name;
    if (!usable_name(out.name)) return fail<CardSaveDirectory>(error, ".max: a bad directory name");
    out.mode = 0x8427;   // exists, 0x0400, directory, rwx (as mymc+ gives a .max's directory)
    std::size_t o = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        // fsrobust: the padding after a file can take `o` past the end (count 2, 37 bytes, a 1-byte file: o = 40)
        if (o > s->size() || s->size() - o < 36) return fail<CardSaveDirectory>(error, ".max: the unpacked data ends early");
        const std::uint32_t len = g32(s->data() + o);
        CardFile f;
        f.name = std::string(reinterpret_cast<const char*>(s->data() + o + 4), strnlen(reinterpret_cast<const char*>(s->data() + o + 4), 32));
        o += 36;
        if (s->size() - o < len) return fail<CardSaveDirectory>(error, ".max: the unpacked data ends early");
        if (!usable_name(f.name)) return fail<CardSaveDirectory>(error, ".max: a bad file name");
        f.mode = 0x8417;   // exists, 0x0400, file, rwx
        f.content.assign(s->begin() + o, s->begin() + o + len);
        o += len;
        o = (o + 8 + 15) / 16 * 16 - 8;
        out.files.push_back(std::move(f));
    }
    return out;
}

// ---- xboxsave: the Xbox game's profile files ----
namespace {

constexpr std::size_t kGameBytes = 61772, kGameChecksum = 0xF148;    // save_stats.h kGameSaveBytes, kChecksumOffset
constexpr std::size_t kProfiles = 0xE374, kProfileSize = 0x49C;       // save_stats.h kProfilesOffset, kProfileBytes
constexpr std::uint32_t kVersion = 0x10;
ArchiveReader g_archive_reader = nullptr;

std::uint32_t word_sum(const std::uint8_t* b, std::size_t n) {
    std::uint32_t s = 0;
    for (std::size_t o = 0; o + 4 <= n; o += 4) s += g32(b + o);
    return s;
}

// The empty profile the game's profile reset writes [C func_0013C620]: everything 0 but the three names (the game's
// text 0xDD, 0x1B9, 0x1BA: "BURNOUT", "G1", "G2" on the US disc, at +8, +0x1A, +0x2C, 9 UTF-16 each), -1 in +0x380 (u32),
// the 73 race and 100 crash medals (+0x386) and +0x494..+0x499, 1 in +0x49A and +0x49B (the slot is empty).
void put_empty_profile(std::uint8_t* p) {
    std::memset(p, 0, kProfileSize);
    auto name = [p](std::size_t at, const char* s) {
        for (std::size_t i = 0; s[i] && i < 8; ++i) p[at + 2 * i] = static_cast<std::uint8_t>(s[i]);
    };
    name(0x8, "BURNOUT");
    name(0x1A, "G1");
    name(0x2C, "G2");
    std::memset(p + 0x380, 0xFF, 4);
    std::memset(p + 0x386, 0xFF, 73 + 100);
    std::memset(p + 0x494, 0xFF, 6);
    p[0x49A] = 1;
    p[0x49B] = 1;
}

// SaveMeta.xbx's text: UTF-16 (a BOM first) or bytes, lines "Key=Value"
std::string meta_text(const Bytes& meta) {
    std::string s;
    const bool wide = meta.size() >= 2 && meta[0] == 0xFF && meta[1] == 0xFE;
    for (std::size_t i = wide ? 2 : 0; i < meta.size(); i += wide ? 2 : 1) {
        const unsigned c = wide && i + 1 < meta.size() ? meta[i] | meta[i + 1] << 8 : meta[i];
        if (c == 0) break;
        s.push_back(c < 128 ? static_cast<char>(c) : '?');
    }
    return s;
}

// The number after "Profile" (then ' ' or '_') at the start of `s`; 0 when none
int profile_number_in(const std::string& s) {
    if (s.size() < 9 || s.compare(0, 7, "Profile") != 0 || (s[7] != ' ' && s[7] != '_')) return 0;
    int n = 0;
    for (std::size_t i = 8; i < s.size() && i < 11 && std::isdigit(static_cast<unsigned char>(s[i])); ++i) n = n * 10 + (s[i] - '0');
    return n;
}

struct XboxFile {
    int number = 0;     // xbox_profile_number
    fs::path where;     // its path, for the order of files that say no number
    Bytes bytes;
    std::string save_name;   // SaveMeta.xbx's Name ("Profile 1"), when there is one
};

// SaveMeta.xbx's "Name=" value (empty when none)
std::string meta_name(const Bytes& meta) {
    const std::string text = meta_text(meta);
    for (std::size_t at = 0; at < text.size();) {
        std::size_t end = text.find_first_of("\r\n", at);
        if (end == std::string::npos) end = text.size();
        if (text.compare(at, 5, "Name=") == 0) return text.substr(at + 5, end - at - 5);
        at = end + 1;
    }
    return {};
}

void sort_xbox(std::vector<XboxFile>& files) {
    std::stable_sort(files.begin(), files.end(), [](const XboxFile& a, const XboxFile& b) {
        const int na = a.number ? a.number : 1000, nb = b.number ? b.number : 1000;
        return na != nb ? na < nb : a.where < b.where;
    });
}

// The converted save as read_any's directories (the title id stands for the release: game_save renames it)
Directories xbox_directories(std::vector<XboxFile> files) {
    sort_xbox(files);
    if (files.size() > std::size_t{kXboxMaxProfiles}) files.resize(kXboxMaxProfiles);
    std::vector<Bytes> profiles;
    for (XboxFile& f : files) profiles.push_back(std::move(f.bytes));
    CardSaveDirectory d;
    d.name = kXboxRelease;
    d.mode = 0x8427;   // as read_xps / read_max give a directory
    CardFile f;
    f.name = kXboxRelease;
    f.mode = 0x8417;
    f.content = game_save_from_xbox(profiles);
    d.files.push_back(std::move(f));
    return Directories{std::move(d)};
}

// The Xbox profile files under a folder (an Xbox save folder, the title's folder, UDATA, or a folder of Profile_N
// files), at most 4 levels down and 4096 entries looked at
std::vector<XboxFile> xbox_files_in(const fs::path& root) {
    std::vector<XboxFile> out;
    std::size_t seen = 0;
    std::error_code ec;
    std::vector<std::pair<fs::path, int>> todo{{root, 0}};
    while (!todo.empty() && seen < 4096) {
        const auto [dir, depth] = todo.back();
        todo.pop_back();
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end && seen < 4096; it.increment(ec)) {   // never throws
            ++seen;
            std::error_code e2;
            const std::string n = it->path().filename().string();
            if (n.empty() || n.front() == '.') continue;
            if (it->is_directory(e2)) {
                if (depth < 4) todo.push_back({it->path(), depth + 1});
                continue;
            }
            const auto size = it->is_regular_file(e2) ? it->file_size(e2) : 0;
            if (e2 || size < kXboxMinBytes || size > kXboxProfileBytes) continue;
            auto b = read_file(it->path(), nullptr);
            if (!b || !is_xbox_profile(b->data(), b->size())) continue;
            auto meta = read_file(it->path().parent_path() / "SaveMeta.xbx", nullptr);
            out.push_back({xbox_profile_number(n, meta ? *meta : Bytes{}), it->path(), std::move(*b), meta ? meta_name(*meta) : std::string()});
        }
    }
    return out;
}

}  // namespace

bool is_xbox_profile(const std::uint8_t* b, std::size_t n) {
    return n >= kXboxMinBytes && n <= kXboxProfileBytes && g32(b) == kVersion &&
           word_sum(b, kXboxChecksumOffset) == g32(b + kXboxChecksumOffset);
}

Bytes game_save_from_xbox(const std::vector<Bytes>& profiles) {
    Bytes out(kGameBytes, 0);
    const Bytes* newest = nullptr;
    for (const Bytes& p : profiles)
        if (!newest || g32(p.data() + kProfiles) > g32(newest->data() + kProfiles)) newest = &p;
    if (newest) std::memcpy(out.data(), newest->data(), kProfiles);   // version, record tables, options
    else out[0] = kVersion;
    for (int i = 0; i < kXboxMaxProfiles; ++i) {
        std::uint8_t* slot = out.data() + kProfiles + std::size_t(i) * kProfileSize;
        if (std::size_t(i) < profiles.size()) std::memcpy(slot, profiles[i].data() + kProfiles, kProfileSize);
        else put_empty_profile(slot);
    }
    const std::uint32_t sum = word_sum(out.data(), kGameChecksum);
    for (int i = 0; i < 4; ++i) out[kGameChecksum + i] = static_cast<std::uint8_t>(sum >> (8 * i));
    return out;
}

int xbox_profile_number(const std::string& file_name, const Bytes& meta) {
    if (const int n = profile_number_in(meta_name(meta))) return n;
    return profile_number_in(file_name);
}

void set_archive_reader(ArchiveReader reader) { g_archive_reader = reader; }

std::string release_shown(const std::string& folder) {
    const GameRelease* r = game_release(folder);
    return r && r->shown ? std::string(r->shown) : folder;
}

std::vector<XboxProfileFound> xbox_profiles_in(const fs::path& folder) {
    std::vector<XboxFile> files = xbox_files_in(folder);
    sort_xbox(files);
    std::vector<XboxProfileFound> out;
    for (const XboxFile& f : files) {
        XboxProfileFound p;
        p.file = f.where;
        p.save_name = f.save_name;
        for (std::size_t i = 0; i < 9; ++i) {   // the player's name: UTF-16 at the profile's +8, 9 units (UTF-8 here)
            const unsigned c = f.bytes[kProfiles + 8 + 2 * i] | f.bytes[kProfiles + 9 + 2 * i] << 8;
            if (c == 0) break;
            if (c < 0x80) p.player.push_back(static_cast<char>(c));
            else if (c < 0x800) { p.player.push_back(static_cast<char>(0xC0 | c >> 6)); p.player.push_back(static_cast<char>(0x80 | (c & 0x3F))); }
            else { p.player.push_back(static_cast<char>(0xE0 | c >> 12)); p.player.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F))); p.player.push_back(static_cast<char>(0x80 | (c & 0x3F))); }
        }
        out.push_back(std::move(p));
    }
    return out;
}

std::vector<fs::path> takedawn_save_folders(const XboxSaveHomes& h, bool windows, bool existing) {
    static const fs::path kTail = fs::path("Takedawn") / "UDATA" / "4541005b";
    std::vector<fs::path> out, seen;   // seen: as resolved (~/.steam/steam is often a link to ~/.local/share/Steam)
    auto add = [&](const fs::path& p) {
        std::error_code ec;
        if (p.empty()) return;
        fs::path real = fs::weakly_canonical(p, ec);
        if (ec) real = p.lexically_normal();
        if (std::find(seen.begin(), seen.end(), real) != seen.end()) return;
        if (existing && !fs::is_directory(p, ec)) return;
        seen.push_back(real);
        out.push_back(p);
    };
    if (windows) {
        if (!h.appdata.empty()) add(h.appdata / kTail);
        return out;
    }
    auto in_prefix = [&](const fs::path& prefix, const std::string& user) {   // a Wine prefix's roaming folders
        if (prefix.empty() || user.empty()) return;
        const fs::path u = prefix / "drive_c" / "users" / user;
        add(u / "AppData" / "Roaming" / kTail);
        add(u / "Application Data" / kTail);
    };
    in_prefix(h.wineprefix, h.user);
    if (!h.home.empty()) {
        in_prefix(h.home / ".wine", h.user);
        for (const fs::path& steam : {h.home / ".steam" / "steam", h.home / ".local" / "share" / "Steam"}) {
            std::error_code ec;
            for (fs::directory_iterator it(steam / "steamapps" / "compatdata", ec), end; !ec && it != end; it.increment(ec))
                in_prefix(it->path() / "pfx", "steamuser");
        }
    }
    return out;
}

namespace {
DiscReader g_disc_reader = nullptr;
}

Bytes game_icon_sys() {
    Bytes b(964, 0);
    std::memcpy(b.data(), "PS2D", 4);
    b[6] = 18;   // the title's second line starts at byte 18 (none: the whole title is one line)
    auto f32 = [&b](std::size_t at, float v) {
        std::uint32_t u;
        std::memcpy(&u, &v, 4);
        for (int i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(u >> (8 * i));
    };
    for (int k = 0; k < 4; ++k) f32(0x70 + 4 * k, -1.0f);   // the third light's direction
    for (std::size_t at = 0x80; at < 0xB0; at += 4) f32(at, 1.0f);   // the three lights' colours
    for (int k = 0; k < 4; ++k) f32(0xB0 + 4 * k, 0.5f);    // ambient
    static constexpr std::uint8_t kTitle[] = {0x82, 0x61, 0x82, 0x95, 0x82, 0x92, 0x82, 0x8E, 0x82,
                                              0x8F, 0x82, 0x95, 0x82, 0x94, 0x81, 0x40, 0x82, 0x52};   // "Burnout 3", full width
    std::memcpy(b.data() + 0xC0, kTitle, sizeof kTitle);
    for (std::size_t at : {0x104, 0x144, 0x184}) std::memcpy(b.data() + at, "view.ico", 8);   // list, copy, delete icons
    return b;
}

void set_disc_reader(DiscReader reader) { g_disc_reader = reader; }

bool complete_game_save_icons(Directories& dirs, std::string* why) {
    for (CardSaveDirectory& d : dirs) {
        if (d.name != kGameSaveDirectory) continue;
        const CardFile* save = nullptr;
        bool icon = false, view = false;
        for (const CardFile& f : d.files) {
            if (f.name == kGameSaveDirectory) save = &f;
            icon = icon || f.name == "icon.sys";
            view = view || f.name == "view.ico";
        }
        if (!save || (icon && view)) return true;
        CardFile like = *save;
        like.content.clear();
        std::vector<CardFile> add;
        if (!view) {
            CardFile v = like;
            v.name = "view.ico";
            if (!g_disc_reader || !g_disc_reader(kSaveIconOnDisc, v.content) || v.content.empty()) {
                if (why) *why = std::string("the save's icon (view.ico) is missing and the disc's ") + kSaveIconOnDisc + " cannot be read";
                return false;
            }
            add.push_back(std::move(v));
        }
        if (!icon) {
            CardFile i = like;
            i.name = "icon.sys";
            i.content = game_icon_sys();
            add.insert(add.begin(), std::move(i));
        }
        d.files.insert(d.files.begin(), add.begin(), add.end());
        return true;
    }
    return true;
}

// ---- import ----
std::optional<Directories> read_any(const fs::path& given, std::string* error) {
    std::error_code ec;
    // a file dialog picks files: PCSX2's own files stand for their folder (the folder card, or one save folder)
    const std::string leaf = given.filename().string();
    const fs::path p = leaf == "_pcsx2_superblock" || leaf == "_pcsx2_index" ? given.parent_path() : given;
    if (fs::is_directory(p, ec)) {
        // xboxsave: Xbox profile files in it (an Xbox save folder, its title's folder 4541005B, UDATA, or Profile_N files)
        if (auto x = xbox_files_in(p); !x.empty()) return xbox_directories(std::move(x));
        // a PCSX2 folder memory card (save folders inside) or one save folder (files only)
        bool has_subdirs = false;
        for (fs::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) {   // fsrobust: never throws
            std::error_code eec;
            const std::string n = it->path().filename().string();
            if (it->is_directory(eec) && !n.empty() && n.front() != '.') has_subdirs = true;
        }
        if (!has_subdirs) {
            auto d = load_save_folder(p, error);
            if (!d) return std::nullopt;
            return Directories{std::move(*d)};
        }
        std::vector<fs::path> folders;
        for (fs::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code eec;
            const std::string n = it->path().filename().string();
            if (it->is_directory(eec) && !n.empty() && n.front() != '.') folders.push_back(it->path());
        }
        std::sort(folders.begin(), folders.end());
        Directories out;
        for (const auto& f : folders) {
            auto d = load_save_folder(f, error);
            if (!d) return std::nullopt;
            out.push_back(std::move(*d));
        }
        return out;
    }
    auto b = read_file(p, error);
    if (!b) return std::nullopt;
    std::string why;
    if (b->size() >= 8 && std::memcmp(b->data(), kSavMagic, 8) == 0) {
        auto d = read_sav(*b, &why);
        if (!d) return fail<Directories>(error, p.string() + ": " + why);
        return d;
    }
    if (b->size() >= 12 && std::memcmp(b->data(), "Ps2PowerSave", 12) == 0) {
        auto d = read_max(*b, &why);
        if (!d) return fail<Directories>(error, p.string() + ": " + why);
        return Directories{std::move(*d)};
    }
    if (b->size() >= 28 && std::memcmp(b->data(), "Sony PS2 Memory Card Format ", 28) == 0) {
        auto d = read_card_image(b->data(), b->size(), &why);
        if (!d) return fail<Directories>(error, p.string() + ": " + why);
        return d;
    }
    if (b->size() >= 17 && std::memcmp(b->data() + 4, "SharkPortSave", 13) == 0) {   // saveconv: .sps / .xps
        auto d = read_xps(*b, &why);
        if (!d) return fail<Directories>(error, p.string() + ": " + why);
        return Directories{std::move(*d)};
    }
    if (is_xbox_profile(b->data(), b->size())) {   // xboxsave: one Xbox profile file (Profile 1, Profile_1, any name)
        const auto meta = read_file(p.parent_path() / "SaveMeta.xbx", nullptr);
        return xbox_directories({XboxFile{xbox_profile_number(p.filename().string(), meta ? *meta : Bytes{}), p, std::move(*b), {}}});
    }
    if (b->size() >= 4 && std::memcmp(b->data(), "PK\x03\x04", 4) == 0) {   // xboxsave: a zip of an Xbox save folder
        if (!g_archive_reader) return fail<Directories>(error, p.string() + ": a .zip: unzip it first, then import its folder");
        std::vector<ArchiveFile> files;
        if (!g_archive_reader(p, kXboxProfileBytes, files, &why)) return fail<Directories>(error, p.string() + ": " + why);
        std::vector<XboxFile> x;
        for (ArchiveFile& f : files) {
            if (!is_xbox_profile(f.bytes.data(), f.bytes.size())) continue;
            const std::size_t slash = f.name.find_last_of('/');
            const std::string folder = slash == std::string::npos ? std::string() : f.name.substr(0, slash + 1);
            const std::string base = slash == std::string::npos ? f.name : f.name.substr(slash + 1);
            Bytes meta;
            for (const ArchiveFile& m : files)
                if (m.name == folder + "SaveMeta.xbx") meta = m.bytes;
            x.push_back({xbox_profile_number(base, meta), fs::path(f.name), std::move(f.bytes), meta_name(meta)});
        }
        if (x.empty()) return fail<Directories>(error, p.string() + ": no Burnout 3 Xbox profile in the .zip");
        return xbox_directories(std::move(x));
    }
    if (auto d = read_psu(*b, &why)) return Directories{std::move(*d)};
    const std::string ext = lower_ext(p);
    return fail<Directories>(error, p.string() + ": not a save this build reads (" +
                                        (ext == ".psu" ? why
                                                       : std::string(".sav, .psu, .max, .xps, .ps2, a folder card, or an Xbox "
                                                                     "profile file, folder or .zip")) + ")");
}

const GameRelease* game_release(const std::string& folder) {
    for (const GameRelease& r : kGameReleases)
        if (folder == r.folder) return &r;
    return nullptr;
}

std::optional<Directories> game_save(const Directories& dirs, std::string* error, std::string* release) {
    for (const auto& d : dirs)
        if (d.name == kGameSaveDirectory) {
            if (release) *release = d.name;
            return Directories{d};
        }
    for (const GameRelease& r : kGameReleases)   // saveconv: another release's, under this game's name
        for (const auto& d : dirs)
            if (d.name == r.folder) {
                CardSaveDirectory out = d;
                out.name = kGameSaveDirectory;
                for (CardFile& f : out.files)
                    if (f.name == r.folder) f.name = kGameSaveDirectory;
                if (release) *release = d.name;
                return Directories{std::move(out)};
            }
    std::string names;
    for (const auto& d : dirs) names += (names.empty() ? "" : ", ") + d.name;
    return fail<Directories>(error, std::string("no Burnout 3 save (") + kGameSaveDirectory + ") in it" +
                                        (names.empty() ? std::string(" (empty)") : " (found: " + names + ")"));
}

bool game_save_intact(const Directories& game, std::string* why) {
    constexpr std::size_t kBytes = 61772, kChecksum = 0xF148;   // save_stats.h kGameSaveBytes, kChecksumOffset
    constexpr std::uint32_t kVersion = 0x10;                      // save_stats.h kGameSaveVersion
    auto say = [why](std::string w) { if (why) *why = std::move(w); return false; };
    for (const CardSaveDirectory& d : game) {
        if (d.name != kGameSaveDirectory) continue;
        for (const CardFile& f : d.files) {
            if (f.name != kGameSaveDirectory) continue;
            const Bytes& b = f.content;
            auto u32 = [&b](std::size_t o) {
                return std::uint32_t(b[o]) | std::uint32_t(b[o + 1]) << 8 | std::uint32_t(b[o + 2]) << 16 | std::uint32_t(b[o + 3]) << 24;
            };
            if (b.size() != kBytes) return say("the game's save is " + std::to_string(b.size()) + " bytes, not " + std::to_string(kBytes));
            if (u32(0) != kVersion) return say("the game's save has an unknown version (" + std::to_string(u32(0)) + ")");
            std::uint32_t sum = 0;
            for (std::size_t o = 0; o < kChecksum; o += 4) sum += u32(o);
            if (sum != u32(kChecksum)) return say("the game's save is damaged (its checksum does not match)");
            return true;
        }
        return say(std::string("no ") + kGameSaveDirectory + " file in the save");
    }
    return say(std::string("no Burnout 3 save (") + kGameSaveDirectory + ") in it");
}

}  // namespace b3native::save
