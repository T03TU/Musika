// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "MainWindow.h"
#include "MidiSettingsPanel.h"
#include <algorithm>

namespace musika::ui
{
namespace
{
std::optional<juce::Colour> parseAccent(juce::String value)
{
    value = value.trim().trimCharactersAtStart("#");
    if (value.length() != 6 || !value.containsOnly("0123456789abcdefABCDEF"))
        return std::nullopt;
    return juce::Colour(0xff000000u | static_cast<juce::uint32>(value.getHexValue32()));
}

class BindingButton : public juce::TextButton
{
public:
    std::function<bool(const juce::KeyPress&)> onKey;
    std::function<void()> onFocusLost;

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (onKey && onKey(key))
            return true;
        if (key.isKeyCode(juce::KeyPress::returnKey))
        {
            triggerClick();
            return true;
        }
        return false;
    }

    void focusLost(FocusChangeType cause) override
    {
        juce::TextButton::focusLost(cause);
        if (onFocusLost)
            onFocusLost();
    }
};

class WorkspaceSettingsPanel : public juce::Component
{
public:
    std::function<void(int, std::optional<juce::Colour>)> onAppearanceChanged;
    std::function<void(const ShortcutKeys&)> onShortcutsChanged;
    std::function<void(bool)> onAutoInitializeChanged;

    WorkspaceSettingsPanel(int initialPreset, std::optional<juce::Colour> initialAccent,
                           const ShortcutKeys& initialKeys, bool initialAutoInit)
        : customAccent(initialAccent), keys(initialKeys)
    {
        setLookAndFeel(&theme);
        for (auto* control : std::initializer_list<juce::Component*> {
             &appearanceTitle, &themeLabel, &presets, &accentLabel, &swatch, &accentField, &applyAccent,
             &resetAccent, &autoInitToggle, &shortcutsTitle, &restoreKeys, &message })
            addAndMakeVisible(*control);

        autoInitToggle.setToggleState(initialAutoInit, juce::dontSendNotification);
        autoInitToggle.setTooltip("Record an Initialized Control value when creating or linking an automation clip (disable for 'Don't initialize controls automatically').");
        autoInitToggle.onClick = [this]
        {
            if (onAutoInitializeChanged)
                onAutoInitializeChanged(autoInitToggle.getToggleState());
        };

        appearanceTitle.setFont(workspace::font(19.0f, juce::Font::bold));
        shortcutsTitle.setFont(workspace::font(19.0f, juce::Font::bold));
        for (std::size_t i = 0; i < workspace::names.size(); ++i)
            presets.addItem(workspace::names[i], static_cast<int>(i) + 1);
        presets.setTitle("Theme preset");
        presets.setSelectedItemIndex(initialPreset, juce::dontSendNotification);
        presets.onChange = [this] { updateAppearance(true); };
        accentField.setTitle("Accent colour in hexadecimal");
        accentField.setInputRestrictions(7, "#0123456789abcdefABCDEF");
        applyAccent.onClick = accentField.onReturnKey = [this]
        {
            if (auto next = parseAccent(accentField.getText()))
            {
                customAccent = next;
                updateAppearance(true);
                setMessage("Accent colour applied.");
            }
            else
                setMessage("Enter a six-digit colour such as #71E1C0.");
        };
        resetAccent.onClick = [this]
        {
            customAccent.reset();
            updateAppearance(true);
            setMessage("Preset accent restored.");
        };

        for (std::size_t i = 0; i < bindings.size(); ++i)
        {
            auto& button = bindings[i];
            addAndMakeVisible(labels[i]);
            addAndMakeVisible(button);
            labels[i].setText(shortcutDefinitions[i].label, juce::dontSendNotification);
            button.setTitle(shortcutDefinitions[i].label);
            button.onClick = [this, i]
            {
                bindings[i].grabKeyboardFocus();
                capturing = i;
                refreshBindings();
                setMessage("Press the new shortcut. Esc cancels.");
            };
            button.onKey = [this, i](const juce::KeyPress& key) { return capture(i, key); };
            button.onFocusLost = [this, i]
            {
                if (capturing == i)
                    endCapture("Select a shortcut to change it.");
            };
        }
        restoreKeys.onClick = [this]
        {
            keys = defaultShortcuts();
            endCapture("Default shortcuts restored.");
            if (onShortcutsChanged)
                onShortcutsChanged(keys);
        };

        updateAppearance(false);
        refreshBindings();
        setMessage("Select a shortcut to change it.");
        setSize(640, 594);
    }

