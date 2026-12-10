#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Sequencer.h"

namespace musika::ui
{
class MixerComponent : public juce::Component,
                       public juce::DragAndDropTarget
{
public:
    MixerComponent(engine::Project& state, engine::Sequencer& source);
    ~MixerComponent() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();
    void refreshEffects();
    void refreshMeters();
    void revealLastInsert();
    void invalidateMenus(bool newProject);
    void clearSolo();
    int selectedBus() const noexcept { return selected; }
    bool isEditing() const { return dragging != nullptr; }
    engine::SoloTracks soloTracks() const { return solo; }
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;
    std::function<void(bool commit)> onEdit;
    std::function<void()> onSoloChange;
    std::function<void(int bus, int slot, juce::Component&)> onEffects;
    std::function<void(int bus, const juce::String& payload)> onDropEffect;
    std::function<void(const juce::String&)> onStatus;

private:
    struct Strip;
    struct Inspector;
    void select(int index);
    void bindSlider(juce::Slider&, std::function<bool(float)>);
    void showRoutes(int source, int destination, juce::Component& anchor);
    void changeRoute(int source, int destination, engine::RouteEdit, float gain = 1.0f);
    void editSend(int source, int destination);
    void toggleSolo(int index);
    engine::Project& project;
    engine::Sequencer& sequencer;
    juce::Component stripContents;
    juce::Viewport stripView;
    std::unique_ptr<Inspector> inspector;
    std::vector<std::unique_ptr<Strip>> tracks;
    engine::SoloTracks solo;
    juce::Slider* dragging {};
    bool dragChanged {}, narrowInspector {};
    int selected {};
    unsigned menuEpoch {};
};
}
