// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "MixerComponent.h"
#include "ViewportLayout.h"
#include "WorkspaceIconButton.h"
#include "WorkspaceTheme.h"

namespace musika::ui
{
namespace
{
using namespace engine;
constexpr int stripWidth = 130;
constexpr int inspectorWidth = 344;
constexpr int wideLayout = 620;
constexpr auto noNotify = juce::dontSendNotification;

juce::String busName(const Project& project, int index)
{
    return project.busDisplayName(index);
}

juce::String levelText(float gain)
{
    return gain <= 0.0f ? juce::String::fromUTF8("-\xe2\x88\x9e") : juce::String(juce::Decibels::gainToDecibels(gain, -120.0f), 1);
}

const Send* routeTo(const Bus& bus, int destination)
{
    const auto found = std::find_if(bus.sends.begin(), bus.sends.end(), [destination](const auto& send)
    { return send.destination == destination; });
    return found != bus.sends.end() ? &*found : nullptr;
}

juce::String routeDescription(const Send& send)
{
    return send.sidechain ? juce::String("Sidechain") : juce::String(send.gain * 100.0f, 1) + "%";
}

void horizontal(juce::Slider& slider, double min, double max, double step, int textWidth)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, textWidth, 22);
    slider.setRange(min, max, step);
}

void configureFader(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::LinearVertical);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 21);
    slider.setNormalisableRange({ 0.0, maxBusGain,
        [](double, double max, double proportion)
        {
            if (proportion <= 0.0 || proportion >= 1.0)
                return proportion <= 0.0 ? 0.0 : max;
            const auto db = proportion <= 0.8 ? -60.0 + 75.0 * proportion : 28.0 * (proportion - 0.8);
            return juce::Decibels::decibelsToGain(db, -120.0);
        },
        [](double, double, double gain)
        {
            if (gain <= 0.0)
                return 0.0;
            const auto db = juce::Decibels::gainToDecibels(gain, -120.0);
            return std::clamp(db <= 0.0 ? (db + 60.0) / 75.0 : 0.8 + db / 28.0, 0.0, 1.0);
        } });
    slider.textFromValueFunction = [](double gain) { return levelText(static_cast<float>(gain)) + " dB"; };
    slider.valueFromTextFunction = [](const juce::String& text)
    {
        const auto input = text.trim();
        if (input.containsIgnoreCase("inf") || input.contains(juce::String::fromUTF8("\xe2\x88\x9e")))
            return 0.0;
        return juce::Decibels::decibelsToGain(input.getDoubleValue(), -120.0);
    };
    slider.setDoubleClickReturnValue(true, 1.0);
}
struct RightClickAutoHook final : juce::MouseListener
{
    std::function<void(juce::Component&)> onPopup;
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onPopup && e.eventComponent != nullptr)
            onPopup(*e.eventComponent);
    }
};
} // namespace

struct MixerComponent::Strip final : juce::Component
{
    struct RecordArmButton final : juce::Button
    {
        RecordArmButton() : juce::Button("Arm") { setClickingTogglesState(true); }

        void paintButton(juce::Graphics& g, bool hovered, bool) override
        {
            const auto& theme = workspace::colours(*this);
            const auto bounds = getLocalBounds().toFloat().reduced(3.0f);
            const bool armed = getToggleState();
            if (armed)
            {
                g.setColour(juce::Colour(0xfff6877c).withAlpha(hovered ? 0.28f : 0.2f));
                g.fillEllipse(bounds);
            }
            else if (hovered)
            {
                g.setColour(theme.raised);
                g.fillEllipse(bounds);
            }
            g.setColour(armed ? juce::Colour(0xfff6877c) : theme.line);
            g.drawEllipse(bounds, 1.2f);
            const auto dot = bounds.reduced(4.5f);
            g.setColour(armed ? juce::Colour(0xfff6877c) : theme.muted.withAlpha(hovered ? 0.9f : 0.6f));
            g.fillEllipse(dot);
        }
    };

    struct MeterView final : juce::Component
    {
        MeterView(MixerComponent& o, int idx) : owner(o), index(idx)
        {
            setOpaque(true);
            setInterceptsMouseClicks(false, false);
        }

        void resetHold() noexcept
        {
            hold.fill(0.0f);
            holdUntil.fill(0.0);
            lastPaintedPeak = {};
            lastHoldActive = false;
        }

        engine::StereoPeak currentPeaks() const noexcept
        {
            auto peaks = owner.sequencer.stereoMeter(index);
            if (index >= 0 && static_cast<std::size_t>(index) < owner.project.buses.size())
            {
                const auto& binding = owner.project.buses[static_cast<std::size_t>(index)].inputBinding;
                if (binding.hasExternalInput() && binding.alwaysMeterExt)
                {
                    const auto ext = owner.sequencer.extStereoMeter(index);
                    peaks.left = std::max(peaks.left, ext.left);
                    peaks.right = std::max(peaks.right, ext.right);
                }
            }
            return peaks;
        }

        void paint(juce::Graphics& g) override
        {
            const auto& theme = workspace::colours(*this);
            g.fillAll(index == 0 ? theme.raised : theme.panel);

            const auto peaks = currentPeaks();
            const std::array levels { peaks.left, peaks.right };
            const auto now = juce::Time::getMillisecondCounterHiRes();
            const auto bounds = getLocalBounds();
            auto bars = bounds.withTrimmedBottom(15).reduced(3, 1);
            const auto barWidth = bars.getWidth() / 2;
            for (std::size_t channel = 0; channel < levels.size(); ++channel)
            {
                const auto peak = levels[channel];
                if (peak > hold[channel] || now >= holdUntil[channel])
                {
                    hold[channel] = peak;
                    holdUntil[channel] = now + 1000.0;
                }
                const auto bar = bars.removeFromLeft(barWidth).reduced(2, 0);
                const auto y = [&](float level)
                {
                    const auto db = juce::Decibels::gainToDecibels(level, -60.0f);
                    return bar.getBottom() - 1 - juce::roundToInt(std::clamp((db + 60.0f) / 66.0f, 0.0f, 1.0f)
                                                                  * std::max(0, bar.getHeight() - 1));
                };
                g.setColour(theme.background);
                g.fillRoundedRectangle(bar.toFloat(), 2.0f);
                if (peak > 0.001f)
                {
                    g.setColour(peak > 1.0f ? juce::Colour(0xfff6877c) : theme.signal);
                    g.fillRoundedRectangle(bar.withTop(y(peak)).toFloat(), 2.0f);
                }
                if (hold[channel] > 0.001f)
                {
                    g.setColour(hold[channel] > 1.0f ? juce::Colour(0xfff6877c) : theme.accent);
                    g.drawHorizontalLine(y(hold[channel]), static_cast<float>(bar.getX()), static_cast<float>(bar.getRight()));
                }
            }
            const auto held = std::max(hold[0], hold[1]);
            lastPaintedPeak = peaks;
            lastHoldActive = held > 0.001f;
            g.setColour(held > 1.0f ? juce::Colour(0xfff6877c) : theme.muted);
            g.setFont(workspace::font(10.0f));
            g.drawText(levelText(held), bounds.withTrimmedTop(bounds.getHeight() - 15), juce::Justification::centred);
        }

        MixerComponent& owner;
        int index;
        std::array<float, 2> hold {};
        std::array<double, 2> holdUntil {};
        engine::StereoPeak lastPaintedPeak {};
        bool lastHoldActive { false };
    };