    ~WorkspaceSettingsPanel() override
    {
        for (auto& binding : bindings)
            binding.onFocusLost = {};
        setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme.colours().background);
        g.setColour(theme.colours().line);
        g.drawHorizontalLine(139, 18.0f, static_cast<float>(getWidth() - 18));
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(17, 12);
        appearanceTitle.setBounds(area.removeFromTop(33));
        auto row = area.removeFromTop(38).reduced(0, 4);
        themeLabel.setBounds(row.removeFromLeft(53));
        presets.setBounds(row.removeFromLeft(152));
        row.removeFromLeft(20);
        accentLabel.setBounds(row.removeFromLeft(62));
        swatch.setBounds(row.removeFromLeft(26).reduced(4, 6));
        accentField.setBounds(row.removeFromLeft(87).reduced(3, 0));
        applyAccent.setBounds(row.removeFromLeft(72).reduced(3, 0));
        resetAccent.setBounds(row.removeFromLeft(94).reduced(3, 0));
        area.removeFromTop(4);
        autoInitToggle.setBounds(area.removeFromTop(26).reduced(0, 1));
        area.removeFromTop(26);

        auto heading = area.removeFromTop(32);
        restoreKeys.setBounds(heading.removeFromRight(120).reduced(2, 2));
        shortcutsTitle.setBounds(heading);
        message.setBounds(area.removeFromBottom(29));

        constexpr auto rowsPerColumn = (shortcutDefinitions.size() + 1) / 2;
        auto column = area.removeFromLeft((area.getWidth() - 18) / 2);
        area.removeFromLeft(18);
        for (std::size_t i = 0; i < bindings.size(); ++i)
        {
            if (i == rowsPerColumn)
                column = area;
            auto line = column.removeFromTop(30).reduced(0, 2);
            bindings[i].setBounds(line.removeFromRight(129));
            labels[i].setBounds(line);
        }
    }

private:
    bool capture(std::size_t index, const juce::KeyPress& key)
    {
        if (capturing != index)
            return false;
        const auto shortcut = normaliseShortcut(key);
        if (shortcut.isKeyCode(juce::KeyPress::escapeKey))
        {
            endCapture("Shortcut capture cancelled.");
            return true;
        }
        if (!canBindShortcut(shortcut))
        {
            setMessage("Choose a key other than Tab or Esc.");
            return true;
        }
        const auto existing = std::find(keys.begin(), keys.end(), shortcut);
        if (existing != keys.end() && existing != keys.begin() + index)
        {
            setMessage("Already assigned to " + juce::String(shortcutDefinitions[existing - keys.begin()].label) + ". Choose another key.");
            return true;
        }
        keys[index] = shortcut;
        endCapture("Shortcut updated.");
        if (onShortcutsChanged)
            onShortcutsChanged(keys);
        return true;
    }

    void endCapture(const juce::String& text)
    {
        capturing.reset();
        refreshBindings();
        setMessage(text);
    }

    void refreshBindings()
    {
        for (std::size_t i = 0; i < bindings.size(); ++i)
        {
            bindings[i].setToggleState(capturing == i, juce::dontSendNotification);
            bindings[i].setButtonText(capturing == i ? juce::String("Press keys...") : keys[i].getTextDescription());
        }
    }

    void setMessage(const juce::String& text)
    {
        message.setText(text, juce::dontSendNotification);
    }

    void updateAppearance(bool notify)
    {
        const int preset = std::max(0, presets.getSelectedItemIndex());
        theme.apply(preset, customAccent);
        const auto& palette = theme.colours();
        swatch.setColour(juce::Label::backgroundColourId, palette.accent);
        accentField.setText("#" + palette.accent.toDisplayString(false), false);
        message.setColour(juce::Label::textColourId, palette.muted);
        sendLookAndFeelChange();
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
            window->setBackgroundColour(palette.background);
        if (notify && onAppearanceChanged)
            onAppearanceChanged(preset, customAccent);
    }

    WorkspaceTheme theme;
    std::optional<juce::Colour> customAccent;
    ShortcutKeys keys;
    std::optional<std::size_t> capturing;
    juce::Label appearanceTitle { {}, "Appearance" }, shortcutsTitle { {}, "Keyboard shortcuts" };
    juce::Label themeLabel { {}, "Theme" }, accentLabel { {}, "Accent" }, swatch, message;
    juce::ComboBox presets;
    juce::TextEditor accentField;
    juce::TextButton applyAccent { "Apply" }, resetAccent { "Use preset" }, restoreKeys { "Restore defaults" };
    juce::ToggleButton autoInitToggle { "Auto-initialize controls when creating or linking automation" };
    std::array<juce::Label, shortcutDefinitions.size()> labels;
    std::array<BindingButton, shortcutDefinitions.size()> bindings;
};
}

