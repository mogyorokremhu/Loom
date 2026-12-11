#include "../Loom.hpp"
#include "Common.hpp"
#include "MacroPopups.hpp"
#include "../Links.hpp"
#include <Geode/utils/web.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/TextInput.hpp>
#include <cstdlib>
#include <optional>

using namespace loom;
using namespace loom::ui;

namespace {
    std::optional<float> numFromString(std::string const& s) {
        if (s.empty()) return std::nullopt;
        char* end = nullptr;
        float v = std::strtof(s.c_str(), &end);
        if (end == s.c_str()) return std::nullopt;
        return v;
    }

    // Layout (all numbers are in GD units). The popup is split into a tab column on the left, a
    // content panel on the right and a status bar underneath it.
    constexpr float W = 470.f;
    constexpr float H = 290.f;

    constexpr float TAB_X = 12.f, TAB_Y = 12.f, TAB_W = 94.f, TAB_H = 232.f;
    constexpr float CON_X = 114.f, CON_Y = 48.f, CON_W = 344.f, CON_H = 196.f;
    constexpr float BAR_X = 114.f, BAR_Y = 12.f, BAR_W = 344.f, BAR_H = 30.f;

    constexpr ccColor3B GOLD{255, 205, 90};
    constexpr ccColor3B RED{255, 110, 110};
    constexpr ccColor3B GREEN{130, 255, 150};
    constexpr ccColor3B GREY{190, 190, 190};
}

class LoomPopup : public Popup {
protected:
    CCNode* m_content = nullptr;  // origin = bottom-left of the content panel
    CCMenu* m_menu = nullptr;     // buttons of the active tab, child of m_content
    CCMenu* m_tabMenu = nullptr;
    CCLabelBMFont* m_statusLeft = nullptr;
    CCLabelBMFont* m_statusRight = nullptr;
    int m_tab = 0;

    bool init() {
        if (!Popup::init(W, H)) return false;
        this->setTitle("Loom");
        m_title->setColor(GOLD);

        auto version = fmt::format("Macro bot  |  {}", Mod::get()->getVersion().toVString());
        addLabel(m_mainLayer, version.c_str(), "chatFont.fnt", 0.6f, {W / 2.f, H - 36.f}, {0.5f, 0.5f}, GREY, 170);

        // Left column: tabs and quick links.
        panel(m_mainLayer, {TAB_X, TAB_Y}, {TAB_W, TAB_H}, 110);
        m_tabMenu = CCMenu::create();
        m_tabMenu->setPosition({0, 0});
        m_mainLayer->addChild(m_tabMenu, 5);

        // Right: content panel and the status bar.
        panel(m_mainLayer, {CON_X, CON_Y}, {CON_W, CON_H}, 110);
        panel(m_mainLayer, {BAR_X, BAR_Y}, {BAR_W, BAR_H}, 130);
        m_statusLeft = addLabel(m_mainLayer, "", "chatFont.fnt", 0.62f, {BAR_X + 10.f, BAR_Y + BAR_H / 2.f});
        m_statusRight = addLabel(m_mainLayer, "", "chatFont.fnt", 0.62f, {BAR_X + BAR_W - 10.f, BAR_Y + BAR_H / 2.f}, {1.f, 0.5f}, GREY);
        this->schedule(schedule_selector(LoomPopup::refreshStatus), 0.2f);
        this->refreshStatus(0.f);

        this->showTab(0);
        return true;
    }

    void refreshStatus(float) {
        auto& L = Loom::get();
        ccColor3B color = L.state == State::Recording ? RED : L.state == State::Replaying ? GREEN : GREY;
        m_statusLeft->setString(L.statusText().c_str());
        m_statusLeft->setColor(color);
        m_statusLeft->limitLabelWidth(BAR_W * 0.62f, 0.62f, 0.3f);
        m_statusRight->setString(fmt::format("{} actions  |  {} frames", L.macro.actions.size(), L.macro.length()).c_str());
    }

