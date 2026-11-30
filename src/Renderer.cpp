// Video renderer: pipes raw frames from the running scene into ffmpeg.
// The game is stepped with a fixed delta (1 / render FPS) so the output is
// smooth regardless of how long each frame takes to encode. When the render
// finishes, the level's song is muxed into the video in a second ffmpeg pass.
#include "Loom.hpp"
#include <cstdio>
#include <algorithm>
#include <thread>
#include <Geode/cocos/platform/CCGL.h>
#ifdef GEODE_IS_WINDOWS
    #include <windows.h>
#endif

#ifdef GEODE_IS_WINDOWS
    #define LOOM_POPEN _popen
    #define LOOM_PCLOSE _pclose
#else
    #define LOOM_POPEN popen
    #define LOOM_PCLOSE pclose
#endif

namespace loom::renderer {
    namespace {
        bool s_active = false;       // a render is in progress
        FILE* s_pipe = nullptr;      // opened on the first captured frame (size is known then)
        int s_width = 0, s_height = 0;
        int s_framesWritten = 0;
        bool s_sawPicture = false;
        std::vector<uint8_t> s_pixels;
        int s_fps = 60;
        int64_t s_crf = 18;
        Options s_opts;
        std::vector<Ref<CCNode>> s_hidden;        // nodes hidden by the clean render mode
        std::vector<std::string> s_disabledMods;  // mods we switched off and must switch back on

        std::string s_ffmpeg, s_videoPath, s_finalPath, s_audioPath;
        float s_audioOffset = 0.f;

        std::string quote(std::string const& s) { return "\"" + s + "\""; }