void MainContentComponent::loadWorkspaceSettings()
{
    const auto settings = juce::XmlDocument::parse(libraryConfig().getSiblingFile("workspace.xml"));
    if (settings == nullptr || !settings->hasTagName("workspace"))
        return;

    themePreset = juce::jlimit(0, static_cast<int>(workspace::palettes.size()) - 1, settings->getIntAttribute("theme"));
    customAccent = parseAccent(settings->getStringAttribute("accent"));
    libraryExpanded = settings->getBoolAttribute("library", true);
    libraryWidth = juce::jlimit(220, 380, settings->getIntAttribute("libraryWidth", 276));
    channelExpanded = settings->getBoolAttribute("channel", true);
    if (const auto* layout = settings->getChildByName("layout"))
    {
        if (!editorsWorkspace.restore(*layout))
            editorsWorkspace.reset();
    }
    else
        editorsWorkspace.reset(settings->getBoolAttribute("mixerDock", true));
    noteControlsExpanded = settings->getBoolAttribute("noteLane", true);
    const auto savedVolume = settings->getDoubleAttribute("outputVolume", 100.0);
    if (std::isfinite(savedVolume))
        outputVolume.setValue(savedVolume, juce::dontSendNotification);
    activeNoteControl = settings->getBoolAttribute("notePan")
        ? PianoRollComponent::NoteControl::pan : PianoRollComponent::NoteControl::velocity;
    autoInitializeControls = settings->getBoolAttribute("autoInitializeControls", true);
    project.autoInitializeControls = autoInitializeControls;
    if (const auto* input = settings->getChildByName("midiInput"))
    {
        typingOctave = juce::jlimit(2, 8, input->getIntAttribute("octave", 4));
        typingVelocity = juce::jlimit(1, 127, input->getIntAttribute("velocity", 100));
        quantizeRecording = input->getBoolAttribute("recordQuantize");
        midiRoot = juce::jlimit(0, 11, input->getIntAttribute("scaleRoot"));
        midiScale = juce::jlimit(0, static_cast<int>(engine::midiScales.size()) - 1, input->getIntAttribute("scale"));
        typingLayout = static_cast<TypingLayout>(juce::jlimit(0, static_cast<int>(TypingLayout::pads),
                                                input->getIntAttribute("layout")));
        snapIncoming = input->getBoolAttribute("snapIncoming");
        midiPickup = input->getBoolAttribute("pickup", true);
        juce::StringArray identifiers;
        for (const auto* device : input->getChildWithTagNameIterator("device"))
            if (const auto id = device->getStringAttribute("id"); id.isNotEmpty())
                identifiers.addIfNotAlreadyThere(id);
        audioEngine.getLiveMidi().restoreEnabled(std::move(identifiers));
        for (const auto* link : input->getChildWithTagNameIterator("globalLink"))
        {
            engine::MidiControl control { link->getStringAttribute("device"), link->getIntAttribute("channel"),
                                          link->getIntAttribute("cc", -1) };
            const auto parameter = link->getIntAttribute("parameter", -1);
            if (globalMidiLinks.size() < engine::maxMidiAssignments && control.device.isNotEmpty() && control.device.length() <= 1024
                && control.channel >= 1 && control.channel <= 16 && control.number >= 0 && control.number < 120
                && parameter >= 0 && parameter <= static_cast<int>(engine::MidiParameter::masterGain)
                && std::none_of(globalMidiLinks.begin(), globalMidiLinks.end(), [&](const auto& existing)
                { return existing.control == control; }))
                globalMidiLinks.push_back({ control, static_cast<engine::MidiParameter>(parameter), 0 });
        }
    }

    if (const auto* shortcuts = settings->getChildByName("shortcuts"))
    {
        auto loaded = keyBindings;
        for (std::size_t i = 0; i < loaded.size(); ++i)
        {
            const auto stored = shortcuts->getStringAttribute(shortcutDefinitions[i].preference);
            if (stored.isEmpty())
                continue;
            const auto code = stored.upToFirstOccurrenceOf(",", false, false).getIntValue();
            const auto modifiers = stored.fromFirstOccurrenceOf(",", false, false).getIntValue();
            const juce::KeyPress key(code, juce::ModifierKeys(modifiers & juce::ModifierKeys::allKeyboardModifiers), 0);
            if (canBindShortcut(key))
                loaded[i] = key;
        }
        const auto newDefaults = loaded.begin() + static_cast<std::size_t>(Shortcut::cutNotes);
        for (auto key = loaded.begin(); key != loaded.end(); ++key)
            if (key->isValid() && std::find(loaded.begin(), key, *key) != key)
            {
                if (key < newDefaults)
                    return;
                *key = {};
            }
        keyBindings = loaded;
    }

    if (const auto* metro = settings->getChildByName("metronome"))
    {
        metronomeSettings.enabled = metro->getBoolAttribute("enabled", false);
        metronomeSettings.precountBars = juce::jlimit(0, 2, metro->getIntAttribute("precountBars", 0));
        metronomeSettings.precountOnPlay = metro->getBoolAttribute("precountOnPlay", false);
        const int presetIdx = juce::jlimit(0, 4, metro->getIntAttribute("preset", static_cast<int>(engine::MetronomePreset::tick)));
        metronomeSettings.preset = static_cast<engine::MetronomePreset>(presetIdx);
        metronomeSettings.gainDb = juce::jlimit(-12.0f, 12.0f, static_cast<float>(metro->getDoubleAttribute("gainDb", 0.0)));
        metronomeSettings.previewBus = juce::jlimit(0, engine::maxBusCount - 1, metro->getIntAttribute("previewBus", 0));
        const int num = juce::jlimit(3, 6, metro->getIntAttribute("timeSigNum", 4));
        const int denom = metro->getIntAttribute("timeSigDenom", 4) == 8 ? 8 : 4;
        metronomeSettings.timeSigNum = num;
        metronomeSettings.timeSigDenom = denom;
    }

    if (const auto* audio = settings->getChildByName("audio"))
    {
        const int modeIdx = juce::jlimit(0, 2, audio->getIntAttribute("playbackTrackingMode",
                                         static_cast<int>(engine::PlaybackTrackingMode::hybrid)));
        audioEngine.setPlaybackTrackingMode(static_cast<engine::PlaybackTrackingMode>(modeIdx));
        if (const auto* deviceSetup = audio->getChildByName("DEVICESETUP"))
        {
            auto& dm = audioEngine.getDeviceManager();
            const auto err = dm.initialise(2, 2, deviceSetup, true);
            if (err.isNotEmpty() || dm.getCurrentAudioDevice() == nullptr)
                dm.initialiseWithDefaultDevices(0, 2);
        }
    }

    fileSettings = storage::FileSettings::fromXml(settings->getChildByName("fileSettings"));
    backupScheduler.configure(fileSettings.autosave);
    storage::UserDataLayout::provision(fileSettings.resolvedUserDataFolder());
}

