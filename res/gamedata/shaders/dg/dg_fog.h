// net530: объёмный туман для прозрачного (частицы, стекло) - то же, что сборка 1 (combine_1.ps) делает со сценой.
// s_dg_fog / dg_fog - как в combine_1; dg_fog_mode.x ставит движок по смешиванию прохода (Blender_Recorder_R2.cpp):
// 1 - обычное (цвет x пропускание + рассеяние до точки), 2 - сложение (только x пропускание - рассеяние уже в фоне),
// 3 - умножение (к 1 по пропусканию), 0 - без тумана. hpos - SV_Position (xy - пиксель, w - глубина вида, м)
#ifndef DG_FOG_H
#define DG_FOG_H

Texture3D<float4> s_dg_fog;
uniform float4 dg_fog;      // x вкл, y near, z 1/ln(far/near), w сила
uniform float4 dg_fog_mode; // x - режим (см. выше)
uniform float4 dg_fog2;     // net639: x - воздушная перспектива (как в combine_1)
uniform float4 screen_res;  // x, y - размер цели, zw - 1/размер

// дальний край сетки тумана (м); дальше - прежний туман расстояния
float dg_fog_far() { return dg_fog.y * exp( 1.0 / max( dg_fog.z, 1e-4 ) ); }

bool dg_fog_on() { return dg_fog.x > 0.5 && dg_fog_mode.x > 0.5; }

// прозрачность прежнего тумана расстояния только за краем сетки (как fog_rest в combine_1): 1 - чисто
float dg_fog_old_visibility( float d )
{
	const float fog = saturate( d * fog_params.w + fog_params.x );
	const float near_part = saturate( min( d, dg_fog_far() ) * fog_params.w + fog_params.x );
	return 1.0 - saturate( 1.0 - ( 1.0 - fog ) / max( 1.0 - near_part, 1e-3 ) );
}

// net718: свет для частиц - сетка тумана считает в ячейке солнце с тенью каскадов и облаков, небо (под крышей -
// слабее), фонари с тенью прожекторов; дым и пыль (обычное смешивание) - текстура как альбедо x свет точки.
// Сложение (огонь, искры) и умножение - свои, не освещаются
Texture3D<float4> s_dg_plight;
uniform float4 dg_plight;	// x сила (0 - выкл.), y множитель, z отладка (1 - только свет)

float4 dg_particle_light( float4 c, float4 hpos )
{
	if ( dg_plight.x <= 0.0 || dg_fog_mode.x < 0.5 || dg_fog_mode.x > 1.5 || hpos.w < 0.2 )
		return c;
	const float2 tc = hpos.xy * screen_res.zw;
	const float fw = log( max( hpos.w, dg_fog.y ) / dg_fog.y ) * dg_fog.z - 0.5 / 64.0;
	if ( fw > 1.0 )
		return c;	// за краем сетки - как было
	const float3 L = s_dg_plight.SampleLevel( smp_rtlinear, float3( tc, clamp( fw, 0.5 / 64.0, 1.0 - 0.5 / 64.0 ) ), 0 ).rgb * dg_plight.y;
	if ( dg_plight.z > 0.5 )
		return float4( L * 0.5, c.a );
	c.rgb = lerp( c.rgb, c.rgb * L, dg_plight.x );
	return c;
}

float4 dg_fog_apply( float4 c, float4 hpos )
{
	if ( !dg_fog_on() || hpos.w < 0.2 )
		return c;
	const float2 tc = hpos.xy * screen_res.zw;
	const float fw = log( max( hpos.w, dg_fog.y ) / dg_fog.y ) * dg_fog.z - 0.5 / 64.0;
	const float4 fv = s_dg_fog.SampleLevel( smp_rtlinear, float3( tc, clamp( fw, 0.5 / 64.0, 1.0 - 0.5 / 64.0 ) ), 0 );
	const float T = lerp( 1.0, fv.a, saturate( dg_fog.w ) );
	// net531: за краем сетки - и прежний туман расстояния (как сборка 1 делает со сценой): иначе костёр за 150 м
	// виден чётко, а всё вокруг него уже в тумане погоды
	const float vis = dg_fog_old_visibility( hpos.w );
	if ( dg_fog_mode.x < 1.5 )
	{
		// net639: рассеяние не меньше цвета тумана x (1 - T) x dg_fog_aerial - как у сцены в сборке 1
		const float3 fca = lerp( dot( fog_color.rgb, float3( 0.3, 0.59, 0.11 ) ).xxx, fog_color.rgb, dg_fog2.y ); // net640
		const float3 ins = max( fv.rgb * dg_fog.w, fca * ( ( 1.0 - T ) * dg_fog2.x ) );
		c.rgb = lerp( fog_color.rgb, c.rgb * T + ins, vis );
	}
	else if ( dg_fog_mode.x < 2.5 )
		c.rgb *= T * vis;
	else
		c.rgb = lerp( 1.0, c.rgb, T * vis );
	return c;
}

#endif // DG_FOG_H
