#include "Loom.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>

namespace loom {
    Loom& Loom::get() {
        static Loom instance;
        return instance;
    }

    // ---- persistence ----------------------------------------------------

    void Loom::restore() {
        auto* m = Mod::get();
        tps = m->getSavedValue<float>("tps", 240.f);
        speed = m->getSavedValue<float>("speed", 1.f);
        tpsEnabled = m->getSavedValue<bool>("tps-enabled", false);
        speedEnabled = m->getSavedValue<bool>("speed-enabled", false);
        noclip = m->getSavedValue<bool>("noclip", false);
        safeMode = m->getSavedValue<bool>("safe-mode", true);
        hitboxes = m->getSavedValue<bool>("hitboxes", false);
        practiceFix = m->getSavedValue<bool>("practice-fix", true);
        frameFixes = m->getSavedValue<bool>("frame-fixes", true);
        fixInterval = std::clamp(m->getSavedValue<int>("fix-interval", 8), 0, 240);
        clickbot = m->getSavedValue<bool>("clickbot", false);
        autoclicker = m->getSavedValue<bool>("autoclicker", false);
        acHold = m->getSavedValue<int>("ac-hold", 1);
        acRelease = m->getSavedValue<int>("ac-release", 1);
        acP1 = m->getSavedValue<bool>("ac-p1", true);
        acP2 = m->getSavedValue<bool>("ac-p2", false);
        ignoreInput = m->getSavedValue<bool>("ignore-input", true);
        enabled = m->getSavedValue<bool>("enabled", true);
        fixedSeed = m->getSavedValue<bool>("seed-fixed", false);
        seedValue = static_cast<uint64_t>(m->getSavedValue<int64_t>("seed-value", 1));
        if (tps < 1.f) tps = 240.f;
        if (speed <= 0.f) speed = 1.f;
    }

    void Loom::persist() const {
        auto* m = Mod::get();
        m->setSavedValue("tps", tps);
        m->setSavedValue("speed", speed);
        m->setSavedValue("tps-enabled", tpsEnabled);
        m->setSavedValue("speed-enabled", speedEnabled);
        m->setSavedValue("noclip", noclip);
        m->setSavedValue("safe-mode", safeMode);
        m->setSavedValue("hitboxes", hitboxes);
        m->setSavedValue("practice-fix", practiceFix);
        m->setSavedValue("frame-fixes", frameFixes);
        m->setSavedValue("fix-interval", fixInterval);
        m->setSavedValue("clickbot", clickbot);
        m->setSavedValue("autoclicker", autoclicker);
        m->setSavedValue("ac-hold", acHold);
        m->setSavedValue("ac-release", acRelease);
        m->setSavedValue("ac-p1", acP1);
        m->setSavedValue("ac-p2", acP2);
        m->setSavedValue("ignore-input", ignoreInput);
        m->setSavedValue("enabled", enabled);
        m->setSavedValue("seed-fixed", fixedSeed);
        m->setSavedValue("seed-value", static_cast<int64_t>(seedValue));
    }

    // ---- derived values ---------------------------------------------------

    bool Loom::tpsActive() const { return enabled && tpsEnabled; }
    bool Loom::speedActive() const { return enabled && speedEnabled; }

    float Loom::effectiveTps() const {
        return tpsActive() ? std::max(tps, 1.f) : 240.f;
    }

    float Loom::effectiveSpeed() const {
        return speedActive() ? std::max(speed, 0.01f) : 1.f;
    }

    // Anything that changes how the level is played counts as a cheat. The flag
    // is sticky for the whole attempt (cleared when the level restarts from 0).
    bool Loom::cheating() const {
        if (completedWithCheats) return true;
        if (!enabled) return false;
        return noclip
            || (speedEnabled && std::abs(speed - 1.f) > 0.001f)
            || (tpsEnabled && std::abs(tps - 240.f) > 0.001f)
            || state == State::Replaying
            || autoclicker
            || frameStepper;
    }

    bool Loom::seedActive() const {
        return enabled && (fixedSeed || state != State::Idle);
    }

    bool Loom::blockRewards() const {
        return enabled && safeMode && completedWithCheats && PlayLayer::get();
    }

    // ---- state machine ------------------------------------------------------

    void Loom::notify(std::string const& text, bool good) const {
        Notification::create(text, good ? NotificationIcon::Success : NotificationIcon::Error, 1.f)->show();
    }

    void Loom::startRecording() {
        state = State::Recording;
        macro.clear();
        macro.hasSeed = false;
        macro.tps = effectiveTps();
        if (auto pl = PlayLayer::get()) {
            macro.levelId = pl->m_level->m_levelID;
            macro.levelName = pl->m_level->m_levelName;
            macro.platformer = pl->m_isPlatformer;
        }
        macro.author = authorName();
        notify("Recording");
    }

    void Loom::startReplaying() {
        if (macro.empty()) {
            notify("No macro loaded", false);
            return;
        }
        state = State::Replaying;
        replayIdx = macro.indexAt(frame);
        notify("Replaying");
    }

