#include "xenithium/arch/common/head_cands.hpp"

#include <algorithm>
#include <stdexcept>

#include "xenithium/kernels/head/head.hpp"
#include "xenithium/kernels/pack.hpp"

namespace xenithium::arch {

namespace k = kernels;

namespace {

// One card's candidate buffers: the select kernel's scratch, the tile ids and their 16 values per row.
struct CandBytes {
  size_t scratch = 0, tiles = 0, vals = 0, masks = 0;
};

CandBytes cand_bytes(int vocab_per_card, int max_rows) {
  // tiles per row and card: kHeadTilesMax per part (a row past 8,192 tiles - TP1's whole vocabulary - selects per part)
  const size_t T = static_cast<size_t>(k::kHeadTilesMax * k::head_select_parts(vocab_per_card)), R = static_cast<size_t>(max_rows);
  return {.scratch = k::head_select_scratch_bytes(vocab_per_card), .tiles = R * T * 4, .vals = R * T * 16 * 4,
          .masks = R * static_cast<size_t>(vocab_per_card / 16) * 2};
}

}  // namespace

size_t HeadCands::card_bytes(int vocab_per_card, int max_rows) {
  const CandBytes b = cand_bytes(vocab_per_card, max_rows);
  return b.scratch + b.tiles + b.vals + b.masks;
}

HeadCands::HeadCands(Fabric &fab, int vocab_per_card, int max_rows) : fab_(fab), vpc_(vocab_per_card), rows_(max_rows) {
  const size_t C = fab_.size();
  const CandBytes b = cand_bytes(vpc_, rows_);
  for (size_t c = 0; c < C; ++c) {
    scratch_.push_back(fab_.alloc(c, b.scratch));
    tiles_.push_back(static_cast<int32_t *>(fab_.alloc(c, b.tiles)));
    vals_.push_back(static_cast<float *>(fab_.alloc(c, b.vals)));
    masks_.push_back(static_cast<uint16_t *>(fab_.alloc(c, b.masks)));
  }
  host_tiles_ = static_cast<int32_t *>(fab_.alloc_host(C * b.tiles));
  host_vals_ = static_cast<float *>(fab_.alloc_host(C * b.vals));
  host_masks_ = static_cast<uint16_t *>(fab_.alloc_host(C * b.masks));
}

HeadCands::~HeadCands() {
  for (void *p : scratch_) fab_.release(p);
  for (void *p : tiles_) fab_.release(p);
  for (void *p : vals_) fab_.release(p);
  for (void *p : masks_) fab_.release(p);
  if (host_masks_) fab_.release(host_masks_);
  if (host_tiles_) fab_.release(host_tiles_);
  if (host_vals_) fab_.release(host_vals_);
}

int HeadCands::max_tiles() { return k::kHeadTilesMax; }

int HeadCands::run(const std::vector<const float *> &logits, int rows, int T, std::vector<int32_t> &ids, std::vector<float> &vals,
                   const uint64_t *const *masks, int64_t vocab) {
  const size_t C = fab_.size();
  if (logits.size() != C || rows < 1 || rows > rows_ || T < 1 || T > k::kHeadTilesMax) throw std::invalid_argument("HeadCands::run: shape");
  const int PT = k::head_select_parts(vpc_) * T;  // tiles per row and card
  const size_t TM = static_cast<size_t>(k::kHeadTilesMax * k::head_select_parts(vpc_)), R = static_cast<size_t>(rows_);
  std::vector<sycl::event> ev(C);
  const int NTc = vpc_ / 16;  // tiles per card (all parts)
  bool masked = false;
  for (int r = 0; masks && r < rows; ++r) masked |= masks[r] != nullptr;
  if (masked) {  // each tile's 16 bits: tile t of card c = tokens c vpc + 16 t .. + 15, 16-aligned in the 64-bit words
    const int64_t W = (vocab + 63) / 64;
    for (size_t c = 0; c < C; ++c)
      for (int r = 0; r < rows; ++r) {
        uint16_t *dst = host_masks_ + (c * R + static_cast<size_t>(r)) * NTc;
        const uint64_t *m = masks[r];
        if (!m) {
          std::fill(dst, dst + NTc, uint16_t{0xffff});
          continue;
        }
        for (int t = 0; t < NTc; ++t) {
          const int64_t tok = static_cast<int64_t>(c) * vpc_ + static_cast<int64_t>(t) * 16, w = tok >> 6;
          dst[t] = w < W ? static_cast<uint16_t>(m[w] >> (tok & 63)) : uint16_t{0};
        }
      }
  }
  for (size_t c = 0; c < C; ++c) {
    sycl::queue &q = fab_.compute(c);
    if (masked) {
      q.memcpy(masks_[c], host_masks_ + c * R * NTc, static_cast<size_t>(rows) * NTc * 2);
      k::head_cand_tiles(q, logits[c], vpc_, rows, vpc_, T, scratch_[c], tiles_[c], vals_[c], nullptr, masks_[c], NTc);
    } else {
      k::head_cand_tiles(q, logits[c], vpc_, rows, vpc_, T, scratch_[c], tiles_[c], vals_[c]);
    }
    q.memcpy(host_tiles_ + c * R * TM, tiles_[c], static_cast<size_t>(rows) * PT * 4);
    ev[c] = q.memcpy(host_vals_ + c * R * TM * 16, vals_[c], static_cast<size_t>(rows) * PT * 16 * 4);
  }
  const int n = static_cast<int>(C) * PT * 16;
  ids.resize(static_cast<size_t>(rows) * n);
  vals.resize(ids.size());
  for (size_t c = 0; c < C; ++c) {
    ev[c].wait();
    const int32_t *ht = host_tiles_ + c * R * TM;
    const float *hv = host_vals_ + c * R * TM * 16;
    for (int r = 0; r < rows; ++r) {
      const size_t o = static_cast<size_t>(r) * n + c * static_cast<size_t>(PT) * 16;
      k::bf16_round_floats(hv + static_cast<size_t>(r) * PT * 16, vals.data() + o, static_cast<size_t>(PT) * 16);
      for (int i = 0; i < PT; ++i) {
        const int32_t base = static_cast<int32_t>(c) * vpc_ + ht[static_cast<size_t>(r) * PT + i] * 16;
        for (int j = 0; j < 16; ++j) ids[o + static_cast<size_t>(i) * 16 + j] = base + j;
      }
    }
  }
  return n;
}

}  // namespace xenithium::arch
