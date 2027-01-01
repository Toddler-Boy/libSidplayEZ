#pragma once
/*
* This file is part of libUltra64
*
* Copyright 2026 Michael Hartmann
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
#include <cstdint>
#include <memory>
#include <vector>

#include "../c64/TapeDevice.h"
#include "../EventCallback.h"
#include "../EventScheduler.h"
#include "Tape.h"

namespace libUltra64::c64 { class Machine; }

namespace libUltra64::tape
{

/**
* The 1530 tape recorder. The user presses its buttons, but the C64 turns the motor on and off. Some of its numbers are
* from VICE
*/
class Datasette final : public c64::TapeDevice
{
public:
	enum class Button : uint8_t
	{
		stop,
		play,
		record,
	};

	explicit Datasette ( c64::Machine& machine ) noexcept;

	/**
	* Presses stop, the new one is at its start
	*
	* @param newTape nullptr = only takes the old one out
	* @return the old one, nullptr = there was none
	*/
	std::unique_ptr<Tape> changeTape ( std::unique_ptr<Tape> newTape ) noexcept;
	[[ nodiscard ]] Tape* getTape () const noexcept	{	return tape.get ();	}

	// They stay down until another one gets pressed, or the tape ends. Record needs a tape that isn't write protected
	void press ( Button newButton ) noexcept;
	[[ nodiscard ]] Button getButton () const noexcept	{	return button;	}

	/**
	* Winds the tape, that takes no time
	*
	* @param pulse 0 = to its start
	*/
	void moveTo ( size_t pulse ) noexcept;

	// Winds it to its next part, see Tape::findNextPart ()
	void moveToNextPart () noexcept;

	[[ nodiscard ]] bool isRunning () const noexcept	{	return isMotorOn && tape && button != Button::stop;	}

	// A program looks at every pulse right now. Many leave the motor on when they have everything
	[[ nodiscard ]] bool isBeingRead () const noexcept	{	return isRunning () && button == Button::play && isWatched;	}

	// Where the tape is right now, and its length. Both in seconds
	[[ nodiscard ]] double getPosition () const noexcept;
	[[ nodiscard ]] double getSeconds () const noexcept	{	return std::max ( tapeSeconds, getPosition () );	}

	// The three digits on it. The last one is always turning, the fraction is how far it has come
	[[ nodiscard ]] static double getCounter ( double position ) noexcept;
	[[ nodiscard ]] double getCounter () const noexcept	{	return getCounter ( getPosition () );	}

	// c64::TapeDevice
	void setClockFrequency ( double newClockFrequency ) noexcept override;
	void reset () noexcept override;
	void setMotor ( bool isOn ) noexcept override;
	void setWriteLine ( bool isHigh ) noexcept override;
	[[ nodiscard ]] bool isButtonDown () const noexcept override	{	return button != Button::stop;	}

private:
	c64::Machine&			machine;
	EventScheduler&			eventScheduler;
	std::unique_ptr<Tape>	tape;
	Button					button = Button::stop;

	double	clockFrequency = 985'248.0;

	// The C64's line, and what the motor does: it needs a moment for both
	bool	isMotorWanted = false;
	bool	isMotorOn = false;

	// The next pulse that ends, and how much of it has already passed the head. All times are in the C64's cycles
	size_t			nextPulse = 0;
	event_clock_t	passed = 0;
	event_clock_t	segmentStart = 0;		// since when it runs without a break
	double			positionInSeconds = 0.0;	// where the next pulse starts
	double			tapeSeconds = 0.0;

	// How many in a row somebody has looked at, or nobody
	int		numAlike = 0;
	bool	wasWatched = false;
	bool	isWatched = false;

	bool					isWriteLineHigh = false;
	event_clock_t			lastEdge = 0;
	std::vector<uint32_t>	recorded;

	EventCallback<Datasette>	pulseEvent;
	EventCallback<Datasette>	motorEvent;
	void onPulse () noexcept;
	void onMotor () noexcept;

	[[ nodiscard ]] event_clock_t getTime () const noexcept	{	return eventScheduler.getTime ( EVENT_CLOCK_PHI1 );	}

	// The tape's cycles are a bit longer or shorter when it was made for another computer
	[[ nodiscard ]] double getSpeed () const noexcept;
	[[ nodiscard ]] event_clock_t getLength ( size_t pulse ) const noexcept;

	void start () noexcept;
	void stop () noexcept;
	void schedulePulse () noexcept;
	void keepRecording () noexcept;
};
//-----------------------------------------------------------------------------

}
