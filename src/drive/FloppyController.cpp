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

#include "FloppyController.h"

namespace libUltra64::drive
{

// Times are in cycles at 2 MHz
constexpr auto	cyclesPerMillisecond = 2'000;
constexpr auto	cyclesPerByte = 64;
constexpr auto	startTime = 48;
constexpr auto	settleTime = 30 * cyclesPerMillisecond;

constexpr auto	turnsToSpinUp = 6;
constexpr auto	turnsToMotorOff = 10;
constexpr auto	turnsToFindSector = 5;
constexpr auto	turnsToFindAny = 6;

// Bits of a command
constexpr uint8_t	updatesTrack = 0x10;
constexpr uint8_t	isMultiple = 0x10;
constexpr uint8_t	skipsSpinUp = 0x08;
constexpr uint8_t	verifies = 0x04;
constexpr uint8_t	needsSettling = 0x04;
constexpr uint8_t	writesDeletedMark = 0x01;
constexpr uint8_t	stepRateMask = 0x03;

// Bits of the status. Some have two meanings, the second one is for moving the head
constexpr uint8_t	busy = 0x01;
constexpr uint8_t	dataRequest = 0x02;
constexpr uint8_t	indexPulse = 0x02;
constexpr uint8_t	lostData = 0x04;
constexpr uint8_t	onFirstTrack = 0x04;
constexpr uint8_t	checksumError = 0x08;
constexpr uint8_t	notFound = 0x10;
constexpr uint8_t	deletedMark = 0x20;
constexpr uint8_t	writeProtected = 0x40;
constexpr uint8_t	motorOn = 0x80;

// What's on the disk
constexpr uint16_t	headerByte = 0xFE;
constexpr uint16_t	dataByte = 0xFB;
constexpr uint16_t	deletedDataByte = 0xF8;

constexpr auto	headerSize = 6;			// with its checksum
constexpr auto	checksumSize = 2;
constexpr uint16_t	firstChecksum = 0xFFFF;

//-----------------------------------------------------------------------------

FloppyController::FloppyController ( EventScheduler& scheduler, const Model _model, Head* const _head ) noexcept
	: eventScheduler ( scheduler )
	, model ( _model )
	, head ( _head )
{
}
//-----------------------------------------------------------------------------

void FloppyController::reset () noexcept
{
	status = track = sector = data = 0;
	options = 0;
	command = Command::restore;
	phase = Phase::idle;
	isMoveStatus = false;

	time = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );
}
//-----------------------------------------------------------------------------

void FloppyController::setDisk ( MfmDisk* const newDisk ) noexcept
{
	catchUp ();
	disk = newDisk;
	hasNewDisk = true;
}
//-----------------------------------------------------------------------------

void FloppyController::setMotor ( const bool isOn ) noexcept
{
	if ( isOn == hasMotor )
		return;

	catchUp ();
	hasMotor = isOn;
}
//-----------------------------------------------------------------------------

void FloppyController::setSide ( const int newSide ) noexcept
{
	if ( newSide == side )
		return;

	catchUp ();
	side = newSide;
}
//-----------------------------------------------------------------------------

int FloppyController::getStepTime () const noexcept
{
	static constexpr int	milliseconds[ 2 ][ 4 ] = { { 6, 12, 20, 30 }, { 6, 12, 2, 3 } };

	return milliseconds[ model == Model::wd1772 ][ options & stepRateMask ] * cyclesPerMillisecond;
}
//-----------------------------------------------------------------------------

bool FloppyController::wait ( const int cycles ) noexcept
{
	if ( now < time + cycles )
		return false;

	time += cycles;
	return true;
}
//-----------------------------------------------------------------------------

void FloppyController::turn ( const int numBytes ) noexcept
{
	headPosition += numBytes;
	numTurns += headPosition / MfmDisk::trackSize;
	headPosition %= MfmDisk::trackSize;
}
//-----------------------------------------------------------------------------

