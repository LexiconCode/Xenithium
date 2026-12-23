// Xenithium · the server routes: GET /api/server, POST /api/server/{launch,restart,stop,cancel}. Each action answers
// 202 once under way; its progress follows as `server` events.
#include <algorithm>

#include "console.hpp"
#include "json_out.hpp"
#include "modules.hpp"

namespace xenithium::launch::web {

namespace {

// The drain a restart allows running replies (the engine's drain takes 1 to 3600 s; 120 when the body names none).
constexpr int kDefaultDrainS = 120;
constexpr int kMinDrainS = 1;
constexpr int kMaxDrainS = 3600;

void accepted(Call &call) { reply_json(call.res, status::kAccepted, json::Value::object()); }

}  // namespace

void add_server_routes(Router &router, Console &c) {
  router.add("GET", "/api/server", [&c](Call &call) { reply_json(call.res, status::kOk, c.server.info()); });

  router.add("POST", "/api/server/launch", [&c](Call &call) {
    const json::Value body = call.body();
    std::optional<std::string> model = string_at(body, "model_id");
    if (!model) model = string_at(c.server.info(), "model_id");
    if (!model || model->empty()) throw ApiError(status::kBadRequest, "invalid", "Name the model to launch: {\"model_id\": \"...\"}.");
    c.server.launch({.model_id = *model, .preset_name = {}, .overrides = {}});
    accepted(call);
  });

  // {"model_id": "..."} serves that model next; without it the same model starts again.
  router.add("POST", "/api/server/restart", [&c](Call &call) {
    const json::Value body = call.body();
    const int64_t drain = int_at(body, "drain_timeout_s").value_or(kDefaultDrainS);
    const std::optional<std::string> model = string_at(body, "model_id");
    if (model && model->empty()) throw ApiError(status::kBadRequest, "invalid", "Name the model to switch to: {\"model_id\": \"...\"}.");
    c.server.restart(static_cast<int>(std::clamp<int64_t>(drain, kMinDrainS, kMaxDrainS)), model);
    accepted(call);
  });

  router.add("POST", "/api/server/stop", [&c](Call &call) {
    c.server.stop();
    accepted(call);
  });

  router.add("POST", "/api/server/cancel", [&c](Call &call) {
    c.server.cancel();
    accepted(call);
  });
}

}  // namespace xenithium::launch::web
