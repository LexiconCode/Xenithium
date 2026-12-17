// Xenithium · the built-in chat formats behind text:ChatFormat (xenithium/text/chat_formats.hpp):
// render: the request normalisation (request.cpp) followed by the arch's chat template rendered by hand
// (template_*.cpp), or the checkpoint's own template through the Jinja interpreter (JinjaChat).
// parser: the reasoning + tool-call parsers of a non-streaming response (parser_*.cpp).
// tests/data/chat_golden*.json hold the cases of every rule; comments say why a rule exists, the goldens say that it
// holds.
#include "xenithium/text/chat_formats.hpp"

#include "chat_internal.hpp"

namespace xenithium::text {

using chat::detail::Message;
using chat::detail::Type;
using chat::detail::Value;
using namespace chat::detail;

namespace {

// text cut before each turn header (role_at: the header's role at a position, empty = none there; every header
// starts with "<|"), a segment per piece
template <class RoleAt>
void split_headers(std::string text, RoleAt role_at, std::vector<text::PromptSegment> &out) {
  out.clear();
  size_t from = 0;
  for (size_t at = text.find("<|", 1); at != std::string::npos; at = text.find("<|", at + 1))
    if (!role_at(text, at).empty()) {
      out.push_back({text.substr(from, at - from), true, role_at(text, from)});
      from = at;
    }
  out.push_back({text.substr(from), true, role_at(text, from)});
}
// ChatML: "<|im_start|>ROLE\n"
void chatml_turns(std::string text, std::vector<text::PromptSegment> &out) {
  split_headers(std::move(text), [](const std::string &t, size_t at) -> std::string {
    constexpr std::string_view kHead = "<|im_start|>";
    if (t.compare(at, kHead.size(), kHead) != 0) return {};
    const size_t b = at + kHead.size(), e = t.find('\n', b);
    return e == std::string::npos ? std::string() : t.substr(b, e - b);
  }, out);
}
// GLM: a bare role marker "<|ROLE|>"
void glm_turns(std::string text, std::vector<text::PromptSegment> &out) {
  split_headers(std::move(text), [](const std::string &t, size_t at) -> std::string {
    for (const std::string_view r : {"system", "developer", "user", "assistant", "observation"})
      if (t.compare(at, r.size() + 4, "<|" + std::string(r) + "|>") == 0) return std::string(r);
    return {};
  }, out);
}

// The structural tag of xgrammar's qwen_3_5 builtin (builtin_structural_tag.py) for Qwen XML tool calls
// (<tool_call>\n<function=NAME>\n<parameter=K>\nV\n</parameter>...): once the model writes "<tool_call>\n<function="
// the call is one of the offered tools' names, then that tool's parameters (qwen_xml: a string raw, anything else as
// JSON) with their schema's names, types and required set. Reasoning markers stay outside it.
Value qwen_xml_tool_grammar(const Value &tools, bool parallel_calls) {
  Value tags = Value::array();
  for (const Value &t : tools.arr) {
    const Value *f = t.get_object("function");
    const std::string *name = f ? f->get_string("name") : nullptr;
    if (!name) continue;
    Value content = Value::object();
    content.set("type", Value::string("json_schema"));
    content.set("json_schema", text::tool_arguments_schema(t));
    content.set("style", Value::string("qwen_xml"));
    Value tag = Value::object();
    tag.set("type", Value::string("tag"));
    tag.set("begin", Value::string("<tool_call>\n<function=" + *name + ">\n"));
    tag.set("content", std::move(content));
    tag.set("end", Value::string("\n</function>\n</tool_call>"));
    tags.push(std::move(tag));
  }
  if (tags.arr.empty()) return Value();
  Value trig = Value::array(), ex = Value::array();
  trig.push(Value::string("<tool_call>\n<function="));
  ex.push(Value::string("<think>"));
  ex.push(Value::string("</think>"));
  Value fmt = Value::object();
  fmt.set("type", Value::string("triggered_tags"));
  fmt.set("triggers", std::move(trig));
  fmt.set("tags", std::move(tags));
  fmt.set("excludes", std::move(ex));
  fmt.set("stop_after_first", Value::boolean(!parallel_calls));
  Value out = Value::object();
  out.set("type", Value::string("structural_tag"));
  out.set("format", std::move(fmt));
  return out;
}

// render_segments of a flat template: its text split at the turn headers
bool render_split(const text::ChatFormat &f, const Value &messages, const Value *tools, const text::ChatOptions &opt,
                  std::vector<text::PromptSegment> &out, std::string &err) {
  std::string text;
  if (!f.render(messages, tools, opt, text, err)) return false;
  f.split_turns(std::move(text), out);
  return true;
}

class Glm47Chat final : public text::ChatFormat {
 public:
  bool render(const Value &messages, const Value *tools, const text::ChatOptions &opt, std::string &out, std::string &err) const override {
    std::vector<Message> msgs;
    if (!normalise_messages(messages, msgs, err, {.keep_developer = true, .images = opt.images})) return false;
    std::vector<Value> tl;
    const bool have_tools = tools && !tools->is_null();
    if (have_tools && !normalise_tools(*tools, tl, err)) return false;
    return render_template_flint(msgs, have_tools ? &tl : nullptr, opt, out, err);
  }
  bool render_segments(const Value &messages, const Value *tools, const text::ChatOptions &opt, std::vector<text::PromptSegment> &out,
                       std::string &err) const override {
    return render_split(*this, messages, tools, opt, out, err);
  }
  void split_turns(std::string text, std::vector<text::PromptSegment> &out) const override { glm_turns(std::move(text), out); }
  // The parser's view: on unless chat_template_kwargs sets enable_thinking (a JSON null counts as unset).
  bool thinking(const Value *v) const override {
    if (!v || v->is_null()) return true;
    switch (v->type) {
      case Type::boolean: return v->b;
      case Type::number: return v->num != 0;
      case Type::string: return !v->str.empty();
      case Type::array: return !v->arr.empty();
      case Type::object: return !v->obj.empty();
      default: return true;
    }
  }
  std::unique_ptr<text::OutputParser> parser(bool thinking, bool tools) const override { return make_glm47_parser(thinking, tools, nullptr); }
  std::unique_ptr<text::OutputParser> parser_no_tool_calls(bool thinking) const override {
    return make_glm47_parser(thinking, false, nullptr, true);
  }
  std::unique_ptr<text::OutputParser> parser(bool thinking, const Value *tools) const override {
    const bool have = tools && !tools->is_null();
    return make_glm47_parser(thinking, have, have ? tools : nullptr);
  }
  bool exclude_tools_on_none() const override { return true; }
  void finish_content(std::string &content, bool tool_markup) const override {
    if (tool_markup) content.erase(0, skip_space(content, 0));
  }
};

class Qwen3Chat final : public text::ChatFormat {
 public:
  explicit Qwen3Chat(ChatTemplate t) : tpl_(t) {}
  Value tool_call_grammar(const Value &tools, bool parallel_calls) const override {
    return tpl_ == ChatTemplate::qwen38 ? qwen_xml_tool_grammar(tools, parallel_calls) : Value();
  }
  bool render_segments(const Value &messages, const Value *tools, const text::ChatOptions &opt, std::vector<text::PromptSegment> &out,
                       std::string &err) const override {
    return render_split(*this, messages, tools, opt, out, err);
  }
  void split_turns(std::string text, std::vector<text::PromptSegment> &out) const override { chatml_turns(std::move(text), out); }
  bool render(const Value &messages, const Value *tools, const text::ChatOptions &opt, std::string &out,
              std::string &err) const override {
    std::vector<Message> msgs;
    if (!normalise_messages(messages, msgs, err, {.images = opt.images})) return false;
    std::vector<Value> tl;
    const bool have_tools = tools && !tools->is_null();
    if (have_tools && !normalise_tools(*tools, tl, err)) return false;
    if (tpl_ == ChatTemplate::nanbeige43) return render_template_nanbeige(msgs, have_tools ? &tl : nullptr, opt, out, err);
    return render_template_qwen38(msgs, have_tools ? &tl : nullptr, opt, out, err);
  }

