#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2019 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2000 Simon White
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

#include "../../config.h"

namespace libUltraSID::c64
{

// The status register
class Flags final
{
public:
	sidinline void reset () noexcept	{	C = Z = I = D = V = N = false;	}

	// N and Z show what the last result was like
	sidinline void setNZ ( const uint8_t result ) noexcept
	{
		Z = result == 0;
		N = result & 0x80;
	}

	[[ nodiscard ]] sidinline uint8_t get () const noexcept
	{
		uint8_t	sr = 0;

		if ( C )	sr |= 0x01;
		if ( Z )	sr |= 0x02;
		if ( I )	sr |= 0x04;
		if ( D )	sr |= 0x08;
		if ( V )	sr |= 0x40;
		if ( N )	sr |= 0x80;

		return sr;
	}

	sidinline void set ( const uint8_t sr ) noexcept
	{
		C = sr & 0x01;
		Z = sr & 0x02;
		I = sr & 0x04;
		D = sr & 0x08;
		V = sr & 0x40;
		N = sr & 0x80;
	}

	[[ nodiscard ]] sidinline bool getC () const noexcept	{	return C;	}
	[[ nodiscard ]] sidinline bool getZ () const noexcept	{	return Z;	}
	[[ nodiscard ]] sidinline bool getI () const noexcept	{	return I;	}
	[[ nodiscard ]] sidinline bool getD () const noexcept	{	return D;	}
	[[ nodiscard ]] sidinline bool getV () const noexcept	{	return V;	}
	[[ nodiscard ]] sidinline bool getN () const noexcept	{	return N;	}

	sidinline void setC ( const bool state ) noexcept	{	C = state;	}
	sidinline void setZ ( const bool state ) noexcept	{	Z = state;	}
	sidinline void setI ( const bool state ) noexcept	{	I = state;	}
	sidinline void setD ( const bool state ) noexcept	{	D = state;	}
	sidinline void setV ( const bool state ) noexcept	{	V = state;	}
	sidinline void setN ( const bool state ) noexcept	{	N = state;	}

private:
	bool	C = false;	// carry
	bool	Z = false;	// zero
	bool	I = false;	// no IRQs
	bool	D = false;	// decimal
	bool	V = false;	// overflow
	bool	N = false;	// negative
};
//-----------------------------------------------------------------------------

}
