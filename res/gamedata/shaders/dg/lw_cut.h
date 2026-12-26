#ifndef LW_CUT_H
#define LW_CUT_H

// mm22 (doc/library_plan.md LW16): вырезание по прозрачности на мелких уровнях текстуры. Там прозрачность тонкого листа -
// среднее с пустотой вокруг, и порог съедает лист целиком: дальняя трава пропадала. Поэтому прозрачность растёт с уровнем:
// a * ( 1 + уровень * LW_KEEP ). Число подобрано по кадру лучами (вырез по самому подробному уровню, 512 путей на пиксель):
// при 0.04 густота листвы и травы сходится, при 0 они реже, при 0.1 - гуще. Та же формула у лучей - dg_library_rt.cpp,
// lw_keep: правка здесь требует правки там.
#define LW_KEEP 0.04

float lw_keep( Texture2DArray tex, float2 uv )
{
	float3	size;
	tex.GetDimensions( size.x, size.y, size.z );
	float2	gx	= ddx( uv ) * size.xy;
	float2	gy	= ddy( uv ) * size.xy;
	float	x	= dot( gx, gx );
	float	y	= dot( gy, gy );
	return 1.0 + max( 0.5 * log2( max( max( min( x, y ), max( x, y ) / 256.0 ), 1e-12 ) ), 0.0 ) * LW_KEEP;	// уровень - по узкой стороне пятна (анизотропия 16)
}
#endif
