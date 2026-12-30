#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../sidplayfp/SidConfig.h"
#include "../sidplayfp/SidTune.h"

#include "shared-config.h"
#include "SidTuneInfoEZ.h"

namespace libsidplayEZ
{

//-----------------------------------------------------------------------------

/**
* Loads a tune and works out everything its file and the shared configuration say about it:
* player, chips, clock, chip and audio profile. There is no engine involved, so it's quick
*/
class TuneResolver final
{
public:
	void setSharedConfig ( std::shared_ptr<const SharedPlayerConfig> config )	{	sharedConfig = std::move ( config );	}
	[[ nodiscard ]] const SharedPlayerConfig* getSharedConfig () const			{	return sharedConfig.get ();				}

	bool load ( const char* filename );

	// The loader supplies the bytes for a name that isn't a real file (data
	// shipped inside an archive); the name still flows into path-based lookups
	bool load ( SidTune::LoaderFunc loader, const char* filename );

	/**
	* @param songNo counted from 1, 0 = the tune's start song
	*/
	bool selectSong ( unsigned int songNo );

	// Complete once a song is selected, except for the speed: only the engine knows that
	[[ nodiscard ]] const SidTuneInfoEZ& getInfo () const						{	return info;			}
	[[ nodiscard ]] const ChipProfileSelector::settings& getChipSettings () const	{	return chipSettings;	}

	// The models and the clock the selected song needs
	void applyTo ( SidConfig& config ) const;

	[[ nodiscard ]] SidTune& getTune ()				{	return tune;	}
	[[ nodiscard ]] const SidTune& getTune () const	{	return tune;	}

private:
	bool finishLoad ();
	void resolveChipProfile ( const SidTuneInfo& tuneInfo );

	std::shared_ptr<const SharedPlayerConfig>	sharedConfig;

	SidTune							tune;
	SidTuneInfoEZ					info;
	OverrideSelector::overrides		tuneOverride;
	ChipProfileSelector::settings	chipSettings;
};
//-----------------------------------------------------------------------------

}