    // ---- left column -----------------------------------------------------------------
    void buildTabs() {
        m_tabMenu->removeAllChildrenWithCleanup(true);
        char const* names[] = {"Macro", "Speed", "Hacks", "Clicks"};
        for (int i = 0; i < 4; ++i) {
            // The open tab is the bright one, like a pressed button.
            auto* b = gdButton(names[i], 80, 0.55f, [this, i](auto) { this->showTab(i); },
                               i == m_tab ? "GJ_button_01.png" : "GJ_button_04.png");
            b->setPosition({TAB_X + TAB_W / 2.f, TAB_Y + TAB_H - 24.f - 30.f * static_cast<float>(i)});
            m_tabMenu->addChild(b);
        }
        divider(m_tabMenu, {TAB_X + 10.f, TAB_Y + 94.f}, TAB_W - 20.f);

        auto link = [this](char const* text, float y, geode::Function<void(CCMenuItemSpriteExtra*)> cb) {
            auto* b = gdButton(text, 80, 0.42f, std::move(cb), "GJ_button_02.png");
            b->setPosition({TAB_X + TAB_W / 2.f, TAB_Y + y});
            m_tabMenu->addChild(b);
        };
        link("Keybinds", 70.f, [](auto) { openSettingsPopup(Mod::get()); });
        link("Folders", 44.f, [](auto) {
            // Opens Loom's save folder, which holds macros/, renders/, autosave/ and clicks/.
            std::error_code ec;
            std::filesystem::create_directories(renderDir(), ec);
            file::openFolder(Mod::get()->getSaveDir());
        });
        link("Discord", 18.f, [](auto) {
            createQuickPopup("Discord", "Open the Loom Discord server in your browser?", "Cancel", "Open", [](auto*, bool open) {
                if (open) utils::web::openLinkInBrowser(DISCORD_URL);
            });
        });
    }

    void showTab(int tab) {
        m_tab = tab;
        this->buildTabs();
        if (m_content) m_content->removeFromParent();
        m_content = CCNode::create();
        m_content->setPosition({CON_X, CON_Y});
        m_mainLayer->addChild(m_content, 5);
        m_menu = CCMenu::create();
        m_menu->setPosition({0, 0});
        m_content->addChild(m_menu, 1);

        static char const* titles[] = {"Macro", "Speed", "Hacks", "Clicks"};
        addLabel(m_content, titles[tab], "goldFont.fnt", 0.6f, {14.f, CON_H - 18.f});
        divider(m_content, {14.f, CON_H - 32.f}, CON_W - 28.f);

        switch (tab) {
            case 0: buildMacro(); break;
            case 1: buildSpeed(); break;
            case 2: buildHacks(); break;
            default: buildClicks(); break;
        }
    }

    // ---- row helpers (positions are relative to the content panel) ------------------------
    CCMenuItemToggler* toggleAt(float x, float y, bool value, geode::Function<void(bool)> cb) {
        auto* t = CCMenuItemExt::createTogglerWithStandardSprites(0.62f, [cb = std::move(cb)](CCMenuItemToggler* tg) mutable {
            cb(!tg->isToggled()); // the callback fires before the state flips
            Loom::get().persist();
        });
        t->toggle(value);
        t->setPosition({x, y});
        m_menu->addChild(t);
        return t;
    }

    // Toggle on the left with its label to the right (single-column lists).
    void checkRow(char const* text, float y, bool value, geode::Function<void(bool)> cb, float x = 26.f) {
        toggleAt(x, y, value, std::move(cb));
        addLabel(m_content, text, "bigFont.fnt", 0.42f, {x + 20.f, y});
    }

    TextInput* numberBox(float x, float y, float width, std::string const& value, geode::Function<void(std::string const&)> cb,
                         CommonFilter filter = CommonFilter::UFloat) {
        auto* in = TextInput::create(width, "0", "bigFont.fnt");
        in->setCommonFilter(filter);
        in->setString(value);
        in->setCallback([cb = std::move(cb)](std::string const& v) mutable {
            cb(v);
            Loom::get().persist();
        });
        in->setPosition({x, y});
        m_content->addChild(in, 2);
        return in;
    }

