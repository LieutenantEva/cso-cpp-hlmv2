#include <cstddef>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <vector>

#include "AudioFile/AudioFile.h"

#include "vorbis/vorbisfile.h"

#include "shared/Logging.h"
#include "shared/Utility.h"

#include "filesystem/IFileSystem.h"

#include "CSoundSystem.h"

namespace soundsystem
{
bool _CheckALErrors(const char* file, int line)
{
	auto error = alGetError();

	if (error == AL_NONE)
	{
		return false;
	}

	do
	{
		Error("Error 0x%X (%d) while calling OpenAL API in file %s, line %d\n", static_cast<unsigned int>(error), error, file, line);
	}
	while ((error = alGetError()) != AL_NONE);

	return true;
}

#define CheckALErrors() _CheckALErrors(__FILE__, __LINE__)

//Sample names as model events write them: some CSO models use Windows paths with a leading separator
//("\weapons\charger5_clipout.wav", v_charger5 / v_bunkerbuster), which the game plays as weapons/charger5_clipout.wav.
//Backslashes become '/', leading and repeated separators are dropped.
static std::string NormalizeSampleName( const char* pszFilename )
{
	std::string name;

	for( ; *pszFilename; ++pszFilename )
	{
		const char c = *pszFilename == '\\' ? '/' : *pszFilename;

		if( c == '/' && ( name.empty() || name.back() == '/' ) )
			continue;

		name += c;
	}

	return name;
}

static ALenum BufferFormat(const AudioFile<double>& file)
{
	switch (file.getBitDepth())
	{
	case 8: return file.isStereo() ? AL_FORMAT_STEREO8 : AL_FORMAT_MONO8;
	case 16: return file.isStereo() ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16;
	default: return AL_INVALID;
	}
}

struct DataConverter8Bit
{
	using Type = std::int8_t;

	static Type Convert(double value)
	{
		value = (value + 1.) / 2.;
		return static_cast<uint8_t> (value * 255.);
	}
};

struct DataConverter16Bit
{
	using Type = std::int16_t;

