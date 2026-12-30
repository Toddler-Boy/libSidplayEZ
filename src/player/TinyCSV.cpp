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

#include "TinyCSV.h"

#include <algorithm>
#include <sstream>
#include <utility>

#include "StringUtils.h"

namespace libUltra64::player
{

// Cells can be in quotes, a quote inside of them is doubled
[[ nodiscard ]] static std::vector<std::string> parseLine ( const std::string& line )
{
	std::vector<std::string>	cells;
	std::string					cell;
	auto						isInQuotes = false;

	for ( auto i = size_t ( 0 ); i < line.size (); ++i )
	{
		const auto	c = line[ i ];

		if ( c == '"' )
		{
			if ( isInQuotes && i + 1 < line.size () && line[ i + 1 ] == '"' )
			{
				cell += '"';
				++i;
			}
			else
			{
				isInQuotes = ! isInQuotes;
			}
		}
		else if ( c == ',' && ! isInQuotes )
		{
			cells.push_back ( stringutils::trim ( std::exchange ( cell, {} ) ) );
		}
		else
		{
			cell += c;
		}
	}

	cells.push_back ( stringutils::trim ( cell ) );

	return cells;
}
//-----------------------------------------------------------------------------

int TinyCSV::parse ( const std::string& csv )
{
	rows.clear ();
	rawLines.clear ();
	lineNumbers.clear ();

	error = csv.empty () ? "Empty CSV data" : "";

	std::istringstream			stream ( csv );
	std::vector<std::string>	columns;
	std::string					line;

	// The first line is number 0, as in the tool these files are maintained with
	for ( auto lineNo = 0; std::getline ( stream, line ); ++lineNo )
	{
		if ( ! line.empty () && line.back () == '\r' )
			line.pop_back ();

		if ( line.empty () || line.front () == '#' )
			continue;

		if ( columns.empty () )
		{
			columns = parseLine ( line );
			continue;
		}

		auto	cells = parseLine ( line );
		auto&	row = rows.emplace_back ();

		for ( auto i = size_t ( 0 ); i < std::min ( columns.size (), cells.size () ); ++i )
			if ( ! cells[ i ].empty () )
				row[ columns[ i ] ] = std::move ( cells[ i ] );

		rawLines.push_back ( line );
		lineNumbers.push_back ( lineNo );
	}

	return int ( rows.size () );
}
//-----------------------------------------------------------------------------

const std::string* TinyCSV::findCell ( const int row, const std::string& column ) const
{
	if ( size_t ( row ) >= rows.size () )
		return nullptr;

	const auto&	cells = rows[ size_t ( row ) ];
	const auto	cell = cells.find ( column );

	return cell == cells.end () ? nullptr : &cell->second;
}
//-----------------------------------------------------------------------------

std::string TinyCSV::get ( const int row, const std::string& column, const char* const defaultValue ) const
{
	const auto	cell = findCell ( row, column );

	return cell ? *cell : defaultValue;
}
//-----------------------------------------------------------------------------

void TinyCSV::reportBadNumber ( const int row, const std::string& column, const std::string& cell ) const
{
	if ( ! error.empty () )
		return;

	error = "line " + std::to_string ( lineNumbers[ size_t ( row ) ] ) + ", column '" + column + "' holds '" + cell
			+ "', which is not a number\n" + rawLines[ size_t ( row ) ];
}
//-----------------------------------------------------------------------------

}