// Everything up to now, without looking at it
void FloppyController::passBytes () noexcept
{
	const auto	numBytes = ( now - time ) / cyclesPerByte;

	time += numBytes * cyclesPerByte;

	// A long pause only has to be more turns than anybody waits for
	constexpr auto	maxTurns = 100;

	if ( hasMotor && disk )
		turn ( int ( numBytes > maxTurns * MfmDisk::trackSize ? maxTurns * MfmDisk::trackSize + numBytes % MfmDisk::trackSize : numBytes ) );
}
//-----------------------------------------------------------------------------

uint16_t FloppyController::passByte () noexcept
{
	if ( ! hasMotor || ! disk )
		return 0;

	const auto	byte = disk->getTrack ( side, headTrack ).bytes[ size_t ( headPosition ) ];
	turn ( 1 );

	return byte;
}
//-----------------------------------------------------------------------------

void FloppyController::passByte ( const uint16_t newByte ) noexcept
{
	if ( ! hasMotor || ! disk )
		return;

	auto&	target = disk->getTrack ( side, headTrack );
	target.bytes[ size_t ( headPosition ) ] = newByte;
	target.hasChanged = true;

	turn ( 1 );
}
//-----------------------------------------------------------------------------

// The CPU should have been there for the last one
void FloppyController::requestData () noexcept
{
	status |= status & dataRequest ? lostData : dataRequest;
}
//-----------------------------------------------------------------------------

void FloppyController::addToChecksum ( const unsigned byte ) noexcept
{
	checksum = MfmDisk::addToChecksum ( checksum, uint8_t ( byte ) );
}
//-----------------------------------------------------------------------------

void FloppyController::catchUp () noexcept
{
	now = eventScheduler.getTime ( EVENT_CLOCK_PHI2 );

	while ( advance () )	{}
}
//-----------------------------------------------------------------------------

bool FloppyController::finish () noexcept
{
	options = 0;
	numTurns = 0;
	isMoveStatus = isMove ();

	return goTo ( Phase::idle );
}
//-----------------------------------------------------------------------------

