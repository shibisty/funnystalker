#ifndef	common_samplers_h_included
#define	common_samplers_h_included

//////////////////////////////////////////////////////////////////////////////////////////
// Geometry phase / deferring               	//

sampler 	smp_nofilter;   //	Use D3DTADDRESS_CLAMP,	D3DTEXF_POINT,			D3DTEXF_NONE,	D3DTEXF_POINT 
sampler 	smp_rtlinear;	//	Use D3DTADDRESS_CLAMP,	D3DTEXF_LINEAR,			D3DTEXF_NONE,	D3DTEXF_LINEAR 
sampler 	smp_linear;		//	Use	D3DTADDRESS_WRAP,	D3DTEXF_LINEAR,			D3DTEXF_LINEAR,	D3DTEXF_LINEAR
sampler 	smp_base;		//	Use D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC, 	D3DTEXF_LINEAR,	D3DTEXF_ANISOTROPIC

Texture2D 	s_base;		//	smp_base
#ifdef USE_MSAA
Texture2DMS<float4, MSAA_SAMPLES>	s_generic;	//	smp_generic
#else
Texture2D   s_generic;
#endif
Texture2D 	s_bump;             	//
Texture2D 	s_bumpX;                //
Texture2D 	s_detail;               //
Texture2D 	s_detailBump;           //	
Texture2D 	s_detailBumpX;          //	Error for bump detail
//Texture2D 	s_bumpD;                //
Texture2D 	s_hemi;             	//

Texture2D 	s_mask;             	//

Texture2D 	s_dt_r;                	//
Texture2D 	s_dt_g;                	//
Texture2D 	s_dt_b;                	//
Texture2D 	s_dt_a;                	//

Texture2D 	s_dn_r;                	//
Texture2D 	s_dn_g;                	//
Texture2D 	s_dn_b;                	//
Texture2D 	s_dn_a;                	//

//////////////////////////////////////////////////////////////////////////////////////////
// Lighting/shadowing phase                     //

sampler 	smp_material;

//uniform sampler2D       s_depth;                //
#ifdef USE_MSAA
Texture2DMS<float4, MSAA_SAMPLES>	s_position;	//	smp_nofilter or Load
Texture2DMS<float4, MSAA_SAMPLES>	s_normal;	//	smp_nofilter or Load
#else
Texture2D	s_position;	//	smp_nofilter or Load
Texture2D	s_normal;	//	smp_nofilter or Load
#ifdef DG_GBUFFER2
// net467 (DG, G-буфер 2): физически - s_position (R32F: z вида, м) и s_normal (RGBA16: нормаль октаэдром xy,
// z - запас (шероховатость), w - hemi/материал). Шейдеры пути GBUFFER_OPTIMIZATION читают s_position как прежнюю
// упаковку (xy - нормаль, z - глубина, w - hemi/материал) - отдаём им её из двух текстур (gbuf_unpack_* в DG_GBUFFER2
// понимают новые xy и w). Имя s_position дальше - этот вид; привязка по имени - к настоящим текстурам
struct dg_gbuffer_view
{
	float pad;
	float4 Sample( SamplerState s, float2 tc )
	{
		float4 n = s_normal.Sample( s, tc );
		return float4( n.xy, s_position.Sample( s, tc ).x, n.w );
	}
	float4 SampleLevel( SamplerState s, float2 tc, float lod )
	{
		float4 n = s_normal.SampleLevel( s, tc, lod );
		return float4( n.xy, s_position.SampleLevel( s, tc, lod ).x, n.w );
	}
	float4 Load( int3 p )
	{
		float4 n = s_normal.Load( p );
		return float4( n.xy, s_position.Load( p ).x, n.w );
	}
	float4 Load( int3 p, int2 o )
	{
		float4 n = s_normal.Load( p, o );
		return float4( n.xy, s_position.Load( p, o ).x, n.w );
	}
	float4 Load( int3 p, int s, int3 o ) // HDAO (MSAA_SAMPLE_INDEX, смещение)
	{
		return Load( p, o.xy );
	}
	float4 GatherBlue( SamplerState s, float2 tc ) // HDAO: глубина
	{
		return s_position.GatherRed( s, tc );
	}
};
static dg_gbuffer_view dg_gbuffer_v;
#define s_position dg_gbuffer_v
#endif
#endif
Texture2D	s_lmap;		// 2D/???cube projector lightmap
Texture3D	s_material;	//	smp_material
//uniform sampler1D       s_attenuate;        	//


//////////////////////////////////////////////////////////////////////////////////////////
// Combine phase                                //
#ifdef USE_MSAA
Texture2DMS<float4, MSAA_SAMPLES>	s_diffuse;	// rgb.a = diffuse.gloss
Texture2DMS<float4, MSAA_SAMPLES>	s_accumulator;      	// rgb.a = diffuse.specular
#else
Texture2D	s_diffuse;	// rgb.a = diffuse.gloss
Texture2D	s_accumulator;      	// rgb.a = diffuse.specular
#endif
//uniform sampler2D       s_generic;              //
Texture2D	s_bloom;	//
Texture2D	s_image;	// used in various post-processing
Texture2D	s_tonemap;	// actually MidleGray / exp(Lw + eps)


#endif	//	#ifndef	common_samplers_h_included