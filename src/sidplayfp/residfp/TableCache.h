#pragma once

#include <algorithm>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace reSIDfp
{

/**
* Shares calculated tables between all chips and players, most tunes need the same few
*/
template <typename Key, typename Table, size_t maxTables = 16>
class TableCache final
{
public:
	/**
	* @param build returns the table as a shared_ptr if there's none for the key yet
	*/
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

} // namespace reSIDfp
