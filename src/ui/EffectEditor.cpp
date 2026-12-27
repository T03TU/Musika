// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "EffectEditor.h"
#include "WorkspaceTheme.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace musika::ui
{
using namespace engine;
namespace
{
using Rect = juce::Rectangle<float>;
using Point = juce::Point<float>;

const char* displayTitle(ProcessorKind kind)
{
    switch (kind)
    {
        case ProcessorKind::equalizer: return "Frequency response";
        case ProcessorKind::filter: return "Linear filter response";
        case ProcessorKind::compressor: return "Dynamics transfer";
        case ProcessorKind::delay: return "Echo taps";
        case ProcessorKind::reverb: return "Virtual room";
        default: return "";
    }
}

const char* displayHint(ProcessorKind kind)
{
    switch (kind)
    {
        case ProcessorKind::equalizer: return "Drag a band to adjust its frequency and gain";
        case ProcessorKind::filter: return "Drag the node to adjust cutoff and resonance";
        case ProcessorKind::delay: return "Drag the echo handle to adjust time and feedback";
        case ProcessorKind::reverb: return "Drag the floor handle to resize the room";
        default: return "";
    }
}

juce::Colour bandColour(const workspace::Palette& palette, int band)
{
    return std::array { palette.accent, palette.audio, palette.signal }[static_cast<std::size_t>(band)];
}

void dot(juce::Graphics& g, Point centre, float diameter, juce::Colour colour)
{
    g.setColour(colour);
    g.fillEllipse(Rect(diameter, diameter).withCentre(centre));
}

void polygon(juce::Graphics& g, std::initializer_list<Point> points, juce::Colour fill, juce::Colour line)
{
    juce::Path path;
    path.startNewSubPath(*points.begin());
    for (auto point = points.begin() + 1; point != points.end(); ++point)
        path.lineTo(*point);
    path.closeSubPath();
    g.setColour(fill);
    g.fillPath(path);
    g.setColour(line);
    g.strokePath(path, juce::PathStrokeType(1.2f));
}
}

class EffectEditor::Display final : public juce::Component
{
public:
    explicit Display(EffectEditor& parent) : editor(parent)
    {
        setTitle(displayTitle(editor.kind));
        setDescription(displayHint(editor.kind));
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(palette.canvas);
        g.fillRoundedRectangle(bounds, 12.0f);
        g.setColour(palette.line);
        g.drawRoundedRectangle(bounds, 12.0f, 1.0f);

        g.setColour(palette.text);
        g.setFont(workspace::font(15.0f, juce::Font::bold));
        g.drawText(displayTitle(editor.kind), bounds.reduced(15.0f, 6.0f).withHeight(23.0f), juce::Justification::centredLeft);
        g.setColour(palette.muted);
        g.setFont(workspace::font(12.0f));
        g.drawFittedText(displayHint(editor.kind), getLocalBounds().withTrimmedLeft(210).withTrimmedRight(16).withHeight(34),
                         juce::Justification::centredRight, 1);

        switch (editor.kind)
        {
            case ProcessorKind::equalizer:
            case ProcessorKind::filter: paintFrequency(g, palette); break;
            case ProcessorKind::compressor: paintDynamics(g, palette); break;
            case ProcessorKind::reverb: paintRoom(g, palette); break;
            case ProcessorKind::delay: paintEchoes(g, palette); break;
            default: break;
        }
    }

    void mouseMove(const juce::MouseEvent& event) override
    {
        setMouseCursor(hit(event.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (!event.mods.isLeftButtonDown())
            return;
        grabbed = hit(event.position);
        if (grabbed < 0)
            return;
        initial = editor.values;
        initialPosition = handle(grabbed);
        initialBpm = editor.state.bpm;
        editor.beginGesture();
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (grabbed < 0)
            return;
        auto next = initial;
        const auto bounds = plot();
        const auto offset = event.getOffsetFromDragStart().toFloat();
        const auto point = initialPosition + offset;
        const auto snap = [&](int index, double value)
        {
            const auto& spec = effectParameters(editor.kind)[static_cast<std::size_t>(index)];
            return static_cast<float>(std::clamp(std::round(value / spec.step) * spec.step,
                                                 static_cast<double>(spec.minimum), static_cast<double>(spec.maximum)));
        };
        if (editor.kind == ProcessorKind::equalizer || editor.kind == ProcessorKind::filter)
        {
            const auto normalised = std::clamp((point.x - bounds.getX()) / bounds.getWidth(), 0.0f, 1.0f);
            const auto frequency = 20.0 * std::pow(maxFrequency() / 20.0, normalised);
            if (editor.kind == ProcessorKind::equalizer)
            {
                const auto band = eq::frequency(grabbed);
                if (offset.x != 0.0f) next[band] = snap(band, frequency);
                if (offset.y != 0.0f) next[band + 1] = snap(band + 1, dbAt(point.y));
            }
            else
            {
                if (offset.x != 0.0f) next[lowpass::cutoff] = snap(lowpass::cutoff, frequency);
                if (offset.y != 0.0f && next[lowpass::slope] > 0.0f)
                    next[lowpass::q] = snap(lowpass::q, std::pow(10.0, dbAt(point.y) / (20.0 * lowpassSections(next))));
            }
        }
        else if (editor.kind == ProcessorKind::reverb)
        {
            next[reverb::room] = snap(reverb::room, initial[reverb::room] + offset.x * 100.0 / (bounds.getWidth() * 0.25));
        }
        else if (editor.kind == ProcessorKind::delay)
        {
            const auto target = (point.x - bounds.getX()) * echoScale() / (2.0 * bounds.getWidth());
            if (offset.x != 0.0f)
            {
                if (next[delay::sync] == 0.0f)
                    next[delay::time] = snap(delay::time, target * 1000.0);
                else
                {
                    auto best = std::abs(delaySeconds(next, initialBpm) - target);
                    auto candidate = next;
                    for (int i = 0; i <= 6; ++i)
                    {
                        candidate[delay::division] = static_cast<float>(i);
                        if (const auto distance = std::abs(delaySeconds(candidate, initialBpm) - target); distance < best)
                        {
                            best = distance;
                            next[delay::division] = candidate[delay::division];
                        }
                    }
                }
            }
            if (offset.y != 0.0f)
                next[delay::feedback] = snap(delay::feedback, initial[delay::feedback] - 100.0 * offset.y / bounds.getHeight());
        }
        editor.setParameters(next);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (grabbed < 0)
            return;
        grabbed = -1;
        editor.finishGesture();
        mouseMove(event);
    }

private:
    Rect plot() const
    {
        auto area = getLocalBounds().toFloat().withTrimmedTop(42.0f).withTrimmedBottom(30.0f).reduced(14.0f, 0.0f);
        if (editor.kind == ProcessorKind::equalizer || editor.kind == ProcessorKind::filter || editor.kind == ProcessorKind::compressor)
            area.removeFromLeft(33.0f);
        if (editor.kind == ProcessorKind::compressor)
            area.removeFromRight(102.0f);
        return area;
    }

    double maxFrequency() const { return std::min(20000.0, editor.state.rate * 0.49); }

    float topDb() const { return editor.kind == ProcessorKind::equalizer ? 24.0f : 36.0f; }
    float bottomDb() const { return editor.kind == ProcessorKind::equalizer ? -24.0f : -60.0f; }

    float frequencyY(float db) const
    {
        const auto bounds = plot();
        return bounds.getY() + bounds.getHeight() * (topDb() - std::clamp(db, bottomDb(), topDb())) / (topDb() - bottomDb());
    }

    float dbAt(float y) const
    {
        const auto bounds = plot();
        return topDb() - (topDb() - bottomDb()) * (y - bounds.getY()) / bounds.getHeight();
    }

    float frequencyX(double frequency) const
    {
        const auto bounds = plot();
        const auto f = std::clamp(frequency, 20.0, maxFrequency());
        return bounds.getX() + bounds.getWidth() * static_cast<float>(std::log(f / 20.0) / std::log(maxFrequency() / 20.0));
    }

    float echoScale() const
    {
        if (editor.values[delay::sync] == 0.0f)
            return 4.0f;
        return (grabbed >= 0 ? initialBpm : editor.state.bpm) < 40.0 ? 16.0f : 8.0f;
    }

    Point handle(int index) const
    {
        const auto bounds = plot();
        const auto& p = editor.values;
        switch (editor.kind)
        {
            case ProcessorKind::equalizer:
            {
                const int band = eq::frequency(index);
                return { frequencyX(p[band]), frequencyY(p[band + 1]) };
            }
            case ProcessorKind::filter:
            {
                const auto rate = editor.state.rate;
                const auto cutoff = std::min<double>(p[lowpass::cutoff], rate * 0.45);
                const auto response = lowpassSection(p, rate).magnitude(cutoff, rate);
                const auto db = static_cast<float>(20.0 * std::log10(response) * lowpassSections(p));
                return { frequencyX(cutoff), frequencyY(db) };
            }
            case ProcessorKind::delay:
                return { bounds.getX() + bounds.getWidth() * static_cast<float>(2.0 * delaySeconds(p, editor.state.bpm) / echoScale()),
                         bounds.getBottom() - bounds.getHeight() * p[delay::feedback] * 0.01f };
            case ProcessorKind::reverb:
                return { bounds.getCentreX() + bounds.getWidth() * (0.19f + p[reverb::room] * 0.0025f),
                         bounds.getBottom() - 8.0f };
            default: return {};
        }
    }

    int hit(Point point) const
    {
        if (editor.kind == ProcessorKind::compressor || editor.kind == ProcessorKind::vst3)
            return -1;
        auto distance = 19.0f;
        int nearest = -1;
        for (int i = 0; i < (editor.kind == ProcessorKind::equalizer ? 3 : 1); ++i)
            if (const auto d = point.getDistanceFrom(handle(i)); d < distance)
            {
                distance = d;
                nearest = i;
            }
        return nearest;
    }

    void drawHandle(juce::Graphics& g, int index, juce::Colour colour) const
    {
        const auto point = handle(index);
        dot(g, point, 24.0f, colour.withAlpha(0.17f));
        dot(g, point, 13.0f, colour);
        dot(g, point, 4.0f, colour.contrasting());
    }

    void paintFrequency(juce::Graphics& g, const workspace::Palette& palette)
    {
        const auto bounds = plot();
        const auto& p = editor.values;
        const auto rate = editor.state.rate;
        const bool equalizer = editor.kind == ProcessorKind::equalizer;

        g.setFont(workspace::font(11.0f));
        for (const int frequency : { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 })
        {
            if (frequency > maxFrequency())
                break;
            const float x = frequencyX(frequency);
            g.setColour(palette.line);
            g.drawVerticalLine(juce::roundToInt(x), bounds.getY(), bounds.getBottom());
            g.setColour(palette.muted);
            const auto label = frequency < 1000 ? juce::String(frequency) : juce::String(frequency / 1000) + "k";
            g.drawText(label, Rect(x - 16, bounds.getBottom() + 6, 32, 15), juce::Justification::centred);
        }
        for (int db = static_cast<int>(topDb()); db >= bottomDb(); db -= 12)
        {
            const auto y = frequencyY(static_cast<float>(db));
            g.setColour(db == 0 ? palette.muted.withAlpha(0.53f) : palette.line);
            g.drawHorizontalLine(juce::roundToInt(y), bounds.getX(), bounds.getRight());
            g.setColour(palette.muted);
            g.drawText(juce::String(db), Rect(10, y - 8, 30, 16), juce::Justification::centredRight);
        }

        const auto filter = equalizer ? Biquad() : lowpassSection(p, rate);
        const std::array bands { equalizer ? equalizerBand(p, 0, rate) : Biquad(),
                                 equalizer ? equalizerBand(p, 1, rate) : Biquad(),
                                 equalizer ? equalizerBand(p, 2, rate) : Biquad() };
        juce::Path curve;
        const auto ceiling = maxFrequency();
        for (int x = 0; x <= static_cast<int>(bounds.getWidth()); ++x)
        {
            const auto f = 20.0 * std::pow(ceiling / 20.0, x / bounds.getWidth());
            std::complex<double> wet(1.0, 0.0);
            if (equalizer)
                for (const auto& band : bands)
                    wet *= band.response(f, rate);
            else
            {
                wet = filter.response(f, rate);
                if (lowpassSections(p) == 2)
                    wet *= wet;
            }
            const auto response = std::abs(1.0 - editor.state.mix + static_cast<double>(editor.state.mix) * wet);
            const auto y = frequencyY(static_cast<float>(20.0 * std::log10(std::max(1.0e-8, response))));
            if (x == 0)
                curve.startNewSubPath(bounds.getX(), y);
            else
                curve.lineTo(bounds.getX() + x, y);
        }
        auto fill = curve;
        fill.lineTo(bounds.getRight(), frequencyY(0));
        fill.lineTo(bounds.getX(), frequencyY(0));
        fill.closeSubPath();
        g.setColour(palette.accent.withAlpha(0.13f));
        g.fillPath(fill);
        g.setColour(palette.accent);
        g.strokePath(curve, juce::PathStrokeType(2.3f, juce::PathStrokeType::curved));
        for (int i = 0; i < (equalizer ? 3 : 1); ++i)
        {
            g.setColour(bandColour(palette, i).withAlpha(0.25f));
            const auto point = handle(i);
            g.drawLine(point.x, bounds.getY(), point.x, bounds.getBottom(), 1.0f);
            drawHandle(g, i, bandColour(palette, i));
        }
    }

    void paintDynamics(juce::Graphics& g, const workspace::Palette& palette)
    {
        const auto bounds = plot();
        const auto pointAt = [&](float input, float output)
        {
            return Point(bounds.getX() + bounds.getWidth() * (input + 60.0f) / 72.0f,
                         bounds.getBottom() - bounds.getHeight() * (std::clamp(output, -60.0f, 12.0f) + 60.0f) / 72.0f);
        };
        g.setFont(workspace::font(11.0f));
        for (const int db : { -60, -48, -36, -24, -12, 0, 12 })
        {
            const auto p = pointAt(static_cast<float>(db), static_cast<float>(db));
            g.setColour(palette.line);
            g.drawVerticalLine(juce::roundToInt(p.x), bounds.getY(), bounds.getBottom());
            g.drawHorizontalLine(juce::roundToInt(p.y), bounds.getX(), bounds.getRight());
            g.setColour(palette.muted);
            g.drawText(juce::String(db), Rect(p.x - 15, bounds.getBottom() + 4, 30, 18), juce::Justification::centred);
            g.drawText(juce::String(db), Rect(10, p.y - 8, 30, 16), juce::Justification::centredRight);
        }
        g.setColour(palette.muted.withAlpha(0.45f));
        g.drawLine({ pointAt(-60, -60), pointAt(12, 12) });
        juce::Path curve;
        for (int i = 0; i <= 288; ++i)
        {
            const auto input = -60.0f + i * 0.25f;
            const auto gain = editor.state.parameters
                ? std::pow(10.0f, (compressorGainDb(input, editor.values) + editor.values[compressor::makeup]) / 20.0f)
                : legacyCompressorGain(std::pow(10.0f, input / 20.0f), editor.state.amount);
            const auto output = input + 20.0f * std::log10(std::lerp(1.0f, gain, editor.state.mix));
            if (i == 0) curve.startNewSubPath(pointAt(input, output));
            else curve.lineTo(pointAt(input, output));
        }
        g.setColour(palette.accent);
        g.strokePath(curve, juce::PathStrokeType(2.3f, juce::PathStrokeType::curved));
        auto meter = Rect(bounds.getRight() + 38.0f, bounds.getY() + 20.0f, 18.0f, bounds.getHeight() - 42.0f);
        const auto reduction = editor.state.bypass ? 0.0f : editor.state.reduction;
        g.setColour(palette.raised);
        g.fillRoundedRectangle(meter, 5.0f);
        g.setColour(palette.signal);
        g.fillRoundedRectangle(meter.withHeight(meter.getHeight() * std::clamp(reduction / 24.0f, 0.0f, 1.0f)), 5.0f);
        g.setColour(palette.muted);
        g.drawText("Gain reduction", Rect(meter.getCentreX() - 46, bounds.getY(), 92, 16),
                   juce::Justification::centred);
        g.drawText(juce::String(reduction, 1) + " dB", Rect(meter.getCentreX() - 44, meter.getBottom() + 5, 88, 19),
                   juce::Justification::centred);
        g.drawText("Input dB", Rect(bounds.getRight() - 55, bounds.getBottom() + 15, 80, 15), juce::Justification::centredRight);
    }

    void paintRoom(juce::Graphics& g, const workspace::Palette& palette)
    {
        const auto bounds = plot();
        const auto farRight = handle(0);
        const Point nearLeft { 2.0f * bounds.getCentreX() - farRight.x, farRight.y };
        const auto room = editor.values[reverb::room] * 0.01f;
        const auto depth = bounds.getHeight() * (0.20f + room * 0.20f);
        const auto wall = bounds.getHeight() * (0.24f + room * 0.19f);
        const auto frontWidth = farRight.x - nearLeft.x;
        const auto backWidth = frontWidth * 0.61f;
        const Point backL { bounds.getCentreX() - backWidth * 0.5f, nearLeft.y - depth };
        const Point backR { backL.x + backWidth, backL.y };
        const auto upperL = backL.translated(0, -wall);
        const auto upperR = backR.translated(0, -wall);
        const auto frontL = nearLeft.translated(0.0f, -wall * 1.23f);
        const auto frontR = farRight.translated(0.0f, -wall * 1.23f);
        const auto edge = palette.accent.withAlpha(0.54f);
        polygon(g, { backL, backR, upperR, upperL }, palette.audio.withAlpha(0.12f), edge);
        polygon(g, { nearLeft, backL, upperL, frontL }, palette.audio.withAlpha(0.07f), edge);
        polygon(g, { backR, farRight, frontR, upperR }, palette.audio.withAlpha(0.19f), edge);
        polygon(g, { nearLeft, farRight, backR, backL }, palette.accent.withAlpha(0.08f), edge);
        g.setColour(palette.accent.withAlpha(0.22f));
        for (int i = 1; i < 7; ++i)
        {
            const auto t = i / 7.0f;
            g.drawLine({ nearLeft + (farRight - nearLeft) * t, backL + (backR - backL) * t });
            g.drawLine({ nearLeft + (backL - nearLeft) * t, farRight + (backR - farRight) * t });
        }
        const Point source { bounds.getCentreX(), backL.y + depth * 0.58f };
        for (int i = 1; i <= 4; ++i)
        {
            const auto size = (frontWidth * 0.13f) * i;
            g.setColour(palette.audio.withAlpha(0.34f - 0.05f * i));
            g.drawEllipse(Rect(size, size * 0.28f).withCentre(source), 1.3f);
        }
        dot(g, source, 7.0f, palette.audio);
        drawHandle(g, 0, palette.accent);
        g.setFont(workspace::font(12.0f, juce::Font::bold));
        g.setColour(palette.text);
        g.drawText(juce::String(editor.values[reverb::room], 0) + "% room size",
                   Rect(bounds.getCentreX() - 80, bounds.getBottom() + 2, 160, 22), juce::Justification::centred);
    }

    void paintEchoes(juce::Graphics& g, const workspace::Palette& palette)
    {
        const auto bounds = plot();
        const auto time = delaySeconds(editor.values, editor.state.bpm);
        const auto spread = 1.0 + editor.values[delay::spread] * (maxDelaySpread / 100.0);
        const auto feedback = editor.values[delay::feedback] * 0.01f;
        const auto xAt = [&](double seconds) { return bounds.getX() + bounds.getWidth() * static_cast<float>(seconds / echoScale()); };
        g.setFont(workspace::font(11.0f));
        const int gridStep = echoScale() > 8.0f ? 2 : 1;
        for (int second = 0; second <= echoScale(); second += gridStep)
        {
            const auto x = xAt(second);
            g.setColour(palette.line);
            g.drawVerticalLine(juce::roundToInt(x), bounds.getY(), bounds.getBottom());
            g.setColour(palette.muted);
            g.drawText(juce::String(second) + "s", Rect(x - 14, bounds.getBottom() + 4, 28, 18), juce::Justification::centred);
        }
        g.setColour(palette.line);
        g.drawHorizontalLine(juce::roundToInt(bounds.getBottom()), bounds.getX(), bounds.getRight());
        for (int tap = 1; tap <= 10; ++tap)
        {
            const auto amplitude = std::pow(feedback, tap - 1);
            if (amplitude < 0.012f)
                break;
            const auto height = static_cast<float>(bounds.getHeight() * amplitude);
            for (int channel = 0; channel < 2; ++channel)
            {
                const auto x = xAt(tap * time * (channel == 0 ? 1.0 : spread)) + (channel == 0 ? -2.0f : 2.0f);
                if (x > bounds.getRight())
                    continue;
                const auto y = bounds.getBottom() - height;
                g.setColour(channel == 0 ? palette.accent.withAlpha(0.65f) : palette.audio.withAlpha(0.65f));
                g.drawLine(x, bounds.getBottom(), x, y, 2.0f);
                dot(g, { x, y }, 6.0f, channel == 0 ? palette.accent : palette.audio);
            }
        }
        drawHandle(g, 0, palette.accent);
        g.setColour(palette.muted);
        g.drawText(juce::String(time * 1000.0, 0) + " ms  /  " + juce::String(editor.state.bpm, 1) + " BPM",
                   Rect(bounds.getX() + 4, bounds.getY() + 3, 180, 19), juce::Justification::centredLeft);
    }

    EffectEditor& editor;
    EffectParameters initial {};
    Point initialPosition;
    double initialBpm {};
    int grabbed { -1 };
};

struct EffectEditor::RightClickHook final : juce::MouseListener
{
    std::function<void(juce::Component&)> onPopup;
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onPopup && e.eventComponent != nullptr)
            onPopup(*e.eventComponent);
    }
};

EffectEditor::EffectEditor(ProcessorKind effect, const juce::String& name, const juce::String& channel, State initial)
    : kind(effect), state(std::move(initial)), display(std::make_unique<Display>(*this))
{
    setTitle(name);
    title.setText(name, juce::dontSendNotification);
    title.setFont(workspace::font(27.0f, juce::Font::bold));
    channelLabel.setText(channel, juce::dontSendNotification);
    channelLabel.setFont(workspace::font(13.0f));
    for (auto* child : std::initializer_list<juce::Component*> { &title, &channelLabel, &bypass, display.get() })
        addAndMakeVisible(*child);
    bypass.setClickingTogglesState(true);
    bypass.onClick = [this]
    {
        state.bypass = bypass.getToggleState();
        bypass.setButtonText(state.bypass ? "Bypassed" : "Bypass");
        emitEdit();
        display->repaint();
    };

    const auto specs = effectParameters(kind);
    for (std::size_t i = 0; i < specs.size(); ++i)
    {
        auto& control = *controls.emplace_back(std::make_unique<Control>());
        const auto& spec = specs[i];
        control.label.setText(spec.name, juce::dontSendNotification);
        control.label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(control.label);
        if (kind == ProcessorKind::filter && i == lowpass::slope)
            for (int choice = 0; choice < 3; ++choice)
                control.choices.addItem(slopeName(choice), choice + 1);
        if (kind == ProcessorKind::delay && i == delay::division)
            for (int choice = 0; choice < 7; ++choice)
                control.choices.addItem(delayDivisionName(choice), choice + 1);
        if (kind == ProcessorKind::delay && i == delay::sync)
        {
            control.choices.addItem("Free", 1);
            control.choices.addItem("Tempo sync", 2);
        }
        if (control.choices.getNumItems() > 0)
        {
            control.choices.setTitle(spec.name);
            control.choices.setJustificationType(juce::Justification::centred);
            control.choices.onChange = [this, i]
            {
                editParameter(i, static_cast<float>(controls[i]->choices.getSelectedItemIndex()));
            };
            addAndMakeVisible(control.choices);
            attachAutoHook(control.choices, kind == ProcessorKind::vst3 ? static_cast<int>(i)
                                                                        : AutomationParam::fxParamBase + static_cast<int>(i),
                           spec.name);
        }
        else
        {
            configureKnob(control.knob, spec);
            if (kind == ProcessorKind::equalizer)
                control.knob.setTitle("Band " + juce::String(static_cast<int>(i / 3 + 1)) + " " + spec.name);
            control.knob.onValueChange = [this, i] { editParameter(i, static_cast<float>(controls[i]->knob.getValue())); };
            addAndMakeVisible(control.knob);
            attachAutoHook(control.knob, kind == ProcessorKind::vst3 ? static_cast<int>(i)
                                                                     : AutomationParam::fxParamBase + static_cast<int>(i),
                           control.knob.getTitle());
        }
    }

    mix.label.setText("Wet mix", juce::dontSendNotification);
    mix.label.setJustificationType(juce::Justification::centred);
    configureKnob(mix.knob, { "mix", "Wet mix", "%", 0, 100, state.mix * 100.0f, 1 });
    mix.knob.onValueChange = [this]
    {
        state.mix = static_cast<float>(mix.knob.getValue() / 100.0);
        emitEdit();
        display->repaint();
    };
    addAndMakeVisible(mix.label);
    addAndMakeVisible(mix.knob);
    attachAutoHook(mix.knob, AutomationParam::fxMix, "Mix");
    attachAutoHook(bypass, AutomationParam::fxBypass, "Bypass");
    updateControls();
    setSize(888, 540);
    startTimerHz(30);
}

EffectEditor::~EffectEditor()
{
    stopTimer();
    for (auto& [comp, hook] : autoHooks)
        if (comp != nullptr)
            comp->removeMouseListener(hook.get());
    autoHooks.clear();
}

void EffectEditor::setTargetContext(int busIndex, int slotIndex)
{
    targetBusIndex = busIndex;
    targetSlotIndex = slotIndex;
    repaint();
}

std::optional<AutomationTarget> EffectEditor::targetForParam(int paramIndex, const juce::String& label) const
{
    if (targetBusIndex < 0 || targetSlotIndex < 0)
        return std::nullopt;
    const auto domain = (kind == ProcessorKind::vst3 && paramIndex != AutomationParam::fxMix
                         && paramIndex != AutomationParam::fxBypass)
        ? AutomationDomain::vst3Effect : AutomationDomain::busEffect;
    return AutomationTarget { domain, targetBusIndex, targetSlotIndex, paramIndex, -1, getTitle() + ": " + label };
}

void EffectEditor::attachAutoHook(juce::Component& comp, int paramIndex, const juce::String& label)
{
    auto hook = std::make_unique<RightClickHook>();
    hook->onPopup = [this, paramIndex, label](juce::Component& anchor)
    {
        const auto target = targetForParam(paramIndex, label);
        if (!target.has_value())
            return;
        showTargetAutomationMenu(*this, anchor, *target, onCreateAutomationClip,
                                 onLinkToAutomationClip, listAutomationClips);
    };
    comp.addMouseListener(hook.get(), false);
    autoHooks.emplace_back(&comp, std::move(hook));
}

void EffectEditor::animateTarget(const AutomationTarget& target)
{
    if (target.objectId != targetBusIndex || target.slotIndex != targetSlotIndex)
        return;
    flashState.trigger(target);
    repaint();
    juce::Timer::callAfterDelay(780, [safe = SafePointer(this)]
    {
        if (safe)
            safe->repaint();
    });
}

void EffectEditor::repaintAutomationIndicators()
{
    if (queryAutomatedValue || flashState.target.has_value())
        repaint();
}

void EffectEditor::configureKnob(juce::Slider& knob, const EffectParameter& spec)
{
    knob.setTitle(spec.name);
    knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    knob.setRotaryParameters(1.25f * std::numbers::pi_v<float>, 2.75f * std::numbers::pi_v<float>, true);
    knob.setRange(spec.minimum, spec.maximum, spec.step);
    if (spec.logarithmic)
        knob.setSkewFactorFromMidPoint(std::sqrt(spec.minimum * spec.maximum));
    knob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 23);
    knob.setTextValueSuffix(spec.unit);
    const int decimals = spec.step >= 1.0f ? 0 : spec.step >= 0.1f ? 1 : 2;
    knob.setNumDecimalPlacesToDisplay(decimals);
    knob.setScrollWheelEnabled(false);
    knob.setDoubleClickReturnValue(true, spec.initial);
    knob.onDragStart = [this] { beginGesture(); };
    knob.onDragEnd = [this] { finishGesture(); };
}