    Strip(MixerComponent& parent, int number)
        : owner(parent), index(number), name(busName(parent.project, number)), meterView(parent, number)
    {
        setOpaque(true);
        configureFader(gain);
        horizontal(pan, -1.0, 1.0, 0.01, 35);
        const auto label = busName(owner.project, index);
        name.setTitle("Inspect " + label);
        name.setTooltip(label + " (Right-click to rename)");
        arm.setTitle("Record arm " + label);
        arm.setTooltip("Arm " + label + " for audio recording");
        gain.setTitle(label + " fader");
        pan.setTitle(label + " pan");
        pan.setDoubleClickReturnValue(true, 0.0);
        route.setTitle("Route selected track to " + label);
        mute.setTitle("Mute " + label);
        solo.setTitle("Solo " + label);
        name.onClick = [this] { owner.select(index); };
        auto namePopup = std::make_unique<RightClickAutoHook>();
        namePopup->onPopup = [this](juce::Component& anchor) { owner.showStripNameMenu(index, anchor); };
        name.addMouseListener(namePopup.get(), false);
        autoHooks.emplace_back(&name, std::move(namePopup));
        arm.onClick = [this]
        {
            owner.project.buses[static_cast<std::size_t>(index)].inputBinding.recordArmed = arm.getToggleState();
            sync();
            owner.syncInspector();
            if (owner.onEdit) owner.onEdit(true);
            if (owner.onArmChange) owner.onArmChange();
        };
        route.onClick = [this] { owner.showRoutes(owner.selected, index, route); };
        mute.onClick = [this]
        {
            owner.project.buses[static_cast<std::size_t>(index)].muted = mute.getToggleState();
            if (owner.onEdit) owner.onEdit(true);
        };
        solo.onClick = [this] { owner.toggleSolo(index); };
        owner.bindSlider(gain, [this](float value) { return setMix(&MixSettings::gain, value); }, true);
        owner.bindSlider(pan, [this](float value) { return setMix(&MixSettings::pan, value); }, true);
        for (auto* control : std::initializer_list<juce::Component*> { &name, &arm, &gain, &pan, &mute, &solo, &route, &meterView })
            addAndMakeVisible(*control);
        arm.setVisible(index != 0);
        solo.setVisible(index != 0);

        auto attachAuto = [this](juce::Component& comp, int paramIdx, const juce::String& label)
        {
            auto listener = std::make_unique<RightClickAutoHook>();
            listener->onPopup = [this, paramIdx, label](juce::Component& anchor)
            {
                const engine::AutomationTarget target { engine::AutomationDomain::bus, index, -1, paramIdx, -1,
                                                        busName(owner.project, index) + ": " + label };
                showTargetAutomationMenu(owner, anchor, target, owner.onCreateAutomationClip,
                                         owner.onLinkToAutomationClip, owner.listAutomationClips);
            };
            comp.addMouseListener(listener.get(), false);
            autoHooks.emplace_back(&comp, std::move(listener));
        };
        attachAuto(gain, engine::AutomationParam::busGain, "Volume");
        attachAuto(pan, engine::AutomationParam::busPan, "Pan");
        attachAuto(mute, engine::AutomationParam::busMute, "Mute");
    }

    ~Strip() override
    {
        for (auto& [comp, hook] : autoHooks)
            if (comp != nullptr)
                comp->removeMouseListener(hook.get());
        autoHooks.clear();
    }

    bool setMix(float MixSettings::*field, float value)
    {
        auto& bus = owner.project.buses[static_cast<std::size_t>(index)];
        auto& current = bus.*field;
        if (std::exchange(current, value) == value)
            return false;
        if (owner.dragging == &gain || owner.dragging == &pan)
            owner.sequencer.setLiveBusMix(index, bus.gain, bus.pan, bus.muted, bus.stereoWidth);
        return true;
    }

    void sync()
    {
        const auto& bus = owner.project.buses[static_cast<std::size_t>(index)];
        const bool hadBadge = !inBadge.isEmpty();
        const auto label = busName(owner.project, index);
        if (name.getButtonText() != label)
        {
            name.setButtonText(label);
            name.setTitle("Inspect " + label);
            name.setTooltip(label + " (Right-click to rename)");
            arm.setTitle("Record arm " + label);
            arm.setTooltip("Arm " + label + " for audio recording");
            gain.setTitle(label + " fader");
            pan.setTitle(label + " pan");
            route.setTitle("Route selected track to " + label);
            mute.setTitle("Mute " + label);
            solo.setTitle("Solo " + label);
        }
        name.setToggleState(index == owner.selected, noNotify);
        arm.setToggleState(bus.inputBinding.recordArmed, noNotify);
        arm.setEnabled(!owner.recordingLocked);
        gain.setValue(bus.gain, noNotify);
        pan.setValue(bus.pan, noNotify);
        mute.setToggleState(bus.muted, noNotify);
        solo.setToggleState(owner.solo[static_cast<std::size_t>(index)], noNotify);
        const auto* send = routeTo(owner.project.buses[static_cast<std::size_t>(owner.selected)], index);
        route.setButtonText(send != nullptr ? routeDescription(*send) : "Route");
        route.setToggleState(send != nullptr, noNotify);
        route.setEnabled(owner.selected != 0 && owner.selected != index);
        if (hadBadge != bus.inputBinding.hasExternalInput())
            resized();
        repaint();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(9, 5);
        auto topRow = area.removeFromTop(24);
        if (index != 0)
        {
            arm.setBounds(topRow.removeFromRight(24));
            topRow.removeFromRight(2);
        }
        if (owner.project.buses[static_cast<std::size_t>(index)].inputBinding.hasExternalInput())
        {
            inBadge = topRow.removeFromRight(22).reduced(0, 4);
            topRow.removeFromRight(2);
        }
        else
        {
            inBadge = {};
        }
        name.setBounds(topRow);
        route.setBounds(area.removeFromBottom(23));
        auto switches = area.removeFromBottom(24);
        mute.setBounds(switches.removeFromLeft(55));
        solo.setBounds(switches);
        pan.setBounds(area.removeFromBottom(25));
        meterView.setBounds(area.removeFromRight(44).reduced(1, 3));
        gain.setBounds(area.reduced(1, 2));
    }

    void paint(juce::Graphics& g) override
    {
        const auto& theme = workspace::colours(*this);
        g.fillAll(theme.canvas);
        const auto card = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(index == 0 ? theme.raised : theme.panel);
        g.fillRoundedRectangle(card, 7.0f);
        g.setColour(index == owner.selected ? theme.accent : theme.line);
        g.drawRoundedRectangle(card, 7.0f, 1.0f);
        if (!inBadge.isEmpty())
        {
            g.setColour(theme.signal.withAlpha(0.18f));
            g.fillRoundedRectangle(inBadge.toFloat(), 4.0f);
            g.setColour(theme.signal);
            g.drawRoundedRectangle(inBadge.toFloat(), 4.0f, 1.0f);
            g.setFont(workspace::font(9.5f, juce::Font::bold));
            g.drawText("IN", inBadge, juce::Justification::centred);
        }
    }

