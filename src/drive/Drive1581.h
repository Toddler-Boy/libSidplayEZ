#pragma once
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

#include <array>
#include <cstdint>
#include <span>

#include "../c64/cia/Cia.h"
#include "Drive.h"
#include "FloppyController.h"

namespace libUltra64::drive
{

// The 3 1/2 inch drive, always at 2 MHz. The CIA has the bus and the signals of the mechanism
class Drive1581 final : public Drive
{
public:
	static constexpr auto	romSize = size_t ( 0x8000 );

	explicit Drive1581 ( std::span<const uint8_t> rom );

private:
	class Memory final : public c64::CpuMemory
	{
	public:
		explicit Memory ( Drive1581& _drive ) noexcept : drive ( _drive )	{}

		// Everything the CPU reads directly
		void map () noexcept;
		void reset () noexcept		{	ram.fill ( 0 );	}

		[[ nodiscard ]] uint8_t readRam ( const size_t address ) const noexcept	{	return ram[ address ];	}

	private:
		static constexpr auto	ramSize = 0x2000;

		Drive1581&	drive;

		std::array<uint8_t, ramSize>	ram;

		[[ nodiscard ]] uint8_t readOther ( uint16_t address ) noexcept override;
		void writeOther ( uint16_t address, uint8_t value ) noexcept override;
	};

	class CiaConnection final : public c64::Cia::Connection
	{
	public:
		explicit CiaConnection ( Drive1581& _drive ) noexcept : drive ( _drive )	{}

		[[ nodiscard ]] Ports readPorts ( Ports outputs ) noexcept override;
		void writePortA ( Ports outputs, bool isByDirection ) noexcept override;
		void writePortB ( const Ports outputs ) noexcept override		{	drive.setBusPins ( outputs.b );	}
		void setIrq ( const bool isActive ) noexcept override			{	drive.setIrq ( isActive, 0 );	}

	private:
		Drive1581&	drive;
	};

	class Head final : public FloppyController::Head
	{
	public:
		explicit Head ( Drive1581& _drive ) noexcept : drive ( _drive )	{}

		// It has a sensor for the first track, so it never hits the stop
		void moved ( const event_clock_t cycle, const bool isInwards ) noexcept override
		{
			constexpr auto	lastTrack = 79.0f;

			drive.reportHead ( cycle, isInwards, false, float ( drive.controller.getHeadTrack () ) / lastTrack );
		}

	private:
		Drive1581&	drive;
	};

	Memory				memory;
	Head				head { *this };
	CiaConnection		ciaConnection { *this };
	c64::Cia			cia { eventScheduler, ciaConnection };
	FloppyController	controller { eventScheduler, FloppyController::Model::wd1772, &head };

	// Drive
	void resetChips () noexcept override;
	void diskChanged ( Disk* newDisk, bool isAtOnce ) noexcept override;
	[[ nodiscard ]] Lines toLines ( uint8_t pins ) const noexcept override;
	void attentionChanged ( bool isHigh ) noexcept override;
	[[ nodiscard ]] bool isMotorOn () const noexcept override	{	return controller.isMotorOn ();	}
	[[ nodiscard ]] float getTrack () const noexcept override	{	return float ( controller.getHeadTrack () + 1 );	}
	[[ nodiscard ]] bool hasError () const noexcept override	{	return ( memory.readRam ( 0x79 ) & 0x20 ) != 0;	}
};
//-----------------------------------------------------------------------------

}