void MainContentComponent::saveWorkspaceSettings()
{
    juce::XmlElement settings("workspace");
    settings.setAttribute("theme", themePreset);
    if (customAccent)
        settings.setAttribute("accent", customAccent->toDisplayString(false));
    settings.setAttribute("library", libraryExpanded);
    settings.setAttribute("libraryWidth", libraryWidth);
    settings.setAttribute("channel", channelExpanded);
    settings.addChildElement(editorsWorkspace.save().release());
    settings.setAttribute("noteLane", noteControlsExpanded);
    settings.setAttribute("notePan", activeNoteControl == PianoRollComponent::NoteControl::pan);
    settings.setAttribute("outputVolume", outputVolume.getValue());
    settings.setAttribute("autoInitializeControls", autoInitializeControls);
    auto* input = settings.createNewChildElement("midiInput");
    input->setAttribute("octave", typingOctave);
    input->setAttribute("velocity", typingVelocity);
    input->setAttribute("recordQuantize", quantizeRecording);
    input->setAttribute("scaleRoot", midiRoot);
    input->setAttribute("scale", midiScale);
    input->setAttribute("layout", static_cast<int>(typingLayout));
    input->setAttribute("snapIncoming", snapIncoming);
    input->setAttribute("pickup", midiPickup);
    for (const auto& id : audioEngine.getLiveMidi().enabledIdentifiers())
        input->createNewChildElement("device")->setAttribute("id", id);
    for (const auto& link : globalMidiLinks)
    {
        auto* entry = input->createNewChildElement("globalLink");
        entry->setAttribute("device", link.control.device);
        entry->setAttribute("channel", link.control.channel);
        entry->setAttribute("cc", link.control.number);
        entry->setAttribute("parameter", static_cast<int>(link.parameter));
    }

    auto* shortcuts = settings.createNewChildElement("shortcuts");
    for (std::size_t i = 0; i < keyBindings.size(); ++i)
    {
        const auto& key = keyBindings[i];
        shortcuts->setAttribute(shortcutDefinitions[i].preference,
                                juce::String(key.getKeyCode()) + "," + juce::String(key.getModifiers().getRawFlags()));
    }
    auto* metro = settings.createNewChildElement("metronome");
    metro->setAttribute("enabled", metronomeSettings.enabled);
    metro->setAttribute("precountBars", metronomeSettings.precountBars);
    metro->setAttribute("precountOnPlay", metronomeSettings.precountOnPlay);
    metro->setAttribute("preset", static_cast<int>(metronomeSettings.preset));
    metro->setAttribute("gainDb", static_cast<double>(metronomeSettings.gainDb));
    metro->setAttribute("previewBus", metronomeSettings.previewBus);
    metro->setAttribute("timeSigNum", metronomeSettings.timeSigNum);
    metro->setAttribute("timeSigDenom", metronomeSettings.timeSigDenom);

    auto* audio = settings.createNewChildElement("audio");
    audio->setAttribute("playbackTrackingMode", static_cast<int>(audioEngine.getPlaybackTrackingMode()));
    if (auto deviceXml = audioEngine.getDeviceManager().createStateXml())
        audio->addChildElement(deviceXml.release());

    settings.addChildElement(fileSettings.toXml().release());

    const auto file = libraryConfig().getSiblingFile("workspace.xml");
    if (file.getParentDirectory().createDirectory().failed() || !settings.writeTo(file))
        setStatus("Could not save workspace settings.");
}

