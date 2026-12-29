// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ChannelCustomizeDialog.h"
#include "ChannelIcons.h"
#include "WorkspaceTheme.h"

namespace musika::ui
{
namespace
{
class CustomizeContent final : public juce::Component
{
public:
    CustomizeContent(const engine::SamplerChannel& channel,
                     std::function<void(juce::String, std::uint32_t, std::uint16_t)> applyCallback,
                     std::function<void()> closeCallback)
        : onApply(std::move(applyCallback)),
          onClose(std::move(closeCallback)),
          isAutomation(channel.isAutomation()),
          isAudio(channel.isAudioSampler()),
          isVst3(channel.instrument.kind == engine::ProcessorKind::vst3),
          selectedColour(channel.colourArgb != 0 ? channel.colourArgb
                         : (channel.isAutomation() && channel.automation ? channel.automation->colourArgb : 0u)),
          selectedIcon(channel.iconId)
    {
        nameLabel.setText("Name", juce::dontSendNotification);
        nameLabel.setFont(workspace::font(12.0f, juce::Font::bold));
        addAndMakeVisible(nameLabel);

        nameEditor.setText(channel.name, juce::dontSendNotification);
        nameEditor.setInputRestrictions(80);
        nameEditor.setSelectAllWhenFocused(true);
        nameEditor.onTextChange = [this] { repaint(); };
        nameEditor.onReturnKey = [this] { confirm(); };
        nameEditor.onEscapeKey = [this] { if (onClose) onClose(); };
        addAndMakeVisible(nameEditor);

        colourLabel.setText("Color", juce::dontSendNotification);
        colourLabel.setFont(workspace::font(12.0f, juce::Font::bold));
        addAndMakeVisible(colourLabel);

        iconLabel.setText("Icon", juce::dontSendNotification);
        iconLabel.setFont(workspace::font(12.0f, juce::Font::bold));
        addAndMakeVisible(iconLabel);

        applyButton.onClick = [this] { confirm(); };
        cancelButton.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible(applyButton);
        addAndMakeVisible(cancelButton);

        setSize(400, 344);
    }

    void parentHierarchyChanged() override
    {
        if (isShowing() && !focusedOnce)
        {
            focusedOnce = true;
            juce::Component::SafePointer<CustomizeContent> safe(this);
            juce::MessageManager::callAsync([safe]
            {
                if (safe && safe->nameEditor.isShowing())
                {
                    safe->nameEditor.grabKeyboardFocus();
                    safe->nameEditor.selectAll();
                }
            });
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        g.fillAll(palette.canvas);

        // Live preview pill
        const auto previewArea = juce::Rectangle<float>(16.0f, 12.0f, static_cast<float>(getWidth() - 32), 34.0f);
        const auto activeColour = effectiveColour(palette);
        g.setColour(palette.panel);
        g.fillRoundedRectangle(previewArea, 5.0f);
        g.setColour(activeColour);
        g.fillRoundedRectangle(previewArea.withWidth(4.0f), 2.0f);
        g.setColour(activeColour.withAlpha(0.35f));
        g.drawRoundedRectangle(previewArea.reduced(0.5f), 5.0f, 1.0f);

        const auto iconRect = juce::Rectangle<float>(previewArea.getX() + 12.0f, previewArea.getY() + 7.0f, 20.0f, 20.0f);
        drawChannelIcon(g, resolvedPreviewIcon(), iconRect, activeColour);

        g.setColour(palette.text);
        g.setFont(workspace::font(13.5f, juce::Font::bold));
        const auto previewText = nameEditor.getText().trim().isEmpty() ? juce::String("Channel") : nameEditor.getText().trim();
        g.drawFittedText(previewText,
                         juce::Rectangle<int>(static_cast<int>(iconRect.getRight() + 8.0f),
                                              static_cast<int>(previewArea.getY()),
                                              static_cast<int>(previewArea.getRight() - iconRect.getRight() - 16.0f),
                                              static_cast<int>(previewArea.getHeight())),
                         juce::Justification::centredLeft, 1);

        // Color swatches (Default + 18 colors in 2 rows of 10/9)
        const auto defBounds = swatchBounds(0);
        g.setColour(palette.raised);
        g.fillRoundedRectangle(defBounds, 4.0f);
        g.setColour(selectedColour == 0 ? palette.text : palette.line);
        g.drawRoundedRectangle(defBounds, 4.0f, selectedColour == 0 ? 2.0f : 1.0f);
        g.setColour(palette.muted);
        g.setFont(workspace::font(10.0f, juce::Font::bold));
        g.drawText("Auto", defBounds, juce::Justification::centred);

        for (std::size_t i = 0; i < channelColourSwatches.size(); ++i)
        {
            const auto r = swatchBounds(static_cast<int>(i + 1));
            const auto col = juce::Colour(channelColourSwatches[i]);
            g.setColour(col);
            g.fillRoundedRectangle(r, 4.0f);
            if (selectedColour == channelColourSwatches[i])
            {
                g.setColour(palette.text);
                g.drawRoundedRectangle(r.expanded(1.0f), 5.0f, 2.0f);
            }
        }

        // Icon grid (20 icons, 2 rows of 10)
        for (int i = 0; i < static_cast<int>(ChannelIcon::count); ++i)
        {
            const auto r = iconTileBounds(i);
            const bool active = selectedIcon == static_cast<std::uint16_t>(i);
            g.setColour(active ? activeColour.withAlpha(0.22f) : palette.panel);
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(active ? activeColour : palette.line);
            g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, active ? 1.5f : 1.0f);

            const auto iconToDraw = i == 0 ? autoDefaultIcon() : static_cast<ChannelIcon>(i);
            drawChannelIcon(g, iconToDraw, r.reduced(6.0f), active ? activeColour : palette.text);
        }
    }

