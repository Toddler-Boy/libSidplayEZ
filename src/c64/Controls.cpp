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

#include "Controls.h"

#include <algorithm>

namespace libUltra64::c64
{

void Controls::setKey ( const Key key, const bool isPressed ) noexcept
{
	auto&		line = keys[ size_t ( key ) >> 4 ];
	const auto	bit = 1 << ( uint8_t ( key ) & 0x0F );

	line = uint8_t ( isPressed ? line | bit : line & ~bit );

	updateUse ();
}
//-----------------------------------------------------------------------------

void Controls::setJoystick ( const int port, const uint8_t pressed ) noexcept
{
	joysticks[ size_t ( port - 1 ) ] = pressed;

	updateUse ();
}
//-----------------------------------------------------------------------------

void Controls::updateUse () noexcept
{
	inUse = std::ranges::any_of ( keys, [] ( const uint8_t line ) { return line != 0; } ) || joysticks[ 0 ] || joysticks[ 1 ];
}
//-----------------------------------------------------------------------------

Controls::Ports Controls::apply ( Ports ports ) const noexcept
{
	ports.a &= uint8_t ( ~joysticks[ 1 ] );
	ports.b &= uint8_t ( ~joysticks[ 0 ] );

	// Three pressed keys can pull down a line that only has a connection through the others, so until
	// nothing changes anymore
	for ( auto isStable = false; ! isStable; )
	{
		const auto	before = ports;

		for ( auto line = 0; line < 8; ++line )
		{
			const auto	pressed = keys[ size_t ( line ) ];

			if ( ! ( ports.a >> line & 1 ) )
				ports.b &= uint8_t ( ~pressed );
			else if ( pressed & ~ports.b )
				ports.a &= uint8_t ( ~( 1 << line ) );
		}

		isStable = ports.a == before.a && ports.b == before.b;
	}

	return ports;
}
//-----------------------------------------------------------------------------

}
