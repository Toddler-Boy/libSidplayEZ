#pragma once
/*
* This file is part of libUltra64
*
* Copyright 2023-2026 Michael Hartmann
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

namespace libUltra64::c64
{

// Every key connects a line of CIA 1's port A with one of port B: port A in the high digit, port B in the low one
enum class Key : uint8_t
{
	del = 0x00,		returnKey,		cursorRight,	f7,			f1,				f3,			f5,			cursorDown,
	digit3 = 0x10,	w,				a,				digit4,		z,				s,			e,			leftShift,
	digit5 = 0x20,	r,				d,				digit6,		c,				f,			t,			x,
	digit7 = 0x30,	y,				g,				digit8,		b,				h,			u,			v,
	digit9 = 0x40,	i,				j,				digit0,		m,				k,			o,			n,
	plus = 0x50,	p,				l,				minus,		period,			colon,		at,			comma,
	pound = 0x60,	asterisk,		semicolon,		home,		rightShift,		equals,		arrowUp,	slash,
	digit1 = 0x70,	arrowLeft,		control,		digit2,		space,			commodore,	q,			runStop,
};

// These change what the others do
[[ nodiscard ]] constexpr bool isModifier ( const Key key ) noexcept
{
	return key == Key::leftShift || key == Key::rightShift || key == Key::control || key == Key::commodore;
}
//-----------------------------------------------------------------------------

// The keyboard and the joysticks, all on the ports of CIA 1
class Controls final
{
public:
	enum Joystick : uint8_t
	{
		up = 1,
		down = 2,
		left = 4,
		right = 8,
		fire = 16,
	};

	void setKey ( Key key, bool isPressed ) noexcept;

	/**
	* @param port 1 or 2, most games use 2
	* @param pressed any of Joystick, added up
	*/
	void setJoystick ( int port, uint8_t pressed ) noexcept;

	[[ nodiscard ]] bool areUsed () const noexcept	{	return inUse;	}

	// The levels of the lines
	struct Ports final
	{
		uint8_t	a;
		uint8_t	b;
	};

	// What the ports read when the CIA puts these levels on them. A low one always wins
	[[ nodiscard ]] Ports apply ( Ports ports ) const noexcept;

private:
	std::array<uint8_t, 8>	keys = {};			// for each line of port A, a set bit = pressed
	std::array<uint8_t, 2>	joysticks = {};
	bool					inUse = false;

	void updateUse () noexcept;
};
//-----------------------------------------------------------------------------

}
