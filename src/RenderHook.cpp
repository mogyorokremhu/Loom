// Hooks the moment the game presents a frame so the renderer can read the finished picture.
#include "Loom.hpp"

using namespace geode::prelude;

#ifdef GEODE_IS_DESKTOP
#include <Geode/modify/CCEGLView.hpp>

class $modify(LoomView, CCEGLView) {
    void swapBuffers() {
        if (loom::renderer::active()) loom::renderer::onSwap();
        CCEGLView::swapBuffers();
    }
};
#endif
