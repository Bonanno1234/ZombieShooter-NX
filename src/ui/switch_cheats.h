#ifndef SWITCH_CHEATS_H
#define SWITCH_CHEATS_H

#ifdef __SWITCH__

#include <SDL3/SDL.h>
#include <stdint.h>

class PLAYER_ARCADE;
class MAN;

bool SwitchCheats_IsOpen();
// Returns true if the cheat menu consumed gamepad input this frame.
bool SwitchCheats_HandleGamepad(uint64_t p_buttons, uint64_t p_pressed, float p_leftY);
// Pops the next injected cheat character (0 if queue is empty).
unsigned char SwitchCheats_PopInjectedKey();
// Applies active continuous cheats (God Mode, Infinite Ammo) and pending direct actions (+Money, Unstuck).
void SwitchCheats_Tick(PLAYER_ARCADE* p_player, MAN* p_flagman);
// Returns true for 1280x720 Native HD gameplay mode (default) or false for 960x540 Smooth.
bool SwitchCheats_IsHdGameplay();
// Renders the Switch cheat menu overlay on top of the game frame.
void SwitchCheats_Render(SDL_Renderer* p_renderer, int p_logicalW, int p_logicalH);

#endif // __SWITCH__

#endif // SWITCH_CHEATS_H
