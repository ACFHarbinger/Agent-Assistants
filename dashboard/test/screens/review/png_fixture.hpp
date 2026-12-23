#pragma once

// Synthetic PNGs with text chunks, for the tests of ui/data/png_graph.hpp. Qt-free; the
// pixels are one black dot that any decoder accepts.

#include <string>
#include <string_view>

#include "ui/data/png_graph.hpp"

namespace png_fixture {

inline std::string big_endian(std::size_t value) {
  std::string out;
  for (int shift = 24; shift >= 0; shift -= 8) out += static_cast<char>((value >> shift) & 0xFF);
  return out;
}

inline std::string chunk(const std::string& type, const std::string& data) {
  const std::string body = type + data;
  return big_endian(data.size()) + body +
         big_endian(rp::dashboard::png_graph::detail::crc32(body));
}

inline std::string text_chunk(const std::string& keyword, const std::string& text) {
  return chunk("tEXt", keyword + '\0' + text);
}

inline std::string png(const std::string& chunks = {}) {
  using namespace std::string_literals;
  return "\x89PNG\r\n\x1a\n"s + chunk("IHDR", "\0\0\0\x01\0\0\0\x01\x08\0\0\0\0"s) + chunks +
         chunk("IDAT", "\x78\x01\x01\x02\0\xfd\xff\0\0\0\x02\0\x01"s) + chunk("IEND", "");
}

// A PNG as ComfyUI saves it: the API graph, then the editor's workflow.
inline std::string comfy_png(const std::string& graph) {
  return png(text_chunk("prompt", graph) + text_chunk("workflow", R"({"nodes": [], "links": []})"));
}

// Checkpoint, two chained adapters, prompts through text nodes, one sampler, one noise node.
inline const std::string kTwoAdapters = R"({
"3": {"class_type": "CheckpointLoaderSimple", "inputs": {"ckpt_name": "paper-lantern.safetensors"}},
"4": {"class_type": "LoraLoader", "inputs": {"lora_name": "ink-wash.safetensors",
      "strength_model": 0.8, "strength_clip": 0.7, "model": ["3", 0], "clip": ["3", 1]}},
"5": {"class_type": "LoraLoader", "inputs": {"lora_name": "sub/soft-rim.safetensors",
      "strength_model": 0, "strength_clip": 1.0, "model": ["4", 0], "clip": ["4", 1]}},
"6": {"class_type": "PrimitiveStringMultiline", "inputs": {"value": "a lighthouse, dusk"}},
"7": {"class_type": "StringConcatenate",
      "inputs": {"string_a": ["6", 0], "string_b": "calm sea", "delimiter": ", "}},
"8": {"class_type": "CLIPTextEncode", "inputs": {"text": ["7", 0], "clip": ["5", 1]}},
"9": {"class_type": "CLIPTextEncode", "inputs": {"text": "fog", "clip": ["5", 1]}},
"11": {"class_type": "PrimitiveInt", "inputs": {"value": 30}},
"12": {"class_type": "KSampler", "inputs": {"seed": 1700000997, "steps": ["11", 0], "cfg": 5.5,
       "sampler_name": "euler", "scheduler": "karras", "denoise": 1.0, "model": ["5", 0],
       "positive": ["8", 0], "negative": ["9", 0]}, "is_changed": [NaN]},
"20": {"class_type": "RandomNoise", "inputs": {"noise_seed": 42}}})";

}  // namespace png_fixture