bool FloppyController::advance () noexcept
{
	switch ( phase )
	{
		case Phase::idle:
			if ( isMoveStatus )
			{
				constexpr auto	indexLength = 16;

				status &= uint8_t ( ~( writeProtected | indexPulse | onFirstTrack ) );
				status |= headPosition < indexLength ? indexPulse : 0;
				status |= headTrack == 0 ? onFirstTrack : 0;
				status |= ! disk || disk->isWriteProtected ? writeProtected : 0;
			}

			if ( now < time + startTime )
				return false;

			status &= uint8_t ( ~busy );
			passBytes ();

			if ( numTurns >= turnsToMotorOff )
				status &= uint8_t ( ~motorOn );

			return false;

		case Phase::stops:
			if ( ! wait ( startTime ) )
				return false;

			status &= busy;
			numTurns = 0;
			isMoveStatus = ! status;
			return goTo ( Phase::idle );

		case Phase::starts:
			if ( ! wait ( startTime ) )
				return false;

			status |= busy;

			if ( isMove () )
				status &= uint8_t ( ~( checksumError | notFound | dataRequest ) );
			else if ( command <= Command::writeSector )
				status &= uint8_t ( ~( dataRequest | lostData | notFound | deletedMark | writeProtected ) );
			else
				status &= uint8_t ( ~( dataRequest | lostData | notFound | checksumError ) );

			if ( ! ( options & skipsSpinUp ) && ! ( status & motorOn ) )
				numTurns = 0;
			else
				numTurns = turnsToSpinUp;

			status |= motorOn;
			return goTo ( Phase::spinsUp );

		case Phase::spinsUp:
			if ( numTurns < turnsToSpinUp )
				passBytes ();

			if ( numTurns < turnsToSpinUp )
				return false;

			return goTo ( isMove () ? Phase::startsMove : options & needsSettling ? Phase::settles : Phase::startsTransfer );

		//
		// Moving the head
		//
		case Phase::startsMove:
			if ( command == Command::stepIn )
				isInwards = true;
			else if ( command == Command::stepOut )
				isInwards = false;

			if ( command == Command::restore )
			{
				track = 0xFF;
				data = 0;
			}

			return goTo ( isSeek () ? Phase::seeks : options & updatesTrack ? Phase::countsTrack : Phase::moves );

		case Phase::seeks:
			if ( data == track )
				return goTo ( Phase::moveDone );

			isInwards = data > track;
			return goTo ( Phase::countsTrack );

		case Phase::countsTrack:
			track = uint8_t ( track + ( isInwards ? 1 : -1 ) );
			return goTo ( Phase::moves );

		case Phase::moves:
			if ( headTrack == 0 && ! isInwards )
			{
				track = 0;
				return goTo ( Phase::moveDone );
			}

			if ( hasMotor )
			{
				headTrack = std::min ( headTrack + ( isInwards ? 1 : -1 ), MfmDisk::maxTracks - 1 );

				if ( head )
					head->moved ( time, isInwards );
			}

			if ( disk )
				hasNewDisk = false;

			return goTo ( Phase::waitsForMove );

		case Phase::waitsForMove:
			return wait ( getStepTime () ) && goTo ( isSeek () ? Phase::seeks : Phase::moveDone );

		case Phase::moveDone:
			return options & verifies ? goTo ( Phase::settles ) : finish ();

		case Phase::settles:
			return wait ( settleTime ) && goTo ( Phase::startsTransfer );

		//
		// Reading and writing
		//
		case Phase::startsTransfer:
			numTurns = 0;
			isAfterMark = false;

			if ( ( command == Command::writeSector || command == Command::writeTrack ) && ( ! disk || disk->isWriteProtected ) )
			{
				status |= writeProtected;
				return finish ();
			}

			if ( command == Command::writeTrack )
			{
				status |= dataRequest;
				bytesLeft = 3;
				return goTo ( Phase::waitsForTrackData );
			}

			return goTo ( command == Command::readTrack ? Phase::readsTrack : Phase::findsHeader );

		case Phase::findsHeader:
		{
			if ( numTurns >= ( isMove () || command == Command::readAddress ? turnsToFindAny : turnsToFindSector ) )
			{
				status |= notFound;
				return finish ();
			}

			if ( ! wait ( cyclesPerByte ) )
				return false;

			const auto	byte = passByte ();

			if ( ! isAfterMark || byte != headerByte )
			{
				isAfterMark = byte == MfmDisk::syncMark;
				return true;
			}

			isAfterMark = false;
			checksum = MfmDisk::headerChecksum;
			bytesLeft = headerSize;
			return goTo ( command == Command::readAddress ? Phase::passesHeader : Phase::readsHeader );
		}

		case Phase::readsHeader:	return wait ( cyclesPerByte ) && readHeader ();
		case Phase::findsData:		return now >= time + cyclesPerByte && findData ();
		case Phase::readsData:		return wait ( cyclesPerByte ) && readData ();
		case Phase::writesGap:		return wait ( cyclesPerByte ) && writeGap ();
		case Phase::writesData:		return wait ( cyclesPerByte ) && writeData ();

		case Phase::passesHeader:
			if ( ! wait ( cyclesPerByte ) )
				return false;

			requestData ();
			data = uint8_t ( passByte () );

			// The track goes into the sector's register
			if ( bytesLeft == headerSize )
				sector = data;

			addToChecksum ( data );

			if ( --bytesLeft )
				return true;

			status |= checksum ? checksumError : 0;
			return finish ();

		//
		// Whole tracks, from one index pulse to the next
		//
		case Phase::readsTrack:
			if ( numTurns < 1 )
			{
				passBytes ();
				return false;
			}

			if ( numTurns > 1 )
				return finish ();

			if ( ! wait ( cyclesPerByte ) )
				return false;

			data = uint8_t ( passByte () );
			requestData ();
			return true;

		case Phase::waitsForTrackData:
			if ( ! wait ( cyclesPerByte ) )
				return false;

			(void) passByte ();

			if ( --bytesLeft )
				return true;

			if ( status & dataRequest )
			{
				status ^= dataRequest | lostData;
				return finish ();
			}

			hasChecksum = false;
			return goTo ( Phase::writesTrack );

		case Phase::writesTrack:
			if ( numTurns < 1 )
			{
				passBytes ();
				return false;
			}

			if ( numTurns > 1 )
			{
				status &= uint8_t ( ~dataRequest );
				return finish ();
			}

			return wait ( cyclesPerByte ) && writeTrack ();
	}

	return false;
}
//-----------------------------------------------------------------------------

