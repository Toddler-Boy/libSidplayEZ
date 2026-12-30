#pragma once
/*
* This file is part of libUltra64, based on libsidplayfp
*
* Copyright 2023-2026 Michael Hartmann
* Copyright 2013-2023 Leandro Nini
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

#include <string>
#include <string_view>
#include <vector>

namespace libUltra64::player::stringutils
{

[[ nodiscard ]] std::string toLower ( std::string text );
[[ nodiscard ]] std::string toUpper ( std::string text );

// Without the white space around it
[[ nodiscard ]] std::string trim ( std::string text );

// The parts between the separators, trimmed and without the empty ones
[[ nodiscard ]] std::vector<std::string> split ( const std::string& text, char separator );

// The texts in SID files are Latin-1
[[ nodiscard ]] std::string latin1ToUtf8 ( std::string_view text );

// Characters that aren't in Latin-1 stay as they are
[[ nodiscard ]] std::string utf8ToLatin1 ( const std::string& text );

}
