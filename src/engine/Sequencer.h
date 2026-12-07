#pragma once

#include "Project.h"
#include <atomic>

namespace musika::engine
{
struct PlaybackEvent
{
    double beat {};
    std::size_t channel {};
    int pitch { 60 };
    float velocity { 1.0f };
    double duration {};
};

struct PlaybackChannel
{
    std::shared_ptr<const Sample> sample;
    MixSettings mix;
    int destination {};
};

struct PlaybackSnapshot
{
    PlaybackSnapshot(const Project& project, int activePatternId);

    double bpm;
    double songEnd {};
    std::vector<PlaybackEvent> patternEvents;
    std::vector<PlaybackEvent> songEvents;
    std::vector<PlaybackChannel> channels;
    std::array<MixSettings, busCount> buses;
};

class Sequencer
{
public:
    ~Sequencer();
    void publish(const Project& project, int activePatternId);
    void collectRetired();
    void togglePlay() noexcept;
    void stop() noexcept;
    void setSongMode(bool song) noexcept;
    void render(float* const* output, int channels, int frames, double sampleRate) noexcept;

    bool isPlaying() const noexcept { return (command.load() & playingBit) != 0; }
    bool isSongMode() const noexcept { return (command.load() & songBit) != 0; }
    double position() const noexcept { return displayBeat.load(); }
    float meter(int bus) const noexcept { return meters[static_cast<std::size_t>(bus)].load(); }

private:
    struct Voice
    {
        const Sample* sample {};
        std::size_t channel {};
        double position {};
        double increment {};
        double remainingBeats {};
        float velocity {};
    };

    static constexpr unsigned playingBit = 1;
    static constexpr unsigned songBit = 2;
    static constexpr unsigned resetIncrement = 4;

    std::atomic<PlaybackSnapshot*> pending {};
    std::atomic<PlaybackSnapshot*> retired {};
    PlaybackSnapshot* current {};
    std::atomic<unsigned> command {};
    unsigned lastCommand {};
    std::atomic<double> displayBeat {};
    std::array<std::atomic<float>, busCount> meters {};
    std::array<Voice, 128> voices {};
    std::size_t nextVoice {};
    double beat {};
    double previousFrameBeat { -1.0 };
};
}
