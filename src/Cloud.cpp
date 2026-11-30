// Client for the Loom cloud (see server/ for the reference server).
// Requests run on a worker thread and call back on the main thread.
#include "Loom.hpp"
#include "CloudConfig.hpp"
#include <Geode/utils/base64.hpp>
#include <Geode/utils/web.hpp>
#include <thread>

namespace loom::cloud {
    using geode::utils::web::WebRequest;

    namespace {
        struct Reply {
            int code = 0;
            std::vector<uint8_t> data;
            std::string netError;

            matjson::Value json() const {
                auto parsed = matjson::parse(std::string(data.begin(), data.end()));
                return parsed ? parsed.unwrap() : matjson::Value();
            }
            // Error text from a failed reply.
            std::string error() const {
                if (!netError.empty()) return netError;
                auto j = json();
                if (j.isObject() && j.contains("error")) return j["error"].asString().unwrapOr("Server error");
                return fmt::format("Server returned HTTP {}", code);
            }
            bool ok() const { return netError.empty() && code >= 200 && code < 300; }
        };

        std::string token() { return Mod::get()->getSettingValue<std::string>("cloud-token"); }

        void request(std::string method, std::string path, std::optional<matjson::Value> body, bool auth,
                     std::function<void(Reply)> cb) {
            auto url = baseUrl() + path;
            auto bearer = auth ? token() : std::string();
            std::thread([=, cb = std::move(cb)]() mutable {
                WebRequest req;
                req.userAgent("Loom");
                if (!bearer.empty()) req.header("Authorization", "Bearer " + bearer);
                if (body) req.bodyJSON(*body);
                auto res = req.sendSync(method, url);

                Reply r;
                r.code = res.code();
                r.data = res.data();
                if (res.error()) r.netError = std::string(res.errorMessage());
                queueInMainThread([cb = std::move(cb), r = std::move(r)]() mutable { cb(std::move(r)); });
            }).detach();
        }

        Entry parseEntry(matjson::Value const& v) {
            Entry e;
            e.id = v["id"].asString().unwrapOr("");
            e.name = v["name"].asString().unwrapOr("");
            e.author = v["author"].asString().unwrapOr("");
            e.levelName = v["levelName"].asString().unwrapOr("");
            e.levelId = static_cast<uint32_t>(v["levelId"].asInt().unwrapOr(0));
            e.frames = static_cast<uint32_t>(v["frames"].asInt().unwrapOr(0));
            e.tps = static_cast<float>(v["tps"].asDouble().unwrapOr(240.0));
            e.spotlight = v["spotlight"].asBool().unwrapOr(false);
            e.downloads = static_cast<int>(v["downloads"].asInt().unwrapOr(0));
            return e;
        }
    }

    std::string baseUrl() {
        std::string url = CLOUD_URL;
        while (!url.empty() && url.back() == '/') url.pop_back();
        return url;
    }

    bool configured() { return !baseUrl().empty(); }

    void list(uint32_t levelId, std::function<void(Result<std::vector<Entry>>)> cb) {
        if (!configured()) return cb(Err("No cloud server set. Add one in the Loom settings."));
        request("GET", fmt::format("/macros?level={}", levelId), std::nullopt, false, [cb = std::move(cb)](Reply r) {
            if (!r.ok()) return cb(Err(r.error()));
            auto j = r.json();
            std::vector<Entry> out;
            auto arr = j["macros"];
            for (size_t i = 0; i < arr.size(); ++i) out.push_back(parseEntry(arr[i]));
            cb(Ok(std::move(out)));
        });
    }

    void download(std::string const& id, std::function<void(Result<Macro>)> cb) {
        if (!configured()) return cb(Err("No cloud server set"));
        request("GET", "/macros/" + id + "/download", std::nullopt, false, [cb = std::move(cb)](Reply r) {
            if (!r.ok()) return cb(Err(r.error()));
            cb(Macro::deserialize(r.data));
        });
    }

    void me(std::function<void(Result<Me>)> cb) {
        if (!configured()) return cb(Err("The cloud server is not available"));
        if (token().empty()) return cb(Err("Not registered yet"));
        request("GET", "/me", std::nullopt, true, [cb = std::move(cb)](Reply r) {
            if (!r.ok()) return cb(Err(r.error()));
            auto j = r.json();
            Me m;
            m.name = j["name"].asString().unwrapOr("");
            m.whitelisted = j["whitelisted"].asBool().unwrapOr(false);
            m.anonymous = j["anonymous"].asBool().unwrapOr(false);
            cb(Ok(std::move(m)));
        });
    }

    void upload(Macro const& macro, bool spotlight, std::function<void(Result<bool>)> cb) {
        if (!configured()) return cb(Err("The cloud server is not available"));
        if (macro.empty()) return cb(Err("The macro is empty"));
        // The level ID lives inside the macro file; the server reads it from there as well.
        if (macro.levelId == 0) return cb(Err("This macro has no level ID. Record it inside a level."));

        auto body = matjson::makeObject({
            {"data", geode::utils::base64::encode(std::span<uint8_t const>(macro.serialize()))},
            {"spotlight", spotlight},
        });
        auto send = [body, cb](std::string) mutable {
            request("POST", "/macros", body, true, [cb](Reply r) {
                if (!r.ok()) return cb(Err(r.error()));
                cb(Ok(r.json()["spotlight"].asBool().unwrapOr(false)));
            });
        };

        // The token belongs to the account name it was registered with. If the player is now
        // logged in as somebody else, register again (unless a token was pasted in by hand).
        auto author = Loom::authorName();
        auto owner = Mod::get()->getSavedValue<std::string>("cloud-owner", "");
        bool needsRegister = token().empty() || (!owner.empty() && owner != author);
        if (!needsRegister) return send({});

        auto regBody = author == "Anonymous"
            ? matjson::makeObject({{"anonymous", true}})
            : matjson::makeObject({{"name", author}});
        request("POST", "/register", regBody, false, [send = std::move(send), cb, author](Reply r) mutable {
            if (!r.ok()) return cb(Err(r.error()));
            auto tok = r.json()["token"].asString().unwrapOr("");
            if (tok.empty()) return cb(Err("Server did not return a token"));
            Mod::get()->setSettingValue<std::string>("cloud-token", tok);
            Mod::get()->setSavedValue<std::string>("cloud-owner", author);
            send({});
        });
    }
}
