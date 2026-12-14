// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "MainWindow.h"
#include <algorithm>

namespace musika::ui
{
using namespace engine;

namespace
{
const char* parameterName(MidiParameter parameter)
{
    switch (parameter)
    {
        case MidiParameter::channelGain: return "Channel gain";
        case MidiParameter::channelPan: return "Channel pan";
        case MidiParameter::masterGain: return "Master gain";
    }
    return "";
}
}

void MainContentComponent::showMidiMappings()
{
    releaseTypingKeys(true);
    juce::PopupMenu menu, routes, projectMenu, globalMenu;
    const auto channelId = selectedChannel >= 0 ? project.channels[static_cast<std::size_t>(selectedChannel)].id : 0;
    std::vector<MidiRoute> choices;
    for (const auto& device : juce::MidiInput::getAvailableDevices())
    {
        juce::PopupMenu channels;
        for (int channel = 0; channel <= 16; ++channel)
        {
            const auto found = std::find_if(project.midiRoutes.begin(), project.midiRoutes.end(),
                [&](const auto& entry) { return entry.device == device.identifier && entry.channel == channel; });
            choices.push_back({ device.identifier, channel, channelId });
            channels.addItem(10000 + static_cast<int>(choices.size()) - 1,
                channel == 0 ? juce::String("Any MIDI channel") : "MIDI channel " + juce::String(channel), true,
                found != project.midiRoutes.end() && found->target == channelId);
        }
        routes.addSubMenu(device.name, channels, channelId != 0);
    }
    if (choices.empty())
        routes.addItem(50, "Connect a MIDI input to assign it", false);
    routes.addSeparator();
    routes.addItem(51, "Clear assignments to selected instrument", channelId != 0
        && std::any_of(project.midiRoutes.begin(), project.midiRoutes.end(),
            [=](const auto& route) { return route.target == channelId; }));
    menu.addSubMenu("Route input to selected instrument", routes);

    for (const auto parameter : { MidiParameter::channelGain, MidiParameter::channelPan, MidiParameter::masterGain })
    {
        const auto index = static_cast<int>(parameter);
        const auto name = (buildingMidiBatch ? "Queue " : "Learn ") + juce::String(parameterName(parameter));
        projectMenu.addItem(1 + index, name, channelId != 0 || parameter == MidiParameter::masterGain);
        globalMenu.addItem(11 + index, name);
    }
    projectMenu.addSeparator();
    globalMenu.addSeparator();
    projectMenu.addItem(21, "Clear project links", !project.midiLinks.empty());
    globalMenu.addItem(22, "Clear global links", !globalMidiLinks.empty());
    menu.addSubMenu("Project CC links", projectMenu, !buildingMidiBatch || !learningGlobal);
    menu.addSubMenu("Focus-aware global CC links", globalMenu, !buildingMidiBatch || learningGlobal);
    menu.addSeparator();
    menu.addItem(31, "Start project batch learn", !buildingMidiBatch && !learningMidi);
    menu.addItem(32, "Start global batch learn", !buildingMidiBatch && !learningMidi);
    menu.addItem(33, "Listen for controls (" + juce::String(static_cast<int>(midiLearnTargets.size())) + ")",
                 buildingMidiBatch && !midiLearnTargets.empty());
    menu.addItem(34, "Cancel learn", buildingMidiBatch || learningMidi);
    menu.addItem(35, "Pickup for mapped controls", true, midiPickup);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&midiMappings),
        [safe = SafePointer(this), epoch = projectEpoch, channelId, choices = std::move(choices)](int choice)
        {
            if (!safe || choice == 0 || safe->projectEpoch != epoch)
                return;
            auto& self = *safe;
            if (choice >= 10000)
            {
                const auto& route = choices[static_cast<std::size_t>(choice - 10000)];
                auto& assignments = self.project.midiRoutes;
                const auto existing = std::find_if(assignments.begin(), assignments.end(),
                    [&](const auto& entry) { return entry.device == route.device && entry.channel == route.channel; });
                if (existing != assignments.end())
                {
                    if (*existing == route)
                        assignments.erase(existing);
                    else
                        *existing = route;
                }
                else if (assignments.size() < maxMidiAssignments)
                    assignments.push_back(route);
                else
                {
                    self.setStatus("The project has reached its MIDI assignment limit.");
                    return;
                }
                self.audioEngine.getLiveMidi().setRoutes(assignments);
                self.publishEdit();
            }
            else if (choice == 51)
            {
                std::erase_if(self.project.midiRoutes, [=](const auto& route) { return route.target == channelId; });
                self.audioEngine.getLiveMidi().setRoutes(self.project.midiRoutes);
                self.publishEdit();
            }
            else if (choice == 21 || choice == 22)
            {
                self.midiPickupStates.clear();
                if (choice == 21)
                {
                    self.project.midiLinks.clear();
                    self.publishEdit();
                }
                else
                {
                    self.globalMidiLinks.clear();
                    self.saveWorkspaceSettings();
                }
            }
            else if (choice == 35)
            {
                self.midiPickup = !self.midiPickup;
                self.midiPickupStates.clear();
                self.saveWorkspaceSettings();
            }
            else if (choice >= 31 && choice <= 34)
            {
                if (choice == 33)
                {
                    self.buildingMidiBatch = false;
                    self.learningMidi = true;
                    self.setStatus("Move a hardware control for " + juce::String(parameterName(self.midiLearnTargets.front().parameter)) + ".");
                }
                else
                {
                    self.midiLearnTargets.clear();
                    self.learnedControls.clear();
                    self.learningMidi = false;
                    self.buildingMidiBatch = choice != 34;
                    self.learningGlobal = choice == 32;
                    self.setStatus(choice == 34 ? "MIDI learn cancelled." : "Queue the controls in the order you want to map them.");
                }
            }
            else if ((choice >= 1 && choice <= 3) || (choice >= 11 && choice <= 13))
            {
                const bool global = choice >= 11;
                const auto parameter = static_cast<MidiParameter>(choice - (global ? 11 : 1));
                const auto target = global || parameter == MidiParameter::masterGain ? 0 : channelId;
                if (!self.buildingMidiBatch)
                {
                    self.midiLearnTargets.clear();
                    self.learnedControls.clear();
                    self.learningGlobal = global;
                }
                const auto existing = std::find_if(self.midiLearnTargets.begin(), self.midiLearnTargets.end(),
                    [=](const auto& entry) { return entry.parameter == parameter && entry.target == target; });
                if (existing != self.midiLearnTargets.end())
                    return;
                self.midiLearnTargets.push_back({ {}, parameter, target });
                self.learningMidi = !self.buildingMidiBatch;
                self.setStatus((self.learningMidi ? "Move a hardware control for " : "Queued ")
                               + juce::String(parameterName(parameter)) + ".");
            }
        });
}

