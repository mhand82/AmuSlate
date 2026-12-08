#pragma once

// This fixture models negative, output-capable and input-only pin values.
#define GPIO_IS_VALID_OUTPUT_GPIO(pin) ((pin) >= 0 && (pin) < 34)
