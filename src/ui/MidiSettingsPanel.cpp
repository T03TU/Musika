// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "MidiSettingsPanel.h"
#include "ViewportLayout.h"
#include "WorkspaceTheme.h"
#include <algorithm>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <setupapi.h>
 #include <cfgmgr32.h>
 #include <initguid.h>
 #include <devguid.h>
#endif

namespace musika::ui
{
namespace
{
juce::String describeWindowsProblems()
{
#if JUCE_WINDOWS
    const auto devices = SetupDiGetClassDevsW(&GUID_DEVCLASS_MEDIA, L"USB", nullptr, DIGCF_PRESENT);
    if (devices == INVALID_HANDLE_VALUE)
        return {};

    juce::StringArray problems;
    SP_DEVINFO_DATA device {};
    device.cbSize = sizeof(device);
    for (DWORD index = 0; SetupDiEnumDeviceInfo(devices, index, &device); ++index)
    {
        ULONG flags {}, problem {};
        if (CM_Get_DevNode_Status(&flags, &problem, device.DevInst, 0) != CR_SUCCESS
            || (flags & DN_HAS_PROBLEM) == 0 || problem == 0)
            continue;

        wchar_t name[256] {};
        const auto readName = [&](DWORD property)
        {
            return SetupDiGetDeviceRegistryPropertyW(devices, &device, property, nullptr,
                reinterpret_cast<PBYTE>(name), sizeof(name), nullptr) != FALSE;
        };
        if (readName(SPDRP_FRIENDLYNAME) || readName(SPDRP_DEVICEDESC))
            problems.add(juce::String(name) + " (Code " + juce::String(problem) + ")");
    }
    SetupDiDestroyDeviceInfoList(devices);
    if (!problems.isEmpty())
        return "Windows reports USB audio or MIDI device problems:\n" + problems.joinIntoString(", ");
#endif
    return {};
}
}

struct MidiSettingsPanel::InputRow final : juce::Component
{
    explicit InputRow(const juce::String& id) : identifier(id)
    {
        addAndMakeVisible(enable);
        addAndMakeVisible(status);
        status.setJustificationType(juce::Justification::centredRight);
    }

    void update(const engine::LiveMidi::InputStatus& input)
    {
        enable.setButtonText(input.name);
        enable.setTooltip(input.name + "\n" + input.identifier);
        enable.setToggleState(input.isEnabled(), juce::dontSendNotification);
        using State = engine::LiveMidi::InputStatus::State;
        juce::String text;
        switch (input.state)
        {
            case State::disabled:     text = "Disabled"; break;
            case State::disconnected: text = "Disconnected"; break;
            case State::openFailed:   text = L"Couldn\u2019t open input"; break;
            case State::connected:
                text = input.notesReceived == 0 ? juce::String(L"Connected \u00b7 Waiting for notes")
                    : "Notes received: " + juce::String(input.notesReceived);
                break;
        }
        status.setText(text, juce::dontSendNotification);
        status.setColour(juce::Label::textColourId, input.state == State::connected
            ? workspace::colours(*this).accent : workspace::colours(*this).muted);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(6, 0);
        status.setBounds(area.removeFromRight(190));
        enable.setBounds(area);
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        const auto card = getLocalBounds().toFloat().reduced(0.5f, 3.0f);
        g.setColour(palette.raised);
        g.fillRoundedRectangle(card, 6.0f);
        g.setColour(palette.line);
        g.drawRoundedRectangle(card, 6.0f, 1.0f);
    }

