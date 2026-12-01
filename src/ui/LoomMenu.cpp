#include "../Loom.hpp"
#include "MacroPopups.hpp"
#include "../Links.hpp"
#include <Geode/utils/web.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/TextInput.hpp>
#include <cstdlib>
#include <optional>

using namespace loom;

namespace {
    std::optional<float> numFromString(std::string const& s) {
        if (s.empty()) return std::nullopt;
        char* end = nullptr;
        float v = std::strtof(s.c_str(), &end);
        if (end == s.c_str()) return std::nullopt;
        return v;
    }

    constexpr float W = 420.f;
    constexpr float H = 270.f;
    constexpr float TAB_W = 92.f;

    CCMenuItemSpriteExtra* textButton(char const* text, float scale, geode::Function<void(CCMenuItemSpriteExtra*)> cb,
                                      char const* texture = "GJ_button_01.png") {
        auto* spr = ButtonSprite::create(text, "goldFont.fnt", texture);
        spr->setScale(scale);
        return CCMenuItemExt::createSpriteExtra(spr, std::move(cb));
    }
}

class LoomPopup : public Popup {
protected:
    CCNode* m_content = nullptr;
    CCLabelBMFont* m_status = nullptr;
    CCMenu* m_menu = nullptr; // menu for the active tab's buttons
    int m_tab = 0;

    bool init() {
        if (!Popup::init(W, H)) return false;
        this->setTitle("Loom");
        m_title->setColor({255, 190, 120});

        // left tab column
        auto* tabs = CCMenu::create();
        tabs->setPosition({0, 0});
        m_mainLayer->addChild(tabs);
        char const* names[] = {"Macro", "Speed", "Hacks", "Clicks"};
        for (int i = 0; i < 4; ++i) {
            auto* b = textButton(names[i], 0.5f, [this, i](auto) { this->showTab(i); });
            b->setPosition({TAB_W / 2.f + 8.f, H - 64.f - i * 38.f});
            tabs->addChild(b);
        }

        auto* discord = textButton("Discord", 0.45f, [](auto) {
            createQuickPopup("Discord", "Open the Loom Discord server in your browser?", "Cancel", "Open", [](auto*, bool open) {
                if (open) utils::web::openLinkInBrowser(DISCORD_URL);
            });
        }, "GJ_button_02.png");
        discord->setPosition({TAB_W / 2.f + 8.f, 40.f});
        tabs->addChild(discord);

        // divider
        auto* line = CCLayerColor::create({255, 255, 255, 40}, 1.f, H - 70.f);
        line->setPosition({TAB_W + 14.f, 14.f});
        m_mainLayer->addChild(line);

        m_status = CCLabelBMFont::create("", "chatFont.fnt");
        m_status->setScale(0.6f);
        m_status->setAnchorPoint({0.f, 0.5f});
        m_status->setPosition({TAB_W + 24.f, 22.f});
        m_mainLayer->addChild(m_status);
        this->schedule(schedule_selector(LoomPopup::refreshStatus), 0.2f);

        this->showTab(0);
        return true;
    }

    void refreshStatus(float) {
        auto& L = Loom::get();
        m_status->setString(fmt::format("{} | {} actions | {} frames", L.statusText(), L.macro.actions.size(), L.macro.length()).c_str());
    }

    // ---- row helpers ----------------------------------------------------
    float contentLeft() const { return TAB_W + 28.f; }

    void addToggle(char const* label, float y, bool value, geode::Function<void(bool)> cb) {
        auto* t = CCMenuItemExt::createTogglerWithStandardSprites(0.6f, [cb = std::move(cb)](CCMenuItemToggler* tg) mutable {
            cb(!tg->isToggled()); // callback fires before the state flips
            Loom::get().persist();
        });
        t->toggle(value);
        t->setPosition({contentLeft() + 10.f, y});
        m_menu->addChild(t);
        auto* l = CCLabelBMFont::create(label, "bigFont.fnt");
        l->setScale(0.42f);
        l->setAnchorPoint({0.f, 0.5f});
        l->setPosition({contentLeft() + 28.f, y});
        m_content->addChild(l);
    }