    void resized() override
    {
        nameLabel.setBounds(16, 54, 60, 24);
        nameEditor.setBounds(76, 54, getWidth() - 92, 26);
        colourLabel.setBounds(16, 92, 120, 20);
        iconLabel.setBounds(16, 178, 120, 20);
        cancelButton.setBounds(getWidth() - 188, getHeight() - 38, 82, 26);
        applyButton.setBounds(getWidth() - 98, getHeight() - 38, 82, 26);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!e.mods.isLeftButtonDown())
            return;
        const auto pt = e.position;
        for (int i = 0; i <= static_cast<int>(channelColourSwatches.size()); ++i)
        {
            if (swatchBounds(i).contains(pt))
            {
                selectedColour = i == 0 ? 0u : channelColourSwatches[static_cast<std::size_t>(i - 1)];
                repaint();
                return;
            }
        }
        for (int i = 0; i < static_cast<int>(ChannelIcon::count); ++i)
        {
            if (iconTileBounds(i).contains(pt))
            {
                selectedIcon = static_cast<std::uint16_t>(i);
                repaint();
                return;
            }
        }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::returnKey)
        {
            confirm();
            return true;
        }
        if (key == juce::KeyPress::escapeKey)
        {
            if (onClose) onClose();
            return true;
        }
        return false;
    }

private:
    juce::Colour effectiveColour(const workspace::Palette& palette) const noexcept
    {
        if (selectedColour != 0)
            return juce::Colour(selectedColour);
        return isAudio ? palette.audio : palette.accent;
    }

    ChannelIcon autoDefaultIcon() const noexcept
    {
        if (isAutomation) return ChannelIcon::automation;
        if (isAudio)      return ChannelIcon::waveform;
        if (isVst3)       return ChannelIcon::plugin;
        return ChannelIcon::synth;
    }

    ChannelIcon resolvedPreviewIcon() const noexcept
    {
        if (selectedIcon > 0 && selectedIcon < static_cast<std::uint16_t>(ChannelIcon::count))
            return static_cast<ChannelIcon>(selectedIcon);
        return autoDefaultIcon();
    }

    static juce::Rectangle<float> swatchBounds(int index) noexcept
    {
        const int col = index % 10;
        const int row = index / 10;
        const float x = 16.0f + static_cast<float>(col) * 37.2f;
        const float y = 116.0f + static_cast<float>(row) * 28.0f;
        return { x, y, 32.0f, 22.0f };
    }

