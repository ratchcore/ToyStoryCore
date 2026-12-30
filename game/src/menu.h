/* Modern start menu (menu.c). Call once per vblank; returns non-zero while it is on screen. */
#pragma once
int menu_vblank(void);
int menu_level(void);   /* Buzz's level, 1..50 */
