#ifndef SOUNDSYSTEM_ISOUNDSYSTEM_H
#define SOUNDSYSTEM_ISOUNDSYSTEM_H

/**
*	@defgroup SoundSystem OpenAL based sound system.
*
*	@{
*/

namespace filesystem
{
class IFileSystem;
}

namespace soundsystem
{
/**
*	A sound system that can be used to play back sounds. Sounds are non-looping.
*/
class ISoundSystem
{
public:
	virtual ~ISoundSystem() = 0 {}

	/**
	*	@brief Whether sound is available (i.e. is a device available)
	*/
	virtual bool IsSoundAvailable() const = 0;

	/**
	*	Initializes the sound system. Should be called on startup.
	*	@return true on success, false otherwise.
	*/
	virtual bool Initialize(filesystem::IFileSystem* filesystem) = 0;

	/**
	*	Shuts down the sound system. Should be called on shutdown.
	*/
	virtual void Shutdown() = 0;

	/**
	*	Must be called every frame.
	*/
	virtual void RunFrame() = 0;

	/**
	*	Plays a sound by name. The filename is relative to the game's sound directory, and is looked up using the filesystem.
	*	@param pszFilename Sound filename.
	*	@param flVolume Volume. Expressed as a range between [0, 1].
	*	@param iPitch Pitch amount. Expressed as a range between [0, 255].
	*	@param iChannel Engine channel (CHAN_*), picked as hw.dll's S_StartDynamicSound does: a channel other than CHAN_AUTO
	*		replaces the sound playing on it; the same sample on the same channel within its first 5512 samples is
	*		restarted instead of played twice.
	*/
	virtual void PlaySound( const char* pszFilename, float flVolume, int iPitch, int iChannel ) = 0;

	/**
	*	Stops all sounds that are currently playing.
	*/
	virtual void StopAllSounds() = 0;

	/**
	*	Stops the playing sounds of this file (as given to PlaySound) on this channel, like the engine's StopSound
	*	(hw.dll sub_180929550 -> S_AlterChannel sub_1809C10E0 with flag 0x200: every channel of the entity with that
	*	channel and sample). CHAN_ANY stops the sample on every channel, an empty filename every sound on the channel.
	*/
	virtual void StopSound( const char* pszFilename, int iChannel ) = 0;

	/**
	*	The length of a sound (as given to PlaySound) in seconds at the normal pitch, 0 if it can't be read. Remembered per file.
	*/
	virtual float GetSoundDuration( const char* pszFilename ) = 0;
};
}

/** @} */

#endif //SOUNDSYSTEM_ISOUNDSYSTEM_H