    void paintOverChildren(juce::Graphics& g) override
    {
        if (!owner.project.hasActiveAutomation() && !owner.flashState.target.has_value())
            return;
        if (!owner.queryAutomatedValue && !owner.flashState.target.has_value())
            return;
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        const engine::AutomationTarget tGain { engine::AutomationDomain::bus, index, -1, engine::AutomationParam::busGain, -1 };
        const engine::AutomationTarget tPan  { engine::AutomationDomain::bus, index, -1, engine::AutomationParam::busPan, -1 };
        const engine::AutomationTarget tMute { engine::AutomationDomain::bus, index, -1, engine::AutomationParam::busMute, -1 };
        const auto vGain = owner.queryAutomatedValue ? owner.queryAutomatedValue(tGain) : std::nullopt;
        const auto vPan  = owner.queryAutomatedValue ? owner.queryAutomatedValue(tPan)  : std::nullopt;
        const auto vMute = owner.queryAutomatedValue ? owner.queryAutomatedValue(tMute) : std::nullopt;

        paintLinearAutomationIndicator(g, gain.getBounds().toFloat().withTrimmedBottom(22.0f), true, vGain,
                                       owner.flashState.isActiveFor(tGain, nowMs));
        paintLinearAutomationIndicator(g, pan.getBounds().toFloat().withTrimmedRight(36.0f), false, vPan,
                                       owner.flashState.isActiveFor(tPan, nowMs));
        paintToggleAutomationIndicator(g, mute.getBounds().toFloat(), vMute, owner.flashState.isActiveFor(tMute, nowMs));
    }

    MixerComponent& owner;
    int index;
    juce::TextButton name, route;
    RecordArmButton arm;
    juce::Slider gain, pan;
    juce::ToggleButton mute { "Mute" }, solo { "Solo" };
    MeterView meterView;
    juce::Rectangle<int> inBadge;
    std::vector<std::pair<juce::Component*, std::unique_ptr<RightClickAutoHook>>> autoHooks;
};

struct MixerComponent::Inspector final : juce::Component
{
    enum class Page { effects, track, routing };

    struct ContentPane final : juce::Component
    {
        explicit ContentPane(Inspector& ownerInsp) : insp(ownerInsp) {}
        void paintOverChildren(juce::Graphics& g) override { insp.paintContentAutomation(g); }
        Inspector& insp;
    };

    Inspector(MixerComponent& parent) : owner(parent), content(*this)
    {
        addAndMakeVisible(view);
        view.setViewedComponent(&content, false);
        view.setScrollBarThickness(10);
        heading.setFont(workspace::font(15.0f, juce::Font::bold));
        for (auto* control : std::initializer_list<juce::Component*> { &heading, &back, &effectsTab, &trackTab, &routingTab })
            addAndMakeVisible(*control);
        back.onClick = [this] { owner.narrowInspector = false; owner.resized(); };
        effectsTab.onClick = [this] { show(Page::effects); };
        trackTab.onClick = [this] { show(Page::track); };
        routingTab.onClick = [this] { show(Page::routing); };
        rackBypass.onClick = [this] { editFlag(&Bus::bypassEffects, rackBypass); };
        inputSectionLabel.setFont(workspace::font(13.0f, juce::Font::bold));
        inputBox.setTitle("Audio input");
        inputBox.onChange = [this]
        {
            const int id = inputBox.getSelectedId();
            if (id == 300)
                return;
            auto& binding = settings().inputBinding;
            if (id == 1)
            {
                binding.leftChannel = -1;
                binding.rightChannel = -1;
            }
            else if (id >= 100 && id < 200)
            {
                binding.leftChannel = id - 100;
                binding.rightChannel = binding.leftChannel + 1;
            }
            else if (id >= 200 && id < 300)
            {
                binding.leftChannel = id - 200;
                binding.rightChannel = -1;
            }
            if (juce::isPositiveAndBelow(owner.selected, static_cast<int>(owner.tracks.size())))
                owner.tracks[static_cast<std::size_t>(owner.selected)]->sync();
            monitorBox.setEnabled(binding.hasExternalInput());
            alwaysMeterToggle.setEnabled(binding.hasExternalInput());
            if (owner.onEdit) owner.onEdit(true);
        };
        pickupBox.setTitle("Recording pickup");
        pickupBox.addItem("EXT (External only)", 1);
        pickupBox.addItem("MIX (Pre-FX)", 2);
        pickupBox.addItem("FX (Post-FX)", 3);
        pickupBox.addItem("EQ (Post-EQ)", 4);
        pickupBox.addItem("LVL (Post-Fader)", 5);
        pickupBox.onChange = [this]
        {
            const int id = pickupBox.getSelectedId();
            if (id < 1 || id > 5)
                return;
            const auto next = static_cast<RecordingPickup>(id - 1);
            if (std::exchange(settings().inputBinding.pickup, next) != next && owner.onEdit)
                owner.onEdit(true);
        };
        monitorBox.setTitle("Software monitor");
        monitorBox.addItem("Off", 1);
        monitorBox.addItem("When Armed", 2);
        monitorBox.addItem("On", 3);
        monitorBox.onChange = [this]
        {
            const int id = monitorBox.getSelectedId();
            if (id < 1 || id > 3)
                return;
            const auto next = static_cast<MonitorMode>(id - 1);
            if (std::exchange(settings().inputBinding.monitorMode, next) != next && owner.onEdit)
                owner.onEdit(true);
        };
        alwaysMeterToggle.setTitle("Always meter external input");
        alwaysMeterToggle.onClick = [this]
        {
            const bool next = alwaysMeterToggle.getToggleState();
            if (std::exchange(settings().inputBinding.alwaysMeterExt, next) != next && owner.onEdit)
                owner.onEdit(true);
        };
        horizontal(idcSlider, -static_cast<double>(maxManualIdcSamples), static_cast<double>(maxManualIdcSamples), 1.0, 98);
        idcSlider.setTitle("Manual IDC");
        idcSlider.setDoubleClickReturnValue(true, 0.0);
        idcSlider.textFromValueFunction = [this](double value)
        {
            const int samples = juce::roundToInt(value);
            const double ms = static_cast<double>(samples) * 1000.0 / std::max(1.0, owner.sampleRate);
            return juce::String(samples) + " smp (" + juce::String(ms, 1) + " ms)";
        };
        idcSlider.valueFromTextFunction = [](const juce::String& text)
        {
            return static_cast<double>(text.getIntValue());
        };
        owner.bindSlider(idcSlider, [this](float value)
        {
            const int samples = std::clamp(juce::roundToInt(value), -maxManualIdcSamples, maxManualIdcSamples);
            return std::exchange(settings().inputBinding.manualIdcSamples, samples) != samples;
        });
        polarity.onClick = [this] { editFlag(&Bus::invertPolarity, polarity); };
        swap.onClick = [this] { editFlag(&Bus::swapStereo, swap); };
        panLaw.addItem("Balance", 1);
        panLaw.addItem("Circular (-3 dB at center)", 2);
        panLaw.onChange = [this]
        {
            const auto circular = panLaw.getSelectedId() == 2;
            if (std::exchange(settings().circularPan, circular) != circular && owner.onEdit)
                owner.onEdit(true);
        };
        horizontal(width, 0.0, 2.0, 0.01, 60);
        width.setTitle("Stereo width");
        width.setDoubleClickReturnValue(true, 1.0);
        width.textFromValueFunction = [](double value) { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
        width.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue() / 100.0; };
        owner.bindSlider(width, [this](float value)
        {
            auto& bus = settings();
            if (std::exchange(bus.stereoWidth, value) == value)
                return false;
            if (owner.dragging == &width)
                owner.sequencer.setLiveBusMix(owner.selected, bus.gain, bus.pan, bus.muted, bus.stereoWidth);
            return true;
        }, true);
        resetEQ.onClick = [this]
        {
            if (!settings().trackEQ)
                return;
            settings().trackEQ.reset();
            syncControls();
            if (owner.onEdit) owner.onEdit(true);
        };
        addEffect.onClick = [this] { if (owner.onEffects) owner.onEffects(owner.selected, -1, addEffect); };
        chooseRoute.onClick = [this]
        {
            if (destination.getSelectedId() > 0)
                owner.showRoutes(owner.selected, destination.getSelectedId() - 1, chooseRoute);
        };
        destination.onChange = [this] { chooseRoute.setEnabled(destination.getSelectedId() > 0); };

        for (auto* control : std::initializer_list<juce::Component*> {
                 &addEffect, &rackBypass, &inputSectionLabel, &inputLabel, &inputBox, &pickupLabel, &pickupBox,
                 &monitorLabel, &monitorBox, &alwaysMeterToggle, &idcLabel, &idcSlider,
                 &polarity, &swap, &panLawLabel, &panLaw, &widthLabel, &width,
                 &eqLabel, &resetEQ, &incoming, &outgoing, &destination, &chooseRoute })
            content.addChildComponent(*control);
        destination.setTextWhenNothingSelected("Choose destination");
        destination.setTitle("Route destination");
        const auto specs = effectParameters(ProcessorKind::equalizer);
        for (std::size_t i = 0; i < eqSliders.size(); ++i)
        {
            auto& slider = eqSliders[i];
            const auto& spec = specs[i];
            horizontal(slider, spec.minimum, spec.maximum, spec.step, 76);
            if (spec.logarithmic)
                slider.setSkewFactorFromMidPoint(std::sqrt(static_cast<double>(spec.minimum) * spec.maximum));
            slider.setTextValueSuffix(spec.unit);
            slider.setTitle(juce::String(bandNames[i / 3]) + " " + spec.name);
            slider.setDoubleClickReturnValue(true, spec.initial);
            eqLabels[i].setText(spec.name, noNotify);
            content.addChildComponent(slider);
            content.addChildComponent(eqLabels[i]);
            owner.bindSlider(slider, [this, i](float value)
            {
                auto& eq = settings().trackEQ;
                auto parameters = eq.value_or(defaultEffectParameters(ProcessorKind::equalizer));
                if (parameters[i] == value)
                    return false;
                parameters[i] = value;
                eq = parameters;
                resetEQ.setEnabled(true);
                return true;
            });
        }
        for (std::size_t band = 0; band < bandLabels.size(); ++band)
        {
            bandLabels[band].setText(bandNames[band], noNotify);
            content.addChildComponent(bandLabels[band]);
        }

        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            auto& row = rows[i];
            row.name.onClick = [this, i, &row]
            { if (owner.onEffects) owner.onEffects(owner.selected, static_cast<int>(i), row.name); };
            row.bypass.onClick = [this, i, &row]
            {
                if (i < settings().effects.size())
                {
                    settings().effects[i].bypass = row.bypass.getToggleState();
                    if (owner.onEdit) owner.onEdit(true);
                }
            };
            horizontal(row.mix, 0.0, 100.0, 0.1, 54);
            row.mix.setTextValueSuffix("%");
            row.mix.setTitle("Slot " + juce::String(static_cast<int>(i + 1)) + " wet mix");
            row.mix.setDoubleClickReturnValue(true, 100.0);
            owner.bindSlider(row.mix, [this, i](float value)
            {
                if (i >= settings().effects.size())
                    return false;
                auto& mix = settings().effects[i].mix;
                const auto next = value / 100.0f;
                return std::exchange(mix, next) != next;
            });
            row.detector.setTitle("Slot " + juce::String(static_cast<int>(i + 1)) + " Compressor detector");
            row.detector.onChange = [this, i, &row]
            {
                if (i >= settings().effects.size() || settings().effects[i].kind != ProcessorKind::compressor)
                    return;
                const auto source = row.detector.getSelectedId() - 2;
                if (source >= 0 && !hasSidechain(owner.project.buses, source, owner.selected))
                    return;
                if (std::exchange(settings().effects[i].sidechainSource, source) != source && owner.onEdit)
                    owner.onEdit(true);
            };
            for (auto* control : std::initializer_list<juce::Component*> { &row.name, &row.bypass, &row.mix, &row.detector })
                content.addChildComponent(*control);

            auto attachSlotAuto = [this, i](juce::Component& comp, int paramIdx, const juce::String& label)
            {
                auto listener = std::make_unique<RightClickAutoHook>();
                listener->onPopup = [this, i, paramIdx, label](juce::Component& anchor)
                {
                    if (i >= settings().effects.size())
                        return;
                    const engine::AutomationTarget target { engine::AutomationDomain::busEffect, owner.selected,
                                                            static_cast<int>(i), paramIdx, -1,
                                                            busName(owner.project, owner.selected) + " FX " + juce::String(static_cast<int>(i + 1)) + ": " + label };
                    showTargetAutomationMenu(owner, anchor, target, owner.onCreateAutomationClip,
                                             owner.onLinkToAutomationClip, owner.listAutomationClips);
                };
                comp.addMouseListener(listener.get(), false);
                autoHooks.emplace_back(&comp, std::move(listener));
            };
            attachSlotAuto(row.mix, engine::AutomationParam::fxMix, "Mix");
            attachSlotAuto(row.bypass, engine::AutomationParam::fxBypass, "Bypass");
        }

