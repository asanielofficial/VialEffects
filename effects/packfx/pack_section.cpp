// VialFX - panel of a generic pack effect slot. Without a pack-drawn interface the panel is generated from the pack's
// parameters; with one (pack format 2) the pack draws the panel on a canvas and places the knobs. Licensed under
// GPL-3.0-or-later.
#include "pack_section.h"

#include "../../loader/pack_registry.h"
#include "fonts.h"
#include "open_gl_image_component.h"
#include "skin.h"
#include "synth_button.h"
#include "synth_slider.h"

#include <algorithm>
#include <cmath>

namespace {
  constexpr float kPackW = 580.0f, kPackH = 136.5f;   // section size at the window size of the single-row effects
  constexpr float kMaxCellW = 84.0f;   // the knob cells of the built-in panels are about this wide

  const vial_packs::Pack* packOf(int slot) { return vial_packs::Registry::get().slot(slot); }

  Colour argb(uint32_t c) { return Colour(static_cast<uint32>(c)); }

  // The canvas calls of the SDK, drawn with a JUCE Graphics. One instance lives for the duration of one paint.
  struct JuceCanvas {
    Graphics& g;
    PackSection& section;
    Component& component;
    Path path;
    bool has_start = false;
    VialCanvas api;

    JuceCanvas(Graphics& graphics, PackSection& s, Component& c, float w, float h) : g(graphics), section(s), component(c) {
      api = {};
      api.struct_size = sizeof(VialCanvas);
      api.context = this;
      api.width = w;
      api.height = h;
      api.fill_rect = [](void* c, float x, float y, float w, float h, uint32_t col, float r) {
        auto& self = *static_cast<JuceCanvas*>(c);
        self.g.setColour(argb(col));
        if (r > 0.0f) self.g.fillRoundedRectangle(x, y, w, h, r); else self.g.fillRect(x, y, w, h);
      };
      api.stroke_rect = [](void* c, float x, float y, float w, float h, uint32_t col, float r, float t) {
        auto& self = *static_cast<JuceCanvas*>(c);
        self.g.setColour(argb(col));
        if (r > 0.0f) self.g.drawRoundedRectangle(x, y, w, h, r, t); else self.g.drawRect(Rectangle<float>(x, y, w, h), t);
      };
      api.line = [](void* c, float x1, float y1, float x2, float y2, uint32_t col, float t) {
        auto& self = *static_cast<JuceCanvas*>(c);
        self.g.setColour(argb(col));
        self.g.drawLine(x1, y1, x2, y2, t);
      };
      api.path_move = [](void* c, float x, float y) {
        auto& self = *static_cast<JuceCanvas*>(c);
        self.path.startNewSubPath(x, y);
        self.has_start = true;
      };
      api.path_line = [](void* c, float x, float y) {
        auto& self = *static_cast<JuceCanvas*>(c);
        // A line with nothing before it only sets the start point. (Path::isEmpty() can't tell that: it stays true for a
        // path that only holds its start point.)
        if (self.has_start) self.path.lineTo(x, y); else self.path.startNewSubPath(x, y);
        self.has_start = true;
      };
      api.path_quad = [](void* c, float cx, float cy, float x, float y) { static_cast<JuceCanvas*>(c)->path.quadraticTo(cx, cy, x, y); };
      api.path_cubic = [](void* c, float c1x, float c1y, float c2x, float c2y, float x, float y) {
        static_cast<JuceCanvas*>(c)->path.cubicTo(c1x, c1y, c2x, c2y, x, y);
      };
      api.path_close = [](void* c) { static_cast<JuceCanvas*>(c)->path.closeSubPath(); };
      api.fill_path = [](void* c, uint32_t col) {
        auto& self = *static_cast<JuceCanvas*>(c);
        self.g.setColour(argb(col));
        self.g.fillPath(self.path);
        self.path.clear();
        self.has_start = false;
      };
      api.fill_path_gradient = [](void* c, float x1, float y1, uint32_t c1, float x2, float y2, uint32_t c2) {
        auto& self = *static_cast<JuceCanvas*>(c);
        self.g.setGradientFill(ColourGradient(argb(c1), x1, y1, argb(c2), x2, y2, false));
        self.g.fillPath(self.path);
        self.path.clear();
        self.has_start = false;
      };
      api.stroke_path = [](void* c, uint32_t col, float t) {
        auto& self = *static_cast<JuceCanvas*>(c);
        self.g.setColour(argb(col));
        self.g.strokePath(self.path, PathStrokeType(t, PathStrokeType::curved, PathStrokeType::rounded));
        self.path.clear();
        self.has_start = false;
      };
      api.text = [](void* c, const char* text, float x, float y, float w, float h, float size, uint32_t col, int justify) {
        auto& self = *static_cast<JuceCanvas*>(c);
        if (!text) return;
        self.g.setColour(argb(col));
        self.g.setFont(Fonts::instance()->proportional_regular().withPointHeight(size));
        self.g.drawText(String::fromUTF8(text), Rectangle<float>(x, y, w, h),
                        justify == VIAL_TEXT_LEFT ? Justification::centredLeft
                                                  : justify == VIAL_TEXT_RIGHT ? Justification::centredRight : Justification::centred,
                        false);
      };
      api.image = [](void* c, const uint32_t* pixels, int pw, int ph, float x, float y, float w, float h) {
        auto& self = *static_cast<JuceCanvas*>(c);
        if (!pixels || pw <= 0 || ph <= 0 || pw > 4096 || ph > 4096) return;
        Image image(Image::ARGB, pw, ph, false);
        Image::BitmapData data(image, Image::BitmapData::writeOnly);
        for (int row = 0; row < ph; ++row)
          for (int col = 0; col < pw; ++col)
            data.setPixelColour(col, row, Colour(static_cast<uint32>(pixels[row * pw + col])));
        self.g.drawImage(image, Rectangle<float>(x, y, w, h), RectanglePlacement::stretchToFit);
      };
      api.save = [](void* c) { static_cast<JuceCanvas*>(c)->g.saveState(); };
      api.restore = [](void* c) { static_cast<JuceCanvas*>(c)->g.restoreState(); };
      api.clip_rect = [](void* c, float x, float y, float w, float h) {
        static_cast<JuceCanvas*>(c)->g.reduceClipRegion(Rectangle<float>(x, y, w, h).getSmallestIntegerContainer());
      };
      api.color = [](void* c, int id) -> uint32_t {
        auto& self = *static_cast<JuceCanvas*>(c);
        int skin = Skin::kBodyText;
        switch (id) {
          case VIAL_COLOR_BODY_TEXT: skin = Skin::kBodyText; break;
          case VIAL_COLOR_BACKGROUND: skin = Skin::kBody; break;
          case VIAL_COLOR_WIDGET_BACKGROUND: skin = Skin::kWidgetBackground; break;
          case VIAL_COLOR_ACCENT: case VIAL_COLOR_LINE: skin = Skin::kWidgetPrimary1; break;
          case VIAL_COLOR_ACCENT_2: skin = Skin::kWidgetPrimary2; break;
          case VIAL_COLOR_FILL_FROM: case VIAL_COLOR_FILL_TO: skin = Skin::kWidgetSecondary1; break;
          default: break;
        }
        Colour colour = self.section.findColour(skin, true);
        if (id == VIAL_COLOR_FILL_FROM)
          colour = colour.withMultipliedAlpha(1.0f - self.section.findValue(Skin::kWidgetFillFade));
        return colour.getARGB();
      };
      api.param = [](void* c, int index) -> float { return static_cast<JuceCanvas*>(c)->section.scaledValue(index); };
    }
  };
}