void MainContentComponent::applyWorkspaceTheme()
{
    theme.apply(themePreset, customAccent);
    updateHeaderLogo();
    const auto& palette = theme.colours();
    for (auto* label : { &status, &routingTitle, &noteSelection })
        label->setColour(juce::Label::textColourId, palette.muted);
    sampleStatus.setColour(juce::Label::textColourId, palette.accent);
    sendLookAndFeelChange();
    if (auto* window = settingsWindow.getComponent())
    {
        if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(window->getContentComponent()))
            for (int tab = 0; tab < tabs->getNumTabs(); ++tab)
                tabs->getTabbedButtonBar().setTabBackgroundColour(tab, palette.background);
        window->sendLookAndFeelChange();
    }
    if (auto* window = aboutWindow.getComponent())
    {
        window->setBackgroundColour(palette.background);
        window->sendLookAndFeelChange();
    }
    if (effectWindow)
        effectWindow->sendLookAndFeelChange();
    if (tempoTapperWindow)
    {
        tempoTapperWindow->setBackgroundColour(palette.background);
        tempoTapperWindow->sendLookAndFeelChange();
    }
}

namespace
{
class AudioSettingsPanel final : public juce::Component,
                                 private juce::ChangeListener
{
public:
    AudioSettingsPanel(engine::AudioEngine& engine,
                       int busCount,
                       engine::MetronomeSettings initial,
                       std::function<void(const engine::MetronomeSettings&)> onChanged,
                       std::function<void()> onTrackingChanged)
        : audioEngine(engine),
          deviceSelector(engine.getDeviceManager(), 0, engine::maxInputChannels, 1, 2, false, false, true, false),
          settings(initial),
          changed(std::move(onChanged)),
          trackingChanged(std::move(onTrackingChanged))
    {
        audioEngine.getDeviceManager().addChangeListener(this);
        addAndMakeVisible(deviceSelector);
        for (auto* c : std::initializer_list<juce::Component*> {
             &sectionTitle, &previewLabel, &previewBox, &presetLabel, &presetBox,
             &gainLabel, &gainSlider, &meterLabel, &meterBox,
             &latencyTitle, &trackingLabel, &trackingBox, &latencyReadout })
            addAndMakeVisible(*c);

        sectionTitle.setText("Metronome & Preview Mixer Routing", juce::dontSendNotification);
        sectionTitle.setFont(workspace::font(15.0f, juce::Font::bold));

        previewLabel.setText("Preview mixer track", juce::dontSendNotification);
        previewBox.addItem("Master", 1);
        for (int i = 1; i < busCount; ++i)
            previewBox.addItem("Insert " + juce::String(i), i + 1);
        previewBox.setSelectedId(juce::jlimit(1, busCount, settings.previewBus + 1), juce::dontSendNotification);
        previewBox.onChange = [this]
        {
            settings.previewBus = std::max(0, previewBox.getSelectedId() - 1);
            if (changed) changed(settings);
        };

        presetLabel.setText("Click sound", juce::dontSendNotification);
        presetBox.addItem("Hi-hat", 1);
        presetBox.addItem("Tick", 2);
        presetBox.addItem("Beep", 3);
        presetBox.addItem("Cowbell", 4);
        presetBox.addItem("Pulse", 5);
        presetBox.setSelectedId(static_cast<int>(settings.preset) + 1, juce::dontSendNotification);
        presetBox.onChange = [this]
        {
            settings.preset = static_cast<engine::MetronomePreset>(std::max(0, presetBox.getSelectedId() - 1));
            if (changed) changed(settings);
        };

        gainLabel.setText("Click gain (>0 dB soft-clip)", juce::dontSendNotification);
        gainSlider.setSliderStyle(juce::Slider::LinearBar);
        gainSlider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 64, 24);
        gainSlider.setRange(-12.0, 12.0, 0.5);
        gainSlider.setTextValueSuffix(" dB");
        gainSlider.setDoubleClickReturnValue(true, 0.0);
        gainSlider.setValue(settings.gainDb, juce::dontSendNotification);
        gainSlider.onValueChange = [this]
        {
            settings.gainDb = static_cast<float>(gainSlider.getValue());
            if (changed) changed(settings);
        };

        meterLabel.setText("Time signature", juce::dontSendNotification);
        meterBox.addItem("4 / 4", 1);
        meterBox.addItem("3 / 4", 2);
        meterBox.addItem("5 / 4", 3);
        meterBox.addItem("6 / 8", 4);
        const int meterId = settings.timeSigNum == 3 ? 2 : settings.timeSigNum == 5 ? 3 : settings.timeSigDenom == 8 ? 4 : 1;
        meterBox.setSelectedId(meterId, juce::dontSendNotification);
        meterBox.onChange = [this]
        {
            switch (meterBox.getSelectedId())
            {
                case 2: settings.timeSigNum = 3; settings.timeSigDenom = 4; break;
                case 3: settings.timeSigNum = 5; settings.timeSigDenom = 4; break;
                case 4: settings.timeSigNum = 6; settings.timeSigDenom = 8; break;
                default: settings.timeSigNum = 4; settings.timeSigDenom = 4; break;
            }
            if (changed) changed(settings);
        };

        latencyTitle.setText("Playback Tracking & Latency", juce::dontSendNotification);
        latencyTitle.setFont(workspace::font(15.0f, juce::Font::bold));
        trackingLabel.setText("Playback tracking", juce::dontSendNotification);
        trackingBox.addItem("Driver", 1);
        trackingBox.addItem("Hybrid", 2);
        trackingBox.addItem("Mixer", 3);
        trackingBox.setSelectedId(static_cast<int>(audioEngine.getPlaybackTrackingMode()) + 1, juce::dontSendNotification);
        trackingBox.onChange = [this]
        {
            const int id = trackingBox.getSelectedId();
            if (id < 1 || id > 3)
                return;
            audioEngine.setPlaybackTrackingMode(static_cast<engine::PlaybackTrackingMode>(id - 1));
            updateLatencyReadout();
            if (trackingChanged) trackingChanged();
        };
        latencyReadout.setFont(workspace::font(12.0f));
        updateLatencyReadout();
    }

