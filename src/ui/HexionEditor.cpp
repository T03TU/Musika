// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "HexionEditor.h"
#include "../hexion/Engine.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace musika::ui
{
using namespace hexion;
namespace
{
constexpr int gap = 8;

void label(juce::Label& component, const juce::String& text, float size, juce::Colour colour)
{
    component.setText(text, juce::dontSendNotification);
    component.setFont(juce::Font(juce::FontOptions(size)));
    component.setColour(juce::Label::textColourId, colour);
}

juce::StringArray options(const juce::String& items)
{
    return juce::StringArray::fromTokens(items, "|", "");
}

class DialLook final : public juce::LookAndFeel_V4
{
public:
    explicit DialLook(const workspace::PluginColours& c) : colours(c) {}

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float position,
                          float start, float end, juce::Slider& slider) override
    {
        const auto box = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                               static_cast<float>(w), static_cast<float>(h)).reduced(4);
        const auto center = box.getCentre();
        const auto radius = std::min(box.getWidth(), box.getHeight()) * .5f;
        const auto zero = slider.valueToProportionOfLength(0);
        const auto middle = std::lerp(start, end, static_cast<float>(zero));
        const auto angle = std::lerp(start, end, position);
        const auto fill = slider.findColour(juce::Slider::rotarySliderFillColourId);
        g.setColour(colours.bg);
        g.fillEllipse(box.withSizeKeepingCentre(2 * radius, 2 * radius));
        juce::Path path;
        path.addCentredArc(center.x, center.y, radius, radius, 0, start, end, true);
        g.setColour(colours.border);
        g.strokePath(path, juce::PathStrokeType(1.5f));
        if (std::abs(middle - angle) > .001f)
        {
            path.clear();
            path.addCentredArc(center.x, center.y, radius, radius, 0, std::min(middle, angle), std::max(middle, angle), true);
            g.setColour(fill);
            g.strokePath(path, juce::PathStrokeType(2.f));
        }
        g.setColour(position == static_cast<float>(zero) ? colours.textSec : colours.ink);
        const auto point = center.getPointOnCircumference(radius - 2, angle);
        g.drawLine({ center, point }, 1.3f);
    }

private:
    const workspace::PluginColours& colours;
};
}

struct HexionEditor::Field
{
    struct RightClickHook final : juce::MouseListener
    {
        std::function<void(juce::Component&)> onPopup;
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && onPopup && e.eventComponent != nullptr)
                onPopup(*e.eventComponent);
        }
    };

    ~Field()
    {
        if (autoHook)
        {
            slider.removeMouseListener(autoHook.get());
            name.removeMouseListener(autoHook.get());
        }
    }

    juce::Component body;
    juce::Label name;
    juce::Slider slider;
    juce::ComboBox choices;
    juce::ToggleButton toggle;
    std::function<float()> get;
    std::function<void(float)> set;
    std::optional<engine::AutomationTarget> autoTarget;
    std::unique_ptr<RightClickHook> autoHook;
    int min {};
    enum { number, choice, binary } type {};

    void update()
    {
        const auto value = get();
        if (type == choice) choices.setSelectedId(static_cast<int>(value) - min + 1, juce::dontSendNotification);
        else if (type == binary) toggle.setToggleState(value != 0, juce::dontSendNotification);
        else slider.setValue(value, juce::dontSendNotification);
    }

    void place(juce::Rectangle<int> bounds)
    {
        body.setBounds(bounds);
        auto local = body.getLocalBounds().reduced(3, 2);
        if (type == binary) { toggle.setBounds(local); return; }
        name.setBounds(local.removeFromLeft(local.getWidth() * 45 / 100));
        if (type == choice) choices.setBounds(local);
        else slider.setBounds(local);
    }
};

class HexionEditor::Matrix final : public juce::Component
{
public:
    Matrix(HexionEditor& owner, const workspace::PluginColours& palette)
        : editor(owner), colours(palette), look(palette)
    {
        addAndMakeVisible(title); label(title, "Routing matrix", 17, colours.ink);
        addAndMakeVisible(fm); addAndMakeVisible(rm); addAndMakeVisible(readout);
        label(readout, "Focus a route to edit its value", 12, colours.textSec);
        fm.onClick = [this] { ring = false; refresh(); };
        rm.onClick = [this] { ring = true; refresh(); };
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < rows; ++c)
            {
                auto& dial = dials[r][c];
                const auto name = routeName(r, c);
                dial.setName(name); dial.setTitle(name); dial.setDescription(name);
                dial.setLookAndFeel(&look);
                dial.setSliderStyle(juce::Slider::RotaryVerticalDrag);
                dial.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
                dial.setRange((c == 6 || (r < operators && c < operators)) ? -100 : 0, 100, 1);
                dial.setDoubleClickReturnValue(true, 0);
                dial.setWantsKeyboardFocus(true);
                dial.onDragStart = [this] { editor.beginGesture(); };
                dial.onDragEnd = [this] { editor.finishGesture(); refresh(); };
                dial.onValueChange = [this, r, c, &dial]
                {
                    value(r, c) = .01f * static_cast<float>(dial.getValue());
                    showValue(r, c);
                    editor.change();
                };
                dial.changedFocus = [this, r, c] { showValue(r, c); };
                addAndMakeVisible(dial);
            }
        refresh();
    }

    ~Matrix() override
    {
        for (auto& row : dials) for (auto& dial : row) dial.setLookAndFeel(nullptr);
    }

    void applyTheme()
    {
        refresh();
        for (auto& row : dials)
            for (auto& dial : row)
                dial.repaint();
        repaint();
    }

    void refresh()
    {
        title.setColour(juce::Label::textColourId, colours.ink);
        readout.setColour(juce::Label::textColourId, hasFocus ? colours.ink : colours.textSec);
        fm.setToggleState(!ring, juce::dontSendNotification); rm.setToggleState(ring, juce::dontSendNotification);
        fm.setColour(juce::TextButton::buttonColourId, colours.surface);
        rm.setColour(juce::TextButton::buttonColourId, colours.surface);
        fm.setColour(juce::TextButton::buttonOnColourId, colours.warn.withAlpha(colours.isLight ? .28f : .45f));
        rm.setColour(juce::TextButton::buttonOnColourId, colours.audio.withAlpha(colours.isLight ? .28f : .45f));
        fm.setColour(juce::TextButton::textColourOffId, colours.ink);
        fm.setColour(juce::TextButton::textColourOnId, colours.ink);
        rm.setColour(juce::TextButton::textColourOffId, colours.ink);
        rm.setColour(juce::TextButton::textColourOnId, colours.ink);
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < rows; ++c)
            {
                auto& d = dials[r][c];
                d.setValue(100 * value(r, c), juce::dontSendNotification);
                d.setColour(juce::Slider::rotarySliderFillColourId,
                            r >= operators || c >= operators ? colours.signal : ring ? colours.audio : colours.warn);
                d.setTooltip(routeName(r, c) + L" \u00b7 " + juce::String(d.getValue(), 0) + "%");
            }
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(colours.surface); g.fillRoundedRectangle(getLocalBounds().toFloat(), 8);
        g.setColour(colours.border); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f), 8, 1);
        g.setColour(colours.textSec);
        g.setFont(juce::FontOptions(cell < 31 ? 11.f : 12.f));
        for (int c = 0; c < rows; ++c)
        {
            const auto name = c < operators ? juce::String(c + 1) : juce::String(c == 6 ? "PAN" : c == 7 ? "FX" : "OUT");
            g.drawText(name, left + c * cell, top - 20, cell, 20, juce::Justification::centred);
        }
        for (int r = 0; r < rows; ++r)
        {
            const auto name = r < operators ? "OP " + juce::String(r + 1) : "F" + juce::String(r - operators + 1);
            g.setColour(r < operators ? colours.textSec : colours.signal);
            g.drawText(name, 5, top + r * cell, left - 8, cell, juce::Justification::centredRight);
        }
        g.setColour(colours.border);
        g.drawVerticalLine(left + operators * cell, static_cast<float>(top - 20), static_cast<float>(top + rows * cell));
        g.drawHorizontalLine(top + operators * cell, 9.f, static_cast<float>(left + rows * cell));
    }

    void resized() override
    {
        auto body = getLocalBounds().reduced(9);
        auto header = body.removeFromTop(27);
        rm.setBounds(header.removeFromRight(42)); header.removeFromRight(4);
        fm.setBounds(header.removeFromRight(42)); title.setBounds(header);
        cell = std::max(20, std::min((getWidth() - left - 8) / rows, (getHeight() - 95) / rows));
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < rows; ++c)
                dials[r][c].setBounds(left + c * cell, top + r * cell, cell, cell);
        readout.setBounds(9, top + rows * cell + 7, body.getWidth(), 26);
    }

