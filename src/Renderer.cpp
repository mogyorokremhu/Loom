// Video renderer: pipes raw frames from the running scene into ffmpeg.
// The game is stepped with a fixed delta (1 / render FPS) so the output is
// smooth regardless of how long each frame takes to encode. When the render
// finishes, the level's song is muxed into the video in a second ffmpeg pass.
#include "Loom.hpp"
#include <cstdio>
#include <thread>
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
        FILE* s_pipe = nullptr;
        int s_framesWritten = 0;
        bool s_sawPicture = false;
        CCRenderTexture* s_rt = nullptr;
        int s_fps = 60;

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
        if (runCommand(quote(s_ffmpeg) + " -version") != 0) {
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
        // The game clips with the stencil buffer, so the target needs depth + stencil, otherwise
        // everything is clipped away and the video is black.
#ifdef GL_DEPTH24_STENCIL8
        s_rt = CCRenderTexture::create(w, h, kCCTexture2DPixelFormat_RGBA8888, GL_DEPTH24_STENCIL8);
#else
        s_rt = CCRenderTexture::create(w, h, kCCTexture2DPixelFormat_RGBA8888);
#endif
        s_rt->retain();
        s_framesWritten = 0;
        s_sawPicture = false;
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
        s_rt->beginWithClear(0.f, 0.f, 0.f, 1.f, 1.f, 0);
        scene->visit();
        s_rt->end();
        if (auto* img = s_rt->newCCImage(true)) {
            auto* data = img->getData();
            auto len = static_cast<size_t>(img->getDataLen());
            fwrite(data, 1, len, s_pipe);

            // Sanity check: warn if the first second of frames contains no picture at all.
            if (!s_sawPicture && s_framesWritten < s_fps) {
                for (size_t i = 0; i + 2 < len; i += 4 * 97) {
                    if (data[i] | data[i + 1] | data[i + 2]) { s_sawPicture = true; break; }
                }
                if (!s_sawPicture && s_framesWritten == s_fps - 1) {
                    log::warn("[Loom] the first {} render frames are completely black", s_fps);
                    Loom::get().notify("Render frames are black, capture failed (see log)", false);
                }
            }
            ++s_framesWritten;
            img->release();
        }
    }
}
