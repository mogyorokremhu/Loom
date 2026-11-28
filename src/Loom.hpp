#pragma once
#include <Geode/Geode.hpp>
#include <filesystem>
#include <string>
#include <vector>

namespace loom {
    using namespace geode::prelude;
    namespace fs = std::filesystem;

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

        void clear();
        bool empty() const { return actions.empty(); }
        uint32_t length() const;
        // Removes every action / fix with frame >= `frame`.
        void truncateFrom(uint32_t frame);
        // Index of the first action with frame >= `frame`.
        size_t indexAt(uint32_t frame) const;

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
        bool clickbot = false;
        bool autoclicker = false;
        int acHold = 1;
        int acRelease = 1;
        bool acP1 = true;
        bool acP2 = false;
        bool ignoreInput = true; // block real inputs while replaying

        void restore();
        void persist() const;

        float effectiveTps() const;
        float effectiveSpeed() const;
        bool cheating() const;

        void startRecording();
        void startReplaying();
        void stop();
        void toggleRecording();
        void toggleReplaying();
        void setMacro(Macro m);

        // Hook helpers (called from game hooks)
        void onLevelReset(uint32_t resetFrame);
        void runReplay(GJBaseGameLayer* layer);
        void runAutoclicker(GJBaseGameLayer* layer);
        void recordAction(GJBaseGameLayer* layer, uint8_t button, bool down, bool p2);
        void playClick(bool down);
        void applySpeedToAudio();
        void autosave();

        std::string statusText() const;
        void notify(std::string const& text, bool good = true) const;

    private:
        uint32_t m_acCounter = 0;
        bool m_acDown[2] = {false, false};
    };

    // Renderer (Renderer.cpp)
    namespace renderer {
        bool active();
        bool start(std::string const& outName);
        void stop();
        void captureFrame();
        float dt();
    }

    // Menus
    void openMenu();
}