    CCMenuItemSpriteExtra* actionButton(char const* text, float x, float y, geode::Function<void(CCMenuItemSpriteExtra*)> cb,
                                        char const* tex = "GJ_button_01.png") {
        auto* b = gdButton(text, 96, 0.6f, std::move(cb), tex);
        b->setPosition({x, y});
        m_menu->addChild(b);
        return b;
    }

    // ---- tabs --------------------------------------------------------------------------------
    void buildMacro() {
        constexpr float x1 = 62.f, x2 = 172.f, x3 = 282.f;
        constexpr float yA = 136.f, yB = 88.f, yC = 40.f;

        // Recording and playback (the big three).
        actionButton("Record", x1, yA, [](auto) {
            if (!PlayLayer::get()) return Loom::get().notify("Open a level first", false);
            Loom::get().toggleRecording();
        }, "GJ_button_06.png");
        actionButton("Replay", x2, yA, [](auto) {
            if (!PlayLayer::get()) return Loom::get().notify("Open a level first", false);
            Loom::get().toggleReplaying();
        }, "GJ_button_01.png");
        actionButton("Stop", x3, yA, [](auto) { Loom::get().stop(); }, "GJ_button_04.png");

        // Files.
        actionButton("Save", x1, yB, [](auto) { MacroListPopup::create(MacroListPopup::Mode::Save)->show(); });
        actionButton("Load", x2, yB, [](auto) { MacroListPopup::create(MacroListPopup::Mode::Load)->show(); });
        actionButton("Editor", x3, yB, [](auto) { MacroEditorPopup::create()->show(); }, "GJ_button_02.png");

        // Everything else.
        actionButton("Cloud", x1, yC, [](auto) { openCloud(); }, "GJ_button_02.png");
#ifdef GEODE_IS_DESKTOP
        actionButton("Render", x2, yC, [this](auto) { this->startRender(); }, "GJ_button_02.png");
#endif
        actionButton("Clear", x3, yC, [](auto) {
            createQuickPopup("Clear macro", "Discard the current macro?", "Cancel", "Clear", [](auto*, bool yes) {
                if (yes) {
                    Loom::get().macro.clear();
                    Loom::get().replayIdx = 0;
                }
            });
        }, "GJ_button_06.png");
    }

    void startRender() {
        this->onClose(nullptr);
        openRenderOptions();
    }

    void buildSpeed() {
        auto& L = Loom::get();
        constexpr float tx = 226.f, ix = 292.f;
        float y = 146.f;
        auto row = [&](char const* text, float yy) { addLabel(m_content, text, "bigFont.fnt", 0.4f, {14.f, yy}); };

        row("TPS bypass", y);
        toggleAt(tx, y, L.tpsEnabled, [](bool v) { Loom::get().tpsEnabled = v; });
        numberBox(ix, y, 70.f, fmt::format("{:g}", L.tps), [](std::string const& s) {
            if (auto v = numFromString(s)) if (*v >= 1.f) Loom::get().tps = *v;
        });
        y -= 30.f;
        row("Speedhack", y);
        toggleAt(tx, y, L.speedEnabled, [](bool v) {
            Loom::get().speedEnabled = v;
            Loom::get().applySpeedToAudio();
        });
        numberBox(ix, y, 70.f, fmt::format("{:g}", L.speed), [](std::string const& s) {
            if (auto v = numFromString(s)) if (*v > 0.f) {
                Loom::get().speed = *v;
                Loom::get().applySpeedToAudio();
            }
        });
        y -= 30.f;
        row("Fixed RNG seed", y);
        toggleAt(tx, y, L.fixedSeed, [](bool v) { Loom::get().fixedSeed = v; });
        numberBox(ix, y, 70.f, std::to_string(L.seedValue), [](std::string const& s) {
            // Parsed as an integer: a float would lose digits on long seeds.
            if (!s.empty()) Loom::get().seedValue = std::strtoull(s.c_str(), nullptr, 10);
        }, CommonFilter::Uint);
        y -= 30.f;
        row("Frame stepper (V / C)", y);
        toggleAt(tx, y, L.frameStepper, [](bool v) {
            Loom::get().frameStepper = v;
            Loom::get().stepRequested = false;
        });
        y -= 30.f;
        row("Ignore real input in replay", y);
        toggleAt(tx, y, L.ignoreInput, [](bool v) { Loom::get().ignoreInput = v; });
    }