// The picture of the pack's interface: drawn into an image with the calls of the pack, shown by OpenGL like the
// other pictures of the interface. Mouse events go to the pack in design units.
class PackCanvas : public OpenGlImageComponent {
  public:
    PackCanvas(PackSection& section) : OpenGlImageComponent("pack_canvas"), section_(section) {
      setUseAlpha(true);
      setInterceptsMouseClicks(true, false);
    }

    void paintToImage(Graphics& g) override {
      if (!section_.ui_ || section_.ui_info_.width <= 0.0f || section_.ui_info_.height <= 0.0f)
        return;
      const float scale = getWidth() / section_.ui_info_.width;
      g.addTransform(AffineTransform::scale(scale, getHeight() / section_.ui_info_.height));
      JuceCanvas canvas(g, section_, *this, section_.ui_info_.width, section_.ui_info_.height);
      g.saveState();
      section_.ui_api_->ui_paint(section_.ui_, &canvas.api, Time::getMillisecondCounterHiRes() * 0.001);
      g.restoreState();
    }

    void mouseDown(const MouseEvent& e) override { forward(VIAL_MOUSE_DOWN, e, 0.0f); }
    void mouseUp(const MouseEvent& e) override { forward(VIAL_MOUSE_UP, e, 0.0f); }
    void mouseMove(const MouseEvent& e) override { forward(VIAL_MOUSE_MOVE, e, 0.0f); }
    void mouseDrag(const MouseEvent& e) override { forward(VIAL_MOUSE_DRAG, e, 0.0f); }
    void mouseExit(const MouseEvent& e) override { forward(VIAL_MOUSE_EXIT, e, 0.0f); }
    void mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& wheel) override {
      forward(VIAL_MOUSE_WHEEL, e, wheel.deltaY);
    }

  private:
    void forward(int kind, const MouseEvent& e, float wheel) {
      const VialEffectApi* api = section_.ui_api_;
      if (!section_.ui_ || !api || api->struct_size < offsetof(VialEffectApi, ui_mouse) + sizeof(api->ui_mouse) || !api->ui_mouse)
        return;
      const float x = e.position.x * section_.ui_info_.width / std::max(1, getWidth());
      const float y = e.position.y * section_.ui_info_.height / std::max(1, getHeight());
      const int buttons = (e.mods.isLeftButtonDown() ? 1 : 0) | (e.mods.isRightButtonDown() ? 2 : 0);
      if (api->ui_mouse(section_.ui_, kind, x, y, buttons, wheel))
        redrawImage(true);
    }

    PackSection& section_;
};

