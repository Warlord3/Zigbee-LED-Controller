#pragma once

#include "esp_err.h"
#include "LightingEngine.h"
#include "LightingState.h"

using LightingErrorCallback = esp_err_t (*)(esp_err_t error);

esp_err_t lightingTaskStart(LightingErrorCallback callback);
esp_err_t lightingTaskSetState(const LightingState &state);
esp_err_t lightingTaskSetSceneState(const LightingState &state, uint32_t transition_ms);
esp_err_t lightingTaskSetNetworkIndicator(LightingNetworkIndicator indicator);
