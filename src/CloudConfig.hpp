#pragma once

namespace loom::cloud {
    // Address of the Loom cloud server (the Cloudflare Worker in server/). It is fixed on
    // purpose: macros are only ever stored on that one server. Empty would mean "not deployed".
    inline constexpr char CLOUD_URL[] = "https://loom-cloud.szelzoltan001.workers.dev";
}
