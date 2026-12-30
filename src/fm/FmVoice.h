#pragma once
/*
* This file is part of libUltraSID
*
* Copyright 2026 Michael Hartmann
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

#include <array>
#include <cstdint>

namespace libUltraSID::fm
{

// What a display needs to know about one FM voice, small enough to keep a history of
struct Voice final
{
	uint32_t	phaseStep : 23 = 0;		// per chip sample, 1 << 19 is one cycle
	uint32_t	isDrum : 1 = 0;			// one of the three voices the rhythm section plays on
	uint32_t	volume : 8 = 0;			// envelope and level, 48 dB down to 0

	[[ nodiscard ]] float frequency () const noexcept
	{
		// The colorburst crystal, divided by 72
		constexpr auto	sampleRate = 3'579'545.0f / 72.0f;

		return float ( phaseStep ) * ( sampleRate / float ( 1 << 19 ) );
	}
};

using Voices = std::array<Voice, 9>;
//-----------------------------------------------------------------------------

}
