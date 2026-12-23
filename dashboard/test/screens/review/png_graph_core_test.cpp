// Qt-free tests of ui/data/png_graph.hpp on synthetic PNGs.
//
// The expected lines of `kAgreeing` are what Rogue Play's own reader,
// pipeline/src/assets/comfy/png_generation.py, gives for the same files. To compare again,
// run this program with `--write DIR`: it saves each PNG with its line beside it.
#include "png_fixture.hpp"

#include <chrono>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace rp::dashboard;
using png_fixture::comfy_png;
using png_fixture::kTwoAdapters;
using png_fixture::png;
using png_fixture::text_chunk;
using png_graph::State;
using png_graph::Summary;

namespace {

int g_failures = 0;

void check(bool ok, const std::string& what, int line) {
  if (ok) return;
  std::cerr << "FAIL [line " << line << "]: " << what << "\n";
  ++g_failures;
}
#define CHECK(cond) check((cond), #cond, __LINE__)
#define CHECK_TEXT(got, want) check((got) == (want), "got  " + (got) + "\n     want " + (want), __LINE__)

std::string joined(const std::vector<std::string>& values) {
  std::string out;
  for (const auto& value : values) out += (out.empty() ? "" : " + ") + value;
  return out;
}

std::string line(const Summary& s) {
  std::vector<std::string> adapters;
  for (const auto& a : s.adapters)
    adapters.push_back(a.name + "@" + a.model + (a.model_only ? "" : "/" + a.clip));
  return joined(s.checkpoints) + " | " + joined(adapters) + " | seeds " + joined(s.seeds) +
         " | first " + s.seed + " | " + s.steps + " steps | cfg " + s.cfg + " | " + s.sampler +
         " " + s.scheduler + " | " + joined(s.positive) + " | " + joined(s.negative);
}

struct Case {
  const char* name;
  std::string graph;
  const char* expected;
};

// Graphs that this reader and the Python one read alike.
const std::vector<Case> kAgreeing = {
    {"two_adapters", kTwoAdapters,
     "paper-lantern.safetensors | ink-wash.safetensors@0.8/0.7 + sub/soft-rim.safetensors@0/1.0 | "
     "seeds 1700000997 + 42 | first 1700000997 | 30 steps | cfg 5.5 | euler karras | "
     "a lighthouse, dusk, calm sea | fog"},
    // The largest 64-bit seed, through a link; a double would round it.
    {"linked_seed", R"({"1": {"class_type": "PrimitiveInt", "inputs": {"value": 18446744073709551615}},
      "2": {"class_type": "KSampler", "inputs": {"seed": ["1", 0], "steps": 12, "cfg": 7}}})",
     " |  | seeds  | first 18446744073709551615 | 12 steps | cfg 7 |   |  | "},
    {"written_seed", R"({"10": {"class_type": "KSampler", "inputs": {"seed": 9007199254740993}},
      "9": {"class_type": "RandomNoise", "inputs": {"noise_seed": 18446744073709551615}},
      "57:3": {"class_type": "KSamplerAdvanced", "inputs": {"noise_seed": 5, "seed": true}},
      "11": {"class_type": "KSampler", "inputs": {"seed": 7.0}}})",
     " |  | seeds 18446744073709551615 + 9007199254740993 + 5 | first 18446744073709551615 |  steps"
     " | cfg  |   |  | "},
    {"unet_and_model_only", R"({"1": {"class_type": "UNETLoader", "inputs": {"unet_name": "tide.safetensors"}},
      "2": {"class_type": "LoraLoaderModelOnly", "inputs": {"lora_name": "grain.safetensors", "strength_model": 1.0}},
      "3": {"class_type": "CLIPTextEncode", "inputs": {"text": "one"}},
      "4": {"class_type": "CLIPTextEncodeSDXL", "inputs": {"text_g": "two\n\u00e9", "text_l": "three"}},
      "5": {"class_type": "ConditioningConcat", "inputs": {"conditioning_to": ["3", 0], "conditioning_from": ["4", 0]}},
      "6": {"class_type": "FluxGuidance", "inputs": {"conditioning": ["5", 0], "guidance": 3.5}},
      "7": {"class_type": "KSampler", "inputs": {"seed": 7, "positive": ["6", 0], "negative": ["99", 0]}},
      "8": "not a node"})",
     "tide.safetensors | grain.safetensors@1.0 | seeds 7 | first 7 |  steps | cfg  |   | "
     "one two\n\u00e9 | "},
    {"cycles", R"({"1": {"class_type": "StringConcatenate", "inputs": {"string_a": ["1", 0], "string_b": ["1", 0]}},
      "2": {"class_type": "CLIPTextEncode", "inputs": {"text": ["1", 0]}},
      "3": {"class_type": "Primitive", "inputs": {"value": ["4", 0]}},
      "4": {"class_type": "Primitive", "inputs": {"value": ["3", 0]}},
      "5": {"class_type": "Reroute", "inputs": {"conditioning": ["5", 0]}},
      "6": {"class_type": "KSampler", "inputs": {"seed": ["3", 0], "steps": ["3", 0], "positive": ["2", 0], "negative": ["5", 0]}}})",
     " |  | seeds  | first  |  steps | cfg  |   |  | "},
};