void EffectEditor::paint(juce::Graphics& g)
{
    const auto& palette = workspace::colours(*this);
    g.fillAll(palette.background);
    auto panel = getLocalBounds().withTrimmedTop(getHeight() - 135).reduced(15, 4);
    g.setColour(palette.panel);
    g.fillRoundedRectangle(panel.toFloat(), 10.0f);
    g.setColour(palette.line);
    g.drawRoundedRectangle(panel.toFloat(), 10.0f, 1.0f);
    if (kind == ProcessorKind::equalizer)
    {
        const auto available = panel.reduced(10, 0);
        const auto cell = available.getWidth() / 10;
        g.setFont(workspace::font(12.0f, juce::Font::bold));
        for (int band = 0; band < 3; ++band)
        {
            const auto x = available.getX() + band * 3 * cell;
            g.setColour(bandColour(palette, band));
            g.drawText("Band " + juce::String(band + 1), x, panel.getY() + 3, cell * 3, 16, juce::Justification::centred);
            g.setColour(palette.line);
            g.drawVerticalLine(x + cell * 3, static_cast<float>(panel.getY() + 12), static_cast<float>(panel.getBottom() - 10));
        }
    }
}

void EffectEditor::paintOverChildren(juce::Graphics& g)
{
    if (targetBusIndex < 0 || targetSlotIndex < 0 || (!queryAutomatedValue && !flashState.target.has_value()))
        return;

    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    for (std::size_t i = 0; i < controls.size(); ++i)
    {
        const int paramIdx = kind == ProcessorKind::vst3 ? static_cast<int>(i)
                                                         : AutomationParam::fxParamBase + static_cast<int>(i);
        const auto t = targetForParam(paramIdx, {});
        if (!t)
            continue;
        const auto val = queryAutomatedValue ? queryAutomatedValue(*t) : std::nullopt;
        const bool flash = flashState.isActiveFor(*t, nowMs);
        if (controls[i]->choices.getNumItems() > 0)
            paintToggleAutomationIndicator(g, controls[i]->choices.getBounds().toFloat(), val, flash);
        else
            paintKnobAutomationIndicator(g, controls[i]->knob.getBounds().toFloat().withTrimmedBottom(23.0f),
                                         val, flash, 1.25f * std::numbers::pi_v<float>, 2.75f * std::numbers::pi_v<float>);
    }

    if (const auto tMix = targetForParam(AutomationParam::fxMix, {}))
    {
        const auto val = queryAutomatedValue ? queryAutomatedValue(*tMix) : std::nullopt;
        paintKnobAutomationIndicator(g, mix.knob.getBounds().toFloat().withTrimmedBottom(23.0f),
                                     val, flashState.isActiveFor(*tMix, nowMs),
                                     1.25f * std::numbers::pi_v<float>, 2.75f * std::numbers::pi_v<float>);
    }
    if (const auto tByp = targetForParam(AutomationParam::fxBypass, {}))
    {
        const auto val = queryAutomatedValue ? queryAutomatedValue(*tByp) : std::nullopt;
        paintToggleAutomationIndicator(g, bypass.getBounds().toFloat(), val, flashState.isActiveFor(*tByp, nowMs));
    }
}

