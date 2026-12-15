#ifndef GAME_EFFECTEVENTS_H
#define GAME_EFFECTEVENTS_H

/*
*	CSO "special" studio events: client events (5000 and up) whose option starts with '#', e.g. v_ignitebomb.mdl's
*	5021 "#I331 S0.03 R0 F0 P30 T999 A1 L0 O0 X0 U".
*	client.dll HUD_StudioEvent sends such an option, '#' included, to the engine's effect api +664 = hw.dll
*	R_MuzzleFlash2 (sub_18090C0F0) with the event entity's attachment (event - 5000) / 10 as the spawn origin,
*	instead of its numeric muzzle flash. R_MuzzleFlash2 reads one letter + number pair after another and makes one
*	sprite tempent (sub_180911060: render mode 5 additive, amount 255, white).
*
*	Letters (anything else is skipped, B/C/G/J/K/M/N/V/W included):
*	- I  sprites/muzzleflash<I>.spr (default 1).
*	- E  alternate sprite number, used only when the client's per-entity value (third argument) is 6 or more: unknown
*	     to the viewer, left out.
*	- S  scale (default 0.2).
*	- R  roll: 1 = random 0..20, 2 = random 0..359, other = 0 (default 0).
*	- F  random start frame when not 0 (default 1), else frame 0.
*	- P  frame rate (default 20).
*	- T  life in seconds (default 0.01). With A and without L, 998 or more means "until the last frame" (frames / P).
*	- A  animate (FTENT_SPRANIMATE), L loop (FTENT_SPRANIMATELOOP).
*	- D  render mode 4 (kRenderTransAlpha) instead of additive.
*	- X  follow attachment X (0-based) of the event's model: the sprite's curstate.body = X + 1 (GoldSrc
*	     R_GetAttachmentPoint). The callback sub_180911390 kills it when the engine's view model id changes.
*	- Q  follow the local player entity (dies when it changes): nothing to do in the viewer.
*	- H  flags 0x200 / effects 0x40 unless an engine setting is on: unknown, left out.
*	- U  (no number) drawn on top: AppendTopTEntity, depth hack 3, instead of AddTentity.
*	- O  read and ignored.
*	After each pair the reader skips one character (the space).
*/
struct CEffectEventInfo
{
	int iSprite = 1;			//!< I: sprites/muzzleflash<iSprite>.spr.
	float flScale = 0.2f;		//!< S.
	int iRoll = 0;				//!< R.
	bool bRandomFrame = true;	//!< F.
	int iFrameRate = 20;		//!< P.
	float flLife = 0.01f;		//!< T.
	bool bAnimate = false;		//!< A.
	bool bLoop = false;			//!< L.
	bool bAlpha = false;		//!< D.
	int iFollowAttachment = -1;	//!< X, -1 = stays where it was spawned.
	bool bOnTop = false;		//!< U.
};

/*
*	hw.dll sub_180911200: digits and '.', nothing else (no sign); after the first '.', digits are decimals.
*	Moves pszText past what it read.
*/
inline float ReadEffectEventNumber( const char*& pszText )
{
	int iDigits = 0;
	int iIntegerDigits = 0;
	bool bDecimals = false;
	int digits[ 64 ];

	for( ;; )
	{
		const char c = *pszText;

		if( c >= '0' && c <= '9' )
		{
			if( iDigits < static_cast<int>( sizeof( digits ) / sizeof( digits[ 0 ] ) ) )
				digits[ iDigits++ ] = c - '0';

			if( !bDecimals )
				++iIntegerDigits;

			++pszText;
		}
		else if( c == '.' )
		{
			bDecimals = true;
			++pszText;
		}
		else
			break;
	}

	float flPlace = 1.0f;

	for( int i = 1; i < iIntegerDigits; ++i )
		flPlace *= 10.0f;

	float flValue = 0;

	for( int i = 0; i < iDigits; ++i )
	{
		flValue += digits[ i ] * flPlace;
		flPlace *= 0.1f;
	}

	return flValue;
}

/*
*	Whether the event is a special effect event: a client event whose option starts with '#'.
*/
inline bool IsEffectEvent( const int iEvent, const char* const pszOptions )
{
	return iEvent >= 5000 && pszOptions && pszOptions[ 0 ] == '#';
}

/*
*	Reads a '#' option as hw.dll R_MuzzleFlash2 does.
*/
inline CEffectEventInfo ParseEffectEvent( const char* const pszOptions )
{
	CEffectEventInfo info;

	if( !pszOptions || pszOptions[ 0 ] != '#' )
		return info;

	const char* p = pszOptions + 1;

	//The engine truncates every number but S and T to an int (cvttss2si).
	auto readInt = []( const char*& pszText ) { ++pszText; return static_cast<int>( ReadEffectEventNumber( pszText ) ); };
	auto readFloat = []( const char*& pszText ) { ++pszText; return ReadEffectEventNumber( pszText ); };

	while( *p )
	{
		switch( *p )
		{
		case 'A': info.bAnimate = readInt( p ) != 0; break;
		case 'D': info.bAlpha = readInt( p ) != 0; break;
		case 'F': info.bRandomFrame = readInt( p ) != 0; break;
		case 'I': info.iSprite = readInt( p ); break;
		case 'L': info.bLoop = readInt( p ) != 0; break;
		case 'P': info.iFrameRate = readInt( p ); break;
		case 'R': info.iRoll = readInt( p ); break;
		case 'S': info.flScale = readFloat( p ); break;
		case 'T': info.flLife = readFloat( p ); break;
		case 'U': ++p; info.bOnTop = true; break;
		case 'X': info.iFollowAttachment = readInt( p ); break;
		case 'E':
		case 'H':
		case 'O':
		case 'Q': readFloat( p ); break;
		default: break;
		}

		//The engine steps over one more character after each letter (normally the space).
		if( !*p )
			break;

		++p;
	}

	return info;
}

#endif //GAME_EFFECTEVENTS_H
