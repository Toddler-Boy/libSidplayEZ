#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2024 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2004, 2010 Dag Lem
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

#include "FilterModelConfig.h"

namespace libUltraSID::sid
{

class FilterModelConfig8580 final : public FilterModelConfig
{
public:
	// The C64's power supplies are slightly out of spec
	static constexpr auto	voltageSkew = 1.01;

	// Made from the 5 V supply by a voltage divider
	static constexpr auto	Vref = 4.75 * voltageSkew;

	FilterModelConfig8580 ();

	// The DC of a voice, which doesn't depend on its envelope
	[[ nodiscard ]] int getVoiceDc () const noexcept	{	return filterInputDc[ 1 ];	}

	// Of all that goes into the filter, by the routing bits in $D417
	[[ nodiscard ]] sidinline int getFilterInputDc ( const int routing ) const noexcept	{	return filterInputDc[ routing ];	}

private:
	int	filterInputDc[ 16 ];
};
//-----------------------------------------------------------------------------

}