bool FloppyController::readHeader () noexcept
{
	constexpr auto	trackPlace = headerSize;
	constexpr auto	sectorPlace = headerSize - 2;
	constexpr auto	sizePlace = headerSize - 3;

	const auto	byte = passByte ();

	if ( ( bytesLeft == trackPlace && byte != track ) || ( bytesLeft == sectorPlace && ! isMove () && byte != sector ) )
		return goTo ( Phase::findsHeader );

	if ( bytesLeft == sizePlace )
		sizeCode = byte & 3;

	addToChecksum ( byte );

	if ( --bytesLeft )
		return true;

	if ( checksum )
	{
		status |= checksumError;
		return goTo ( Phase::findsHeader );
	}

	status &= uint8_t ( ~checksumError );

	if ( isMove () )
		return finish ();

	checksum = firstChecksum;

	if ( command == Command::writeSector )
	{
		bytesLeft = 0;
		return goTo ( Phase::writesGap );
	}

	constexpr auto	maxBytesToData = 43;

	bytesLeft = maxBytesToData;
	return goTo ( Phase::findsData );
}
//-----------------------------------------------------------------------------

bool FloppyController::findData () noexcept
{
	if ( ! bytesLeft-- )
		return goTo ( Phase::findsHeader );

	time += cyclesPerByte;
	const auto	byte = passByte ();

	if ( ! isAfterMark || ( byte != dataByte && byte != deletedDataByte ) )
	{
		if ( ! isAfterMark )
			checksum = firstChecksum;

		addToChecksum ( byte );
		isAfterMark = byte == MfmDisk::syncMark;
		return true;
	}

	addToChecksum ( byte );
	status |= byte == deletedDataByte ? deletedMark : 0;
	bytesLeft = ( 128 << sizeCode ) + checksumSize;

	return goTo ( Phase::readsData );
}
//-----------------------------------------------------------------------------

bool FloppyController::readData () noexcept
{
	const auto	byte = passByte ();

	if ( bytesLeft > checksumSize )
	{
		requestData ();
		data = uint8_t ( byte );
	}

	addToChecksum ( byte );

	if ( --bytesLeft )
		return true;

	if ( checksum )
	{
		status |= checksumError;
		return finish ();
	}

	if ( ! ( options & isMultiple ) )
		return finish ();

	++sector;
	return goTo ( Phase::startsTransfer );
}
//-----------------------------------------------------------------------------

