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

#include <cerrno>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace libUltra64::player
{

// A CSV file with the names of its columns in the first line. Lines starting with # are comments
class TinyCSV final
{
public:
	// Returns the number of rows
	[[ nodiscard ]] int parse ( const std::string& csv );

	// The default is for cells that are empty or missing, and for numbers that can't be read
	[[ nodiscard ]] std::string get ( int row, const std::string& column, const char* defaultValue = "" ) const;

	template <typename T>
	[[ nodiscard ]] T get ( int row, const std::string& column, T defaultValue = {} ) const;

	// Names the first cell that isn't a number but should be one, empty = none
	[[ nodiscard ]] const std::string& getError () const noexcept	{	return error;	}

private:
	mutable std::string	error;

	std::vector<std::unordered_map<std::string, std::string>>	rows;	// by the column's name, without the empty cells

	// Where the rows come from, for the error text
	std::vector<std::string>	rawLines;
	std::vector<int>			lineNumbers;

	// nullptr = empty or missing
	[[ nodiscard ]] const std::string* findCell ( int row, const std::string& column ) const;

	void reportBadNumber ( int row, const std::string& column, const std::string& cell ) const;
};
//-----------------------------------------------------------------------------

template <typename T>
inline T TinyCSV::get ( const int row, const std::string& column, const T defaultValue ) const
{
	static_assert ( std::is_same_v<T, int> || std::is_same_v<T, double>, "Unsupported type" );

	const auto	cell = findCell ( row, column );
	if ( ! cell )
		return defaultValue;

	const auto	text = cell->c_str ();
	char*		end = nullptr;
	errno = 0;

	if constexpr ( std::is_same_v<T, int> )
	{
		const auto	value = std::strtol ( text, &end, 10 );

		if ( end != text && end == text + cell->size () && errno == 0 && std::in_range<int> ( value ) )
			return int ( value );
	}
	else
	{
		const auto	value = std::strtod ( text, &end );

		if ( end != text && end == text + cell->size () && errno == 0 )
			return value;
	}

	reportBadNumber ( row, column, *cell );
	return defaultValue;
}
//-----------------------------------------------------------------------------

}
