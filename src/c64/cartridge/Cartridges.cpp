/*
* This file is part of libUltra64, the cartridges are based on VICE
*
* Copyright 2026 Michael Hartmann
* Copyright Groepaz, VICE Project
* Copyright Andreas Boose, VICE Project
* Copyright ALeX Kazik, VICE Project
* Copyright Marco van den Heuvel, VICE Project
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

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

#include "../Machine.h"
#include "Cartridge.h"
#include "CartridgeFile.h"
#include "EasyFlashApi.h"
#include "Flash.h"
#include "SerialEeprom.h"

namespace libUltra64::c64
{

// The numbers in the files
enum CartridgeType : uint16_t
{
	generic = 0,
	actionReplay = 1,
	finalCartridge3 = 3,
	simonsBasic = 4,
	ocean = 5,
	funPlay = 7,
	superGames = 8,
	epyxFastLoad = 10,
	system3 = 15,
	dinamic = 17,
	zaxxon = 18,
	magicDesk = 19,
	comal80 = 21,
	easyFlash = 32,
	rgcd = 57,
	gmod2 = 60,
	magicDesk16 = 85,
};

constexpr auto	bankSize = size_t ( 0x2000 );

constexpr uint16_t	registerPage1 = 0xDE00;
constexpr uint16_t	registerPage2 = 0xDF00;

//-----------------------------------------------------------------------------

// ROMs in banks of 8k. There's always a power of two of them, the ones without a chip are $FF
class Banks final
{
public:
	void put ( const unsigned bank, const unsigned offset, const std::span<const uint8_t> source )
	{
		const auto	place = bank * bankSize + offset;
		const auto	needed = std::bit_ceil ( place / bankSize + ( offset % bankSize + source.size () + bankSize - 1 ) / bankSize ) * bankSize;

		if ( bytes.size () < needed )
			bytes.resize ( needed, 0xFF );

		std::ranges::copy ( source, bytes.begin () + ptrdiff_t ( place ) );
	}

	[[ nodiscard ]] bool isEmpty () const noexcept			{	return bytes.empty ();	}
	[[ nodiscard ]] size_t getNumBanks () const noexcept	{	return bytes.size () / bankSize;	}

	// nullptr = it's empty
	[[ nodiscard ]] const uint8_t* at ( const unsigned bank ) const noexcept	{	return isEmpty () ? nullptr : &bytes[ bank % getNumBanks () * bankSize ];	}

private:
	std::vector<uint8_t>	bytes;
};
//-----------------------------------------------------------------------------

struct Roms final
{
	Banks	low;	// $8000
	Banks	high;	// $A000 or $E000

	explicit Roms ( const CartridgeFile& file, unsigned ( *getBank ) ( unsigned number ) = [] ( const unsigned number )	{	return number;	} )
	{
		constexpr auto	halfBank = bankSize / 2;

		for ( const auto& chip : file.chips )
		{
			const auto	bank = getBank ( chip.bank );
			const auto	bytes = std::span ( chip.bytes );

			auto&	banks = ( chip.address & 0x2000 ) ? high : low;

			if ( bytes.size () > bankSize )
			{
				low.put ( bank, 0, bytes.first ( bankSize ) );
				high.put ( bank, 0, bytes.subspan ( bankSize ) );
			}
			else if ( bytes.size () <= halfBank )
			{
				// They show up twice
				banks.put ( bank, 0, bytes );
				banks.put ( bank, halfBank, bytes );
			}
			else
			{
				banks.put ( bank, 0, bytes );
			}
		}
	}
};
//-----------------------------------------------------------------------------

// Everything that only selects a bank and a mode with its registers
class BankedCartridge final : public Cartridge
{
public:
	struct Selection final
	{
		Mode		mode = Mode::rom8k;
		unsigned	bank = 0;
		bool		isLocked = false;	// until the next reset
	};

	struct Type final
	{
		CartridgeType	number;
		Mode			firstMode;

		// Nothing in there = the register doesn't react to it
		void ( *write ) ( Selection& selection, uint16_t address, uint8_t value ) = nullptr;
		void ( *read ) ( Selection& selection, uint16_t address ) = nullptr;
	};

	[[ nodiscard ]] static const Type* find ( CartridgeType number ) noexcept;

	BankedCartridge ( const Type& _type, const CartridgeFile& file, Machine& _machine )
		: Cartridge ( _machine )
		, type ( _type )
		, roms ( file, _type.number == funPlay ? getFunPlayBank : [] ( const unsigned number )	{	return number;	} )
		, isGreyComal ( _type.number == comal80 && file.variant == 1 )
		, isHucky ( _type.number == rgcd && file.variant == 1 )
	{
		if ( type.number == ocean )
			mergeOceanBanks ();
	}

	void reset () noexcept override
	{
		selection = { type.firstMode, isHucky ? 7u : 0u };

		// The 512k ones only use the lower half
		if ( type.number == ocean && roms.low.getNumBanks () == 64 )
			selection.mode = Mode::rom8k;

		select ();
	}

	void poke ( const uint16_t address, uint8_t value ) noexcept override
	{
		if ( ! type.write || selection.isLocked )
			return;

		if ( isHucky )
			value ^= 7;

		if ( isGreyComal && isRegister1 ( address ) )
		{
			static constexpr std::array	modes = { Mode::rom16k, Mode::ultimax, Mode::rom8k, Mode::off };

			selection.mode = modes[ value >> 5 & 3 ];
			selection.bank = value & 3;
		}
		else
		{
			type.write ( selection, address, value );
		}

		select ();
	}

	[[ nodiscard ]] uint8_t peek ( const uint16_t address ) noexcept override
	{
		if ( type.read )
		{
			type.read ( selection, address );
			select ();
		}

		return readOpenBus ();
	}

private:
	const Type&	type;
	Roms		roms;
	Selection	selection;

	const bool	isGreyComal;
	const bool	isHucky;		// a later version of the RGCD one, with inverted bank numbers

	[[ nodiscard ]] static bool isRegister1 ( const uint16_t address ) noexcept		{	return ( address & 0xFF00 ) == registerPage1;	}

	// Its files have the register's value instead of the bank
	[[ nodiscard ]] static unsigned getFunPlayBank ( const unsigned value ) noexcept	{	return ( value >> 3 & 7 ) | ( value & 1 ) << 3;	}

	// The same bank is at $8000 and $A000, it doesn't matter what the file says
	void mergeOceanBanks ()
	{
		for ( auto bank = 0u; bank < roms.high.getNumBanks (); ++bank )
			if ( const auto bytes = std::span ( roms.high.at ( bank ), bankSize ); std::ranges::any_of ( bytes, [] ( const uint8_t byte )	{	return byte != 0xFF;	} ) )
				roms.low.put ( bank, 0, bytes );

		roms.high = roms.low;
	}

	void select () noexcept
	{
		map ( { selection.mode, roms.low.at ( selection.bank ), roms.high.at ( selection.bank ) } );
	}

	static const Type	types[];
};
//-----------------------------------------------------------------------------

const BankedCartridge::Type	BankedCartridge::types[] =
{
	{	simonsBasic,	Mode::rom16k,
		[] ( Selection& s, const uint16_t address, uint8_t )			{	if ( isRegister1 ( address ) )	s.mode = Mode::rom16k;	},
		[] ( Selection& s, const uint16_t address )						{	if ( isRegister1 ( address ) )	s.mode = Mode::rom8k;	} },

	{	ocean,			Mode::rom16k,
		[] ( Selection& s, const uint16_t address, const uint8_t value )	{	if ( isRegister1 ( address ) )	s.bank = value & 0x3F;	} },

	{	funPlay,		Mode::rom8k,
		[] ( Selection& s, const uint16_t address, const uint8_t value )
		{
			if ( ! isRegister1 ( address ) )
				return;

			s.bank = getFunPlayBank ( value );

			if ( ( value & 0xC6 ) == 0x00 )
				s.mode = Mode::rom8k;
			else if ( ( value & 0xC6 ) == 0x86 )
				s.mode = Mode::off;
		} },

	{	superGames,		Mode::rom16k,
		[] ( Selection& s, const uint16_t address, const uint8_t value )
		{
			if ( isRegister1 ( address ) )
				return;

			s.bank = value & 3;
			s.mode = value & 4 ? Mode::off : Mode::rom16k;
			s.isLocked = ( value & 8 ) != 0;
		} },

	{	system3,		Mode::rom8k,
		[] ( Selection& s, const uint16_t address, uint8_t )			{	if ( isRegister1 ( address ) )	s.bank = address & 0x3F;	},
		[] ( Selection& s, const uint16_t address )						{	if ( isRegister1 ( address ) )	s.bank = address & 0x3F;	} },

	{	dinamic,		Mode::rom8k,
		nullptr,
		[] ( Selection& s, const uint16_t address )						{	if ( isRegister1 ( address ) && ( address & 0xF0 ) == 0 )	s.bank = address & 0x0F;	} },

	{	magicDesk,		Mode::rom8k,
		[] ( Selection& s, const uint16_t address, const uint8_t value )
		{
			if ( isRegister1 ( address ) )
			{
				s.bank = value & 0x7F;
				s.mode = value & 0x80 ? Mode::off : Mode::rom8k;
			}
		} },

	{	magicDesk16,	Mode::rom16k,
		[] ( Selection& s, const uint16_t address, const uint8_t value )
		{
			if ( isRegister1 ( address ) )
			{
				s.bank = value & 0x7F;
				s.mode = value & 0x80 ? Mode::off : Mode::rom16k;
			}
		} },

	{	comal80,		Mode::rom16k,
		[] ( Selection& s, const uint16_t address, const uint8_t value )
		{
			if ( isRegister1 ( address ) )
			{
				s.bank = value & 7;
				s.mode = value & 0x40 ? Mode::off : Mode::rom16k;
			}
		} },

	{	rgcd,			Mode::rom8k,
		[] ( Selection& s, const uint16_t address, const uint8_t value )
		{
			if ( ! isRegister1 ( address ) )
				return;

			s.bank = value & 7;
			s.isLocked = ( value & 8 ) != 0;

			if ( s.isLocked )
				s.mode = Mode::off;
		} },
};
//-----------------------------------------------------------------------------

const BankedCartridge::Type* BankedCartridge::find ( const CartridgeType number ) noexcept
{
	const auto	type = std::ranges::find ( types, number, &Type::number );

	return type == std::end ( types ) ? nullptr : type;
}
//-----------------------------------------------------------------------------

// Only ROM. The files' headers often have the wrong mode, the chips know better
class GenericCartridge final : public Cartridge
{
public:
	GenericCartridge ( const CartridgeFile& file, Machine& _machine )
		: Cartridge ( _machine )
		, roms ( file )
	{
		if ( std::ranges::any_of ( file.chips, [] ( const auto& chip )	{	return chip.address >= 0xE000;	} ) )
			mode = Mode::ultimax;
		else if ( ! roms.high.isEmpty () )
			mode = Mode::rom16k;
	}

	void reset () noexcept override										{	map ( { mode, roms.low.at ( 0 ), roms.high.at ( 0 ) } );	}
	void poke ( uint16_t, uint8_t ) noexcept override					{}
	[[ nodiscard ]] uint8_t peek ( uint16_t ) noexcept override			{	return readOpenBus ();	}

private:
	const Roms	roms;
	Mode		mode = Mode::rom8k;
};
//-----------------------------------------------------------------------------

// Zaxxon and Super Zaxxon: reading the ROM at $8000 selects the bank at $A000
class ZaxxonCartridge final : public Cartridge
{
public:
	ZaxxonCartridge ( const CartridgeFile& file, Machine& _machine )
		: Cartridge ( _machine )
		, roms ( file )
	{
	}

	void reset () noexcept override										{	select ( 0 );	}
	void poke ( uint16_t, uint8_t ) noexcept override					{}
	[[ nodiscard ]] uint8_t peek ( uint16_t ) noexcept override			{	return readOpenBus ();	}

	[[ nodiscard ]] uint8_t readRom ( const uint16_t address ) noexcept override
	{
		select ( address >> 12 & 1 );
		return roms.low.at ( 0 )[ address % bankSize ];
	}

private:
	const Roms	roms;

	void select ( const unsigned bank ) noexcept
	{
		map ( { .mode = Mode::rom16k, .low = roms.low.at ( 0 ), .high = roms.high.at ( bank ), .isLowPlain = false } );
	}
};
//-----------------------------------------------------------------------------

// A capacitor turns the ROM off when nobody has read it for a while
class EpyxFastLoad final : public Cartridge
{
public:
	EpyxFastLoad ( const CartridgeFile& file, Machine& _machine )
		: Cartridge ( _machine )
		, roms ( file )
		, turnOffEvent ( *this, &EpyxFastLoad::turnOff )
	{
	}

	void reset () noexcept override										{	turnOn ();	}
	void poke ( uint16_t, uint8_t ) noexcept override					{}

	[[ nodiscard ]] uint8_t peek ( const uint16_t address ) noexcept override
	{
		if ( address >= registerPage2 )
			return roms.low.at ( 0 )[ address % bankSize ];

		turnOn ();
		return readOpenBus ();
	}

	[[ nodiscard ]] uint8_t readRom ( const uint16_t address ) noexcept override
	{
		turnOn ();
		return roms.low.at ( 0 )[ address % bankSize ];
	}

private:
	const Roms	roms;

	EventCallback<EpyxFastLoad>	turnOffEvent;
	void turnOff () noexcept	{	map ( {} );	}

	void turnOn () noexcept
	{
		constexpr auto	cycles = 512u;

		auto&	scheduler = machine.getScheduler ();

		scheduler.cancel ( turnOffEvent );
		scheduler.schedule ( turnOffEvent, cycles, EVENT_CLOCK_PHI1 );

		map ( { .mode = Mode::rom8k, .low = roms.low.at ( 0 ), .isLowPlain = false } );
	}
};
//-----------------------------------------------------------------------------

// The versions 4.2, 5 and 6
class ActionReplay final : public Cartridge
{
public:
	ActionReplay ( const CartridgeFile& file, Machine& _machine )
		: Cartridge ( _machine )
		, roms ( file )
	{
		ram.fill ( 0 );
	}

	void reset () noexcept override
	{
		isActive = true;
		control = 0;
		select ();
	}

	[[ nodiscard ]] bool hasFreezeButton () const noexcept override		{	return true;	}

	void poke ( const uint16_t address, const uint8_t value ) noexcept override
	{
		if ( ! isActive )
			return;

		if ( address >= registerPage2 )
		{
			if ( hasRam () )
				ram[ address % bankSize ] = value;

			return;
		}

		control = value;
		isActive = ( value & 0x04 ) == 0;
		select ();
	}

	[[ nodiscard ]] uint8_t peek ( const uint16_t address ) noexcept override
	{
		const auto	bus = readOpenBus ();

		if ( ! isActive )
			return bus;

		if ( address >= registerPage2 )
			return getLow ()[ address % bankSize ];

		// It doesn't know that this isn't a write
		poke ( address, bus );
		return bus;
	}

	// Both RAMs answer in the only mode that comes here
	[[ nodiscard ]] uint8_t readRom ( const uint16_t address ) noexcept override
	{
		return machine.getMemory ().readRam ( address ) | ram[ address % bankSize ];
	}

	void writeRom ( const uint16_t address, const uint8_t value ) noexcept override
	{
		if ( hasRam () && ( address & 0xE000 ) == 0x8000 )
			ram[ address % bankSize ] = value;
	}

private:
	const Roms	roms;

	std::array<uint8_t, bankSize>	ram;

	bool	isActive = true;
	uint8_t	control = 0;

	[[ nodiscard ]] bool hasRam () const noexcept				{	return ( control & 0x20 ) != 0;	}
	[[ nodiscard ]] unsigned getBank () const noexcept			{	return control >> 3 & 3;	}
	[[ nodiscard ]] const uint8_t* getLow () const noexcept		{	return hasRam () ? ram.data () : roms.low.at ( getBank () );	}

	void takeOver () noexcept override
	{
		isActive = true;
		control = 0x23;
		select ();
	}

	void select () noexcept
	{
		const auto	isBothRams = ( control & 0x23 ) == 0x22;

		map ( { .mode = isBothRams ? Mode::rom8k : Mode ( control & 3 ), .low = getLow (), .high = roms.low.at ( getBank () ), .isLowPlain = ! isBothRams, .wantsWrites = hasRam () } );
	}
};
//-----------------------------------------------------------------------------

// And its larger clone, the Final Cartridge III+
class FinalCartridge3 final : public Cartridge
{
public:
	FinalCartridge3 ( const CartridgeFile& file, Machine& _machine )
		: Cartridge ( _machine )
		, roms ( file )
	{
	}

	void reset () noexcept override
	{
		isActive = true;
		isNmiLow = false;
		bank = 0;
		select ( Mode::rom16k );
	}

	[[ nodiscard ]] bool hasFreezeButton () const noexcept override		{	return true;	}

	void poke ( const uint16_t address, const uint8_t value ) noexcept override
	{
		if ( ! isActive || address != 0xDFFF )
			return;

		isActive = ( value & 0x80 ) == 0;
		bank = value & 0x0F;
		select ( Mode ( ( value >> 3 & 2 ) | ( ~value >> 5 & 1 ) ) );

		if ( const auto wasNmiLow = std::exchange ( isNmiLow, ( value & 0x40 ) == 0 ); isNmiLow && ! wasNmiLow )
			machine.triggerNmi ();
	}

	[[ nodiscard ]] uint8_t peek ( const uint16_t address ) noexcept override	{	return roms.low.at ( bank )[ address % bankSize ];	}

private:
	const Roms	roms;

	bool		isActive = true;
	bool		isNmiLow = false;
	unsigned	bank = 0;

	void takeOver () noexcept override
	{
		isActive = true;
		select ( Mode::ultimax );
	}

	void select ( const Mode mode ) noexcept	{	map ( { .mode = mode, .low = roms.low.at ( bank ), .high = roms.high.at ( bank ), .isHiddenFromVideo = true } );	}
};
//-----------------------------------------------------------------------------

class EasyFlash final : public Cartridge
{
public:
	EasyFlash ( const CartridgeFile& file, Machine& _machine )
		: Cartridge ( _machine )
		, low ( _machine.getScheduler () )
		, high ( _machine.getScheduler () )
	{
		const Roms	roms ( file );

		auto fill = [] ( Flash& flash, const Banks& banks )
		{
			for ( auto bank = 0u; bank < std::min ( banks.getNumBanks (), numBanks ); ++bank )
				std::copy_n ( banks.at ( bank ), bankSize, &flash.getContent ()[ bank * bankSize ] );
		};

		fill ( low, roms.low );
		fill ( high, roms.high );

		// Many files come with the code for other flash chips
		const auto	api = high.getContent ().begin () + easyFlashApiOffset;

		if ( std::equal ( easyFlashApi.begin (), easyFlashApi.begin () + 4, api ) )
			std::ranges::copy ( easyFlashApi, api );
	}

	void reset () noexcept override
	{
		low.reset ();
		high.reset ();
		ram.fill ( 0 );

		bank = 0;
		control = 0;
		select ();
	}

	void poke ( const uint16_t address, const uint8_t value ) noexcept override
	{
		if ( address >= registerPage2 )
		{
			ram[ address & 0xFF ] = value;
			return;
		}

		if ( address & 2 )
			control = value;
		else
			bank = value & ( numBanks - 1 );

		select ();
	}

	[[ nodiscard ]] uint8_t peek ( const uint16_t address ) noexcept override	{	return address >= registerPage2 ? ram[ address & 0xFF ] : readOpenBus ();	}

	[[ nodiscard ]] uint8_t readRom ( const uint16_t address ) noexcept override	{	return getChip ( address ).read ( getPlace ( address ) );	}

	void writeRom ( const uint16_t address, const uint8_t value ) noexcept override
	{
		getChip ( address ).write ( getPlace ( address ), value );
		select ();
	}

	[[ nodiscard ]] bool hasNewData () const noexcept override		{	return low.getNumChanges () + high.getNumChanges () != numSavedChanges;	}

	[[ nodiscard ]] std::vector<uint8_t> getSavedData () override
	{
		numSavedChanges = low.getNumChanges () + high.getNumChanges ();

		auto	data = low.getContent ();
		data.insert ( data.end (), high.getContent ().begin (), high.getContent ().end () );
		return data;
	}

	void setSavedData ( const std::span<const uint8_t> data ) override
	{
		if ( data.size () != 2 * Flash::size )
			return;

		std::ranges::copy ( data.first ( Flash::size ), low.getContent ().begin () );
		std::ranges::copy ( data.subspan ( Flash::size ), high.getContent ().begin () );
	}

private:
	static constexpr auto	numBanks = size_t ( 64 );

	Flash		low;
	Flash		high;
	unsigned	numSavedChanges = 0;

	std::array<uint8_t, 0x100>	ram;

	unsigned	bank = 0;
	uint8_t		control = 0;

	[[ nodiscard ]] Flash& getChip ( const uint16_t address ) noexcept				{	return ( address & 0x2000 ) ? high : low;	}
	[[ nodiscard ]] uint32_t getPlace ( const uint16_t address ) const noexcept		{	return uint32_t ( bank * bankSize + address % bankSize );	}

	// Without bit 2 a jumper controls the GAME line, it's always in the position for starting the cartridge
	void select () noexcept
	{
		const auto	isGameLow = ( control & 4 ) == 0 || ( control & 1 );
		const auto	isExromLow = ( control & 2 ) != 0;

		map ( { .mode = Mode ( ( isExromLow ? 0 : 2 ) | ( isGameLow ? 1 : 0 ) ),
				.low = &low.getContent ()[ bank * bankSize ],
				.high = &high.getContent ()[ bank * bankSize ],
				.isLowPlain = low.isPlain (),
				.isHighPlain = high.isPlain () } );
	}
};
//-----------------------------------------------------------------------------

// Flash for the program, and a small EEPROM for what it wants to keep
class Gmod2 final : public Cartridge
{
public:
	Gmod2 ( const CartridgeFile& file, Machine& _machine )
		: Cartridge ( _machine )
		, flash ( _machine.getScheduler () )
	{
		const Roms	roms ( file );

		for ( auto i = 0u; i < std::min ( roms.low.getNumBanks (), numBanks ); ++i )
			std::copy_n ( roms.low.at ( i ), bankSize, &flash.getContent ()[ i * bankSize ] );
	}

	void reset () noexcept override
	{
		flash.reset ();
		eeprom.reset ();
		control = 0;
		select ();
	}

	void poke ( const uint16_t address, const uint8_t value ) noexcept override
	{
		if ( address >= registerPage2 )
			return;

		control = value;
		eeprom.setLines ( isEepromSelected (), ( value & 0x10 ) != 0, ( value & 0x20 ) != 0 );
		select ();
	}

	[[ nodiscard ]] uint8_t peek ( const uint16_t address ) noexcept override
	{
		const auto	bus = readOpenBus ();

		return address < registerPage2 && isEepromSelected () ? uint8_t ( ( bus & 0x7F ) | ( eeprom.readData () ? 0x80 : 0 ) ) : bus;
	}

	[[ nodiscard ]] uint8_t readRom ( const uint16_t address ) noexcept override	{	return flash.read ( getPlace ( address ) );	}

	void writeRom ( const uint16_t address, const uint8_t value ) noexcept override
	{
		if ( address < 0xE000 )
			return;

		flash.write ( getPlace ( address ), value );
		select ();
	}

	[[ nodiscard ]] bool hasNewData () const noexcept override		{	return flash.getNumChanges () + eeprom.getNumChanges () != numSavedChanges;	}

	[[ nodiscard ]] std::vector<uint8_t> getSavedData () override
	{
		numSavedChanges = flash.getNumChanges () + eeprom.getNumChanges ();

		auto	data = flash.getContent ();

		for ( const auto word : eeprom.words )
		{
			data.push_back ( uint8_t ( word >> 8 ) );
			data.push_back ( uint8_t ( word ) );
		}

		return data;
	}

	void setSavedData ( const std::span<const uint8_t> data ) override
	{
		if ( data.size () != Flash::size + 2 * SerialEeprom::numWords )
			return;

		std::ranges::copy ( data.first ( Flash::size ), flash.getContent ().begin () );

		for ( auto i = size_t ( 0 ); i < eeprom.words.size (); ++i )
			eeprom.words[ i ] = uint16_t ( data[ Flash::size + 2 * i ] << 8 | data[ Flash::size + 2 * i + 1 ] );
	}

private:
	static constexpr auto	numBanks = size_t ( 64 );

	Flash			flash;
	SerialEeprom	eeprom;
	unsigned		numSavedChanges = 0;

	uint8_t	control = 0;

	[[ nodiscard ]] bool isEepromSelected () const noexcept							{	return ( control & 0x40 ) != 0;	}
	[[ nodiscard ]] size_t getBankStart () const noexcept							{	return ( control & 0x3F ) * bankSize;	}
	[[ nodiscard ]] uint32_t getPlace ( const uint16_t address ) const noexcept		{	return uint32_t ( getBankStart () + address % bankSize );	}

	void select () noexcept
	{
		const auto	rom = &flash.getContent ()[ getBankStart () ];
		const auto	mode = ( control & 0xC0 ) == 0xC0 ? Mode::ultimax : isEepromSelected () ? Mode::off : Mode::rom8k;

		map ( { .mode = mode, .low = rom, .high = rom, .isLowPlain = flash.isPlain (), .isHighPlain = flash.isPlain (), .isHiddenFromVideo = true } );
	}
};
//-----------------------------------------------------------------------------

std::unique_ptr<Cartridge> Cartridge::create ( const CartridgeFile& file, Machine& machine )
{
	const auto	number = CartridgeType ( file.type );

	if ( const auto type = BankedCartridge::find ( number ) )
		return std::make_unique<BankedCartridge> ( *type, file, machine );

	switch ( number )
	{
		case generic:			return std::make_unique<GenericCartridge> ( file, machine );
		case actionReplay:		return std::make_unique<ActionReplay> ( file, machine );
		case finalCartridge3:	return std::make_unique<FinalCartridge3> ( file, machine );
		case epyxFastLoad:		return std::make_unique<EpyxFastLoad> ( file, machine );
		case zaxxon:			return std::make_unique<ZaxxonCartridge> ( file, machine );
		case easyFlash:			return std::make_unique<EasyFlash> ( file, machine );
		case gmod2:				return std::make_unique<Gmod2> ( file, machine );
		default:				return nullptr;
	}
}
//-----------------------------------------------------------------------------

}