  // chat_template_kwargs.get("enable_thinking", True) under Python truthiness: an explicit null
  // is off here although the template treats it as undefined (on).
  bool thinking(const Value *v) const override {
    if (!v) return true;
    switch (v->type) {
      case Type::null: return false;
      case Type::boolean: return v->b;
      case Type::number: return v->num != 0;
      case Type::string: return !v->str.empty();
      case Type::array: return !v->arr.empty();
      case Type::object: return !v->obj.empty();
    }
    return true;
  }

  std::unique_ptr<text::OutputParser> parser(bool thinking, bool tools) const override {
    return make_qwen3_parser(thinking, tools, nullptr);
  }

  void finish_content(std::string &content, bool tool_markup) const override {
    if (tool_markup) content.erase(0, skip_space(content, 0));
  }
  std::unique_ptr<text::OutputParser> parser_no_tool_calls(bool thinking) const override {
    return make_qwen3_parser(thinking, false, nullptr, {.raw_content = true});
  }

  std::unique_ptr<text::OutputParser> parser(bool thinking, const Value *tools) const override {
    const bool have = tools && !tools->is_null();
    return make_qwen3_parser(thinking, have, have ? tools : nullptr);
  }

 private:
  ChatTemplate tpl_;
};

// Qwen4 (encoding_qwen4.py): the prompt as segments, message data tokenized without special-token matching; thinking
// follows the (enable_thinking, reasoning_effort) table ("off" pre-fills an empty think block); the qwen3 reasoning parser
// with Qwen4Detector's argument reading.
class Qwen4Chat final : public text::ChatFormat {
  static constexpr Qwen3ParserOptions kQwen4Parser{.args = ToolArgs::qwen4_detector};

