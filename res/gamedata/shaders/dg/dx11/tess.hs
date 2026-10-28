#include "common.h"
#include "DX11\tess.h"

HS_CONSTANT_DATA_OUTPUT PatchConstantsHS( 
    InputPatch<p_bumped, 3> ip,
    uint PatchID : SV_PrimitiveID )
{	
    HS_CONSTANT_DATA_OUTPUT Output;

#ifdef DG_POM_TESS
	float	dg_inside_h	= 0.0;	// net1050: внутренний множитель от высоты (0 - не задан)
	// net1017: по рёбрам - SV_TessFactor[0] - ребро без вершины 0 (1-2), [1] - (2-0), [2] - (0-1)
	// net1041: дальность - от камеры по миру (dg_wpos): одинаково в проходе G-буфера и в карте теней (там вид - источника)
#ifdef DG_TESS_NODISP
	Output.Edges[0]	= 1.0;	// net1044 (T3): только Phong - деление по изгибу ниже
	Output.Edges[1]	= 1.0;
	Output.Edges[2]	= 1.0;
#else
	Output.Edges[0]	= dg_edge_factor( ip[1].dg_wpos, ip[2].dg_wpos );
	Output.Edges[1]	= dg_edge_factor( ip[2].dg_wpos, ip[0].dg_wpos );
	Output.Edges[2]	= dg_edge_factor( ip[0].dg_wpos, ip[1].dg_wpos );
#if !defined(DG_TERRAIN_TESS)
	if ( dg_pom_tess2.w > 0.0 )
	{
		// net1050: множитель - от высоты (ровные места не делятся)
		float	amp, mip;
		dg_relief_patch( ip[0].dg_wpos, ip[1].dg_wpos, ip[2].dg_wpos, ip[0].tcdh.xy, ip[1].tcdh.xy, ip[2].tcdh.xy, amp, mip );
		const float2	t0	= ip[0].tcdh.xy, t1 = ip[1].tcdh.xy, t2 = ip[2].tcdh.xy;
		const float		r0	= dg_relief_edge_w( ip[1].dg_wpos, ip[2].dg_wpos, t1, t2 );	// net1059: только по ребру
		const float		r1	= dg_relief_edge_w( ip[2].dg_wpos, ip[0].dg_wpos, t2, t0 );
		const float		r2	= dg_relief_edge_w( ip[0].dg_wpos, ip[1].dg_wpos, t0, t1 );
		const float2	tc	= ( t0 + t1 + t2 ) / 3.0;
		const float		ri	= max( max( r0, r1 ), max( r2, max( dg_relief_weight( dg_relief_spread( tc, t0, mip ), amp ),
			max( dg_relief_weight( dg_relief_spread( tc, t1, mip ), amp ), dg_relief_weight( dg_relief_spread( tc, t2, mip ), amp ) ) ) ) );
		dg_inside_h	= 1.0 + ( max( Output.Edges[0], max( Output.Edges[1], Output.Edges[2] ) ) - 1.0 ) * ri;
		Output.Edges[0]	= 1.0 + ( Output.Edges[0] - 1.0 ) * r0;
		Output.Edges[1]	= 1.0 + ( Output.Edges[1] - 1.0 ) * r1;
		Output.Edges[2]	= 1.0 + ( Output.Edges[2] - 1.0 ) * r2;
	}
#endif
#endif
	Output.dg_rel	= max( dg_inside_h, max( Output.Edges[0], max( Output.Edges[1], Output.Edges[2] ) ) );	// net1056: до Phong
#ifdef DG_TESS_PHONG
	{
		// net1044: нормали вершин (вид) - деление там, где контур изгибается
		const float3	n0	= float3( ip[0].M1.z, ip[0].M2.z, ip[0].M3.z );
		const float3	n1	= float3( ip[1].M1.z, ip[1].M2.z, ip[1].M3.z );
		const float3	n2	= float3( ip[2].M1.z, ip[2].M2.z, ip[2].M3.z );
		// net1056: вес жёсткости вершин (коробки не раздуваем)
		const float3	nf	= dg_phong_face( ip[0].position.xyz, ip[1].position.xyz, ip[2].position.xyz );
		const float		sg	= dg_phong_sgn( nf, n0, n1, n2 );
		const float		h0	= dg_phong_vw( n0, nf, sg ), h1 = dg_phong_vw( n1, nf, sg ), h2 = dg_phong_vw( n2, nf, sg );
		Output.Edges[0]	= max( Output.Edges[0], dg_phong_edge( ip[1].dg_wpos, ip[2].dg_wpos, n1, n2, min( h1, h2 ) ) );
		Output.Edges[1]	= max( Output.Edges[1], dg_phong_edge( ip[2].dg_wpos, ip[0].dg_wpos, n2, n0, min( h2, h0 ) ) );
		Output.Edges[2]	= max( Output.Edges[2], dg_phong_edge( ip[0].dg_wpos, ip[1].dg_wpos, n0, n1, min( h0, h1 ) ) );
	}
#endif
	Output.Inside	= max( dg_inside_h, max( Output.Edges[0], max( Output.Edges[1], Output.Edges[2] ) ) );
	if ( dg_pom_tess.w > 0.5 && dg_pom_tess.w < 1.5 )	// net1022: r_pom_tess_debug 1 - без деления (проверка конвейера)
		Output.Edges[0] = Output.Edges[1] = Output.Edges[2] = Output.Inside = 1.0;
#else
	ComputeTessFactor(Output.Edges, Output.Inside);
#endif
	
#ifdef TESS_PN
	float3 N[3] =
	{
		normalize(float3(ip[0].M1.z, ip[0].M2.z, ip[0].M3.z)),
		normalize(float3(ip[1].M1.z, ip[1].M2.z, ip[1].M3.z)),
		normalize(float3(ip[2].M1.z, ip[2].M2.z, ip[2].M3.z))
	};
	
	float3 P[3] = 
	{
		ip[0].position.xyz,
		ip[1].position.xyz,
		ip[2].position.xyz
	};
	
	ComputePNPatch(P, N, Output.patch);
	
//Discard back facing patches
#	ifndef TESS_HM
	bool doDiscard = (N[0].z>0.1) && (N[1].z>0.1) && (N[2].z>0.1) 
			&& (Output.patch.f3N110.z>0.1) && (Output.patch.f3N011.z>0.1) && (Output.patch.f3N101.z>0.1)
			&& (P[0].z>5) && (P[1].z>5) && (P[2].z>5);
			
	if (doDiscard)
		Output.Edges[0]= Output.Edges[1]=Output.Edges[2]=Output.Inside=-1;
#	endif
	
#endif

//	Data for interpolation in screen space
//	float w0 = mul(m_P, float4(ip[2].position.xyz, 1)).w;
//	float w1 = mul(m_P, float4(ip[1].position.xyz, 1)).w;
//	float w2 = mul(m_P, float4(ip[0].position.xyz, 1)).w;
	
//	Output.www = float3(w0, w1, w2);
	
    return Output;
}