// In front of the data: the CPU gets some time for its first byte, then come zeros, the marks and the data's type
bool FloppyController::writeGap () noexcept
{
	constexpr auto	firstRequest = 2;
	constexpr auto	lastChance = firstRequest + 9;
	constexpr auto	gapEnd = lastChance + 11;
	constexpr auto	zerosEnd = gapEnd + 12;
	constexpr auto	marksEnd = zerosEnd + 3;

	++bytesLeft;

	if ( bytesLeft == firstRequest )
		status |= dataRequest;

	if ( bytesLeft == lastChance && ( status & dataRequest ) )
	{
		status ^= dataRequest | lostData;
		return finish ();
	}

	if ( bytesLeft <= gapEnd )
	{
		(void) passByte ();
		return true;
	}

	if ( bytesLeft <= zerosEnd )
	{
		passByte ( 0 );
		return true;
	}

	if ( bytesLeft <= marksEnd )
	{
		passByte ( MfmDisk::syncMark );
		addToChecksum ( MfmDisk::syncMark );
		return true;
	}

	const auto	type = options & writesDeletedMark ? deletedDataByte : dataByte;

	passByte ( type );
	addToChecksum ( type );
	bytesLeft = ( 128 << sizeCode ) + checksumSize + 1;

	return goTo ( Phase::writesData );
}
//-----------------------------------------------------------------------------

bool FloppyController::writeData () noexcept
{
	constexpr uint16_t	endByte = 0xFF;

	switch ( --bytesLeft )
	{
		case 0:		passByte ( endByte );				break;
		case 1:		passByte ( checksum & 0xFF );		return true;
		case 2:		passByte ( checksum >> 8 );			return true;

		default:
			requestData ();
			addToChecksum ( data );
			passByte ( data );
			data = 0;
			return true;
	}

	if ( ! ( options & isMultiple ) )
		return finish ();

	++sector;
	return goTo ( Phase::startsTransfer );
}
//-----------------------------------------------------------------------------

// Some of the CPU's bytes mean something else: marks, and both bytes of the checksum
bool FloppyController::writeTrack () noexcept
{
	constexpr uint8_t	writeSync = 0xF5;
	constexpr uint8_t	writeIndexSync = 0xF6;
	constexpr uint8_t	writeChecksum = 0xF7;

	constexpr uint16_t	indexSyncMark = MfmDisk::markBit | 0xC2;

	if ( bytesLeft )
	{
		passByte ( checksum & 0xFF );
		--bytesLeft;
		return true;
	}

	requestData ();

	auto	byte = uint16_t ( data );

	switch ( data )
	{
		case writeSync:
			byte = MfmDisk::syncMark;

			if ( ! hasChecksum )
			{
				checksum = firstChecksum;
				hasChecksum = true;
			}
			break;

		case writeIndexSync:
			byte = indexSyncMark;
			break;

		case writeChecksum:
			byte = checksum >> 8;
			bytesLeft = 1;
			hasChecksum = false;
			break;

		default:
			break;
	}

	if ( hasChecksum )
		addToChecksum ( byte );

	passByte ( byte );
	data = 0;

	return true;
}
//-----------------------------------------------------------------------------

uint8_t FloppyController::read ( const uint16_t address ) noexcept
{
	catchUp ();

	switch ( address & 3 )
	{
		case statusOrCommand:	return status;
		case trackRegister:		return track;
		case sectorRegister:	return sector;

		default:
			status &= uint8_t ( ~dataRequest );
			return data;
	}
}
//-----------------------------------------------------------------------------

void FloppyController::write ( const uint16_t address, const uint8_t value ) noexcept
{
	catchUp ();

	switch ( address & 3 )
	{
		case statusOrCommand:
		{
			const auto	number = value >> 4;

			// These use the lowest bit of the number as an option
			const auto	hasOption = number >= int ( Command::step ) && number < int ( Command::readAddress );

			command = Command ( hasOption ? number & ~1 : number );
			options = uint8_t ( value & ( hasOption ? 0x1F : 0x0F ) );
			phase = command == Command::stop ? Phase::stops : Phase::starts;

			passBytes ();
			catchUp ();
			break;
		}

		case trackRegister:		track = value;		break;
		case sectorRegister:	sector = value;		break;

		case dataRegister:
			status &= uint8_t ( ~dataRequest );
			data = value;
			break;
	}
}
//-----------------------------------------------------------------------------

}
