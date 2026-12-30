/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2015 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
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

#include "Spline.h"

#include <cassert>
#include <limits>

namespace libUltraSID::sid
{

Spline::Spline ( const std::span<const Point> points )
	: segments ( points.size () )
	, current ( segments.data () )
{
	assert ( points.size () > 2 );

	const auto	numSegments = points.size () - 1;

	std::vector<double>	widths ( numSegments );
	std::vector<double>	slopes ( numSegments );

	for ( auto i = size_t ( 0 ); i < numSegments; ++i )
	{
		assert ( points[ i ].x < points[ i + 1 ].x );

		const auto	dx = points[ i + 1 ].x - points[ i ].x;
		const auto	dy = points[ i + 1 ].y - points[ i ].y;

		widths[ i ] = dx;
		slopes[ i ] = dy / dx;
	}

	// c is the slope at a point, 0 where the curve turns around so it can't overshoot there
	segments[ 0 ].c = slopes[ 0 ];

	for ( auto i = size_t ( 1 ); i < numSegments; ++i )
	{
		const auto	slope = slopes[ i - 1 ];
		const auto	nextSlope = slopes[ i ];

		if ( slope * nextSlope <= 0 )
		{
			segments[ i ].c = 0.0;
		}
		else
		{
			const auto	dx = widths[ i - 1 ];
			const auto	nextDx = widths[ i ];
			const auto	common = dx + nextDx;

			segments[ i ].c = 3.0 * common / ( ( common + nextDx ) / slope + ( common + dx ) / nextSlope );
		}
	}

	segments[ numSegments ].c = slopes[ numSegments - 1 ];

	for ( auto i = size_t ( 0 ); i < numSegments; ++i )
	{
		segments[ i ].x1 = points[ i ].x;
		segments[ i ].x2 = points[ i + 1 ].x;
		segments[ i ].d = points[ i ].y;

		const auto	c = segments[ i ].c;
		const auto	slope = slopes[ i ];
		const auto	invDx = 1.0 / widths[ i ];
		const auto	common = c + segments[ i + 1 ].c - slope - slope;

		segments[ i ].b = ( slope - c - common ) * invDx;
		segments[ i ].a = common * invDx * invDx;
	}

	segments[ numSegments - 1 ].x2 = std::numeric_limits<double>::max ();
}
//-----------------------------------------------------------------------------

Spline::Result Spline::evaluate ( const double x ) const noexcept
{
	if ( x < current->x1 || x > current->x2 )
	{
		for ( const auto& segment : segments )
		{
			if ( x <= segment.x2 )
			{
				current = &segment;
				break;
			}
		}
	}

	const auto	dx = x - current->x1;

	return
	{
		( ( current->a * dx + current->b ) * dx + current->c ) * dx + current->d,
		( 3.0 * current->a * dx + 2.0 * current->b ) * dx + current->c
	};
}
//-----------------------------------------------------------------------------

}
