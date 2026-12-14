#include "ChannelSamplerEditor.h"
#include "../engine/SamplerCache.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace musika::ui
{
using namespace engine;
namespace
{
const juce::Colour flChassis { 0xff333940 };
const juce::Colour flHeader { 0xff2d3239 };
const juce::Colour flPanel { 0xff2b3036 };
const juce::Colour flDark { 0xff1c2026 };
const juce::Colour flBorder { 0xff1b1e23 };
const juce::Colour flDivider { 0xff383f48 };
const juce::Colour flGreen { 0xff57e369 };
const juce::Colour flOrange { 0xffff9c2a };
const juce::Colour flRed { 0xffff6b5b };
const juce::Colour flLcdBg { 0xff6e3537 };
const juce::Colour flLcdText { 0xffe4b4b6 };
const juce::Colour flText { 0xffd6dde6 };
const juce::Colour flDim { 0xff8a94a2 };
const juce::Colour flWave { 0xffebe4e4 };

const juce::Identifier ringColourProp { "samplerRingColour" };

void initSmallLabel(juce::Label& lbl, const juce::String& text, juce::Colour col = flDim,
                    juce::Justification just = juce::Justification::centred, float size = 10.0f)
{
    lbl.setText(text, juce::dontSendNotification);
    lbl.setFont(juce::Font(juce::FontOptions(size, juce::Font::bold)));
    lbl.setColour(juce::Label::textColourId, col);
    lbl.setJustificationType(just);
    lbl.setInterceptsMouseClicks(false, false);
}

juce::String midiNoteLabel(int note)
{
    static constexpr const char* names[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int clamped = std::clamp(note, 0, 127);
    const int octave = (clamped / 12);
    return juce::String(names[clamped % 12]) + juce::String(octave);
}
} // namespace

// =============================================================================
// Custom FL-Style Rotary Knob LookAndFeel (with middle-click reset & ring halo)
// =============================================================================
class ChannelSamplerEditor::KnobLook final : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float sliderPos,
                          float rotaryStartAngle, float rotaryEndAngle, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                 static_cast<float>(w), static_cast<float>(h)).reduced(3.0f);
        const float radius = std::min(area.getWidth(), area.getHeight()) * 0.5f;
        const auto centre = area.getCentre();
        const auto circle = juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre);

        const juce::Colour ring = slider.getProperties().contains(ringColourProp)
            ? juce::Colour::fromString(slider.getProperties()[ringColourProp].toString())
            : juce::Colours::transparentBlack;

        if (ring.getAlpha() > 0)
        {
            g.setColour(ring);
            g.drawEllipse(circle.expanded(1.2f), 1.8f);
        }

        juce::ColourGradient grad(juce::Colour(0xff48505a), centre.x - radius * 0.35f, centre.y - radius * 0.35f,
                                  juce::Colour(0xff24282e), centre.x + radius * 0.6f, centre.y + radius * 0.6f, true);
        g.setGradientFill(grad);
        g.fillEllipse(circle);

        g.setColour(juce::Colour(0xff181b20));
        g.drawEllipse(circle, 1.3f);

        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const auto inner = centre.getPointOnCircumference(radius * 0.25f, angle);
        const auto outer = centre.getPointOnCircumference(radius * 0.82f, angle);
        g.setColour(ring.getAlpha() > 0 ? ring : flText);
        g.drawLine({ inner, outer }, 2.0f);
    }
};

// =============================================================================
// FL-Style LED Switch / Pill Button
// =============================================================================
class ChannelSamplerEditor::LedToggle final : public juce::Component
{
public:
    LedToggle(const juce::String& labelText, juce::Colour activeColour, bool isHeaderPill = false)
        : text(labelText), litColour(activeColour), headerPill(isHeaderPill)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setToggleState(bool shouldBeOn)
    {
        if (on != shouldBeOn)
        {
            on = shouldBeOn;
            repaint();
        }
    }

    bool getToggleState() const noexcept { return on; }

    void paint(juce::Graphics& g) override
    {
        const float alpha = isEnabled() ? 1.0f : 0.42f;
        if (headerPill)
        {
            const auto dotBox = juce::Rectangle<float>(16.0f, 16.0f).withCentre({ getWidth() * 0.5f, 11.0f });
            g.setColour((on ? juce::Colour(0xff3f7e3d) : juce::Colour(0xff23272c)).withMultipliedAlpha(alpha));
            g.fillEllipse(dotBox);
            g.setColour(juce::Colour(0xff16181c).withMultipliedAlpha(alpha));
            g.drawEllipse(dotBox, 1.4f);
            g.setColour((on ? juce::Colour(0xffb8ff9e) : juce::Colour(0xff4e5661)).withMultipliedAlpha(alpha));
            g.fillEllipse(dotBox.reduced(4.0f));

            g.setColour(flDim.withMultipliedAlpha(alpha));
            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.drawText(text, 0, 20, getWidth(), 12, juce::Justification::centred);
            return;
        }

        const auto dot = juce::Rectangle<float>(13.0f, 13.0f).withCentre({ 8.0f, getHeight() * 0.5f });
        g.setColour((on ? litColour.darker(0.65f) : juce::Colour(0xff1f2328)).withMultipliedAlpha(alpha));
        g.fillEllipse(dot);
        g.setColour((on ? litColour.withAlpha(0.75f) : juce::Colour(0xff4d5561)).withMultipliedAlpha(alpha));
        g.drawEllipse(dot, 1.3f);

        g.setColour((on ? litColour : juce::Colour(0xff555e6b)).withMultipliedAlpha(alpha));
        g.fillEllipse(dot.reduced(4.0f));

        g.setColour(flText.withMultipliedAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawFittedText(text, 20, 0, std::max(1, getWidth() - 22), getHeight(), juce::Justification::centredLeft, 1);
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!isEnabled() || !getLocalBounds().contains(e.getPosition()))
            return;
        on = !on;
        repaint();
        if (onClick)
            onClick();
    }

    std::function<void()> onClick;

private:
    juce::String text;
    juce::Colour litColour;
    bool headerPill { false };
    bool on { false };
};

// =============================================================================
// FL-Style Red-Tinted Digital LCD Spinner (Drag / Wheel / Click-Step)
// =============================================================================
class ChannelSamplerEditor::LcdSpinner final : public juce::Component,
                                             public juce::SettableTooltipClient
{
public:
    LcdSpinner(int minVal, int maxVal, int initialVal, juce::String zeroText = {})
        : minV(minVal), maxV(maxVal), val(initialVal), zeroLabel(std::move(zeroText))
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }

    void setRange(int minVal, int maxVal)
    {
        minV = minVal;
        maxV = std::max(minVal, maxVal);
        setValue(val, juce::dontSendNotification);
    }

    void setValue(int v, juce::NotificationType notify = juce::sendNotificationSync)
    {
        const int clamped = std::clamp(v, minV, maxV);
        if (val != clamped)
        {
            val = clamped;
            repaint();
            if (notify != juce::dontSendNotification && onChange)
                onChange(val, true);
        }
    }

    int getValue() const noexcept { return val; }

    void setFormatter(std::function<juce::String(int)> fmt) { formatter = std::move(fmt); repaint(); }

    void paint(juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat();
        g.setColour(flLcdBg);
        g.fillRoundedRectangle(box, 3.5f);
        g.setColour(juce::Colour(0xff221719));
        g.drawRoundedRectangle(box.reduced(0.5f), 3.5f, 1.0f);

        juce::String display;
        if (formatter)
            display = formatter(val);
        else if (val == 0 && zeroLabel.isNotEmpty())
            display = zeroLabel;
        else
            display = juce::String(val);

        g.setColour(flLcdText);
        g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
        g.drawText(display, getLocalBounds(), juce::Justification::centred);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isMiddleButtonDown())
        {
            setValue(defaultVal);
            return;
        }
        dragStartY = e.y;
        dragStartVal = val;
        dragChanged = false;
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int stepPx = e.mods.isCtrlDown() ? 14 : 6;
        const int delta = (dragStartY - e.y) / stepPx;
        const int next = std::clamp(dragStartVal + delta, minV, maxV);
        if (next != val)
        {
            val = next;
            dragChanged = true;
            repaint();
            if (onChange)
                onChange(val, false);
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (dragChanged && onChange)
            onChange(val, true);
        dragChanged = false;
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        const int dir = wheel.deltaY > 0.0f ? 1 : (wheel.deltaY < 0.0f ? -1 : 0);
        if (dir != 0)
            setValue(val + dir);
    }

    int defaultVal { 0 };
    std::function<void(int, bool commit)> onChange;

private:
    int minV {}, maxV {}, val {};
    juce::String zeroLabel;
    std::function<juce::String(int)> formatter;
    int dragStartY {}, dragStartVal {};
    bool dragChanged { false };
};

// =============================================================================
// Interactive Waveform Viewport + Step Badge + Overview Scroll Strip
// =============================================================================
class ChannelSamplerEditor::WaveformView final : public juce::Component
{
public:
    WaveformView()
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setSampleData(std::shared_ptr<const Sample> sample, const SamplerSettings& settings,
                       const MixSettings& mixSettings, double projectBpm)
    {
        displaySample = std::move(sample);
        sampler = settings;
        mix = mixSettings;
        bpm = projectBpm;
        repaint();
    }

