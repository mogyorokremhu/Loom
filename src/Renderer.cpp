// Video renderer: pipes raw frames from the running scene into ffmpeg.
// The game is stepped with a fixed delta (1 / render FPS) so the output is
// smooth regardless of how long each frame takes to encode.
#include "Loom.hpp"
#include <cstdio>

#ifdef GEODE_IS_WINDOWS
    #define LOOM_POPEN _popen
    #define LOOM_PCLOSE _pclose
    #define LOOM_POPEN_MODE "wb"
#else
    #define LOOM_POPEN popen
    #define LOOM_PCLOSE pclose
    #define LOOM_POPEN_MODE "w"
#endif

namespace loom::renderer {
    static FILE* s_pipe = nullptr;
    static CCRenderTexture* s_rt = nullptr;
    static int s_fps = 60;

    bool active() { return s_pipe != nullptr; }
    float dt() { return 1.f / static_cast<float>(s_fps); }

    bool start(std::string const& outName) {
        if (active()) return false;
        auto* mod = Mod::get();
        s_fps = static_cast<int>(mod->getSettingValue<int64_t>("render-fps"));
        auto crf = mod->getSettingValue<int64_t>("render-crf");
        auto ffmpeg = mod->getSettingValue<std::string>("ffmpeg-path");
        if (ffmpeg.empty()) ffmpeg = "ffmpeg";

        auto size = CCDirector::get()->getWinSizeInPixels();
        int w = static_cast<int>(size.width) & ~1;
        int h = static_cast<int>(size.height) & ~1;

        std::error_code ec;
        std::filesystem::create_directories(renderDir(), ec);
        auto out = (renderDir() / (outName + ".mp4")).string();

        auto cmd = fmt::format(
            "\"{}\" -y -loglevel error -f rawvideo -pix_fmt rgba -s {}x{} -r {} -i - "
            "-c:v libx264 -preset medium -crf {} -pix_fmt yuv420p \"{}\"",
            ffmpeg, w, h, s_fps, crf, out
        );
#ifdef GEODE_IS_WINDOWS
        cmd = "\"" + cmd + "\""; // cmd.exe strips the outer quotes
#endif
        s_pipe = LOOM_POPEN(cmd.c_str(), LOOM_POPEN_MODE);
        if (!s_pipe) {
            Loom::get().notify("Could not start ffmpeg", false);
            return false;
        }
        s_rt = CCRenderTexture::create(w, h);
        s_rt->retain();
        Loom::get().notify("Rendering to " + outName + ".mp4");
        return true;
    }

    void stop() {
        if (!active()) return;
        LOOM_PCLOSE(s_pipe);
        s_pipe = nullptr;
        if (s_rt) {
            s_rt->release();
            s_rt = nullptr;
        }
        Loom::get().notify("Render finished");
    }

    void captureFrame() {
        if (!s_pipe || !s_rt) return;
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene) return;
        s_rt->begin();
        scene->visit();
        s_rt->end();
        if (auto* img = s_rt->newCCImage(true)) {
            fwrite(img->getData(), 1, img->getDataLen(), s_pipe);
            img->release();
        }
    }
}