void test_agreeing_graphs() {
  for (const Case& c : kAgreeing) {
    const Summary s = png_graph::read(comfy_png(c.graph));
    CHECK(s.state == State::Graph && !s.cut);
    CHECK_TEXT(line(s), std::string(c.expected));
  }
}

// Where the Python reader gives the positive text twice, and prints a link as the strength.
void test_better_than_python() {
  const Summary s = png_graph::read(comfy_png(R"({
    "1": {"class_type": "CLIPTextEncode", "inputs": {"text": "harbour"}},
    "2": {"class_type": "CLIPTextEncode", "inputs": {"text": "rain"}},
    "3": {"class_type": "ControlNetApplyAdvanced", "inputs": {"positive": ["1", 0], "negative": ["2", 0]}},
    "4": {"class_type": "ControlNetApplyAdvanced", "inputs": {"positive": ["3", 0], "negative": ["3", 1]}},
    "5": {"class_type": "PrimitiveFloat", "inputs": {"value": 0.35}},
    "6": {"class_type": "LoraLoaderModelOnly", "inputs": {"lora_name": "grain.safetensors", "strength_model": ["5", 0]}},
    "7": {"class_type": "KSampler", "inputs": {"positive": ["4", 0], "negative": ["4", 1]}}})"));
  CHECK_TEXT(joined(s.positive), std::string("harbour"));
  CHECK_TEXT(joined(s.negative), std::string("rain"));
  CHECK(s.adapters.size() == 1 && s.adapters[0].model == "0.35");
}

State state_of(const std::string& bytes) { return png_graph::read(bytes).state; }

void test_no_graph() {
  CHECK(state_of(png()) == State::None);
  CHECK(state_of(png(text_chunk("Software", "a paint program"))) == State::None);
  CHECK(state_of(png(text_chunk("prompts", "{}"))) == State::None);
  CHECK(state_of("") == State::NotPng);
  CHECK(state_of("\xff\xd8\xff\xe0 a jpeg") == State::NotPng);
  for (const char* text : {"", "{not json", "a lighthouse, dusk", "[1, 2]", "\"text\"", "{}", "null",
                           R"({"prompt": "a lighthouse"})", R"({"1": {"class_type": "KSampler"}} x)",
                           R"({"1": {"class_type": "KSampler", "n": 01}})"})
    CHECK(state_of(comfy_png(text)) == State::NotGraph);
}

