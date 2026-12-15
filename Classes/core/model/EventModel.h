#pragma once

#include "core/model/ContentDatabase.h"
#include "core/model/Types.h"
#include <string>

namespace spire {

class RunState;

struct EventExecutionResult {
    bool completed = true;
    bool needsCardSelectionForUpgrade = false;
    bool needsCardSelectionForRemove = false;
    bool needsCardSelectionForTransform = false;
    std::string summaryText;
};

class EventModel {
public:
    static bool isChoiceAvailable(const RunState& run, const EventChoiceDef& choice);
    static EventExecutionResult applyChoice(RunState& run, const EventChoiceDef& choice);
};

} // namespace spire
