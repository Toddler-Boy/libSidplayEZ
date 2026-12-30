#pragma once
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

#include <span>
#include <vector>

namespace libUltraSID::sid
{

// Monotone cubic interpolation (Fritsch-Carlson), after https://en.wikipedia.org/wiki/Monotone_cubic_interpolation
class Spline final
{
public:
	struct Point final
	{
		double	x;
		double	y;
	};

	struct Result final
	{
		double	value;
		double	slope;
	};

	explicit Spline ( std::span<const Point> points );
	Spline ( const Spline& ) = delete;

	// Goes on with the last segment's curve above the last point
	[[ nodiscard ]] Result evaluate ( double x ) const noexcept;

private:
	// y = a*dx^3 + b*dx^2 + c*dx + d, with dx = x - x1
	struct Segment final
	{
		double	x1;
		double	x2;
		double	a;
		double	b;
		double	c;
		double	d;
	};

	std::vector<Segment>	segments;

	// The next x is most likely in the same one
	mutable const Segment*	current;
};
//-----------------------------------------------------------------------------

}
