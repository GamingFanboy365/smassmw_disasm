/* Super Mario Bros. 3: drawing the player. */
#include "smb3.h"

void draw_player(Cpu *c) { call_far(c, AT_SMB3_DrawPlayer); }
