#ifndef	LMODEL_H
#define LMODEL_H

#include "common.h"

//////////////////////////////////////////////////////////////////////////////////////////
// net475 (DG, PBR-lite, dg_plan 3.1): блик - GGX (Trowbridge-Reitz, Smith-Schlick, Френель Шлика F0 = 0,04) вместо
// таблицы материала; диффузный свет - как был (таблица s_material, .x - характер материалов ЗП сохраняется).
// Шероховатость - из блеска G-буфера (dg_gb_gloss, rt_Normal.z): lerp(dg_pbr.y, dg_pbr.z, блеск).
// dg_pbr: x - вкл (1/0), y - шероховатость при блеске 0, z - при блеске 1, w - сила блика.
// Блик уже без умножения на блеск в сборке 1 (combine_1, dg_pbr.x)
// dg_pbr, dg_pbr2, dg_metal - common_functions.h (net477: их берёт и hmodel.h)
float dg_ggx_spec_r( float3 N, float3 V, float3 L, float r, float metal );
float dg_ggx_spec( float3 N, float3 V, float3 L, float gloss, float metal )
{
	return dg_ggx_spec_r( N, V, L, dg_roughness( gloss ), metal );
}
float dg_ggx_spec_r( float3 N, float3 V, float3 L, float r, float metal )
{
	float3 H	= normalize( L + V );
	float nl	= saturate( dot( N, L ) );
	float nv	= max( dot( N, V ), 1e-3 );
	float nh	= saturate( dot( N, H ) );
	float vh	= saturate( dot( V, H ) );
	float a		= r * r;
	float a2	= a * a;
	float d		= nh * nh * ( a2 - 1.0 ) + 1.0;
	float D		= a2 / ( 3.14159265 * d * d );
	float k		= ( r + 1.0 ) * ( r + 1.0 ) / 8.0;
	float G		= ( nl / ( nl * ( 1.0 - k ) + k ) ) * ( nv / ( nv * ( 1.0 - k ) + k ) );
	float F0	= lerp( 0.04, 1.0, metal );	// металл: F0 - его цвет, в сборке блик x альбедо (dg_metal_tint)
	float F		= F0 + ( 1.0 - F0 ) * pow( 1.0 - vh, 5.0 );
	// Ламберт у X-Ray без 1/pi - блик в той же шкале (x pi)
	return D * G * F / ( 4.0 * nv ) * 3.14159265 * dg_pbr.w;
}
float4 dg_light( float m, float3 N, float3 V, float3 L )
{
	float3 H	= normalize( L + V );
	float4 t	= s_material.Sample( smp_material, float3( dot( L, N ), dot( H, N ), m ) ).xxxy;
#ifdef DG_GBUFFER2
	if ( dg_pbr.x > 0.5 )
	{
		float metal = dg_metal( m );
		// net1029: мокрое (дождь, мокрая кладка net1026: блеск в альбедо выше блеска G-буфера) - блик источника
		// узкий, как отражение окружения (hmodel/SSR, net483): шероховатость к 0,05
		t.w		= dg_ggx_spec_r( N, V, L, dg_wet_roughness( dg_roughness( dg_gb_wet > 0.0 ? dg_gb_gloss_dry : dg_gb_gloss ), dg_gb_wet, dg_gb_gloss, saturate( dot( N, V ) ) ), metal );	// net1030
		t.xyz	*= lerp( 1.0, dg_pbr2.y, metal );	// у металла диффузного нет (P3 - отражение окружения)
	}
	// net484: листва - тонкий полупрозрачный лист: мягкий терминатор (обёртка), просвет сзади (сильнее по линии на
	// источник), блик шероховатый и слабый - иначе шумные нормали кроны ловят пики GGX и верх белеет
	if ( dg_gb_foliage > 0.5 )
	{
		float nl	= dot( N, L );
		float wrap	= dg_foliage.y;
		float d		= saturate( ( nl + wrap ) / ( 1.0 + wrap ) );
		float tr	= saturate( -nl ) * dg_foliage.z * ( 0.3 + 0.7 * pow( saturate( -dot( V, L ) ), 4.0 ) );
		t.xyz		= ( d + tr ) * dg_foliage2.y;
		if ( dg_pbr.x > 0.5 )
			t.w		= dg_ggx_spec_r( N, V, L, max( dg_roughness( dg_gb_gloss ), dg_foliage2.x ), 0.0 ) * dg_foliage.w;
		else
			t.w		*= dg_foliage.w;
	}
	// net486: кожа - подповерхностное рассеяние дешёвым приближением: обёртка по каналам (красный проникает глубже -
	// тёплый мягкий терминатор вместо резкой границы), блик - жирная кожа (F0 0,028, шероховатость не ниже dg_skin.z)
	if ( dg_gb_skin > 0.5 )
	{
		float	nl	= dot( N, L );
		// net489: dg_skin2.x - разница каналов (0 - серая обёртка, 1 - красный глубже всего)
		float3	w	= dg_skin.y * lerp( float3( 1.0, 1.0, 1.0 ), float3( 1.0, 0.35, 0.2 ), dg_skin2.x );
		t.xyz		= saturate( ( nl + w ) / ( 1.0 + w ) );
		float	sp	= dg_pbr.x > 0.5 ? dg_ggx_spec_r( N, V, L, max( dg_roughness( dg_gb_gloss ), dg_skin.z ), 0.0 ) : t.w;
		t.w			= sp * 0.7 * dg_skin.w;	// 0,7 = F0 кожи 0,028 / 0,04
	}
#endif
	return t;
}

