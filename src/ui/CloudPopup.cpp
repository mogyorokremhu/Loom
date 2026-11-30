#include "Common.hpp"
#include "MacroPopups.hpp"
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

using namespace loom;
using namespace loom::ui;

// Shown to whitelisted users: should the upload become the level's Spotlight macro?
class UploadChoicePopup : public Popup {
protected:
    std::function<void(bool)> m_done;

    bool init(std::string const& levelText, std::function<void(bool)> done) {
        if (!Popup::init(320.f, 170.f)) return false;
        m_done = std::move(done);
        this->setTitle("Upload macro");
        m_title->setColor({255, 190, 120});

        auto* text = CCLabelBMFont::create(levelText.c_str(), "chatFont.fnt");
        text->limitLabelWidth(280.f, 0.7f, 0.3f);
        text->setPosition({160.f, 112.f});
        m_mainLayer->addChild(text);

        auto* hint = CCLabelBMFont::create("Spotlight marks this as the best macro for the level.", "chatFont.fnt");
        hint->limitLabelWidth(290.f, 0.55f, 0.3f);
        hint->setOpacity(170);
        hint->setPosition({160.f, 90.f});
        m_mainLayer->addChild(hint);

        auto* menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);

        auto* standard = btn("Standard", 0.55f, [this](auto) { this->finish(false); });
        standard->setPosition({90.f, 44.f});
        menu->addChild(standard);
        auto* spot = btn("Spotlight", 0.55f, [this](auto) { this->finish(true); }, "GJ_button_02.png");
        spot->setPosition({230.f, 44.f});
        menu->addChild(spot);
        return true;
    }

    void finish(bool spotlight) {
        auto done = std::move(m_done);
        this->onClose(nullptr);
        if (done) done(spotlight);
    }

