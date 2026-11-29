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

    // Creates a scroll layer whose bottom-left corner is `pos` and fills it with `rows`
    // (top to bottom). ScrollLayer is anchored at its centre, hence the offset.
    inline ScrollLayer* makeScroll(CCNode* parent, CCSize size, CCPoint pos, std::vector<CCNode*> const& rows, float rowH) {
        auto* scroll = ScrollLayer::create(size);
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

    inline std::string sanitize(std::string s) {
        for (auto& c : s) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ' ')) c = '_';
        return s.empty() ? "macro" : s;
    }
}