    float offsetForX(int x) const noexcept
    {
        const float w = static_cast<float>(std::max(1, getWidth()));
        const float rel = std::clamp(static_cast<float>(x) / w, 0.0f, 0.999f);
        return std::clamp(viewStart + rel * (viewEnd - viewStart), 0.0f, 0.999f);
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds();
        const auto strip = bounds.withTop(bounds.getBottom() - 18);
        const auto waveArea = bounds.withTrimmedBottom(18);

        g.setColour(flDark);
        g.fillRoundedRectangle(bounds.toFloat(), 4.0f);

        // Beat grid
        g.setColour(juce::Colour(0xff262b33));
        for (int i = 1; i < 4; ++i)
        {
            const float gx = waveArea.getX() + waveArea.getWidth() * (static_cast<float>(i) / 4.0f);
            g.drawVerticalLine(static_cast<int>(gx), static_cast<float>(waveArea.getY()), static_cast<float>(waveArea.getBottom()));
        }

        // Zero-crossing axis
        const float midY = static_cast<float>(waveArea.getCentreY());
        g.setColour(juce::Colour(0xff4b525e));
        g.drawHorizontalLine(static_cast<int>(midY), static_cast<float>(waveArea.getX()), static_cast<float>(waveArea.getRight()));

        // Start offset overlay
        if (sampler.startOffset > 0.001f)
        {
            const float norm = (sampler.startOffset - viewStart) / std::max(1.0e-4f, viewEnd - viewStart);
            const float offX = std::clamp(norm, 0.0f, 1.0f) * waveArea.getWidth();
            if (offX > 0.0f)
            {
                g.setColour(flOrange.withAlpha(0.14f));
                g.fillRect(static_cast<float>(waveArea.getX()), static_cast<float>(waveArea.getY()), offX, static_cast<float>(waveArea.getHeight()));
            }
            g.setColour(flOrange);
            g.drawVerticalLine(static_cast<int>(offX), static_cast<float>(waveArea.getY()), static_cast<float>(waveArea.getBottom()));
        }

        // Loop markers
        if (sampler.useLoopPoints)
        {
            const auto drawMarker = [&](float normPos, juce::Colour col)
            {
                const float rel = (normPos - viewStart) / std::max(1.0e-4f, viewEnd - viewStart);
                if (rel >= 0.0f && rel <= 1.0f)
                {
                    const int mx = static_cast<int>(rel * waveArea.getWidth());
                    g.setColour(col);
                    g.drawVerticalLine(mx, static_cast<float>(waveArea.getY()), static_cast<float>(waveArea.getBottom()));
                }
            };
            drawMarker(sampler.loopStart, flGreen);
            drawMarker(sampler.loopEnd, flRed);
        }

        // Waveform drawing
        if (displaySample && displaySample->audio.getNumSamples() > 0 && displaySample->audio.getNumChannels() > 0)
        {
            const int totalFrames = displaySample->audio.getNumSamples();
            const int channels = displaySample->audio.getNumChannels();
            const int startFrame = std::clamp(static_cast<int>(viewStart * totalFrames), 0, std::max(0, totalFrames - 1));
            const int endFrame = std::clamp(static_cast<int>(viewEnd * totalFrames), startFrame + 1, totalFrames);
            const int span = std::max(1, endFrame - startFrame);

            const int w = std::max(1, waveArea.getWidth());
            const float halfH = waveArea.getHeight() * 0.44f;
            const float gainScale = mix.muted ? 0.35f : std::clamp(mix.gain / 0.8f, 0.1f, 1.4f);

            g.setColour(mix.muted ? flDim : flWave);
            for (int px = 0; px < w; ++px)
            {
                const int f0 = startFrame + static_cast<int>((static_cast<double>(px) / w) * span);
                const int f1 = std::min(endFrame, std::max(f0 + 1, startFrame + static_cast<int>((static_cast<double>(px + 1) / w) * span)));
                float minVal = 1.0f, maxVal = -1.0f;
                for (int f = f0; f < f1; ++f)
                {
                    float s = displaySample->audio.getSample(0, f);
                    if (channels > 1)
                        s = 0.5f * (s + displaySample->audio.getSample(1, f));
                    minVal = std::min(minVal, s);
                    maxVal = std::max(maxVal, s);
                }
                const float yTop = midY - std::clamp(maxVal * gainScale, -1.0f, 1.0f) * halfH;
                const float yBot = midY - std::clamp(minVal * gainScale, -1.0f, 1.0f) * halfH;
                g.drawVerticalLine(waveArea.getX() + px, yTop, std::max(yTop + 1.0f, yBot));
            }
        }
        else
        {
            g.setColour(flDim);
            g.setFont(juce::Font(juce::FontOptions(12.0f)));
            g.drawText("Drop an audio file here or click ... to load a sample", waveArea, juce::Justification::centred);
        }

        // Watermark
        g.setColour(juce::Colours::white.withAlpha(0.16f));
        g.setFont(juce::Font(juce::FontOptions(20.0f, juce::Font::bold)));
        g.drawText("Sampler", waveArea.reduced(14, 8), juce::Justification::topRight);

        // 16-step badge
        badgeRect = juce::Rectangle<int>(waveArea.getRight() - 56, waveArea.getBottom() - 22, 48, 18);
        g.setColour(juce::Colour(0x991c2026));
        g.fillRoundedRectangle(badgeRect.toFloat(), 3.0f);
        g.setColour(sampler.tempoSyncLoop ? flGreen : flText);
        g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
        const juce::String badgeTxt = juce::String(sampler.stepLength) + (sampler.tempoSyncLoop ? " [S]" : " []");
        g.drawText(badgeTxt, badgeRect, juce::Justification::centred);

        // Overview / Telemetry footer strip
        g.setColour(juce::Colour(0xff252a31));
        g.fillRect(strip);
        g.setColour(flBorder);
        g.drawHorizontalLine(strip.getY(), static_cast<float>(strip.getX()), static_cast<float>(strip.getRight()));

        // Zoom indicator bar
        if (viewEnd - viewStart < 0.999f)
        {
            g.setColour(flOrange.withAlpha(0.35f));
            const float zx = strip.getX() + viewStart * strip.getWidth();
            const float zw = std::max(8.0f, (viewEnd - viewStart) * strip.getWidth());
            g.fillRect(zx, static_cast<float>(strip.getY() + 2), zw, static_cast<float>(strip.getHeight() - 4));
        }

        juce::String telemetry = "No sample loaded";
        if (displaySample && displaySample->audio.getNumSamples() > 0)
        {
            const double kHz = displaySample->sampleRate / 1000.0;
            const float peakDb = computeSamplePeakDb(*displaySample);
            telemetry = juce::String(kHz, 1) + " kHz  |  " + juce::String(displaySample->bitDepth)
                + "-bit PCM  |  Peak: " + juce::String(peakDb, 1) + " dBFS";
        }
        g.setColour(flDim);
        g.setFont(juce::Font(juce::FontOptions(10.5f)));
        g.drawText(telemetry, strip.reduced(8, 0), juce::Justification::centred);

        g.setColour(flBorder);
        g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), 4.0f, 1.0f);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (onContextMenu)
                onContextMenu(e.getScreenPosition());
            return;
        }
        if (badgeRect.contains(e.getPosition()))
        {
            if (onToggleTempoSync)
                onToggleTempoSync();
            return;
        }
        if (e.y < getHeight() - 18 && onAuditionAt)
            onAuditionAt(offsetForX(e.x));
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        const float span = viewEnd - viewStart;
        const float factor = wheel.deltaY > 0.0f ? 0.78f : 1.28f;
        const float newSpan = std::clamp(span * factor, 0.02f, 1.0f);
        const float anchor = offsetForX(e.x);
        const float rel = (anchor - viewStart) / std::max(1.0e-4f, span);
        viewStart = std::clamp(anchor - rel * newSpan, 0.0f, 1.0f - newSpan);
        viewEnd = viewStart + newSpan;
        repaint();
    }

    std::function<void(float)> onAuditionAt;
    std::function<void()> onToggleTempoSync;
    std::function<void(juce::Point<int>)> onContextMenu;

private:
    std::shared_ptr<const Sample> displaySample;
    SamplerSettings sampler;
    MixSettings mix;
    double bpm { 130.0 };
    float viewStart { 0.0f }, viewEnd { 1.0f };
    juce::Rectangle<int> badgeRect;
};

// =============================================================================
// INS Tab Live DAHDSR Envelope Preview Plot
// =============================================================================
class ChannelSamplerEditor::EnvelopePlot final : public juce::Component
{
public:
    void setEnvelope(const DahdsrEnvelope& e) { env = e; repaint(); }

    void paint(juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat();
        g.setColour(flDark);
        g.fillRoundedRectangle(box, 4.0f);
        g.setColour(flBorder);
        g.drawRoundedRectangle(box.reduced(0.5f), 4.0f, 1.0f);

        const float w = box.getWidth() - 16.0f;
        const float h = box.getHeight() - 14.0f;
        const float x0 = box.getX() + 8.0f;
        const float y0 = box.getBottom() - 7.0f;

        const double totalMs = std::max(100.0, static_cast<double>(env.delayMs + env.attackMs + env.holdMs + env.decayMs + env.releaseMs + 150.0));
        const auto xAt = [&](double ms) { return x0 + static_cast<float>(ms / totalMs) * w; };
        const auto yAt = [&](float lvl) { return y0 - std::clamp(lvl, 0.0f, 1.0f) * h; };

        double t = 0.0;
        juce::Path p;
        p.startNewSubPath(x0, y0);
        t += env.delayMs;
        p.lineTo(xAt(t), y0);
        t += env.attackMs;
        p.lineTo(xAt(t), yAt(1.0f));
        t += env.holdMs;
        p.lineTo(xAt(t), yAt(1.0f));
        t += env.decayMs;
        p.lineTo(xAt(t), yAt(env.sustain));
        t += 120.0;
        p.lineTo(xAt(t), yAt(env.sustain));
        t += env.releaseMs;
        p.lineTo(xAt(t), y0);

        g.setColour(env.enabled ? flGreen : flDim);
        g.strokePath(p, juce::PathStrokeType(2.0f));
    }

private:
    DahdsrEnvelope env;
};