void EffectEditor::resized()
{
    auto area = getLocalBounds().reduced(15, 9);
    auto heading = area.removeFromTop(64).reduced(4, 2);
    auto badge = heading.removeFromRight(94);
    bypass.setBounds(badge.withSizeKeepingCentre(90, 32));
    title.setBounds(heading.removeFromTop(36));
    channelLabel.setBounds(heading.removeFromTop(20));
    auto panel = area.removeFromBottom(122).reduced(10, 0);
    area.removeFromBottom(9);
    display->setBounds(area);
    panel.removeFromTop(kind == ProcessorKind::equalizer ? 15 : 4);

    const auto cellWidth = panel.getWidth() / static_cast<int>(controls.size() + 1);
    const auto place = [&](Control& control)
    {
        auto cell = panel.removeFromLeft(cellWidth).reduced(3, 0);
        control.label.setBounds(cell.removeFromTop(21));
        if (control.choices.getNumItems() > 0)
            control.choices.setBounds(cell.withSizeKeepingCentre(std::min(113, cell.getWidth()), 30));
        else
            control.knob.setBounds(cell.reduced(0, 2));
    };
    for (const auto& control : controls)
        place(*control);
    place(mix);
}

void EffectEditor::lookAndFeelChanged()
{
    updateControls();
}

