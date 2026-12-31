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

#include "CartridgeFile.h"

#include <algorithm>
#include <string_view>

namespace libUltra64::c64
{

// All numbers in these files start with the high byte
[[ nodiscard ]] static size_t readNumber ( const std::span<const uint8_t> bytes ) noexcept
{
	auto	value = size_t ( 0 );

	for ( const auto byte : bytes )
		value = value << 8 | byte;

	return value;
}
//-----------------------------------------------------------------------------

std::string CartridgeFile::load ( std::span<const uint8_t> content )
{
	constexpr std::string_view	magic = "C64 CARTRIDGE   ";
	constexpr std::string_view	chipMagic = "CHIP";

	constexpr auto	headerSize = size_t ( 0x40 );
	constexpr auto	chipHeaderSize = size_t ( 0x10 );
	constexpr auto	nameSize = size_t ( 32 );
	constexpr auto	maxChipSize = size_t ( 0x4000 );

	*this = {};

	if ( content.size () < headerSize || ! std::ranges::equal ( content.first ( magic.size () ), magic ) )
		return "This isn't a cartridge file";

	type = uint16_t ( readNumber ( content.subspan ( 0x16, 2 ) ) );
	variant = content[ 0x1A ];

	const auto	text = content.subspan ( 0x20, nameSize );
	name.assign ( text.begin (), std::ranges::find ( text, 0 ) );

	// Some files have a wrong size in there, it's never less than this
	const auto	firstChip = std::max ( readNumber ( content.subspan ( 0x10, 4 ) ), headerSize );

	if ( firstChip >= content.size () )
		return "The cartridge file is empty";

	content = content.subspan ( firstChip );

	while ( content.size () >= chipHeaderSize && std::ranges::equal ( content.first ( chipMagic.size () ), chipMagic ) )
	{
		Chip	chip;
		chip.bank = uint16_t ( readNumber ( content.subspan ( 0x0A, 2 ) ) );
		chip.address = uint16_t ( readNumber ( content.subspan ( 0x0C, 2 ) ) );

		const auto	size = readNumber ( content.subspan ( 0x0E, 2 ) );
		const auto	bytes = content.subspan ( chipHeaderSize );

		if ( size > maxChipSize )
			return "The cartridge file has a chip that's too large";

		if ( size > bytes.size () )
			return "The cartridge file is too short";

		chip.bytes.assign ( bytes.begin (), bytes.begin () + ptrdiff_t ( size ) );

		if ( size )
			chips.push_back ( std::move ( chip ) );

		content = bytes.subspan ( size );
	}

	return chips.empty () ? "The cartridge file is empty" : "";
}
//-----------------------------------------------------------------------------

}
