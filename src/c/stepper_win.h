#pragma once

#include <pebble.h>

typedef void (*StepperCallback)(int32_t value_x100, void *context);

typedef struct {
  const char *title;  // status bar
  const char *unit;   // under the number: "servings"
  const char *note;   // at the bottom
  int32_t value;      // ×100
  StepperCallback on_change;  // after every step; may be NULL
  StepperCallback on_done;    // on Select, with the value shown; may be NULL
  void *context;
} StepperConfig;

// Servings: Up and Down step by whole servings from 1 to 99, Select closes. The strings are copied.
void stepper_win_push(const StepperConfig *config);
void stepper_win_close(void);
