#pragma once

#include <pebble.h>

#include "ui.h"

typedef void (*ConfirmCallback)(void *context);

// A question with Yes (Up) and No (Down, Back) in an action bar. `on_yes` runs after the dialog
// closed. The strings are copied.
void confirm_win_push(IconId icon, const char *title, const char *body, ConfirmCallback on_yes, void *context);