private:
    class Dial final : public juce::Slider
    {
    public:
        bool keyPressed(const juce::KeyPress& key) override
        {
            const auto step = key.getModifiers().isShiftDown() ? 10 : 1;
            if (key == juce::KeyPress::leftKey || key == juce::KeyPress::downKey)
                setValue(getValue() - step, juce::sendNotificationSync);
            else if (key == juce::KeyPress::rightKey || key == juce::KeyPress::upKey)
                setValue(getValue() + step, juce::sendNotificationSync);
            else if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
                setValue(0, juce::sendNotificationSync);
            else return Slider::keyPressed(key);
            return true;
        }
        void focusGained(FocusChangeType type) override
        {
            Slider::focusGained(type);
            if (changedFocus) changedFocus();
        }
        std::function<void()> changedFocus;
    };

    float& value(int r, int c)
    {
        auto& p = editor.model;
        if (c == 6) return p.route[r].pan;
        if (c == 7) return p.route[r].fx;
        if (c == 8) return p.route[r].out;
        if (r >= operators) return p.filterInput[r - operators][c];
        return (ring ? p.rm : p.fm)[r][c];
    }

    static juce::String routeName(int r, int c)
    {
        auto dest = r < operators ? "OP " + juce::String(r + 1) : "Filter " + juce::String(r - operators + 1);
        if (c == 6) return dest + " pan";
        if (c == 7) return dest + L" \u2192 FX";
        if (c == 8) return dest + L" \u2192 OUT";
        return "OP " + juce::String(c + 1) + L" \u2192 " + dest;
    }

    void showValue(int r, int c)
    {
        hasFocus = true;
        const auto prefix = r < operators && c < operators ? (ring ? "RM  " : "FM  ") : "";
        const auto text = prefix + routeName(r, c) + "    " + juce::String(value(r, c) * 100, 0) + "%";
        label(readout, text, 12, colours.ink);
        dials[r][c].setTooltip(text);
    }

    HexionEditor& editor;
    const workspace::PluginColours& colours;
    DialLook look;
    juce::Label title, readout;
    juce::TextButton fm { "FM" }, rm { "RM" };
    std::array<std::array<Dial, rows>, rows> dials;
    int cell { 30 };
    static constexpr int left = 41, top = 60;
    bool ring {};
    bool hasFocus {};
};

class HexionEditor::Pad final : public juce::Component
{
public:
    Pad(HexionEditor& owner, const workspace::PluginColours& c)
        : editor(owner), colours(c)
    {
        setTitle("Mod X / Y pad");
    }
    void paint(juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat().reduced(1);
        g.setColour(colours.surface); g.fillRoundedRectangle(box, 4);
        g.setColour(colours.border); g.drawRoundedRectangle(box, 4, 1);
        g.drawVerticalLine(getWidth() / 2, 3.f, box.getBottom() - 2);
        g.drawHorizontalLine(getHeight() / 2, 3.f, box.getRight() - 2);
        const auto position = box.reduced(5).getRelativePoint(editor.model.global[main::x], 1 - editor.model.global[main::y]);
        g.setColour(colours.audio); g.fillEllipse(juce::Rectangle<float>(8, 8).withCentre(position));
        if (editor.channelId > 0 && (editor.queryAutomatedValue || editor.flashState.target.has_value()))
        {
            const engine::AutomationTarget tx { engine::AutomationDomain::hexion, editor.channelId, -1,
                                                 engine::AutomationParam::hxX, -1 };
            const engine::AutomationTarget ty { engine::AutomationDomain::hexion, editor.channelId, -1,
                                                 engine::AutomationParam::hxY, -1 };
            const auto vx = editor.queryAutomatedValue ? editor.queryAutomatedValue(tx) : std::nullopt;
            const auto vy = editor.queryAutomatedValue ? editor.queryAutomatedValue(ty) : std::nullopt;
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            if (vx || vy)
            {
                const float ax = static_cast<float>(vx.value_or(editor.model.global[main::x]));
                const float ay = static_cast<float>(vy.value_or(editor.model.global[main::y]));
                const auto modPos = box.reduced(5).getRelativePoint(ax, 1.0f - ay);
                g.setColour(colours.warn);
                g.drawEllipse(juce::Rectangle<float>(10.0f, 10.0f).withCentre(modPos), 1.6f);
            }
            if (editor.flashState.isActiveFor(tx, nowMs) || editor.flashState.isActiveFor(ty, nowMs))
            {
                g.setColour(colours.warn);
                g.drawRoundedRectangle(box, 4.0f, 1.8f);
            }
        }
        g.setColour(colours.textSec); g.setFont(juce::FontOptions(10));
        g.drawText("X / Y", getLocalBounds().reduced(4), juce::Justification::bottomLeft);
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu())
        {
            if (editor.channelId <= 0 || (!editor.onCreateAutomationClip && !editor.onLinkToAutomationClip))
                return;
            const engine::AutomationTarget tx { engine::AutomationDomain::hexion, editor.channelId, -1,
                                                 engine::AutomationParam::hxX, -1, "Hexion: X" };
            const engine::AutomationTarget ty { engine::AutomationDomain::hexion, editor.channelId, -1,
                                                 engine::AutomationParam::hxY, -1, "Hexion: Y" };
            const auto clips = editor.listAutomationClips ? editor.listAutomationClips()
                                                            : std::vector<std::pair<int, juce::String>> {};
            juce::PopupMenu menu;
            juce::PopupMenu subX, subY;
            addAutomationMenuItems(subX, clips, 1001, 1100);
            addAutomationMenuItems(subY, clips, 2001, 2100);
            menu.addSubMenu("Mod X", subX);
            menu.addSubMenu("Mod Y", subY);
            juce::Component::SafePointer<HexionEditor> safeEd(&editor);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                [safeEd, tx, ty, clips](int choice)
                {
                    if (!safeEd || choice == 0)
                        return;
                    if (!handleAutomationMenuChoice(choice, tx, clips,
                                                    safeEd->onCreateAutomationClip, safeEd->onLinkToAutomationClip, 1001, 1100))
                        handleAutomationMenuChoice(choice, ty, clips,
                                                   safeEd->onCreateAutomationClip, safeEd->onLinkToAutomationClip, 2001, 2100);
                });
            return;
        }
        editor.beginGesture();
        mouseDrag(event);
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!editor.dragging)
            return;
        const auto box = getLocalBounds().toFloat().reduced(6);
        editor.model.global[main::x] = std::clamp((event.position.x - box.getX()) / box.getWidth(), 0.f, 1.f);
        editor.model.global[main::y] = std::clamp(1 - (event.position.y - box.getY()) / box.getHeight(), 0.f, 1.f);
        editor.change(); editor.refreshFields(); repaint();
    }
    void mouseUp(const juce::MouseEvent&) override { if (editor.dragging) editor.finishGesture(); }