void EffectEditor::applyTheme(const WorkspaceTheme& theme)
{
    sendLookAndFeelChange();
    const auto& palette = theme.colours();
    channelLabel.setColour(juce::Label::textColourId, palette.muted);
    if (kind == ProcessorKind::equalizer)
        for (std::size_t i = 0; i < controls.size(); ++i)
            controls[i]->knob.setColour(juce::Slider::rotarySliderFillColourId,
                                        bandColour(palette, static_cast<int>(i / 3)));
    display->repaint();
    repaint();
}

void EffectEditor::updateControls()
{
    values = state.parameters.value_or(defaultEffectParameters(kind, state.amount));
    const auto& palette = workspace::colours(*this);
    channelLabel.setColour(juce::Label::textColourId, palette.muted);
    for (std::size_t i = 0; i < controls.size(); ++i)
    {
        auto& control = *controls[i];
        if (control.choices.getNumItems() > 0)
            control.choices.setSelectedItemIndex(static_cast<int>(values[i]), juce::dontSendNotification);
        else
            control.knob.setValue(values[i], juce::dontSendNotification);
        if (kind == ProcessorKind::equalizer)
            control.knob.setColour(juce::Slider::rotarySliderFillColourId, bandColour(palette, static_cast<int>(i / 3)));
    }
    if (kind == ProcessorKind::filter)
        controls[lowpass::q]->knob.setEnabled(values[lowpass::slope] > 0.0f);
    if (kind == ProcessorKind::delay)
    {
        const bool sync = values[delay::sync] > 0.0f;
        controls[delay::time]->knob.setEnabled(!sync);
        controls[delay::division]->choices.setEnabled(sync);
    }
    mix.knob.setValue(state.mix * 100.0f, juce::dontSendNotification);
    bypass.setToggleState(state.bypass, juce::dontSendNotification);
    bypass.setButtonText(state.bypass ? "Bypassed" : "Bypass");
    display->repaint();
}