        // Runs a command line, waits for it and returns its exit code. Everything the program
        // prints goes to renders/ffmpeg.log. _popen(..., "r") is avoided on purpose: it fails in
        // Windows GUI apps (like the game) that have no console.
        int runCommand(std::string const& cmd) {
            std::error_code ec;
            fs::create_directories(renderDir(), ec);
            auto logPath = (renderDir() / "ffmpeg.log").string();
#ifdef GEODE_IS_WINDOWS
            auto widen = [](std::string const& in) {
                int n = MultiByteToWideChar(CP_UTF8, 0, in.c_str(), -1, nullptr, 0);
                std::wstring out(n > 0 ? n - 1 : 0, L'\0');
                if (n > 1) MultiByteToWideChar(CP_UTF8, 0, in.c_str(), -1, out.data(), n);
                return out;
            };
            SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
            HANDLE log = CreateFileW(widen(logPath).c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                     &sa, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdInput = nullptr;
            si.hStdOutput = log == INVALID_HANDLE_VALUE ? nullptr : log;
            si.hStdError = si.hStdOutput;
            PROCESS_INFORMATION pi{};
            auto wide = widen(cmd);
            BOOL ok = CreateProcessW(nullptr, wide.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                     nullptr, nullptr, &si, &pi);
            int code = -1;
            if (ok) {
                WaitForSingleObject(pi.hProcess, INFINITE);
                DWORD exit = 1;
                GetExitCodeProcess(pi.hProcess, &exit);
                code = static_cast<int>(exit);
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
            }
            if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
            return code;
#else
            return std::system((cmd + " >> " + quote(logPath) + " 2>&1").c_str());
#endif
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
                    int code = runCommand(cmd);
                    muxed = code == 0;
                    queueInMainThread([code, cmd] { log::info("[Loom] audio mux exited with {}: {}", code, cmd); });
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
                    log::info("[Loom] render written to {}", out);
                    if (muxed) Loom::get().notify("Render saved: " + name);
                    else Loom::get().notify(hadAudio ? "Render saved without audio (mux failed)" : "Render saved (no audio found)", hadAudio ? false : true);
                });
            }).detach();
        }
    }

    bool active() { return s_active; }
    float dt() { return 1.f / static_cast<float>(s_fps); }
    int framesWritten() { return s_framesWritten; }

    Options loadOptions() {
        auto* m = Mod::get();
        Options o;
        o.width = m->getSavedValue<int>("render-width", 0);
        o.height = m->getSavedValue<int>("render-height", 0);
        o.fps = m->getSavedValue<int>("render-fps-chosen", 60);
        o.progressBar = m->getSavedValue<bool>("render-bar", true);
        o.percentage = m->getSavedValue<bool>("render-percent", true);
        o.clean = m->getSavedValue<bool>("render-clean", false);
        return o;
    }

    void saveOptions(Options const& o) {
        auto* m = Mod::get();
        m->setSavedValue("render-width", o.width);
        m->setSavedValue("render-height", o.height);
        m->setSavedValue("render-fps-chosen", o.fps);
        m->setSavedValue("render-bar", o.progressBar);
        m->setSavedValue("render-percent", o.percentage);
        m->setSavedValue("render-clean", o.clean);
    }

    // Is `ancestor` the node itself or one of its parents?
    static bool isAncestorOrSelf(CCNode* ancestor, CCNode* node) {
        for (auto* n = node; n; n = n->getParent()) if (n == ancestor) return true;
        return false;
    }

    void prepareFrame(PlayLayer* pl) {
        if (!s_active || !pl) return;

        // Progress bar and percentage follow the tick boxes.
        if (pl->m_progressBar) pl->m_progressBar->setVisible(s_opts.progressBar);
        if (pl->m_progressFill) pl->m_progressFill->setVisible(s_opts.progressBar);
        if (pl->m_percentageLabel) pl->m_percentageLabel->setVisible(s_opts.percentage);

        if (!s_opts.clean) return;

        auto hide = [](CCNode* node) {
            if (!node || !node->isVisible()) return;
            node->setVisible(false);
            s_hidden.push_back(node);
        };

        // Overlays that other mods put straight into the scene (menus, chat, notifications...).
        if (auto* scene = pl->getParent()) {
            if (auto* children = scene->getChildren()) {
                for (auto* obj : CCArrayExt<CCNode*>(children)) {
                    if (obj != pl) hide(obj);
                }
            }
        }
        // Everything on the in-game UI layer except the progress bar and percentage.
        if (pl->m_uiLayer) {
            if (auto* children = pl->m_uiLayer->getChildren()) {
                for (auto* obj : CCArrayExt<CCNode*>(children)) {
                    bool keep = (pl->m_progressBar && isAncestorOrSelf(obj, pl->m_progressBar))
                             || (pl->m_progressFill && isAncestorOrSelf(obj, pl->m_progressFill))
                             || (pl->m_percentageLabel && isAncestorOrSelf(obj, pl->m_percentageLabel));
                    if (!keep) hide(obj);
                }
            }
        }
    }

    static void restoreScreen() {
        for (auto& node : s_hidden) if (node) node->setVisible(true);
        s_hidden.clear();
    }

    // Globed keeps a connection open and draws lots of UI, so it is switched off while rendering.
    static void disableOtherMods() {
        for (char const* id : {"dankmeme.globed2"}) {
            auto* m = Loader::get()->getLoadedMod(id);
            if (!m || !m->isLoaded()) continue;
            if (m->disable()) {
                s_disabledMods.push_back(id);
                log::info("[Loom] disabled {} for the render", id);
            } else {
                log::warn("[Loom] could not disable {}", id);
            }
        }
    }

    static void restoreOtherMods() {
        for (auto const& id : s_disabledMods) {
            if (auto* m = Loader::get()->getLoadedMod(id)) {
                if (!m->enable()) log::warn("[Loom] could not re-enable {}", id);
            }
        }
        s_disabledMods.clear();
    }

    bool start(std::string const& outName, Options const& options) {
        if (s_active) return false;
        s_opts = options;
        s_opts.fps = std::clamp(s_opts.fps, 1, 480);
        if (s_opts.width > 0) s_opts.width &= ~1;
        if (s_opts.height > 0) s_opts.height &= ~1;
        if (s_opts.width <= 0 || s_opts.height <= 0) s_opts.width = s_opts.height = 0;
        auto* mod = Mod::get();
        s_fps = s_opts.fps;
        s_crf = mod->getSettingValue<int64_t>("render-crf");
        s_ffmpeg = mod->getSettingValue<std::string>("ffmpeg-path");
        if (s_ffmpeg.empty()) s_ffmpeg = "ffmpeg";

        s_audioPath.clear();
        s_audioOffset = 0.f;
        if (mod->getSettingValue<bool>("render-audio")) s_audioPath = findAudio(s_audioOffset);

        // Fail loudly if ffmpeg can't be started, instead of "rendering" into nothing.
        if (runCommand(quote(s_ffmpeg) + " -version") != 0) {
            Loom::get().notify("ffmpeg was not found. Install it and set its path in Loom's settings.", false);
            log::error("[Loom] could not run '{} -version'", s_ffmpeg);
            return false;
        }

        std::error_code ec;
        fs::create_directories(renderDir(), ec);
        s_finalPath = (renderDir() / (outName + ".mp4")).string();
        s_videoPath = (renderDir() / (outName + ".video.mp4")).string();

        s_pipe = nullptr;
        s_width = s_height = 0;
        s_framesWritten = 0;
        s_sawPicture = false;
        s_active = true;
        s_hidden.clear();
        if (s_opts.clean) disableOtherMods();
        Loom::get().notify("Rendering to " + outName + ".mp4");
        return true;
    }

    void stop() {
        if (!s_active) return;
        s_active = false;
        restoreScreen();
        restoreOtherMods();
        if (s_pipe) {
            LOOM_PCLOSE(s_pipe);
            s_pipe = nullptr;
        }
        if (s_framesWritten == 0) {
            std::error_code ec;
            fs::remove(s_videoPath, ec);
            Loom::get().notify("Render stopped: no frames were captured", false);
            log::warn("[Loom] render stopped without capturing any frame");
            return;
        }
        Loom::get().notify("Encoding finished, adding audio...");
        finalize(s_ffmpeg, s_videoPath, s_audioPath, s_audioOffset, s_finalPath);
    }

    // Called right before the game presents a frame (hook on CCEGLView::swapBuffers). The finished
    // frame is read straight from the screen's back buffer, which is exactly what the player sees.
    void onSwap() {
        if (!s_active) return;
        auto* pl = PlayLayer::get();
        if (!pl || pl->m_isPaused) return;

        GLint vp[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, vp);
        int w = vp[2] & ~1, h = vp[3] & ~1;
        if (w <= 0 || h <= 0) return;

        if (!s_pipe) {
            // Flip (screen pixels are bottom-up) and, if a size was chosen, scale to it while
            // keeping the aspect ratio (black bars fill the rest).
            std::string filter = "vflip";
            if (s_opts.width > 0) {
                filter += fmt::format(
                    ",scale={0}:{1}:force_original_aspect_ratio=decrease:flags=lanczos,"
                    "pad={0}:{1}:(ow-iw)/2:(oh-ih)/2", s_opts.width, s_opts.height);
            }
            auto cmd = fmt::format(
                "{} -y -loglevel error -f rawvideo -pix_fmt rgba -s {}x{} -r {} -i - "
                "-vf {} -c:v libx264 -preset medium -crf {} -pix_fmt yuv420p {} 2> {}",
                quote(s_ffmpeg), w, h, s_fps, quote(filter), s_crf, quote(s_videoPath),
                quote((renderDir() / "ffmpeg.log").string())
            );
            s_pipe = openPipe(cmd);
            if (!s_pipe) {
                s_active = false;
                Loom::get().notify("Could not start ffmpeg", false);
                return;
            }
            s_width = w;
            s_height = h;
            log::info("[Loom] capturing {}x{} at {} fps, output {}x{}", w, h, s_fps, s_opts.width, s_opts.height);
        }
        if (w != s_width || h != s_height) return; // window was resized mid-render, skip the frame

        s_pixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
#ifdef GEODE_IS_DESKTOP
        glReadBuffer(GL_BACK); // not available in OpenGL ES; rendering is desktop-only anyway
#endif
        glReadPixels(vp[0], vp[1], w, h, GL_RGBA, GL_UNSIGNED_BYTE, s_pixels.data());
        fwrite(s_pixels.data(), 1, s_pixels.size(), s_pipe);

        // Sanity check: warn if the first second of frames contains no picture at all.
        if (!s_sawPicture && s_framesWritten < s_fps) {
            for (size_t i = 0; i + 2 < s_pixels.size(); i += 4 * 97) {
                if (s_pixels[i] | s_pixels[i + 1] | s_pixels[i + 2]) { s_sawPicture = true; break; }
            }
            if (!s_sawPicture && s_framesWritten == s_fps - 1) {
                log::warn("[Loom] the first {} render frames are completely black", s_fps);
                Loom::get().notify("Render frames are black. Details are in Geode's log, search for [Loom].", false);
            }
        }
        ++s_framesWritten;
    }
}