    ~AudioSettingsPanel() override
    {
        audioEngine.getDeviceManager().removeChangeListener(this);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10);
        auto latencySection = area.removeFromBottom(82);
        area.removeFromBottom(6);
        auto metro = area.removeFromBottom(100);
        deviceSelector.setBounds(area);

        sectionTitle.setBounds(metro.removeFromTop(26));
        auto row1 = metro.removeFromTop(32).reduced(0, 2);
        previewLabel.setBounds(row1.removeFromLeft(155));
        previewBox.setBounds(row1.removeFromLeft(140));
        row1.removeFromLeft(16);
        presetLabel.setBounds(row1.removeFromLeft(95));
        presetBox.setBounds(row1);

        auto row2 = metro.removeFromTop(32).reduced(0, 2);
        gainLabel.setBounds(row2.removeFromLeft(155));
        gainSlider.setBounds(row2.removeFromLeft(140));
        row2.removeFromLeft(16);
        meterLabel.setBounds(row2.removeFromLeft(95));
        meterBox.setBounds(row2);

        latencyTitle.setBounds(latencySection.removeFromTop(26));
        auto row3 = latencySection.removeFromTop(32).reduced(0, 2);
        trackingLabel.setBounds(row3.removeFromLeft(155));
        trackingBox.setBounds(row3.removeFromLeft(140));
        latencyReadout.setBounds(latencySection.removeFromTop(22));
    }

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override
    {
        updateLatencyReadout();
    }

    void updateLatencyReadout()
    {
        const auto info = audioEngine.getLatencyInfo();
        const double sr = std::max(1.0, info.sampleRate);
        const double rtlMs = static_cast<double>(info.rtlSamples) * 1000.0 / sr;
        juce::String text;
        text << "Rate: " << juce::String(info.sampleRate / 1000.0, 1) << " kHz"
             << "  |  Buffer: " << info.bufferSizeSamples << " smp"
             << "  |  In: " << info.inputLatencySamples << " smp"
             << "  |  Out: " << info.outputLatencySamples << " smp"
             << "  |  RTL: " << info.rtlSamples << " smp (" << juce::String(rtlMs, 1) << " ms)";
        if (!info.driverReportedLatency)
            text << " [est]";
        latencyReadout.setText(text, juce::dontSendNotification);
    }

    engine::AudioEngine& audioEngine;
    juce::AudioDeviceSelectorComponent deviceSelector;
    engine::MetronomeSettings settings;
    std::function<void(const engine::MetronomeSettings&)> changed;
    std::function<void()> trackingChanged;
    juce::Label sectionTitle, previewLabel, presetLabel, gainLabel, meterLabel;
    juce::ComboBox previewBox, presetBox, meterBox;
    juce::Slider gainSlider;
    juce::Label latencyTitle, trackingLabel, latencyReadout;
    juce::ComboBox trackingBox;
};

juce::File findBundledDoc(std::initializer_list<const char*> candidates)
{
    auto dir = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    for (int depth = 0; depth < 6 && dir.exists(); ++depth)
    {
        for (const char* name : candidates)
        {
            const auto candidate = dir.getChildFile(name);
            if (candidate.exists())
                return candidate;
        }
        const auto parent = dir.getParentDirectory();
        if (parent == dir)
            break;
        dir = parent;
    }
    return {};
}