private:
    HexionEditor& editor;
    const workspace::PluginColours& colours;
};

class HexionEditor::Plot final : public juce::Component
{
public:
    Plot(HexionEditor& owner, const workspace::PluginColours& c, Graph which)
        : editor(owner), colours(c), type(which)
    {
        constexpr std::array names { "Waveform", "Harmonics", "Filter response", "Waveshaper", "Articulation curve" };
        setTitle(names[static_cast<std::size_t>(which)]);
        setWantsKeyboardFocus(type == Graph::transfer || type == Graph::curve);
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(colours.bg);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 6);
        const auto bounds = area();
        g.setColour(colours.border);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f), 6, 1);
        for (int i = 1; i < 8; ++i)
        {
            const auto x = bounds.getX() + bounds.getWidth() * static_cast<float>(i) / 8.f;
            g.drawVerticalLine(juce::roundToInt(x), bounds.getY(), bounds.getBottom());
        }
        const bool unipolar = type == Graph::harmonics && !editor.phaseBars;
        const auto mid = unipolar ? bounds.getBottom() : bounds.getCentreY();
        g.drawHorizontalLine(juce::roundToInt(mid), bounds.getX(), bounds.getRight());
        const auto accent = type == Graph::response || type == Graph::transfer ? colours.signal
                          : type == Graph::curve ? colours.accent : colours.warn;
        g.setColour(accent);
        const auto toY = [&](float value)
        {
            return unipolar ? bounds.getBottom() - bounds.getHeight() * std::clamp(value, 0.f, 1.f)
                            : bounds.getCentreY() - .5f * bounds.getHeight() * std::clamp(value, -1.f, 1.f);
        };
        if (type == Graph::harmonics)
        {
            const auto& osc = editor.model.osc[editor.module - 1];
            const auto& data = editor.phaseBars ? osc.phases : osc.amplitudes;
            for (int i = 0; i < partials; ++i)
            {
                const auto width = bounds.getWidth() / partials;
                g.setColour(i == editor.partial ? colours.audio : accent);
                const auto x = bounds.getX() + width * (static_cast<float>(i) + .5f);
                const auto y = toY(data[i]);
                g.drawLine(x, mid, x, y, std::max(1.f, width * .85f));
            }
        }
        else
        {
            const auto span = editor.graphSpan(type);
            juce::Path path;
            const auto resolution = std::max(2, static_cast<int>(bounds.getWidth()));
            for (int i = 0; i <= resolution; ++i)
            {
                const auto t = static_cast<float>(i) / static_cast<float>(resolution);
                const auto y = toY(sample(t, span));
                const auto x = bounds.getX() + t * bounds.getWidth();
                if (i == 0) path.startNewSubPath(x, y); else path.lineTo(x, y);
            }
            g.strokePath(path, juce::PathStrokeType(1.7f));
        }

        if (type == Graph::transfer || type == Graph::curve)
        {
            const auto& points = editor.points(type);
            for (std::size_t i = 0; i < points.size(); ++i)
            {
                const auto& p = points[i];
                if (p.time > editor.graphSpan(type)) continue;
                const auto x = bounds.getX() + p.time / editor.graphSpan(type) * bounds.getWidth();
                const auto y = toY(p.value);
                const auto selected = static_cast<int>(i) == editor.point;
                g.setColour(selected ? colours.ink : accent);
                g.fillEllipse(juce::Rectangle<float>(selected ? 9.f : 6.f, selected ? 9.f : 6.f).withCentre({ x, y }));
                if (type == Graph::curve && editor.source == art::env)
                {
                    const auto& c = editor.currentCurve();
                    const auto index = static_cast<int>(i);
                    juce::String marker;
                    if (index == c.sustain) marker << "S ";
                    if (index == c.loopStart) marker << "L ";
                    if (index == c.loopEnd) marker << "R ";
                    if (p.step != 0) marker << (p.step > 0 ? L"+" : L"\u2212");
                    g.drawText(marker, static_cast<int>(x) - 15, static_cast<int>(y) - 18, 35, 14, juce::Justification::centred);
                }
            }
        }
        g.setColour(colours.textSec);
        g.setFont(juce::FontOptions(11));
        const auto unit = type == Graph::response ? "20 Hz                                     20 kHz"
            : type == Graph::harmonics ? "1                                                           256"
            : type == Graph::curve && editor.source == art::env
                ? "0                                 " + juce::String(editor.envelopeSpan, 2)
                          + (editor.currentCurve().sync ? " beats" : " s") : "";
        g.drawText(unit, getLocalBounds().withTrimmedTop(getHeight() - 18).reduced(8, 0), juce::Justification::centredLeft);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (type == Graph::wave || type == Graph::response) return;
        if (type == Graph::harmonics)
        {
            editor.beginGesture();
            mouseDrag(e);
            return;
        }
        const auto selected = hit(e.position);
        editor.point = selected;
        if (e.mods.isPopupMenu())
        {
            editor.removeCurvePoint(selected);
            return;
        }
        editor.beginGesture();
        if (selected < 0)
            mouseDrag(e);
        else
        {
            editor.refreshFields();
            repaint();
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!editor.dragging) return;
        const auto bounds = area();
        const auto x = std::clamp((e.position.x - bounds.getX()) / bounds.getWidth(), 0.f, 1.f);
        const auto y = std::clamp((bounds.getBottom() - e.position.y) / bounds.getHeight(), 0.f, 1.f);
        if (type == Graph::harmonics)
        {
            auto& osc = editor.model.osc[editor.module - 1];
            const auto index = std::min(partials - 1, static_cast<int>(x * partials));
            auto& values = editor.phaseBars ? osc.phases : osc.amplitudes;
            const auto next = editor.phaseBars ? 2 * y - 1 : y;
            if (previousPartial >= 0 && previousPartial != index)
            {
                const auto start = values[previousPartial];
                const auto from = std::min(previousPartial, index), to = std::max(previousPartial, index);
                for (int i = from; i <= to; ++i)
                    values[i] = std::lerp(start, next, static_cast<float>(i - previousPartial) / static_cast<float>(index - previousPartial));
            }
            values[index] = next;
            previousPartial = editor.partial = index;
            editor.change();
            editor.refreshFields();
        }
        else if (type == Graph::curve || type == Graph::transfer)
            editor.editCurvePoint(editor.point, x * editor.graphSpan(type), 2 * y - 1);
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        previousPartial = -1;
        editor.finishGesture();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            editor.removeCurvePoint(editor.point);
            return true;
        }
        return false;
    }

