/*
* This file is part of libUltra64, based on VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Andreas Boose, VICE Project
* Copyright Ettore Perazzoli, VICE Project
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

#include "Drive.h"

#include <algorithm>
#include <utility>

#include "Drive1581.h"
#include "FiveInchDrive.h"

namespace libUltra64::drive
{

std::unique_ptr<Drive> Drive::create ( const Model model, const std::span<const uint8_t> rom )
{
	if ( model == Model::cbm1581 )
		return rom.size () == Drive1581::romSize ? std::make_unique<Drive1581> ( rom ) : nullptr;

	return rom.size () == FiveInchDrive::getRomSize ( model ) ? std::make_unique<FiveInchDrive> ( model, rom ) : nullptr;
}
//-----------------------------------------------------------------------------

bool Drive::fits ( const Model model, const Disk::Kind kind ) noexcept
{
	switch ( kind )
	{
		case Disk::Kind::singleSided:	return model != Model::cbm1581;
		case Disk::Kind::doubleSided:	return model == Model::cbm1571;
		case Disk::Kind::threeInch:		return model == Model::cbm1581;
	}

	return false;
}
//-----------------------------------------------------------------------------

Drive::Drive ( const Model _model, c64::CpuMemory& memory, const std::span<const uint8_t> _rom )
	: model ( _model )
	, rom ( _rom.begin (), _rom.end () )
	, cpu ( eventScheduler, memory )
	, busPins ( 1 )
{
}
//-----------------------------------------------------------------------------

void Drive::reset ( const event_clock_t ticks, const bool newIsAttention ) noexcept
{
	setLed ( false, false );
	isLedBlinking = false;

	eventScheduler.reset ();
	idle ();

	isAttention = newIsAttention;

	ticksPerCycle = 2;
	firstCycle = 0;
	firstTicks = startTicks = endTicks = ticks;

	busPins.assign ( 1, { ticks } );

	resetChips ();
	numIrqs = 0;
	cpu.reset ();
}
//-----------------------------------------------------------------------------

void Drive::idle () noexcept
{
	constexpr auto	cycles = 1'000'000u;

	eventScheduler.schedule ( idleEvent, cycles, EVENT_CLOCK_PHI1 );
}
//-----------------------------------------------------------------------------

std::unique_ptr<Disk> Drive::changeDisk ( std::unique_ptr<Disk> newDisk ) noexcept
{
	diskChanged ( newDisk.get (), endTicks == startTicks );

	return std::exchange ( disk, std::move ( newDisk ) );
}
//-----------------------------------------------------------------------------

void Drive::runUntil ( const event_clock_t ticks ) noexcept
{
	if ( ticks <= endTicks )
		return;

	endTicks = ticks;

	if ( const auto cycles = toCycle ( ticks ) - eventScheduler.getTime ( EVENT_CLOCK_PHI1 ); cycles > 0 )
		eventScheduler.run ( unsigned ( cycles ) );
}
//-----------------------------------------------------------------------------

void Drive::setSpeed ( const int megahertz ) noexcept
{
	constexpr auto	maxMegahertz = ticksPerSecond / 1'000'000;

	const auto	newTicksPerCycle = maxMegahertz / megahertz;

	if ( newTicksPerCycle == ticksPerCycle )
		return;

	const auto	isRunning = endTicks != startTicks;
	const auto	cycle = isRunning ? eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) + 1 : 0;

	firstTicks = toTicks ( cycle );
	firstCycle = cycle;
	ticksPerCycle = newTicksPerCycle;

	if ( isRunning )
		eventScheduler.setRunEnd ( std::max ( toCycle ( endTicks ), cycle ) );
}
//-----------------------------------------------------------------------------

void Drive::setAttention ( const bool isHigh ) noexcept
{
	if ( isHigh == isAttention )
		return;

	isAttention = isHigh;
	attentionChanged ( isHigh );
}
//-----------------------------------------------------------------------------

event_clock_t Drive::getPortTicks () const noexcept
{
	return endTicks == startTicks ? startTicks : toTicks ( eventScheduler.getTime ( EVENT_CLOCK_PHI2 ) + 1 );
}
//-----------------------------------------------------------------------------

void Drive::setBusPins ( const uint8_t pins ) noexcept
{
	if ( busPins.back ().pins != pins )
		busPins.push_back ( { getPortTicks (), pins } );
}
//-----------------------------------------------------------------------------

void Drive::setLed ( const bool isOn, const bool isBlinking ) noexcept
{
	if ( isOn == isLedOn )
		return;

	const auto	now = getPortTicks ();

	if ( isLedOn )
		ledTicks += now - ledStart;
	else
		isLedBlinking = isBlinking;

	isLedOn = isOn;
	ledStart = now;
}
//-----------------------------------------------------------------------------

void Drive::reportHead ( const event_clock_t cycle, const bool isInwards, const bool hasHitStop, const float depth ) noexcept
{
	if ( headListener )
		headListener->headMoved ( toTicks ( cycle ), isInwards, hasHitStop, std::min ( depth, 1.0f ) );
}
//-----------------------------------------------------------------------------

Drive::Status Drive::getStatus () const noexcept
{
	return { .isMotorOn = isMotorOn (), .track = getTrack (), .ticks = endTicks, .ledTicks = ledTicks + ( isLedOn ? std::max<event_clock_t> ( endTicks - ledStart, 0 ) : 0 ), .isError = isLedBlinking && hasError () };
}
//-----------------------------------------------------------------------------

Drive::Lines Drive::getLinesAt ( const event_clock_t ticks ) const noexcept
{
	auto	last = busPins.rbegin ();

	while ( last->ticks > ticks && std::next ( last ) != busPins.rend () )
		++last;

	return toLines ( last->pins );
}
//-----------------------------------------------------------------------------

void Drive::forgetOldLines () noexcept
{
	busPins.erase ( busPins.begin (), busPins.end () - 1 );
}
//-----------------------------------------------------------------------------

void Drive::setIrq ( const bool isActive, const int cyclesAgo ) noexcept
{
	if ( isActive )
	{
		if ( numIrqs++ == 0 )
			cpu.triggerIrq ( cyclesAgo );
	}
	else if ( --numIrqs == 0 )
	{
		cpu.clearIrq ();
	}
}
//-----------------------------------------------------------------------------

}
