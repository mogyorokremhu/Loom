#include "MacroPopups.hpp"
#include <Geode/ui/TextInput.hpp>
#include <algorithm>
#include <cstdlib>

using namespace loom;

namespace {
    constexpr float LW = 400.f;
    constexpr float LH = 280.f;

    CCMenuItemSpriteExtra* btn(char const* text, float scale, geode::Function<void(CCMenuItemSpriteExtra*)> cb,
                               char const* tex = "GJ_button_01.png") {
        auto* spr = ButtonSprite::create(text, "goldFont.fnt", tex);
        spr->setScale(scale);
        return CCMenuItemExt::createSpriteExtra(spr, std::move(cb));
    }

    // Creates a scroll layer at the given position and fills it with `rows`
    // (each created by `makeRow`, top to bottom).
    ScrollLayer* makeScroll(CCNode* parent, CCSize size, CCPoint pos, std::vector<CCNode*> const& rows, float rowH) {
        auto* scroll = ScrollLayer::create(size);
        // ScrollLayer is anchored at its centre, so `pos` is the bottom-left corner.
        scroll->setPosition({pos.x + size.width / 2.f, pos.y + size.height / 2.f});
        float total = std::max(size.height, rowH * static_cast<float>(rows.size()));
        scroll->m_contentLayer->setContentSize({size.width, total});
        for (size_t i = 0; i < rows.size(); ++i) {
            rows[i]->setPosition({0.f, total - rowH * static_cast<float>(i + 1)});
            scroll->m_contentLayer->addChild(rows[i]);
        }
        parent->addChild(scroll);
        scroll->scrollToTop();
        return scroll;
    }

    std::string sanitize(std::string s) {
        for (auto& c : s) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ' ')) c = '_';
        return s.empty() ? "macro" : s;
    }
}

// ===========================================================================
// MacroListPopup
// ===========================================================================

