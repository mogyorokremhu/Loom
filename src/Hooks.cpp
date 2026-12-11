#include "Loom.hpp"

#include <cmath>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/GameStatsManager.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

using namespace loom;

namespace {
    double s_accum = 0.0; // leftover time of the TPS bypass
    int s_stuck = 0;
    int s_logged = 0;
}

// ---------------------------------------------------------------------------
// Speedhack / fixed-step rendering
// ---------------------------------------------------------------------------
class $modify(LoomScheduler, CCScheduler) {
    void update(float dt) {
        auto& L = Loom::get();
        if (renderer::active()) dt = renderer::dt();
        else if (L.speedActive() && PlayLayer::get()) dt *= L.effectiveSpeed();
        CCScheduler::update(dt);
    }
};

// ---------------------------------------------------------------------------
// Physics loop: TPS bypass, frame stepper, input record / replay
// ---------------------------------------------------------------------------
class $modify(LoomBaseLayer, GJBaseGameLayer) {
    bool isLoomLayer() {
        return !m_isEditor && PlayLayer::get() && static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this;
    }

    double getModifiedDelta(float dt) {
        auto& L = Loom::get();
        if (!L.tpsActive() || !this->isLoomLayer()) return GJBaseGameLayer::getModifiedDelta(dt);

        // Own accumulator: we do not rely on what the game keeps in m_extraDelta.
        double timeWarp = m_gameState.m_timeWarp;
        if (!(timeWarp > 0.0) || !std::isfinite(timeWarp)) timeWarp = 1.0;
        timeWarp = std::min(timeWarp, 1.0);
        double step = 1.0 / static_cast<double>(L.effectiveTps()) * timeWarp;
        double total = static_cast<double>(dt) + s_accum;
        double steps = std::floor(total / step + 1e-6);
        if (!std::isfinite(steps) || steps < 0.0) steps = 0.0;
        double newDelta = steps * step;
        s_accum = total - newDelta;

        if (s_logged < 8) {
            ++s_logged;
            log::info("[Loom] TPS dt={:.6f} tps={} timeWarp={} extra={} orig={:.6f} -> steps={} delta={:.6f}",
                dt, L.effectiveTps(), m_gameState.m_timeWarp, m_extraDelta,
                GJBaseGameLayer::getModifiedDelta(dt), steps, newDelta);
        }
        return newDelta;
    }

