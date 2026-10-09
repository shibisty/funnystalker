#include "common.h"

uniform float4 		consts; // {1/quant,1/quant,diffusescale,ambient}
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
#ifdef DG_VELOCITY
	O.disp = 0;	// net439: смещается только с камерой
#endif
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

	// Normal in world coords
	float3 	norm;	
		norm.x 	= pos.x - m0.w	;
		norm.y 	= pos.y - m1.w	+ .75f;	// avoid zero
		norm.z	= pos.z - m2.w	;

	// Final out
	float4	Pp 	= mul		(m_WVP,	pos				);
	O.hpos 		= Pp;
	O.N 		= mul		(m_WV,  normalize(norm)	);
	float3	Pe	= mul		(m_WV,  pos				);
	O.tcdh 		= float4	((v.misc * consts).xyyy	);

# if defined(USE_R2_STATIC_SUN)
	O.tcdh.w	= c0.x;								// (,,,dir-occlusion)
# endif

	O.position	= float4	(Pe, 		DG_FOLIAGE_HEMI( c0.w )	);	// net484: метка листвы (трава)

	return O;
}
FXVS;
