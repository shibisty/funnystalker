// net547 (doc/dg_plan.md 3.13): процедурный шум - HLSL-двойник xrCore/Math/Noise.hpp (те же функции, те же числа:
// сверка ЦП/GPU - xrTests «noise: GPU matches CPU»). Хэш pcg4d без таблиц; float-путь - для картинки.
// Тайлинг: period > 0 по оси - решётка по модулю периода; 0 - без тайлинга.
// Подключается и в шейдеры движка, и в вычислительные DG (текст файла), поэтому без зависимостей от common.h.
#ifndef DG_NOISE_H
#define DG_NOISE_H

uint4 xn_pcg4d( uint4 v )
{
	v = v * 1664525u + 1013904223u;
	v.x += v.y * v.w;
	v.y += v.z * v.x;
	v.z += v.x * v.y;
	v.w += v.y * v.z;
	v ^= v >> 16u;
	v.x += v.y * v.w;
	v.y += v.z * v.x;
	v.z += v.x * v.y;
	v.w += v.y * v.z;
	return v;
}

uint xn_hash( uint a, uint b, uint c, uint seed ) { return xn_pcg4d( uint4( a, b, c, seed ) ).x; }

float xn_unit( uint h ) { return float( h >> 8 ) * ( 1.0 / 16777216.0 ); }

uint xn_seed_mix( uint parent, uint v ) { return xn_pcg4d( uint4( parent, v, 0x9E3779B9u, 0x7F4A7C15u ) ).x; }

// HLSL считает обе ветви ?: - при period 0 (константа) компилятор видит деление на 0: модуль по max(period, 1)
int xn_wrap( int i, int period )
{
	const int p = max( period, 1 );
	return period > 0 ? ( ( i % p ) + p ) % p : i;
}
float xn_fade( float t ) { return t * t * t * ( t * ( t * 6.0 - 15.0 ) + 10.0 ); }
float xn_mix( float a, float b, float t ) { return a + ( b - a ) * t; }

uint4 xn_cell( int3 c, uint seed, int3 period )
{
	return xn_pcg4d( uint4( asuint( xn_wrap( c.x, period.x ) ), asuint( xn_wrap( c.y, period.y ) ),
		asuint( xn_wrap( c.z, period.z ) ), seed ) );
}

float xn_grad( uint h, float x, float y, float z )
{
	const uint k = h & 15u;
	const float u = k < 8u ? x : y;
	const float v = k < 4u ? y : ( ( k == 12u || k == 14u ) ? x : z );
	return ( ( k & 1u ) == 0u ? u : -u ) + ( ( k & 2u ) == 0u ? v : -v );
}

float xn_value3( float3 p, uint seed, int3 period )
{
	const float3 f = floor( p );
	const int3 i = int3( f );
	const float3 t = float3( xn_fade( p.x - f.x ), xn_fade( p.y - f.y ), xn_fade( p.z - f.z ) );
	float c[8];
	[unroll] for ( int k = 0; k < 8; ++k )
		c[k] = xn_unit( xn_cell( i + int3( k & 1, ( k >> 1 ) & 1, k >> 2 ), seed, period ).x ) * 2.0 - 1.0;
	const float x00 = xn_mix( c[0], c[1], t.x ), x10 = xn_mix( c[2], c[3], t.x );
	const float x01 = xn_mix( c[4], c[5], t.x ), x11 = xn_mix( c[6], c[7], t.x );
	return xn_mix( xn_mix( x00, x10, t.y ), xn_mix( x01, x11, t.y ), t.z );
}

float xn_perlin3( float3 p, uint seed, int3 period )
{
	const float3 f = floor( p );
	const int3 i = int3( f );
	const float3 d = p - f;
	const float3 t = float3( xn_fade( d.x ), xn_fade( d.y ), xn_fade( d.z ) );
	float c[8];
	[unroll] for ( int k = 0; k < 8; ++k )
	{
		const int3 o = int3( k & 1, ( k >> 1 ) & 1, k >> 2 );
		c[k] = xn_grad( xn_cell( i + o, seed, period ).x, d.x - float( o.x ), d.y - float( o.y ), d.z - float( o.z ) );
	}
	const float x00 = xn_mix( c[0], c[1], t.x ), x10 = xn_mix( c[2], c[3], t.x );
	const float x01 = xn_mix( c[4], c[5], t.x ), x11 = xn_mix( c[6], c[7], t.x );
	return xn_mix( xn_mix( x00, x10, t.y ), xn_mix( x01, x11, t.y ), t.z );
}