[domain("tri")]
#ifdef DG_POM_TESS
[partitioning("fractional_odd")]	// net1017: плавно, без скачков степеней двойки
#else
[partitioning("pow2")]
#endif
[outputtopology("triangle_ccw")]
[outputcontrolpoints(3)]
[patchconstantfunc("PatchConstantsHS")]
p_bumped main( InputPatch<p_bumped, 3> ip, 
                           uint i : SV_OutputControlPointID,
                           uint PatchID : SV_PrimitiveID )
{
    p_bumped ouput;

	ouput.tcdh	= ip[i].tcdh;
	ouput.position	= ip[i].position;
	ouput.M1		= ip[i].M1;
	ouput.M2		= ip[i].M2;
	ouput.M3		= ip[i].M3;
#ifdef USE_TDETAIL
	ouput.tcdbump	= ip[i].tcdbump;
#endif
#ifdef USE_LM_HEMI
	ouput.lmh		= ip[i].lmh;
#endif
#ifdef DG_VELOCITY
	ouput.disp		= ip[i].disp;	// net439
#endif
#ifdef DG_POM_TESS
	ouput.dg_tres	= 0;	// net1025
	ouput.dg_wpos	= ip[i].dg_wpos;	// net1041
#endif
#ifdef DG_GD_BINDLESS
	ouput.dg_mat	= ip[i].dg_mat;	// net1020: номер материала (bindless, GD2.3) - без него пиксельный читал мусор
#endif
	
    return ouput;
}