        auto attachBusSliderAuto = [this](juce::Component& comp, int paramIdx, const juce::String& label)
        {
            auto listener = std::make_unique<RightClickAutoHook>();
            listener->onPopup = [this, paramIdx, label](juce::Component& anchor)
            {
                const engine::AutomationTarget target { engine::AutomationDomain::bus, owner.selected, -1, paramIdx, -1,
                                                        busName(owner.project, owner.selected) + ": " + label };
                showTargetAutomationMenu(owner, anchor, target, owner.onCreateAutomationClip,
                                         owner.onLinkToAutomationClip, owner.listAutomationClips);
            };
            comp.addMouseListener(listener.get(), false);
            autoHooks.emplace_back(&comp, std::move(listener));
        };
        attachBusSliderAuto(width, engine::AutomationParam::busStereoWidth, "Stereo width");
        for (std::size_t i = 0; i < eqSliders.size(); ++i)
            attachBusSliderAuto(eqSliders[i], engine::AutomationParam::busEqBase + static_cast<int>(i),
                                "EQ " + juce::String(bandNames[i / 3]) + " " + specs[i].name);
    }

    ~Inspector() override
    {
        for (auto& [comp, hook] : routeHooks)
            if (comp != nullptr)
                comp->removeMouseListener(hook.get());
        routeHooks.clear();
        for (auto& [comp, hook] : autoHooks)
            if (comp != nullptr)
                comp->removeMouseListener(hook.get());
        autoHooks.clear();
        view.setViewedComponent(nullptr, false);
    }

    void paintContentAutomation(juce::Graphics& g) const
    {
        if (!owner.project.hasActiveAutomation() && !owner.flashState.target.has_value())
            return;
        if (!owner.queryAutomatedValue && !owner.flashState.target.has_value())
            return;
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        const auto checkSlider = [&](const juce::Slider& s, const engine::AutomationTarget& t, int textW)
        {
            if (!s.isVisible())
                return;
            const auto v = owner.queryAutomatedValue ? owner.queryAutomatedValue(t) : std::nullopt;
            paintLinearAutomationIndicator(g, s.getBounds().toFloat().withTrimmedRight(static_cast<float>(textW)),
                                           false, v, owner.flashState.isActiveFor(t, nowMs));
        };

        if (page == Page::track)
        {
            checkSlider(width, { engine::AutomationDomain::bus, owner.selected, -1, engine::AutomationParam::busStereoWidth, -1 }, 60);
            for (std::size_t i = 0; i < eqSliders.size(); ++i)
                checkSlider(eqSliders[i], { engine::AutomationDomain::bus, owner.selected, -1,
                                            engine::AutomationParam::busEqBase + static_cast<int>(i), -1 }, 76);
        }
        else if (page == Page::effects)
        {
            const auto slotCount = settings().effects.size();
            for (std::size_t i = 0; i < rows.size() && i < slotCount; ++i)
            {
                checkSlider(rows[i].mix, { engine::AutomationDomain::busEffect, owner.selected,
                                           static_cast<int>(i), engine::AutomationParam::fxMix, -1 }, 54);
                const engine::AutomationTarget tByp { engine::AutomationDomain::busEffect, owner.selected,
                                                      static_cast<int>(i), engine::AutomationParam::fxBypass, -1 };
                const auto vByp = owner.queryAutomatedValue ? owner.queryAutomatedValue(tByp) : std::nullopt;
                paintToggleAutomationIndicator(g, rows[i].bypass.getBounds().toFloat(), vByp,
                                               owner.flashState.isActiveFor(tByp, nowMs));
            }
        }
    }

    Bus& settings() const { return owner.project.buses[static_cast<std::size_t>(owner.selected)]; }

    void editFlag(bool Bus::*field, const juce::ToggleButton& control)
    {
        settings().*field = control.getToggleState();
        if (owner.onEdit) owner.onEdit(true);
    }

    void show(Page next)
    {
        page = next;
        view.setViewPosition(0, 0);
        resized();
    }

    void syncControls()
    {
        const auto& bus = settings();
        heading.setText(busName(owner.project, owner.selected), noNotify);
        rackBypass.setToggleState(bus.bypassEffects, noNotify);

        const auto& binding = bus.inputBinding;
        inputBox.clear(noNotify);
        inputBox.addItem("None", 1);
        if (!owner.availableInputs.empty())
        {
            if (owner.availableInputs.size() >= 2)
            {
                inputBox.getRootMenu()->addSectionHeader("Stereo Pairs");
                for (std::size_t i = 0; i + 1 < owner.availableInputs.size(); i += 2)
                {
                    const auto& l = owner.availableInputs[i];
                    const auto& r = owner.availableInputs[i + 1];
                    inputBox.addItem(l.name + " / " + r.name, 100 + l.index);
                }
            }
            inputBox.addSeparator();
            inputBox.getRootMenu()->addSectionHeader("Mono");
            for (const auto& ch : owner.availableInputs)
                inputBox.addItem(ch.name, 200 + ch.index);
        }
        int selectedInputId = 1;
        if (binding.hasExternalInput())
        {
            const auto hasChannel = [&](int idx)
            {
                return std::any_of(owner.availableInputs.begin(), owner.availableInputs.end(),
                                   [idx](const auto& ch) { return ch.index == idx; });
            };
            if (binding.isStereo())
            {
                bool matchedPair = false;
                for (std::size_t i = 0; i + 1 < owner.availableInputs.size(); i += 2)
                {
                    if (owner.availableInputs[i].index == binding.leftChannel
                        && owner.availableInputs[i + 1].index == binding.rightChannel)
                    {
                        matchedPair = true;
                        break;
                    }
                }
                if (matchedPair)
                    selectedInputId = 100 + binding.leftChannel;
                else
                {
                    inputBox.addItem("(Unavailable: In " + juce::String(binding.leftChannel + 1)
                                         + "-" + juce::String(binding.rightChannel + 1) + ")", 300);
                    selectedInputId = 300;
                }
            }
            else if (hasChannel(binding.leftChannel))
            {
                selectedInputId = 200 + binding.leftChannel;
            }
            else
            {
                inputBox.addItem("(Unavailable: In " + juce::String(binding.leftChannel + 1) + ")", 300);
                selectedInputId = 300;
            }
        }
        inputBox.setSelectedId(selectedInputId, noNotify);
        inputBox.setEnabled(owner.selected != 0 && !owner.recordingLocked);

        pickupBox.setItemEnabled(1, owner.selected != 0);
        const auto displayedPickup = (owner.selected == 0 && binding.pickup == RecordingPickup::ext)
            ? RecordingPickup::mix : binding.pickup;
        pickupBox.setSelectedId(static_cast<int>(displayedPickup) + 1, noNotify);
        pickupBox.setEnabled(!owner.recordingLocked);

        monitorBox.setSelectedId(static_cast<int>(binding.monitorMode) + 1, noNotify);
        monitorBox.setEnabled(binding.hasExternalInput());

        alwaysMeterToggle.setToggleState(binding.alwaysMeterExt, noNotify);
        alwaysMeterToggle.setEnabled(binding.hasExternalInput());

        idcSlider.setValue(static_cast<double>(binding.manualIdcSamples), noNotify);
        idcSlider.updateText();
        idcSlider.setEnabled(owner.selected != 0 && !owner.recordingLocked);

        polarity.setToggleState(bus.invertPolarity, noNotify);
        swap.setToggleState(bus.swapStereo, noNotify);
        panLaw.setSelectedId(bus.circularPan ? 2 : 1, noNotify);
        width.setValue(bus.stereoWidth, noNotify);
        const auto values = bus.trackEQ.value_or(defaultEffectParameters(ProcessorKind::equalizer));
        for (std::size_t i = 0; i < eqSliders.size(); ++i)
            eqSliders[i].setValue(values[i], noNotify);
        resetEQ.setEnabled(bus.trackEQ.has_value());
        addEffect.setEnabled(bus.effects.size() < maxEffects);
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            auto& row = rows[i];
            const auto* slot = i < bus.effects.size() ? &bus.effects[i] : nullptr;
            auto name = juce::String(static_cast<int>(i + 1)) + "  ";
            name += !slot ? juce::String("Empty") : slot->name + (slot->runtime ? "" : " (unavailable)");
            row.name.setButtonText(name);
            row.name.setEnabled(slot != nullptr);
            row.bypass.setToggleState(slot != nullptr && slot->bypass, noNotify);
            row.mix.setValue(slot != nullptr ? slot->mix * 100.0 : 0.0, noNotify);
            row.detector.clear(noNotify);
            if (slot && slot->kind == ProcessorKind::compressor)
            {
                row.detector.addItem(L"Detector \u00b7 Track input", 1);
                for (int source = 1; source < static_cast<int>(owner.project.buses.size()); ++source)
                    if (hasSidechain(owner.project.buses, source, owner.selected))
                        row.detector.addItem(L"Detector \u00b7 " + busName(owner.project, source), source + 2);
                row.detector.setSelectedId(slot->sidechainSource + 2, noNotify);
            }
        }
    }

    void syncRoutes()
    {
        auto previous = destination.getSelectedId();
        for (auto& [comp, hook] : routeHooks)
            if (comp != nullptr)
                comp->removeMouseListener(hook.get());
        routeHooks.clear();
        destination.clear(noNotify);
        routesIn.clear();
        routesOut.clear();
        const auto add = [this](auto& rowsForDirection, int source, int target, const juce::String& text, bool isOutboundAudio)
        {
            auto& button = *rowsForDirection.emplace_back(std::make_unique<juce::TextButton>(text));
            button.onClick = [this, source, target, &button] { owner.showRoutes(source, target, button); };
            if (isOutboundAudio)
            {
                auto hook = std::make_unique<RightClickAutoHook>();
                hook->onPopup = [this, source, target](juce::Component& anchor)
                {
                    const engine::AutomationTarget autoTarget { engine::AutomationDomain::bus, source, -1,
                                                                engine::AutomationParam::busSendGain, target,
                                                                busName(owner.project, source) + ": Send to " + busName(owner.project, target) };
                    showTargetAutomationMenu(owner, anchor, autoTarget, owner.onCreateAutomationClip,
                                             owner.onLinkToAutomationClip, owner.listAutomationClips);
                };
                button.addMouseListener(hook.get(), false);
                routeHooks.emplace_back(&button, std::move(hook));
            }
            content.addChildComponent(button);
        };
        for (int other = 0; other < static_cast<int>(owner.project.buses.size()); ++other)
        {
            if (other == owner.selected)
                continue;
            if (owner.selected != 0)
                destination.addItem(busName(owner.project, other), other + 1);
            if (const auto* send = routeTo(owner.project.buses[static_cast<std::size_t>(other)], owner.selected))
                add(routesIn, other, owner.selected, busName(owner.project, other) + L" \u00b7 " + routeDescription(*send), false);
            if (const auto* send = routeTo(settings(), other))
                add(routesOut, owner.selected, other, busName(owner.project, other) + L" \u00b7 " + routeDescription(*send), !send->sidechain);
        }
        destination.setSelectedId(previous, noNotify);
        chooseRoute.setEnabled(destination.getSelectedId() > 0);
        incoming.setText("Incoming (" + juce::String(static_cast<int>(routesIn.size())) + ")", noNotify);
        outgoing.setText("Outgoing (" + juce::String(static_cast<int>(routesOut.size())) + ")", noNotify);
    }

    void paint(juce::Graphics& g) override
    {
        const auto& theme = workspace::colours(*this);
        g.fillAll(theme.panel);
        g.setColour(theme.line);
        g.drawVerticalLine(0, 0.0f, static_cast<float>(getHeight()));
    }

    void resized() override
    {
        const bool effects = page == Page::effects;
        const bool track = page == Page::track;
        const bool routing = page == Page::routing;
        const bool outbound = routing && owner.selected != 0;
        auto area = getLocalBounds().reduced(6, 2);
        auto header = area.removeFromTop(28);
        if (back.isVisible())
            back.setBounds(header.removeFromRight(108));
        heading.setBounds(header);
        auto tabs = area.removeFromTop(27);
        const auto tabWidth = tabs.getWidth() / 3;
        effectsTab.setBounds(tabs.removeFromLeft(tabWidth).reduced(1, 0));
        trackTab.setBounds(tabs.removeFromLeft(tabWidth).reduced(1, 0));
        routingTab.setBounds(tabs.reduced(1, 0));
        effectsTab.setToggleState(effects, noNotify);
        trackTab.setToggleState(track, noNotify);
        routingTab.setToggleState(routing, noNotify);
        view.setBounds(area);

        const auto& slots = settings().effects;
        const auto compressorCount = std::count_if(slots.begin(), slots.end(), [](const auto& slot)
        { return slot.kind == ProcessorKind::compressor; });
        const auto effectsHeight = 10 + (maxEffects + 1) * 28 + static_cast<int>(compressorCount) * 26;
        const auto routesHeight = 10 + 28 * (1 + (outbound ? 2 : 0) + static_cast<int>(routesIn.size() + routesOut.size()));
        fillViewport(content, view, 258, effects ? effectsHeight : track ? 616 : routesHeight);
        auto panel = content.getLocalBounds().reduced(5, 5);

        addEffect.setVisible(effects);
        rackBypass.setVisible(effects);
        if (effects)
        {
            auto bar = panel.removeFromTop(28);
            addEffect.setBounds(bar.removeFromLeft(100).reduced(1, 2));
            rackBypass.setBounds(bar.removeFromRight(145));
        }
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            auto& row = rows[i];
            const auto filled = effects && i < slots.size();
            const auto keyed = filled && slots[i].kind == ProcessorKind::compressor;
            row.name.setVisible(effects);
            row.mix.setVisible(filled);
            row.bypass.setVisible(filled);
            row.detector.setVisible(keyed);
            if (effects)
            {
                auto bar = panel.removeFromTop(28);
                if (filled)
                {
                    row.mix.setBounds(bar.removeFromRight(96));
                    row.bypass.setBounds(bar.removeFromRight(63));
                }
                row.name.setBounds(bar.reduced(1, 2));
                if (keyed)
                    row.detector.setBounds(panel.removeFromTop(26).reduced(2, 2));
            }
        }
        for (auto* control : std::initializer_list<juce::Component*> {
                 &inputSectionLabel, &inputLabel, &inputBox, &pickupLabel, &pickupBox,
                 &monitorLabel, &monitorBox, &alwaysMeterToggle, &idcLabel, &idcSlider,
                 &polarity, &swap, &panLawLabel, &panLaw, &widthLabel, &width, &eqLabel, &resetEQ })
            control->setVisible(track);
        for (std::size_t i = 0; i < eqSliders.size(); ++i)
        {
            eqSliders[i].setVisible(track);
            eqLabels[i].setVisible(track);
        }
        for (auto& label : bandLabels)
            label.setVisible(track);
        if (track)
        {
            inputSectionLabel.setBounds(panel.removeFromTop(24));
            auto rowInput = panel.removeFromTop(28);
            inputLabel.setBounds(rowInput.removeFromLeft(96));
            inputBox.setBounds(rowInput.reduced(1, 2));
            auto rowPickup = panel.removeFromTop(28);
            pickupLabel.setBounds(rowPickup.removeFromLeft(96));
            pickupBox.setBounds(rowPickup.reduced(1, 2));
            auto rowMonitor = panel.removeFromTop(28);
            monitorLabel.setBounds(rowMonitor.removeFromLeft(96));
            monitorBox.setBounds(rowMonitor.reduced(1, 2));
            alwaysMeterToggle.setBounds(panel.removeFromTop(26));
            auto rowIdc = panel.removeFromTop(28);
            idcLabel.setBounds(rowIdc.removeFromLeft(88));
            idcSlider.setBounds(rowIdc);
            panel.removeFromTop(8);

            auto input = panel.removeFromTop(28);
            polarity.setBounds(input.removeFromLeft(128));
            swap.setBounds(input);
            auto pan = panel.removeFromTop(28);
            panLawLabel.setBounds(pan.removeFromLeft(88));
            panLaw.setBounds(pan.reduced(1, 2));
            auto stereo = panel.removeFromTop(28);
            widthLabel.setBounds(stereo.removeFromLeft(88));
            width.setBounds(stereo);
            panel.removeFromTop(7);
            auto eqHeader = panel.removeFromTop(28);
            resetEQ.setBounds(eqHeader.removeFromRight(94).reduced(1, 2));
            eqLabel.setBounds(eqHeader);
            for (std::size_t i = 0; i < eqSliders.size(); ++i)
            {
                if (i % 3 == 0)
                    bandLabels[i / 3].setBounds(panel.removeFromTop(20));
                auto line = panel.removeFromTop(24);
                eqLabels[i].setBounds(line.removeFromLeft(68));
                eqSliders[i].setBounds(line);
            }
        }
        incoming.setVisible(routing);
        outgoing.setVisible(outbound);
        destination.setVisible(outbound);
        chooseRoute.setVisible(outbound);
        if (outbound)
        {
            outgoing.setBounds(panel.removeFromTop(28));
            auto line = panel.removeFromTop(28);
            chooseRoute.setBounds(line.removeFromRight(76).reduced(1, 2));
            destination.setBounds(line.reduced(1, 2));
        }
        for (auto& button : routesOut)
        {
            button->setVisible(outbound);
            if (outbound) button->setBounds(panel.removeFromTop(28).reduced(1, 2));
        }
        if (routing) incoming.setBounds(panel.removeFromTop(28));
        for (auto& button : routesIn)
        {
            button->setVisible(routing);
            if (routing) button->setBounds(panel.removeFromTop(28).reduced(1, 2));
        }
    }

    struct SlotRow
    {
        juce::TextButton name;
        juce::ToggleButton bypass { "Bypass" };
        juce::Slider mix;
        juce::ComboBox detector;
    };

    MixerComponent& owner;
    Page page { Page::effects };
    ContentPane content;
    std::vector<std::pair<juce::Component*, std::unique_ptr<RightClickAutoHook>>> autoHooks, routeHooks;
    juce::Viewport view;
    juce::Label heading, panLawLabel { {}, "Pan law" }, widthLabel { {}, "Stereo width" }, eqLabel { {}, "Track EQ" };
    juce::Label inputSectionLabel { {}, "Audio Input & Recording" }, inputLabel { {}, "Audio input" },
                pickupLabel { {}, "Recording pickup" }, monitorLabel { {}, "Software monitor" }, idcLabel { {}, "Manual IDC" };
    juce::Label incoming, outgoing;
    juce::TextButton back { "Back to Mixer" };
    WorkspaceIconButton effectsTab { "Effects", WorkspaceIconButton::Icon::effects },
                        trackTab { "Track", WorkspaceIconButton::Icon::track },
                        routingTab { "Routing", WorkspaceIconButton::Icon::routing };
    juce::TextButton addEffect { "+ Effect" }, resetEQ { "Reset EQ" }, chooseRoute { L"Route\u2026" };
    juce::ToggleButton rackBypass { "Bypass FX rack" }, polarity { "Invert polarity" }, swap { "Swap L/R" },
                       alwaysMeterToggle { "Always meter external input" };
    juce::ComboBox panLaw, destination, inputBox, pickupBox, monitorBox;
    juce::Slider width, idcSlider;
    std::array<SlotRow, maxEffects> rows;
    std::array<juce::Slider, 9> eqSliders;
    std::array<juce::Label, 9> eqLabels;
    std::array<juce::Label, 3> bandLabels;
    std::vector<std::unique_ptr<juce::TextButton>> routesIn, routesOut;
    static constexpr std::array bandNames { "Low shelf", "Mid bell", "High shelf" };
};