void test_chunk_kinds() {
  using namespace std::string_literals;
  const std::string graph = R"({"1": {"class_type": "UNETLoader", "inputs": {"unet_name": "caf)";
  const auto international = [&](const std::string& flags) {
    return png(png_fixture::chunk("iTXt", "prompt\0"s + flags + "en\0\0"s + graph + "\xc3\xa9\"}}}"));
  };
  CHECK_TEXT(joined(png_graph::read(international("\0\0"s)).checkpoints), std::string("caf\u00e9"));
  CHECK(state_of(international("\x01\0"s)) == State::Compressed);
  CHECK(state_of(png(png_fixture::chunk("zTXt", "prompt\0\0x"s))) == State::Compressed);
  CHECK(state_of(png(png_fixture::chunk("iTXt", "prompt\0\0\0en"s))) == State::Damaged);
  // A tEXt chunk is Latin-1.
  CHECK_TEXT(joined(png_graph::read(comfy_png(graph + "\xe9\"}}}")).checkpoints), std::string("caf\u00e9"));
  // The last prompt chunk wins, and one after the pixels does not count.
  CHECK(state_of(png(text_chunk("prompt", "{") + text_chunk("prompt", kTwoAdapters))) == State::Graph);
  std::string late = png();
  late.insert(late.size() - 12, text_chunk("prompt", kTwoAdapters));  // before IEND
  CHECK(state_of(late) == State::None);
}

// Cut anywhere, or with any byte changed, a file gives an answer and never a wrong graph.
void test_damaged_bytes() {
  const std::string whole = comfy_png(kTwoAdapters);
  const std::string expected = line(png_graph::read(whole));
  const std::size_t pixels = whole.find("IDAT");
  for (std::size_t size = 8; size < pixels; ++size)
    CHECK(state_of(whole.substr(0, size)) == State::Damaged);
  for (std::size_t i = 0; i < whole.size(); ++i) {
    std::string bad = whole;
    bad[i] = static_cast<char>(bad[i] ^ 0x81);
    const Summary s = png_graph::read(bad);
    CHECK(s.state != State::Graph || line(s) == expected);
  }
  std::string longer = png(text_chunk("prompt", "{}"));
  longer.replace(8 + 25, 4, "\xff\xff\xff\xff");
  CHECK(state_of(longer) == State::Damaged);
}

