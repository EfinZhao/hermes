#include "translator.h"

#include "packet.h"

namespace hermes {
namespace {

// Reads `length` bits starting at DBC bit `start_bit` (bit number = byte * 8 + bit). Intel
// (little-endian) signals start at their least significant bit and count up; Motorola (big-endian)
// signals start at their most significant bit and walk down each byte, then on to the next byte's
// top bit. Same walk as msgcodec.bit_positions. False if a bit lies past the frame's `len` bytes.
bool read_raw(const uint8_t* data, size_t len, unsigned start_bit, unsigned length, bool big_endian, uint64_t& raw) {
  if (length == 0 || length > 64) return false;
  raw = 0;
  unsigned pos = start_bit;
  for (unsigned i = 0; i < length; ++i) {
    unsigned p = big_endian ? pos : start_bit + i;
    if (p / 8 >= len) return false;
    uint64_t bit = (data[p / 8] >> (p % 8)) & 1;
    if (big_endian) {
      raw = (raw << 1) | bit;
      pos = (pos % 8 == 0) ? (pos / 8 + 1) * 8 + 7 : pos - 1;
    } else {
      raw |= bit << i;
    }
  }
  return true;
}

}  // namespace

Extract extract_signal(const uint8_t* data, size_t len, const registry::CanSignal& s, double& value) {
  uint64_t raw;
  if (s.has_mux) {
    if (!read_raw(data, len, s.mux_start_bit, s.mux_length, s.big_endian, raw)) return Extract::kTooShort;
    if (raw != s.mux_value) return Extract::kMuxMismatch;
  }
  if (!read_raw(data, len, s.start_bit, s.length, s.big_endian, raw)) return Extract::kTooShort;

  // Two's complement: if the top bit of the field is set, fill every bit above the field with ones.
  // (Built as uint64_t, so a 63- or 64-bit field never overflows a signed shift.)
  if (s.is_signed && s.length < 64 && (raw >> (s.length - 1)) & 1) raw |= ~((uint64_t{1} << s.length) - 1);
  double r = s.is_signed ? static_cast<double>(static_cast<int64_t>(raw)) : static_cast<double>(raw);
  // Multiply, round, then add, as Python does. The build turns off -ffp-contract so the compiler
  // can't fuse these into one fma instruction, which rounds once and can change the last bit.
  value = r * s.scale + s.offset;
  return Extract::kOk;
}

uint8_t apply_quality(double value, float min, float max, float& out) {
  if (value != value) {  // NaN
    out = static_cast<float>(value);
    return packet::kQualityInvalid;
  }
  if (value < min) {
    out = min;
    return packet::kQualityClamped;
  }
  if (value > max) {
    out = max;
    return packet::kQualityClamped;
  }
  out = static_cast<float>(value);
  return 0;
}

Translator::Translator(const registry::CanSignal* signals, size_t num_signals, const registry::Channel* channels,
                       size_t num_channels)
    : signals_(signals), num_signals_(num_signals), channels_(channels), num_channels_(num_channels) {}

const registry::Channel* Translator::channel(uint16_t id) const {
  for (size_t i = 0; i < num_channels_; ++i) {
    if (channels_[i].id == id) return &channels_[i];
  }
  return nullptr;
}

size_t Translator::translate(const CanFrame& frame, Sample* out, size_t max_samples) {
  ++stats_.frames;
  size_t len = frame.dlc < 8 ? frame.dlc : 8;
  size_t n = 0;
  bool known = false;
  // A linear scan: the table has one row per channel (tens to a few hundred), and a frame usually
  // carries several of them, so a lookup structure would save little.
  for (size_t i = 0; i < num_signals_; ++i) {
    const registry::CanSignal& s = signals_[i];
    if (s.frame_id != frame.id || s.extended != frame.extended || s.bus != frame.bus) continue;
    known = true;
    double value;
    Extract result = extract_signal(frame.data, len, s, value);
    if (result == Extract::kTooShort) ++stats_.too_short;
    if (result != Extract::kOk) continue;
    const registry::Channel* ch = channel(s.channel_id);
    if (ch == nullptr) continue;  // gen_registry.py never writes a signal without its channel
    if (n == max_samples) {
      ++stats_.overflow;
      continue;
    }
    Sample& sample = out[n++];
    sample.t_ms = frame.t_ms;
    sample.channel_id = s.channel_id;
    sample.quality = apply_quality(value, ch->min, ch->max, sample.value);
    if (sample.quality & packet::kQualityClamped) ++stats_.clamped;
  }
  if (!known) ++stats_.unknown;
  stats_.samples += static_cast<uint32_t>(n);
  return n;
}

}  // namespace hermes
