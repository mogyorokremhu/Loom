#include "Loom.hpp"

#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

using namespace loom;

// ---------------------------------------------------------------------------
// Speedhack / fixed-step rendering
// ---------------------------------------------------------------------------
class $modify(LoomScheduler, CCScheduler) {
    void update(float dt) {
        auto& L = Loom::get();
        if (renderer::active()) dt = renderer::dt();
        else if (L.speedEnabled && PlayLayer::get()) dt *= L.effectiveSpeed();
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
        if (!L.tpsEnabled || !this->isLoomLayer()) return GJBaseGameLayer::getModifiedDelta(dt);

        double timeWarp = std::min<double>(m_gameState.m_timeWarp, 1.0);
        double step = 1.0 / L.effectiveTps() * timeWarp;
        double total = dt + m_extraDelta;
        double steps = std::floor(total / step + 1e-9);
        double newDelta = steps * step;
        m_extraDelta = total - newDelta;
        return newDelta;
    }

    void update(float dt) {
        auto& L = Loom::get();
        if (L.frameStepper && this->isLoomLayer()) {
            if (!L.stepRequested) return;
            L.stepRequested = false;
            m_extraDelta = 0.0;
            dt = 1.f / L.effectiveTps(); // exactly one physics step
        }
        GJBaseGameLayer::update(dt);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto& L = Loom::get();
        if (!this->isLoomLayer() || !m_started) {
            GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
            return;
        }
        L.frame = m_gameState.m_currentProgress;
        L.inStep = true;
        if (L.state == State::Replaying) L.runReplay(this);
        if (L.autoclicker && L.state != State::Replaying) L.runAutoclicker(this);
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        L.inStep = false;
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto& L = Loom::get();
        if (this->isLoomLayer()) {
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
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        auto& L = Loom::get();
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
        auto& L = Loom::get();
        L.onLevelReset(m_gameState.m_currentProgress);
        L.applySpeedToAudio();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& L = Loom::get();
        if (L.hitboxes && !m_isDebugDrawEnabled) {
            m_isDebugDrawEnabled = true;
            this->updateDebugDraw();
        } else if (!L.hitboxes && m_isDebugDrawEnabled && m_debugDrawNode) {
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
            renderer::captureFrame();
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
        if (L.noclip && object != m_anticheatSpike) {
            ++L.noclipDeaths;
            return;
        }
        PlayLayer::destroyPlayer(player, object);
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
        if (cp && Loom::get().practiceFix) {
            auto* extra = ExtraCheckpoint::create();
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
        if (L.practiceFix && cp) {
            if (auto* extra = typeinfo_cast<ExtraCheckpoint*>(cp->getUserObject("loom-extra"_spr))) {
                PlayerObject* players[2] = {m_player1, m_player2};
                for (int i = 0; i < 2; ++i) {
                    if (!players[i]) continue;
                    players[i]->setRotation(extra->rot[i]);
                    players[i]->m_yVelocity = extra->yVel[i];
                    players[i]->m_platformerXVelocity = extra->xVel[i];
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
        if (L.safeMode && L.cheating()) return;
        GJGameLevel::savePercentage(percent, isPracticeMode, clicks, attempts, isChkValid);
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

    bind("key-menu", [] { openMenu(); });
    bind("key-record", [] {
        if (PlayLayer::get()) Loom::get().toggleRecording();
    });
    bind("key-replay", [] {
        if (PlayLayer::get()) Loom::get().toggleReplaying();
    });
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
    bind("key-noclip", [] {
        auto& L = Loom::get();
        L.noclip = !L.noclip;
        L.persist();
        L.notify(L.noclip ? "Noclip on" : "Noclip off");
    });
}
