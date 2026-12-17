// Xenithium · the catalog's "Sampling defaults" settings: the sampling of requests that send none.
// One entry per setting: the field it fills, its bounds and its description (the help panel and the docs row of
// docs/server-env.md); the default is the field's initialiser.
#include "entries.hpp"

namespace xenithium::settings::entries {

namespace {

constexpr Choice kTemperatureChoices[] = {{"", "the checkpoint's"}, {"0", "greedy"}, {"0.3"}, {"0.6"}, {"0.7"}, {"1.0"}};
constexpr Choice kTopPChoices[] = {{"", "the checkpoint's"}, {"0.8"}, {"0.9"}, {"0.95"}, {"1", "off"}};
constexpr Choice kTopKChoices[] = {{"", "the checkpoint's"}, {"0", "off"}, {"20"}, {"40"}, {"100"}};
constexpr Choice kTopKNames[] = {{"-1", "off"}};
constexpr Choice kMinPChoices[] = {{"", "the checkpoint's"}, {"0", "off"}, {"0.01"}, {"0.05"}, {"0.1"}};
constexpr Choice kPresencePenaltyChoices[] = {{"", "off"}, {"0", "off"}, {"0.5"}, {"1.0"}, {"1.5"}};
constexpr Choice kRepetitionPenaltyChoices[] = {{"", "the checkpoint's"}, {"1", "off"}, {"1.05"}, {"1.1"}};
constexpr Choice kThinkingChoices[] = {{"auto", "auto (the model's)"}, {"on"}, {"off"}};
// XEN_THINKING_DEFAULT, a name settings files already use for this setting: read as XEN_THINKING, with a notice
// naming it.
constexpr std::string_view kThinkingFormerKeys[] = {"XEN_THINKING_DEFAULT"};

constexpr Setting kEntries[] = {
    {.key = "XEN_TEMPERATURE", .flag = "--temperature", .label = "Temperature", .group = Group::sampling, .kind = Kind::real,
     .bounds = {.lo = 0, .hi = 100, .choices = kTemperatureChoices, .empty_ok = true}, .bind = bind<&serve::Options::temperature>(), .value_hint = "X",
     .brief = "How random the answers of requests without their own `temperature` are. Lower = more focused and repeatable; maths and code often do "
         "best low.\n"
         "\n"
         "`empty`  the model's recommended value (Qwen3.8: 1.0)\n"
         "`0`  greedy: always the most likely token\n"
         "`0.3`  focused (maths, code)\n"
         "\n"
         "A request's own value always wins."},
    {.key = "XEN_TOP_P", .flag = "--top-p", .label = "Top-p", .group = Group::sampling, .kind = Kind::real,
     .bounds = {.lo = 0, .hi = 1, .choices = kTopPChoices, .empty_ok = true, .lo_open = true}, .bind = bind<&serve::Options::top_p>(), .value_hint = "X",
     .brief = "Requests without their own `top_p` sample only from the most likely tokens that together reach this probability.\n"
         "\n"
         "`empty`  the model's recommended value (Qwen3.8: 0.95)\n"
         "`1`  off"},
    {.key = "XEN_TOP_K", .flag = "--top-k", .label = "Top-k", .group = Group::sampling, .kind = Kind::integer,
     .bounds = {.lo = -1, .hi = 1073741824, .choices = kTopKChoices, .empty_ok = true}, .names = kTopKNames, .bind = bind<&serve::Options::top_k>(),
     .unit = "tokens", .value_hint = "N",
     .brief = "Requests without their own `top_k` sample only from this many most likely tokens.\n"
         "\n"
         "`empty`  the model's recommended value (Qwen3.8: 20)\n"
         "`0`  off"},
    {.key = "XEN_MIN_P", .flag = "--min-p", .label = "Min-p", .group = Group::sampling, .kind = Kind::real,
     .bounds = {.lo = 0, .hi = 1, .choices = kMinPChoices, .empty_ok = true}, .bind = bind<&serve::Options::min_p>(), .value_hint = "X",
     .brief = "Requests without their own `min_p` drop tokens less likely than this fraction of the most likely one.\n"
         "\n"
         "`empty`  the model's (0: off)"},
    {.key = "XEN_PRESENCE_PENALTY", .flag = "--presence-penalty", .label = "Presence penalty", .group = Group::sampling, .kind = Kind::real,
     .bounds = {.lo = -2, .hi = 2, .choices = kPresencePenaltyChoices, .empty_ok = true}, .bind = bind<&serve::Options::presence_penalty>(),
     .value_hint = "X",
     .brief = "Requests without their own `presence_penalty` are pushed away from tokens they already wrote (positive: fewer repeats, more new words; "
         "negative: the opposite).\n"
         "\n"
         "`empty` / `0`  off\n"
         "\n"
         "Takes: - a little decode speed: penalised requests sample from the whole vocabulary on the CPU."},
    {.key = "XEN_REPETITION_PENALTY", .flag = "--repetition-penalty", .label = "Repetition penalty", .group = Group::sampling, .kind = Kind::real,
     .bounds = {.lo = 0, .hi = 100, .choices = kRepetitionPenaltyChoices, .empty_ok = true, .lo_open = true},
     .bind = bind<&serve::Options::repetition_penalty>(), .value_hint = "X",
     .brief = "Requests without their own `repetition_penalty` make every token already seen (prompt or answer) less likely by this factor.\n"
         "\n"
         "`empty`  the model's (1: off)\n"
         "`1.05`  mild\n"
         "\n"
         "Takes: - a little decode speed, as the presence penalty."},
    {.key = "XEN_CONSTRAINT_IN_PROMPT", .flag = "--constraint-in-prompt", .label = "Tell the model the output format", .group = Group::sampling,
     .kind = Kind::toggle, .bind = bind<&serve::Options::constraint_in_prompt>(), .value_hint = "0|1", .stub_reads = true,
     .brief = "Structured output (response_format, guided_json / regex / grammar / choice): one line naming the schema, pattern, grammar or "
         "choices at the end of the last user message, as OpenAI's structured outputs show the model its schema. The grammar still enforces "
         "the format; the model knows it in advance, so it writes the fields in the schema's order, with its types and formats, instead of "
         "being corrected token by token. A request's constraint_in_prompt (true / false) overrides it.\n"
         "\n"
         "`on`  the default\n"
         "`off`  the prompt as sent\n"
         "\n"
         "Gives: + field accuracy (JSON-schema extraction 94-97% -> 99.6-100% on Qwen4), shorter answers. Takes: - the line's prompt tokens "
         "(a schema's size).\n"
         "Output: changes for constrained requests (a different prompt)."},
    {.key = "XEN_TOOL_GRAMMAR", .flag = "--tool-grammar", .label = "Constrain tool calls", .group = Group::sampling, .kind = Kind::toggle,
     .bind = bind<&serve::Options::tool_grammar>(), .value_hint = "0|1", .stub_reads = true,
     .brief = "Tool calls with tool_choice auto on a chat format that has a tool-call grammar (Qwen4, Qwen3.8; a build with xgrammar): a "
         "call is constrained once the model starts one: one of the offered tools' names, then that tool's parameters with their names, "
         "types and required set. Text and reasoning stay free. A request's tool_grammar (true / false) overrides it.\n"
         "\n"
         "`on`  the default\n"
         "`off`  calls as the model writes them\n"
         "\n"
         "Gives: + no malformed calls (unknown tool, misnamed or missing parameter, wrong type). Takes: - a grammar compile per distinct "
         "tool list (cached).\n"
         "Output: changes for tool calls the model would have written malformed."},
    {.key = "XEN_THINKING", .flag = "--thinking", .label = "Thinking", .group = Group::sampling, .kind = Kind::choice,
     .bounds = {.choices = kThinkingChoices}, .bind = bind<&serve::Options::thinking>(), .value_hint = "auto|on|off", .stub_reads = true,
     .brief = "Whether chat requests that send neither `enable_thinking` (in `chat_template_kwargs`) nor `reasoning_effort` reason before "
         "they answer.\n"
         "\n"
         "`auto`  the model's default (every shipped model thinks)\n"
         "`on`  they think\n"
         "`off`  they answer at once: no `reasoning` in the reply\n"
         "\n"
         "A request's own value always wins.\n"
         "Gives: + with `off`, shorter and sooner replies.\n"
         "Output: the template's no-thinking prompt for the requests it applies to.\n"
         "Note: whether the model calls a tool more or less often without thinking depends on the prompt; try both on your own requests. "
         "`XEN_THINKING_DEFAULT` is read as this setting.",
     .former_keys = kThinkingFormerKeys},
};

}  // namespace

std::span<const Setting> sampling() { return kEntries; }

}  // namespace xenithium::settings::entries
