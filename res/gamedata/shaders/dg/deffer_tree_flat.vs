#include "common.h"

#include "dg_tree_inst.h"	// net471: m_xform, m_xform_v, c_scale, c_bias, c_sun - по экземпляру
uniform float4 		consts; 	// {1/quant,1/quant,???,???}
uniform float4 		wind,wave;
#ifdef DG_VELOCITY
uniform float4 		wave_prev, wind_prev;	// net439 (DG): волна и ветер прошлого кадра (векторы движения)
#endif

v2p_flat main (v_tree I, uint iid : SV_InstanceID)
{
	dg_tree_load( iid );	// net471
	I.Nh	=	unpack_D3DCOLOR(I.Nh);
	I.T		=	unpack_D3DCOLOR(I.T);
	I.B		=	unpack_D3DCOLOR(I.B);

	v2p_flat 		o;

	// Transform to world coords
	float3 	pos		= mul		(m_xform, I.P);

	//
	float 	base 	= m_xform._24;			// take base height from matrix
	float 	dp		= calc_cyclic  (wave.w+dot(pos,(float3)wave));
	float 	H 		= pos.y - base;			// height of vertex (scaled, rotated, etc.)
	float 	frac 	= I.tc.z*consts.x;		// fractional (or rigidity)
	float 	inten 	= H * dp;			// intensity
	float2 	result	= calc_xz_wave	(wind.xz*inten, frac);
#ifdef		USE_TREEWAVE
			result	= 0;
#endif
	float4 	f_pos 	= float4(pos.x+result.x, pos.y, pos.z+result.y, 1);
#ifdef DG_VELOCITY
	// net439: где вершина была в прошлом кадре - та же волна с волной и ветром прошлого кадра
	float2 	result_prev	= calc_xz_wave	(wind_prev.xz*H*calc_cyclic(wave_prev.w+dot(pos,(float3)wave_prev)), frac);
#ifdef		USE_TREEWAVE
			result_prev	= 0;
#endif
	float3 	disp_w 	= float3(result.x - result_prev.x, 0, result.y - result_prev.y);
#endif

	// Final xform(s)
	// Final xform
	float3	Pe		= mul		(m_V,  f_pos				);
	float 	hemi 	= I.Nh.w*c_scale.w + c_bias.w;
    //float 	hemi 	= I.Nh.w;
	o.hpos			= mul		(m_VP, f_pos				);
	o.N 			= mul		((float3x3)m_xform_v, unpack_bx2(I.Nh)	);
	o.tcdh 			= float4	((I.tc * consts).xyyy		);
	o.position		= float4	(Pe, DG_FOLIAGE_HEMI( hemi )	);	// net484: метка листвы (G-буфер 2)
#ifdef DG_VELOCITY
	o.disp			= mul		((float3x3)m_V, disp_w);	// net439
#endif

#if defined(USE_R2_STATIC_SUN) && !defined(USE_LM_HEMI)
	float 	suno 	= I.Nh.w * c_sun.x + c_sun.y	;
	o.tcdh.w		= suno;					// (,,,dir-occlusion)
#endif

	#ifdef USE_TDETAIL
	o.tcdbump	= o.tcdh*dt_params;					// dt tc
	#endif

	return o;
}
FXVS;