 public:
  bool segmented() const override { return true; }
  bool join_tool_parts() const override { return false; }
  Value tool_call_grammar(const Value &tools, bool parallel_calls) const override { return qwen_xml_tool_grammar(tools, parallel_calls); }
  void split_turns(std::string text, std::vector<text::PromptSegment> &out) const override { chatml_turns(std::move(text), out); }
  bool render_segments(const Value &messages, const Value *tools, const text::ChatOptions &opt, std::vector<text::PromptSegment> &out,
                       std::string &err) const override {
    std::vector<Message> msgs;
    if (!normalise_messages(messages, msgs, err, {.keep_developer = true, .images = opt.images, .join_tool_parts = false})) return false;
    std::vector<Value> tl;
    const bool have_tools = tools && !tools->is_null();
    if (have_tools && !normalise_tools(*tools, tl, err)) return false;  // validation; the tools render as sent
    return render_template_qwen4(messages, msgs, have_tools ? tools : nullptr, opt, out, err);
  }
  bool render(const Value &messages, const Value *tools, const text::ChatOptions &opt, std::string &out, std::string &err) const override {
    std::vector<text::PromptSegment> segs;
    if (!render_segments(messages, tools, opt, segs, err)) return false;
    out.clear();
    for (const auto &s : segs) out += s.text;
    return true;
  }
  bool thinking(const Value *v) const override { return thinking_with_effort(v, nullptr); }
  bool effort_off_disables_thinking() const override { return true; }
  // The generation starts inside the reasoning unless the effective effort is "off" (an invalid pair never renders).
  bool thinking_with_effort(const Value *enable_thinking, const Value *reasoning_effort) const override {
    text::ChatOptions o;
    o.enable_thinking = text::flag_of(enable_thinking);
    o.reasoning_effort = reasoning_effort;
    std::string err;
    return qwen4_effort(o, err) != "off";
  }
  std::unique_ptr<text::OutputParser> parser(bool thinking, bool tools) const override {
    return make_qwen3_parser(thinking, tools, nullptr, kQwen4Parser);
  }
  std::unique_ptr<text::OutputParser> parser(bool thinking, const Value *tools) const override {
    const bool have = tools && !tools->is_null();
    return make_qwen3_parser(thinking, have, have ? tools : nullptr, kQwen4Parser);
  }
  std::unique_ptr<text::OutputParser> parser_no_tool_calls(bool thinking) const override {
    return make_qwen3_parser(thinking, false, nullptr, {.raw_content = true, .args = ToolArgs::qwen4_detector});
  }
  void finish_content(std::string &content, bool tool_markup) const override {
    if (tool_markup) content.erase(0, skip_space(content, 0));
  }
};

// The checkpoint's template through the Jinja interpreter, over the normalised conversation.
class JinjaChat final : public text::ChatFormat {
 public:
  JinjaChat(std::unique_ptr<text::ChatFormat> base, std::shared_ptr<const text::jinja::Template> tpl, Value globals, bool keep_developer)
      : base_(std::move(base)), tpl_(std::move(tpl)), globals_(std::move(globals)), keep_developer_(keep_developer) {}

