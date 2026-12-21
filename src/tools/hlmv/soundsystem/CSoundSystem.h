#ifndef SOUNDSYSTEM_CSOUNDSYSTEM_H
#define SOUNDSYSTEM_CSOUNDSYSTEM_H

#include <list>
#include <map>
#include <memory>
#include <string>

#include <al.h>
#include <alc.h>

#include "SoundConstants.h"

#include "ISoundSystem.h"

namespace filesystem
{
class IFileSystem;
}

/**
*	@ingroup SoundSystem
*
*	@{
*/

namespace soundsystem
{
class CSoundSystem final : public ISoundSystem
{
public:
	//Maximum number of sounds to play simultaneously.
	static const size_t MAX_SOUNDS = 16;

public:
	struct Sound
	{
		Sound()
		{
			alGenBuffers(1, &buffer);
			alGenSources(1, &source);
		}

		~Sound()
		{
			alDeleteSources(1, &source);
			alDeleteBuffers(1, &buffer);
		}

		ALuint buffer = 0;
		ALuint source = 0;

		std::string fileName;	//!< As given to PlaySound, for StopSound.
		int iChannel = CHAN_AUTO;	//!< Engine channel it plays on.
	};

public:
	CSoundSystem();
	~CSoundSystem();

	bool IsSoundAvailable() const override final { return m_Device != nullptr; }

	bool Initialize(filesystem::IFileSystem* filesystem) override final;
	void Shutdown() override final;

	void RunFrame() override final;

public:

	//Sound playback API

	void PlaySound( const char* pszFilename, float flVolume, int iPitch, int iChannel ) override final;

	void StopAllSounds() override final;

	void StopSound( const char* pszFilename, int iChannel ) override final;

	float GetSoundDuration( const char* pszFilename ) override final;

private:
	/**
	*	Finds and reads a sound file; null (with a warning if it is not found) on failure.
	*/
	std::unique_ptr<Sound> LoadSound( const std::string& fileName );

	size_t GetSoundForPlayback();

	/**
	*	The slot the engine's channel picker would take over for a new sound, or MAX_SOUNDS for none.
	*/
	size_t FindChannelToReplace( const std::string& fileName, int iChannel );

	void FreeSound( size_t uiIndex );

private:
	filesystem::IFileSystem* m_pFileSystem = nullptr;

	ALCdevice* m_Device = nullptr;
	ALCcontext* m_Context = nullptr;

	std::unique_ptr<Sound> m_Sounds[MAX_SOUNDS];

	std::list<size_t> m_SoundsLRU;

	std::map<std::string, float> m_Durations;	//!< GetSoundDuration's results, only of sounds that could be read.

private:
	CSoundSystem( const CSoundSystem& ) = delete;
	CSoundSystem& operator=( const CSoundSystem& ) = delete;
};
}

/** @} */

#endif //SOUNDSYSTEM_CSOUNDSYSTEM_H