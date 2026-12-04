#include "../text_encoder_test.h"
#include "models/qwen3vl/qwen3vl.h"

#include <algorithm>
#include <cmath>
#include <vector>

int main() {
  return check::run("text_encoder_nvfp4", [] {
    using namespace h3::text_encoder;
    const auto checkpoint = check::model("text_encoders/qwen3vl_32b_minimax_h3_nvfp4_awq.safetensors");
    int devices = 0;
    if (cudaGetDeviceCount(&devices) != cudaSuccess || devices == 0) throw check::Skip{"no CUDA device"};
    auto encoder = open(checkpoint, te_test::repo("native/assets/qwen2-tokenizer"), WeightPrecision::nvfp4);
    const std::vector<std::uint8_t> pixels(64 * 64 * 3, 127);
    const Picture sheet{pixels.data(), 64, 64, {}};
    const Clip clip{.prompt = "A gray square.", .has_soundtrack = false};
    const Batch batch = encode(*encoder, sheet, std::span(&clip, 1), std::nullopt, 0);
    check::require(batch.prompts.size() == 1 && batch.prefix.rows > 0, "expected one prompt and a cached prefix");
    const Prompt& prompt = batch.prompts.front();
    check::require(!prompt.tags.empty() && prompt.states.size() == prompt.tags.size() * hidden,
                   "inconsistent NVFP4 encoder output");
    check::require(std::all_of(prompt.states.begin(), prompt.states.end(),
                              [](const auto v) { return std::isfinite(float(v)); }),
                   "non-finite NVFP4 encoder output");
    check::require(std::any_of(prompt.states.begin(), prompt.states.end(), [](const auto v) { return float(v) != 0.0f; }),
                   "NVFP4 encoder returned all zeros");
  });
}