void MixerComponent::StripContainer::paint(juce::Graphics& g)
{
    g.fillAll(workspace::colours(*this).canvas);
}

MixerComponent::MixerComponent(Project& state, Sequencer& source) : project(state), sequencer(source)
{
    setOpaque(true);
    stripView.setViewedComponent(&stripContents, false);
    stripView.setScrollBarThickness(10);
    addAndMakeVisible(stripView);
    inspector = std::make_unique<Inspector>(*this);
    addAndMakeVisible(*inspector);
    refresh();
}

MixerComponent::~MixerComponent() { stripView.setViewedComponent(nullptr, false); }

void MixerComponent::bindSlider(juce::Slider& slider, std::function<bool(float)> set, bool isBusMix)
{
    slider.onDragStart = [this, &slider] { dragging = &slider; dragChanged = false; };
    slider.onValueChange = [this, &slider, set = std::move(set), isBusMix]
    {
        if (!set(static_cast<float>(slider.getValue())))
            return;
        if (dragging == &slider)
        {
            dragChanged = true;
            if (isBusMix && onLiveMixEdit)
            {
                onLiveMixEdit();
                return;
            }
        }
        if (onEdit) onEdit(dragging != &slider);
    };
    slider.onDragEnd = [this, &slider]
    {
        if (dragging != &slider)
            return;
        dragging = nullptr;
        if (std::exchange(dragChanged, false) && onEdit)
            onEdit(true);
    };
}