    static juce::Rectangle<float> iconTileBounds(int index) noexcept
    {
        const int col = index % 10;
        const int row = index / 10;
        const float x = 16.0f + static_cast<float>(col) * 37.2f;
        const float y = 202.0f + static_cast<float>(row) * 44.0f;
        return { x, y, 32.0f, 36.0f };
    }

    void confirm()
    {
        const auto trimmed = nameEditor.getText().trim().substring(0, 80);
        if (onApply && trimmed.isNotEmpty())
            onApply(trimmed, selectedColour, selectedIcon);
        if (onClose)
            onClose();
    }

    std::function<void(juce::String, std::uint32_t, std::uint16_t)> onApply;
    std::function<void()> onClose;
    bool isAutomation {};
    bool isAudio {};
    bool isVst3 {};
    std::uint32_t selectedColour {};
    std::uint16_t selectedIcon {};
    bool focusedOnce {};
    juce::Label nameLabel, colourLabel, iconLabel;
    juce::TextEditor nameEditor;
    juce::TextButton applyButton { "Apply" }, cancelButton { "Cancel" };
};

class LaneColourContent final : public juce::Component
{
public:
    LaneColourContent(const juce::String& name,
                      std::uint32_t currentColourArgb,
                      std::function<void(std::uint32_t)> applyCallback,
                      std::function<void()> closeCallback)
        : laneName(name),
          selectedColour(currentColourArgb),
          onApply(std::move(applyCallback)),
          onClose(std::move(closeCallback))
    {
        setWantsKeyboardFocus(true);

        colourLabel.setText("Color", juce::dontSendNotification);
        colourLabel.setFont(workspace::font(12.0f, juce::Font::bold));
        addAndMakeVisible(colourLabel);

        applyButton.onClick = [this] { confirm(); };
        cancelButton.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible(applyButton);
        addAndMakeVisible(cancelButton);

        setSize(400, 186);
    }

    void parentHierarchyChanged() override
    {
        if (isShowing() && !focusedOnce)
        {
            focusedOnce = true;
            juce::Component::SafePointer<LaneColourContent> safe(this);
            juce::MessageManager::callAsync([safe]
            {
                if (safe && safe->isShowing())
                    safe->grabKeyboardFocus();
            });
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        g.fillAll(palette.canvas);

        // Live preview pill
        const auto previewArea = juce::Rectangle<float>(16.0f, 12.0f, static_cast<float>(getWidth() - 32), 34.0f);
        const auto activeColour = selectedColour != 0u ? juce::Colour(selectedColour) : palette.signal;
        g.setColour(palette.panel);
        g.fillRoundedRectangle(previewArea, 5.0f);
        if (selectedColour != 0u)
        {
            g.setColour(activeColour.withAlpha(0.16f));
            g.fillRoundedRectangle(previewArea, 5.0f);
        }
        g.setColour(activeColour);
        g.fillRoundedRectangle(previewArea.withWidth(4.0f), 2.0f);
        g.setColour(activeColour.withAlpha(0.35f));
        g.drawRoundedRectangle(previewArea.reduced(0.5f), 5.0f, 1.0f);

        g.setColour(palette.text);
        g.setFont(workspace::font(13.5f, juce::Font::bold));
        const auto previewText = laneName.trim().isEmpty() ? juce::String("Lane") : laneName.trim();
        g.drawFittedText(previewText,
                         juce::Rectangle<int>(static_cast<int>(previewArea.getX() + 14.0f),
                                              static_cast<int>(previewArea.getY()),
                                              static_cast<int>(previewArea.getWidth() - 26.0f),
                                              static_cast<int>(previewArea.getHeight())),
                         juce::Justification::centredLeft, 1);

        // Color swatches (Auto + 18 colors in 2 rows of 10/9)
        const auto defBounds = swatchBounds(0);
        g.setColour(palette.raised);
        g.fillRoundedRectangle(defBounds, 4.0f);
        g.setColour(selectedColour == 0u ? palette.text : palette.line);
        g.drawRoundedRectangle(defBounds, 4.0f, selectedColour == 0u ? 2.0f : 1.0f);
        g.setColour(palette.muted);
        g.setFont(workspace::font(10.0f, juce::Font::bold));
        g.drawText("Auto", defBounds, juce::Justification::centred);

        for (std::size_t i = 0; i < channelColourSwatches.size(); ++i)
        {
            const auto r = swatchBounds(static_cast<int>(i + 1));
            const auto col = juce::Colour(channelColourSwatches[i]);
            g.setColour(col);
            g.fillRoundedRectangle(r, 4.0f);
            if (selectedColour == channelColourSwatches[i])
            {
                g.setColour(palette.text);
                g.drawRoundedRectangle(r.expanded(1.0f), 5.0f, 2.0f);
            }
        }
    }

    void resized() override
    {
        colourLabel.setBounds(16, 54, 120, 20);
        cancelButton.setBounds(getWidth() - 188, getHeight() - 38, 82, 26);
        applyButton.setBounds(getWidth() - 98, getHeight() - 38, 82, 26);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!e.mods.isLeftButtonDown())
            return;
        const auto pt = e.position;
        for (int i = 0; i <= static_cast<int>(channelColourSwatches.size()); ++i)
        {
            if (swatchBounds(i).contains(pt))
            {
                selectedColour = i == 0 ? 0u : channelColourSwatches[static_cast<std::size_t>(i - 1)];
                repaint();
                return;
            }
        }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::returnKey)
        {
            confirm();
            return true;
        }
        if (key == juce::KeyPress::escapeKey)
        {
            if (onClose) onClose();
            return true;
        }
        return false;
    }

