#include "MainWindow.h"
#include "../engine/StreamSource.h"
#include "../storage/WavExport.h"

namespace musika::ui
{
using namespace engine;

void MainContentComponent::importSample(const juce::File& file)
{
    if (project.channels.size() >= maxChannels)
    {
        setStatus("This project already has 128 channels.");
        return;
    }

    runMediaWork([safe = SafePointer(this), file, epoch = projectEpoch](std::stop_token) -> Action
    {
        auto sample = storage::ProjectSerializer::decodeSample(file);
        return [safe, file, sample = std::move(sample), epoch]
        {
            if (!safe || safe->projectEpoch != epoch || safe->project.channels.size() >= maxChannels)
                return;
            if (!sample)
            {
                safe->setStatus("Could not import " + file.getFileName() + ". Check the format and sample length.");
                return;
            }
            const auto name = file.getFileNameWithoutExtension();
            const int index = safe->project.addChannel(name, file, sample);
            safe->workingPattern.addChannel(name);
            safe->channelPicker.addItem(name, index + 1);
            safe->selectChannel(index);
            safe->publishEdit();
            safe->showEditor(Pane::rack);
            safe->rackView.setViewPosition(0, std::max(0, safe->rack.getHeight() - safe->rackView.getHeight()));
            safe->setStatus("Added " + file.getFileName());
        };
    });
}

void MainContentComponent::importAudio(const juce::File& file, int lane, Tick start)
{
    const auto place = [safe = SafePointer(this), lane, start, file, epoch = projectEpoch](std::shared_ptr<StreamSource> stream)
    {
        if (!safe || safe->projectEpoch != epoch || !juce::isPositiveAndBelow(lane, safe->project.lanes.size()))
            return;
        if (!stream)
        {
            safe->setStatus("Could not open " + file.getFileName() + " as mono or stereo audio.");
            return;
        }

        auto& assets = safe->project.assets;
        const auto found = std::find_if(assets.begin(), assets.end(), [&file](const auto& asset) { return asset.file == file; });
        const auto frames = found == assets.end() ? stream->length() : found->frames;
        const auto rate = found == assets.end() ? stream->sampleRate() : found->sampleRate;
        if (safe->project.clips.size() >= maxClips || static_cast<double>(frames) / rate
            * safe->project.bpm / 60.0 + toBeats(start) > toBeats(timelineLimit))
        {
            safe->setStatus("This clip would exceed the Playlist limits.");
            return;
        }

        int assetId;
        if (found != assets.end())
        {
            assetId = found->id;
            if (found->stream == nullptr || found->stream->failed())
            {
                if (stream->sampleRate() != rate || stream->length() < frames)
                {
                    safe->setStatus("Existing clips reference a different version of that file. Relink them first.");
                    return;
                }
                found->stream = std::move(stream);
            }
        }
        else
        {
            if (assets.size() >= maxAudioAssets)
            {
                safe->setStatus("This project already has 256 Playlist audio sources.");
                return;
            }
            assetId = nextId(assets);
            assets.push_back({ assetId, file, rate, frames, std::move(stream) });
        }

        auto& clips = safe->project.clips;
        clips.push_back({ nextId(clips), lane, start, 0, assetId, 0, frames });
        safe->playlist.fit(safe->playlistView.getMaximumVisibleWidth(), safe->playlistView.getMaximumVisibleHeight());
        safe->publishEdit();
        safe->setStatus("Added " + file.getFileName() + " to the Playlist.");
    };

    const auto found = std::find_if(project.assets.begin(), project.assets.end(), [&file](const auto& asset) { return asset.file == file; });
    if (found != project.assets.end() && found->stream && !found->stream->failed())
        place(found->stream);
    else
        runMediaWork([place, file](std::stop_token) -> Action
        {
            auto stream = StreamSource::open(file);
            return [place, stream = std::move(stream)] { place(stream); };
        });
}

void MainContentComponent::relinkSample()
{
    if (selectedChannel < 0 || chooser != nullptr || mediaBusy)
        return;
    const auto& channel = project.channels[static_cast<std::size_t>(selectedChannel)];
    const auto folder = channel.file.getParentDirectory();
    chooser = std::make_unique<juce::FileChooser>("Locate the sample", folder.isDirectory() ? folder : projectFolder());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = SafePointer(this), id = channel.id, epoch = projectEpoch](const juce::FileChooser& dialog)
        {
            if (!safe)
                return;
            const auto file = dialog.getResult();
            safe->chooser.reset();
            if (file == juce::File())
                return;

            safe->runMediaWork([safe, id, epoch, file](std::stop_token) -> Action
            {
                auto sample = storage::ProjectSerializer::decodeSample(file);
                return [safe, id, epoch, file, sample = std::move(sample)]
                {
                    if (!safe || safe->projectEpoch != epoch)
                        return;
                    auto& channels = safe->project.channels;
                    const auto found = std::find_if(channels.begin(), channels.end(), [id](const auto& source) { return source.id == id; });
                    if (found == channels.end())
                        return;
                    if (!sample)
                    {
                        safe->setStatus("Could not decode " + file.getFileName());
                        return;
                    }
                    found->file = file;
                    found->sample = sample;
                    safe->publishEdit();
                    safe->refreshChannel();
                    safe->setStatus("Linked " + file.getFileName());
                };
            });
        });
}