void MixerComponent::select(int index)
{
    if (isEditing())
        return;
    if (selected != index)
    {
        selected = index;
        inspector->view.setViewPosition(0, 0);
    }
    narrowInspector = true;
    refresh();
}

void MixerComponent::revealLastInsert()
{
    select(static_cast<int>(tracks.size()) - 1);
    narrowInspector = false;
    resized();
    stripView.setViewPosition(stripContents.getWidth() - stripView.getMaximumVisibleWidth(), 0);
}

void MixerComponent::invalidateMenus(bool newProject)
{
    ++menuEpoch;
    if (newProject)
    {
        dragging = nullptr;
        dragChanged = false;
        solo.reset();
        selected = 0;
        narrowInspector = false;
        inspector->show(Inspector::Page::effects);
        stripView.setViewPosition(0, 0);
        inspector->view.setViewPosition(0, 0);
    }
    for (auto& strip : tracks)
        strip->meterView.resetHold();
}

void MixerComponent::syncInspector()
{
    if (inspector)
        inspector->syncControls();
}

void MixerComponent::toggleSolo(int index)
{
    solo.flip(static_cast<std::size_t>(index));
    tracks[static_cast<std::size_t>(index)]->sync();
    if (onSoloChange) onSoloChange();
}

void MixerComponent::clearSolo()
{
    if (solo.none())
        return;
    solo.reset();
    for (auto& track : tracks)
        track->sync();
    if (onSoloChange) onSoloChange();
}