// =============================================================================
// ChannelSamplerEditor
// =============================================================================
ChannelSamplerEditor::ChannelSamplerEditor(int chId, const juce::String& chName, const juce::File& file,
                                           std::shared_ptr<const Sample> raw, std::shared_ptr<const Sample> cached,
                                           const MixSettings& chMix, int dest, int busCount,
                                           double projectBpm, const SamplerSettings& settings)
    : channelId(chId), channelName(chName), sampleFile(file), rawSample(std::move(raw)),
      cachedSample(std::move(cached)), mix(chMix), destination(dest),
      totalBuses(std::max(1, busCount)), bpm(projectBpm), model(settings)
{
    knobLook = std::make_unique<KnobLook>();

    // Header Tabs
    const std::array<const char*, 3> tabNames { "SMP", "INS", "MISC" };
    for (int i = 0; i < 3; ++i)
    {
        auto& btn = tabButtons[static_cast<std::size_t>(i)];
        btn.setButtonText(tabNames[static_cast<std::size_t>(i)]);
        btn.setClickingTogglesState(false);
        btn.onClick = [this, i] { setTab(static_cast<Tab>(i)); };
        addAndMakeVisible(btn);
    }

    onLed = std::make_unique<LedToggle>("ON", flGreen, true);
    onLed->onClick = [this] { mix.muted = !onLed->getToggleState(); emitEdit(true); };
    addAndMakeVisible(*onLed);

    configureKnob(panKnob, -1.0, 1.0, 0.01, 0.0, "Channel Pan (middle/double-click to center)", [this]
    {
        mix.pan = static_cast<float>(panKnob.getValue());
        emitEdit(!dragging);
    });
    configureKnob(volKnob, 0.0, 1.25, 0.01, 0.8, "Channel Volume (default 80%)", [this]
    {
        mix.gain = static_cast<float>(volKnob.getValue());
        emitEdit(!dragging);
    }, flGreen);
    configureKnob(pitchKnob, -1.0, 1.0, 0.01, 0.0, "Master Pitch Bend (+/- RANGE semitones)", [this]
    {
        model.pitchKnob = static_cast<float>(pitchKnob.getValue());
        emitEdit(!dragging);
    });

    rangeSpinner = std::make_unique<LcdSpinner>(1, 48, model.pitchRangeSemitones);
    rangeSpinner->defaultVal = 2;
    rangeSpinner->setTooltip("Pitch Bend Range (1 to 48 semitones)");
    rangeSpinner->onChange = [this](int val, bool commit)
    {
        model.pitchRangeSemitones = val;
        emitEdit(commit);
    };
    addAndMakeVisible(*rangeSpinner);

    trackSpinner = std::make_unique<LcdSpinner>(0, std::max(0, totalBuses - 1), destination, "--");
    trackSpinner->defaultVal = 0;
    trackSpinner->setTooltip("Mixer Insert Destination (-- = Master)");
    trackSpinner->onChange = [this](int val, bool commit)
    {
        destination = val;
        emitEdit(commit);
    };
    addAndMakeVisible(*trackSpinner);

    initSmallLabel(panLbl, "PAN", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(volLbl, "VOL", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(pitchLbl, "PITCH", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(rangeLbl, "RANGE", flDim, juce::Justification::centred, 7.5f);
    initSmallLabel(trackLbl, "TRACK", flDim, juce::Justification::centred, 8.5f);
    for (auto* l : { &panLbl, &volLbl, &pitchLbl, &rangeLbl, &trackLbl })
        addAndMakeVisible(*l);

    // =========================================================================
    // SMP Page
    // =========================================================================
    addAndMakeVisible(smpPage);

    initSmallLabel(fileTitle, "File", flDim, juce::Justification::centredLeft, 11.5f);
    initSmallLabel(fileNameLbl, "", flText, juce::Justification::centredLeft, 11.5f);
    smpPage.addAndMakeVisible(fileTitle);
    smpPage.addAndMakeVisible(fileNameLbl);
    for (auto* b : { &browseBtn, &locateBtn, &unloadBtn })
        smpPage.addAndMakeVisible(*b);
    browseBtn.setTooltip("Load audio sample...");
    locateBtn.setTooltip("Locate sample in Browser");
    unloadBtn.setTooltip("Unload sample");

    browseBtn.onClick = [this]
    {
        if (fileChooser != nullptr)
            return;
        fileChooser = std::make_unique<juce::FileChooser>("Choose sample",
            sampleFile.existsAsFile() ? sampleFile.getParentDirectory() : juce::File(), "*.wav;*.flac;*.mp3;*.ogg;*.aif;*.aiff");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<ChannelSamplerEditor>(this)](const juce::FileChooser& dialog)
            {
                if (!safe)
                    return;
                const auto f = dialog.getResult();
                safe->fileChooser.reset();
                if (f.existsAsFile() && safe->onLoadFile)
                    safe->onLoadFile(f);
            });
    };
    locateBtn.onClick = [this] { if (onLocateInBrowser && sampleFile != juce::File()) onLocateInBrowser(sampleFile); };
    unloadBtn.onClick = [this] { if (onUnloadSample) onUnloadSample(); };

    // Content
    initSmallLabel(contentTitle, "Content", flText, juce::Justification::centredLeft, 11.5f);
    initSmallLabel(declickLbl, "Declicking mode", flText, juce::Justification::centredLeft, 11.0f);
    smpPage.addAndMakeVisible(contentTitle);
    smpPage.addAndMakeVisible(declickLbl);

    keepOnDiskLed = std::make_unique<LedToggle>("Keep on disk", flRed);
    loadRegionsLed = std::make_unique<LedToggle>("Load regions", flRed);
    resampleLed = std::make_unique<LedToggle>("Resample", flRed);
    loadSlicesLed = std::make_unique<LedToggle>("Load slice markers", flRed);
    keepOnDiskLed->onClick = [this] { model.keepOnDisk = keepOnDiskLed->getToggleState(); refreshUiFromModel(); emitEdit(true); };
    loadRegionsLed->onClick = [this] { model.loadRegions = loadRegionsLed->getToggleState(); emitEdit(true); };
    resampleLed->onClick = [this] { model.autoResample = resampleLed->getToggleState(); emitEdit(true); };
    loadSlicesLed->onClick = [this] { model.loadSliceMarkers = loadSlicesLed->getToggleState(); emitEdit(true); };
    for (auto* l : { keepOnDiskLed.get(), loadRegionsLed.get(), resampleLed.get(), loadSlicesLed.get() })
        smpPage.addAndMakeVisible(*l);

    declickBox.addItem("Out only (no bleeding)", 1);
    declickBox.addItem("Transient (no bleeding)", 2);
    declickBox.addItem("Transient (bleeding)", 3);
    declickBox.addItem("Generic (bleeding)", 4);
    declickBox.addItem("Smooth (bleeding)", 5);
    declickBox.addItem("Crossfade (bleeding)", 6);
    declickBox.onChange = [this]
    {
        if (syncing) return;
        model.declickMode = static_cast<DeclickMode>(std::max(0, declickBox.getSelectedId() - 1));
        emitEdit(true);
    };
    smpPage.addAndMakeVisible(declickBox);

    // Playback
    initSmallLabel(playbackTitle, "Playback", flText, juce::Justification::centredLeft, 11.5f);
    smpPage.addAndMakeVisible(playbackTitle);
    configureKnob(startOffsetKnob, 0.0, 1.0, 0.005, 0.0, "Real-time Start Offset (automatable)", [this]
    {
        model.startOffset = static_cast<float>(startOffsetKnob.getValue());
        waveformView->setSampleData(cachedSample ? cachedSample : rawSample, model, mix, bpm);
        emitEdit(!dragging);
    });
    configureKnob(loopStartKnob, 0.0, 1.0, 0.005, 0.0, "Loop Start Marker", [this]
    {
        model.loopStart = static_cast<float>(std::min(loopStartKnob.getValue(), static_cast<double>(model.loopEnd) - 0.01));
        waveformView->setSampleData(cachedSample ? cachedSample : rawSample, model, mix, bpm);
        emitEdit(!dragging);
    });
    configureKnob(loopEndKnob, 0.0, 1.0, 0.005, 1.0, "Loop End Marker", [this]
    {
        model.loopEnd = static_cast<float>(std::max(loopEndKnob.getValue(), static_cast<double>(model.loopStart) + 0.01));
        waveformView->setSampleData(cachedSample ? cachedSample : rawSample, model, mix, bpm);
        emitEdit(!dragging);
    });
    useLoopLed = std::make_unique<LedToggle>("Use loop points", flRed);
    pingPongLed = std::make_unique<LedToggle>("Ping pong loop", flRed);
    useLoopLed->onClick = [this] { model.useLoopPoints = useLoopLed->getToggleState(); emitEdit(true); };
    pingPongLed->onClick = [this] { model.pingPongLoop = pingPongLed->getToggleState(); emitEdit(true); };
    initSmallLabel(startOffsetLbl, "START OFFSET", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(loopStartLbl, "START", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(loopEndLbl, "END", flDim, juce::Justification::centred, 8.5f);
    for (auto* c : std::initializer_list<juce::Component*> {
             &startOffsetKnob, &loopStartKnob, &loopEndKnob, useLoopLed.get(), pingPongLed.get(),
             &startOffsetLbl, &loopStartLbl, &loopEndLbl })
        smpPage.addAndMakeVisible(*c);

    // Time Stretching
    initSmallLabel(stretchTitle, "Time stretching", flText, juce::Justification::centredLeft, 11.5f);
    initSmallLabel(stretchModeLbl, "Mode", flText, juce::Justification::centredLeft, 11.0f);
    smpPage.addAndMakeVisible(stretchTitle);
    smpPage.addAndMakeVisible(stretchModeLbl);

    configureKnob(tsPitchKnob, -1200.0, 1200.0, 10.0, 0.0, "Time-Stretch Pitch (cents)", [this]
    {
        model.stretchPitchCents = static_cast<float>(tsPitchKnob.getValue());
        emitEdit(!dragging);
    });
    configureKnob(tsMulKnob, 0.25, 4.0, 0.01, 1.0, "Time Multiplier (25% - 400%)", [this]
    {
        model.stretchMul = static_cast<float>(tsMulKnob.getValue());
        emitEdit(!dragging);
    });
    configureKnob(tsTimeKnob, 0.0, 32.0, 0.25, 0.0, "Tempo-locked Duration (beats). Right-click for presets.", [this]
    {
        model.stretchTimeBeats = tsTimeKnob.getValue();
        emitEdit(!dragging);
    });
    struct TimeRightClick final : juce::MouseListener
    {
        std::function<void()> onPopup;
        void mouseDown(const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && onPopup) onPopup(); }
    };
    auto* timeMenuListener = new TimeRightClick();
    timeMenuListener->onPopup = [this] { showTimeMenu(tsTimeKnob); };
    tsTimeKnob.addMouseListener(timeMenuListener, false);
    // Owned via properties for clean teardown
    tsTimeKnob.getProperties().set("rightClickHook", juce::var(reinterpret_cast<juce::int64>(timeMenuListener)));

    configureKnob(formantKnob, -1.0, 1.0, 0.01, 0.0, "Formant Shift (Stretch Pro)", [this]
    {
        model.formantShift = static_cast<float>(formantKnob.getValue());
        emitEdit(!dragging);
    }, flOrange);

    stretchModeBox.addItem("Resample", 1);
    stretchModeBox.addItem("Stretch", 2);
    stretchModeBox.addItem("Stretch Pro", 3);
    stretchModeBox.addItem("e3 generic", 4);
    stretchModeBox.addItem("e3 mono", 5);
    stretchModeBox.addItem("Slice stretch", 6);
    stretchModeBox.addItem("Slice map", 7);
    stretchModeBox.onChange = [this]
    {
        if (syncing) return;
        model.stretchMode = static_cast<StretchMode>(std::max(0, stretchModeBox.getSelectedId() - 1));
        refreshUiFromModel();
        emitEdit(true);
    };
    initSmallLabel(tsPitchLbl, "PITCH", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(tsMulLbl, "MUL", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(tsTimeLbl, "TIME", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(formantLbl, "FORMANT", flDim, juce::Justification::centred, 8.0f);
    for (auto* c : std::initializer_list<juce::Component*> {
             &tsPitchKnob, &tsMulKnob, &tsTimeKnob, &formantKnob, &stretchModeBox,
             &tsPitchLbl, &tsMulLbl, &tsTimeLbl, &formantLbl })
        smpPage.addAndMakeVisible(*c);

    // Precomputed Effects
    initSmallLabel(preTitle, "Precomputed effects", flText, juce::Justification::centredLeft, 11.5f);
    smpPage.addAndMakeVisible(preTitle);
    smpPage.addAndMakeVisible(wrenchTabBtn);
    smpPage.addAndMakeVisible(valveTabBtn);
    wrenchTabBtn.onClick = [this] { setPrecomputedPage(PrecomputedPage::tools); };
    valveTabBtn.onClick = [this] { setPrecomputedPage(PrecomputedPage::valve); };

    smpPage.addAndMakeVisible(preToolsGroup);
    smpPage.addChildComponent(preValveGroup);

    dcOffsetLed = std::make_unique<LedToggle>("Remove DC offset", flGreen);
    revPolarityLed = std::make_unique<LedToggle>("Reverse polarity", flGreen);
    normalizeLed = std::make_unique<LedToggle>("Normalize", flGreen);
    fadeStereoLed = std::make_unique<LedToggle>("Fade stereo", flGreen);
    reverseLed = std::make_unique<LedToggle>("Reverse", flGreen);
    swapStereoLed = std::make_unique<LedToggle>("Swap stereo", flGreen);

    dcOffsetLed->onClick = [this] { model.tools.removeDcOffset = dcOffsetLed->getToggleState(); emitEdit(true); };
    revPolarityLed->onClick = [this] { model.tools.reversePolarity = revPolarityLed->getToggleState(); emitEdit(true); };
    normalizeLed->onClick = [this] { model.tools.normalize = normalizeLed->getToggleState(); emitEdit(true); };
    fadeStereoLed->onClick = [this] { model.tools.fadeStereo = fadeStereoLed->getToggleState(); emitEdit(true); };
    reverseLed->onClick = [this] { model.tools.reverse = reverseLed->getToggleState(); emitEdit(true); };
    swapStereoLed->onClick = [this] { model.tools.swapStereo = swapStereoLed->getToggleState(); emitEdit(true); };
    for (auto* l : { dcOffsetLed.get(), revPolarityLed.get(), normalizeLed.get(), fadeStereoLed.get(), reverseLed.get(), swapStereoLed.get() })
        preToolsGroup.addAndMakeVisible(*l);

    configureKnob(smpStartKnob, 0.0, 0.95, 0.005, 0.0, "Precomputed Sample Start Trim", [this]
    {
        model.tools.smpStart = static_cast<float>(std::min(smpStartKnob.getValue(), static_cast<double>(model.tools.smpLength) - 0.01));
        emitEdit(!dragging);
    });
    configureKnob(smpLengthKnob, 0.05, 1.0, 0.005, 1.0, "Precomputed Sample Length Trim", [this]
    {
        model.tools.smpLength = static_cast<float>(std::max(smpLengthKnob.getValue(), static_cast<double>(model.tools.smpStart) + 0.01));
        emitEdit(!dragging);
    }, flOrange);
    configureKnob(fadeInKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Fade In", [this] { model.tools.fadeIn = static_cast<float>(fadeInKnob.getValue()); emitEdit(!dragging); });
    configureKnob(fadeOutKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Fade Out", [this] { model.tools.fadeOut = static_cast<float>(fadeOutKnob.getValue()); emitEdit(!dragging); });
    configureKnob(crossfadeKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Loop Crossfade", [this] { model.tools.crossfade = static_cast<float>(crossfadeKnob.getValue()); emitEdit(!dragging); });
    configureKnob(trimKnob, 0.0, 1.0, 0.01, 0.0, "Trailing Silence Gate Threshold", [this] { model.tools.trimThreshold = static_cast<float>(trimKnob.getValue()); emitEdit(!dragging); });

    initSmallLabel(smpStartLbl, "SMP START", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(smpLengthLbl, "LENGTH", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(fadeInLbl, "IN", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(fadeOutLbl, "OUT", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(crossfadeLbl, "CROSSFADE", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(trimLbl, "TRIM", flDim, juce::Justification::centred, 8.0f);
    for (auto* c : std::initializer_list<juce::Component*> {
             &smpStartKnob, &smpLengthKnob, &fadeInKnob, &fadeOutKnob, &crossfadeKnob, &trimKnob,
             &smpStartLbl, &smpLengthLbl, &fadeInLbl, &fadeOutLbl, &crossfadeLbl, &trimLbl })
        preToolsGroup.addAndMakeVisible(*c);

    // Valve sub-page
    configureKnob(boostKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Boost", [this] { model.valve.boost = static_cast<float>(boostKnob.getValue()); emitEdit(!dragging); });
    configureKnob(eqKnob, -1.0, 1.0, 0.01, 0.0, "Precomputed Tilt EQ", [this] { model.valve.eqTilt = static_cast<float>(eqKnob.getValue()); emitEdit(!dragging); });
    configureKnob(rmMixKnob, 0.0, 1.0, 0.01, 0.0, "Ring Modulator Mix", [this] { model.valve.rmMix = static_cast<float>(rmMixKnob.getValue()); emitEdit(!dragging); });
    configureKnob(rmFreqKnob, 0.0, 1.0, 0.01, 0.25, "Ring Modulator Frequency", [this] { model.valve.rmFreq = static_cast<float>(rmFreqKnob.getValue()); emitEdit(!dragging); });
    configureKnob(cutKnob, 0.0, 1.0, 0.01, 1.0, "Precomputed Low-Pass Cutoff", [this] { model.valve.cut = static_cast<float>(cutKnob.getValue()); emitEdit(!dragging); });
    configureKnob(resKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Filter Resonance", [this] { model.valve.res = static_cast<float>(resKnob.getValue()); emitEdit(!dragging); });
    configureKnob(reverbKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Reverb Mix", [this] { model.valve.reverbMix = static_cast<float>(reverbKnob.getValue()); emitEdit(!dragging); });
    configureKnob(delayKnob, -1.0, 1.0, 0.01, 0.0, "Haas Stereo Delay (+/-20ms)", [this] { model.valve.stereoDelay = static_cast<float>(delayKnob.getValue()); emitEdit(!dragging); });
    configureKnob(pogoKnob, -1.0, 1.0, 0.01, 0.0, "Pogo Pitch-Drop Envelope", [this] { model.valve.pogo = static_cast<float>(pogoKnob.getValue()); emitEdit(!dragging); }, flOrange);
    clipLed = std::make_unique<LedToggle>("CLIP", flOrange);
    reverbHallLed = std::make_unique<LedToggle>("HALL", flOrange);
    clipLed->onClick = [this] { model.valve.clip = clipLed->getToggleState(); emitEdit(true); };
    reverbHallLed->onClick = [this] { model.valve.reverbHall = reverbHallLed->getToggleState(); emitEdit(true); };
    initSmallLabel(boostLbl, "BOOST", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(eqLbl, "EQ", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(rmMixLbl, "RM MIX", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(rmFreqLbl, "RM FRQ", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(cutLbl, "CUT", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(resLbl, "RES", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(reverbLbl, "REVERB", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(delayLbl, "ST DEL", flDim, juce::Justification::centred, 8.0f);
    initSmallLabel(pogoLbl, "POGO", flDim, juce::Justification::centred, 8.0f);
    for (auto* c : std::initializer_list<juce::Component*> {
             &boostKnob, &eqKnob, &rmMixKnob, &rmFreqKnob, &cutKnob, &resKnob, &reverbKnob, &delayKnob, &pogoKnob,
             clipLed.get(), reverbHallLed.get(),
             &boostLbl, &eqLbl, &rmMixLbl, &rmFreqLbl, &cutLbl, &resLbl, &reverbLbl, &delayLbl, &pogoLbl })
        preValveGroup.addAndMakeVisible(*c);

    // Waveform View
    waveformView = std::make_unique<WaveformView>();
    waveformView->onAuditionAt = [this](float offset) { if (onAuditionAt) onAuditionAt(offset); };
    waveformView->onToggleTempoSync = [this] { model.tempoSyncLoop = !model.tempoSyncLoop; refreshUiFromModel(); emitEdit(true); };
    waveformView->onContextMenu = [this](juce::Point<int> screenPos)
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Reset precomputed effects");
        menu.addItem(2, "Detect step length from BPM");
        menu.addItem(3, "Locate in Browser", sampleFile != juce::File());
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screenPos.x, screenPos.y, 1, 1 }),
            [safe = juce::Component::SafePointer<ChannelSamplerEditor>(this)](int choice)
            {
                if (!safe) return;
                if (choice == 1)
                {
                    safe->model.tools = {};
                    safe->model.valve = {};
                    safe->refreshUiFromModel();
                    safe->emitEdit(true);
                }
                else if (choice == 2 && safe->rawSample)
                {
                    safe->model.stepLength = detectStepLength(*safe->rawSample, safe->bpm);
                    safe->refreshUiFromModel();
                    safe->emitEdit(true);
                }
                else if (choice == 3 && safe->onLocateInBrowser && safe->sampleFile != juce::File())
                {
                    safe->onLocateInBrowser(safe->sampleFile);
                }
            });
    };
    smpPage.addAndMakeVisible(*waveformView);

    // =========================================================================
    // INS Page
    // =========================================================================
    addChildComponent(insPage);
    const std::array<const char*, 5> insNames { "Pan", "Vol", "Mod X", "Mod Y", "Pitch" };
    for (int i = 0; i < 5; ++i)
    {
        auto& btn = insTargetBtns[static_cast<std::size_t>(i)];
        btn.setButtonText(insNames[static_cast<std::size_t>(i)]);
        btn.onClick = [this, i] { insTarget = i; refreshUiFromModel(); };
        insPage.addAndMakeVisible(btn);
    }
    envPlot = std::make_unique<EnvelopePlot>();
    insPage.addAndMakeVisible(*envPlot);

    const auto currentArt = [this]() -> SamplerArticulator&
    {
        switch (insTarget)
        {
            case 0: return model.instrument.pan;
            case 1: return model.instrument.volume;
            case 2: return model.instrument.modX;
            case 3: return model.instrument.modY;
            default: return model.instrument.pitch;
        }
    };

    envEnableLed = std::make_unique<LedToggle>("Envelope", flGreen);
    envEnableLed->onClick = [this, currentArt] { currentArt().env.enabled = envEnableLed->getToggleState(); envPlot->setEnvelope(currentArt().env); emitEdit(true); };
    lfoEnableLed = std::make_unique<LedToggle>("LFO", flOrange);
    lfoEnableLed->onClick = [this, currentArt] { currentArt().lfo.enabled = lfoEnableLed->getToggleState(); emitEdit(true); };
    lfoTempoLed = std::make_unique<LedToggle>("Tempo sync", flOrange);
    lfoTempoLed->onClick = [this, currentArt] { currentArt().lfo.tempoSync = lfoTempoLed->getToggleState(); emitEdit(true); };
    filterEnableLed = std::make_unique<LedToggle>("Enable Filter", flGreen);
    filterEnableLed->onClick = [this] { model.instrument.filterEnabled = filterEnableLed->getToggleState(); emitEdit(true); };
    for (auto* l : { envEnableLed.get(), lfoEnableLed.get(), lfoTempoLed.get(), filterEnableLed.get() })
        insPage.addAndMakeVisible(*l);

    configureKnob(envDelKnob, 0.0, 2000.0, 1.0, 0.0, "Delay (ms)", [this, currentArt] { currentArt().env.delayMs = static_cast<float>(envDelKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); });
    configureKnob(envAttKnob, 0.0, 2000.0, 1.0, 0.0, "Attack (ms)", [this, currentArt] { currentArt().env.attackMs = static_cast<float>(envAttKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); });
    configureKnob(envHoldKnob, 0.0, 2000.0, 1.0, 0.0, "Hold (ms)", [this, currentArt] { currentArt().env.holdMs = static_cast<float>(envHoldKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); });
    configureKnob(envDecKnob, 0.0, 4000.0, 1.0, 200.0, "Decay (ms)", [this, currentArt] { currentArt().env.decayMs = static_cast<float>(envDecKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); });
    configureKnob(envSusKnob, 0.0, 1.0, 0.01, 1.0, "Sustain Level", [this, currentArt] { currentArt().env.sustain = static_cast<float>(envSusKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); });
    configureKnob(envRelKnob, 0.0, 4000.0, 1.0, 20.0, "Release (ms)", [this, currentArt] { currentArt().env.releaseMs = static_cast<float>(envRelKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); });
    configureKnob(envAmtKnob, -1.0, 1.0, 0.01, 0.0, "Envelope Amount", [this, currentArt] { currentArt().env.amount = static_cast<float>(envAmtKnob.getValue()); emitEdit(!dragging); }, flGreen);

    configureKnob(lfoSpdKnob, 0.1, 30.0, 0.1, 4.0, "LFO Speed (Hz)", [this, currentArt] { currentArt().lfo.speedHz = static_cast<float>(lfoSpdKnob.getValue()); emitEdit(!dragging); });
    configureKnob(lfoAmtKnob, -1.0, 1.0, 0.01, 0.0, "LFO Amount", [this, currentArt] { currentArt().lfo.amount = static_cast<float>(lfoAmtKnob.getValue()); emitEdit(!dragging); }, flOrange);
    configureKnob(lfoAttKnob, 0.0, 2000.0, 1.0, 0.0, "LFO Attack (ms)", [this, currentArt] { currentArt().lfo.attackMs = static_cast<float>(lfoAttKnob.getValue()); emitEdit(!dragging); });

    initSmallLabel(envDelLbl, "DEL", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(envAttLbl, "ATT", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(envHoldLbl, "HOLD", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(envDecLbl, "DEC", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(envSusLbl, "SUS", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(envRelLbl, "REL", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(envAmtLbl, "AMT", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(lfoSpdLbl, "SPD", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(lfoAmtLbl, "AMT", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(lfoAttLbl, "ATT", flDim, juce::Justification::centred, 8.5f);

    initSmallLabel(filterTitle, "SVF Filter", flText, juce::Justification::centredLeft, 11.5f);
    initSmallLabel(filterCutLbl, "MOD X (CUT)", flDim, juce::Justification::centred, 8.5f);
    initSmallLabel(filterResLbl, "MOD Y (RES)", flDim, juce::Justification::centred, 8.5f);
    filterTypeBox.addItem("Low Pass", 1);
    filterTypeBox.addItem("Band Pass", 2);
    filterTypeBox.addItem("High Pass", 3);
    filterTypeBox.onChange = [this]
    {
        if (syncing) return;
        model.instrument.filterType = static_cast<SamplerFilterType>(std::max(0, filterTypeBox.getSelectedId() - 1));
        emitEdit(true);
    };
    configureKnob(filterCutKnob, 0.0, 1.0, 0.01, 1.0, "Filter Cutoff (Mod X)", [this] { model.instrument.filterCutoff = static_cast<float>(filterCutKnob.getValue()); emitEdit(!dragging); }, flGreen);
    configureKnob(filterResKnob, 0.0, 1.0, 0.01, 0.0, "Filter Resonance (Mod Y)", [this] { model.instrument.filterResonance = static_cast<float>(filterResKnob.getValue()); emitEdit(!dragging); }, flOrange);

    for (auto* c : std::initializer_list<juce::Component*> {
             &envDelKnob, &envAttKnob, &envHoldKnob, &envDecKnob, &envSusKnob, &envRelKnob, &envAmtKnob,
             &envDelLbl, &envAttLbl, &envHoldLbl, &envDecLbl, &envSusLbl, &envRelLbl, &envAmtLbl,
             &lfoSpdKnob, &lfoAmtKnob, &lfoAttKnob, &lfoSpdLbl, &lfoAmtLbl, &lfoAttLbl,
             &filterTitle, &filterTypeBox, &filterCutKnob, &filterResKnob, &filterCutLbl, &filterResLbl })
        insPage.addAndMakeVisible(*c);

    // =========================================================================
    // MISC Page
    // =========================================================================
    addChildComponent(miscPage);
    initSmallLabel(miscChokeTitle, "Group / Polyphony", flText, juce::Justification::centredLeft, 12.0f);
    initSmallLabel(cutLblMisc, "CUT", flDim, juce::Justification::centred, 9.0f);
    initSmallLabel(cutByLblMisc, "CUT BY", flDim, juce::Justification::centred, 9.0f);
    initSmallLabel(polyLblMisc, "MAX POLY", flDim, juce::Justification::centred, 9.0f);
    initSmallLabel(rootTitle, "Root Note & Slide", flText, juce::Justification::centredLeft, 12.0f);
    initSmallLabel(slideLbl, "SLIDE (ms)", flDim, juce::Justification::centred, 9.0f);

    cutGroupSpinner = std::make_unique<LcdSpinner>(0, 64, model.misc.cutGroup, "--");
    cutBySpinner = std::make_unique<LcdSpinner>(0, 64, model.misc.cutByGroup, "--");
    maxPolySpinner = std::make_unique<LcdSpinner>(0, 64, model.misc.maxPolyphony, "--");
    rootNoteSpinner = std::make_unique<LcdSpinner>(0, 127, model.misc.rootNote);
    rootNoteSpinner->defaultVal = 60;
    rootNoteSpinner->setFormatter([](int v) { return midiNoteLabel(v); });

    cutGroupSpinner->onChange = [this](int val, bool commit) { model.misc.cutGroup = val; emitEdit(commit); };
    cutBySpinner->onChange = [this](int val, bool commit) { model.misc.cutByGroup = val; emitEdit(commit); };
    maxPolySpinner->onChange = [this](int val, bool commit) { model.misc.maxPolyphony = val; emitEdit(commit); };
    rootNoteSpinner->onChange = [this](int val, bool commit) { model.misc.rootNote = val; emitEdit(commit); };

    portamentoLed = std::make_unique<LedToggle>("Portamento / Mono", flOrange);
    portamentoLed->onClick = [this] { model.misc.portamento = portamentoLed->getToggleState(); emitEdit(true); };
    configureKnob(slideKnob, 0.0, 500.0, 1.0, 0.0, "Portamento Slide Time (ms)", [this] { model.misc.slideTimeMs = static_cast<float>(slideKnob.getValue()); emitEdit(!dragging); });

    for (auto* c : std::initializer_list<juce::Component*> {
             &miscChokeTitle, &cutLblMisc, &cutByLblMisc, &polyLblMisc, &rootTitle, &slideLbl,
             cutGroupSpinner.get(), cutBySpinner.get(), maxPolySpinner.get(), rootNoteSpinner.get(),
             portamentoLed.get(), &slideKnob })
        miscPage.addAndMakeVisible(*c);

    refreshUiFromModel();
    setSize(660, 465);
}

ChannelSamplerEditor::~ChannelSamplerEditor()
{
    if (tsTimeKnob.getProperties().contains("rightClickHook"))
    {
        auto* listener = reinterpret_cast<juce::MouseListener*>(
            static_cast<juce::int64>(tsTimeKnob.getProperties()["rightClickHook"]));
        tsTimeKnob.removeMouseListener(listener);
        delete listener;
    }
    for (auto& [slider, hook] : sliderHooks)
        if (slider != nullptr)
            slider->removeMouseListener(hook.get());
    sliderHooks.clear();
    for (auto* s : { &panKnob, &volKnob, &pitchKnob, &startOffsetKnob, &loopStartKnob, &loopEndKnob,
                     &tsPitchKnob, &tsMulKnob, &tsTimeKnob, &formantKnob,
                     &smpStartKnob, &smpLengthKnob, &fadeInKnob, &fadeOutKnob, &crossfadeKnob, &trimKnob,
                     &boostKnob, &eqKnob, &rmMixKnob, &rmFreqKnob, &cutKnob, &resKnob, &reverbKnob, &delayKnob, &pogoKnob,
                     &envDelKnob, &envAttKnob, &envHoldKnob, &envDecKnob, &envSusKnob, &envRelKnob, &envAmtKnob,
                     &lfoSpdKnob, &lfoAmtKnob, &lfoAttKnob, &filterCutKnob, &filterResKnob, &slideKnob })
        s->setLookAndFeel(nullptr);
}

void ChannelSamplerEditor::configureKnob(juce::Slider& slider, double min, double max, double step, double resetVal,
                                         const juce::String& tooltip, std::function<void()> onChange, juce::Colour ringColour)
{
    slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    slider.setRange(min, max, step);
    slider.setDoubleClickReturnValue(true, resetVal);
    slider.setTooltip(tooltip);
    slider.setLookAndFeel(knobLook.get());
    if (ringColour.getAlpha() > 0)
        slider.getProperties().set(ringColourProp, ringColour.toString());

    // Middle-click reset & Ctrl+Drag fine mode
    struct MiddleAndCtrlHook final : juce::MouseListener
    {
        double resetValue;
        explicit MiddleAndCtrlHook(double r) : resetValue(r) {}
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (auto* s = dynamic_cast<juce::Slider*>(e.eventComponent))
            {
                if (e.mods.isMiddleButtonDown())
                {
                    s->setValue(resetValue, juce::sendNotificationSync);
                    return;
                }
                s->setMouseDragSensitivity(e.mods.isCtrlDown() ? 900 : 140);
            }
        }
    };
    auto hook = std::make_unique<MiddleAndCtrlHook>(resetVal);
    slider.addMouseListener(hook.get(), false);
    sliderHooks.emplace_back(&slider, std::move(hook));
    slider.onDragStart = [this] { dragging = true; };
    slider.onDragEnd = [this]
    {
        dragging = false;
        emitEdit(true);
    };
    slider.onValueChange = [this, onChange = std::move(onChange)]
    {
        if (syncing)
            return;
        onChange();
    };
}

void ChannelSamplerEditor::emitEdit(bool commit)
{
    if (onEdit)
        onEdit(mix, destination, model, commit);
}

void ChannelSamplerEditor::finishGesture()
{
    if (dragging)
    {
        dragging = false;
        emitEdit(true);
    }
}

void ChannelSamplerEditor::setTab(Tab tab)
{
    activeTab = tab;
    smpPage.setVisible(activeTab == Tab::smp);
    insPage.setVisible(activeTab == Tab::ins);
    miscPage.setVisible(activeTab == Tab::misc);
    for (int i = 0; i < 3; ++i)
        tabButtons[static_cast<std::size_t>(i)].setColour(juce::TextButton::textColourOffId,
            i == static_cast<int>(activeTab) ? flGreen : flDim);
    repaint();
}

void ChannelSamplerEditor::setPrecomputedPage(PrecomputedPage page)
{
    activePrePage = page;
    preToolsGroup.setVisible(activePrePage == PrecomputedPage::tools);
    preValveGroup.setVisible(activePrePage == PrecomputedPage::valve);
    wrenchTabBtn.setColour(juce::TextButton::textColourOffId, activePrePage == PrecomputedPage::tools ? flOrange : flDim);
    valveTabBtn.setColour(juce::TextButton::textColourOffId, activePrePage == PrecomputedPage::valve ? flOrange : flDim);
    repaint();
}

float ChannelSamplerEditor::waveformOffsetForX(int x) const noexcept
{
    return waveformView ? waveformView->offsetForX(x) : 0.0f;
}

void ChannelSamplerEditor::syncFromChannel(const juce::String& name, const juce::File& file,
                                           std::shared_ptr<const Sample> raw, std::shared_ptr<const Sample> cached,
                                           const MixSettings& chMix, int dest, int busCount,
                                           double projectBpm, const SamplerSettings& settings)
{
    channelName = name;
    sampleFile = file;
    rawSample = std::move(raw);
    cachedSample = std::move(cached);
    mix = chMix;
    destination = dest;
    totalBuses = std::max(1, busCount);
    bpm = projectBpm;
    model = settings;
    refreshUiFromModel();
}

void ChannelSamplerEditor::updateBusCount(int busCount)
{
    totalBuses = std::max(1, busCount);
    if (trackSpinner)
        trackSpinner->setRange(0, std::max(0, totalBuses - 1));
}

void ChannelSamplerEditor::refreshUiFromModel()
{
    syncing = true;

    onLed->setToggleState(!mix.muted);
    panKnob.setValue(mix.pan, juce::dontSendNotification);
    volKnob.setValue(mix.gain, juce::dontSendNotification);
    pitchKnob.setValue(model.pitchKnob, juce::dontSendNotification);
    rangeSpinner->setValue(model.pitchRangeSemitones, juce::dontSendNotification);
    trackSpinner->setRange(0, std::max(0, totalBuses - 1));
    trackSpinner->setValue(destination, juce::dontSendNotification);

    fileNameLbl.setText(sampleFile != juce::File() ? sampleFile.getFileName() : "No sample loaded", juce::dontSendNotification);
    locateBtn.setEnabled(sampleFile != juce::File());
    unloadBtn.setEnabled(rawSample != nullptr);

    keepOnDiskLed->setToggleState(model.keepOnDisk);
    loadRegionsLed->setToggleState(model.loadRegions);
    resampleLed->setToggleState(model.autoResample);
    loadSlicesLed->setToggleState(model.loadSliceMarkers);
    declickBox.setSelectedId(static_cast<int>(model.declickMode) + 1, juce::dontSendNotification);

    startOffsetKnob.setValue(model.startOffset, juce::dontSendNotification);
    loopStartKnob.setValue(model.loopStart, juce::dontSendNotification);
    loopEndKnob.setValue(model.loopEnd, juce::dontSendNotification);
    useLoopLed->setToggleState(model.useLoopPoints);
    pingPongLed->setToggleState(model.pingPongLoop);

    tsPitchKnob.setValue(model.stretchPitchCents, juce::dontSendNotification);
    tsMulKnob.setValue(model.stretchMul, juce::dontSendNotification);
    tsTimeKnob.setValue(model.stretchTimeBeats, juce::dontSendNotification);
    formantKnob.setValue(model.formantShift, juce::dontSendNotification);
    const bool showFormant = model.stretchMode == StretchMode::stretchPro;
    formantKnob.setVisible(showFormant);
    formantLbl.setVisible(showFormant);
    stretchModeBox.setSelectedId(static_cast<int>(model.stretchMode) + 1, juce::dontSendNotification);

    const bool preEnabled = !model.keepOnDisk;
    preToolsGroup.setEnabled(preEnabled);
    preValveGroup.setEnabled(preEnabled);
    preToolsGroup.setAlpha(preEnabled ? 1.0f : 0.42f);
    preValveGroup.setAlpha(preEnabled ? 1.0f : 0.42f);

    dcOffsetLed->setToggleState(model.tools.removeDcOffset);
    revPolarityLed->setToggleState(model.tools.reversePolarity);
    normalizeLed->setToggleState(model.tools.normalize);
    fadeStereoLed->setToggleState(model.tools.fadeStereo);
    reverseLed->setToggleState(model.tools.reverse);
    swapStereoLed->setToggleState(model.tools.swapStereo);

    smpStartKnob.setValue(model.tools.smpStart, juce::dontSendNotification);
    smpLengthKnob.setValue(model.tools.smpLength, juce::dontSendNotification);
    fadeInKnob.setValue(model.tools.fadeIn, juce::dontSendNotification);
    fadeOutKnob.setValue(model.tools.fadeOut, juce::dontSendNotification);
    crossfadeKnob.setValue(model.tools.crossfade, juce::dontSendNotification);
    trimKnob.setValue(model.tools.trimThreshold, juce::dontSendNotification);

    boostKnob.setValue(model.valve.boost, juce::dontSendNotification);
    clipLed->setToggleState(model.valve.clip);
    eqKnob.setValue(model.valve.eqTilt, juce::dontSendNotification);
    rmMixKnob.setValue(model.valve.rmMix, juce::dontSendNotification);
    rmFreqKnob.setValue(model.valve.rmFreq, juce::dontSendNotification);
    cutKnob.setValue(model.valve.cut, juce::dontSendNotification);
    resKnob.setValue(model.valve.res, juce::dontSendNotification);
    reverbKnob.setValue(model.valve.reverbMix, juce::dontSendNotification);
    reverbHallLed->setToggleState(model.valve.reverbHall);
    delayKnob.setValue(model.valve.stereoDelay, juce::dontSendNotification);
    pogoKnob.setValue(model.valve.pogo, juce::dontSendNotification);

    if (waveformView)
        waveformView->setSampleData((model.keepOnDisk || !cachedSample) ? rawSample : cachedSample, model, mix, bpm);

    // INS tab
    for (int i = 0; i < 5; ++i)
        insTargetBtns[static_cast<std::size_t>(i)].setColour(juce::TextButton::textColourOffId,
            i == insTarget ? flGreen : flDim);
    const SamplerArticulator& art = (insTarget == 0 ? model.instrument.pan
                                     : insTarget == 1 ? model.instrument.volume
                                     : insTarget == 2 ? model.instrument.modX
                                     : insTarget == 3 ? model.instrument.modY
                                     : model.instrument.pitch);
    envEnableLed->setToggleState(art.env.enabled);
    envDelKnob.setValue(art.env.delayMs, juce::dontSendNotification);
    envAttKnob.setValue(art.env.attackMs, juce::dontSendNotification);
    envHoldKnob.setValue(art.env.holdMs, juce::dontSendNotification);
    envDecKnob.setValue(art.env.decayMs, juce::dontSendNotification);
    envSusKnob.setValue(art.env.sustain, juce::dontSendNotification);
    envRelKnob.setValue(art.env.releaseMs, juce::dontSendNotification);
    envAmtKnob.setValue(art.env.amount, juce::dontSendNotification);
    envPlot->setEnvelope(art.env);

    lfoEnableLed->setToggleState(art.lfo.enabled);
    lfoTempoLed->setToggleState(art.lfo.tempoSync);
    lfoSpdKnob.setValue(art.lfo.speedHz, juce::dontSendNotification);
    lfoAmtKnob.setValue(art.lfo.amount, juce::dontSendNotification);
    lfoAttKnob.setValue(art.lfo.attackMs, juce::dontSendNotification);

    filterEnableLed->setToggleState(model.instrument.filterEnabled);
    filterTypeBox.setSelectedId(static_cast<int>(model.instrument.filterType) + 1, juce::dontSendNotification);
    filterCutKnob.setValue(model.instrument.filterCutoff, juce::dontSendNotification);
    filterResKnob.setValue(model.instrument.filterResonance, juce::dontSendNotification);

    // MISC tab
    cutGroupSpinner->setValue(model.misc.cutGroup, juce::dontSendNotification);
    cutBySpinner->setValue(model.misc.cutByGroup, juce::dontSendNotification);
    maxPolySpinner->setValue(model.misc.maxPolyphony, juce::dontSendNotification);
    portamentoLed->setToggleState(model.misc.portamento);
    slideKnob.setValue(model.misc.slideTimeMs, juce::dontSendNotification);
    rootNoteSpinner->setValue(model.misc.rootNote, juce::dontSendNotification);

    setTab(activeTab);
    setPrecomputedPage(activePrePage);
    syncing = false;
}

void ChannelSamplerEditor::showTimeMenu(juce::Component& anchor)
{
    juce::PopupMenu menu;
    menu.addItem(1, "Reset (None)");
    menu.addItem(2, "Autodetect", rawSample != nullptr);
    menu.addSeparator();
    menu.addItem(3, "1 beat");
    menu.addItem(4, "2 beats");
    menu.addItem(5, "1 bar (4 beats)");
    menu.addItem(6, "2 bars (8 beats)");
    menu.addItem(7, "4 bars (16 beats)");

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe = juce::Component::SafePointer<ChannelSamplerEditor>(this)](int choice)
        {
            if (!safe || choice == 0)
                return;
            switch (choice)
            {
                case 1: safe->model.stretchTimeBeats = 0.0; break;
                case 2:
                    if (safe->rawSample && safe->rawSample->sampleRate > 0.0)
                    {
                        const double sec = static_cast<double>(safe->rawSample->audio.getNumSamples()) / safe->rawSample->sampleRate;
                        const double beats = std::round(sec * safe->bpm / 60.0);
                        safe->model.stretchTimeBeats = std::max(0.25, beats);
                    }
                    break;
                case 3: safe->model.stretchTimeBeats = 1.0; break;
                case 4: safe->model.stretchTimeBeats = 2.0; break;
                case 5: safe->model.stretchTimeBeats = 4.0; break;
                case 6: safe->model.stretchTimeBeats = 8.0; break;
                case 7: safe->model.stretchTimeBeats = 16.0; break;
                default: break;
            }
            safe->refreshUiFromModel();
            safe->emitEdit(true);
        });
}

void ChannelSamplerEditor::paint(juce::Graphics& g)
{
    g.fillAll(flChassis);

    // Header bar
    const auto header = getLocalBounds().removeFromTop(54);
    g.setColour(flHeader);
    g.fillRect(header);
    g.setColour(flBorder);
    g.drawHorizontalLine(header.getBottom() - 1, 0.0f, static_cast<float>(getWidth()));

    if (activeTab != Tab::smp)
        return;

    // Draw FL Panel Boxes matching SMP layout
    const auto body = getLocalBounds().withTrimmedTop(54).reduced(6);
    const auto work = body.withTrimmedBottom(150);
    const int halfW = (work.getWidth() - 6) / 2;
    const auto leftCol = work.withWidth(halfW);
    const auto rightCol = work.withTrimmedLeft(halfW + 6);

    const auto drawBox = [&](juce::Rectangle<int> r)
    {
        g.setColour(flPanel);
        g.fillRoundedRectangle(r.toFloat(), 4.0f);
        g.setColour(flBorder);
        g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 4.0f, 1.0f);
    };

    auto l = leftCol;
    drawBox(l.removeFromTop(34));
    l.removeFromTop(6);
    drawBox(l.removeFromTop(108));
    l.removeFromTop(6);
    drawBox(l);

    auto r = rightCol;
    drawBox(r.removeFromTop(88));
    r.removeFromTop(6);
    drawBox(r);
}

void ChannelSamplerEditor::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop(54);

    // 3 mode tabs
    for (int i = 0; i < 3; ++i)
        tabButtons[static_cast<std::size_t>(i)].setBounds(header.removeFromLeft(50).reduced(2));

    // Right master controls
    auto master = header.removeFromRight(290).reduced(4, 3);
    onLed->setBounds(master.removeFromLeft(30));
    const auto placeHeaderKnob = [&](juce::Slider& k, juce::Label& l, int w)
    {
        auto slot = master.removeFromLeft(w);
        l.setBounds(slot.removeFromBottom(12));
        k.setBounds(slot);
    };
    placeHeaderKnob(panKnob, panLbl, 42);
    placeHeaderKnob(volKnob, volLbl, 42);
    placeHeaderKnob(pitchKnob, pitchLbl, 42);

    auto rangeCol = master.removeFromLeft(44);
    rangeLbl.setBounds(rangeCol.removeFromBottom(12));
    rangeSpinner->setBounds(rangeCol.reduced(2, 4));
    master.removeFromLeft(6);
    auto trackCol = master.removeFromLeft(48);
    trackLbl.setBounds(trackCol.removeFromBottom(12));
    trackSpinner->setBounds(trackCol.reduced(2, 4));

    const auto pageBounds = area.reduced(6);
    smpPage.setBounds(pageBounds);
    insPage.setBounds(pageBounds);
    miscPage.setBounds(pageBounds);

    // =========================================================================
    // SMP Page Layout
    // =========================================================================
    auto smp = smpPage.getLocalBounds();
    waveformView->setBounds(smp.removeFromBottom(144));
    smp.removeFromBottom(6);

    const int halfW = (smp.getWidth() - 6) / 2;
    auto leftCol = smp.removeFromLeft(halfW);
    smp.removeFromLeft(6);
    auto rightCol = smp;

    // File box (34px)
    auto fileBox = leftCol.removeFromTop(34).reduced(8, 5);
    unloadBtn.setBounds(fileBox.removeFromRight(24));
    fileBox.removeFromRight(2);
    locateBtn.setBounds(fileBox.removeFromRight(36));
    fileBox.removeFromRight(2);
    browseBtn.setBounds(fileBox.removeFromRight(26));
    fileTitle.setBounds(fileBox.removeFromLeft(28));
    fileNameLbl.setBounds(fileBox);
    leftCol.removeFromTop(6);

    // Content box (108px)
    auto contentBox = leftCol.removeFromTop(108).reduced(8, 6);
    contentTitle.setBounds(contentBox.removeFromTop(18));
    contentBox.removeFromTop(4);
    auto cRow1 = contentBox.removeFromTop(20);
    keepOnDiskLed->setBounds(cRow1.removeFromLeft(cRow1.getWidth() / 2));
    loadRegionsLed->setBounds(cRow1);
    auto cRow2 = contentBox.removeFromTop(20);
    resampleLed->setBounds(cRow2.removeFromLeft(cRow2.getWidth() / 2));
    loadSlicesLed->setBounds(cRow2);
    contentBox.removeFromTop(6);
    auto cRow3 = contentBox.removeFromTop(22);
    declickLbl.setBounds(cRow3.removeFromLeft(102));
    declickBox.setBounds(cRow3);
    leftCol.removeFromTop(6);

    // Playback box
    auto playBox = leftCol.reduced(8, 6);
    playbackTitle.setBounds(playBox.removeFromTop(18));
    playBox.removeFromTop(4);
    auto playSwitches = playBox.removeFromRight(120);
    useLoopLed->setBounds(playSwitches.removeFromTop(24));
    pingPongLed->setBounds(playSwitches.removeFromTop(24));
    const auto placeKnob = [](juce::Rectangle<int> slot, juce::Slider& k, juce::Label& l)
    {
        l.setBounds(slot.removeFromBottom(12));
        k.setBounds(slot.reduced(2));
    };
    const int pkW = std::min(60, playBox.getWidth() / 3);
    placeKnob(playBox.removeFromLeft(pkW), startOffsetKnob, startOffsetLbl);
    placeKnob(playBox.removeFromLeft(pkW), loopStartKnob, loopStartLbl);
    placeKnob(playBox.removeFromLeft(pkW), loopEndKnob, loopEndLbl);

    // Time Stretching box (88px)
    auto tsBox = rightCol.removeFromTop(88).reduced(8, 6);
    stretchTitle.setBounds(tsBox.removeFromTop(18));
    tsBox.removeFromTop(4);
    auto tsModeArea = tsBox.removeFromRight(130);
    auto tsModeRow = tsModeArea.removeFromTop(24);
    stretchModeLbl.setBounds(tsModeRow.removeFromLeft(36));
    stretchModeBox.setBounds(tsModeRow);
    const int tkW = std::min(46, tsBox.getWidth() / 4);
    placeKnob(tsBox.removeFromLeft(tkW), tsPitchKnob, tsPitchLbl);
    placeKnob(tsBox.removeFromLeft(tkW), tsMulKnob, tsMulLbl);
    placeKnob(tsBox.removeFromLeft(tkW), tsTimeKnob, tsTimeLbl);
    placeKnob(tsBox.removeFromLeft(tkW), formantKnob, formantLbl);
    rightCol.removeFromTop(6);

    // Precomputed Effects box
    auto preBox = rightCol.reduced(8, 6);
    auto preHeader = preBox.removeFromTop(20);
    wrenchTabBtn.setBounds(preHeader.removeFromLeft(46));
    preHeader.removeFromLeft(3);
    valveTabBtn.setBounds(preHeader.removeFromLeft(46));
    preHeader.removeFromLeft(6);
    preTitle.setBounds(preHeader);
    preBox.removeFromTop(4);
    preToolsGroup.setBounds(preBox);
    preValveGroup.setBounds(preBox);

    auto pt = preToolsGroup.getLocalBounds();
    auto ptR1 = pt.removeFromTop(19);
    dcOffsetLed->setBounds(ptR1.removeFromLeft(ptR1.getWidth() / 2));
    revPolarityLed->setBounds(ptR1);
    auto ptR2 = pt.removeFromTop(19);
    normalizeLed->setBounds(ptR2.removeFromLeft(ptR2.getWidth() / 2));
    fadeStereoLed->setBounds(ptR2);
    auto ptR3 = pt.removeFromTop(19);
    reverseLed->setBounds(ptR3.removeFromLeft(ptR3.getWidth() / 2));
    swapStereoLed->setBounds(ptR3);
    pt.removeFromTop(4);
    const int fkW = std::max(38, pt.getWidth() / 6);
    placeKnob(pt.removeFromLeft(fkW), smpStartKnob, smpStartLbl);
    placeKnob(pt.removeFromLeft(fkW), smpLengthKnob, smpLengthLbl);
    placeKnob(pt.removeFromLeft(fkW), fadeInKnob, fadeInLbl);
    placeKnob(pt.removeFromLeft(fkW), fadeOutKnob, fadeOutLbl);
    placeKnob(pt.removeFromLeft(fkW), crossfadeKnob, crossfadeLbl);
    placeKnob(pt.removeFromLeft(fkW), trimKnob, trimLbl);

    auto pv = preValveGroup.getLocalBounds();
    auto pvTop = pv.removeFromTop(54);
    const int vkW = std::max(46, pvTop.getWidth() / 6);
    placeKnob(pvTop.removeFromLeft(vkW), boostKnob, boostLbl);
    placeKnob(pvTop.removeFromLeft(vkW), eqKnob, eqLbl);
    placeKnob(pvTop.removeFromLeft(vkW), rmMixKnob, rmMixLbl);
    placeKnob(pvTop.removeFromLeft(vkW), rmFreqKnob, rmFreqLbl);
    placeKnob(pvTop.removeFromLeft(vkW), cutKnob, cutLbl);
    placeKnob(pvTop.removeFromLeft(vkW), resKnob, resLbl);
    pv.removeFromTop(4);
    auto pvBot = pv.removeFromTop(54);
    placeKnob(pvBot.removeFromLeft(vkW), reverbKnob, reverbLbl);
    placeKnob(pvBot.removeFromLeft(vkW), delayKnob, delayLbl);
    placeKnob(pvBot.removeFromLeft(vkW), pogoKnob, pogoLbl);
    clipLed->setBounds(pvBot.removeFromLeft(70).withHeight(22));
    reverbHallLed->setBounds(pvBot.removeFromLeft(70).withHeight(22));

    // =========================================================================
    // INS Page Layout
    // =========================================================================
    auto ins = insPage.getLocalBounds().reduced(6);
    auto targetRow = ins.removeFromTop(26);
    for (int i = 0; i < 5; ++i)
    {
        insTargetBtns[static_cast<std::size_t>(i)].setBounds(targetRow.removeFromLeft(74));
        targetRow.removeFromLeft(4);
    }
    ins.removeFromTop(6);
    envPlot->setBounds(ins.removeFromTop(104));
    ins.removeFromTop(8);
    auto envHeader = ins.removeFromTop(22);
    envEnableLed->setBounds(envHeader.removeFromLeft(110));
    auto envRow = ins.removeFromTop(56);
    const int ekW = std::min(68, envRow.getWidth() / 7);
    placeKnob(envRow.removeFromLeft(ekW), envDelKnob, envDelLbl);
    placeKnob(envRow.removeFromLeft(ekW), envAttKnob, envAttLbl);
    placeKnob(envRow.removeFromLeft(ekW), envHoldKnob, envHoldLbl);
    placeKnob(envRow.removeFromLeft(ekW), envDecKnob, envDecLbl);
    placeKnob(envRow.removeFromLeft(ekW), envSusKnob, envSusLbl);
    placeKnob(envRow.removeFromLeft(ekW), envRelKnob, envRelLbl);
    placeKnob(envRow.removeFromLeft(ekW), envAmtKnob, envAmtLbl);
    ins.removeFromTop(10);

    auto bottomIns = ins;
    auto lfoArea = bottomIns.removeFromLeft(bottomIns.getWidth() / 2).reduced(4);
    auto lfoHdr = lfoArea.removeFromTop(22);
    lfoEnableLed->setBounds(lfoHdr.removeFromLeft(70));
    lfoTempoLed->setBounds(lfoHdr.removeFromLeft(110));
    auto lfoKnobs = lfoArea.removeFromTop(58);
    placeKnob(lfoKnobs.removeFromLeft(66), lfoSpdKnob, lfoSpdLbl);
    placeKnob(lfoKnobs.removeFromLeft(66), lfoAmtKnob, lfoAmtLbl);
    placeKnob(lfoKnobs.removeFromLeft(66), lfoAttKnob, lfoAttLbl);

    auto fltArea = bottomIns.reduced(4);
    auto fltHdr = fltArea.removeFromTop(22);
    filterEnableLed->setBounds(fltHdr.removeFromLeft(115));
    filterTypeBox.setBounds(fltHdr.removeFromLeft(110));
    auto fltKnobs = fltArea.removeFromTop(58);
    placeKnob(fltKnobs.removeFromLeft(84), filterCutKnob, filterCutLbl);
    placeKnob(fltKnobs.removeFromLeft(84), filterResKnob, filterResLbl);

    // =========================================================================
    // MISC Page Layout
    // =========================================================================
    auto misc = miscPage.getLocalBounds().reduced(14);
    miscChokeTitle.setBounds(misc.removeFromTop(24));
    misc.removeFromTop(6);
    auto spinRow = misc.removeFromTop(54);
    const auto placeSpinner = [&](juce::Rectangle<int> slot, LcdSpinner& sp, juce::Label& lbl)
    {
        lbl.setBounds(slot.removeFromBottom(14));
        sp.setBounds(slot.reduced(8, 6));
    };
    placeSpinner(spinRow.removeFromLeft(88), *cutGroupSpinner, cutLblMisc);
    spinRow.removeFromLeft(14);
    placeSpinner(spinRow.removeFromLeft(88), *cutBySpinner, cutByLblMisc);
    spinRow.removeFromLeft(14);
    placeSpinner(spinRow.removeFromLeft(88), *maxPolySpinner, polyLblMisc);
    misc.removeFromTop(18);
    rootTitle.setBounds(misc.removeFromTop(24));
    misc.removeFromTop(6);
    auto rootRow = misc.removeFromTop(58);
    auto rnBox = rootRow.removeFromLeft(88);
    rootNoteSpinner->setBounds(rnBox.reduced(8, 12));
    rootRow.removeFromLeft(18);
    portamentoLed->setBounds(rootRow.removeFromLeft(140).withHeight(24));
    placeKnob(rootRow.removeFromLeft(72), slideKnob, slideLbl);
}

bool ChannelSamplerEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        const juce::File file(f);
        if (file.hasFileExtension("wav;flac;mp3;ogg;aif;aiff"))
            return true;
    }
    return false;
}

void ChannelSamplerEditor::filesDropped(const juce::StringArray& files, int, int)
{
    for (const auto& f : files)
    {
        const juce::File file(f);
        if (file.existsAsFile() && file.hasFileExtension("wav;flac;mp3;ogg;aif;aiff"))
        {
            if (onLoadFile)
                onLoadFile(file);
            return;
        }
    }
}

// =============================================================================
// ChannelSamplerWindow
// =============================================================================
ChannelSamplerWindow::ChannelSamplerWindow(const juce::String& title, std::unique_ptr<ChannelSamplerEditor> content)
    : DocumentWindow(title, flChassis, DocumentWindow::closeButton | DocumentWindow::minimiseButton)
{
    setUsingNativeTitleBar(true);
    setResizable(true, false);
    setResizeLimits(620, 440, 1100, 820);
    setContentOwned(content.release(), true);
    centreWithSize(getWidth(), getHeight());
}

ChannelSamplerWindow::~ChannelSamplerWindow()
{
    clearContentComponent();
}

ChannelSamplerEditor& ChannelSamplerWindow::editor()
{
    return *static_cast<ChannelSamplerEditor*>(getContentComponent());
}

void ChannelSamplerWindow::updateTitle(const juce::String& name, int destination)
{
    const juce::String busLabel = destination <= 0 ? "Master" : "Insert " + juce::String(destination);
    setName(name + " (" + busLabel + ")");
}

void ChannelSamplerWindow::closeButtonPressed()
{
    editor().finishGesture();
    setVisible(false);
}

bool ChannelSamplerWindow::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        closeButtonPressed();
        return true;
    }
    const auto shortcut = onShortcut;
    const auto safe = SafePointer(this);
    if (shortcut && shortcut(key))
        return true;
    return safe && DocumentWindow::keyPressed(key);
}
} // namespace musika::ui
