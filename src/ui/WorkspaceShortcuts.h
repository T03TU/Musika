// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

namespace musika::ui
{
enum class Shortcut
{
    playlist, rack, piano, mixer, play, save, undo, redo, redoAlternate,
    selectNotes, deselectNotes, deleteSelection, duplicateNotes, splitNotes, cutNotes, copyNotes, pasteNotes,
    midiSettings, typingPiano, stepEntry, midiMappings, metronome, precount, tempoTapper, count
};

struct ShortcutDefinition
{
    const char* label;
    const char* preference;
    juce::KeyPress defaultKey;
};

inline const std::array<ShortcutDefinition, static_cast<std::size_t>(Shortcut::count)> shortcutDefinitions {{
    { "Playlist", "playlist", juce::KeyPress(juce::KeyPress::F5Key) },
    { "Channel Rack", "rack", juce::KeyPress(juce::KeyPress::F6Key) },
    { "Piano Roll", "piano", juce::KeyPress(juce::KeyPress::F7Key) },
    { "Mixer", "mixer", juce::KeyPress(juce::KeyPress::F9Key) },
    { "Play / Pause", "play", juce::KeyPress(juce::KeyPress::spaceKey) },
    { "Save project", "save", juce::KeyPress('S', juce::ModifierKeys::commandModifier, 0) },
    { "Undo", "undo", juce::KeyPress('Z', juce::ModifierKeys::commandModifier, 0) },
    { "Redo", "redo", juce::KeyPress('Y', juce::ModifierKeys::commandModifier, 0) },
    { "Redo (alternate)", "redoAlternate", juce::KeyPress('Z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0) },
    { "Select all notes", "selectNotes", juce::KeyPress('A', juce::ModifierKeys::commandModifier, 0) },
    { "Deselect / Clear loop", "deselectNotes", juce::KeyPress('D', juce::ModifierKeys::commandModifier, 0) },
    { "Delete selection", "deleteSelection", juce::KeyPress(juce::KeyPress::deleteKey) },
    { "Duplicate notes", "duplicateNotes", juce::KeyPress('B', juce::ModifierKeys::commandModifier, 0) },
    { "Split note in half", "splitNotes", juce::KeyPress('S') },
    { "Cut notes", "cutNotes", juce::KeyPress('X', juce::ModifierKeys::commandModifier, 0) },
    { "Copy notes", "copyNotes", juce::KeyPress('C', juce::ModifierKeys::commandModifier, 0) },
    { "Paste notes", "pasteNotes", juce::KeyPress('V', juce::ModifierKeys::commandModifier, 0) },
    { "MIDI settings", "midiSettings", juce::KeyPress(juce::KeyPress::F10Key) },
    { "Typing piano", "typingPiano", juce::KeyPress('T', juce::ModifierKeys::commandModifier, 0) },
    { "Step entry", "stepEntry", juce::KeyPress('E', juce::ModifierKeys::commandModifier, 0) },
    { "MIDI mappings", "midiMappings", juce::KeyPress('J', juce::ModifierKeys::commandModifier, 0) },
    { "Metronome", "metronome", juce::KeyPress('M', juce::ModifierKeys::commandModifier, 0) },
    { "Recording precount", "precount", juce::KeyPress('P', juce::ModifierKeys::commandModifier, 0) },
    { "Tempo tapper", "tempoTapper", juce::KeyPress(juce::KeyPress::F5Key, juce::ModifierKeys::commandModifier, 0) }
}};

using ShortcutKeys = std::array<juce::KeyPress, shortcutDefinitions.size()>;

inline ShortcutKeys defaultShortcuts()
{
    ShortcutKeys keys;
    for (std::size_t i = 0; i < keys.size(); ++i)
        keys[i] = shortcutDefinitions[i].defaultKey;
    return keys;
}

inline juce::KeyPress normaliseShortcut(const juce::KeyPress& key)
{
    return { key.getKeyCode(), key.getModifiers().withoutMouseButtons(), 0 };
}

inline bool canBindShortcut(const juce::KeyPress& key)
{
    return key.isValid() && !key.isKeyCode(juce::KeyPress::escapeKey)
        && !key.isKeyCode(juce::KeyPress::tabKey);
}
}
