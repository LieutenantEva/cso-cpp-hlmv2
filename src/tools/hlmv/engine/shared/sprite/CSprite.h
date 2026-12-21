#ifndef ENGINE_SHARED_SPRITE_CSPRITE_H
#define ENGINE_SHARED_SPRITE_CSPRITE_H

#include "sprite.h"

namespace sprite
{
bool LoadSprite( const char* const pszFilename, msprite_t*& pSprite );

/**
*	Replaces the origin of every frame. Same meaning as in the .spr file: x is the left edge (-32 for a centered frame 64
*	wide), y the top edge above the origin (64 for a centered frame 128 high).
*/
void SetSpriteOrigin( msprite_t* pSprite, int iX, int iY );

void FreeSprite( msprite_t* pSprite );
}

#endif //ENGINE_SHARED_SPRITE_CSPRITE_H