    TextInput* addNumber(char const* label, float x, float y, std::string value, geode::Function<void(std::string const&)> cb,
                         CommonFilter filter = CommonFilter::UFloat) {
        auto* l = CCLabelBMFont::create(label, "bigFont.fnt");
        l->setScale(0.38f);
        l->setAnchorPoint({0.f, 0.5f});
        l->setPosition({x, y});
        m_content->addChild(l);
        auto* in = TextInput::create(64.f, "0", "bigFont.fnt");
        in->setCommonFilter(filter);
        in->setString(value);
        in->setCallback([cb = std::move(cb)](std::string const& v) mutable {
            cb(v);
            Loom::get().persist();
        });
        in->setPosition({x + l->getContentWidth() * 0.38f + 44.f, y});
        m_content->addChild(in);
        return in;
    }

    void showTab(int tab) {
        m_tab = tab;
        if (m_content) m_content->removeFromParent();
        m_content = CCNode::create();
        m_mainLayer->addChild(m_content);
        m_menu = CCMenu::create();
        m_menu->setPosition({0, 0});
        m_content->addChild(m_menu);
        switch (tab) {
            case 0: buildMacro(); break;
            case 1: buildSpeed(); break;
            case 2: buildHacks(); break;
            default: buildClicks(); break;
        }
    }

    void addSectionTitle(char const* text) {
        auto* l = CCLabelBMFont::create(text, "goldFont.fnt");
        l->setScale(0.6f);
        l->setAnchorPoint({0.f, 0.5f});
        l->setPosition({contentLeft(), H - 52.f});
        m_content->addChild(l);
    }

    // ---- tabs ------------------------------------------------------------
    void buildMacro() {
        addSectionTitle("Macro");
        auto& L = Loom::get();
        float x0 = contentLeft() + 60.f;
        auto mk = [&](char const* text, float x, float y, geode::Function<void(CCMenuItemSpriteExtra*)> cb, char const* tex = "GJ_button_01.png") {
            auto* b = textButton(text, 0.55f, std::move(cb), tex);
            b->setPosition({x, y});
            m_menu->addChild(b);
        };
        float y1 = H - 88.f, y2 = H - 126.f, y3 = H - 164.f, y4 = H - 202.f;
        mk("Record", x0, y1, [](auto) {
            if (!PlayLayer::get()) return Loom::get().notify("Open a level first", false);
            Loom::get().toggleRecording();
        }, "GJ_button_06.png");
        mk("Replay", x0 + 110.f, y1, [](auto) {
            if (!PlayLayer::get()) return Loom::get().notify("Open a level first", false);
            Loom::get().toggleReplaying();
        }, "GJ_button_02.png");
        mk("Stop", x0 + 210.f, y1, [](auto) { Loom::get().stop(); }, "GJ_button_06.png");

        mk("Save", x0, y2, [](auto) { MacroListPopup::create(MacroListPopup::Mode::Save)->show(); });
        mk("Load", x0 + 110.f, y2, [](auto) { MacroListPopup::create(MacroListPopup::Mode::Load)->show(); });
        mk("Editor", x0 + 210.f, y2, [](auto) { MacroEditorPopup::create()->show(); });

        mk("Clear", x0, y3, [](auto) {
            createQuickPopup("Clear macro", "Discard the current macro?", "Cancel", "Clear", [](auto*, bool yes) {
                if (yes) {
                    Loom::get().macro.clear();
                    Loom::get().replayIdx = 0;
                }
            });
        }, "GJ_button_06.png");
#ifdef GEODE_IS_DESKTOP
        mk("Render", x0 + 110.f, y3, [this](auto) { this->startRender(); }, "GJ_button_02.png");
#endif
        mk("Cloud", x0, y4, [](auto) { openCloud(); }, "GJ_button_02.png");
        mk("Keybinds", x0 + 110.f, y4, [](auto) { openSettingsPopup(Mod::get()); });
        mk("Folders", x0 + 220.f, y4, [](auto) {
            // Opens Loom's save folder, which holds macros/, renders/, autosave/ and clicks/.
            std::error_code ec;
            std::filesystem::create_directories(renderDir(), ec);
            file::openFolder(Mod::get()->getSaveDir());
        }, "GJ_button_02.png");
        (void) L;
    }

    void startRender() {
        this->onClose(nullptr);
        openRenderOptions();
    }

