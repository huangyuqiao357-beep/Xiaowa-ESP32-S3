#pragma once

#include <esp_err.h>

// Validate the whole layout before any board/settings object is constructed.
// Only the default runtime "nvs" partition is initialized. No legacy migration.
esp_err_t InitializeWallENvs();
