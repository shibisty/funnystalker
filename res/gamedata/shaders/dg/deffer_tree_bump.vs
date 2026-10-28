#include "common.h"

#include "dg_tree_inst.h"	// net471: m_xform, m_xform_v, c_scale, c_bias, c_sun - по экземпляру
uniform float4 		consts; 	// {1/quant,1/quant,???,???}
uniform float4 		wind,wave;
#ifdef DG_VELOCITY
uniform float4 		wave_prev, wind_prev;	// net439 (DG): волна и ветер прошлого кадра (векторы движения)
#endif

v2p_bumped 	main 	(v_tree I, DG_TREE_IID)
{
	DG_TREE_LOAD;	// net471
	I.Nh	=	unpack_D3DCOLOR(I.Nh);
	I.T		=	unpack_D3DCOLOR(I.T);
	I.B		=	unpack_D3DCOLOR(I.B);

	// Transform to world coords
	float3 	pos		= mul			(m_xform, I.P);

	//
	float 	base 	= m_xform._24	;		// take base height from matrix
	float 	dp		= calc_cyclic  	(wave.w+dot(pos,(float3)wave));
	float 	H 		= pos.y - base	;		// height of vertex (scaled, rotated, etc.)
	float 	frac 	= I.tc.z*consts.x;		// fractional (or rigidity)
	float 	inten 	= H * dp;				// intensity
	float2 	result	= calc_xz_wave	(wind.xz*inten, frac);
#ifdef		USE_TREEWAVE
			result	= 0;
#endif
	float4 	w_pos 	= float4(pos.x+result.x, pos.y, pos.z+result.y, 1);
#ifdef DG_VELOCITY
	// net439: где вершина была в прошлом кадре - та же волна с волной и ветром прошлого кадра
	float2 	result_prev	= calc_xz_wave	(wind_prev.xz*H*calc_cyclic(wave_prev.w+dot(pos,(float3)wave_prev)), frac);
#ifdef		USE_TREEWAVE
			result_prev	= 0;
#endif
	float3 	disp_w 	= float3(result.x - result_prev.x, 0, result.y - result_prev.y);
#endif
	float2 	tc 		= (I.tc * consts).xy;
	float 	hemi 	= I.Nh.w * c_scale.w + c_bias.w;
//	float 	hemi 	= I.Nh.w;

	// Eye-space pos/normal
	v2p_bumped 		O;
	float3	Pe		= mul		(m_V,  	w_pos		);
	O.tcdh 			= float4	(tc.xyyy			);
	O.hpos 			= mul		(m_VP,	w_pos		);
	O.position		= float4	(Pe, 	DG_FOLIAGE_HEMI( hemi )	);	// net484: метка листвы (G-буфер 2)
#ifdef DG_VELOCITY
	O.disp			= mul		((float3x3)m_V, disp_w);	// net439
#endif
#ifdef DG_POM_TESS
	O.dg_tres		= 0;			// net1044 (T5): кора стволов - доменный шейдер
	O.dg_wpos		= w_pos.xyz;	// net1044: точка в мире (с ветром) - дальность тесселяции
#endif

#if defined(USE_R2_STATIC_SUN) && !defined(USE_LM_HEMI)
	float 	suno 	= I.Nh.w * c_sun.x + c_sun.y	;
	O.tcdh.w		= suno;					// (,,,dir-occlusion)
#endif

	// Calculate the 3x3 transform from tangent space to eye-space
	// TangentToEyeSpace = object2eye * tangent2object
	//		     = object2eye * transpose(object2tangent) (since the inverse of a rotation is its transpose)
	float3 	N 		= unpack_bx4(I.Nh);	// just scale (assume normal in the -.5f, .5f)
	float3 	T 		= unpack_bx4(I.T);	//
	float3 	B 		= unpack_bx4(I.B);	//
	float3x3 xform	= mul	((float3x3)m_xform_v, float3x3(
						T.x,B.x,N.x,
						T.y,B.y,N.y,
						T.z,B.z,N.z
					));

	// The pixel shader operates on the bump-map in [0..1] range
	// Remap this range in the matrix, anyway we are pixel-shader limited :)
	// ...... [ 2  0  0  0]
	// ...... [ 0  2  0  0]
	// ...... [ 0  0  2  0]
	// ...... [-1 -1 -1  1]
	// issue: strange, but it's slower :(
	// issue: interpolators? dp4? VS limited? black magic?

	// Feed this transform to pixel shader
	O.M1 			= xform[0];
	O.M2 			= xform[1];
	O.M3 			= xform[2];

#ifdef 	USE_TDETAIL
	O.tcdbump		= O.tcdh * dt_params;		// dt tc
#endif

	return O;
}
FXVS;
