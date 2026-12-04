#include "check.h"
#include "kernels/linear/linear.h"
#include "test_gpu_utils.h"

#include <array>
#include <cstdint>
#include <vector>

int main() {
  return check::run("kernels_linear_comfy_nvfp4", [] {
    int devices = 0;
    if (cudaGetDeviceCount(&devices) != cudaSuccess || devices == 0) throw check::Skip{"no CUDA device"};

    constexpr int rows = 256, cols = 128, blocks = cols / 16;
    constexpr std::array<std::uint8_t, 7> scale_code = {0x00, 0x01, 0x20, 0x38, 0x40, 0x68, 0x7e};
    constexpr std::array<float, 7> scale_value = {0.0f, 1.0f / 512, 0.125f, 1.0f, 2.0f, 64.0f, 448.0f};
    constexpr std::array<float, 16> fp4 = {0, 0.5f, 1, 1.5f, 2, 3, 4, 6, 0, -0.5f, -1, -1.5f, -2, -3, -4, -6};
    constexpr float global = 0.125f;
    const auto scale_id = [&](int row, int block) { return (row * 7 + row / 19 + block * 3) % scale_code.size(); };
    std::vector<std::uint8_t> scales;
    for (int tile_row = 0; tile_row < rows; tile_row += 128)
      for (int tile_block = 0; tile_block < blocks; tile_block += 4)
        for (int lane = 0; lane < 32; ++lane)
          for (int row_group = 0; row_group < 4; ++row_group)
            for (int block = 0; block < 4; ++block)
              scales.push_back(scale_code[scale_id(tile_row + row_group * 32 + lane, tile_block + block)]);

    std::vector<std::uint8_t> codes(rows * cols / 2);
    for (std::size_t i = 0; i < codes.size(); ++i)
      codes[i] = static_cast<std::uint8_t>(((i % 16) << 4) | (15 - i % 16));

    using test_gpu::DeviceBuf;
    DeviceBuf<std::uint8_t> d_codes(codes), d_scales(scales);
    DeviceBuf<float> d_global(std::vector<float>{global});
    DeviceBuf<__nv_bfloat16> out(rows * cols);
    const h3::linear::Weight w{.codes = d_codes.ptr, .scale = d_global.ptr, .rows = rows, .cols = cols,
                               .block_scale = d_scales.ptr};
    h3::linear::nvfp4::dequantize_comfy_weight(w, out.ptr, 0);
    const auto dequantized = out.download();
    for (int row = 0; row < rows; ++row) {
      for (int col = 0; col < cols; ++col) {
        const std::size_t i = std::size_t(row) * cols + col;
        const int code = col % 2 == 0 ? codes[i / 2] >> 4 : codes[i / 2] & 15;
        const float want = fp4[code] * scale_value[scale_id(row, col / 16)] * global;
        check::require(float(dequantized[i]) == float(__float2bfloat16_rn(want)), "ComfyUI NVFP4 element mismatch");
      }
    }
  });
}
