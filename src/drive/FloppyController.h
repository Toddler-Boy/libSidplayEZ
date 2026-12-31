#pragma once
/*
* This file is part of libUltra64, based on VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Kajtar Zsolt, VICE Project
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

#include <cstdint>

#include "../Event.h"
#include "../EventScheduler.h"
#include "MfmDisk.h"

namespace libUltra64::drive
{

/**
* The WD1770, and the WD1772 with a faster head. It finds, reads and writes sectors by itself. The CPU looks at its
* registers all the time while it waits, so it's enough to work then. It needs a CPU with 2 MHz
*/
class FloppyController final
{
public:
	enum class Model : uint8_t
	{
		wd1770,
		wd1772,
	};

	// Moves the head
	class Head
	{
	public:
		/**
		* @param cycle when it happens, that can be before now
		*/
		virtual void moved ( event_clock_t cycle, bool isInwards ) noexcept = 0;

	protected:
		~Head () = default;
	};

	/**
	* @param head nullptr = somebody else moves it
	*/
	FloppyController ( EventScheduler& scheduler, Model model, Head* head = nullptr ) noexcept;

	void reset () noexcept;

	/**
	* @param newDisk nullptr = no disk
	*/
	void setDisk ( MfmDisk* newDisk ) noexcept;

	[[ nodiscard ]] uint8_t read ( uint16_t address ) noexcept;
	void write ( uint16_t address, uint8_t value ) noexcept;

	// Not from the controller, the drive has these
	void setMotor ( bool isOn ) noexcept;
	void setSide ( int newSide ) noexcept;
	[[ nodiscard ]] bool isMotorOn () const noexcept		{	return hasMotor;	}

	// Since the head has moved the last time
	[[ nodiscard ]] bool isDiskChanged () const noexcept	{	return hasNewDisk;	}

	[[ nodiscard ]] int getHeadTrack () const noexcept		{	return headTrack;	}
	[[ nodiscard ]] int getSide () const noexcept			{	return side;	}

private:
	enum Register : uint8_t
	{
		statusOrCommand,
		trackRegister,
		sectorRegister,
		dataRegister,
	};

	// The high half of a command's byte, the first ones come in pairs. The even one leaves the track register alone
	enum class Command : uint8_t
	{
		restore = 0x0,
		seek = 0x1,
		step = 0x2,
		stepIn = 0x4,
		stepOut = 0x6,
		readSector = 0x8,
		writeSector = 0xA,
		readAddress = 0xC,
		stop = 0xD,
		readTrack = 0xE,
		writeTrack = 0xF,
	};

	enum class Phase : uint8_t
	{
		idle,
		stops,
		starts,
		spinsUp,

		// Moving the head
		startsMove,
		seeks,
		countsTrack,
		moves,
		waitsForMove,
		moveDone,

		// The head has to calm down before it can read
		settles,
		startsTransfer,

		findsHeader,
		readsHeader,
		findsData,
		readsData,
		writesGap,
		writesData,
		passesHeader,		// read address

		readsTrack,
		waitsForTrackData,
		writesTrack,
	};

	EventScheduler&	eventScheduler;
	const Model		model;
	Head* const		head;

	MfmDisk*	disk = nullptr;
	bool		hasNewDisk = true;
	bool		hasMotor = false;
	int			side = 0;
	int			headTrack = 0;
	int			headPosition = 0;		// in bytes
	int			numTurns = 0;			// since something important

	uint8_t	status = 0;
	uint8_t	track = 0;
	uint8_t	sector = 0;
	uint8_t	data = 0;

	uint8_t	options = 0;				// the low half of the command's byte, and the one bit that selects the track register
	Command	command = Command::restore;
	Phase	phase = Phase::idle;
	bool	isMoveStatus = false;		// some bits are the drive's signals after moving

	bool		isInwards = false;
	bool		isAfterMark = false;
	bool		hasChecksum = false;	// while it writes a track
	int			bytesLeft = 0;
	int			sizeCode = 0;
	uint16_t	checksum = 0;

	// It has worked up to here, in cycles
	event_clock_t	time = 0;
	event_clock_t	now = 0;

	void catchUp () noexcept;

	/**
	* @return false = it has to wait
	*/
	[[ nodiscard ]] bool advance () noexcept;
	[[ nodiscard ]] bool wait ( int cycles ) noexcept;
	bool finish () noexcept;
	bool goTo ( const Phase newPhase ) noexcept	{	phase = newPhase;	return true;	}

	[[ nodiscard ]] bool isMove () const noexcept	{	return command < Command::readSector;	}
	[[ nodiscard ]] bool isSeek () const noexcept	{	return command <= Command::seek;	}
	[[ nodiscard ]] int getStepTime () const noexcept;

	[[ nodiscard ]] uint16_t passByte () noexcept;
	void passByte ( uint16_t newByte ) noexcept;
	void passBytes () noexcept;
	void turn ( int numBytes ) noexcept;
	void requestData () noexcept;
	void addToChecksum ( unsigned byte ) noexcept;

	bool readHeader () noexcept;
	bool findData () noexcept;
	bool readData () noexcept;
	bool writeGap () noexcept;
	bool writeData () noexcept;
	bool writeTrack () noexcept;
};
//-----------------------------------------------------------------------------

}
