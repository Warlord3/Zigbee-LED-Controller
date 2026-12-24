#include "mock_ota_platform.hpp"
#define ESP_RETURN_ON_FALSE(condition, error, ...) do { if (!(condition)) return (error); } while (0)
#define ESP_RETURN_ON_ERROR(expression, ...) do { const esp_err_t error = (expression); if (error != ESP_OK) return error; } while (0)
