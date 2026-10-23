#include "sources/sim_can_source.h"

#include <cmath>
#include <cstring>

namespace hermes {
namespace {

// Writes the low `length` bits of `raw` at DBC bit `start_bit`, walking the bits the same way as
// translator.cpp's read_raw (Intel: up from the LSB; Motorola: down from the MSB, byte by byte).
void write_raw(uint8_t* data, unsigned start_bit, unsigned length, bool big_endian, uint64_t raw) {
  unsigned pos = start_bit;
  for (unsigned i = 0; i < length; ++i) {
    unsigned p = big_endian ? pos : start_bit + i;
    unsigned bit_index = big_endian ? length - 1 - i : i;  // Motorola visits the MSB first
    if (p / 8 < 8) {
      uint8_t mask = static_cast<uint8_t>(1u << (p % 8));
      data[p / 8] = ((raw >> bit_index) & 1) ? (data[p / 8] | mask) : (data[p / 8] & ~mask);
    }
    if (big_endian) pos = (pos % 8 == 0) ? (pos / 8 + 1) * 8 + 7 : pos - 1;
  }
}

}  // namespace

void encode_signal(uint8_t* data, const registry::CanSignal& s, double value) {
  if (s.has_mux) write_raw(data, s.mux_start_bit, s.mux_length, s.big_endian, s.mux_value);
  double raw = std::round((value - s.offset) / s.scale);
  double lo = s.is_signed ? -std::ldexp(1.0, s.length - 1) : 0.0;
  double hi = s.is_signed ? std::ldexp(1.0, s.length - 1) - 1 : std::ldexp(1.0, s.length) - 1;
  raw = raw < lo ? lo : (raw > hi ? hi : raw);
  uint64_t bits = s.is_signed ? static_cast<uint64_t>(static_cast<int64_t>(raw)) : static_cast<uint64_t>(raw);
  write_raw(data, s.start_bit, s.length, s.big_endian, bits);
}

SimCanSource::SimCanSource(const registry::CanSignal* signals, size_t num_signals, const registry::Channel* channels,
                           size_t num_channels)
    : signals_(signals), num_signals_(num_signals), channels_(channels), num_channels_(num_channels) {
  // One simulated frame per distinct (id, extended, bus, mux value), at its fastest channel's rate.
  for (size_t i = 0; i < num_signals_; ++i) {
    const registry::CanSignal& s = signals_[i];
    const registry::Channel* ch = channel(s.channel_id);
    uint32_t period = (ch && ch->rate_hz > 0) ? static_cast<uint32_t>(1000.0f / ch->rate_hz) : 100;
    if (period == 0) period = 1;
    size_t f = 0;
    while (f < num_frames_ && !(frames_[f].id == s.frame_id && frames_[f].extended == s.extended &&
                                frames_[f].bus == s.bus && frames_[f].has_mux == s.has_mux &&
                                (!s.has_mux || frames_[f].mux_value == s.mux_value))) {
      ++f;
    }
    if (f == num_frames_) {
      if (num_frames_ == kMaxFrames) continue;
      frames_[num_frames_++] = {s.frame_id, s.extended, s.bus, s.has_mux, s.mux_value, period, 0};
    } else if (period < frames_[f].period_ms) {
      frames_[f].period_ms = period;
    }
  }
}

const registry::Channel* SimCanSource::channel(uint16_t id) const {
  for (size_t i = 0; i < num_channels_; ++i) {
    if (channels_[i].id == id) return &channels_[i];
  }
  return nullptr;
}

// Each channel follows a sine wave between 20% and 80% of its range, period 10 s, phase by channel
// id (like fake_car's default wave), so values move but are never clamped.
void SimCanSource::fill(const Frame& frame, uint32_t now_ms, CanFrame& out) const {
  out = CanFrame{now_ms, frame.id, frame.extended, frame.bus, 8, {}};
  for (size_t i = 0; i < num_signals_; ++i) {
    const registry::CanSignal& s = signals_[i];
    if (s.frame_id != frame.id || s.extended != frame.extended || s.bus != frame.bus || s.has_mux != frame.has_mux ||
        (s.has_mux && s.mux_value != frame.mux_value)) {
      continue;
    }
    const registry::Channel* ch = channel(s.channel_id);
    if (ch == nullptr) continue;
    double lo = ch->min, hi = ch->max;
    double mid = lo + 0.5 * (hi - lo), amp = 0.3 * (hi - lo);
    double t = now_ms / 1000.0;
    encode_signal(out.data, s, mid + amp * std::sin(2 * M_PI * t / 10.0 + 0.7 * ch->id));
  }
}

size_t SimCanSource::poll(uint32_t now_ms, CanFrame* out, size_t max) {
  if (!started_) {  // first call: every frame is due now
    for (size_t f = 0; f < num_frames_; ++f) frames_[f].next_ms = now_ms;
    started_ = true;
  }
  size_t n = 0;
  for (size_t f = 0; f < num_frames_ && n < max; ++f) {
    Frame& frame = frames_[f];
    if (static_cast<int32_t>(now_ms - frame.next_ms) < 0) continue;  // not due yet (wrap-safe)
    fill(frame, now_ms, out[n++]);
    frame.next_ms += frame.period_ms;
    if (static_cast<int32_t>(now_ms - frame.next_ms) >= 0) frame.next_ms = now_ms + frame.period_ms;  // fell behind
  }
  return n;
}

}  // namespace hermes
