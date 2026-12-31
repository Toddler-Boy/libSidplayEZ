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

#include "Disk.h"

#include "GcrDisk.h"
#include "MfmDisk.h"

namespace libUltra64::drive
{

Disk::Loaded Disk::load ( const std::span<const uint8_t> content )
{
	auto make = [ content ]<typename T> ( std::unique_ptr<T> disk ) -> Loaded
	{
		if ( const auto error = disk->load ( content ); ! error.empty () )
			return { nullptr, error };

		return { std::move ( disk ), {} };
	};

	return MfmDisk::isSize ( content.size () ) ? make ( std::make_unique<MfmDisk> () ) : make ( std::make_unique<GcrDisk> () );
}
//-----------------------------------------------------------------------------

std::string Disk::toText ( const std::span<const uint8_t> name )
{
	constexpr uint8_t	padding = 0xA0;

	std::string	text;

	for ( const auto character : name )
	{
		if ( character == padding )
			break;

		text += character >= 0x20 && character < 0x60 ? char ( character ) : character >= 0xC1 && character <= 0xDA ? char ( character - 0x80 ) : ' ';
	}

	return text;
}
//-----------------------------------------------------------------------------

}
