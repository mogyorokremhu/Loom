// The popup shown when you press Render: resolution, fps and what stays on screen.
#include "Common.hpp"
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <cstdlib>

using namespace loom;
using namespace loom::ui;

class RenderPopup : public Popup {
protected:
    static constexpr float W = 440.f;
    static constexpr float H = 300.f;

    renderer::Options m_opts;
    TextInput* m_width = nullptr;
    TextInput* m_height = nullptr;
    TextInput* m_fps = nullptr;
    CCMenu* m_menu = nullptr;

    bool init() {
        if (!Popup::init(W, H)) return false;
        this->setTitle("Render");
        m_title->setColor({255, 190, 120});
        m_opts = renderer::loadOptions();

        // Two dark panels: what to render, and what stays on screen.
        panel(m_mainLayer, {14.f, 132.f}, {W - 28.f, 134.f}, 110);
        panel(m_mainLayer, {14.f, 44.f}, {W - 28.f, 86.f}, 110);

        m_menu = CCMenu::create();
        m_menu->setPosition({0, 0});
        m_mainLayer->addChild(m_menu);

        // --- resolution -------------------------------------------------------
        label("Resolution", 24.f, H - 62.f);
        m_width = input(110.f, m_opts.width > 0 ? std::to_string(m_opts.width) : "", "Width", 220.f, H - 62.f);
        label("x", 262.f, H - 62.f);
        m_height = input(110.f, m_opts.height > 0 ? std::to_string(m_opts.height) : "", "Height", 330.f, H - 62.f);
        m_width->setPosition({200.f, H - 62.f});
        m_height->setPosition({335.f, H - 62.f});

        struct Preset { char const* name; int w, h; };
        Preset presets[] = {{"Window", 0, 0}, {"720p", 1280, 720}, {"1080p", 1920, 1080}, {"1440p", 2560, 1440}, {"4K", 3840, 2160}};
        float x = 62.f;
        for (auto const& p : presets) {
            auto* b = gdButton(p.name, 70, 0.45f, [this, p](auto) {
                m_width->setString(p.w > 0 ? std::to_string(p.w) : "");
                m_height->setString(p.h > 0 ? std::to_string(p.h) : "");
            });
            b->setPosition({x, H - 96.f});
            m_menu->addChild(b);
            x += 79.f;
        }
        auto* hint = CCLabelBMFont::create("Empty = the size of the game window. Other sizes keep the aspect ratio.", "chatFont.fnt");
        hint->setScale(0.55f);
        hint->setOpacity(150);
        hint->setPosition({W / 2.f, H - 118.f});
        m_mainLayer->addChild(hint);

        // --- fps ----------------------------------------------------------------
        label("FPS", 24.f, H - 148.f);
        m_fps = input(110.f, std::to_string(m_opts.fps), "FPS", 160.f, H - 148.f);
        m_fps->setPosition({125.f, H - 148.f});
        float fx = 205.f;
        for (int fps : {30, 60, 120, 240}) {
            auto* b = gdButton(std::to_string(fps).c_str(), 50, 0.45f, [this, fps](auto) { m_fps->setString(std::to_string(fps)); });
            b->setPosition({fx, H - 148.f});
            m_menu->addChild(b);
            fx += 58.f;
        }

        // --- what stays on screen ---------------------------------------------
        toggle("Show progress bar", H - 184.f, m_opts.progressBar, [this](bool v) { m_opts.progressBar = v; });
        toggle("Show percentage", H - 210.f, m_opts.percentage, [this](bool v) { m_opts.percentage = v; });
        toggle("Clean render: hide other GUI and disconnect Globed", H - 236.f, m_opts.clean, [this](bool v) { m_opts.clean = v; });

        // --- buttons ------------------------------------------------------------
        auto* cancel = gdButton("Cancel", 100, 0.6f, [this](auto) { this->onClose(nullptr); }, "GJ_button_06.png");
        cancel->setPosition({W / 2.f - 70.f, 26.f});
        m_menu->addChild(cancel);
        auto* start = gdButton("Start render", 100, 0.55f, [this](auto) { this->start(); }, "GJ_button_01.png");
        start->setPosition({W / 2.f + 70.f, 26.f});
        m_menu->addChild(start);
        return true;
    }

    void label(char const* text, float x, float y) {
        auto* l = CCLabelBMFont::create(text, "bigFont.fnt");
        l->setScale(0.4f);
        l->setAnchorPoint({0.f, 0.5f});
        l->setPosition({x, y});
        m_mainLayer->addChild(l);
    }

    TextInput* input(float width, std::string const& value, char const* placeholder, float, float) {
        auto* in = TextInput::create(width, placeholder, "bigFont.fnt");
        in->setCommonFilter(CommonFilter::Uint);
        in->setMaxCharCount(5);
        in->setString(value);
        m_mainLayer->addChild(in);
        return in;
    }

    void toggle(char const* text, float y, bool value, geode::Function<void(bool)> cb) {
        auto* t = CCMenuItemExt::createTogglerWithStandardSprites(0.6f, [cb = std::move(cb)](CCMenuItemToggler* tg) mutable {
            cb(!tg->isToggled()); // fires before the state flips
        });
        t->toggle(value);
        t->setPosition({34.f, y});
        m_menu->addChild(t);
        auto* l = CCLabelBMFont::create(text, "bigFont.fnt");
        l->setScale(0.4f);
        l->setAnchorPoint({0.f, 0.5f});
        l->setPosition({54.f, y});
        m_mainLayer->addChild(l);
    }

    static int toInt(std::string const& s) { return s.empty() ? 0 : static_cast<int>(std::strtol(s.c_str(), nullptr, 10)); }

    void start() {
        m_opts.width = toInt(m_width->getString());
        m_opts.height = toInt(m_height->getString());
        m_opts.fps = toInt(m_fps->getString());
        if (m_opts.fps <= 0) m_opts.fps = 60;
        if (m_opts.width <= 0 || m_opts.height <= 0) m_opts.width = m_opts.height = 0;
        renderer::saveOptions(m_opts);
        if (Loom::get().startRender(m_opts)) this->onClose(nullptr);
    }

public:
    static RenderPopup* create() {
        auto* ret = new RenderPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

namespace loom {
    void openRenderOptions() { RenderPopup::create()->show(); }
}
