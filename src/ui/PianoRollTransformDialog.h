// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "PianoRollComponent.h"
#include "WorkspaceTheme.h"
#include "../engine/MidiScale.h"
#include "../engine/PianoRollTransforms.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <memory>
#include <vector>

namespace musika::ui
{
inline void showPianoRollTransformDialog(PianoRollComponent& piano,
                                         PianoRollComponent::Transform kind,
                                         juce::Component* targetComponent)
{
    auto* list = piano.activeNotes();
    if (list == nullptr || list->empty() || piano.isEditing())
        return;

    struct TransformPanel final : juce::Component
    {
        TransformPanel(PianoRollComponent& ed, PianoRollComponent::Transform k)
            : editor(ed), transformKind(k), originalNotes(*ed.activeNotes()),
              originalSelection(ed.activeSelection())
        {
            title.setFont(workspace::font(14.0f, juce::Font::bold));
            addAndMakeVisible(title);

            applyButton.setComponentID("primary");
            applyButton.onClick = [this]
            {
                applied = true;
                editor.commitExternalEdit();
                if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                    box->dismiss();
            };
            cancelButton.onClick = [this]
            {
                revert();
                if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                    box->dismiss();
            };
            resetButton.onClick = [this] { resetDefaults(); };
            addAndMakeVisible(resetButton);
            addAndMakeVisible(cancelButton);
            addAndMakeVisible(applyButton);

            buildControls();
            updatePreview();
        }

        ~TransformPanel() override
        {
            if (!applied)
                revert();
        }

        void revert()
        {
            editor.restorePreviewState(originalNotes, originalSelection);
        }

        void addRowSlider(const juce::String& name, double minV, double maxV, double step, double initVal,
                          std::function<void(double)> onChange, const juce::String& suffix = {})
        {
            auto l = std::make_unique<juce::Label>("", name);
            l->setFont(workspace::font(11.5f));
            auto s = std::make_unique<juce::Slider>();
            s->setSliderStyle(juce::Slider::LinearHorizontal);
            s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 58, 19);
            s->setRange(minV, maxV, step);
            s->setValue(initVal, juce::dontSendNotification);
            if (suffix.isNotEmpty())
                s->setTextValueSuffix(suffix);
            s->onValueChange = [this, raw = s.get(), cb = std::move(onChange)]
            {
                cb(raw->getValue());
                updatePreview();
            };
            addAndMakeVisible(*l);
            addAndMakeVisible(*s);
            rows.push_back({ l.get(), s.get(), nullptr });
            labels.push_back(std::move(l));
            sliders.push_back(std::move(s));
        }

        void addRowCombo(const juce::String& name, const juce::StringArray& items, int initIdx,
                         std::function<void(int)> onChange)
        {
            auto l = std::make_unique<juce::Label>("", name);
            l->setFont(workspace::font(11.5f));
            auto c = std::make_unique<juce::ComboBox>();
            for (int i = 0; i < items.size(); ++i)
                c->addItem(items[i], i + 1);
            c->setSelectedItemIndex(std::clamp(initIdx, 0, std::max(0, items.size() - 1)), juce::dontSendNotification);
            c->onChange = [this, raw = c.get(), cb = std::move(onChange)]
            {
                cb(raw->getSelectedItemIndex());
                updatePreview();
            };
            addAndMakeVisible(*l);
            addAndMakeVisible(*c);
            rows.push_back({ l.get(), c.get(), nullptr });
            labels.push_back(std::move(l));
            combos.push_back(std::move(c));
        }

        void addRowToggle(const juce::String& name, bool initVal, std::function<void(bool)> onChange)
        {
            auto t = std::make_unique<juce::ToggleButton>(name);
            t->setToggleState(initVal, juce::dontSendNotification);
            t->onClick = [this, raw = t.get(), cb = std::move(onChange)]
            {
                cb(raw->getToggleState());
                updatePreview();
            };
            addAndMakeVisible(*t);
            rows.push_back({ nullptr, nullptr, t.get() });
            toggles.push_back(std::move(t));
        }

        void addActionButton(const juce::String& name, std::function<void()> onClick)
        {
            auto b = std::make_unique<juce::TextButton>(name);
            b->onClick = [this, cb = std::move(onClick)]
            {
                cb();
                updatePreview();
            };
            addAndMakeVisible(*b);
            rows.push_back({ nullptr, b.get(), nullptr });
            extraButtons.push_back(std::move(b));
        }

        void buildControls()
        {
            using T = PianoRollComponent::Transform;
            using namespace engine;
            using namespace engine::transforms;

            static const juce::StringArray stepNames { "1/64", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4", "1/2", "Bar" };
            static constexpr std::array<Tick, 9> stepValues {{
                ticksPerBeat / 16, ticksPerBeat / 8, ticksPerBeat / 6, ticksPerStep,
                ticksPerBeat / 3, ticksPerBeat / 2, ticksPerBeat, ticksPerBeat * 2, ticksPerBar
            }};
            static const juce::StringArray rootNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

            switch (transformKind)
            {
                case T::arpeggiate:
                {
                    title.setText("Arpeggiator", juce::dontSendNotification);
                    arpParams.stepTicks = std::max<Tick>(ticksPerBeat / 8, editor.snap);
                    addRowCombo("Direction", { "Up", "Down", "Up-Down", "Down-Up", "Random" }, 0,
                                [this](int idx) { arpParams.direction = static_cast<ArpParams::Direction>(idx); });
                    addRowCombo("Pattern Mode", { "Chord Tones", "Triad", "7th Chord", "Octaves", "Scale Run" }, 0,
                                [this](int idx) { arpParams.mode = static_cast<ArpParams::Mode>(idx); });
                    int stepIdx = 3;
                    for (int i = 0; i < static_cast<int>(stepValues.size()); ++i)
                        if (stepValues[static_cast<std::size_t>(i)] == arpParams.stepTicks)
                            stepIdx = i;
                    addRowCombo("Step Size", stepNames, stepIdx,
                                [this](int idx) { arpParams.stepTicks = stepValues[static_cast<std::size_t>(std::clamp(idx, 0, 8))]; });
                    addRowSlider("Octaves", 1, 4, 1, arpParams.octaveRange,
                                 [this](double v) { arpParams.octaveRange = static_cast<int>(v); });
                    addRowSlider("Gate", 10, 100, 1, arpParams.gate * 100.0,
                                 [this](double v) { arpParams.gate = static_cast<float>(v * 0.01); }, "%");
                    addRowSlider("Swing", 0, 75, 1, arpParams.swing * 100.0,
                                 [this](double v) { arpParams.swing = static_cast<float>(v * 0.01); }, "%");
                    addActionButton("Re-roll Random Seed", [this] { arpParams.seed += 97u; });
                    break;
                }
                case T::quantize:
                {
                    title.setText("Quantize", juce::dontSendNotification);
                    quantizeParams.snapTicks = std::max<Tick>(ticksPerBeat / 16, editor.snap);
                    int stepIdx = 3;
                    for (int i = 0; i < static_cast<int>(stepValues.size()); ++i)
                        if (stepValues[static_cast<std::size_t>(i)] == quantizeParams.snapTicks)
                            stepIdx = i;
                    addRowCombo("Grid", stepNames, stepIdx,
                                [this](int idx) { quantizeParams.snapTicks = stepValues[static_cast<std::size_t>(std::clamp(idx, 0, 8))]; });
                    addRowSlider("Strength", 0, 100, 1, 100,
                                 [this](double v) { quantizeParams.strength = static_cast<float>(v * 0.01); }, "%");
                    addRowSlider("Swing", 0, 75, 1, 0,
                                 [this](double v) { quantizeParams.swing = static_cast<float>(v * 0.01); }, "%");
                    addRowToggle("Quantize Start Times", true,
                                 [this](bool on) { quantizeParams.quantizeStart = on; });
                    addRowToggle("Quantize Durations", true,
                                 [this](bool on) { quantizeParams.quantizeDuration = on; });
                    break;
                }
                case T::strumize:
                {
                    title.setText("Strumizer", juce::dontSendNotification);
                    addRowCombo("Direction", { "Up (Low to High)", "Down (High to Low)", "Alternate" }, 0,
                                [this](int idx) { strumParams.direction = static_cast<StrumParams::Direction>(idx); });
                    addRowSlider("Time Spread", 5, ticksPerBeat, 5, strumParams.offsetTicks,
                                 [this](double v) { strumParams.offsetTicks = static_cast<Tick>(v); }, " t");
                    addRowSlider("Tension", -100, 100, 1, 0,
                                 [this](double v) { strumParams.tension = static_cast<float>(v * 0.01); }, "%");
                    addRowSlider("Vel Ramp", -50, 50, 1, strumParams.velocityRamp * 100.0,
                                 [this](double v) { strumParams.velocityRamp = static_cast<float>(v * 0.01); }, "%");
                    addRowToggle("Preserve Chord End Times", true,
                                 [this](bool on) { strumParams.preserveEnds = on; });
                    break;
                }
                case T::chop:
                {
                    title.setText("Chopper", juce::dontSendNotification);
                    addRowCombo("Division", stepNames, 1,
                                [this](int idx) { chopParams.sliceTicks = stepValues[static_cast<std::size_t>(std::clamp(idx, 0, 8))]; });
                    addRowSlider("Acceleration", 50, 200, 1, 100,
                                 [this](double v) { chopParams.acceleration = static_cast<float>(v * 0.01); }, "%");
                    addRowSlider("Gate", 15, 100, 1, 100,
                                 [this](double v) { chopParams.gate = static_cast<float>(v * 0.01); }, "%");
                    addRowSlider("Vel Ramp", -80, 80, 1, 35,
                                 [this](double v) { chopParams.velocityRamp = static_cast<float>(v * 0.01); }, "%");
                    addRowSlider("Pan Spread", 0, 100, 1, 25,
                                 [this](double v) { chopParams.panSpread = static_cast<float>(v * 0.01); }, "%");
                    break;
                }
                case T::randomize:
                {
                    title.setText("Randomizer", juce::dontSendNotification);
                    addRowSlider("Velocity", 0, 100, 1, 15,
                                 [this](double v) { randParams.velocityAmount = static_cast<float>(v * 0.01); }, "%");
                    addRowSlider("Pan", 0, 100, 1, 20,
                                 [this](double v) { randParams.panAmount = static_cast<float>(v * 0.01); }, "%");
                    addRowSlider("Mod X", 0, 100, 1, 15,
                                 [this](double v) { randParams.modXAmount = static_cast<float>(v * 0.01); }, "%");
                    addRowSlider("Mod Y", 0, 100, 1, 0,
                                 [this](double v) { randParams.modYAmount = static_cast<float>(v * 0.01); }, "%");
                    addRowSlider("Timing", 0, ticksPerStep / 2, 1, 0,
                                 [this](double v) { randParams.timingJitter = static_cast<Tick>(v); }, " t");
                    addRowSlider("Pitch", 0, 12, 1, 0,
                                 [this](double v) { randParams.pitchRange = static_cast<int>(v); }, " st");
                    addRowToggle("Lock Random Pitch to Scale", true,
                                 [this](bool on) { randParams.scaleLock = on; });
                    addActionButton("Re-roll Seed", [this] { randParams.seed += 313u; });
                    break;
                }
                case T::flipVertical:
                {
                    title.setText("Flip Score", juce::dontSendNotification);
                    addRowToggle("Flip Vertically (Pitch)", true,
                                 [this](bool on) { flipParams.vertical = on; });
                    addRowToggle("Flip Horizontally (Time)", false,
                                 [this](bool on) { flipParams.horizontal = on; });
                    addRowToggle("Preserve Active Scale", true,
                                 [this](bool on) { flipParams.preserveScale = on; });
                    addRowSlider("Custom Pivot (-1=Auto)", -1, 127, 1, -1,
                                 [this](double v) { flipParams.customPivot = static_cast<int>(v); });
                    break;
                }
                case T::legato:
                {
                    title.setText("Legato / Articulate", juce::dontSendNotification);
                    addRowSlider("Gap / Overlap", -ticksPerStep / 2, ticksPerStep / 2, 5, 0,
                                 [this](double v) { legatoParams.gapTicks = static_cast<Tick>(v); }, " t");
                    addRowToggle("Preserve Chords", true,
                                 [this](bool on) { legatoParams.preserveChords = on; });
                    addRowToggle("Extend Last Note to Pattern End", false,
                                 [this](bool on) { legatoParams.extendLastToEnd = on; });
                    break;
                }
                case T::limitToScale:
                {
                    title.setText("Limit to Scale & Range", juce::dontSendNotification);
                    limitParams.scaleRoot = editor.scaleRoot;
                    limitParams.scaleMask = editor.scaleMask;
                    addRowCombo("Root", rootNames, limitParams.scaleRoot,
                                [this](int idx) { limitParams.scaleRoot = std::clamp(idx, 0, 11); });
                    juce::StringArray scaleNames;
                    int scaleIdx = 0;
                    for (int i = 0; i < static_cast<int>(midiScales.size()); ++i)
                    {
                        scaleNames.add(midiScales[static_cast<std::size_t>(i)].name);
                        if (midiScales[static_cast<std::size_t>(i)].mask == limitParams.scaleMask)
                            scaleIdx = i;
                    }
                    addRowCombo("Scale", scaleNames, scaleIdx,
                                [this](int idx)
                                {
                                    limitParams.scaleMask = midiScales[static_cast<std::size_t>(std::clamp(idx, 0, static_cast<int>(midiScales.size()) - 1))].mask;
                                });
                    addRowSlider("Min Pitch", 0, 127, 1, 24,
                                 [this](double v) { limitParams.minPitch = static_cast<int>(v); });
                    addRowSlider("Max Pitch", 0, 127, 1, 108,
                                 [this](double v) { limitParams.maxPitch = static_cast<int>(v); });
                    limitParams.minPitch = 24;
                    limitParams.maxPitch = 108;
                    addRowToggle("Wrap Out-of-Range by Octaves", true,
                                 [this](bool on) { limitParams.wrapOctaves = on; });
                    break;
                }
            }

            setSize(330, 68 + static_cast<int>(rows.size()) * 28);
        }

        void resetDefaults()
        {
            arpParams = {};
            quantizeParams = {};
            strumParams = {};
            chopParams = {};
            randParams = {};
            flipParams = {};
            legatoParams = {};
            limitParams = {};
            rows.clear();
            labels.clear();
            sliders.clear();
            combos.clear();
            toggles.clear();
            extraButtons.clear();
            buildControls();
            resized();
            updatePreview();
        }

        void updatePreview()
        {
            auto preview = originalNotes;
            using T = PianoRollComponent::Transform;
            const auto len = editor.patternLength();
            bool clearsSelection = false;
            switch (transformKind)
            {
                case T::arpeggiate:
                    engine::transforms::arpeggiate(preview, originalSelection, arpParams, editor.scaleRoot, editor.scaleMask, len);
                    clearsSelection = true;
                    break;
                case T::quantize:
                    engine::transforms::quantize(preview, originalSelection, quantizeParams, len);
                    break;
                case T::strumize:
                    engine::transforms::strumize(preview, originalSelection, strumParams, len);
                    break;
                case T::chop:
                    engine::transforms::chop(preview, originalSelection, chopParams);
                    clearsSelection = true;
                    break;
                case T::randomize:
                    engine::transforms::randomize(preview, originalSelection, randParams, editor.scaleRoot, editor.scaleMask, len);
                    break;
                case T::flipVertical:
                    engine::transforms::flip(preview, originalSelection, flipParams, editor.scaleRoot, editor.scaleMask, len);
                    break;
                case T::legato:
                    engine::transforms::legato(preview, originalSelection, legatoParams, len);
                    break;
                case T::limitToScale:
                    engine::transforms::limitToScale(preview, originalSelection, limitParams);
                    break;
            }
            editor.restorePreviewState(preview, clearsSelection ? std::vector<int> {} : originalSelection);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced(10);
            title.setBounds(area.removeFromTop(22));
            area.removeFromTop(6);
            for (const auto& r : rows)
            {
                auto line = area.removeFromTop(26);
                if (r.toggle != nullptr)
                {
                    r.toggle->setBounds(line);
                }
                else if (r.label != nullptr && r.control != nullptr)
                {
                    r.label->setBounds(line.removeFromLeft(96));
                    r.control->setBounds(line);
                }
                else if (r.control != nullptr)
                {
                    r.control->setBounds(line);
                }
                area.removeFromTop(2);
            }
            auto footer = area.removeFromBottom(26);
            resetButton.setBounds(footer.removeFromLeft(66));
            applyButton.setBounds(footer.removeFromRight(72));
            footer.removeFromRight(6);
            cancelButton.setBounds(footer.removeFromRight(72));
        }

        struct Row
        {
            juce::Label* label {};
            juce::Component* control {};
            juce::ToggleButton* toggle {};
        };

        PianoRollComponent& editor;
        PianoRollComponent::Transform transformKind;
        std::vector<engine::MidiNoteEvent> originalNotes;
        std::vector<int> originalSelection;
        bool applied { false };

        engine::transforms::ArpParams arpParams;
        engine::transforms::QuantizeParams quantizeParams;
        engine::transforms::StrumParams strumParams;
        engine::transforms::ChopParams chopParams;
        engine::transforms::RandomizeParams randParams;
        engine::transforms::FlipParams flipParams;
        engine::transforms::LegatoParams legatoParams;
        engine::transforms::LimitParams limitParams;

        juce::Label title;
        juce::TextButton resetButton { "Reset" }, cancelButton { "Cancel" }, applyButton { "Apply" };
        std::vector<Row> rows;
        std::vector<std::unique_ptr<juce::Label>> labels;
        std::vector<std::unique_ptr<juce::Slider>> sliders;
        std::vector<std::unique_ptr<juce::ComboBox>> combos;
        std::vector<std::unique_ptr<juce::ToggleButton>> toggles;
        std::vector<std::unique_ptr<juce::TextButton>> extraButtons;
    };

    auto panel = std::make_unique<TransformPanel>(piano, kind);
    const auto screenArea = targetComponent != nullptr ? targetComponent->getScreenBounds() : piano.getScreenBounds().removeFromTop(24);
    juce::CallOutBox::launchAsynchronously(std::move(panel), screenArea, nullptr);
}
}