void MixerComponent::setAvailableInputs(std::vector<AudioInputChannelInfo> inputs)
{
    availableInputs = std::move(inputs);
    for (auto& track : tracks)
        track->sync();
    inspector->syncControls();
}

void MixerComponent::setSampleRate(double rate) noexcept
{
    if (rate > 0.0)
        sampleRate = rate;
    if (inspector)
        inspector->syncControls();
}

void MixerComponent::setRecordingLocked(bool locked)
{
    if (std::exchange(recordingLocked, locked) == locked)
        return;
    for (auto& track : tracks)
        track->sync();
    inspector->syncControls();
}

void MixerComponent::refresh()
{
    selected = std::clamp(selected, 0, static_cast<int>(project.buses.size()) - 1);
    for (auto i = project.buses.size(); i < solo.size(); ++i)
        solo.reset(i);
    while (tracks.size() > project.buses.size())
        tracks.pop_back();
    while (tracks.size() < project.buses.size())
        stripContents.addAndMakeVisible(*tracks.emplace_back(std::make_unique<Strip>(*this, static_cast<int>(tracks.size()))));
    for (auto& track : tracks)
        track->sync();
    inspector->syncControls();
    inspector->syncRoutes();
    resized();
}

void MixerComponent::refreshMeters()
{
    if (!stripView.isShowing())
        return;
    const auto visible = stripView.getViewArea();
    for (auto& track : tracks)
    {
        if (!visible.intersects(track->getBounds()))
            continue;
        const auto peaks = track->meterView.currentPeaks();
        const bool peakChanged = std::abs(peaks.left - track->meterView.lastPaintedPeak.left) > 1.0e-4f
            || std::abs(peaks.right - track->meterView.lastPaintedPeak.right) > 1.0e-4f;
        if (peakChanged || track->meterView.lastHoldActive)
            track->meterView.repaint();
    }
}

void MixerComponent::animateTarget(const AutomationTarget& target)
{
    if (target.domain != AutomationDomain::bus && target.domain != AutomationDomain::busEffect)
        return;
    flashState.trigger(target);
    repaintAutomationIndicators();
    juce::Timer::callAfterDelay(780, [safe = SafePointer(this)]
    {
        if (safe)
            safe->repaintAutomationIndicators();
    });
}

