#pragma once
/*
* This file is part of libUltraSID, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2012-2014 Leandro Nini <drfiemost@users.sourceforge.net>
* Copyright 2009 Antti Lankila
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

#include "Event.h"

namespace libUltraSID
{

// An event that calls a member function
template <typename Owner>
class EventCallback final : public Event
{
public:
	using Callback = void ( Owner::* ) ();

	EventCallback ( Owner& _owner, const Callback _callback ) noexcept : owner ( _owner ), callback ( _callback )	{}

private:
	Owner&			owner;
	const Callback	callback;

	void event () noexcept override	{	( owner.*callback ) ();	}
};
//-----------------------------------------------------------------------------

// The same with a function that's known when compiling, so it can be inlined
template <typename Owner, void ( Owner::*callback ) ()>
class FastEventCallback final : public Event
{
public:
	explicit FastEventCallback ( Owner& _owner ) noexcept : owner ( _owner )	{}

private:
	Owner&	owner;

	void event () noexcept override	{	( owner.*callback ) ();	}
};
//-----------------------------------------------------------------------------

}