    void buildSpeed() {
        addSectionTitle("Speed");
        auto& L = Loom::get();
        float y = H - 90.f;
        addToggle("TPS bypass", y, L.tpsEnabled, [](bool v) { Loom::get().tpsEnabled = v; });
        addNumber("TPS", contentLeft() + 190.f, y, fmt::format("{:g}", L.tps), [](std::string const& s) {
            if (auto v = numFromString(s)) if (*v >= 1.f) Loom::get().tps = *v;
        });
        y -= 34.f;
        addToggle("Speedhack", y, L.speedEnabled, [](bool v) {
            Loom::get().speedEnabled = v;
            Loom::get().applySpeedToAudio();
        });
        addNumber("Speed", contentLeft() + 190.f, y, fmt::format("{:g}", L.speed), [](std::string const& s) {
            if (auto v = numFromString(s)) if (*v > 0.f) {
                Loom::get().speed = *v;
                Loom::get().applySpeedToAudio();
            }
        });
        y -= 34.f;
        addToggle("Frame stepper (V / C)", y, L.frameStepper, [](bool v) {
            Loom::get().frameStepper = v;
            Loom::get().stepRequested = false;
        });
        y -= 34.f;
        addToggle("Ignore real input in replay", y, L.ignoreInput, [](bool v) { Loom::get().ignoreInput = v; });
        y -= 34.f;
        addToggle("Fixed RNG seed", y, L.fixedSeed, [](bool v) { Loom::get().fixedSeed = v; });
        addNumber("Seed", contentLeft() + 190.f, y, std::to_string(L.seedValue), [](std::string const& s) {
            // Parsed as an integer: a float would lose digits on long seeds.
            if (!s.empty()) Loom::get().seedValue = std::strtoull(s.c_str(), nullptr, 10);
        }, CommonFilter::Uint);
    }

    void buildHacks() {
        addSectionTitle("Hacks");
        auto& L = Loom::get();
        float y = H - 84.f;
        addToggle("Loom enabled", y, L.enabled, [](bool v) { Loom::get().enabled = v; });
        y -= 28.f;
        addToggle("Noclip", y, L.noclip, [](bool v) { Loom::get().noclip = v; });
        y -= 28.f;
        addToggle("Safe mode (no rewards with cheats)", y, L.safeMode, [](bool v) { Loom::get().safeMode = v; });
        y -= 28.f;
        addToggle("Show hitboxes", y, L.hitboxes, [](bool v) { Loom::get().hitboxes = v; });
        y -= 28.f;
        addToggle("Practice fix", y, L.practiceFix, [](bool v) { Loom::get().practiceFix = v; });
        y -= 28.f;
        addToggle("Frame fixes (record player state)", y, L.frameFixes, [](bool v) { Loom::get().frameFixes = v; });
    }

    void buildClicks() {
        addSectionTitle("Clicks");
        auto& L = Loom::get();
        float y = H - 90.f;
        addToggle("Clickbot", y, L.clickbot, [](bool v) { Loom::get().clickbot = v; });
        y -= 22.f;
        auto* hint = CCLabelBMFont::create("Put .ogg/.mp3/.wav files in clicks/click and clicks/release", "chatFont.fnt");
        hint->setScale(0.5f);
        hint->setAnchorPoint({0.f, 0.5f});
        hint->setPosition({contentLeft() + 28.f, y});
        hint->setOpacity(150);
        m_content->addChild(hint);
        y -= 28.f;
        addToggle("Autoclicker", y, L.autoclicker, [](bool v) { Loom::get().autoclicker = v; });
        y -= 34.f;
        addNumber("Hold", contentLeft() + 10.f, y, std::to_string(L.acHold), [](std::string const& s) {
            if (auto v = numFromString(s)) Loom::get().acHold = std::max(static_cast<int>(*v), 1);
        }, CommonFilter::Uint);
        addNumber("Release", contentLeft() + 160.f, y, std::to_string(L.acRelease), [](std::string const& s) {
            if (auto v = numFromString(s)) Loom::get().acRelease = std::max(static_cast<int>(*v), 1);
        }, CommonFilter::Uint);
        y -= 30.f;
        addToggle("Player 1", y, L.acP1, [](bool v) { Loom::get().acP1 = v; });
        addToggle("Player 2", y - 28.f, L.acP2, [](bool v) { Loom::get().acP2 = v; });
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