void MixerComponent::repaintAutomationIndicators()
{
    if (stripView.isShowing())
    {
        const auto visible = stripView.getViewArea();
        for (auto& track : tracks)
            if (visible.intersects(track->getBounds()))
                track->repaint();
    }
    if (inspector && inspector->isVisible())
        inspector->content.repaint();
}

void MixerComponent::refreshEffects()
{
    inspector->syncControls();
    inspector->resized();
}

void MixerComponent::showRoutes(int source, int destination, juce::Component& anchor)
{
    if (source <= 0 || source == destination)
        return;
    const auto* current = routeTo(project.buses[static_cast<std::size_t>(source)], destination);
    juce::PopupMenu menu;
    menu.addSectionHeader(busName(project, source) + " to " + busName(project, destination));
    menu.addItem(1, "Route at unity", true, current != nullptr && !current->sidechain);
    menu.addItem(2, "Route only to this track");
    menu.addItem(3, "Sidechain to this track", true, current != nullptr && current->sidechain);
    menu.addItem(4, L"Send level\u2026", current != nullptr && !current->sidechain);
    menu.addItem(5, "Remove route", current != nullptr);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe = SafePointer(this), source, destination, epoch = menuEpoch](int id)
        {
            if (!safe || safe->menuEpoch != epoch)
                return;
            switch (id)
            {
                case 1: safe->changeRoute(source, destination, RouteEdit::route); break;
                case 2: safe->changeRoute(source, destination, RouteEdit::routeOnly); break;
                case 3: safe->changeRoute(source, destination, RouteEdit::sidechain); break;
                case 4: safe->editSend(source, destination); break;
                case 5: safe->changeRoute(source, destination, RouteEdit::remove); break;
                default: break;
            }
        });
}

void MixerComponent::changeRoute(int source, int destination, RouteEdit edit, float gain)
{
    const auto result = editRoute(project.buses, source, destination, edit, gain);
    if (result == RouteResult::changed)
    {
        refresh();
        if (onEdit) onEdit(true);
    }
    else if (result == RouteResult::feedback && onStatus)
        onStatus("That route would create a feedback loop.");
}

void MixerComponent::showStripNameMenu(int busIndex, juce::Component& anchor)
{
    if (!juce::isPositiveAndBelow(busIndex, static_cast<int>(project.buses.size())))
        return;
    const auto& bus = project.buses[static_cast<std::size_t>(busIndex)];
    juce::PopupMenu menu;
    menu.addItem(1, "Rename track...");
    menu.addItem(2, "Reset name", bus.customName);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe = SafePointer(this), busIndex, epoch = menuEpoch](int choice)
        {
            if (!safe || safe->menuEpoch != epoch || choice == 0)
                return;
            if (!juce::isPositiveAndBelow(busIndex, static_cast<int>(safe->project.buses.size())))
                return;
            if (choice == 1)
            {
                safe->promptRenameBus(busIndex);
            }
            else if (choice == 2)
            {
                auto& targetBus = safe->project.buses[static_cast<std::size_t>(busIndex)];
                targetBus.customName = false;
                targetBus.name.clear();
                safe->project.syncAutoBusName(busIndex);
                safe->refresh();
                if (safe->onBusNameChanged) safe->onBusNameChanged();
                if (safe->onEdit) safe->onEdit(true);
            }
        });
}

void MixerComponent::promptRenameBus(int busIndex)
{
    if (!juce::isPositiveAndBelow(busIndex, static_cast<int>(project.buses.size())))
        return;
    auto* dialog = new juce::AlertWindow("Rename Mixer Track",
                                         "Enter a name for " + busName(project, busIndex) + " (leave blank to reset).",
                                         juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor("name", project.buses[static_cast<std::size_t>(busIndex)].name, "Track name");
    dialog->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe = SafePointer(this), dialog, busIndex, epoch = menuEpoch](int result)
        {
            if (!safe || result != 1 || safe->menuEpoch != epoch)
                return;
            if (!juce::isPositiveAndBelow(busIndex, static_cast<int>(safe->project.buses.size())))
                return;
            const auto trimmed = dialog->getTextEditorContents("name").trim().substring(0, 80);
            auto& bus = safe->project.buses[static_cast<std::size_t>(busIndex)];
            if (trimmed.isNotEmpty())
            {
                bus.name = trimmed;
                bus.customName = true;
            }
            else
            {
                bus.customName = false;
                bus.name.clear();
                safe->project.syncAutoBusName(busIndex);
            }
            safe->refresh();
            if (safe->onBusNameChanged) safe->onBusNameChanged();
            if (safe->onEdit) safe->onEdit(true);
        }), true);
}

void MixerComponent::editSend(int source, int destination)
{
    const auto* send = routeTo(project.buses[static_cast<std::size_t>(source)], destination);
    if (send == nullptr || send->sidechain)
        return;
    auto* dialog = new juce::AlertWindow(busName(project, source) + " to " + busName(project, destination),
                                         "Enter a send level from above 0% to 125%.", juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor("gain", juce::String(send->gain * 100.0f, 2));
    dialog->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe = SafePointer(this), dialog, source, destination, epoch = menuEpoch](int result)
        {
            if (!safe || result != 1 || safe->menuEpoch != epoch)
                return;
            const auto entry = dialog->getTextEditorContents("gain").trim();
            const auto gain = entry.getFloatValue() / 100.0f;
            if (!entry.containsAnyOf("0123456789") || !entry.containsOnly("0123456789.")
                || entry.retainCharacters(".").length() > 1 || !std::isfinite(gain) || gain <= 0.0f || gain > 1.25f)
            {
                if (safe->onStatus) safe->onStatus("Enter a send level from above 0% to 125%.");
                return;
            }
            safe->changeRoute(source, destination, RouteEdit::route, gain);
        }), true);
}

void MixerComponent::paint(juce::Graphics& g)
{
    g.fillAll(workspace::colours(*this).canvas);
}

bool MixerComponent::isInterestedInDragSource(const SourceDetails& details)
{
    return details.description.toString().startsWith("musika-effect:");
}

void MixerComponent::itemDropped(const SourceDetails& details)
{
    const auto desc = details.description.toString();
    if (!desc.startsWith("musika-effect:") || !onDropEffect)
        return;

    int targetBus = selected;
    if (stripView.isVisible() && stripView.getBounds().contains(details.localPosition))
    {
        const int contentX = details.localPosition.x - stripView.getX() + stripView.getViewPositionX() - 4;
        const int idx = contentX / stripWidth;
        if (juce::isPositiveAndBelow(idx, static_cast<int>(project.buses.size())))
            targetBus = idx;
    }

    select(targetBus);
    onDropEffect(targetBus, desc.fromFirstOccurrenceOf("musika-effect:", false, false));
}

void MixerComponent::resized()
{
    auto area = getLocalBounds();
    const auto wide = area.getWidth() >= wideLayout;
    inspector->back.setVisible(!wide);
    inspector->setVisible(wide || narrowInspector);
    stripView.setVisible(wide || !narrowInspector);
    if (wide)
        inspector->setBounds(area.removeFromRight(inspectorWidth));
    else if (narrowInspector)
        inspector->setBounds(area);
    if (inspector->isVisible())
        inspector->resized();
    if (!stripView.isVisible())
        return;
    stripView.setBounds(area);
    fillViewport(stripContents, stripView, 8 + static_cast<int>(tracks.size()) * stripWidth, 184);
    auto row = stripContents.getLocalBounds().reduced(4, 3);
    for (auto& track : tracks)
        track->setBounds(row.removeFromLeft(stripWidth).reduced(3, 0));
}
}
