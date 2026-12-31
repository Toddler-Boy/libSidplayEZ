#pragma once
/*
* This file is part of libUltra64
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

namespace libUltra64::c64
{

// What's in the tape port. It makes its own events, and Machine::pulseTape () is its signal to the C64
class TapeDevice
{
public:
	/**
	* @param clockFrequency of the C64
	*/
	virtual void setClockFrequency ( double clockFrequency ) noexcept = 0;

	// Time is about to start at zero again, and no event can stay
	virtual void reset () noexcept = 0;

	virtual void setMotor ( bool isOn ) noexcept = 0;
	virtual void setWriteLine ( bool isHigh ) noexcept = 0;

	// That's all the C64 knows about the buttons
	[[ nodiscard ]] virtual bool isButtonDown () const noexcept = 0;

protected:
	~TapeDevice () = default;
};
//-----------------------------------------------------------------------------

}