    void buildHacks() {
        auto& L = Loom::get();
        float y = 146.f;
        constexpr float step = 24.f;
        checkRow("Loom enabled", y, L.enabled, [](bool v) { Loom::get().enabled = v; });
        y -= step;
        checkRow("Noclip", y, L.noclip, [](bool v) { Loom::get().noclip = v; });
        y -= step;
        checkRow("Safe mode (no rewards with cheats)", y, L.safeMode, [](bool v) { Loom::get().safeMode = v; });
        y -= step;
        checkRow("Show hitboxes", y, L.hitboxes, [](bool v) { Loom::get().hitboxes = v; });
        y -= step;
        checkRow("Practice fix", y, L.practiceFix, [](bool v) { Loom::get().practiceFix = v; });
        y -= step;
        checkRow("Frame fixes (record player state)", y, L.frameFixes, [](bool v) { Loom::get().frameFixes = v; });
        addLabel(m_content, "every", "bigFont.fnt", 0.34f, {262.f, y}, {0.f, 0.5f}, {190, 190, 190});
        numberBox(316.f, y, 44.f, std::to_string(L.fixInterval), [](std::string const& s) {
            if (!s.empty()) Loom::get().fixInterval = std::clamp(static_cast<int>(std::strtol(s.c_str(), nullptr, 10)), 0, 240);
        }, CommonFilter::Uint);
        addLabel(m_content, "frames", "bigFont.fnt", 0.34f, {342.f, y}, {1.f, 0.5f}, {190, 190, 190});
    }

    void buildClicks() {
        auto& L = Loom::get();

        checkRow("Clickbot", 144.f, L.clickbot, [](bool v) { Loom::get().clickbot = v; });
        addLabel(m_content, "Put .ogg / .mp3 / .wav files in clicks/click and clicks/release", "chatFont.fnt", 0.5f,
                 {46.f, 124.f}, {0.f, 0.5f}, GREY, 170);

        divider(m_content, {14.f, 108.f}, CON_W - 28.f);

        checkRow("Autoclicker", 90.f, L.autoclicker, [](bool v) { Loom::get().autoclicker = v; });
        addLabel(m_content, "Hold", "bigFont.fnt", 0.4f, {46.f, 60.f});
        numberBox(112.f, 60.f, 56.f, std::to_string(L.acHold), [](std::string const& s) {
            if (auto v = numFromString(s)) Loom::get().acHold = std::max(static_cast<int>(*v), 1);
        }, CommonFilter::Uint);
        addLabel(m_content, "Release", "bigFont.fnt", 0.4f, {170.f, 60.f});
        numberBox(256.f, 60.f, 56.f, std::to_string(L.acRelease), [](std::string const& s) {
            if (auto v = numFromString(s)) Loom::get().acRelease = std::max(static_cast<int>(*v), 1);
        }, CommonFilter::Uint);

        checkRow("Player 1", 28.f, L.acP1, [](bool v) { Loom::get().acP1 = v; });
        checkRow("Player 2", 28.f, L.acP2, [](bool v) { Loom::get().acP2 = v; }, 170.f);
    }

public:
    static LoomPopup* create() {
        auto* ret = new LoomPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

namespace loom {
    void openMenu() {
        if (CCDirector::get()->getRunningScene()->getChildByType<LoomPopup>(0)) return;
        LoomPopup::create()->show();
    }
}