void EffectEditor::timerCallback()
{
    if (!readState)
        return;
    const auto next = readState();
    if (!next)
    {
        if (auto* window = findParentComponentOfClass<EffectWindow>())
            window->setVisible(false);
        return;
    }
    if (!dragging && (state.parameters != next->parameters || state.amount != next->amount
                      || state.mix != next->mix || state.bypass != next->bypass))
    {
        state = *next;
        updateControls();
    }
    if (state.reduction != next->reduction || state.bpm != next->bpm || state.rate != next->rate)
    {
        state.reduction = next->reduction;
        state.bpm = next->bpm;
        state.rate = next->rate;
        display->repaint();
    }
}

void EffectEditor::editParameter(std::size_t index, float value)
{
    auto next = values;
    next[index] = value;
    setParameters(next);
}

void EffectEditor::setParameters(EffectParameters next)
{
    if (next == values)
        return;
    state.parameters = next;
    updateControls();
    emitEdit();
}

void EffectEditor::beginGesture()
{
    dragging = true;
    changed = false;
}

void EffectEditor::finishGesture()
{
    dragging = false;
    if (std::exchange(changed, false) && onEdit)
        onEdit(state, true);
}

void EffectEditor::emitEdit()
{
    changed = dragging;
    if (onEdit)
        onEdit(state, !dragging);
}

