#pragma once
#include "../Loom.hpp"
#include <Geode/ui/Popup.hpp>

namespace loom {
    // Save / load macros from the macros folder.
    class MacroListPopup : public geode::Popup {
    public:
        enum class Mode { Save, Load };
        static MacroListPopup* create(Mode mode);

    protected:
        bool init(Mode mode);
        void rebuild();
        Mode m_mode = Mode::Load;
        std::string m_name;
        cocos2d::CCNode* m_list = nullptr;
    };

    // Inspect and edit the actions of the current macro.
    class MacroEditorPopup : public geode::Popup {
    public:
        static MacroEditorPopup* create();

    protected:
        bool init();
        void rebuild();
        size_t m_page = 0;
        cocos2d::CCNode* m_list = nullptr;
        cocos2d::CCLabelBMFont* m_pageLabel = nullptr;
        std::string m_value = "0";
    };
}
