#ifndef SOUNDSYSTEM_SOUNDCONSTANTS_H
#define SOUNDSYSTEM_SOUNDCONSTANTS_H

namespace soundsystem
{
/**
*	Normal volume value.
*/
const float VOLUME_NORM = 1.0f;
/**
*	Normal pitch value.
*/
const int PITCH_NORM = 100;

/**
*	Engine sound channels (hw.dll S_StartDynamicSound sub_1809C2E80): a sound on a channel other than CHAN_AUTO replaces the
*	entity's sound on that channel; StopSound stops the entity's sounds of one sample on one channel.
*/
const int CHAN_ANY = -1;	//!< StopSound: any channel; PlaySound: replaces the entity's sound on any channel (engine -1).
const int CHAN_AUTO = 0;
const int CHAN_WEAPON = 1;
const int CHAN_VOICE = 2;
const int CHAN_ITEM = 3;
const int CHAN_BODY = 4;
const int CHAN_STREAM = 5;	//!< Not started again while the sample plays; blocks CHAN_VOICE while busy.
const int CHAN_STATIC = 6;	//!< Static channels: never replaced by another sound.
}

#endif //SOUNDSYSTEM_SOUNDCONSTANTS_H