MacroListPopup* MacroListPopup::create(Mode mode) {
    auto* ret = new MacroListPopup();
    if (ret->init(mode)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool MacroListPopup::init(Mode mode) {
    if (!Popup::init(LW, LH)) return false;
    m_mode = mode;
    this->setTitle(mode == Mode::Save ? "Save macro" : "Load macro");
    m_name = Loom::get().macro.name;

    if (mode == Mode::Save) {
        auto* in = TextInput::create(220.f, "Macro name", "bigFont.fnt");
        in->setString(m_name);
        in->setFilter("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_- ");
        in->setCallback([this](std::string const& v) { m_name = v; });
        in->setPosition({LW / 2.f - 40.f, LH - 56.f});
        m_mainLayer->addChild(in);

        auto* menu = CCMenu::create();
        menu->setPosition({0, 0});
        auto* save = btn("Save", 0.6f, [this](auto) {
            auto& L = Loom::get();
            L.macro.name = sanitize(m_name);
            auto res = L.macro.save(macroDir() / (L.macro.name + ".loom"));
            if (res) {
                L.notify("Saved " + L.macro.name);
                this->rebuild();
            } else {
                L.notify("Save failed: " + res.unwrapErr(), false);
            }
        });
        save->setPosition({LW - 60.f, LH - 56.f});
        menu->addChild(save);
        m_mainLayer->addChild(menu);
    }
    this->rebuild();
    return true;
}

void MacroListPopup::rebuild() {
    if (m_list) m_list->removeFromParent();
    m_list = CCNode::create();
    m_mainLayer->addChild(m_list);

    std::vector<fs::path> files;
    std::error_code ec;
    for (auto const& e : fs::directory_iterator(macroDir(), ec)) {
        if (e.is_regular_file() && e.path().extension() == ".loom") files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());

    float top = m_mode == Mode::Save ? 84.f : 56.f;
    CCSize size{LW - 40.f, LH - top - 16.f};
    constexpr float rowH = 34.f;

    std::vector<CCNode*> rows;
    for (auto const& path : files) {
        auto* row = CCNode::create();
        row->setContentSize({size.width, rowH});
        auto* label = CCLabelBMFont::create(path.stem().string().c_str(), "bigFont.fnt");
        label->limitLabelWidth(size.width - 150.f, 0.5f, 0.2f);
        label->setAnchorPoint({0.f, 0.5f});
        label->setPosition({8.f, rowH / 2.f});
        row->addChild(label);

        auto* menu = CCMenu::create();
        menu->setPosition({0, 0});
        row->addChild(menu);

        if (m_mode == Mode::Load) {
            auto* load = btn("Load", 0.5f, [this, path](auto) {
                auto res = Macro::load(path);
                if (!res) return Loom::get().notify("Load failed: " + res.unwrapErr(), false);
                Loom::get().setMacro(std::move(res.unwrap()));
                Loom::get().notify("Loaded " + Loom::get().macro.name);
                this->onClose(nullptr);
            });
            load->setPosition({size.width - 92.f, rowH / 2.f});
            menu->addChild(load);
        }
        auto* del = btn("X", 0.5f, [this, path](auto) {
            createQuickPopup("Delete", "Delete <cr>" + path.stem().string() + "</c>?", "Cancel", "Delete", [this, path](auto*, bool yes) {
                if (!yes) return;
                std::error_code e;
                fs::remove(path, e);
                this->rebuild();
            });
        }, "GJ_button_06.png");
        del->setPosition({size.width - 28.f, rowH / 2.f});
        menu->addChild(del);
        rows.push_back(row);
    }

    if (rows.empty()) {
        auto* none = CCLabelBMFont::create("No macros yet", "bigFont.fnt");
        none->setScale(0.5f);
        none->setOpacity(140);
        none->setPosition({LW / 2.f, LH / 2.f - 10.f});
        m_list->addChild(none);
        return;
    }
    makeScroll(m_list, size, {20.f, 16.f}, rows, rowH);
}

// ===========================================================================
// MacroEditorPopup
// ===========================================================================

MacroEditorPopup* MacroEditorPopup::create() {
    auto* ret = new MacroEditorPopup();
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool MacroEditorPopup::init() {
    if (!Popup::init(LW + 40.f, LH + 20.f)) return false;
    this->setTitle("Macro editor");
    float w = LW + 40.f, h = LH + 20.f;

    auto* in = TextInput::create(70.f, "frame", "bigFont.fnt");
    in->setCommonFilter(CommonFilter::Int);
    in->setString(m_value);
    in->setCallback([this](std::string const& v) { m_value = v; });
    in->setPosition({52.f, h - 52.f});
    m_mainLayer->addChild(in);

    auto* menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_mainLayer->addChild(menu);

    auto value = [this]() -> long { return std::strtol(m_value.c_str(), nullptr, 10); };

    auto* cut = btn("Cut after", 0.45f, [this, value](auto) {
        auto& m = Loom::get().macro;
        long f = std::max(0L, value());
        m.truncateFrom(static_cast<uint32_t>(f) + 1);
        m_page = 0;
        this->rebuild();
    }, "GJ_button_06.png");
    cut->setPosition({140.f, h - 52.f});
    menu->addChild(cut);

    auto* shift = btn("Shift all", 0.45f, [this, value](auto) {
        auto& m = Loom::get().macro;
        long d = value();
        for (auto& a : m.actions) a.frame = static_cast<uint32_t>(std::max(0L, static_cast<long>(a.frame) + d));
        for (auto& f : m.fixes) f.frame = static_cast<uint32_t>(std::max(0L, static_cast<long>(f.frame) + d));
        this->rebuild();
    });
    shift->setPosition({220.f, h - 52.f});
    menu->addChild(shift);

    auto* clearFixes = btn("Drop fixes", 0.45f, [this](auto) {
        Loom::get().macro.fixes.clear();
        Loom::get().notify("Removed frame fixes");
    }, "GJ_button_02.png");
    clearFixes->setPosition({305.f, h - 52.f});
    menu->addChild(clearFixes);

    auto* prev = btn("<", 0.5f, [this](auto) {
        if (m_page > 0) --m_page;
        this->rebuild();
    });
    prev->setPosition({w / 2.f - 50.f, 22.f});
    menu->addChild(prev);
    auto* next = btn(">", 0.5f, [this](auto) {
        ++m_page;
        this->rebuild();
    });
    next->setPosition({w / 2.f + 50.f, 22.f});
    menu->addChild(next);

    m_pageLabel = CCLabelBMFont::create("", "bigFont.fnt");
    m_pageLabel->setScale(0.4f);
    m_pageLabel->setPosition({w / 2.f, 22.f});
    m_mainLayer->addChild(m_pageLabel);

    this->rebuild();
    return true;
}

void MacroEditorPopup::rebuild() {
    constexpr size_t PAGE = 100;
    auto& m = Loom::get().macro;
    size_t pages = std::max<size_t>(1, (m.actions.size() + PAGE - 1) / PAGE);
    if (m_page >= pages) m_page = pages - 1;
    m_pageLabel->setString(fmt::format("{}/{}", m_page + 1, pages).c_str());

    if (m_list) m_list->removeFromParent();
    m_list = CCNode::create();
    m_mainLayer->addChild(m_list);

    float w = LW + 40.f, h = LH + 20.f;
    CCSize size{w - 40.f, h - 120.f};
    constexpr float rowH = 28.f;

    char const* buttons[] = {"", "Jump", "Left", "Right"};
    std::vector<CCNode*> rows;
    size_t begin = m_page * PAGE, end = std::min(begin + PAGE, m.actions.size());
    for (size_t i = begin; i < end; ++i) {
        auto const& a = m.actions[i];
        auto* row = CCNode::create();
        row->setContentSize({size.width, rowH});
        auto text = fmt::format("{}  |  {} {}  |  P{}", a.frame, a.button < 4 ? buttons[a.button] : "?", a.down ? "down" : "up", a.p2 ? 2 : 1);
        auto* label = CCLabelBMFont::create(text.c_str(), "chatFont.fnt");
        label->setScale(0.7f);
        label->setAnchorPoint({0.f, 0.5f});
        label->setPosition({8.f, rowH / 2.f});
        label->setColor(a.down ? ccColor3B{140, 255, 160} : ccColor3B{255, 150, 150});
        row->addChild(label);

        auto* menu = CCMenu::create();
        menu->setPosition({0, 0});
        row->addChild(menu);
        auto* del = btn("X", 0.4f, [this, i](auto) {
            auto& macro = Loom::get().macro;
            if (i < macro.actions.size()) macro.actions.erase(macro.actions.begin() + static_cast<long>(i));
            this->rebuild();
        }, "GJ_button_06.png");
        del->setPosition({size.width - 22.f, rowH / 2.f});
        menu->addChild(del);
        rows.push_back(row);
    }

    if (rows.empty()) {
        auto* none = CCLabelBMFont::create("Macro is empty", "bigFont.fnt");
        none->setScale(0.5f);
        none->setOpacity(140);
        none->setPosition({w / 2.f, h / 2.f});
        m_list->addChild(none);
        return;
    }
    makeScroll(m_list, size, {20.f, 44.f}, rows, rowH);
}