    void update(float dt) {
        auto& L = Loom::get();
        bool ours = L.enabled && this->isLoomLayer();
        if (ours && L.frameStepper) {
            if (!L.stepRequested) return;
            L.stepRequested = false;
            s_accum = 0.0;
            m_extraDelta = 0.0;
            dt = 1.f / L.effectiveTps(); // exactly one physics step
        }

        auto before = m_gameState.m_currentProgress;
        GJBaseGameLayer::update(dt);

        // Watchdog: if TPS bypass is on but the level never advances, switch it off
        // instead of leaving the player frozen.
        if (ours && L.tpsActive() && m_started && !L.frameStepper && !m_playerDied && dt > 0.f) {
            if (m_gameState.m_currentProgress == before) {
                if (++s_stuck > 30) {
                    s_stuck = 0;
                    L.tpsEnabled = false;
                    L.persist();
                    L.notify("TPS bypass did not advance the game and was turned off", false);
                    log::warn("[Loom] TPS watchdog tripped (tps={}, timeWarp={}, extra={})", L.tps, m_gameState.m_timeWarp, m_extraDelta);
                }
            } else {
                s_stuck = 0;
            }
        }
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto& L = Loom::get();
        if (!L.enabled || !this->isLoomLayer() || !m_started) {
            GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
            return;
        }
        L.frame = m_gameState.m_currentProgress;
        L.inStep = true;
        if (L.cheating()) L.completedWithCheats = true; // sticky for this attempt
        if (L.state == State::Replaying) L.runReplay(this);
        else if (L.state == State::Recording) L.recordPeriodic(this);
        if (L.autoclicker && L.state != State::Replaying) L.runAutoclicker(this);
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        L.inStep = false;
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto& L = Loom::get();
        if (L.enabled && this->isLoomLayer()) {
            bool fromReplay = L.inStep && L.state == State::Replaying;
            // While replaying, real inputs are dropped (replayed ones arrive inside a step).
            if (L.state == State::Replaying && L.ignoreInput && !fromReplay) return;
            if (L.state == State::Recording && m_player1 && !m_player1->m_isDead) {
                L.recordAction(this, static_cast<uint8_t>(button), down, !isPlayer1);
            }
            if (L.clickbot && button == 1) L.playClick(down);
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

// ---------------------------------------------------------------------------
// Level lifecycle, checkpoints, noclip, hitboxes
// ---------------------------------------------------------------------------
namespace {
    struct ExtraCheckpoint : CCObject {
        float rot[2] = {0, 0};
        double yVel[2] = {0, 0};
        double xVel[2] = {0, 0};
        bool hasRng = false;
        uint64_t rng = 0;
        static ExtraCheckpoint* create() {
            auto* r = new ExtraCheckpoint();
            r->autorelease();
            return r;
        }
    };
}

class $modify(LoomPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* label = nullptr;
        int renderTailFrames = 0;
        int renderIdle = 0;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        auto& L = Loom::get();
        s_accum = 0.0;
        s_stuck = 0;
        s_logged = 0;
        L.frame = 0;
        L.noclipDeaths = 0;
        L.stepRequested = false;

        auto* label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setScale(0.3f);
        label->setOpacity(160);
        label->setAnchorPoint({0.f, 1.f});
        auto win = CCDirector::get()->getWinSize();
        label->setPosition({6.f, win.height - 26.f}); // below the progress bar
        label->setZOrder(1000);
        m_uiLayer->addChild(label);
        m_fields->label = label;
        L.applySpeedToAudio();
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        s_accum = 0.0;
        s_stuck = 0;
        auto& L = Loom::get();
        L.onLevelReset(m_gameState.m_currentProgress);
        L.applySpeedToAudio();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& L = Loom::get();
        if (L.enabled && L.hitboxes && !m_isDebugDrawEnabled) {
            m_isDebugDrawEnabled = true;
            this->updateDebugDraw();
        } else if (!(L.enabled && L.hitboxes) && m_isDebugDrawEnabled && m_debugDrawNode) {
            // only turn it back off if we turned it on
            m_isDebugDrawEnabled = false;
            m_debugDrawNode->clear();
        }

        if (m_fields->label) {
            bool show = Mod::get()->getSettingValue<bool>("show-label") && !renderer::active();
            m_fields->label->setVisible(show);
            if (show) m_fields->label->setString(L.statusText().c_str());
        }

        if (renderer::active()) {
            renderer::prepareFrame(this);
            // If the swap hook never delivers a frame, give up instead of rendering nothing.
            if (!m_isPaused && renderer::framesWritten() == 0 && ++m_fields->renderIdle > 180) {
                m_fields->renderIdle = 0;
                log::warn("[Loom] no frame was captured within 3 seconds, the swap hook is not running");
                renderer::stop();
            }
            bool finished = L.state == State::Replaying && L.replayIdx >= L.macro.actions.size()
                && L.frame > L.macro.length();
            if (finished || m_hasCompletedLevel) {
                if (++m_fields->renderTailFrames > static_cast<int>(2.f / renderer::dt())) {
                    renderer::stop();
                    m_fields->renderTailFrames = 0;
                }
            }
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        auto& L = Loom::get();
        if (L.enabled && L.noclip) {
            // Everything is blocked, including the game's hidden "anti-cheat spike" (see below).
            ++L.noclipDeaths;
            return;
        }
        if (L.state == State::Replaying) {
            // Helps to find out why a replay died: where, and on what.
            log::info("[Loom] player died during the replay at frame {} (object id {})",
                m_gameState.m_currentProgress, object ? static_cast<int>(object->m_objectID) : -1);
        }
        PlayLayer::destroyPlayer(player, object);
    }

    // The game notices when damage was taken but the player did not die (noclip) and then
    // spawns a hidden spike that kills the player a little later. With noclip on, that check
    // is skipped, otherwise you would randomly die and respawn.
    void updateVerifyDamage() {
        auto& L = Loom::get();
        if (L.enabled && L.noclip) return;
        PlayLayer::updateVerifyDamage();
    }

    void levelComplete() {
        auto& L = Loom::get();
        if (L.cheating()) L.completedWithCheats = true;
        if (L.state == State::Recording) {
            if (Mod::get()->getSettingValue<bool>("autosave")) L.autosave();
            L.stop();
        }
        PlayLayer::levelComplete();
    }

    void onQuit() {
        auto& L = Loom::get();
        renderer::stop();
        if (L.state == State::Recording && Mod::get()->getSettingValue<bool>("autosave")) L.autosave();
        if (L.state != State::Idle) L.state = State::Idle;
        L.stepRequested = false;
        PlayLayer::onQuit();
    }

    CheckpointObject* createCheckpoint() {
        auto* cp = PlayLayer::createCheckpoint();
        auto& Lc = Loom::get();
        if (cp && (Lc.practiceFix || Lc.seedActive())) {
            auto* extra = ExtraCheckpoint::create();
            if (Lc.seedActive()) {
                extra->hasRng = true;
                extra->rng = GameToolbox::getfast_srand();
            }
            PlayerObject* players[2] = {m_player1, m_player2};
            for (int i = 0; i < 2; ++i) {
                if (!players[i]) continue;
                extra->rot[i] = players[i]->getRotation();
                extra->yVel[i] = players[i]->m_yVelocity;
                extra->xVel[i] = players[i]->m_platformerXVelocity;
            }
            cp->setUserObject("loom-extra"_spr, extra);
        }
        return cp;
    }

    void loadFromCheckpoint(CheckpointObject* cp) {
        PlayLayer::loadFromCheckpoint(cp);
        auto& L = Loom::get();
        if (cp) {
            if (auto* extra = typeinfo_cast<ExtraCheckpoint*>(cp->getUserObject("loom-extra"_spr))) {
                // Put the RNG back to where it was when the checkpoint was made, so random
                // triggers behave the same on every retry.
                if (extra->hasRng && L.seedActive()) GameToolbox::fast_srand(extra->rng);

                if (L.practiceFix) {
                    PlayerObject* players[2] = {m_player1, m_player2};
                    for (int i = 0; i < 2; ++i) {
                        if (!players[i]) continue;
                        players[i]->setRotation(extra->rot[i]);
                        players[i]->m_yVelocity = extra->yVel[i];
                        players[i]->m_platformerXVelocity = extra->xVel[i];
                    }
                }
            }
        }
        L.onLevelReset(m_gameState.m_currentProgress);
    }
};

// ---------------------------------------------------------------------------
// Safe mode: do not save progress made with cheats
// ---------------------------------------------------------------------------
class $modify(LoomLevel, GJGameLevel) {
    void savePercentage(int percent, bool isPracticeMode, int clicks, int attempts, bool isChkValid) {
        auto& L = Loom::get();
        if (L.enabled && L.safeMode && L.cheating()) return;
        GJGameLevel::savePercentage(percent, isPracticeMode, clicks, attempts, isChkValid);
    }
};

// Stars, orbs, diamonds and the "completed" flag are all awarded through the
// stats manager, so safe mode has to stop them there as well.
class $modify(LoomStats, GameStatsManager) {
    void completedLevel(GJGameLevel* level) {
        if (Loom::get().blockRewards()) return;
        GameStatsManager::completedLevel(level);
    }
    void completedStarLevel(GJGameLevel* level) {
        if (Loom::get().blockRewards()) return;
        GameStatsManager::completedStarLevel(level);
    }
    void completedDemonLevel(GJGameLevel* level) {
        if (Loom::get().blockRewards()) return;
        GameStatsManager::completedDemonLevel(level);
    }
    void incrementStat(char const* key, int amount) {
        if (Loom::get().blockRewards()) return;
        GameStatsManager::incrementStat(key, amount);
    }
};

// ---------------------------------------------------------------------------
// Entry points for the menu
// ---------------------------------------------------------------------------
class $modify(LoomPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto win = CCDirector::get()->getWinSize();
        auto* spr = CCSprite::create("loom-icon.png"_spr);
        if (!spr) spr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn02_001.png");
        spr->setScale(0.75f);
        auto* btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(LoomPause::onLoom));
        auto* menu = CCMenu::create();
        menu->addChild(btn);
        menu->setPosition({36.f, win.height - 36.f});
        this->addChild(menu);
    }

    void onLoom(CCObject*) { openMenu(); }
};

class $modify(LoomMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        auto* spr = CCSprite::create("loom-icon.png"_spr);
        if (!spr) spr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn02_001.png");
        spr->setScale(0.7f);
        auto* btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(LoomMenu::onLoom));
        auto* menu = CCMenu::create();
        menu->addChild(btn);
        auto win = CCDirector::get()->getWinSize();
        menu->setPosition({win.width - 30.f, win.height - 100.f});
        this->addChild(menu);
        return true;
    }

    void onLoom(CCObject*) { openMenu(); }
};

