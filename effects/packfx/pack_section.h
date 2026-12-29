// VialFX - panel of a generic pack effect slot, generated from the pack's parameters. Licensed under GPL-3.0-or-later.
#pragma once

#include "JuceHeader.h"
#include "synth_section.h"
#include "../../loader/pack_registry.h"

class SynthButton;
class SynthSlider;
class PackCanvas;

class PackSection : public SynthSection, private Timer {
  public:
    // `id` is "packfx<k>": the slot decides which pack the panel shows.
    PackSection(String name, const std::string& id);
    virtual ~PackSection();

    void paintBackground(Graphics& g) override;
    void paintBackgroundShadow(Graphics& g) override { if (isActive()) paintTabShadow(g); }
    void resized() override;
    void setActive(bool active) override;
    void setAllValues(vital::control_map& controls) override;

    static Path icon();

    // Current value of parameter `index` as the pack's set_param receives it (scaled, without modulation).
    float scaledValue(int index) const;
    // The panel of the pack's own interface (format 2), or null while the pack has none.
    bool hasPackUi() const { return ui_ != nullptr; }

  private:
    static constexpr int kMaxKnobs = 16;
    int numParams() const;
    void timerCallback() override;
    void bindUi();                 // creates the pack's UI object once its library is loaded
    void releaseUi();
    void layoutKnobs();

    std::unique_ptr<SynthButton> on_;
    std::unique_ptr<SynthSlider> knobs_[kMaxKnobs];
    std::unique_ptr<PackCanvas> canvas_;
    const vial_packs::Pack* ui_pack_ = nullptr;
    const VialEffectApi* ui_api_ = nullptr;
    VialUiInstance ui_ = nullptr;
    VialUiInfo ui_info_ = {};
    float last_values_[16] = {};
    std::string id_;
    int slot_ = 0;

    friend class PackCanvas;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PackSection)
};
