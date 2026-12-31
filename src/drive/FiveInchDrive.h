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
#include "Mechanism.h"
#include "Via.h"

namespace libUltra64::drive
{

/**
* The 1541, and the 1571 that starts as one. That one also has a second head, can run at 2 MHz, and has two more chips:
* a CIA for a faster bus the C64 doesn't have, and a floppy controller for disks of other computers
*/
class FiveInchDrive final : public Drive
{
public:
	[[ nodiscard ]] static constexpr size_t getRomSize ( const Model model ) noexcept	{	return model == Model::cbm1571 ? 0x8000 : 0x4000;	}

	FiveInchDrive ( Model model, std::span<const uint8_t> rom );

private:
	class Memory final : public c64::CpuMemory
	{
	public:
		explicit Memory ( FiveInchDrive& _drive ) noexcept : drive ( _drive )	{}

		// Everything the CPU reads directly
		void map () noexcept;
		void reset () noexcept		{	ram.fill ( 0 );	}

		[[ nodiscard ]] uint8_t readRam ( const size_t address ) const noexcept	{	return ram[ address ];	}

	private:
		static constexpr auto	ramSize = 0x800;

		FiveInchDrive&	drive;

		std::array<uint8_t, ramSize>	ram;

		[[ nodiscard ]] uint8_t readOther ( uint16_t address ) noexcept override;
		void writeOther ( uint16_t address, uint8_t value ) noexcept override;
	};

	// VIA 1 has the serial bus, and in a 1571 a few switches
	class BusConnection final : public Via::Connection
	{
	public:
		explicit BusConnection ( FiveInchDrive& _drive ) noexcept : drive ( _drive )	{}

		[[ nodiscard ]] uint8_t readPortA () noexcept override;
		[[ nodiscard ]] uint8_t readPortB () noexcept override;
		void writePortA ( uint8_t pins ) noexcept override;
		void writePortB ( const uint8_t pins ) noexcept override				{	drive.setBusPins ( pins );	}
		void setCa2 ( bool ) noexcept override									{}
		void setCb2 ( bool ) noexcept override									{}
		void setIrq ( const bool isActive, const int cyclesAgo ) noexcept override	{	drive.setIrq ( isActive, cyclesAgo );	}

	private:
		FiveInchDrive&	drive;
	};

	// VIA 2 has the disk
	class DiskConnection final : public Via::Connection
	{
	public:
		explicit DiskConnection ( FiveInchDrive& _drive ) noexcept : drive ( _drive )	{}

		[[ nodiscard ]] uint8_t readPortA () noexcept override					{	return drive.mechanism.readByte ();	}
		[[ nodiscard ]] uint8_t readPortB () noexcept override;
		void writePortA ( const uint8_t pins ) noexcept override				{	drive.mechanism.setWriteByte ( pins );	}
		void writePortB ( uint8_t pins ) noexcept override;
		void setCa2 ( const bool isHigh ) noexcept override						{	drive.mechanism.setByteReadyEnabled ( isHigh );	}
		void setCb2 ( const bool isHigh ) noexcept override						{	drive.mechanism.setWriting ( ! isHigh );	}
		void setIrq ( const bool isActive, const int cyclesAgo ) noexcept override	{	drive.setIrq ( isActive, cyclesAgo );	}

	private:
		FiveInchDrive&	drive;
	};

	// Nothing is connected to the CIA's ports
	class CiaConnection final : public c64::Cia::Connection
	{
	public:
		explicit CiaConnection ( FiveInchDrive& _drive ) noexcept : drive ( _drive )	{}

		[[ nodiscard ]] Ports readPorts ( const Ports outputs ) noexcept override	{	return outputs;	}
		void writePortA ( Ports, bool ) noexcept override							{}
		void writePortB ( Ports ) noexcept override									{}
		void setIrq ( const bool isActive ) noexcept override						{	drive.setIrq ( isActive, 0 );	}

	private:
		FiveInchDrive&	drive;
	};

	const bool			is1571;

	Memory				memory;
	BusConnection		busConnection { *this };
	DiskConnection		diskConnection { *this };
	CiaConnection		ciaConnection { *this };

	Via					via1 { eventScheduler, busConnection };
	Via					via2 { eventScheduler, diskConnection };
	Mechanism			mechanism { eventScheduler, cpu };

	c64::Cia			cia { eventScheduler, ciaConnection };
	FloppyController	controller { eventScheduler, FloppyController::Model::wd1770 };

	// Drive
	void resetChips () noexcept override;
	void diskChanged ( Disk* newDisk, bool isAtOnce ) noexcept override;
	[[ nodiscard ]] Lines toLines ( uint8_t pins ) const noexcept override;
	void attentionChanged ( bool isHigh ) noexcept override;
	[[ nodiscard ]] bool isMotorOn () const noexcept override	{	return mechanism.isMotorOn ();	}
	[[ nodiscard ]] float getTrack () const noexcept override;
	[[ nodiscard ]] bool hasError () const noexcept override	{	return memory.readRam ( 0x026D ) != 0;	}
};
//-----------------------------------------------------------------------------

}
