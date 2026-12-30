/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2022 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000-2001 Simon White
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

#include "Chip.h"

#include <algorithm>

#include "ChipEmulation.h"

namespace libUltraSID::sid
{

std::unique_ptr<Chip> Chip::create ( const Model model, const bool hasFilter, EventScheduler& scheduler )
{
	if ( model == Model::mos6581 )
	{
		if ( hasFilter )
			return std::make_unique<ChipEmulation<Filter6581<true>>> ( scheduler );

		return std::make_unique<ChipEmulation<Filter6581<false>>> ( scheduler );
	}

	if ( hasFilter )
		return std::make_unique<ChipEmulation<Filter8580<true>>> ( scheduler );

	return std::make_unique<ChipEmulation<Filter8580<false>>> ( scheduler );
}
//-----------------------------------------------------------------------------

void Chip::removeSamples ( const int count ) noexcept
{
	std::copy ( samples.begin () + count, samples.begin () + numSamples, samples.begin () );
	std::copy ( digiSamples.begin () + count, digiSamples.begin () + numSamples, digiSamples.begin () );

	numSamples -= count;
}
//-----------------------------------------------------------------------------

}