public:
    static UploadChoicePopup* create(std::string const& levelText, std::function<void(bool)> done) {
        auto* ret = new UploadChoicePopup();
        if (ret->init(levelText, std::move(done))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class CloudPopup : public Popup {
protected:
    static constexpr float W = 440.f;
    static constexpr float H = 290.f;

    std::string m_level;
    CCNode* m_list = nullptr;
    CCLabelBMFont* m_info = nullptr;
    std::vector<cloud::Entry> m_entries;

    bool init() {
        if (!Popup::init(W, H)) return false;
        this->setTitle("Loom Cloud");
        m_title->setColor({255, 190, 120});

        auto* pl = PlayLayer::get();
        uint32_t id = Loom::get().macro.levelId;
        if (pl) id = pl->m_level->m_levelID;
        m_level = id ? std::to_string(id) : "";

        auto* in = TextInput::create(110.f, "Level ID", "bigFont.fnt");
        in->setCommonFilter(CommonFilter::Uint);
        in->setString(m_level);
        in->setCallback([this](std::string const& v) { m_level = v; });
        in->setPosition({80.f, H - 54.f});
        m_mainLayer->addChild(in);

        auto* menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);

        auto* search = btn("Search", 0.5f, [this](auto) { this->refresh(); });
        search->setPosition({195.f, H - 54.f});
        menu->addChild(search);

        auto* upload = btn("Upload current", 0.5f, [this](auto) { this->upload(); }, "GJ_button_02.png");
        upload->setPosition({W - 90.f, H - 54.f});
        menu->addChild(upload);

        m_info = CCLabelBMFont::create("", "chatFont.fnt");
        m_info->setScale(0.6f);
        m_info->setPosition({W / 2.f, 20.f});
        m_mainLayer->addChild(m_info);

        if (!cloud::configured()) {
            m_info->setString("The cloud server is not available yet.");
        } else if (!m_level.empty()) {
            this->refresh();
        }
        return true;
    }

    void setInfo(std::string const& text) { m_info->setString(text.c_str()); }

    void refresh() {
        auto id = std::strtoul(m_level.c_str(), nullptr, 10);
        if (id == 0) return this->setInfo("Enter a level ID");
        this->setInfo("Loading...");
        auto self = WeakRef(this);
        cloud::list(static_cast<uint32_t>(id), [self](Result<std::vector<cloud::Entry>> res) {
            auto p = self.lock();
            if (!p) return;
            if (!res) return p->setInfo(res.unwrapErr());
            p->m_entries = std::move(res.unwrap());
            p->rebuild();
        });
    }

    void upload() {
        auto& L = Loom::get();
        if (L.macro.empty()) return this->setInfo("The macro is empty");
        if (L.macro.levelId == 0) return this->setInfo("This macro has no level ID");

        auto levelText = fmt::format("Level: {} ({})",
            L.macro.levelName.empty() ? "Unknown" : L.macro.levelName, L.macro.levelId);

        // Only whitelisted accounts get to choose; everyone else uploads a standard macro.
        this->setInfo("Checking your account...");
        auto self = WeakRef(this);
        cloud::me([self, levelText](Result<cloud::Me> res) {
            auto p = self.lock();
            if (!p) return;
            if (res && res.unwrap().whitelisted) {
                UploadChoicePopup::create(levelText, [self](bool spotlight) {
                    if (auto p2 = self.lock()) p2->sendUpload(spotlight);
                })->show();
            } else {
                p->sendUpload(false);
            }
        });
    }

    void sendUpload(bool spotlight) {
        this->setInfo("Uploading...");
        auto self = WeakRef(this);
        cloud::upload(Loom::get().macro, spotlight, [self](Result<bool> res) {
            auto p = self.lock();
            if (!res) {
                Loom::get().notify("Upload failed: " + res.unwrapErr(), false);
                if (p) p->setInfo(res.unwrapErr());
                return;
            }
            Loom::get().notify(res.unwrap() ? "Uploaded as Spotlight!" : "Uploaded");
            if (p) p->refresh();
        });
    }

    void rebuild() {
        if (m_list) m_list->removeFromParent();
        m_list = CCNode::create();
        m_mainLayer->addChild(m_list);

        if (m_entries.empty()) {
            this->setInfo("No macros for this level yet");
            return;
        }
        this->setInfo(fmt::format("{} macro(s)", m_entries.size()));

        CCSize size{W - 40.f, H - 110.f};
        constexpr float rowH = 36.f;
        std::vector<CCNode*> rows;
        for (auto const& e : m_entries) {
            auto* row = CCNode::create();
            row->setContentSize({size.width, rowH});

            float x = 8.f;
            if (e.spotlight) {
                auto* star = CCSprite::createWithSpriteFrameName("GJ_starsIcon_001.png");
                star->setScale(0.6f);
                star->setPosition({x + 8.f, rowH / 2.f});
                row->addChild(star);
                x += 22.f;
            }
            auto* name = CCLabelBMFont::create(e.name.c_str(), "bigFont.fnt");
            name->limitLabelWidth(size.width - x - 130.f, 0.5f, 0.2f);
            name->setAnchorPoint({0.f, 0.5f});
            name->setPosition({x, rowH / 2.f + 6.f});
            if (e.spotlight) name->setColor({255, 215, 90});
            row->addChild(name);

            auto info = fmt::format("by {} | {} frames | {:g} TPS | {} downloads", e.author, e.frames, e.tps, e.downloads);
            auto* sub = CCLabelBMFont::create(info.c_str(), "chatFont.fnt");
            sub->limitLabelWidth(size.width - x - 90.f, 0.55f, 0.2f);
            sub->setAnchorPoint({0.f, 0.5f});
            sub->setPosition({x, rowH / 2.f - 8.f});
            sub->setOpacity(170);
            row->addChild(sub);

            auto* menu = CCMenu::create();
            menu->setPosition({0, 0});
            row->addChild(menu);
            auto* get = btn("Get", 0.5f, [this, id = e.id](auto) { this->download(id); });
            get->setPosition({size.width - 32.f, rowH / 2.f});
            menu->addChild(get);
            rows.push_back(row);
        }
        makeScroll(m_list, size, {20.f, 36.f}, rows, rowH);
    }

    void download(std::string const& id) {
        this->setInfo("Downloading...");
        auto self = WeakRef(this);
        cloud::download(id, [self](Result<Macro> res) {
            auto p = self.lock();
            if (!res) {
                Loom::get().notify("Download failed: " + res.unwrapErr(), false);
                if (p) p->setInfo(res.unwrapErr());
                return;
            }
            Loom::get().setMacro(std::move(res.unwrap()));
            Loom::get().notify("Downloaded " + Loom::get().macro.name);
            if (p) p->onClose(nullptr);
        });
    }

public:
    static CloudPopup* create() {
        auto* ret = new CloudPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

namespace loom {
    void openCloud() { CloudPopup::create()->show(); }
}