PackSection::PackSection(String name, const std::string& id) : SynthSection(name), id_(id) {
  slot_ = std::atoi(id.c_str() + std::string("packfx").size());
  // The pack's own picture goes first, so that it lies behind the knobs.
  canvas_ = std::make_unique<PackCanvas>(*this);
  addOpenGlComponent(canvas_.get(), true);
  for (int i = 0; i < kMaxKnobs; ++i) {
    knobs_[i] = std::make_unique<SynthSlider>(id_ + "_p" + std::to_string(i));
    addSlider(knobs_[i].get());
    knobs_[i]->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  }
  on_ = std::make_unique<SynthButton>(id_ + "_on");
  addButton(on_.get());
  setActivator(on_.get());
  // The colours of the section come from the skin group of this slot ("Pack1".., see effect.json).
  setSkinOverride(static_cast<Skin::SectionOverride>(Skin::kPack1 + slot_));
  startTimer(250);   // looks for the pack's library to finish loading
}

PackSection::~PackSection() {
  stopTimer();
  releaseUi();
}

int PackSection::numParams() const {
  const vial_packs::Pack* pack = packOf(slot_);
  return pack ? static_cast<int>(pack->params.size()) : 0;
}

float PackSection::scaledValue(int index) const {
  const vial_packs::Pack* pack = packOf(slot_);
  if (!pack || index < 0 || index >= numParams() || index >= kMaxKnobs)
    return 0.0f;
  const float v = static_cast<float>(knobs_[index]->getValue());
  const float p = std::max(v, 0.0f);
  const std::string& scale = pack->params[index].scale;
  if (scale == "kQuadratic") return p * p;
  if (scale == "kCubic") return p * p * p;
  if (scale == "kQuartic") return p * p * p * p;
  if (scale == "kSquareRoot") return std::sqrt(p);
  if (scale == "kExponential") return std::pow(2.0f, v);
  if (scale == "kIndexed") return std::floor(v + 0.5f);
  return v;
}

void PackSection::releaseUi() {
  if (ui_ && ui_api_ && ui_api_->ui_destroy)
    ui_api_->ui_destroy(ui_);
  ui_ = nullptr;
  ui_api_ = nullptr;
  ui_pack_ = nullptr;
}

void PackSection::bindUi() {
  const vial_packs::Pack* pack = packOf(slot_);
  const VialEffectApi* api = pack ? pack->api.load() : nullptr;
  if (pack == ui_pack_ && (ui_ || !api))
    return;
  releaseUi();
  if (!pack || !vial_packs::hasUi(api))
    return;
  VialEffectHost host = {};
  host.struct_size = sizeof(VialEffectHost);
  VialUiInstance ui = api->ui_create(&host);
  if (!ui)
    return;
  ui_pack_ = pack;
  ui_api_ = api;
  ui_ = ui;
  ui_info_ = {};
  ui_info_.struct_size = sizeof(VialUiInfo);
  api->ui_info(ui_, &ui_info_);
  ui_info_.num_knobs = std::min<int32_t>(ui_info_.num_knobs, VIAL_UI_MAX_KNOBS);
  for (int k = 0; k < ui_info_.num_knobs; ++k)
    if (ui_info_.knobs[k].bipolar && ui_info_.knobs[k].param >= 0 && ui_info_.knobs[k].param < kMaxKnobs)
      knobs_[ui_info_.knobs[k].param]->setBipolar();
  startTimer(33);
}