class AboutDialogPanel final : public juce::Component
{
public:
    AboutDialogPanel()
    {
        title.setText("Musika " + juce::String(MUSIKA_VERSION), juce::dontSendNotification);
        title.setFont(workspace::font(20.0f, juce::Font::bold));
        copyright.setText("Copyright (C) 2026 MusikaAudio  |  GNU AGPL-3.0-or-later", juce::dontSendNotification);
        copyright.setFont(workspace::font(13.0f));

        legalText.setMultiLine(true, true);
        legalText.setReadOnly(true);
        legalText.setScrollbarsShown(true);
        legalText.setCaretVisible(false);
        legalText.setFont(workspace::font(12.5f));
        legalText.setText(
            "Musika is free software: you can redistribute it and/or modify it under the terms of the "
            "GNU Affero General Public License as published by the Free Software Foundation, either "
            "version 3 of the License, or (at your option) any later version.\n\n"
            "NO WARRANTY: This program is distributed in the hope that it will be useful, WITHOUT ANY "
            "WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR "
            "PURPOSE. See the GNU Affero General Public License (LICENSE.txt) for full details.\n\n"
            "CORRESPONDING SOURCE: Source code for Musika is publicly available at:\n"
            "https://github.com/T03TU/Musika\n\n"
            "THIRD-PARTY NOTICES:\n"
            "- JUCE 8.0.4 (GNU AGPL-3.0) - https://github.com/juce-framework/JUCE\n"
            "- Steinberg VST3 SDK (GNU GPL-3.0, combined under AGPL-3.0 s.13) - "
            "VST is a registered trademark of Steinberg Media Technologies GmbH.\n"
            "- FLAC (BSD), Ogg Vorbis (BSD-3-Clause), Independent JPEG Group jpeglib (IJG), "
            "libpng (libpng/zlib), zlib (zlib), HarfBuzz (Old MIT), SheenBidi (Apache-2.0).\n"
            "- Unit test framework (not distributed in Musika.exe): Catch2 v3.7.1 (BSL-1.0).\n"
            "- Official AGPL-3.0 builds exclude the proprietary Steinberg ASIO SDK (MUSIKA_ENABLE_ASIO=OFF).");

        viewLicense.onClick = []
        {
            const auto file = findBundledDoc({ "LICENSE.txt", "LICENSE" });
            if (file.existsAsFile() && file.startAsProcess())
                return;
            juce::URL("https://www.gnu.org/licenses/agpl-3.0.html").launchInDefaultBrowser();
        };
        viewNotices.onClick = []
        {
            const auto file = findBundledDoc({ "NOTICE.md", "Licenses" });
            if (file.exists() && file.startAsProcess())
                return;
            juce::URL("https://github.com/T03TU/Musika/blob/main/NOTICE.md").launchInDefaultBrowser();
        };
        viewSource.onClick = []
        {
            juce::URL("https://github.com/T03TU/Musika").launchInDefaultBrowser();
        };
        closeButton.onClick = [this]
        {
            if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
                window->exitModalState(0);
        };

        for (auto* component : std::initializer_list<juce::Component*>{
                 &title, &copyright, &legalText, &viewLicense, &viewNotices, &viewSource, &closeButton })
            addAndMakeVisible(*component);

        lookAndFeelChanged();
        setSize(560, 390);
    }

    void lookAndFeelChanged() override
    {
        const auto& palette = workspace::colours(*this);
        title.setColour(juce::Label::textColourId, palette.text);
        copyright.setColour(juce::Label::textColourId, palette.accent);
        legalText.setColour(juce::TextEditor::backgroundColourId, palette.panel);
        legalText.setColour(juce::TextEditor::textColourId, palette.text);
        legalText.setColour(juce::TextEditor::outlineColourId, palette.line);
        legalText.applyColourToAllText(palette.text, true);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(16);
        title.setBounds(area.removeFromTop(26));
        copyright.setBounds(area.removeFromTop(20));
        area.removeFromTop(10);
        auto buttons = area.removeFromBottom(30);
        area.removeFromBottom(12);
        legalText.setBounds(area);

        viewLicense.setBounds(buttons.removeFromLeft(116));
        buttons.removeFromLeft(8);
        viewNotices.setBounds(buttons.removeFromLeft(140));
        buttons.removeFromLeft(8);
        viewSource.setBounds(buttons.removeFromLeft(112));
        closeButton.setBounds(buttons.removeFromRight(84));
    }

private:
    juce::Label title, copyright;
    juce::TextEditor legalText;
    juce::TextButton viewLicense { "View License" },
                     viewNotices { "Third-Party Notices" },
                     viewSource { "Source Code" },
                     closeButton { "Close" };
};
} // namespace

void MainContentComponent::showAboutDialog()
{
    releaseTypingKeys(true);
    if (auto* window = aboutWindow.getComponent())
    {
        window->toFront(true);
        return;
    }

    const auto colour = theme.colours().background;
    juce::DialogWindow::LaunchOptions dialog;
    dialog.dialogTitle = "About Musika";
    dialog.dialogBackgroundColour = colour;
    dialog.content.setOwned(new AboutDialogPanel());
    dialog.componentToCentreAround = this;
    dialog.escapeKeyTriggersCloseButton = true;
    dialog.useNativeTitleBar = true;
    dialog.resizable = false;
    if (auto* window = dialog.launchAsync())
    {
        window->setLookAndFeel(&theme);
        aboutWindow = window;
    }
}