private:
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced(10, 12).withTrimmedBottom(11); }

    float sample(float t, float span) const
    {
        if (type == Graph::wave)
            return editor.published->tables[editor.module - 1]->sample(t, 256, false);
        if (type == Graph::response)
        {
            const auto db = 20 * std::log10(std::max(.00001f,
                filterMagnitude(editor.model.filter[editor.module - 7], 20 * std::pow(1000.f, t), editor.rate)));
            return (db + 18) / 42;
        }
        if (type == Graph::curve && editor.source == art::lfo && editor.currentCurve().points.empty())
            return std::sin(2 * std::numbers::pi_v<float> * t);
        if (type == Graph::transfer)
            return splineValue(editor.points(type), t);
        return curveValue(editor.points(type), t * span);
    }

    int hit(juce::Point<float> position) const
    {
        const auto b = area();
        const auto& points = editor.points(type);
        for (std::size_t i = 0; i < points.size(); ++i)
        {
            const auto& p = points[i];
            const auto location = b.getRelativePoint(p.time / editor.graphSpan(type), .5f * (1 - p.value));
            if (position.getDistanceFrom(location) <= 9.f) return static_cast<int>(i);
        }
        return -1;
    }

    HexionEditor& editor;
    const workspace::PluginColours& colours;
    Graph type;
    int previousPartial { -1 };
};

HexionEditor::HexionEditor(std::shared_ptr<const Patch> patch, double sampleRate)
    : published(std::move(patch)), model(*published), rate(sampleRate),
      matrix(std::make_unique<Matrix>(*this, colours)), pad(std::make_unique<Pad>(*this, colours))
{
    setOpaque(true);
    addAndMakeVisible(title); label(title, "HEXION", 25, colours.audio);
    addAndMakeVisible(patchLabel); label(patchLabel, "Patch", 13, colours.textSec);
    addAndMakeVisible(presets);
    presets.setTitle("Factory patch");
    styleComboBox(presets);
    for (std::size_t i = 0; i < presetNames.size(); ++i)
        presets.addItem(presetNames[i], static_cast<int>(i + 1));
    presets.onChange = [this] { if (presets.getSelectedId() > 0) setPreset(presets.getSelectedId() - 1); };
    syncPresetBox();
    addAndMakeVisible(*pad); addAndMakeVisible(*matrix);
    addAndMakeVisible(performance);
    label(performance, {}, 12, colours.textSec);
    performance.setJustificationType(juce::Justification::centredRight);
    performance.setTooltip("Audio CPU is the share of the audio buffer deadline used by Musika. RAM is the Musika process working set.");
    constexpr std::array names { "MAIN", "OP 1", "OP 2", "OP 3", "OP 4", "OP 5", "OP 6", "FILT 1", "FILT 2", "FILT 3", "FX" };
    for (int i = 0; i < static_cast<int>(tabs.size()); ++i)
    {
        auto& tab = tabs[static_cast<std::size_t>(i)];
        tab.setButtonText(names[static_cast<std::size_t>(i)]);
        tab.onClick = [this, i] { setModule(i); };
        addAndMakeVisible(tab);
    }
    refreshTabColours();
    addAndMakeVisible(pageTitle);
    addAndMakeVisible(viewport);
    viewport.setViewedComponent(&page, false);
    viewport.setScrollBarsShown(true, false);
    addAndMakeVisible(keyboard);
    keyboard.setAvailableRange(48, 76);
    keyboard.setLowestVisibleKey(48);
    keyboard.setWantsKeyboardFocus(false);
    keyboard.setScrollButtonsVisible(false);
    refreshKeyboardColours();
    keys.addListener(this);
    setModule(1);
    setSize(1110, 700);
    startTimerHz(60);
}

HexionEditor::~HexionEditor()
{
    stopTimer();
    releaseKeys();
    keys.removeListener(this);
    viewport.setViewedComponent(nullptr, false);
}

void HexionEditor::resized()
{
    auto area = getLocalBounds().reduced(12);
    auto header = area.removeFromTop(54);
    title.setBounds(header.removeFromLeft(132));
    patchLabel.setBounds(header.removeFromLeft(46));
    auto select = header.removeFromLeft(std::min(265, header.getWidth() / 2));
    presets.setBounds(select.withSizeKeepingCentre(select.getWidth(), 29));
    pad->setBounds(header.removeFromRight(105).reduced(0, 4));
    performance.setBounds(header.reduced(gap, 0));
    area.removeFromTop(gap);
    auto bar = area.removeFromTop(30);
    for (std::size_t i = 0; i < tabs.size(); ++i)
    {
        auto part = bar.removeFromLeft(bar.getWidth() / static_cast<int>(tabs.size() - i));
        tabs[i].setBounds(part.reduced(2, 0));
    }
    area.removeFromTop(gap);
    auto keysArea = area.removeFromBottom(57);
    keyboard.setBounds(keysArea);
    keyboard.setKeyWidth(static_cast<float>(keysArea.getWidth()) / 17.f);
    area.removeFromBottom(gap);
    const auto matrixWidth = std::clamp(area.getWidth() * 35 / 100, 302, 405);
    matrix->setBounds(area.removeFromRight(matrixWidth));
    area.removeFromRight(gap);
    pageTitle.setBounds(area.removeFromTop(27));
    viewport.setBounds(area);
    layoutPage();
}

void HexionEditor::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colours.bg);
}

juce::Colour HexionEditor::moduleAccent() const noexcept
{
    return (module == 0 || module > rows) ? colours.audio
         : (module <= operators) ? colours.warn
         : colours.signal;
}

void HexionEditor::refreshTabColours()
{
    for (int i = 0; i < static_cast<int>(tabs.size()); ++i)
    {
        auto& tab = tabs[static_cast<std::size_t>(i)];
        const auto tabAccent = (i == 0 || i == 10 ? colours.audio : i < 7 ? colours.warn : colours.signal);
        tab.setColour(juce::TextButton::buttonColourId, colours.surface);
        tab.setColour(juce::TextButton::buttonOnColourId, tabAccent.withAlpha(colours.isLight ? .26f : .38f));
        tab.setColour(juce::TextButton::textColourOffId, colours.ink);
        tab.setColour(juce::TextButton::textColourOnId, colours.ink);
    }
}