    void Loom::stop() {
        if (state == State::Idle) return;
        state = State::Idle;
        m_acDown[0] = m_acDown[1] = false;
        notify("Stopped");
    }

    void Loom::toggleRecording() {
        if (state == State::Recording) stop();
        else startRecording();
    }

    void Loom::toggleReplaying() {
        if (state == State::Replaying) stop();
        else startReplaying();
    }

    void Loom::setMacro(Macro m) {
        macro = std::move(m);
        replayIdx = 0;
        if (macro.tps >= 1.f && std::abs(macro.tps - 240.f) > 0.01f) {
            tps = macro.tps;
            tpsEnabled = true;
        } else {
            tpsEnabled = false;
        }
        persist();
    }

    // Called after the level reset (death, restart, practice checkpoint load).
    void Loom::onLevelReset(uint32_t resetFrame) {
        frame = resetFrame;
        m_acCounter = 0;
        m_acDown[0] = m_acDown[1] = false;
        if (state == State::Recording) {
            macro.truncateFrom(resetFrame);
        } else if (state == State::Replaying) {
            replayIdx = macro.indexAt(resetFrame);
        }
        if (resetFrame == 0) {
            driftLogged = 0;
            completedWithCheats = false;
            applySeedAtStart();
        }
    }

    // Called whenever an attempt starts from frame 0.
    void Loom::applySeedAtStart() {
        if (!enabled) return;
        if (state == State::Replaying && macro.hasSeed) {
            GameToolbox::fast_srand(macro.seed);
        } else if (fixedSeed) {
            GameToolbox::fast_srand(seedValue);
        }
        if (state == State::Recording) {
            macro.hasSeed = true;
            macro.seed = GameToolbox::getfast_srand();
        }
        if (seedActive()) log::info("[Loom] RNG seed at the start of the attempt: {}", GameToolbox::getfast_srand());
    }

    // ---- replay -----------------------------------------------------------------

    static void applyFix(PlayerObject* p, PlayerFix const& f) {
        if (!p) return;
        p->setPosition({f.x, f.y});
        p->setRotation(f.rot);
        p->m_yVelocity = f.yVel;
    }

    static PlayerFix captureFix(PlayerObject* p) {
        PlayerFix f;
        if (!p) return f;
        f.x = p->getPositionX();
        f.y = p->getPositionY();
        f.rot = p->getRotation();
        f.yVel = p->m_yVelocity;
        return f;
    }

    void Loom::runReplay(GJBaseGameLayer* layer) {
        // Pull the player back onto the recorded path. This runs on every recorded frame (not only
        // on clicks), so small physics differences cannot build up and push the icon into walls.
        if (frameFixes && !macro.fixes.empty()) {
            auto it = std::lower_bound(macro.fixes.begin(), macro.fixes.end(), frame,
                [](Fix const& f, uint32_t fr) { return f.frame < fr; });
            if (it != macro.fixes.end() && it->frame == frame) {
                if (driftLogged < 10 && layer->m_player1) {
                    float dx = layer->m_player1->getPositionX() - it->p1.x;
                    float dy = layer->m_player1->getPositionY() - it->p1.y;
                    if (std::abs(dx) > 0.05f || std::abs(dy) > 0.05f) {
                        ++driftLogged;
                        log::info("[Loom] replay drift at frame {}: dx={:.3f} dy={:.3f}", frame, dx, dy);
                    }
                }
                applyFix(layer->m_player1, it->p1);
                if (it->hasP2) applyFix(layer->m_player2, it->p2);
            }
        }
        while (replayIdx < macro.actions.size() && macro.actions[replayIdx].frame <= frame) {
            auto const& a = macro.actions[replayIdx];
            layer->handleButton(a.down, a.button, !a.p2);
            ++replayIdx;
        }
    }

    // Stores the player's state every `fixInterval` frames while recording.
    void Loom::recordPeriodic(GJBaseGameLayer* layer) {
        if (!frameFixes || fixInterval <= 0 || frame % static_cast<uint32_t>(fixInterval) != 0) return;
        if (!layer->m_player1 || layer->m_player1->m_isDead) return;
        if (!macro.fixes.empty() && macro.fixes.back().frame >= frame) return; // already stored this frame
        Fix fx;
        fx.frame = frame;
        fx.p1 = captureFix(layer->m_player1);
        fx.hasP2 = layer->m_player2 && layer->m_player2->isVisible();
        if (fx.hasP2) fx.p2 = captureFix(layer->m_player2);
        macro.fixes.push_back(fx);
    }

    void Loom::recordAction(GJBaseGameLayer* layer, uint8_t button, bool down, bool p2) {
        uint32_t f = inStep ? frame : layer->m_gameState.m_currentProgress;
        macro.actions.push_back({f, button, down, p2});
        if (frameFixes) {
            Fix fx;
            fx.frame = f;
            fx.p1 = captureFix(layer->m_player1);
            fx.hasP2 = layer->m_player2 && layer->m_player2->isVisible();
            if (fx.hasP2) fx.p2 = captureFix(layer->m_player2);
            if (macro.fixes.empty() || macro.fixes.back().frame != f) macro.fixes.push_back(fx);
        }
    }