void MainContentComponent::handleMidiControl(const LiveMidiEvent& event)
{
    const auto identifier = audioEngine.getLiveMidi().identifierFor(event.source);
    if (identifier.isEmpty() || event.key < 0 || event.key >= 120)
        return;
    const MidiControl address { identifier, event.channel, event.key };
    if (learningMidi)
    {
        if (std::find(learnedControls.begin(), learnedControls.end(), address) != learnedControls.end())
            return;
        auto& target = midiLearnTargets[learnedControls.size()];
        target.control = address;
        learnedControls.push_back(address);
        if (learnedControls.size() < midiLearnTargets.size())
        {
            setStatus("Move a hardware control for "
                      + juce::String(parameterName(midiLearnTargets[learnedControls.size()].parameter)) + ".");
            return;
        }
        auto links = learningGlobal ? globalMidiLinks : project.midiLinks;
        for (const auto& learned : midiLearnTargets)
        {
            std::erase_if(links, [&](const auto& link)
            { return link.control == learned.control || (link.parameter == learned.parameter && link.target == learned.target); });
            links.push_back(learned);
        }
        if (links.size() > maxMidiAssignments)
            setStatus("The MIDI link limit has been reached.");
        else if (learningGlobal)
        {
            globalMidiLinks = std::move(links);
            saveWorkspaceSettings();
            setStatus("Global MIDI links saved.");
        }
        else
        {
            project.midiLinks = std::move(links);
            publishEdit();
            setStatus("Project MIDI links saved.");
        }
        learningMidi = false;
        midiLearnTargets.clear();
        learnedControls.clear();
        midiPickupStates.clear();
        return;
    }

    const auto match = [&](const auto& link) { return link.control == address; };
    const auto projectLink = std::find_if(project.midiLinks.begin(), project.midiLinks.end(), match);
    const auto globalLink = std::find_if(globalMidiLinks.begin(), globalMidiLinks.end(), match);
    const bool global = projectLink == project.midiLinks.end();
    if (global && (globalLink == globalMidiLinks.end() || !canPlayTypingKeys(getCurrentlyFocusedComponent())))
        return;
    const auto& link = global ? *globalLink : *projectLink;
    const auto pane = editorsWorkspace.active();
    const bool master = link.parameter == MidiParameter::masterGain;
    if (global && (master ? pane != Pane::mixer : pane != Pane::rack && pane != Pane::piano))
        return;
    if (global && !master && selectedChannel < 0)
        return;
    const int channelId = global && !master ? project.channels[static_cast<std::size_t>(selectedChannel)].id : link.target;
    const auto channel = std::find_if(project.channels.begin(), project.channels.end(),
        [&](const auto& item) { return item.id == channelId; });
    if (!master && channel == project.channels.end())
        return;
    if (controlDragging || mixer.isEditing() || rack.isEditingMix())
        return;

    const bool isPan = link.parameter == MidiParameter::channelPan;
    auto& value = master ? project.buses.front().gain : isPan ? channel->mix.pan : channel->mix.gain;
    const auto low = isPan ? -1.0f : 0.0f;
    const auto range = master ? maxBusGain : isPan ? 2.0f : 1.25f;
    const auto current = (value - low) / range;
    const auto input = static_cast<float>(event.value) / 127.0f;
    lastMappedControl = event.time;
    midiMappingStatus = global ? "Global CC" : "Project CC";
    if (midiPickup)
    {
        auto pickup = std::find_if(midiPickupStates.begin(), midiPickupStates.end(),
            [&](const auto& state) { return state.control == address; });
        if (pickup == midiPickupStates.end())
        {
            midiPickupStates.push_back({ address, link.parameter, channelId, input, current });
            pickup = std::prev(midiPickupStates.end());
        }
        else if (pickup->target != channelId || pickup->parameter != link.parameter
                 || std::abs(pickup->applied - current) > 0.0001f)
            *pickup = { address, link.parameter, channelId, input, current };
        if (!pickup->engaged)
            pickup->engaged = std::abs(input - current) <= 1.0f / 127.0f
                || (pickup->previous < current && input > current) || (pickup->previous > current && input < current);
        pickup->previous = input;
        if (!pickup->engaged)
        {
            midiMappingStatus = global ? "Global pickup" : "Project pickup";
            return;
        }
        pickup->applied = input;
    }
    const auto next = low + input * range;
    if (next != value)
    {
        value = next;
        midiMixChanged = true;
        lastMidiMixEdit = event.time;
    }
}

void MainContentComponent::flushMidiControlChanges(bool force)
{
    const bool changed = std::exchange(midiMixChanged, false);
    if (changed)
    {
        refreshChannel();
        mixer.refresh();
    }
    if (lastMidiMixEdit > 0.0 && (force || juce::Time::getMillisecondCounterHiRes() - lastMidiMixEdit > 250.0))
    {
        lastMidiMixEdit = 0.0;
        publishEdit();
    }
    else if (changed)
        publishEdit(false);
}

void MainContentComponent::resetMidiAssignments()
{
    audioEngine.getLiveMidi().setRoutes(project.midiRoutes);
    midiPickupStates.clear();
    midiLearnTargets.clear();
    learnedControls.clear();
    buildingMidiBatch = learningMidi = midiMixChanged = false;
    lastMidiMixEdit = 0.0;
}
}