void HexionEditor::refreshKeyboardColours()
{
    keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, colours.warn.withAlpha(.6f));
    keyboard.setColour(juce::MidiKeyboardComponent::whiteNoteColourId,
                       colours.isLight ? juce::Colour(0xffffffff) : juce::Colour(0xffeef2f6));
    keyboard.setColour(juce::MidiKeyboardComponent::blackNoteColourId,
                       colours.isLight ? juce::Colour(0xff2b323d) : juce::Colour(0xff1b212c));
    keyboard.setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, colours.border);
    keyboard.setColour(juce::MidiKeyboardComponent::shadowColourId,
                       colours.isLight ? juce::Colours::black.withAlpha(0.18f) : juce::Colours::black.withAlpha(0.45f));
    keyboard.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, colours.audio.withAlpha(0.28f));
}

void HexionEditor::styleComboBox(juce::ComboBox& combo) const
{
    combo.setColour(juce::ComboBox::backgroundColourId, colours.canvas);
    combo.setColour(juce::ComboBox::outlineColourId, colours.border);
    combo.setColour(juce::ComboBox::textColourId, colours.ink);
    combo.setColour(juce::ComboBox::arrowColourId, colours.textSec);
}

void HexionEditor::styleSlider(juce::Slider& slider, juce::Colour trackColour) const
{
    slider.setColour(juce::Slider::trackColourId, trackColour);
    slider.setColour(juce::Slider::thumbColourId, colours.accent);
    slider.setColour(juce::Slider::backgroundColourId, colours.canvas);
    slider.setColour(juce::Slider::textBoxTextColourId, colours.ink);
    slider.setColour(juce::Slider::textBoxBackgroundColourId, colours.canvas);
    slider.setColour(juce::Slider::textBoxOutlineColourId, colours.border);
}

void HexionEditor::applyTheme(const WorkspaceTheme& theme)
{
    colours = theme.pluginColours();
    sendLookAndFeelChange();
    const auto activeAccent = moduleAccent();
    title.setColour(juce::Label::textColourId, colours.audio);
    patchLabel.setColour(juce::Label::textColourId, colours.textSec);
    pageTitle.setColour(juce::Label::textColourId, activeAccent);
    performance.setColour(juce::Label::textColourId, lastAudioLoadHigh ? colours.warn : colours.textSec);
    styleComboBox(presets);
    refreshTabColours();
    refreshKeyboardColours();
    matrix->applyTheme();
    for (const auto& fPtr : fields)
    {
        auto& f = *fPtr;
        f.name.setColour(juce::Label::textColourId, colours.textSec);
        if (f.type == Field::number)
            styleSlider(f.slider, activeAccent);
        else if (f.type == Field::choice)
            styleComboBox(f.choices);
        else if (f.type == Field::binary)
        {
            f.toggle.setColour(juce::ToggleButton::textColourId, colours.ink);
            f.toggle.setColour(juce::ToggleButton::tickColourId, activeAccent);
            f.toggle.setColour(juce::ToggleButton::tickDisabledColourId, colours.textMuted);
        }
    }
    for (const auto& item : pageItems)
    {
        if (auto* heading = dynamic_cast<juce::Label*>(item.get()))
            heading->setColour(juce::Label::textColourId, colours.ink);
        else if (auto* combo = dynamic_cast<juce::ComboBox*>(item.get()))
            styleComboBox(*combo);
    }
    for (auto* plot : plots)
        plot->repaint();
    pad->repaint();
    keyboard.repaint();
    repaint();
}

void HexionEditor::paintOverChildren(juce::Graphics& g)
{
    if (channelId <= 0 || (!queryAutomatedValue && !flashState.target.has_value()))
        return;

    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(viewport.getBounds());

    for (const auto& fPtr : fields)
    {
        const auto& f = *fPtr;
        if (!f.autoTarget || f.type != Field::number || !f.slider.isShowing())
            continue;
        auto target = *f.autoTarget;
        target.objectId = channelId;
        const auto v = queryAutomatedValue ? queryAutomatedValue(target) : std::nullopt;
        const bool flash = flashState.isActiveFor(target, nowMs);
        if (!v && !flash)
            continue;
        const auto r = getLocalArea(&f.body, f.slider.getBounds()).toFloat().withTrimmedRight(78.0f);
        paintLinearAutomationIndicator(g, r, false, v, flash);
    }
}

void HexionEditor::setChannelId(int id)
{
    if (channelId != id)
    {
        channelId = id;
        rebuild();
    }
}

void HexionEditor::animateTarget(const engine::AutomationTarget& target)
{
    if (target.domain != engine::AutomationDomain::hexion || target.objectId != channelId)
        return;
    flashState.trigger(target);
    repaint();
    pad->repaint();
    juce::Timer::callAfterDelay(780, [safe = SafePointer(this)]
    {
        if (safe)
        {
            safe->repaint();
            safe->pad->repaint();
        }
    });
}

void HexionEditor::repaintAutomationIndicators()
{
    if (queryAutomatedValue || flashState.target.has_value())
    {
        repaint();
        pad->repaint();
    }
}

void HexionEditor::handleNoteOn(juce::MidiKeyboardState*, int, int pitch, float velocity)
{
    if (onPreview) onPreview(pitch, std::max(1, juce::roundToInt(127 * velocity)));
}

void HexionEditor::handleNoteOff(juce::MidiKeyboardState*, int, int pitch, float)
{
    if (onPreview) onPreview(pitch, 0);
}

void HexionEditor::releaseKeys() { keys.allNotesOff(0); }

void HexionEditor::beginGesture()
{
    dragging = true;
}

void HexionEditor::finishGesture()
{
    dragging = false;
    if (changed) submit(true);
}

void HexionEditor::change(bool custom)
{
    if (custom)
    {
        model.preset = -1;
        syncPresetBox();
    }
    changed = pending = true;
    if (!dragging) submit(true);
    for (auto* plot : plots) plot->repaint();
    pad->repaint();
}

void HexionEditor::submit(bool commit)
{
    if (pending)
    {
        published = compile(model, published.get());
        pending = false;
    }
    if (onEdit) onEdit(published, commit);
    if (commit) changed = false;
}

void HexionEditor::timerCallback()
{
    if (pending)
    {
        submit(false);
        for (auto* plot : plots) plot->repaint();
    }
    const auto now = juce::Time::getMillisecondCounter();
    if (readPerformance && now - lastPerformanceRead >= 250)
    {
        lastPerformanceRead = now;
        const auto load = readPerformance();
        juce::StringArray stats;
        if (load.audioLoad)
            stats.add("Audio CPU " + juce::String(*load.audioLoad * 100, 0) + "%");
        if (load.residentBytes)
            stats.add("RAM " + juce::String(static_cast<double>(*load.residentBytes) / (1024 * 1024), 0) + " MiB");
        lastAudioLoadHigh = load.audioLoad && *load.audioLoad > .85;
        performance.setText(stats.joinIntoString("  |  "), juce::dontSendNotification);
        performance.setColour(juce::Label::textColourId, lastAudioLoadHigh ? colours.warn : colours.textSec);
    }
}

