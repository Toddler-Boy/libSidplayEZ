#pragma once
/*
* This file is part of libUltra64
*
* Copyright 2025-2026 Michael Hartmann
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation; either version 2 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program; if not, write to the Free Software
* Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
*/

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../sid/Settings.h"
#include "profiles/SharedConfig.h"
#include "tune/Tune.h"

namespace libUltra64::player
{

/**
* Loads a tune and works out everything its file and our databases say about it. There's no C64
* involved, so it's quick
*/
class TuneResolver final
{
public:
	void setSharedConfig ( std::shared_ptr<const profiles::SharedConfig> config )		{	sharedConfig = std::move ( config );	}
	[[ nodiscard ]] const std::shared_ptr<const profiles::SharedConfig>& getSharedConfig () const	{	return sharedConfig;	}

	// The second one is for files that are somewhere else, e.g. in an archive
	[[ nodiscard ]] tune::Error load ( const std::string& filename );
	[[ nodiscard ]] tune::Error load ( const std::string& filename, std::vector<uint8_t> file );

	// Counted from 1, 0 = the start song
	bool selectSong ( unsigned song );

	// Complete once a song is selected
	[[ nodiscard ]] const tune::Info& getInfo () const noexcept				{	return info;			}
	[[ nodiscard ]] const sid::Settings& getChipSettings () const noexcept	{	return chipSettings;	}
	[[ nodiscard ]] const tune::Tune& getTune () const noexcept				{	return tune;			}

private:
	std::shared_ptr<const profiles::SharedConfig>	sharedConfig;

	tune::Tune		tune;
	tune::Info		info;
	sid::Settings	chipSettings;

	std::string		path;	// in the collection
	profiles::TuneOverrides::Override	known;

	tune::Error finishLoad ( tune::Error error );
	void resolveModels ();
	void resolveChipProfile ();
	void resolveAudio ();
};
//-----------------------------------------------------------------------------

}