// ---------------------------------------------------------------------------
// Keybinds and startup
// ---------------------------------------------------------------------------
$on_mod(Loaded) {
    auto& L = Loom::get();
    L.restore();

    std::error_code ec;
    std::filesystem::create_directories(macroDir(), ec);
    std::filesystem::create_directories(clickDir() / "click", ec);
    std::filesystem::create_directories(clickDir() / "release", ec);

    auto bind = [](char const* key, auto fn) {
        KeybindSettingPressedEventV3(Mod::get(), key).listen([fn](Keybind const&, bool down, bool repeat, double) {
            if (down && !repeat) fn();
        }).leak();
    };
    auto flip = [](bool Loom::*field, char const* name, bool persist = true) {
        return [field, name, persist] {
            auto& L = Loom::get();
            L.*field = !(L.*field);
            if (persist) L.persist();
            L.notify(fmt::format("{} {}", name, L.*field ? "on" : "off"));
        };
    };
    auto inLevel = [](auto fn) {
        return [fn] {
            if (PlayLayer::get()) fn();
            else Loom::get().notify("Open a level first", false);
        };
    };

    // General
    bind("key-menu", [] { openMenu(); });
    bind("key-cloud", [] { openCloud(); });
    bind("key-editor", [] { openEditor(); });
    bind("key-enable", flip(&Loom::enabled, "Loom"));

    // Recording
    bind("key-record-toggle", inLevel([] { Loom::get().toggleRecording(); }));
    bind("key-record-start", inLevel([] { if (Loom::get().state != State::Recording) Loom::get().startRecording(); }));
    bind("key-record-stop", [] { if (Loom::get().state == State::Recording) Loom::get().stop(); });

    // Replaying
    bind("key-replay-toggle", inLevel([] { Loom::get().toggleReplaying(); }));
    bind("key-replay-start", inLevel([] { if (Loom::get().state != State::Replaying) Loom::get().startReplaying(); }));
    bind("key-replay-stop", [] { if (Loom::get().state == State::Replaying) Loom::get().stop(); });
    bind("key-stop", [] { Loom::get().stop(); });

    // Macro files
    bind("key-save", [] { Loom::get().quickSave(); });
    bind("key-load", [] { Loom::get().quickLoad(); });
    bind("key-clear", [] {
        auto& L = Loom::get();
        L.macro.clear();
        L.replayIdx = 0;
        L.notify("Macro cleared");
    });
    bind("key-render", [] { Loom::get().startRender(); });

    // Speed
    bind("key-stepper", [] {
        auto& L = Loom::get();
        L.frameStepper = !L.frameStepper;
        L.stepRequested = false;
        L.notify(L.frameStepper ? "Frame stepper on" : "Frame stepper off");
    });
    bind("key-step", [] {
        auto& L = Loom::get();
        if (L.frameStepper) L.stepRequested = true;
    });
    bind("key-tps", flip(&Loom::tpsEnabled, "TPS bypass"));
    bind("key-speed", [] {
        auto& L = Loom::get();
        L.speedEnabled = !L.speedEnabled;
        L.persist();
        L.applySpeedToAudio();
        L.notify(L.speedEnabled ? "Speedhack on" : "Speedhack off");
    });

    // Hacks
    bind("key-noclip", flip(&Loom::noclip, "Noclip"));
    bind("key-safemode", flip(&Loom::safeMode, "Safe mode"));
    bind("key-hitboxes", flip(&Loom::hitboxes, "Hitboxes"));
    bind("key-clickbot", flip(&Loom::clickbot, "Clickbot"));
    bind("key-autoclicker", flip(&Loom::autoclicker, "Autoclicker"));
}