    // ---- autoclicker ----------------------------------------------------------------

    void Loom::runAutoclicker(GJBaseGameLayer* layer) {
        int hold = std::max(acHold, 1);
        int release = std::max(acRelease, 1);
        uint32_t cycle = static_cast<uint32_t>(hold + release);
        bool shouldHold = (m_acCounter % cycle) < static_cast<uint32_t>(hold);
        ++m_acCounter;
        for (int i = 0; i < 2; ++i) {
            if (!(i == 0 ? acP1 : acP2)) continue;
            if (shouldHold != m_acDown[i]) {
                m_acDown[i] = shouldHold;
                layer->handleButton(shouldHold, 1, i == 0);
            }
        }
    }

    // ---- clickbot ---------------------------------------------------------------------

    static std::vector<std::string> listSounds(fs::path const& dir) {
        std::vector<std::string> out;
        std::error_code ec;
        for (auto const& e : fs::directory_iterator(dir, ec)) {
            if (!e.is_regular_file()) continue;
            auto ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == ".ogg" || ext == ".mp3" || ext == ".wav") out.push_back(e.path().string());
        }
        return out;
    }

    void Loom::playClick(bool down) {
        static std::mt19937 rng{std::random_device{}()};
        auto files = listSounds(clickDir() / (down ? "click" : "release"));
        if (files.empty()) return;
        auto& path = files[std::uniform_int_distribution<size_t>(0, files.size() - 1)(rng)];
        float vol = static_cast<float>(Mod::get()->getSettingValue<double>("click-volume"));
        FMODAudioEngine::sharedEngine()->playEffect(path, 1.f, 0.f, vol);
    }

    void Loom::applySpeedToAudio() {
        auto* e = FMODAudioEngine::sharedEngine();
        if (e && e->m_backgroundMusicChannel) e->m_backgroundMusicChannel->setPitch(effectiveSpeed());
    }

    // ---- misc ---------------------------------------------------------------------------

    void Loom::autosave() {
        if (macro.empty()) return;
        auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        auto name = fmt::format("level_{}_{}.loom", macro.levelId, static_cast<long long>(t));
        auto res = macro.save(autosaveDir() / name);
        if (res) notify("Autosaved " + name);
        else notify("Autosave failed", false);
    }

    bool Loom::quickSave() {
        if (macro.empty()) {
            notify("Nothing to save", false);
            return false;
        }
        auto base = macro.levelName.empty() ? std::string("macro") : macro.levelName;
        for (auto& c : base) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-')) c = '_';
        fs::path path;
        for (int i = 1;; ++i) {
            path = macroDir() / fmt::format("{}_{}_{}.loom", base, macro.levelId, i);
            if (!fs::exists(path)) break;
        }
        macro.name = path.stem().string();
        auto res = macro.save(path);
        notify(res ? "Saved " + macro.name : "Save failed", static_cast<bool>(res));
        return static_cast<bool>(res);
    }

    bool Loom::quickLoad() {
        std::error_code ec;
        fs::path newest;
        fs::file_time_type newestTime{};
        for (auto const& entry : fs::directory_iterator(macroDir(), ec)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".loom") continue;
            auto t = entry.last_write_time(ec);
            if (newest.empty() || t > newestTime) {
                newest = entry.path();
                newestTime = t;
            }
        }
        if (newest.empty()) {
            notify("No saved macros", false);
            return false;
        }
        auto res = Macro::load(newest);
        if (!res) {
            notify("Load failed: " + res.unwrapErr(), false);
            return false;
        }
        setMacro(std::move(res.unwrap()));
        notify("Loaded " + macro.name);
        return true;
    }

    bool Loom::startRender() {
        return startRender(renderer::loadOptions());
    }

    bool Loom::startRender(renderer::Options const& options) {
        auto* pl = PlayLayer::get();
        if (!pl) { notify("Open the level the macro was made for first", false); return false; }
        if (macro.empty()) { notify("Load a macro first", false); return false; }
        if (renderer::active()) { notify("Already rendering", false); return false; }
        if (!renderer::start(fmt::format("{}_{}", macro.levelId, macro.name), options)) return false;
        startReplaying();
        pl->resetLevelFromStart();
        notify("Resume the game to start rendering");
        return true;
    }

    std::string Loom::authorName() {
        auto* am = GJAccountManager::get();
        if (am && am->m_accountID > 0 && !am->m_username.empty()) return am->m_username;
        return "Anonymous";
    }

    std::string Loom::statusText() const {
        char const* s = state == State::Recording ? "Recording" : state == State::Replaying ? "Replaying" : "Idle";
        if (!enabled) return "Loom: Disabled";
        std::string out = fmt::format("Loom: {} | Frame {} | {:.0f} TPS", s, frame, effectiveTps());
        if (speedEnabled) out += fmt::format(" | {:.2f}x", speed);
        if (frameStepper) out += " | Stepper";
        if (noclip) out += fmt::format(" | Noclip ({})", noclipDeaths);
        if (renderer::active()) out += " | Rendering";
        return out;
    }
}
