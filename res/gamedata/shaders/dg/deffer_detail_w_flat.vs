#include "common.h"

uniform float4 		consts; // {1/quant,1/quant,diffusescale,ambient}
uniform float4 		wave; 	// cx,cy,cz,tm
uniform float4 		dir2D; 
uniform float4 		wind_bias;	// net375: xz - lean along the world wind, w - trample strength
uniform float4 		benders[8];	// net375: who tramples the grass: xyz - feet, w - radius (0 - none)
#ifdef DG_VELOCITY
uniform float4 		wave_prev, dir2D_prev, wind_bias_prev;	// net439 (DG): прошлый кадр (векторы движения)
#endif
//uniform float4 		array	[200] : register(c12);
//tbuffer DetailsData
//{
	uniform float4 		array[256*4]; // net344: 256 instances per draw (engine falls back to 61 with an old shader)
//}
// net508 (G4.2): трава на GPU - экземпляры из буфера (вычислительный шейдер раскладки), область вида x качания
StructuredBuffer<float4>	dg_grass_inst	: register(t8);
StructuredBuffer<uint>		dg_grass_base	: register(t9);
uniform float4 		dg_grass;	// x - 1: экземпляр из буфера по SV_InstanceID, y - область (вид * 3 + качание)

v2p_flat 	main (v_detail v, uint iid : SV_InstanceID)
{
	v2p_flat 		O;
	// index
	int 	i 	= v.misc.w;
	float4  m0, m1, m2, c0;
	if (dg_grass.x > 0.5)
	{
		// net508: экземпляр из буфера GPU (копия 0 модели в VB, misc.w = 0)
		uint b 	= (dg_grass_base[uint(dg_grass.y)] + iid) * 4;
		m0 	= dg_grass_inst[b + 0];
		m1 	= dg_grass_inst[b + 1];
		m2 	= dg_grass_inst[b + 2];
		c0 	= dg_grass_inst[b + 3];
	}
	else
	{
		m0 	= array[i+0];
		m1 	= array[i+1];
		m2 	= array[i+2];
		c0 	= array[i+3];
	}

	// Transform pos to world coords
	float4 	pos;
 	pos.x 		= dot	(m0, v.pos);
 	pos.y 		= dot	(m1, v.pos);
 	pos.z 		= dot	(m2, v.pos);
	pos.w 		= 1;

	// 
	float 	base 	= m1.w;
	float 	dp	= calc_cyclic   (dot(pos,wave));
	float 	H 	= pos.y - base;			// height of vertex (scaled)
	float 	frac 	= v.misc.z*consts.x;		// fractional
	float 	inten 	= H * dp;
	float2 	result	= calc_xz_wave	(dir2D.xz*inten + wind_bias.xz*H,frac);	// net375: + lean along the wind
#ifdef DG_VELOCITY
	// net439: прошлый кадр - та же волна с прошлыми волной, ветром и наклоном (примятие - общее, сокращается)
	float2 	result_prev	= calc_xz_wave	(dir2D_prev.xz*H*calc_cyclic(dot(pos,wave_prev)) + wind_bias_prev.xz*H, frac);
	float3 	disp_w	= float3(result.x - result_prev.x, 0, result.y - result_prev.y);
#endif
	// net375: trampling - grass near the feet bends away from them and lies down
	float2 	push	= float2(0.0, 0.0);
	float 	lay	= 0.0;
	for (int b = 0; b < 8; ++b)
	{
		float2 	d	= pos.xz - benders[b].xz;
		float 	dist	= length(d);
		float 	r	= max(benders[b].w, 0.001);
		float 	k	= saturate(1.0 - dist/r) * step(abs(pos.y - benders[b].y), 2.0) * step(0.001, benders[b].w);
		push	+= d/max(dist, 0.05) * k;
		lay	= max(lay, k);
	}
	float 	tr	= H*frac*wind_bias.w;
	pos		= float4(pos.x+result.x+push.x*tr*0.8, pos.y-lay*tr*0.6, pos.z+result.y+push.y*tr*0.8, 1);

	// Normal in world coords
	float3 	norm;	//	= float3(0,1,0);
		norm.x 	= pos.x - m0.w	;
		norm.y 	= pos.y - m1.w	+ .75f;	// avoid zero
		norm.z	= pos.z - m2.w	;

	// Final out
	float4	Pp 	= mul		(m_WVP,	pos				);
	O.hpos 		= Pp;
	O.N 		= mul		(m_WV,  normalize(norm)	);
	float3	Pe	= mul		(m_WV,  pos				);
//	O.tcdh 		= float4	((v.misc * consts).xy	);
	O.tcdh 		= float4	((v.misc * consts).xyyy );

# if defined(USE_R2_STATIC_SUN)
	O.tcdh.w	= c0.x;								// (,,,dir-occlusion)
# endif
	O.position	= float4	(Pe, 		DG_FOLIAGE_HEMI( c0.w )	);	// net484: метка листвы (трава)
#ifdef DG_VELOCITY
	O.disp		= mul		((float3x3)m_WV, disp_w);	// net439
#endif

	return O;
}
FXVS;
