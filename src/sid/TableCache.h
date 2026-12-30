#pragma once
/*
* This file is part of libUltraSID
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

#include <algorithm>
#include <cstddef>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace libUltraSID::sid
{

// Shares calculated tables between all chips and players, most tunes need the same few
template <typename Key, typename Table, size_t maxTables = 16>
class TableCache final
{
public:
	// build () returns the table as a shared_ptr, it's only called if there's none for the key yet
	template <typename Fn>
	[[ nodiscard ]] std::shared_ptr<const Table> get ( const Key& key, Fn&& build )
	{
		const std::lock_guard	guard ( lock );

		if ( const auto it = std::ranges::find ( tables, key, &Entry::first ); it != tables.end () )
			return it->second;

		// Live changes of a setting would fill it up otherwise. Tables in use stay alive without it
		if ( tables.size () == maxTables )
			tables.erase ( tables.begin () );

		return tables.emplace_back ( key, build () ).second;
	}

private:
	using Entry = std::pair<Key, std::shared_ptr<const Table>>;

	std::mutex			lock;
	std::vector<Entry>	tables;
};
//-----------------------------------------------------------------------------

}
