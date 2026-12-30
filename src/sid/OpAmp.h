#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2011-2023 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2007-2010 Antti Lankila
* Copyright 2004, 2010 Dag Lem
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

#include <cmath>
#include <span>

#include "../config.h"
#include "Spline.h"

namespace libUltraSID::sid
{

/*
* The output voltage of the SID's inverting gain and summer circuits, found with a combination of
* Newton-Raphson and bisection
*
*               +---R2--+
*               |       |
*     vi ---R1--o--[A>--o-- vo
*               vx
*
* Kirchhoff's current law:
*
*     IR1f + IR2r = 0
*
* With the triode mode transistor model K*W/L*(Vgst^2 - Vgdt^2) for the currents, and n as the
* ratio between R1 and R2:
*
*     n*((Vddt - vx)^2 - (Vddt - vi)^2) + (Vddt - vx)^2 - (Vddt - vo)^2 = 0
*
* So we need the root of
*
*     f = (n + 1)*(Vddt - vx)^2 - n*(Vddt - vi)^2 - (Vddt - vo)^2
*
* With
*
*     a = n + 1
*     b = Vddt
*     c = n*(Vddt - vi)^2
*
* f and its derivative are
*
*     f = a*(b - vx)^2 - c - (b - vo)^2
*     df = 2*((b - vo)*dvo - a*(b - vx))
*/
class OpAmp final
{
public:
	// transfer = the measured output voltages for a number of input voltages
	OpAmp ( const std::span<const Spline::Point> transfer, const double _Vddt, const double _vmin, const double _vmax )
		: Vddt ( _Vddt )
		, vmin ( _vmin )
		, vmax ( _vmax )
		, transferCurve ( transfer )
	{
	}

	// Call it before a new run of input voltages, every solution is the first guess for the next one
	void reset () noexcept	{	x = vmin;	}

	// n = the ratio between R1 and R2, vi = input voltage. Returns the output voltage
	[[ nodiscard ]] sidinline double solve ( const double n, const double vi ) noexcept
	{
		constexpr auto	epsilon = 1e-8;

		// The root is between these two: f is decreasing, so f(ak) > 0 and f(bk) < 0
		auto	ak = vmin;
		auto	bk = vmax;

		const auto	a = n + 1.0;
		const auto	b = Vddt;
		const auto	b_vi = b > vi ? b - vi : 0.0;
		const auto	c = n * ( b_vi * b_vi );

		for ( ;; )
		{
			const auto	xk = x;

			const auto	[ vo, dvo ] = transferCurve.evaluate ( x );

			const auto	b_vx = b > x ? b - x : 0.0;
			const auto	b_vo = b > vo ? b - vo : 0.0;

			const auto	f = a * ( b_vx * b_vx ) - c - ( b_vo * b_vo );
			const auto	df = 2.0 * ( b_vo * dvo - a * b_vx );

			// Newton-Raphson
			x -= f / df;

			if ( std::fabs ( x - xk ) < epsilon ) [[ unlikely ]]
				return transferCurve.evaluate ( x ).value;

			if ( f < 0.0 )
				bk = xk;
			else
				ak = xk;

			// Bisection when it has left the range (Dekker's method)
			if ( x <= ak || x >= bk ) [[ unlikely ]]
				x = ( ak + bk ) * 0.5;
		}
	}

private:
	double	x = 0.0;

	const double	Vddt;
	const double	vmin;
	const double	vmax;

	const Spline	transferCurve;
};
//-----------------------------------------------------------------------------

}
