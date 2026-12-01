#pragma once
#include "../Loom.hpp"
#include <Geode/ui/ScrollLayer.hpp>
#include <algorithm>
#include <cctype>

namespace loom::ui {
    using namespace geode::prelude;

    inline CCMenuItemSpriteExtra* btn(char const* text, float scale, geode::Function<void(CCMenuItemSpriteExtra*)> cb,
                                      char const* tex = "GJ_button_01.png") {
        auto* spr = ButtonSprite::create(text, "goldFont.fnt", tex);
        spr->setScale(scale);
        return CCMenuItemExt::createSpriteExtra(spr, std::move(cb));
    }

    // ---- Geometry Dash look: shared building blocks -------------------------------------------

    // Dark inset panel (the rounded black box GD puts behind lists and settings).
    inline CCScale9Sprite* panel(CCNode* parent, CCPoint pos, CCSize size, GLubyte opacity = 110, int z = 0) {
        auto* p = CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
        p->setContentSize(size);
        p->setAnchorPoint({0.f, 0.f});
        p->setPosition(pos);
        p->setColor({0, 0, 0});
        p->setOpacity(opacity);
        parent->addChild(p, z);
        return p;
    }

    // Button with a fixed width, like the ones in GD's own menus.
    inline CCMenuItemSpriteExtra* gdButton(char const* text, int width, float textScale,
                                           geode::Function<void(CCMenuItemSpriteExtra*)> cb,
                                           char const* tex = "GJ_button_01.png") {
        auto* spr = ButtonSprite::create(text, width, 0, textScale, true, "goldFont.fnt", tex);
        return CCMenuItemExt::createSpriteExtra(spr, std::move(cb));
    }

    inline CCLabelBMFont* addLabel(CCNode* parent, char const* text, char const* font, float scale, CCPoint pos,
                                   CCPoint anchor = {0.f, 0.5f}, ccColor3B color = {255, 255, 255}, GLubyte opacity = 255) {
        auto* l = CCLabelBMFont::create(text, font);
        l->setScale(scale);
        l->setAnchorPoint(anchor);
        l->setPosition(pos);
        l->setColor(color);
        l->setOpacity(opacity);
        parent->addChild(l);
        return l;
    }

    // Thin light line used under section titles.
    inline void divider(CCNode* parent, CCPoint pos, float width) {
        auto* line = CCLayerColor::create({255, 255, 255, 45}, width, 1.f);
        line->setPosition(pos);
        parent->addChild(line);
    }

    // Creates a scroll layer whose bottom-left corner is `pos` and fills it with `rows`
    // (top to bottom). Rows get GD's classic alternating brown backgrounds and the list sits
    // in a dark panel. ScrollLayer is anchored at its centre, hence the offset.
    inline ScrollLayer* makeScroll(CCNode* parent, CCSize size, CCPoint pos, std::vector<CCNode*> const& rows, float rowH) {
        panel(parent, {pos.x - 3.f, pos.y - 3.f}, {size.width + 6.f, size.height + 6.f}, 140);
        auto* scroll = ScrollLayer::create(size);
        scroll->setPosition({pos.x + size.width / 2.f, pos.y + size.height / 2.f});
        float total = std::max(size.height, rowH * static_cast<float>(rows.size()));
        scroll->m_contentLayer->setContentSize({size.width, total});
        for (size_t i = 0; i < rows.size(); ++i) {
            ccColor4B shade = (i % 2 == 0) ? ccColor4B{194, 114, 62, 255} : ccColor4B{161, 88, 44, 255};
            rows[i]->addChild(CCLayerColor::create(shade, size.width, rowH), -1);
            rows[i]->setPosition({0.f, total - rowH * static_cast<float>(i + 1)});
            scroll->m_contentLayer->addChild(rows[i]);
        }
        parent->addChild(scroll);
        scroll->scrollToTop();
        return scroll;
    }

    inline std::string sanitize(std::string s) {
        for (auto& c : s) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ' ')) c = '_';
        return s.empty() ? "macro" : s;
    }
}
