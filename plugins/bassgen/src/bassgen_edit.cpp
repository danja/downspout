#include "bassgen_edit.hpp"

#include <algorithm>

namespace downspout::bassgen {

bool applyCellEdit(PatternState& pattern, const edit::CellEdit& e)
{
    const int steps = std::clamp(pattern.patternSteps, 0, kMaxPatternSteps);
    if (e.step < 0 || e.step >= steps) {
        return false;
    }
    const PatternState before = pattern;
    int count = std::clamp(pattern.eventCount, 0, kMaxEvents);

    int at = -1;
    for (int i = 0; i < count; ++i) {
        if (pattern.events[i].startStep == e.step) {
            at = i;
            break;
        }
    }

    if (e.length == edit::kRemove) {
        if (at < 0) {
            return false;
        }
        for (int i = at; i + 1 < count; ++i) {
            pattern.events[i] = pattern.events[i + 1];
        }
        pattern.events[count - 1] = NoteEvent {};
        pattern.eventCount = count - 1;
        return true;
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
        added.startStep = e.step;
        added.durationSteps = 1;
        added.velocity = count > 0 ? std::clamp(velocitySum / count, 1, 127) : 100;
        // Insert in start order.
        at = count;
        while (at > 0 && pattern.events[at - 1].startStep > e.step) {
            pattern.events[at] = pattern.events[at - 1];
            --at;
        }
        pattern.events[at] = added;
        pattern.eventCount = ++count;
    }

    NoteEvent& event = pattern.events[at];
    event.note = std::clamp(e.note, 0, 127);
    const int nextStart = at + 1 < count ? pattern.events[at + 1].startStep : steps;
    const int room = std::max(1, nextStart - e.step);
    const int wanted = e.length == edit::kKeepLength ? event.durationSteps : e.length;
    event.durationSteps = std::clamp(wanted, 1, room);

    // The note before stops where this one starts (it may have been held across this step).
    if (at > 0) {
        NoteEvent& previous = pattern.events[at - 1];
        previous.durationSteps = std::clamp(previous.durationSteps, 1, e.step - previous.startStep);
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

}  // namespace downspout::bassgen
