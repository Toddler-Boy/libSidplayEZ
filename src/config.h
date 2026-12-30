#pragma once
/*
* This file is part of libUltraSID
*
* Copyright 2023-2026 Michael Hartmann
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

#if defined(_MSC_VER) && !defined(__clang__) && !defined(__INTEL_COMPILER)
	#define sidinline __forceinline
	#define sidinline_lambda [[ msvc::forceinline ]]
	#define sidnoinline __declspec(noinline)
	#define sidmusttail
#else
	#define sidinline inline __attribute__((always_inline))
	#define sidinline_lambda __attribute__((always_inline))		// goes behind the parameter list
	#define sidnoinline __attribute__((noinline))				// keeps rare cases out of the hot loops
	#define sidmusttail [[ clang::musttail ]]					// a jump in front of a return, never a call
#endif

// ARM merges a product with the addition behind it and rounds once instead of twice. This keeps
// them apart where the result has to be the same on every CPU. The x86 builds don't merge at all
#if defined(__aarch64__) && ( defined(__clang__) || defined(__GNUC__) )
	#define sidkeepproduct( x ) __asm__ ( "" : "+w" ( x ) )
#else
	#define sidkeepproduct( x )
#endif

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
	#define SID_X86 1
	#if defined(_MSC_VER)
		#include <intrin.h>
	#else
		#include <cpuid.h>
	#endif
#elif defined(__aarch64__) && defined(__ARM_NEON)
	#define SID_NEON 1
#endif

namespace libUltraSID
{

// What the CPU can do, better ones are higher
enum SimdLevel : int
{
	SIMD_SSE42,		// all x86 builds need it
	SIMD_AVX,
	SIMD_AVX2,		// with FMA
	SIMD_NEON,		// every ARM Mac has it
};
//-----------------------------------------------------------------------------

#if SID_X86
[[ nodiscard ]] inline SimdLevel detectSimdLevel () noexcept
{
	int	r[ 4 ];

#if defined(_MSC_VER)
	__cpuid ( r, 0 );
	const auto	maxLeaf = r[ 0 ];
	__cpuid ( r, 1 );
#else
	__get_cpuid ( 0, (unsigned*)&r[ 0 ], (unsigned*)&r[ 1 ], (unsigned*)&r[ 2 ], (unsigned*)&r[ 3 ] );
	const auto	maxLeaf = r[ 0 ];
	__get_cpuid ( 1, (unsigned*)&r[ 0 ], (unsigned*)&r[ 1 ], (unsigned*)&r[ 2 ], (unsigned*)&r[ 3 ] );
#endif

	const auto	features = r[ 2 ];
	const auto	hasFma = ( features & ( 1 << 12 ) ) != 0;
	const auto	hasAvx = ( features & ( 1 << 28 ) ) != 0;
	const auto	hasXgetbv = ( features & ( 1 << 27 ) ) != 0;

	// The system has to save the wider registers as well
	unsigned long long	savedRegisters = 0;
	if ( hasXgetbv )
	{
	#if defined(_MSC_VER)
		savedRegisters = _xgetbv ( 0 );
	#else
		// The intrinsic would need -mxsave
		unsigned	low, high;
		__asm__ __volatile__ ( "xgetbv" : "=a"( low ), "=d"( high ) : "c"( 0 ) );
		savedRegisters = ( (unsigned long long)high << 32 ) | low;
	#endif
	}
	const auto	savesYmm = ( savedRegisters & 0x06 ) == 0x06;

	auto	hasAvx2 = false;
	if ( maxLeaf >= 7 )
	{
	#if defined(_MSC_VER)
		__cpuidex ( r, 7, 0 );
	#else
		__get_cpuid_count ( 7, 0, (unsigned*)&r[ 0 ], (unsigned*)&r[ 1 ], (unsigned*)&r[ 2 ], (unsigned*)&r[ 3 ] );
	#endif
		hasAvx2 = ( r[ 1 ] & ( 1 << 5 ) ) != 0;
	}

	if ( hasAvx2 && hasFma && savesYmm )	return SIMD_AVX2;
	if ( hasAvx && savesYmm )				return SIMD_AVX;
	return SIMD_SSE42;
}
#else
[[ nodiscard ]] inline SimdLevel detectSimdLevel () noexcept	{	return SIMD_NEON;	}
#endif
//-----------------------------------------------------------------------------

[[ nodiscard ]] inline SimdLevel simdLevel () noexcept
{
	static const auto	level = detectSimdLevel ();
	return level;
}
//-----------------------------------------------------------------------------

}