EffectWindow::EffectWindow(const juce::String& name,
                           std::unique_ptr<EffectEditor> editor,
                           PluginWindowHost* host,
                           const WorkspaceTheme* theme)
    : PluginWindowFrame(name, host, theme, juce::DocumentWindow::closeButton)
{
    setResizable(true, false);
    setResizeLimits(844, 474, 1500, 1000);
    setContentOwned(editor.release(), true);
    if (theme != nullptr)
        applyTheme(*theme);
    placeAttachedInitial(getWidth(), getHeight());
    setVisible(true);
}

EffectWindow::~EffectWindow()
{
    clearContentComponent();
}

void EffectWindow::onThemeChanged(const WorkspaceTheme& theme)
{
    if (auto* editor = dynamic_cast<EffectEditor*>(getContentComponent()))
        editor->applyTheme(theme);
}

void EffectWindow::closeButtonPressed()
{
    if (auto* editor = dynamic_cast<EffectEditor*>(getContentComponent()))
        editor->finishGesture();
    setVisible(false);
}

bool EffectWindow::isEditing()
{
    const auto* editor = static_cast<EffectEditor*>(getContentComponent());
    return editor != nullptr && editor->isEditing();
}

bool EffectWindow::keyPressed(const juce::KeyPress& key)
{
    if (!isEditing() && key == juce::KeyPress::escapeKey)
    {
        closeButtonPressed();
        return true;
    }
    return (!isEditing() && onShortcut && onShortcut(key)) || juce::DocumentWindow::keyPressed(key);
}
}