void HexionEditor::syncPresetBox()
{
    presets.setTextWhenNothingSelected("Custom patch");
    presets.setSelectedId(model.preset + 1, juce::dontSendNotification);
}

void HexionEditor::setPreset(int index)
{
    finishGesture();
    const auto quality = model.global;
    model = factoryPatch(index);
    for (int i = main::draft; i <= main::hqRender; ++i) model.global[i] = quality[i];
    point = -1;
    syncPresetBox();
    change(false);
    refreshFields();
    matrix->refresh();
}

void HexionEditor::setModule(int index)
{
    finishGesture();
    module = index;
    pane = 0; artTarget = index < 7 ? target::volume : filterTarget::cut;
    source = 0; point = -1;
    for (std::size_t i = 0; i < tabs.size(); ++i)
        tabs[i].setToggleState(static_cast<int>(i) == module, juce::dontSendNotification);
    rebuild();
}

std::optional<engine::AutomationTarget> HexionEditor::targetForControl(int moduleIdx, int paneIdx, int controlIdx) const
{
    if (channelId <= 0)
        return std::nullopt;
    using namespace engine;
    if (moduleIdx == 0)
    {
        switch (controlIdx)
        {
            case main::volume:      return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxVolume, -1, "Hexion: Volume" };
            case main::pan:         return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxPan, -1, "Hexion: Pan" };
            case main::globalPitch: return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxGlobalPitch, -1, "Hexion: Global pitch" };
            case main::x:           return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxX, -1, "Hexion: X" };
            case main::y:           return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxY, -1, "Hexion: Y" };
            default: return std::nullopt;
        }
    }
    if (moduleIdx >= 7 && moduleIdx <= 9 && (paneIdx == 0 || paneIdx == 1))
    {
        const int f = moduleIdx - 7;
        const juce::String pfx = "Hexion: Filter " + juce::String(f + 1) + " ";
        if (controlIdx == filt::cut)   return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxFiltCut, f, pfx + "Cutoff" };
        if (controlIdx == filt::res)   return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxFiltRes, f, pfx + "Resonance" };
        if (controlIdx == filt::drive) return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxFiltDrive, f, pfx + "Drive" };
    }
    if (moduleIdx == 10)
    {
        if (paneIdx == 0 && controlIdx == chorus::wet)
            return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxChorusWet, 3, "Hexion: Chorus Wet" };
        if (paneIdx >= 1 && paneIdx <= 3)
        {
            const int aux = 4 + (paneIdx - 1);
            const juce::String pfx = "Hexion: Delay " + juce::String(paneIdx) + " ";
            if (controlIdx == delay::wet)      return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxDelayWet, aux, pfx + "Wet" };
            if (controlIdx == delay::feedback) return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxDelayFeedback, aux, pfx + "Feedback" };
        }
        if (paneIdx == 4 && controlIdx == room::wet)
            return AutomationTarget { AutomationDomain::hexion, channelId, -1, AutomationParam::hxRoomWet, 7, "Hexion: Reverb Wet" };
    }
    return std::nullopt;
}

HexionEditor::Field& HexionEditor::field(const Control& spec, std::function<float()> get, std::function<void(float)> set,
                                         std::optional<engine::AutomationTarget> autoTarget)
{
    auto result = std::make_unique<Field>();
    auto& f = *result;
    f.get = std::move(get); f.set = std::move(set);
    f.autoTarget = std::move(autoTarget);
    f.body.addAndMakeVisible(f.name);
    const auto name = juce::String::fromUTF8(spec.name);
    label(f.name, name, 13, colours.textSec);
    f.name.setTooltip(name);
    if (spec.choices != nullptr)
    {
        f.type = Field::choice;
        f.min = static_cast<int>(spec.min);
        f.body.addAndMakeVisible(f.choices);
        f.choices.setTitle(name);
        styleComboBox(f.choices);
        f.choices.addItemList(options(juce::String::fromUTF8(spec.choices)), 1);
        f.choices.onChange = [this, &f] { f.set(static_cast<float>(f.choices.getSelectedId() + f.min - 1)); change(); };
    }
    else if (spec.step == 1 && spec.min == 0 && spec.max == 1)
    {
        f.type = Field::binary;
        f.body.addAndMakeVisible(f.toggle);
        f.toggle.setButtonText(name);
        f.toggle.setColour(juce::ToggleButton::textColourId, colours.ink);
        f.toggle.setColour(juce::ToggleButton::tickColourId, moduleAccent());
        f.toggle.setColour(juce::ToggleButton::tickDisabledColourId, colours.textMuted);
        f.toggle.onClick = [this, &f] { f.set(f.toggle.getToggleState() ? 1.f : 0.f); change(); };
        f.name.setVisible(false);
    }
    else
    {
        f.body.addAndMakeVisible(f.slider);
        f.slider.setTitle(name);
        f.slider.setSliderStyle(juce::Slider::LinearHorizontal);
        f.slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 78, 20);
        f.slider.setRange(spec.min, spec.max, spec.step);
        f.slider.setDoubleClickReturnValue(true, spec.initial);
        const auto unit = juce::String::fromUTF8(spec.unit);
        if (unit == " Hz" && spec.max >= 1000) f.slider.setSkewFactorFromMidPoint(1000);
        f.slider.setTextValueSuffix(unit);
        styleSlider(f.slider, moduleAccent());
        f.slider.onDragStart = [this] { beginGesture(); };
        f.slider.onDragEnd = [this] { finishGesture(); };
        f.slider.onValueChange = [this, &f] { f.set(static_cast<float>(f.slider.getValue())); change(); };
        if (f.autoTarget)
        {
            f.autoHook = std::make_unique<Field::RightClickHook>();
            const auto target = *f.autoTarget;
            f.autoHook->onPopup = [this, target](juce::Component& anchor)
            {
                auto resolved = target;
                resolved.objectId = channelId;
                showTargetAutomationMenu(*this, anchor, resolved, onCreateAutomationClip,
                                         onLinkToAutomationClip, listAutomationClips);
            };
            f.slider.addMouseListener(f.autoHook.get(), false);
            f.name.addMouseListener(f.autoHook.get(), false);
        }
    }
    f.update();
    page.addAndMakeVisible(f.body);
    layout.emplace_back(&f.body, -28);
    fields.push_back(std::move(result));
    return f;
}

void HexionEditor::section(juce::String text)
{
    auto heading = std::make_unique<juce::Label>();
    label(*heading, text, 15, colours.ink);
    page.addAndMakeVisible(*heading);
    layout.emplace_back(heading.get(), 30);
    pageItems.push_back(std::move(heading));
}

