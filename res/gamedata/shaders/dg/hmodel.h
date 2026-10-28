#ifndef        HMODEL_H
#define HMODEL_H

#include "common.h"

//uniform samplerCUBE         env_s0                ;
//uniform samplerCUBE         env_s1                ;
//uniform samplerCUBE         sky_s0                ;
//uniform samplerCUBE         sky_s1                ;

TextureCube		env_s0;
TextureCube		env_s1;
TextureCube		sky_s0;
TextureCube		sky_s1;

uniform float4	env_color;        // color.w  = lerp factor
uniform float3x4	m_v2w;

void hmodel
(
	out float3 hdiffuse, out float3 hspecular, 
	float m, float h, float s, float3 Pnt, float3 normal
)
{
        // hscale - something like diffuse reflection
	float3	nw		= mul( m_v2w, normal );
	float	hscale	= h;	//. *        (.5h + .5h*nw.y);

#ifdef         USE_GAMMA_22
			hscale	= (hscale*hscale);        // make it more linear
#endif

	// reflection vector
	float3	v2PntL	= normalize( Pnt );
	float3	v2Pnt	= mul( m_v2w, v2PntL );
	float3	vreflect= reflect( v2Pnt, nw );
	float	hspec	= .5h + .5h * dot( vreflect, v2Pnt );

	// material	// sample material
	//float4	light	= tex3D( s_material, float3(hscale, hspec, m) );
//	float4	light	= s_material.Sample( smp_material, float3( hscale, hspec, m ) ).xxxy;
	float4	light	= s_material.SampleLevel( smp_material, float3( hscale, hspec, m ), 0 ).xxxy;
//	float4	light	= float4(1,1,1,1);

	// diffuse color
//	float3	e0d		= texCUBE( env_s0, nw );
//	float3	e1d		= texCUBE( env_s1, nw );
//	float3	e0d		= env_s0.Sample( smp_rtlinear, nw );
//	float3	e1d		= env_s1.Sample( smp_rtlinear, nw );
#ifdef DG_GBUFFER2
	// net608: окружающий свет - освещённость (свёртка по полусфере), а не яркость неба точно по нормали: куб
	// атмосферы (net546) резкий, у стен нормаль смотрит в тёмную полосу облаков у горизонта. Мелкий мип куба
	// (32 -> 4x4 при dg_ambient_lod 3) - грубое среднее по полусфере
	float3	e0d		= env_s0.SampleLevel( smp_rtlinear, nw, dg_light_dbg.y );
	float3	e1d		= env_s1.SampleLevel( smp_rtlinear, nw, dg_light_dbg.y );
#else
	float3	e0d		= env_s0.SampleLevel( smp_rtlinear, nw, 0 );
	float3	e1d		= env_s1.SampleLevel( smp_rtlinear, nw, 0 );
#endif
	float3	env_d	= env_color.xyz * lerp( e0d, e1d, env_color.w );
#ifdef DG_GBUFFER2
	// net1008: «контраст» R4 (квадрат) - для кубов погоды в 0..1; куб DG из атмосферы с облаками (net546/560) - HDR:
	// освещённый край облака 1,5-3 в квадрате давал 2-9 - белые пятна на листве и склонах по нормали. Выше 1 - линейно
	// (до 1 - как было, картинка R4 та же)
			env_d	*= min( env_d, 1.0 );
#else
			env_d	*=env_d;	// contrast
#endif
			hdiffuse= env_d * light.xyz + L_ambient.rgb;

	// specular color
	vreflect.y      = vreflect.y*2-1;	// fake remapping
//	float3	e0s		= texCUBE( env_s0, vreflect );
//	float3	e1s		= texCUBE( env_s1, vreflect );
//	float3	e0s		= env_s0.Sample( smp_rtlinear, vreflect );
//	float3	e1s		= env_s1.Sample( smp_rtlinear, vreflect );
	float3	e0s		= env_s0.SampleLevel( smp_rtlinear, vreflect, 0 );
	float3	e1s		= env_s1.SampleLevel( smp_rtlinear, vreflect, 0 );
	float3	env_s	= env_color.xyz * lerp( e0s, e1s, env_color.w);
			env_s	*=env_s;	// contrast
		hspecular	= env_s*light.w*s;                //*h*m*s        ;        //env_s        *light.w         * s;
#ifdef DG_GBUFFER2
	// net477 (PBR-lite P3): отражение окружения - кубы неба с размытием по шероховатости (мип), доля по Френелю и
	// углу (split-sum), видимость неба - hemi (в помещении небо не отражается). Цвет металла - в сборке (x альбедо)
	if ( dg_pbr.x > 0.5 )
	{
		float	nv		= saturate( dot( nw, -v2Pnt ) );
		float	rough	= dg_wet_roughness( dg_roughness( dg_gb_wet > 0.0 ? dg_gb_gloss_dry : s ), dg_gb_wet, dg_gb_gloss, nv );	// net483; net1030/1034
		uint	cw, ch, levels;
		env_s0.GetDimensions( 0, cw, ch, levels );
		float	lod		= rough * ( float( levels ) - 1.0 );
		float3	r0		= env_s0.SampleLevel( smp_rtlinear, vreflect, lod );
		float3	r1		= env_s1.SampleLevel( smp_rtlinear, vreflect, lod );
		float3	env_r	= env_color.xyz * lerp( r0, r1, env_color.w );
				env_r	*= env_r;	// как у R4 - «контраст»
		float	metal	= dg_metal( m );
		float3	brdf	= dg_env_brdf( lerp( 0.04, 1.0, metal ).xxx, rough, nv );
		// net615: усиление - плёнке (частично мокрое), лужа (мокрое 1) - как вода, без усиления
		hspecular		= env_r * brdf * saturate( h ) * dg_pbr2.z * ( 1.0 + dg_gb_wet * ( 1.0 - dg_gb_wet ) * 4.0 * dg_wet.y );	// net483
		hspecular		*= lerp( 1.0, dg_foliage.w, dg_gb_foliage );	// net484: листва - отражение неба слабее
	}
	// net1037: цвет неба - отражениям неба (лужи, вода, мокрое); свет от неба - по доле (по умолчанию как был)
	hspecular	= dg_sky_grade( hspecular, dg_skylight3.x );
	hdiffuse	= dg_sky_grade( hdiffuse, dg_skylight3.y );
#endif
}

/*
void         hmodel_table        (out float3 hdiffuse, out float3 hspecular, float m, float h, float s, float3 point, float3 normal)
{
        // hscale - something like diffuse reflection
        float         hscale         = h;

        // reflection vector
        float3         v2point        = normalize        (Pnt);
        float3        vreflect= reflect         (v2point,normal);
        float         hspec         = .5h+.5h*dot        (vreflect,v2point);

        // material
          float4         light        = tex3D                (s_material, float3(hscale, hspec, m) );                // sample material

        // diffuse color
        float3         env_d         = texCUBE         (env_s0,normal);

        // specular color
        float3         env_s          = texCUBE         (env_s0,vreflect);

        //
        hdiffuse        = env_d        *light.xyz         + L_ambient.rgb        ;
        hspecular        = env_s        *light.w         * s                ;
}
*/
#endif