float xn_worley3( float3 p, uint seed, int3 period )
{
	const float3 f = floor( p );
	const int3 i = int3( f );
	const float3 d = p - f;
	float best = 3.0;
	[loop] for ( int z = -1; z <= 1; ++z )
		[unroll] for ( int y = -1; y <= 1; ++y )
			[unroll] for ( int x = -1; x <= 1; ++x )
			{
				const uint4 h = xn_cell( i + int3( x, y, z ), seed, period );
				const float3 q = float3( float( x ) + xn_unit( h.x ) - d.x, float( y ) + xn_unit( h.y ) - d.y,
					float( z ) + xn_unit( h.z ) - d.z );
				const float dd = q.x * q.x + q.y * q.y + q.z * q.z;
				best = dd < best ? dd : best;
			}
	const float r = sqrt( best );
	return r < 1.0 ? r : 1.0;
}

// k: 0 - value, 1 - perlin, 2 - worley
float xn_base( uint k, float3 p, uint seed, int3 period )
{
	if ( k == 0u )
		return xn_value3( p, seed, period );
	if ( k == 2u )
		return xn_worley3( p, seed, period );
	return xn_perlin3( p, seed, period );
}

float xn_fbm3( float3 p, int octaves, uint seed, int3 period, uint k, float gain )
{
	float sum = 0.0, amp = 1.0, norm = 0.0, f = 1.0;
	[loop] for ( int o = 0; o < octaves; ++o )
	{
		const int3 per = period * int( f );
		sum += amp * xn_base( k, p * f, seed + uint( o ), per );
		norm += amp;
		amp *= gain;
		f *= 2.0;
	}
	return norm > 0.0 ? sum / norm : 0.0;
}

float xn_ridged3( float3 p, int octaves, uint seed, int3 period, float gain )
{
	float sum = 0.0, amp = 1.0, norm = 0.0, f = 1.0;
	[loop] for ( int o = 0; o < octaves; ++o )
	{
		const int3 per = period * int( f );
		const float n = 1.0 - abs( xn_perlin3( p * f, seed + uint( o ), per ) );
		sum += amp * n * n;
		norm += amp;
		amp *= gain;
		f *= 2.0;
	}
	return norm > 0.0 ? sum / norm : 0.0;
}

float3 xn_warp3( float3 p, float strength, uint seed )
{
	return p + strength * float3( xn_perlin3( p, xn_seed_mix( seed, 1u ), 0 ), xn_perlin3( p, xn_seed_mix( seed, 2u ), 0 ),
		xn_perlin3( p, xn_seed_mix( seed, 3u ), 0 ) );
}

float3 xn_curl3( float3 p, uint seed, float e )
{
	const uint sa = xn_seed_mix( seed, 11u ), sb = xn_seed_mix( seed, 12u ), sc = xn_seed_mix( seed, 13u );
	const float3 ex = float3( e, 0, 0 ), ey = float3( 0, e, 0 ), ez = float3( 0, 0, e );
	const float k = 1.0 / ( 2.0 * e );
	const float dAy = ( xn_perlin3( p + ey, sa, 0 ) - xn_perlin3( p - ey, sa, 0 ) ) * k;
	const float dAz = ( xn_perlin3( p + ez, sa, 0 ) - xn_perlin3( p - ez, sa, 0 ) ) * k;
	const float dBx = ( xn_perlin3( p + ex, sb, 0 ) - xn_perlin3( p - ex, sb, 0 ) ) * k;
	const float dBz = ( xn_perlin3( p + ez, sb, 0 ) - xn_perlin3( p - ez, sb, 0 ) ) * k;
	const float dCx = ( xn_perlin3( p + ex, sc, 0 ) - xn_perlin3( p - ex, sc, 0 ) ) * k;
	const float dCy = ( xn_perlin3( p + ey, sc, 0 ) - xn_perlin3( p - ey, sc, 0 ) ) * k;
	return float3( dCy - dBz, dAz - dCx, dBx - dAy );
}

#endif // DG_NOISE_H
