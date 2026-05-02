#pragma once
#include <stdint.h>

void display_init();
void display_build_screen();
void display_scroll_active(int8_t dir, uint8_t steps);
void display_update_state();
void display_render();
void display_set_brightness(uint8_t level);