void MainContentComponent::showSettings(SettingsPage page)
{
    releaseTypingKeys(true);
    const auto index = static_cast<int>(page);
    if (auto* window = settingsWindow.getComponent())
    {
        if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(window->getContentComponent()))
            tabs->setCurrentTabIndex(index);
        window->toFront(true);
        return;
    }

    auto settings = std::make_unique<WorkspaceSettingsPanel>(themePreset, customAccent, keyBindings, autoInitializeControls);
    settings->onAppearanceChanged = [safe = SafePointer(this)](int preset, std::optional<juce::Colour> accent)
    {
        if (safe)
        {
            safe->themePreset = preset;
            safe->customAccent = accent;
            safe->applyWorkspaceTheme();
            safe->saveWorkspaceSettings();
        }
    };
    settings->onShortcutsChanged = [safe = SafePointer(this)](const ShortcutKeys& keys)
    {
        if (safe)
        {
            safe->keyBindings = keys;
            safe->saveWorkspaceSettings();
        }
    };
    settings->onAutoInitializeChanged = [safe = SafePointer(this)](bool enabled)
    {
        if (safe)
        {
            safe->autoInitializeControls = enabled;
            safe->project.autoInitializeControls = enabled;
            safe->saveWorkspaceSettings();
            safe->publishEdit(false);
        }
    };

    auto tabs = std::make_unique<juce::TabbedComponent>(juce::TabbedButtonBar::TabsAtTop);
    const auto colour = theme.colours().background;
    tabs->addTab("Workspace", colour, settings.release(), true);
    tabs->addTab("Audio", colour, new AudioSettingsPanel(
        audioEngine,
        static_cast<int>(project.buses.size()),
        metronomeSettings,
        [safe = SafePointer(this)](const engine::MetronomeSettings& updated)
        {
            if (safe)
            {
                safe->metronomeSettings = updated;
                safe->applyMetronomeSettings(true);
            }
        },
        [safe = SafePointer(this)]
        {
            if (safe)
                safe->saveWorkspaceSettings();
        }), true);
    tabs->addTab("MIDI", colour, new MidiSettingsPanel(audioEngine.getLiveMidi(), [safe = SafePointer(this)]
    {
        if (safe)
            safe->saveWorkspaceSettings();
    }), true);

    auto filePanel = std::make_unique<FileSettingsPanel>(
        fileSettings,
        directoryManager.getDirectories(),
        [safe = SafePointer(this)] { return safe ? safe->projectFile : juce::File(); });
    filePanel->onFileSettingsChanged = [safe = SafePointer(this)](const storage::FileSettings& updated)
    {
        if (!safe)
            return;
        safe->fileSettings = updated;
        safe->fileSettings.sanitise();
        safe->backupScheduler.configure(safe->fileSettings.autosave);
        storage::UserDataLayout::provision(safe->fileSettings.resolvedUserDataFolder());
        safe->saveWorkspaceSettings();
        safe->syncBrowser();
    };
    filePanel->onSearchFoldersChanged = [safe = SafePointer(this)](const std::vector<storage::ManagedDirectory>& folders)
    {
        if (!safe)
            return;
        safe->directoryManager.setDirectories(folders);
        safe->directoryManager.rescanAll();
        safe->directoryManager.saveConfig(safe->libraryConfig());
        safe->browser.refreshList();
        safe->syncBrowser();
    };
    filePanel->onManagePlugins = [safe = SafePointer(this)]
    {
        if (!safe)
            return;
        juce::PopupMenu menu;
        menu.addItem(1, "Scan installed VST3 plugins", !safe->mediaBusy);
        menu.addItem(2, "Scan a VST3 folder...", !safe->mediaBusy);
        menu.showMenuAsync(juce::PopupMenu::Options(), [safe](int choice)
        {
            if (!safe)
                return;
            if (choice == 1)
                safe->scanPlugins(false);
            else if (choice == 2)
                safe->scanPlugins(true);
        });
    };
    filePanel->onResetBrowserCache = [safe = SafePointer(this)]
    {
        if (!safe)
            return;
        safe->browser.resetCaches(safe->browserStateFile());
        safe->syncBrowser();
        safe->setStatus("Browser cache reset and library rescanned.");
    };
    filePanel->onResetSettings = [safe = SafePointer(this)]
    {
        if (safe)
            safe->resetAllSettings();
    };
    tabs->addTab("File", colour, filePanel.release(), true);

    tabs->setCurrentTabIndex(index);
    tabs->setSize(658, 680);

    juce::DialogWindow::LaunchOptions dialog;
    dialog.dialogTitle = "Settings";
    dialog.dialogBackgroundColour = colour;
    dialog.content.setOwned(tabs.release());
    dialog.componentToCentreAround = this;
    dialog.escapeKeyTriggersCloseButton = true;
    dialog.useNativeTitleBar = true;
    dialog.resizable = false;
    if (auto* window = dialog.launchAsync())
    {
        window->setLookAndFeel(&theme);
        settingsWindow = window;
    }
}
}
