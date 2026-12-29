#pragma once

#include "esp_err.h"
#include "LightingEngine.h"
#include "LightingState.h"

esp_err_t lightingTaskStart();
esp_err_t lightingTaskSetState(const LightingState &state);
esp_err_t lightingTaskSetSceneState(const LightingState &state, uint32_t transition_ms);
esp_err_t lightingTaskSetNetworkIndicator(LightingNetworkIndicator indicator);
