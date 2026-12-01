#include "Loom.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>

namespace loom {
    namespace {
        constexpr char MAGIC[4] = {'L', 'O', 'O', 'M'};
        constexpr uint16_t VERSION = 1;

        struct Writer {
            std::vector<uint8_t> buf;
            template <class T>
            void put(T v) {
                static_assert(std::is_trivially_copyable_v<T>);
                auto p = reinterpret_cast<uint8_t const*>(&v);
                buf.insert(buf.end(), p, p + sizeof(T));
            }
            void str(std::string const& s) {
                put<uint16_t>(static_cast<uint16_t>(std::min<size_t>(s.size(), 0xFFFF)));
                buf.insert(buf.end(), s.begin(), s.begin() + std::min<size_t>(s.size(), 0xFFFF));
            }
            void fix(PlayerFix const& f) {
                put(f.x); put(f.y); put(f.rot); put(f.yVel);
            }
        };

        struct Reader {
            std::vector<uint8_t> const& buf;
            size_t pos = 0;
            bool ok = true;
            template <class T>
            T get() {
                T v{};
                if (pos + sizeof(T) > buf.size()) { ok = false; return v; }
                std::memcpy(&v, buf.data() + pos, sizeof(T));
                pos += sizeof(T);
                return v;
            }
            std::string str() {
                auto n = get<uint16_t>();
                if (pos + n > buf.size()) { ok = false; return {}; }
                std::string s(reinterpret_cast<char const*>(buf.data() + pos), n);
                pos += n;
                return s;
            }
            PlayerFix fix() {
                PlayerFix f;
                f.x = get<float>(); f.y = get<float>(); f.rot = get<float>(); f.yVel = get<double>();
                return f;
            }
        };
    }

    void Macro::clear() {
        actions.clear();
        fixes.clear();
    }

    uint32_t Macro::length() const {
        return actions.empty() ? 0 : actions.back().frame;
    }

    void Macro::truncateFrom(uint32_t frame) {
        std::erase_if(actions, [&](Action const& a) { return a.frame >= frame; });
        std::erase_if(fixes, [&](Fix const& f) { return f.frame >= frame; });
    }

    size_t Macro::indexAt(uint32_t frame) const {
        auto it = std::lower_bound(actions.begin(), actions.end(), frame,
            [](Action const& a, uint32_t f) { return a.frame < f; });
        return static_cast<size_t>(it - actions.begin());
    }

    std::vector<uint8_t> Macro::serialize() const {
        Writer w;
        w.buf.insert(w.buf.end(), MAGIC, MAGIC + 4);
        w.put<uint16_t>(VERSION);
        w.put<float>(tps);
        w.put<uint32_t>(levelId);
        w.put<uint8_t>(platformer ? 1 : 0);
        w.str(name);
        w.str(author);
        w.str(levelName);
        w.put<uint32_t>(static_cast<uint32_t>(actions.size()));
        for (auto const& a : actions) {
            w.put<uint32_t>(a.frame);
            w.put<uint8_t>(a.button);
            w.put<uint8_t>((a.down ? 1 : 0) | (a.p2 ? 2 : 0));
        }
        w.put<uint32_t>(static_cast<uint32_t>(fixes.size()));
        for (auto const& f : fixes) {
            w.put<uint32_t>(f.frame);
            w.put<uint8_t>(f.hasP2 ? 1 : 0);
            w.fix(f.p1);
            if (f.hasP2) w.fix(f.p2);
        }
        // Optional trailer (older readers, and the cloud server, simply ignore it).
        w.put<uint8_t>(hasSeed ? 1 : 0);
        w.put<uint64_t>(seed);

        return std::move(w.buf);
    }

    Result<> Macro::save(fs::path const& path) const {
        auto bytes = this->serialize();
        std::error_code ec;
        fs::create_directories(path.parent_path(), ec);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) return Err("Could not open file for writing");
        out.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!out) return Err("Failed to write file");
        return Ok();
    }

    Result<Macro> Macro::load(fs::path const& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) return Err("Could not open file");
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        return Macro::deserialize(data);
    }

    Result<Macro> Macro::deserialize(std::vector<uint8_t> const& data) {
        if (data.size() < 6 || std::memcmp(data.data(), MAGIC, 4) != 0) return Err("Not a Loom macro");

        Reader r{data, 4};
        auto ver = r.get<uint16_t>();
        if (ver != VERSION) return Err("Unsupported macro version " + std::to_string(ver));

        Macro m;
        m.tps = r.get<float>();
        m.levelId = r.get<uint32_t>();
        m.platformer = r.get<uint8_t>() != 0;
        m.name = r.str();
        m.author = r.str();
        m.levelName = r.str();

        auto n = r.get<uint32_t>();
        if (!r.ok || n > 50'000'000) return Err("Corrupt macro");
        m.actions.reserve(n);
        for (uint32_t i = 0; i < n && r.ok; ++i) {
            Action a;
            a.frame = r.get<uint32_t>();
            a.button = r.get<uint8_t>();
            auto fl = r.get<uint8_t>();
            a.down = fl & 1;
            a.p2 = fl & 2;
            m.actions.push_back(a);
        }
        auto nf = r.get<uint32_t>();
        if (!r.ok || nf > 50'000'000) return Err("Corrupt macro");
        m.fixes.reserve(nf);
        for (uint32_t i = 0; i < nf && r.ok; ++i) {
            Fix f;
            f.frame = r.get<uint32_t>();
            f.hasP2 = r.get<uint8_t>() != 0;
            f.p1 = r.fix();
            if (f.hasP2) f.p2 = r.fix();
            m.fixes.push_back(f);
        }
        if (!r.ok) return Err("Macro file is truncated");
        if (r.pos + 9 <= data.size()) {
            m.hasSeed = r.get<uint8_t>() == 1;
            m.seed = r.get<uint64_t>();
        }
        if (m.tps < 1.f) m.tps = 240.f;
        return Ok(std::move(m));
    }

    fs::path saveDir() { return fs::path(Mod::get()->getSaveDir().string()); }
    fs::path macroDir() { return saveDir() / "macros"; }
    fs::path autosaveDir() { return saveDir() / "autosave"; }
    fs::path clickDir() { return saveDir() / "clicks"; }
    fs::path renderDir() { return saveDir() / "renders"; }
}
