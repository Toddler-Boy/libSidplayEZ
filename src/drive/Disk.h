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

#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace libUltra64::drive
{

// A disk from a file, as the bits or bytes on its surface. What gets written to it can go back into the file
class Disk
{
public:
	// What it takes to read it
	enum class Kind : uint8_t
	{
		singleSided,	// 1541 or 1571
		doubleSided,	// 1571
		threeInch,		// 1581
	};

	struct Loaded;

	bool	isWriteProtected = false;

	virtual ~Disk () = default;

	// .d64, .g64, .d71, .g71 and .d81
	[[ nodiscard ]] static Loaded load ( std::span<const uint8_t> content );

	[[ nodiscard ]] virtual Kind getKind () const noexcept = 0;

	// From the directory's header, it has up to 16 characters
	[[ nodiscard ]] virtual std::string getName () const = 0;

	// Something was written since the last save ()
	[[ nodiscard ]] virtual bool hasChanged () const noexcept = 0;

	/**
	* Only the changed tracks are different from the loaded file. What the file has no room for gets lost, like copy
	* protections in a .d64
	*
	* @return the new content of the file
	*/
	[[ nodiscard ]] virtual std::span<const uint8_t> save () = 0;

protected:
	// Up to the padding
	[[ nodiscard ]] static std::string toText ( std::span<const uint8_t> name );
};
//-----------------------------------------------------------------------------

struct Disk::Loaded final
{
	std::unique_ptr<Disk>	disk;		// nullptr = there's an error
	std::string				error;
};
//-----------------------------------------------------------------------------

}
