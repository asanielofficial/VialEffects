// Ultracomb as a loadable effect pack (format 2: it draws its own panel). Wraps vital::Ultracomb, the DSP the hosts have built in, behind the
// C interface of vial_effect.h. Licensed under GPL-3.0-or-later.
#include "vial_effect.h"

#include "ultracomb.h"
#include "value.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <complex>
#include <memory>
#include <vector>

namespace {
  using namespace vital;

  // Order of "params" in effect.json. The host-owned "on" switch is not part of it.
  enum Param { kStrength, kPhasing, kFlanging, kChaos, kSpeed, kMultiplier, kLowCut, kHighCut, kNumParams };

  const int kInputOf[kNumParams] = { Ultracomb::kStrength, Ultracomb::kPhasing, Ultracomb::kFlanging, Ultracomb::kChaos,
                                     Ultracomb::kSpeed, Ultracomb::kMultiplier, Ultracomb::kLowCut, Ultracomb::kHighCut };
  const float kDefaults[kNumParams] = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 30.0f, 21500.0f };

  struct Instance {
    Ultracomb ultracomb;
    Value values[kNumParams];
    std::vector<poly_float> input;

    explicit Instance(double sample_rate) {
      input.resize(kMaxBufferSize);
      ultracomb.setSampleRate(static_cast<int>(sample_rate));
      for (int i = 0; i < kNumParams; ++i) {
        ultracomb.plug(&values[i], kInputOf[i]);
        values[i].set(kDefaults[i]);
      }
    }
  };

  VialEffectInstance create(double sample_rate, int, int channels, const VialEffectHost*) {
    if (channels != 2)
      return nullptr;
    return new Instance(sample_rate);
  }

  void destroy(VialEffectInstance i) { delete static_cast<Instance*>(i); }
  void reset(VialEffectInstance i) { static_cast<Instance*>(i)->ultracomb.hardReset(); }

  void setParam(VialEffectInstance i, int index, float value) {
    if (index >= 0 && index < kNumParams)
      static_cast<Instance*>(i)->values[index].set(value);
  }

  void process(VialEffectInstance handle, const float* const* in, float* const* out, int frames) {
    Instance* self = static_cast<Instance*>(handle);
    int done = 0;
    while (done < frames) {
      const int n = std::min(frames - done, static_cast<int>(kMaxBufferSize));
      for (int i = 0; i < n; ++i)
        self->input[i] = poly_float(in[0][done + i], in[1][done + i]);
      for (int p = 0; p < kNumParams; ++p)
        self->values[p].process(1);
      self->ultracomb.processWithInput(self->input.data(), n);
      const mono_float* result = reinterpret_cast<const mono_float*>(self->ultracomb.output(Ultracomb::kAudioOut)->buffer);
      for (int i = 0; i < n; ++i) {
        out[0][done + i] = result[poly_float::kSize * i];
        out[1][done + i] = result[poly_float::kSize * i + 1];
      }
      done += n;
    }
  }


  // ---- The panel: the response curve of the effect between the knobs, as the built-in panel of the hosts drew it. ----
  // Layout in design units (the panel is 580 x 136.5).
  const float kPanelW = 580.0f, kPanelH = 136.5f;
  const float kViewX = 129.0f, kViewY = 6.0f, kViewW = 200.0f, kViewH = 124.0f;
  const int kResolution = 256;
  const float kMinHz = 20.0f, kMaxHz = 20000.0f, kTopDb = 9.0f, kBottomDb = -30.0f;
  const float kDisplayRate = 0.12f;   // the picture turns at this fraction of the real shift rate
  const float kPi = 3.14159265f;

  struct Ui {
    double last_seconds = -1.0;
    float turns = 0.0f;
  };

  VialUiInstance uiCreate(const VialEffectHost*) { return new Ui(); }
  void uiDestroy(VialUiInstance ui) { delete static_cast<Ui*>(ui); }

  void uiInfo(VialUiInstance, VialUiInfo* out) {
    out->flags = VIAL_UI_ANIMATED;
    out->width = kPanelW;
    out->height = kPanelH;
    const VialUiKnob knobs[] = {
      { kFlanging, 38.0f, 3.0f, 85.0f, 66.0f, 0 },   { kChaos, 38.0f, 69.0f, 85.0f, 66.0f, 0 },
      { kPhasing, 336.0f, 3.0f, 78.0f, 66.0f, 0 },   { kSpeed, 418.0f, 3.0f, 78.0f, 66.0f, 1 },
      { kMultiplier, 500.0f, 3.0f, 78.0f, 66.0f, 0 }, { kStrength, 336.0f, 69.0f, 78.0f, 66.0f, 0 },
      { kLowCut, 418.0f, 69.0f, 78.0f, 66.0f, 0 },   { kHighCut, 500.0f, 69.0f, 78.0f, 66.0f, 0 } };
    out->num_knobs = static_cast<int32_t>(sizeof(knobs) / sizeof(knobs[0]));
    for (int i = 0; i < out->num_knobs; ++i)
      out->knobs[i] = knobs[i];
  }

  // Linkwitz-Riley 4th order band: 24 dB per octave outside [low, high].
  float lr4Window(float f, float low, float high) {
    const float lo = 1.0f / (1.0f + std::pow(low / f, 8.0f));
    const float hi = 1.0f / (1.0f + std::pow(f / high, 8.0f));
    return lo * hi;
  }

  void uiPaint(VialUiInstance handle, const VialCanvas* c, double seconds) {
    Ui* ui = static_cast<Ui*>(handle);
    using Complex = std::complex<float>;
    const float dt = ui->last_seconds < 0.0 ? 0.0f : static_cast<float>(std::min(seconds - ui->last_seconds, 0.1));
    ui->last_seconds = seconds;
    auto P = [&](int index) { return c->param(c->context, index); };

    const float speed = Ultracomb::shiftHz(P(kSpeed));
    ui->turns = std::fmod(ui->turns + dt * kDisplayRate * speed, 1.0f);

    c->fill_rect(c->context, kViewX, kViewY, kViewW, kViewH, c->color(c->context, VIAL_COLOR_WIDGET_BACKGROUND), 9.0f);

    const float sample_rate = 48000.0f;
    const float wet_seconds = P(kFlanging) * Ultracomb::kMaxDelaySeconds;   // already scaled by the host (v^4)
    const float dry_seconds = P(kChaos) * Ultracomb::kMaxDelaySeconds;
    const float strength = P(kStrength);
    const float multiplier = P(kMultiplier);
    const float feedback = Ultracomb::strengthFeedback(strength);
    const float low = P(kLowCut);                                           // Hz (the host applies 2^v)
    const float high = std::max(P(kHighCut), low);
    const float rotation = std::fabs(speed) > 1.0e-3f ? ui->turns * 2.0f * kPi : 0.0f;

    float ap_frequency, ap_q;
    Ultracomb::phasingToAllpass(P(kPhasing), sample_rate, ap_frequency, ap_q);
    const float w0 = 2.0f * kPi * std::min(ap_frequency, 0.49f * sample_rate) / sample_rate;
    const float alpha = std::sin(w0) / (2.0f * ap_q), cosw = std::cos(w0), a0 = 1.0f + alpha;
    const float b0 = (1.0f - alpha) / a0, b1 = -2.0f * cosw / a0, b2 = 1.0f, a1 = b1, a2 = b0;

    const int full = static_cast<int>(multiplier);
    const float fraction = multiplier - full;
    const int max_stages = Ultracomb::kMaxStages;
    const int used = std::min(full + (fraction > 1.0e-4f ? 1 : 0), max_stages);

    c->save(c->context);
    c->clip_rect(c->context, kViewX, kViewY, kViewW, kViewH);
    float ys[kResolution];
    for (int i = 0; i < kResolution; ++i) {
      const float x = i / (kResolution - 1.0f);
      const float f = kMinHz * std::pow(kMaxHz / kMinHz, x);
      const float w = 2.0f * kPi * f / sample_rate;
      const Complex z1 = std::polar(1.0f, -w), z2 = std::polar(1.0f, -2.0f * w);
      const Complex allpass = (b0 + b1 * z1 + b2 * z2) / (1.0f + a1 * z1 + a2 * z2);
      Complex notches(1.0f, 0.0f);
      for (int k = 0; k < Ultracomb::kNumAllpass; ++k)
        notches *= allpass;

      Complex chain(1.0f, 0.0f);
      for (int s = 0; s < used; ++s) {
        const float dry_delay = Ultracomb::stageDelay(dry_seconds, s);
        const float wet_delay = Ultracomb::stageDelay(wet_seconds, s);
        const Complex dry = std::polar(1.0f, -2.0f * kPi * f * dry_delay);
        const Complex wet = std::polar(1.0f, -2.0f * kPi * f * wet_delay - rotation) * notches;
        const Complex stage = 0.5f * (dry + wet);
        chain *= (s < full) ? stage : Complex(1.0f, 0.0f) + (stage - Complex(1.0f, 0.0f)) * fraction;
      }
      // Above half Strength the chain is fed back on itself (one sample later); scaled roughly like the level control does.
      if (feedback > 0.0f)
        chain *= (1.0f - 0.6f * feedback) / (Complex(1.0f, 0.0f) - feedback * z1 * chain);
      const Complex mixed = Complex(1.0f, 0.0f) + (chain - Complex(1.0f, 0.0f)) * Ultracomb::strengthMix(strength);
      const float band = lr4Window(f, low, high);
      const Complex total = Complex(1.0f, 0.0f) + (mixed - Complex(1.0f, 0.0f)) * band;
      float db = 20.0f * std::log10(std::max(std::abs(total), 1.0e-4f));
      db = std::min(std::max(db, kBottomDb), kTopDb);
      ys[i] = kViewY + kViewH * (0.05f + 0.9f * (kTopDb - db) / (kTopDb - kBottomDb));
    }

    // The area under the curve fades from the curve down to the bottom of the display; then the line itself.
    for (int i = 0; i < kResolution; ++i)
      (i == 0 ? c->path_move : c->path_line)(c->context, kViewX + kViewW * i / (kResolution - 1.0f), ys[i]);
    c->path_line(c->context, kViewX + kViewW, kViewY + kViewH);
    c->path_line(c->context, kViewX, kViewY + kViewH);
    c->path_close(c->context);
    c->fill_path_gradient(c->context, 0.0f, kViewY, c->color(c->context, VIAL_COLOR_FILL_FROM),
                          0.0f, kViewY + kViewH, c->color(c->context, VIAL_COLOR_FILL_TO));
    for (int i = 0; i < kResolution; ++i)
      (i == 0 ? c->path_move : c->path_line)(c->context, kViewX + kViewW * i / (kResolution - 1.0f), ys[i]);
    c->stroke_path(c->context, c->color(c->context, VIAL_COLOR_LINE), 1.8f);
    char hz[24];
    std::snprintf(hz, sizeof(hz), "%+.*f Hz", std::fabs(speed) < 10.0f ? 2 : 0, speed);
    if (std::fabs(speed) > 1.0e-3f)
      c->text(c->context, hz, kViewX, kViewY + kViewH - 18.0f, kViewW - 8.0f, 14.0f, 10.0f,
              c->color(c->context, VIAL_COLOR_BODY_TEXT), VIAL_TEXT_RIGHT);
    c->restore(c->context);
  }

  int latency(VialEffectInstance) { return 0; }
  int tail(VialEffectInstance i) {
    // The longest delay line (kMaxDelaySeconds) plus the stacked stages can ring on; report a conservative second count.
    return static_cast<int>(3.0f * 48000.0f);
  }

  const VialEffectApi kApi = { sizeof(VialEffectApi), VIAL_EFFECT_API_VERSION, create, destroy, reset, setParam, process,
                               latency, tail, nullptr, nullptr,
                               uiCreate, uiDestroy, uiInfo, uiPaint, nullptr };
}

extern "C" VIAL_EFFECT_EXPORT const VialEffectApi* vial_effect_entry(uint32_t host_api_version) {
  return host_api_version >= 1 ? &kApi : nullptr;
}