void HexionEditor::selector(juce::String name, juce::String items, int index, std::function<void(int)> callback)
{
    auto select = std::make_unique<juce::ComboBox>();
    select->setTitle(name);
    styleComboBox(*select);
    select->addItemList(options(items), 1);
    select->setSelectedId(index + 1, juce::dontSendNotification);
    auto* control = select.get();
    select->onChange = [safe = SafePointer(this), control, revision = viewRevision, callback = std::move(callback)]
    {
        const auto id = control->getSelectedId();
        juce::MessageManager::callAsync([safe, id, revision, callback]
        {
            if (safe && safe->viewRevision == revision && id > 0) callback(id - 1);
        });
    };
    page.addAndMakeVisible(*select);
    layout.emplace_back(select.get(), 28);
    pageItems.push_back(std::move(select));
}

void HexionEditor::graph(Graph type, int height)
{
    auto plot = std::make_unique<Plot>(*this, colours, type);
    plots.push_back(plot.get());
    page.addAndMakeVisible(*plot);
    layout.emplace_back(plot.get(), height);
    pageItems.push_back(std::move(plot));
}

void HexionEditor::layoutPage()
{
    const auto width = std::max(1, viewport.getWidth() - viewport.getScrollBarThickness() - gap);
    constexpr int columns = 2;
    int y = 2;
    int column = 0;
    for (const auto& [control, height] : layout)
    {
        if (height > 0)
        {
            if (column != 0) { y += 30; column = 0; }
            control->setBounds(0, y, width, height);
            y += height + 3;
        }
        else
        {
            const auto cellWidth = width / columns;
            const auto f = std::find_if(fields.begin(), fields.end(), [control](const auto& item) { return &item->body == control; });
            (*f)->place({ column * cellWidth, y, cellWidth - 3, -height });
            if (++column == columns) { y += 30; column = 0; }
        }
    }
    page.setSize(width, y + (column != 0 ? 32 : 4));
}

void HexionEditor::refreshFields()
{
    for (const auto& f : fields) f->update();
    for (auto* plot : plots) plot->repaint();
    pad->repaint();
}

void HexionEditor::rebuild()
{
    ++viewRevision;
    plots.clear(); layout.clear(); fields.clear(); pageItems.clear();
    const auto bind = [&](const auto& specs, auto& values, int first, int end)
    {
        for (int i = first; i < end; ++i)
            field(specs[i], [&values, i] { return values[i]; }, [&values, i](float v) { values[i] = v; },
                  targetForControl(module, pane, i));
    };
    if (module == 0)
    {
        label(pageTitle, "Main", 19, colours.audio);
        section("Quality and voice");
        bind(mainControls, model.global, main::draft, main::order);
        section("Unison and output");
        bind(mainControls, model.global, main::order, main::eqRoute);
        section("Master equalizer");
        bind(mainControls, model.global, main::eqRoute, main::count);
        bind(eqControls, model.eq, 0, eq::count);
    }
    else if (module <= operators)
    {
        label(pageTitle, "Operator " + juce::String(module), 19, colours.warn);
        selector("Operator panel", "Oscillator|Harmonics|Articulation", pane, [this](int i) { pane = i; point = -1; rebuild(); });
        auto& osc = model.osc[module - 1];
        if (pane == 0)
        {
            graph(Graph::wave, 133);
            bind(opControls, osc.values, 0, op::count);
        }
        else if (pane == 1)
        {
            bind(opControls, osc.values, op::mode, op::mode + 1);
            selector("Harmonic view", "Amplitudes|Phases", phaseBars ? 1 : 0, [this](int i) { phaseBars = i != 0; rebuild(); });
            graph(Graph::harmonics, 160);
            auto& selected = field({ "Partial", 1, 256, 1, 1 }, [this] { return static_cast<float>(partial + 1); },
                [this](float v) { partial = static_cast<int>(v) - 1; });
            selected.slider.onDragStart = nullptr;
            selected.slider.onDragEnd = nullptr;
            selected.slider.onValueChange = [this, &selected]
            {
                partial = static_cast<int>(selected.slider.getValue()) - 1;
                refreshFields();
            };
            field({ phaseBars ? "Phase (cycles)" : "Amplitude", phaseBars ? -1.f : 0.f, 1, 0, .001f },
                [this, &osc] { return phaseBars ? osc.phases[partial] : osc.amplitudes[partial]; },
                [this, &osc](float v) { (phaseBars ? osc.phases : osc.amplitudes)[partial] = v; });
        }
        else articulation();
    }
    else if (module <= rows)
    {
        label(pageTitle, "Filter " + juce::String(module - operators), 19, colours.signal);
        selector("Filter panel", "Filter|Waveshaper|Articulation", pane, [this](int i) { pane = i; point = -1; rebuild(); });
        auto& f = model.filter[module - operators - 1];
        if (pane == 0)
        {
            graph(Graph::response, 143);
            bind(filterControls, f.values, 0, module == rows ? filt::next : filt::count);
            if (module == rows) bind(filterControls, f.values, filt::volume, filt::count);
        }
        else if (pane == 1)
        {
            graph(Graph::transfer, 177);
            bind(filterControls, f.values, filt::drive, filt::drive + 1);
            field({ "Selected point tension", -1, 1, 0, .01f },
                [this, &f] { return point >= 0 ? f.transfer[static_cast<std::size_t>(point)].tension : 0.f; },
                [this, &f](float v) { if (point >= 0) f.transfer[static_cast<std::size_t>(point)].tension = v; });
        }
        else articulation();
    }
    else
    {
        label(pageTitle, "Effects", 19, colours.audio);
        selector("Effects panel", "Chorus|Delay 1|Delay 2|Delay 3|Reverb", pane, [this](int i) { pane = i; rebuild(); });
        if (pane == 0) bind(chorusControls, model.chorus, 0, chorus::count);
        else if (pane == 4) bind(roomControls, model.room, 0, room::count);
        else
        {
            field({ "Serial delay (D1 \xe2\x86\x92 D2 \xe2\x86\x92 D3)", 0, 1, 0, 1 },
                [this] { return model.serialDelay ? 1.f : 0.f; }, [this](float v) { model.serialDelay = v != 0; });
            bind(delayControls, model.delay[pane - 1], 0, delay::count);
        }
    }
    layoutPage();
    viewport.setViewPosition(0, 0);
    repaint();
}

Articulation& HexionEditor::currentArt()
{
    return module <= operators ? model.osc[module - 1].articulation[artTarget]
                               : model.filter[module - operators - 1].articulation[artTarget];
}

Curve& HexionEditor::currentCurve() { return currentArt().curves[source]; }

PointList& HexionEditor::points(Graph type)
{
    return type == Graph::transfer ? model.filter[module - operators - 1].transfer : currentCurve().points;
}

float HexionEditor::graphSpan(Graph type) const noexcept
{
    return type == Graph::curve && source == art::env ? envelopeSpan : 1.f;
}

