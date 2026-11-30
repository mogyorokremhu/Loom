// Video renderer: pipes raw frames from the running scene into ffmpeg.
// The game is stepped with a fixed delta (1 / render FPS) so the output is
// smooth regardless of how long each frame takes to encode. When the render
// finishes, the level's song is muxed into the video in a second ffmpeg pass.
#include "Loom.hpp"
#include <cstdio>
#include <thread>

#ifdef GEODE_IS_WINDOWS
    #define LOOM_POPEN _popen
    #define LOOM_PCLOSE _pclose
#else
    #define LOOM_POPEN popen
    #define LOOM_PCLOSE pclose
#endif

namespace loom::renderer {
    namespace {
        FILE* s_pipe = nullptr;
        CCRenderTexture* s_rt = nullptr;
        int s_fps = 60;

        std::string s_ffmpeg, s_videoPath, s_finalPath, s_audioPath;
        float s_audioOffset = 0.f;

        std::string quote(std::string const& s) { return "\"" + s + "\""; }

        // Runs a shell command and waits for it. cmd.exe needs the whole command wrapped in quotes.
        int runCommand(std::string cmd) {
#ifdef GEODE_IS_WINDOWS
            cmd = "\"" + cmd + "\"";
#endif
            FILE* p = LOOM_POPEN(cmd.c_str(), "r");
            if (!p) return -1;
            char buf[256];
            while (fgets(buf, sizeof(buf), p)) {} // drain so ffmpeg never blocks
            return LOOM_PCLOSE(p);
        }

        FILE* openPipe(std::string cmd) {
#ifdef GEODE_IS_WINDOWS
            cmd = "\"" + cmd + "\"";
            return LOOM_POPEN(cmd.c_str(), "wb");
#else
            return LOOM_POPEN(cmd.c_str(), "w");
#endif
        }

        // Finds the level's song on disk (official songs live in Resources, custom ones in the save folder).
        std::string findAudio(float& offset) {
            auto* pl = PlayLayer::get();
            offset = 0.f;
            if (!pl || !pl->m_level) return {};
            if (pl->m_levelSettings) offset = std::max(pl->m_levelSettings->m_songOffset, 0.f);

            std::string path;
            if (pl->m_level->m_songID > 0) {
                path = MusicDownloadManager::sharedState()->pathForSong(pl->m_level->m_songID);
            } else {
                path = CCFileUtils::sharedFileUtils()->fullPathForFilename(pl->m_level->getAudioFileName().c_str(), false);
            }
            std::error_code ec;
            return (!path.empty() && fs::exists(path, ec)) ? path : std::string{};
        }

        void finalize(std::string ffmpeg, std::string video, std::string audio, float offset, std::string out) {
            std::thread([=] {
                bool muxed = false;
                if (!audio.empty()) {
                    auto cmd = fmt::format(
                        "{} -y -loglevel error -i {} -ss {:.3f} -i {} -map 0:v:0 -map 1:a:0 "
                        "-c:v copy -c:a aac -b:a 192k -shortest {}",
                        quote(ffmpeg), quote(video), offset, quote(audio), quote(out)
                    );
                    muxed = runCommand(cmd) == 0;
                }
                std::error_code ec;
                if (muxed) {
                    fs::remove(video, ec);
                } else {
                    fs::remove(out, ec);
                    fs::rename(video, out, ec); // keep the silent video rather than losing the render
                }
                queueInMainThread([muxed, hadAudio = !audio.empty(), out] {
                    auto name = fs::path(out).filename().string();
                    if (muxed) Loom::get().notify("Render saved: " + name);
                    else Loom::get().notify(hadAudio ? "Render saved without audio (mux failed)" : "Render saved (no audio found)", hadAudio ? false : true);
                });
            }).detach();
        }
    }

    bool active() { return s_pipe != nullptr; }
    float dt() { return 1.f / static_cast<float>(s_fps); }

    bool start(std::string const& outName) {
        if (active()) return false;
        auto* mod = Mod::get();
        s_fps = static_cast<int>(mod->getSettingValue<int64_t>("render-fps"));
        auto crf = mod->getSettingValue<int64_t>("render-crf");
        s_ffmpeg = mod->getSettingValue<std::string>("ffmpeg-path");
        if (s_ffmpeg.empty()) s_ffmpeg = "ffmpeg";

        s_audioPath.clear();
        s_audioOffset = 0.f;
        if (mod->getSettingValue<bool>("render-audio")) s_audioPath = findAudio(s_audioOffset);

        // Fail loudly if ffmpeg can't be started, instead of "rendering" into nothing.
        if (runCommand(quote(s_ffmpeg) + " -version 2>&1") != 0) {
            Loom::get().notify("ffmpeg was not found. Install it and set its path in Loom's settings.", false);
            log::error("[Loom] could not run '{} -version'", s_ffmpeg);
            return false;
        }

        auto size = CCDirector::get()->getWinSizeInPixels();
        int w = static_cast<int>(size.width) & ~1;
        int h = static_cast<int>(size.height) & ~1;

        std::error_code ec;
        fs::create_directories(renderDir(), ec);
        s_finalPath = (renderDir() / (outName + ".mp4")).string();
        s_videoPath = (renderDir() / (outName + ".video.mp4")).string();

        auto cmd = fmt::format(
            "{} -y -loglevel error -f rawvideo -pix_fmt rgba -s {}x{} -r {} -i - "
            "-c:v libx264 -preset medium -crf {} -pix_fmt yuv420p {} 2> {}",
            quote(s_ffmpeg), w, h, s_fps, crf, quote(s_videoPath),
            quote((renderDir() / "ffmpeg.log").string())
        );
        s_pipe = openPipe(cmd);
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
        Loom::get().notify("Encoding finished, adding audio...");
        finalize(s_ffmpeg, s_videoPath, s_audioPath, s_audioOffset, s_finalPath);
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
