#include "melgen_edit.hpp"

#include "melgen_strip.hpp"

#include <algorithm>

namespace downspout::melgen {

bool applyCellEdit(PatternState& pattern, const edit::CellEdit& e)
{
    const int steps = std::clamp(pattern.patternSteps, 0, kMaxPatternSteps);
    const int stride = strip::strideFor(steps);
    const int cellStart = e.cell * stride;
    if (e.cell < 0 || cellStart >= steps) {
        return false;
    }
    const int cellEnd = std::min(cellStart + stride, steps);
    const PatternState before = pattern;
    int count = std::clamp(pattern.eventCount, 0, kMaxEvents);
    const auto inCell = [&](const NoteEvent& event) { return event.startStep >= cellStart && event.startStep < cellEnd; };

    if (e.length == edit::kRemove) {
        int kept = 0;
        for (int i = 0; i < count; ++i) {
            if (!inCell(pattern.events[i])) {
                pattern.events[kept++] = pattern.events[i];
            }
        }
        for (int i = kept; i < count; ++i) {
            pattern.events[i] = NoteEvent {};
        }
        pattern.eventCount = kept;
        return kept != count;
    }

    int at = -1;
    for (int i = 0; i < count; ++i) {
        if (inCell(pattern.events[i])) {
            at = i;
            break;
        }
    }
    if (at < 0) {
        if (count >= kMaxEvents) {
            return false;
        }
        int velocitySum = 0;
        for (int i = 0; i < count; ++i) {
            velocitySum += pattern.events[i].velocity;
        }
        NoteEvent added;
        added.startStep = cellStart;
        added.durationSteps = stride;
        added.velocity = count > 0 ? std::clamp(velocitySum / count, 1, 127) : 100;
        at = count;
        while (at > 0 && pattern.events[at - 1].startStep > cellStart) {
            pattern.events[at] = pattern.events[at - 1];
            --at;
        }
        pattern.events[at] = added;
        pattern.eventCount = ++count;
    }

    NoteEvent& event = pattern.events[at];
    event.note = std::clamp(e.note, 0, 127);
    const int nextStart = at + 1 < count ? pattern.events[at + 1].startStep : steps;
    const int room = std::max(1, nextStart - event.startStep);
    const int wanted = e.length == edit::kKeepLength ? event.durationSteps : (e.cell + e.length) * stride - event.startStep;
    event.durationSteps = std::clamp(wanted, 1, room);

    if (at > 0) {
        NoteEvent& previous = pattern.events[at - 1];
        previous.durationSteps = std::clamp(previous.durationSteps, 1, event.startStep - previous.startStep);
    }

    for (int i = 0; i < kMaxEvents; ++i) {
        const NoteEvent& a = before.events[i];
        const NoteEvent& b = pattern.events[i];
        if (a.startStep != b.startStep || a.durationSteps != b.durationSteps || a.note != b.note || a.velocity != b.velocity) {
            return true;
        }
    }
    return before.eventCount != pattern.eventCount;
}

}  // namespace downspout::melgen