void test_limits() {
  const auto start = std::chrono::steady_clock::now();
  CHECK(state_of(comfy_png(std::string(png_graph::kMaxChunk + 1, ' '))) == State::TooLarge);
  CHECK(state_of(comfy_png(std::string(2'000'000, '['))) == State::NotGraph);
  std::string zeros = R"({"1": {"class_type": "KSampler", "inputs": [0)";
  for (std::size_t i = 0; i < png_graph::kMaxValues; ++i) zeros += ",0";
  CHECK(state_of(comfy_png(zeros + "]}}")) == State::TooLarge);

  // Twenty joins of the previous join: a million copies of the text if nothing stops it.
  std::string doubling = R"({"0": {"class_type": "PrimitiveString", "inputs": {"value": ")" +
                         std::string(50'000, 'x') + "\"}}";
  for (int i = 1; i < 18; ++i) {
    const std::string from = "[\"" + std::to_string(i - 1) + "\", 0]";
    doubling += ", \"" + std::to_string(i) + R"(": {"class_type": "StringConcatenate", "inputs": {"string_a": )" +
                from + R"(, "string_b": )" + from + "}}";
  }
  doubling += R"(, "18": {"class_type": "CLIPTextEncode", "inputs": {"text": ["17", 0]}},
                 "19": {"class_type": "KSampler", "inputs": {"positive": ["18", 0]}}})";
  const Summary doubled = png_graph::read(comfy_png(doubling));
  CHECK(doubled.cut && doubled.positive.size() == 1);
  CHECK(doubled.positive.front().size() == png_graph::kMaxPrompt);

  // Every node of a circle asked for its seed.
  std::string circle = "{";
  for (int i = 0; i < 20'000; ++i)
    circle += (i ? ", \"" : "\"") + std::to_string(i) + R"(": {"class_type": "Primitive", "inputs": {"seed": [")" +
              std::to_string((i + 1) % 20'000) + "\", 0]}}";
  const Summary round = png_graph::read(comfy_png(circle + "}"));
  CHECK(round.state == State::Graph && round.cut && round.seed.empty());

  // Thousands of samplers, each with a long prompt of its own. And many short ones, which need
  // little memory but are each compared with those before.
  const auto samplers = [](int count, const std::string& shared) {
    std::string graph = R"({"0": {"class_type": "PrimitiveString", "inputs": {"value": ")" + shared + "\"}}";
    for (int i = 0; i < count; ++i) {
      const std::string id = std::to_string(i);
      graph += R"(, "j)" + id + R"(": {"class_type": "StringConcatenate", "inputs": {"string_a": ["0", 0], "string_b": ")" +
               id + R"("}}, "t)" + id + R"(": {"class_type": "CLIPTextEncode", "inputs": {"text": ["j)" + id +
               R"(", 0]}}, "k)" + id + R"(": {"class_type": "KSampler", "inputs": {"seed": )" + id +
               R"(, "positive": ["t)" + id + "\", 0]}}";
    }
    return graph + "}";
  };
  for (const std::string& shared : {std::string(60'000, 'x'), std::string("x")}) {
    const auto began = std::chrono::steady_clock::now();
    const Summary many = png_graph::read(comfy_png(samplers(9'000, shared)));
    CHECK(many.state == State::Graph && many.cut && !many.positive.empty());
    std::size_t kept = 0;
    for (const auto& text : many.positive) kept += text.size();
    CHECK(kept <= png_graph::kMaxKept && many.positive.size() <= png_graph::kMaxListed);
    CHECK(many.seeds.size() == png_graph::kMaxListed);
    CHECK(std::chrono::steady_clock::now() - began < std::chrono::seconds(5));
  }
  const Summary few = png_graph::read(comfy_png(samplers(40, "demo ")));
  CHECK(!few.cut && few.positive.size() == 40 && few.seeds.size() == 40);
  std::string loaders = "{";
  for (int i = 0; i < 30'000; ++i)
    loaders += (i ? ", \"" : "\"") + std::to_string(i) + R"(": {"class_type": "LoraLoader", "inputs": {"lora_name": ")" +
               std::to_string(i) + "\"}}";
  const Summary loaded = png_graph::read(comfy_png(loaders + "}"));
  CHECK(loaded.cut && loaded.adapters.size() == png_graph::kMaxListed);

  // A letter of two bytes is not split at the limit.
  const Summary accents = png_graph::read(comfy_png(
      R"({"1": {"class_type": "CLIPTextEncode", "inputs": {"text": "x)" + std::string(70'000, '\xe9') +
      R"("}}, "2": {"class_type": "KSampler", "inputs": {"positive": ["1", 0]}}})"));
  CHECK(accents.cut && accents.positive.front().size() == png_graph::kMaxPrompt - 1);
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(20));
}

std::string node(const std::string& id, const std::string& type, const std::string& inputs) {
  return "\"" + id + R"(": {"class_type": ")" + type + R"(", "inputs": {)" + inputs + "}}";
}

// Megabytes of text that thousands of nodes link to: read once, not once for each of them.
void test_shared_long_text() {
  const std::string big(2'000'000, '\xe9'), bigger(6'000'000, '\xe9');
  const auto quick = [](const std::string& graph) {
    const auto began = std::chrono::steady_clock::now();
    const Summary s = png_graph::read(comfy_png("{" + graph + "}"));
    CHECK(s.state == State::Graph);
    CHECK(std::chrono::steady_clock::now() - began < std::chrono::seconds(5));
    return s;
  };
  std::string adapters = node("0", "PrimitiveString", "\"value\": \"" + bigger + "\"");
  std::string seeds = node(big + "a", "Primitive", R"("value": "x")") + ", " + node(big + "b", "Primitive", R"("value": 1)") +
                      ", " + node("0", "Primitive", "\"value\": [\"" + big + "a\", 0]");
  std::string types = node("0", bigger, R"("conditioning": 1)");
  for (int i = 1; i < 12'000; ++i) {
    const std::string id = std::to_string(i);
    adapters += ", " + node(id, "LoraLoader", R"("lora_name": ["0", 0], "strength_model": ["0", 0], "strength_clip": ["0", 0])");
    seeds += ", " + node(id, "KSampler", R"("seed": ["0", 0], "noise_seed": ["0", 0])");
    types += ", " + node(id, "KSampler", R"("positive": ["0", 0], "negative": ["0", 0])");
  }
  CHECK(quick(adapters).cut);
  CHECK(quick(seeds).cut);
  CHECK(!quick(types).cut);
}

// Whatever a limit leaves out, the reader is told that something is missing.
void test_cut_is_said() {
  const auto chain = [](int joins) {
    std::string graph = node("n" + std::to_string(joins), "CLIPTextEncode", R"("text": "innermost")") + ", " +
                        node("s", "KSampler", R"("positive": ["n0", 0])");
    for (int i = 0; i < joins; ++i)
      graph += ", " + node("n" + std::to_string(i), "ConditioningConcat",
                           "\"conditioning_to\": [\"n" + std::to_string(i + 1) + "\", 0]");
    return png_graph::read(comfy_png("{" + graph + "}"));
  };
  CHECK(!chain(20).cut && chain(20).positive == std::vector<std::string>{"innermost"});
  CHECK(chain(21).cut && chain(21).positive.empty());

  const auto sampler = [](std::size_t length) {
    return png_graph::read(comfy_png(
        "{" + node("1", "KSampler", R"("steps": 20, "sampler_name": ")" + std::string(length, 'e') + "\"") + "}"));
  };
  CHECK(!sampler(64).cut && sampler(64).sampler.size() == 64);
  CHECK(sampler(65).cut && sampler(65).sampler.empty());
  const auto checkpoint = [](std::size_t length) {
    return png_graph::read(comfy_png(
        "{" + node("1", "CheckpointLoaderSimple", R"("ckpt_name": ")" + std::string(length, 'c') + "\"") + "}"));
  };
  CHECK(!checkpoint(4096).cut && checkpoint(4096).checkpoints.size() == 1);
  CHECK(checkpoint(4097).cut && checkpoint(4097).checkpoints.empty());
  // A prompt that leads back to itself is followed once, and nothing of it is missing.
  const Summary circle = png_graph::read(comfy_png(
      "{" + node("1", "ConditioningConcat", R"("conditioning_to": ["1", 0], "conditioning_from": ["2", 0])") + ", " +
      node("2", "CLIPTextEncode", R"("text": "harbour")") + ", " + node("3", "KSampler", R"("positive": ["1", 0])") + "}"));
  CHECK(!circle.cut && circle.positive == std::vector<std::string>{"harbour"});
}

// The node blanks the prompt that goes in, so it is not what the sampler was told to avoid.
void test_zeroed_prompt() {
  const Summary zeroed = png_graph::read(comfy_png(
      R"({"1": {"class_type": "CLIPTextEncode", "inputs": {"text": "harbour"}},
          "2": {"class_type": "ConditioningZeroOut", "inputs": {"conditioning": ["1", 0]}},
          "3": {"class_type": "KSampler", "inputs": {"positive": ["1", 0], "negative": ["2", 0]}}})"));
  CHECK(zeroed.positive == std::vector<std::string>{"harbour"} && zeroed.negative.empty() && !zeroed.cut);
}

int write_files(const std::string& folder) {
  for (const Case& c : kAgreeing) {
    const std::string bytes = comfy_png(c.graph);
    std::ofstream(folder + "/" + c.name + ".png", std::ios::binary) << bytes;
    std::ofstream(folder + "/" + c.name + ".txt", std::ios::binary) << line(png_graph::read(bytes));
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 3 && std::string(argv[1]) == "--write") return write_files(argv[2]);
  test_agreeing_graphs();
  test_better_than_python();
  test_no_graph();
  test_chunk_kinds();
  test_damaged_bytes();
  test_limits();
  test_zeroed_prompt();
  test_shared_long_text();
  test_cut_is_said();
  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "png_graph_core_test: all checks passed\n";
  return 0;
}