void HexionEditor::articulation()
{
    selector("Articulation target", module <= operators ? "Pan|Volume|Modulation|Pitch|Phase|Damping" : "Cutoff|Resonance|Pan|Volume",
        artTarget, [this](int i) { artTarget = i; point = -1; rebuild(); });
    selector("Articulation source", "Envelope|LFO|Key|Velocity|Unison|Mod X|Mod Y|Random",
        source, [this](int i) { source = i; point = -1; rebuild(); });
    auto& curve = currentCurve();
    if (source == art::env && !curve.points.empty())
        envelopeSpan = std::max(envelopeSpan, curve.points.back().time);
    graph(Graph::curve, 164);
    field({ "Depth", -1, 1, 0, .01f }, [&curve] { return curve.depth; }, [&curve](float v) { curve.depth = v; });
    field({ "Point tension", -1, 1, 0, .01f },
        [this, &curve] { return point >= 0 ? curve.points[static_cast<std::size_t>(point)].tension : 0.f; },
        [this, &curve](float v) { if (point >= 0) curve.points[static_cast<std::size_t>(point)].tension = v; });
    if (source == art::env)
    {
        field({ "Tempo sync", 0, 1, 0, 1 }, [&curve] { return curve.sync ? 1.f : 0.f; }, [&curve](float v) { curve.sync = v != 0; });
        auto& span = field({ "View span", .1f, 32, 1, .01f }, [this] { return envelopeSpan; }, [this](float v) { envelopeSpan = v; });
        span.slider.onDragStart = nullptr;
        span.slider.onDragEnd = nullptr;
        span.slider.onValueChange = [this, &span]
        {
            envelopeSpan = static_cast<float>(span.slider.getValue());
            for (auto* plot : plots) plot->repaint();
        };
        for (int kind = 0; kind < 3; ++kind)
        {
            constexpr std::array markerIds { "Set / clear sustain", "Set / clear loop start", "Set / clear loop end" };
            auto button = std::make_unique<juce::TextButton>(markerIds[static_cast<std::size_t>(kind)]);
            button->onClick = [this, kind] { setMarker(kind); };
            page.addAndMakeVisible(*button);
            layout.emplace_back(button.get(), 23);
            pageItems.push_back(std::move(button));
        }
        if (module <= operators && artTarget == target::pitch)
            field({ "Arp step at point", -1, 1, 0, 1, "", "Down|Same|Up" },
                [this, &curve] { return point >= 0 ? static_cast<float>(curve.points[static_cast<std::size_t>(point)].step) : 0.f; },
                [this, &curve](float v) { if (point >= 0) curve.points[static_cast<std::size_t>(point)].step = static_cast<int>(v); });
    }
    if (source == art::lfo)
        for (int i = 0; i < lfo::count; ++i)
            field(lfoControls[i], [this, i] { return currentArt().lfo[i]; }, [this, i](float v) { currentArt().lfo[i] = v; });
}

void HexionEditor::setMarker(int kind)
{
    if (point < 0) return;
    auto& c = currentCurve();
    auto& marker = kind == 0 ? c.sustain : kind == 1 ? c.loopStart : c.loopEnd;
    marker = marker == point ? -1 : point;
    if (c.loopStart >= 0 && c.loopEnd >= 0 && c.loopStart >= c.loopEnd)
        (kind == 1 ? c.loopEnd : c.loopStart) = -1;
    change();
}

void HexionEditor::editCurvePoint(int index, float x, float y)
{
    const auto type = module > operators && pane == 1 ? Graph::transfer : Graph::curve;
    auto& list = points(type);
    const auto limit = graphSpan(type);
    constexpr float spacing = .0001f;
    if (index < 0)
    {
        if (list.size() >= maxPoints) return;
        const auto at = std::lower_bound(list.begin(), list.end(), x, [](const Point& existing, float time) { return existing.time < time; });
        index = static_cast<int>(at - list.begin());
        const auto min = index > 0 ? list[static_cast<std::size_t>(index - 1)].time + spacing : 0.f;
        const auto max = index < static_cast<int>(list.size()) ? at->time - spacing : limit;
        if (min > max) return;
        list.insert(at, { std::clamp(x, min, max), y });
        if (type == Graph::curve)
        {
            auto& curve = currentCurve();
            for (auto* marker : { &curve.sustain, &curve.loopStart, &curve.loopEnd })
                if (*marker >= index) ++*marker;
        }
    }
    else
    {
        auto& p = list[static_cast<std::size_t>(index)];
        const auto min = index > 0 ? list[static_cast<std::size_t>(index - 1)].time + spacing : 0.f;
        const auto max = index + 1 < static_cast<int>(list.size())
            ? list[static_cast<std::size_t>(index + 1)].time - spacing : limit;
        if (min <= max) p.time = std::clamp(x, min, max);
        p.value = y;
    }
    point = index;
    refreshFields();
    change();
}

void HexionEditor::removeCurvePoint(int index)
{
    if (index < 0) return;
    const auto type = module > operators && pane == 1 ? Graph::transfer : Graph::curve;
    auto& list = points(type);
    if (index >= static_cast<int>(list.size()) || (type == Graph::transfer && list.size() <= 2)) return;
    list.erase(list.begin() + index);
    if (type == Graph::curve)
    {
        auto& curve = currentCurve();
        for (auto* marker : { &curve.sustain, &curve.loopStart, &curve.loopEnd })
        {
            if (*marker == index) *marker = -1;
            else if (*marker > index) --*marker;
        }
    }
    point = -1;
    refreshFields();
    change();
}

HexionWindow::HexionWindow(const juce::String& name,
                           std::unique_ptr<HexionEditor> content,
                           PluginWindowHost* host,
                           const WorkspaceTheme* theme)
    : PluginWindowFrame(name,
                        host,
                        theme,
                        juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton)
{
    setResizable(true, false);
    setResizeLimits(810, 555, 1700, 1200);
    setContentOwned(content.release(), true);
    if (theme != nullptr)
        applyTheme(*theme);
    placeAttachedInitial(getWidth(), getHeight());
}

HexionWindow::~HexionWindow()
{
    if (getContentComponent() != nullptr)
        editor().releaseKeys();
    clearContentComponent();
}

void HexionWindow::onThemeChanged(const WorkspaceTheme& theme)
{
    if (getContentComponent() != nullptr)
        editor().applyTheme(theme);
}

HexionEditor& HexionWindow::editor() { return *static_cast<HexionEditor*>(getContentComponent()); }

void HexionWindow::closeButtonPressed()
{
    editor().finishGesture();
    editor().releaseKeys();
    if (onDeactivate)
        onDeactivate();
    setVisible(false);
}

void HexionWindow::activeWindowStatusChanged()
{
    PluginWindowFrame::activeWindowStatusChanged();
    if (!isActiveWindow() && getContentComponent() != nullptr)
    {
        editor().finishGesture();
        editor().releaseKeys();
        if (onDeactivate)
            onDeactivate();
    }
}

bool HexionWindow::keyPressed(const juce::KeyPress& key)
{
    const auto shortcut = onShortcut;
    const auto safe = SafePointer(this);
    if (shortcut && shortcut(key)) return true;
    return safe && DocumentWindow::keyPressed(key);
}
}
