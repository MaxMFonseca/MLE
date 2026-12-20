#include "Stage.h"

#include "Cave.h"
#include "Graveyard.h"
#include "Island.h"
#include "Swarm.h"

namespace showcase {
std::unique_ptr<Stage> makeStage(SceneId id, const Place& place, Effects& effects) {
    switch (id) {
        case SceneId::THRONE:
            break;  // Its file says everything.
        case SceneId::GRAVEYARD:
            return std::make_unique<Graveyard>(place, effects);
        case SceneId::ISLAND:
            return std::make_unique<Island>(place, effects);
        case SceneId::CAVE:
            return std::make_unique<Cave>(place, effects);
        case SceneId::SWARM:
            return std::make_unique<Swarm>(place, effects);
    }
    return std::make_unique<Stage>();
}
}  // namespace showcase
