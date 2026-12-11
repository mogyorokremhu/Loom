#pragma once
#include <Geode/Geode.hpp>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace loom {
    using namespace geode::prelude;
    namespace fs = std::filesystem;

    // Options chosen when a render is started (see the Render popup).
    namespace renderer {
        struct Options {
            int width = 0;   // 0 = keep the window size
            int height = 0;
            int fps = 60;
            bool progressBar = true;
            bool percentage = true;
            // Hide every other mod's / the game's on-screen GUI and disconnect Globed while rendering.
            bool clean = false;
        };
        Options loadOptions();
        void saveOptions(Options const& options);
    }

    enum class State : uint8_t { Idle, Recording, Replaying };

    // PlayerButton ids used by the game: 1 = jump, 2 = left, 3 = right.
    struct Action {
        uint32_t frame = 0;
        uint8_t button = 1;
        bool down = true;
        bool p2 = false;
    };

    // Player snapshot stored at click frames ("frame fixes").
    struct PlayerFix {
        float x = 0, y = 0, rot = 0;
        double yVel = 0;
    };
    struct Fix {
        uint32_t frame = 0;
        PlayerFix p1;
        PlayerFix p2;
        bool hasP2 = false;
    };

    struct Macro {
        std::string name = "untitled";
        std::string author;
        std::string levelName;
        uint32_t levelId = 0;
        float tps = 240.f;
        bool platformer = false;
        std::vector<Action> actions;
        std::vector<Fix> fixes;
        // Random number generator state at frame 0. Restored when the macro is replayed so random
        // triggers play out the same way as when it was recorded.
        bool hasSeed = false;
        uint64_t seed = 0;

        void clear();
        bool empty() const { return actions.empty(); }
        uint32_t length() const;
        // Removes every action / fix with frame >= `frame`.
        void truncateFrom(uint32_t frame);
        // Index of the first action with frame >= `frame`.
        size_t indexAt(uint32_t frame) const;

        std::vector<uint8_t> serialize() const;
        static Result<Macro> deserialize(std::vector<uint8_t> const& data);
        Result<> save(fs::path const& path) const;
        static Result<Macro> load(fs::path const& path);
    };

    fs::path saveDir();
    fs::path macroDir();
    fs::path autosaveDir();
    fs::path clickDir();
    fs::path renderDir();

    class Loom {
    public:
        static Loom& get();

        // --- run state ---
        State state = State::Idle;
        Macro macro;
        size_t replayIdx = 0;
        uint32_t frame = 0;   // frame of the step currently being processed
        bool inStep = false;  // true while inside processCommands
        bool stepRequested = false;
        int noclipDeaths = 0;
        bool completedWithCheats = false;

        // --- settings (persisted) ---
        float tps = 240.f;
        float speed = 1.f;
        bool tpsEnabled = false;
        bool speedEnabled = false;
        bool frameStepper = false;
        bool noclip = false;
        bool safeMode = true;
        bool hitboxes = false;
        bool practiceFix = true;
        bool frameFixes = true;
        int fixInterval = 8;   // record the player's state every N frames (0 = only on clicks)
        int driftLogged = 0;   // how many replay corrections were logged in this attempt
        bool clickbot = false;
        bool autoclicker = false;
        int acHold = 1;
        int acRelease = 1;
        bool acP1 = true;
        bool acP2 = false;
        bool ignoreInput = true; // block real inputs while replaying
        bool enabled = true;     // master switch: when off every Loom feature is bypassed
        bool fixedSeed = false;  // always start attempts with `seedValue` as the RNG seed
        uint64_t seedValue = 1;

        void restore();
        void persist() const;

        float effectiveTps() const;
        float effectiveSpeed() const;
        bool tpsActive() const;
        bool speedActive() const;
        bool cheating() const;
        // True once a level was completed with cheats and Safe mode is on:
        // all rewards (stars, orbs, completion, percentages) are blocked.
        bool blockRewards() const;
        // RNG control is on: a fixed seed is chosen, or a macro is being recorded / replayed.
        bool seedActive() const;

        void startRecording();
        void startReplaying();
        void stop();
        void toggleRecording();
        void toggleReplaying();
        void setMacro(Macro m);

        // Hook helpers (called from game hooks)
        void onLevelReset(uint32_t resetFrame);
        void applySeedAtStart();
        void runReplay(GJBaseGameLayer* layer);
        void runAutoclicker(GJBaseGameLayer* layer);
        void recordAction(GJBaseGameLayer* layer, uint8_t button, bool down, bool p2);
        void recordPeriodic(GJBaseGameLayer* layer);
        void playClick(bool down);
        void applySpeedToAudio();
        void autosave();
        bool quickSave();
        bool quickLoad();
        bool startRender();  // renders with the last used options
        bool startRender(renderer::Options const& options);

        // Account name when logged in to a Geometry Dash account, otherwise "Anonymous".
        static std::string authorName();

        std::string statusText() const;
        void notify(std::string const& text, bool good = true) const;

    private:
        uint32_t m_acCounter = 0;
        bool m_acDown[2] = {false, false};
    };

    // Cloud (Cloud.cpp): talks to a Loom cloud server, see server/README.md
    namespace cloud {
        struct Entry {
            std::string id, name, author, levelName;
            uint32_t levelId = 0, frames = 0;
            float tps = 240.f;
            bool spotlight = false;
            int downloads = 0;
        };
        struct Me {
            std::string name;
            bool whitelisted = false;
            bool anonymous = false;
        };
        std::string baseUrl();
        bool configured();
        // Who the stored token belongs to (nullopt-like: error if there is no token yet).
        void me(std::function<void(Result<Me>)> cb);
        void list(uint32_t levelId, std::function<void(Result<std::vector<Entry>>)> cb);
        void download(std::string const& id, std::function<void(Result<Macro>)> cb);
        // The level ID is read from the macro itself. `spotlight` is only honoured for
        // whitelisted users. On success the bool says whether the macro got the spotlight.
        void upload(Macro const& macro, bool spotlight, std::function<void(Result<bool>)> cb);
    }

    // Renderer (Renderer.cpp)
    namespace renderer {
        bool active();
        bool start(std::string const& outName, Options const& options);
        void prepareFrame(PlayLayer* pl);  // hides GUI / applies the bar + percentage choice each frame
        void stop();
        void onSwap();        // called from the CCEGLView::swapBuffers hook
        int framesWritten();
        float dt();
    }

    // Menus
    void openMenu();
    void openRenderOptions();
    void openCloud();
    void openEditor();
}
