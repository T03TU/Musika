#pragma once

#include "Project.h"
#include <cstdint>
#include <deque>

namespace musika::engine
{
class ProjectHistory
{
public:
    void reset(const Project& project)
    {
        previous.clear();
        next.clear();
        current = { project, ++revision };
        markSaved();
    }

    bool commit(const Project& project)
    {
        if (project == current.project)
            return false;
        previous.push_back(std::move(current));
        if (previous.size() > maxUndo)
            previous.pop_front();
        next.clear();
        current = { project, ++revision };
        return true;
    }

    bool canUndo(bool redo = false) const noexcept { return !(redo ? next : previous).empty(); }

    bool restore(Project& project, bool redo)
    {
        auto& from = redo ? next : previous;
        auto& to = redo ? previous : next;
        if (from.empty())
            return false;
        to.push_back(std::move(current));
        current = std::move(from.back());
        from.pop_back();
        project = current.project;
        return true;
    }

    bool hasUncommittedChanges(const Project& project) const { return current.project != project; }
    bool dirty(const Project& project) const { return current.id != saved || hasUncommittedChanges(project); }
    std::uint64_t currentRevision() const noexcept { return current.id; }
    void markSaved() noexcept { saved = current.id; }

private:
    struct Entry
    {
        Project project;
        std::uint64_t id {};
    };
    static constexpr std::size_t maxUndo = 64;
    Entry current;
    std::deque<Entry> previous, next;
    std::uint64_t revision {}, saved {};
};
}