    const juce::String identifier;
    juce::ToggleButton enable;
    juce::Label status;
};

MidiSettingsPanel::MidiSettingsPanel(engine::LiveMidi& service, std::function<void()> onChange)
    : midi(service), changed(std::move(onChange))
{
    for (auto* control : std::initializer_list<juce::Component*> {
        &heading, &summary, &tip, &windowsProblems, &rescan, &list })
        addAndMakeVisible(*control);
    heading.setFont(workspace::font(19.0f, juce::Font::bold));
    tip.setJustificationType(juce::Justification::topLeft);
    windowsProblems.setJustificationType(juce::Justification::centredLeft);
    list.setViewedComponent(&rows, false);
    list.setScrollBarsShown(true, false);
    rescan.setTooltip("Refresh the device list and retry enabled inputs.");
    rescan.onClick = [this] { scan(); };
#if JUCE_WINDOWS
    addAndMakeVisible(deviceManager);
    deviceManager.onClick = [this]
    {
        const auto console = juce::File::getSpecialLocation(juce::File::windowsSystemDirectory)
            .getChildFile("devmgmt.msc");
        if (!juce::Process::openDocument(console.getFullPathName(), {}))
            windowsProblems.setText("Open Device Manager from the Windows Start menu.", juce::dontSendNotification);
    };
#endif
    scan();
}

MidiSettingsPanel::~MidiSettingsPanel()
{
    stopTimer();
    list.setViewedComponent(nullptr, false);
}

void MidiSettingsPanel::visibilityChanged()
{
    if (isVisible())
    {
        scan();
        startTimerHz(4);
    }
    else
        stopTimer();
}

void MidiSettingsPanel::resized()
{
    auto bounds = getLocalBounds().reduced(17, 12);
    auto header = bounds.removeFromTop(34);
    rescan.setBounds(header.removeFromRight(84).reduced(0, 3));
    heading.setBounds(header);
    summary.setBounds(bounds.removeFromTop(27));
    tip.setBounds(bounds.removeFromTop(45));
    if (deviceManager.isVisible())
    {
        auto footer = bounds.removeFromBottom(68);
        deviceManager.setBounds(footer.removeFromRight(132).withHeight(30));
        windowsProblems.setBounds(footer.reduced(2, 0));
    }
    list.setBounds(bounds);
    constexpr int rowHeight = 42;
    fillViewport(rows, list, 0, static_cast<int>(inputs.size()) * rowHeight);
    for (std::size_t i = 0; i < inputs.size(); ++i)
        inputs[i]->setBounds(0, static_cast<int>(i) * rowHeight, rows.getWidth(), rowHeight);
}

void MidiSettingsPanel::timerCallback()
{
    refresh();
}

void MidiSettingsPanel::scan()
{
    midi.refreshDevices();
    windowsProblems.setText(describeWindowsProblems(), juce::dontSendNotification);
    refresh();
}

void MidiSettingsPanel::refresh()
{
    using State = engine::LiveMidi::InputStatus::State;
    const auto devices = midi.inputStatuses();
    const auto present = std::count_if(devices.begin(), devices.end(),
        [](const auto& input) { return input.state != State::disconnected; });
    const auto connected = std::count_if(devices.begin(), devices.end(),
        [](const auto& input) { return input.state == State::connected; });
    const auto openFailed = std::any_of(devices.begin(), devices.end(),
        [](const auto& input) { return input.state == State::openFailed; });
    summary.setText(present == 0 ? juce::String("No MIDI inputs available.")
        : juce::String(present) + (present == 1 ? " input detected" : " inputs detected")
            + L" \u00b7 " + juce::String(connected) + " connected", juce::dontSendNotification);
    tip.setText(present == 0 ? "Reconnect the keyboard directly to a USB port, then select Rescan."
        : openFailed ? "If an input could not be opened, close other MIDI apps using it and select Rescan."
        : connected == 0 ? "Enable an input below, then play a key to verify the connection."
        : "Play a key to check the note count. To hear the notes, select an instrument in the Channel Rack.",
        juce::dontSendNotification);

    if (!std::equal(devices.begin(), devices.end(), inputs.begin(), inputs.end(),
        [](const auto& device, const auto& row) { return device.identifier == row->identifier; }))
    {
        inputs.clear();
        for (const auto& device : devices)
        {
            auto row = std::make_unique<InputRow>(device.identifier);
            auto* toggle = &row->enable;
            toggle->onClick = [this, toggle, identifier = device.identifier]
            {
                midi.setEnabled(identifier, toggle->getToggleState());
                changed();
            };
            rows.addAndMakeVisible(*row);
            inputs.push_back(std::move(row));
        }
        resized();
    }
    for (std::size_t i = 0; i < devices.size(); ++i)
        inputs[i]->update(devices[i]);
}
}