// Lighting formulas			// 
float4 plight_infinity( float m, float3 pnt, float3 normal, float3 light_direction )
{
  	float3 N			= normal;							// normal 
  	float3 V 		= -normalize	(pnt);					// vector2eye
  	float3 L 		= -light_direction;						// vector2light
	return dg_light( m, N, V, L );	// net475
}
/*
float plight_infinity2( float m, float3 pnt, float3 normal, float3 light_direction )
{
  	float3 N		= normal;							// normal 
  	float3 V 	= -normalize		(pnt);		// vector2eye
  	float3 L 	= -light_direction;					// vector2light
 	float3 H		= normalize			(L+V);			// float-angle-vector 
	float3 R     = reflect         	(-V,N);
	float 	s	= saturate(dot(L,R));
			s	= saturate(dot(H,N));
	float 	f 	= saturate(dot(-V,R));
			s  *= f;
	float4	r	= tex3D 			(s_material,	float3( dot(L,N), s, m ) );	// sample material
			r.w	= pow(saturate(s),4);
  	return	r	;
}
*/

float4 plight_local( float m, float3 pnt, float3 normal, float3 light_position, float light_range_rsq, out float rsqr )
{
  	float3 N		= normal;							// normal 
  	float3 L2P 	= pnt-light_position;                         		// light2point 
  	float3 V 	= -normalize	(pnt);					// vector2eye
  	float3 L 	= -normalize	((float3)L2P);					// vector2light
  	float3 H		= normalize	(L+V);						// float-angle-vector
		rsqr	= dot		(L2P,L2P);					// distance 2 light (squared)
  	float  att 	= saturate	(1 - rsqr*light_range_rsq);			// q-linear attenuate
	float4 light	= dg_light( m, N, V, L );	// net475
#ifdef DG_GBUFFER2
	light	*= dg_gb_cav;	// net1033 (A(1)): швы и впадины рельефа - в тени соседних кирпичей для источников
#endif
  	return att*light;
}

//	TODO: DX10: Remove path without blending
float4 blendp( float4 value, float4 tcp)
{
//	#ifndef FP16_BLEND  
//		value 	+= (float4)tex2Dproj 	(s_accumulator, tcp); 	// emulate blend
//	#endif
	return 	value;
}

float4 blend( float4 value, float2 tc)
{
//	#ifndef FP16_BLEND  
//		value 	+= (float4)tex2D 	(s_accumulator, tc); 	// emulate blend
//	#endif
	return 	value;
}

#endif