void MainContentComponent::relinkAudio(int id)
{
    const auto* asset = project.findAsset(id);
    if (asset == nullptr || chooser != nullptr || mediaBusy)
        return;
    const auto folder = asset->file.getParentDirectory();
    chooser = std::make_unique<juce::FileChooser>("Locate Playlist audio", folder.isDirectory() ? folder : projectFolder());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = SafePointer(this), id, epoch = projectEpoch](const juce::FileChooser& dialog)
        {
            if (!safe)
                return;
            const auto file = dialog.getResult();
            safe->chooser.reset();
            if (file == juce::File())
                return;
            safe->runMediaWork([safe, id, epoch, file](std::stop_token) -> Action
            {
                auto stream = StreamSource::open(file);
                return [safe, id, epoch, file, stream = std::move(stream)]
                {
                    if (!safe || safe->projectEpoch != epoch)
                        return;
                    auto& assets = safe->project.assets;
                    const auto found = std::find_if(assets.begin(), assets.end(), [id](const auto& source) { return source.id == id; });
                    if (found == assets.end())
                        return;
                    if (!stream || stream->sampleRate() != found->sampleRate || stream->length() < found->frames)
                    {
                        safe->setStatus("Choose audio at the original sample rate with at least the original frame count.");
                        return;
                    }
                    found->file = file;
                    found->stream = stream;
                    safe->publishEdit();
                    safe->setStatus("Linked " + file.getFileName());
                };
            });
        });
}

void MainContentComponent::openProject()
{
    if (mediaBusy)
        return;
    chooser = std::make_unique<juce::FileChooser>("Open a Musika project", projectFolder(), "*.musika");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = SafePointer(this)](const juce::FileChooser& dialog)
        {
            if (!safe)
                return;
            const auto file = dialog.getResult();
            safe->chooser.reset();
            if (file != juce::File())
                safe->loadProjectFile(file);
        });
}

void MainContentComponent::openProjectFromShell(const juce::File& file)
{
    if (mediaBusy || chooser)
    {
        setStatus("Finish the current operation before opening " + file.getFileName() + ".");
        return;
    }
    confirmDiscard([safe = SafePointer(this), file] { if (safe) safe->loadProjectFile(file); });
}

void MainContentComponent::loadProjectFile(const juce::File& file)
{
    if (!file.existsAsFile())
    {
        setStatus("Could not find " + file.getFileName() + ".");
        return;
    }

    setStatus("Opening " + file.getFileName() + "...");
    runMediaWork([safe = SafePointer(this), file, revision = history.currentRevision()](std::stop_token) -> Action
    {
        Project next;
        const auto result = storage::ProjectSerializer::loadProject(file, next);
        return [safe, file, revision, result, next = std::move(next)]() mutable
        {
            if (!safe)
                return;
            if (safe->history.currentRevision() != revision || safe->history.hasUncommittedChanges(safe->project)
                || safe->workingPattern != safe->project.patterns[static_cast<std::size_t>(safe->activePattern)].data)
                safe->setStatus("Project edits made during loading were kept. Open the file again.");
            else if (result.wasOk())
                safe->replaceProject(std::move(next), file);
            else
                safe->setStatus(result.getErrorMessage());
        };
    });
}

void MainContentComponent::promptExport(int sampleRate)
{
    if (chooser != nullptr || mediaBusy)
        return;

    const auto name = projectFile == juce::File() ? juce::String("Untitled") : projectFile.getFileNameWithoutExtension();
    chooser = std::make_unique<juce::FileChooser>("Export Song as WAV", projectFolder().getChildFile(name + ".wav"), "*.wav");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                         | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe = SafePointer(this), sampleRate](const juce::FileChooser& dialog)
        {
            if (!safe)
                return;
            const auto file = dialog.getResult();
            safe->chooser.reset();
            if (file == juce::File() || safe->mediaBusy)
                return;
            if (!file.hasFileExtension("wav"))
            {
                safe->setStatus("Export with the .wav extension.");
                return;
            }
            safe->capturePluginState();
            const auto snapshot = std::make_shared<Project>(safe->project);
            if (!safe->prepareExportProcessors(*snapshot, sampleRate))
                return;
            safe->exportProgress.store(0.0f);
            safe->exporting = true;
            safe->cancelExport.setVisible(true);
            safe->resized();
            safe->runMediaWork([safe, file, sampleRate, snapshot, progress = &safe->exportProgress](std::stop_token stop) -> Action
            {
                const auto result = storage::exportSong(*snapshot, file, sampleRate, stop, progress);
                return [safe, file, result, snapshot]
                {
                    // Keep native instances alive until the message-thread completion.
                    juce::ignoreUnused(snapshot);
                    if (!safe)
                        return;
                    safe->exporting = false;
                    safe->cancelExport.setVisible(false);
                    safe->resized();
                    safe->setStatus(result.wasOk() ? "Exported " + file.getFileName() : result.getErrorMessage());
                };
            });
        });
}
}