void PackSection::timerCallback() {
  if (!ui_) {
    bindUi();
    if (ui_) {
      resized();
      repaintBackground();
    }
    return;
  }
  if (!isShowing())
    return;
  // Repaint when a knob moved (the pack draws from the values) or when the picture animates.
  float now[kMaxKnobs];
  bool changed = (ui_info_.flags & VIAL_UI_ANIMATED) != 0;
  for (int i = 0; i < kMaxKnobs; ++i) {
    now[i] = static_cast<float>(knobs_[i]->getValue());
    changed = changed || now[i] != last_values_[i];
    last_values_[i] = now[i];
  }
  if (changed)
    canvas_->redrawImage(true);
}

void PackSection::paintBackground(Graphics& g) {
  SynthSection::paintBackground(g);
  setLabelFont(g);

  const vial_packs::Pack* pack = packOf(slot_);
  if (!pack) {
    g.setColour(findColour(Skin::kBodyText, true));
    g.drawText(TRANS("No effect pack is installed for this slot"), getLocalBounds(), Justification::centred);
    return;
  }
  if (ui_) {
    for (int k = 0; k < ui_info_.num_knobs; ++k) {
      const int i = ui_info_.knobs[k].param;
      if (i >= 0 && i < numParams() && i < kMaxKnobs)
        drawLabelForComponent(g, String(pack->params[i].label).toUpperCase(), knobs_[i].get());
    }
    return;
  }
  for (int i = 0; i < numParams(); ++i)
    drawLabelForComponent(g, String(pack->params[i].label).toUpperCase(), knobs_[i].get());
}

void PackSection::layoutKnobs() {
  const int n = numParams();
  if (ui_) {
    const float ratio_x = getWidth() / ui_info_.width, ratio_y = getHeight() / ui_info_.height;
    for (int i = 0; i < kMaxKnobs; ++i)
      knobs_[i]->setBounds(Rectangle<int>());
    for (int k = 0; k < ui_info_.num_knobs; ++k) {
      const VialUiKnob& knob = ui_info_.knobs[k];
      if (knob.param < 0 || knob.param >= std::min(n, static_cast<int>(kMaxKnobs)))
        continue;
      knobs_[knob.param]->setBounds(Rectangle<int>(std::round(knob.x * ratio_x), std::round(knob.y * ratio_y),
                                                   std::round(knob.w * ratio_x), std::round(knob.h * ratio_y)));
    }
    return;
  }

  const float ratio_x = getWidth() / kPackW, ratio_y = getHeight() / kPackH;
  // Like the panels of the built-in effects: up to five knobs in one row, more in two rows of equal length, in
  // cells of a fixed width, centred, instead of one long row that stretches across the whole panel.
  const int columns = std::max(1, n <= 5 ? n : (n + 1) / 2);
  const int rows = std::max(1, (n + columns - 1) / columns);
  const float cell_w = std::min(kMaxCellW, (kPackW - 40.0f) / columns), cell_h = (kPackH - 8.0f) / rows;
  for (int i = 0; i < kMaxKnobs; ++i) {
    if (i >= n) {
      knobs_[i]->setBounds(Rectangle<int>());
      continue;
    }
    const int row = i / columns, col = i % columns;
    const int in_row = std::min(columns, n - row * columns);   // a shorter last row is centred
    const float x0 = 20.0f + (kPackW - 40.0f - in_row * cell_w) * 0.5f;
    knobs_[i]->setBounds(Rectangle<int>(std::round((x0 + col * cell_w) * ratio_x), std::round((4.0f + row * cell_h) * ratio_y),
                                        std::round(cell_w * ratio_x), std::round(cell_h * ratio_y)));
  }
}

void PackSection::resized() {
  bindUi();
  canvas_->setVisible(ui_ != nullptr);
  canvas_->setBounds(getLocalBounds());
  layoutKnobs();
  SynthSection::resized();
  if (ui_)
    canvas_->redrawImage(true);
}

void PackSection::setActive(bool active) {
  SynthSection::setActive(active);
}

void PackSection::setAllValues(vital::control_map& controls) {
  SynthSection::setAllValues(controls);
  repaintBackground();
  if (ui_)
    canvas_->redrawImage(true);
}

Path PackSection::icon() {
  // A plug: a rounded body with two prongs.
  Path path;
  path.addRoundedRectangle(0.2f, 0.38f, 0.6f, 0.46f, 0.1f);
  path.addRectangle(0.33f, 0.12f, 0.1f, 0.3f);
  path.addRectangle(0.57f, 0.12f, 0.1f, 0.3f);
  return path;
}