  bool render(const Value &messages, const Value *tools, const text::ChatOptions &opt, std::string &out, std::string &err) const override {
    std::vector<Message> msgs;
    if (!normalise_messages(messages, msgs, err, {.keep_developer = keep_developer_, .images = opt.images, .join_tool_parts = base_->join_tool_parts()}))
      return false;
    std::vector<Value> tl;
    const bool have_tools = tools && !tools->is_null();
    if (have_tools && !normalise_tools(*tools, tl, err)) return false;
    const bool parts = tpl_->iterates_content();
    Value conv = Value::array();
    for (const auto &m : msgs) {
      Value o = Value::object();
      o.set("role", Value::string(m.role));
      if (parts) {
        Value c = Value::array();
        for (size_t k = 0; k < m.parts.size(); ++k) {
          Value part = Value::object();
          if (k < m.image.size() && m.image[k]) {  // the template prints its own placeholder for an image / video item
            part.set("type", Value::string(m.image[k] == 2 ? "video" : "image"));
          } else {
            part.set("type", Value::string("text"));
            part.set("text", Value::string(m.parts[k]));
          }
          c.push(std::move(part));
        }
        o.set("content", std::move(c));
      } else {
        o.set("content", Value::string(m.joined("\n")));
      }
      if (m.reasoning) o.set("reasoning_content", *m.reasoning);
      if (!m.calls.empty()) {
        Value calls = Value::array();
        for (const auto &c : m.calls) {
          Value fn = Value::object();
          fn.set("name", Value::string(c.name));
          fn.set("arguments", c.args);
          Value call = Value::object();
          call.set("id", Value::string(c.id));
          call.set("type", Value::string("function"));
          call.set("function", std::move(fn));
          calls.push(std::move(call));
        }
        o.set("tool_calls", std::move(calls));
      }
      if (m.tool_call_id) o.set("tool_call_id", *m.tool_call_id);
      conv.push(std::move(o));
    }
    Value ctx = globals_;
    if (opt.kwargs && opt.kwargs->is_object())  // null kwargs are dropped (the template sees them undefined)
      for (const auto &kv : opt.kwargs->obj)
        if (!kv.second.is_null()) ctx.set(kv.first, kv.second);
    ctx.set("messages", std::move(conv));
    if (have_tools) {
      Value t = Value::array();
      for (auto &x : tl) t.push(std::move(x));
      ctx.set("tools", std::move(t));
    } else {
      ctx.set("tools", Value());
    }
    ctx.set("add_generation_prompt", Value::boolean(opt.add_generation_prompt));
    auto flag = [&](const char *k, text::Flag f) {
      if (f == text::Flag::yes || f == text::Flag::no) ctx.set(k, Value::boolean(f == text::Flag::yes));
      else if (f == text::Flag::unset) ctx.erase(k);
    };
    flag("enable_thinking", opt.enable_thinking);
    flag("preserve_thinking", opt.preserve_thinking);
    if (opt.reasoning_effort) ctx.set("reasoning_effort", *opt.reasoning_effort);
    return tpl_->render(ctx, out, err);
  }
  bool thinking(const Value *v) const override { return base_->thinking(v); }
  bool thinking_with_effort(const Value *v, const Value *effort) const override { return base_->thinking_with_effort(v, effort); }
  bool effort_off_disables_thinking() const override { return base_->effort_off_disables_thinking(); }
  std::unique_ptr<text::OutputParser> parser(bool thinking, bool tools) const override { return base_->parser(thinking, tools); }
  std::unique_ptr<text::OutputParser> parser(bool thinking, const Value *tools) const override { return base_->parser(thinking, tools); }
  std::unique_ptr<text::OutputParser> parser_no_tool_calls(bool thinking) const override { return base_->parser_no_tool_calls(thinking); }
  void finish_content(std::string &content, bool tool_markup) const override { base_->finish_content(content, tool_markup); }
  bool exclude_tools_on_none() const override { return base_->exclude_tools_on_none(); }
  bool render_segments(const Value &messages, const Value *tools, const text::ChatOptions &opt, std::vector<text::PromptSegment> &out,
                       std::string &err) const override {
    return render_split(*this, messages, tools, opt, out, err);
  }
  void split_turns(std::string text, std::vector<text::PromptSegment> &out) const override { base_->split_turns(std::move(text), out); }
  Value tool_call_grammar(const Value &tools, bool parallel_calls) const override { return base_->tool_call_grammar(tools, parallel_calls); }

 private:
  std::unique_ptr<text::ChatFormat> base_;
  std::shared_ptr<const text::jinja::Template> tpl_;
  Value globals_;
  bool keep_developer_;
};

}  // namespace

std::unique_ptr<ChatFormat> make_jinja_chat_format(std::unique_ptr<ChatFormat> base, std::shared_ptr<const jinja::Template> tpl, json::Value globals,
                                                   bool keep_developer) {
  return std::make_unique<JinjaChat>(std::move(base), std::move(tpl), std::move(globals), keep_developer);
}

Value tool_arguments_schema(const Value &tool) {
  const Value *f = tool.get_object("function");
  const Value *given = f ? f->get("parameters") : nullptr;
  Value s = given && given->is_object() ? *given : Value::object();
  if (s.obj.empty()) s.set("properties", Value::object());
  if (!s.get("type")) s.set("type", Value::string("object"));
  return s;
}

std::unique_ptr<ChatFormat> make_chat_format(ChatTemplate t) {
  if (t == ChatTemplate::flint) return std::make_unique<Glm47Chat>();
  if (t == ChatTemplate::qwen4) return std::make_unique<Qwen4Chat>();
  return std::make_unique<Qwen3Chat>(t);
}

}  // namespace xenithium:text