private:
    static juce::Rectangle<float> swatchBounds(int index) noexcept
    {
        const int col = index % 10;
        const int row = index / 10;
        const float x = 16.0f + static_cast<float>(col) * 37.2f;
        const float y = 78.0f + static_cast<float>(row) * 28.0f;
        return { x, y, 32.0f, 22.0f };
    }

    void confirm()
    {
        if (onApply)
            onApply(selectedColour);
        if (onClose)
            onClose();
    }

    juce::String laneName;
    std::uint32_t selectedColour {};
    std::function<void(std::uint32_t)> onApply;
    std::function<void()> onClose;
    bool focusedOnce {};
    juce::Label colourLabel;
    juce::TextButton applyButton { "Apply" }, cancelButton { "Cancel" };
};

class CustomizeDialogWindow final : public juce::DialogWindow
{
public:
    CustomizeDialogWindow(const juce::String& title, juce::Colour bg)
        : juce::DialogWindow(title, bg, true)
    {
        setUsingNativeTitleBar(true);
        setResizable(false, false);
    }

    void closeButtonPressed() override
    {
        exitModalState(0);
        setVisible(false);
    }
};
} // namespace

void showChannelCustomizeDialog(
    juce::Component* parent,
    const engine::SamplerChannel& channel,
    std::function<void(juce::String name, std::uint32_t colourArgb, std::uint16_t iconId)> onApply)
{
    const auto bg = parent != nullptr ? workspace::colours(*parent).canvas : juce::Colour(0xff20242a);
    auto* window = new CustomizeDialogWindow("Customize Channel - " + channel.name, bg);
    auto content = std::make_unique<CustomizeContent>(
        channel,
        std::move(onApply),
        [safeWin = juce::Component::SafePointer<CustomizeDialogWindow>(window)]
        {
            if (safeWin)
                safeWin->closeButtonPressed();
        });
    window->setContentOwned(content.release(), true);
    window->centreAroundComponent(parent, window->getWidth(), window->getHeight());
    window->enterModalState(true, nullptr, true);
}

void showLaneColourDialog(
    juce::Component* parent,
    const juce::String& laneName,
    std::uint32_t currentColourArgb,
    std::function<void(std::uint32_t colourArgb)> onApply)
{
    const auto bg = parent != nullptr ? workspace::colours(*parent).canvas : juce::Colour(0xff20242a);
    auto* window = new CustomizeDialogWindow("Lane Color - " + laneName, bg);
    auto content = std::make_unique<LaneColourContent>(
        laneName,
        currentColourArgb,
        std::move(onApply),
        [safeWin = juce::Component::SafePointer<CustomizeDialogWindow>(window)]
        {
            if (safeWin)
                safeWin->closeButtonPressed();
        });
    window->setContentOwned(content.release(), true);
    window->centreAroundComponent(parent, window->getWidth(), window->getHeight());
    window->enterModalState(true, nullptr, true);
}
} // namespace musika::ui