	static Type Convert(double value)
	{
		value = std::clamp(value, -1., 1.);
		return static_cast<int16_t> (value * 32767.);
	}
};

template<typename T>
void ConvertToAL(const AudioFile<double>& file, std::vector<std::uint8_t>& data)
{
	std::size_t byteIndex = 0;

	for (int i = 0; i < file.getNumSamplesPerChannel(); ++i)
	{
		for (int channel = 0; channel < file.getNumChannels(); ++channel)
		{
			auto& dest = *reinterpret_cast<T::Type*>(&data[byteIndex]);

			auto value = file.samples[channel][i];

			dest = T::Convert(value);

			byteIndex += sizeof(T::Type);
		}
	}
}

std::unique_ptr<CSoundSystem::Sound> TryLoadWaveFile(const std::string& fileName)
{
	AudioFile<double> file;

	if (!file.load(fileName))
	{
		return {};
	}

	if (file.getBitDepth() != 8 && file.getBitDepth() != 16)
	{
		return {};
	}

	std::vector<std::uint8_t> data;

	data.resize(file.getNumChannels() * file.getNumSamplesPerChannel() * (file.getBitDepth() / 8));

	switch (file.getBitDepth())
	{
	case 8:
		ConvertToAL<DataConverter8Bit>(file, data);
		break;

	case 16:
		ConvertToAL<DataConverter16Bit>(file, data);
		break;

	default: return {};
	}

	const auto format = BufferFormat(file);

	auto sound = std::make_unique<CSoundSystem::Sound>();

	alBufferData(sound->buffer, format, data.data(), data.size(), file.getSampleRate());

	if (CheckALErrors())
	{
		return {};
	}

	return sound;
}

struct OggVorbisCleanup
{
	void operator()(OggVorbis_File* pointer) const
	{
		ov_clear(pointer);
	}
};

std::unique_ptr<CSoundSystem::Sound> TryLoadOggVorbis(const std::string& fileName)
{
	OggVorbis_File vorbisData{};

	auto result = ov_fopen(fileName.c_str(), &vorbisData);

	if (result)
	{
		return {};
	}

	const std::unique_ptr<OggVorbis_File, OggVorbisCleanup> cleanup(&vorbisData);

	const auto info = ov_info(&vorbisData, -1);

	const ALenum format = info->channels == 1 ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16;

	const auto pcmTotal = ov_pcm_total(&vorbisData, -1);

	const ogg_int64_t sizeInBytes = pcmTotal * info->channels * 2;

	std::vector<std::uint8_t> data;

	if (sizeInBytes > data.max_size())
	{
		Error("CSoundSystem::TryLoadOggVorbis: File \"%s\" is too large to read (%dll > %u)\n", fileName.c_str(), sizeInBytes, data.max_size());
		return {};
	}

	data.resize(static_cast<std::size_t>(sizeInBytes));

	long size = 0;
	int bitStream = 0;

	for (std::size_t offset = 0;
		(size = ov_read(&vorbisData, (char*) data.data() + offset, 4096, 0, 2, 1, &bitStream)) > 0;
		offset += size)
	{
	}

	//An error occurred while reading
	if (size < 0)
	{
		Error("CSoundSystem::TryLoadOggVorbis: Error while reading file \"%s\" (%dl)\n", fileName.c_str(), size);
		return {};
	}

	auto sound = std::make_unique<CSoundSystem::Sound>();

	alBufferData(sound->buffer, format, data.data(), data.size(), info->rate);

	if (CheckALErrors())
	{
		return {};
	}

	return sound;
}

CSoundSystem::CSoundSystem()
{
}

CSoundSystem::~CSoundSystem()
{
}

bool CSoundSystem::Initialize(filesystem::IFileSystem* filesystem)
{
	m_pFileSystem = filesystem;

	if (!m_pFileSystem)
	{
		return false;
	}

	m_Device = alcOpenDevice(nullptr);

	if (nullptr != m_Device)
	{
		m_Context = alcCreateContext(m_Device, nullptr);

		if (!m_Context)
		{
			return false;
		}

		alcMakeContextCurrent(m_Context);

		CheckALErrors();
	}

	return true;
}

void CSoundSystem::Shutdown()
{
	StopAllSounds();

	if (m_Context)
	{
		alcMakeContextCurrent(nullptr);
		alcDestroyContext(m_Context);
		m_Context = nullptr;
	}

	if (m_Device)
	{
		alcCloseDevice(m_Device);
		m_Device = nullptr;
	}
}

void CSoundSystem::RunFrame()
{
	size_t uiIndex = 0;

	ALint isPlaying;

	for( auto& sound : m_Sounds )
	{
		++uiIndex;

		if( !sound )
			continue;

		alGetSourcei(sound->source, AL_SOURCE_STATE, &isPlaying);

		if(isPlaying != AL_PLAYING)
		{
			sound.reset();
			m_SoundsLRU.erase( std::find( m_SoundsLRU.begin(), m_SoundsLRU.end(), uiIndex - 1 ) );
		}
	}
}

std::unique_ptr<CSoundSystem::Sound> CSoundSystem::LoadSound( const std::string& fileName )
{
	char szActualFilename[ MAX_PATH_LENGTH ];

	const int iRet = snprintf( szActualFilename, sizeof( szActualFilename ), "sound/%s", fileName.c_str() );

	if( iRet < 0 || static_cast<size_t>( iRet ) >= sizeof( szActualFilename ) )
		return {};

	char szFullFilename[ MAX_PATH_LENGTH ];

	if( !m_pFileSystem->GetRelativePath( szActualFilename, szFullFilename, sizeof( szFullFilename ) ) )
	{
		Warning( "CSoundSystem::PlaySound: Unable to find sound file '%s'\n", fileName.c_str() );
		return {};
	}

	if (CheckALErrors())
	{
		return {};
	}

	std::unique_ptr<Sound> sound = TryLoadWaveFile(szFullFilename);

	if (!sound)
	{
		sound = TryLoadOggVorbis(szFullFilename);
	}

	return sound;
}

float CSoundSystem::GetSoundDuration( const char* pszFilename )
{
	if( !m_Context || !pszFilename )
		return 0;

	if( pszFilename[ 0 ] == '*' )
		++pszFilename;

	const std::string fileName = NormalizeSampleName( pszFilename );

	if( const auto it = m_Durations.find( fileName ); it != m_Durations.end() )
		return it->second;

	if( fileName.empty() )
		return 0;

	const auto sound = LoadSound( fileName );

	if( !sound )
		return 0;

	ALint iSize = 0, iBits = 0, iChannels = 0, iFrequency = 0;

	alGetBufferi( sound->buffer, AL_SIZE, &iSize );
	alGetBufferi( sound->buffer, AL_BITS, &iBits );
	alGetBufferi( sound->buffer, AL_CHANNELS, &iChannels );
	alGetBufferi( sound->buffer, AL_FREQUENCY, &iFrequency );

	if( CheckALErrors() || iSize <= 0 || iBits <= 0 || iChannels <= 0 || iFrequency <= 0 )
		return 0;

	return m_Durations[ fileName ] = static_cast<float>( iSize ) * 8 / ( static_cast<float>( iBits ) * iChannels * iFrequency );
}

void CSoundSystem::PlaySound( const char* pszFilename, float flVolume, int iPitch, const int iChannel )
{
	if( !pszFilename || !( *pszFilename ) )
		return;

	if( !m_Context )
		return;

	if( pszFilename[ 0 ] == '*' )
		++pszFilename;

	const std::string fileName = NormalizeSampleName( pszFilename );

	if( fileName.empty() )
		return;

	//hw.dll S_StartDynamicSound (sub_1809C2E80): a stream sample already playing is not started again, and a busy stream
	//channel keeps voice sounds out.
	for( const auto& playing : m_Sounds )
	{
		if( !playing )
			continue;

		if( iChannel == CHAN_STREAM && playing->fileName == fileName )
			return;

		if( iChannel == CHAN_VOICE && playing->iChannel == CHAN_STREAM )
			return;
	}

	flVolume = clamp( flVolume, 0.0f, 1.0f );
	iPitch = clamp( iPitch, 0, 255 );

	std::unique_ptr<Sound> sound = LoadSound( fileName );

	if (!sound)
	{
		return;
	}

	alSourcei(sound->source, AL_BUFFER, sound->buffer);

	if (CheckALErrors())
	{
		return;
	}

	alSourcePlay(sound->source);

	if (CheckALErrors())
	{
		return;
	}

	alSourcef(sound->source, AL_GAIN, flVolume);

	if (CheckALErrors())
	{
		return;
	}

	const auto pitchMultiplier = iPitch / (static_cast<float>(PITCH_NORM));

	if (CheckALErrors())
	{
		return;
	}

	alSourcef(sound->source, AL_PITCH, pitchMultiplier);

	if (CheckALErrors())
	{
		return;
	}

	sound->fileName = fileName;
	sound->iChannel = iChannel;

	//The channel the engine takes over (its sound stops), else a free or the least recently started slot.
	size_t uiIndex = FindChannelToReplace( fileName, iChannel );

	if( uiIndex < MAX_SOUNDS )
		FreeSound( uiIndex );
	else
		uiIndex = GetSoundForPlayback();

	m_Sounds[ uiIndex ] = std::move(sound);

	m_SoundsLRU.push_front( uiIndex );
}

size_t CSoundSystem::FindChannelToReplace( const std::string& fileName, const int iChannel )
{
	//hw.dll sub_1809C2E80's channel loop, for the one entity the viewer plays sounds for: the first channel that
	//(1) is the requested channel when it is not CHAN_AUTO (or any channel for -1), or (2) plays the same sample on the
	//same channel and is still within its first 5512 samples (flag 0x800, never passed here, would skip this).
	//Static sounds take static channels and replace nothing.
	if( iChannel == CHAN_STATIC )
		return MAX_SOUNDS;

	for( size_t uiIndex = 0; uiIndex < MAX_SOUNDS; ++uiIndex )
	{
		const auto& playing = m_Sounds[ uiIndex ];

		if( !playing )
			continue;

		if( iChannel != CHAN_AUTO && ( playing->iChannel == iChannel || iChannel == CHAN_ANY ) )
			return uiIndex;

		if( playing->iChannel == iChannel && playing->fileName == fileName )
		{
			ALint iOffset = 0;
			alGetSourcei( playing->source, AL_SAMPLE_OFFSET, &iOffset );

			if( iOffset <= 5512 )
				return uiIndex;
		}
	}

	return MAX_SOUNDS;
}

void CSoundSystem::FreeSound( const size_t uiIndex )
{
	m_Sounds[ uiIndex ].reset();

	if( const auto it = std::find( m_SoundsLRU.begin(), m_SoundsLRU.end(), uiIndex ); it != m_SoundsLRU.end() )
		m_SoundsLRU.erase( it );
}

void CSoundSystem::StopAllSounds()
{
	if( !m_Context )
		return;

	for( auto& sound : m_Sounds )
	{
		if( !sound )
			continue;

		sound.reset();
	}

	m_SoundsLRU.clear();
}

void CSoundSystem::StopSound( const char* pszFilename, const int iChannel )
{
	if( !m_Context || !pszFilename )
		return;

	if( pszFilename[ 0 ] == '*' )
		++pszFilename;

	const std::string fileName = NormalizeSampleName( pszFilename );

	//hw.dll S_AlterChannel (sub_1809C10E0) with the stop flag 0x200: every channel with this sample and channel.
	for( size_t uiIndex = 0; uiIndex < MAX_SOUNDS; ++uiIndex )
	{
		if( !m_Sounds[ uiIndex ] || ( !fileName.empty() && m_Sounds[ uiIndex ]->fileName != fileName ) )
			continue;

		if( iChannel != CHAN_ANY && m_Sounds[ uiIndex ]->iChannel != iChannel )
			continue;

		FreeSound( uiIndex );
	}
}

size_t CSoundSystem::GetSoundForPlayback()
{
	for( size_t uiIndex = 0; uiIndex < MAX_SOUNDS; ++uiIndex )
	{
		if( !m_Sounds[ uiIndex ] )
			return uiIndex;
	}

	//Shouldn't happen; LRU is only empty if no sounds are playing.
	if( m_SoundsLRU.empty() )
		return 0;

	//get from LRU.
	const size_t uiIndex = m_SoundsLRU.back();

	m_SoundsLRU.pop_back();

	auto& sound = m_Sounds[ uiIndex ];

	//Reset the sound data. Must be done after the above actions so it doesn't try to access null pointers.
	m_Sounds[ uiIndex ].reset();

	return uiIndex;
}
}
