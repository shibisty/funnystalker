// net452 (DG): вход шейдеров солнца - старый путь каскадов (квад на весь экран, v2p_TL2uv) или новый (объём
// каскада, accum_sun.vs, v2p_volume). DG_SUN_OLD ставит рендер (r4_shaders.cpp) по o.oldshadowcascades.
// Имя входа - макросом: must_enable_old_cascades (r2.cpp) ищет в accum_sun_near.ps v2p_TL2uv / v2p_volume - не
// найдя ни того, ни другого, включает новый путь
#ifndef DG_SUN_IN_H
#define DG_SUN_IN_H
#ifdef DG_SUN_OLD
#define DG_SUN_IN			v2p_TL2uv
#define DG_SUN_TC(I)		((I).Tex0)
#define DG_SUN_POS(I)		((I).HPos)
#define DG_SUN_TCJ(I)		((I).Tex1)
#else
#define DG_SUN_IN			v2p_volume
#define DG_SUN_TC(I)		((I).tc.xy / (I).tc.w)
#define DG_SUN_POS(I)		((I).hpos)
#ifdef USE_SJITTER
#define DG_SUN_TCJ(I)		((I).tcJ.xy / (I).tcJ.w)
#else
#define DG_SUN_TCJ(I)		((I).hpos.xy / 64.0)	// TEX_jitter
#endif
// net453: стык каскадов - доля до края карты каскада (0 - край, 1 - глубже полосы перехода r2_sun_cascade_band)
uniform float4 dg_sun_debug; // x - отладка 1/0, y - номер каскада, z - есть следующий каскад (net453)
uniform float4 dg_sun_params; // x - полоса (доля карты от края), y - кадр (0..63)
float dg_sun_edge( float4 PS )
{
	float2 uv = PS.xy / PS.w;
	float edge = min( min( uv.x, 1.0 - uv.x ), min( uv.y, 1.0 - uv.y ) );
	return dg_sun_params.x > 0.0 ? saturate( edge / dg_sun_params.x ) : 1.0;
}
// net453: полоса перехода - доля, с которой точка остаётся в этом каскаде. Отдаётся следующему только там, где его
// карта покрывает точку с запасом в полосу (dg_sun_debug.z - следующий есть, dg_sun_next - проекция в его карту):
// камера стоит у края ближнего каскада, и без проверки её окрестность уходила в каскад, который её не покрывает
uniform float4x4 dg_sun_next;
float dg_sun_handoff( float4 PS, float4 P4 )
{
	if ( dg_sun_debug.z < 0.5 || dg_sun_params.x <= 0.0 )
		return 1.0;
	float4 PN = mul( dg_sun_next, P4 );
	float2 un = PN.xy / PN.w;
	float en = min( min( un.x, 1.0 - un.x ), min( un.y, 1.0 - un.y ) );
	return en < dg_sun_params.x ? 1.0 : dg_sun_edge( PS );
}
// net453: r2_sun_cascade_debug - x 1/0, y номер каскада: свет окрашен цветом каскада, тень - темнее того же цвета
float4 dg_sun_debug_color( float4 c, float s )
{
	if ( dg_sun_debug.x < 0.5 )
		return c;
	const float3 tint[4] = { float3( 1, 0.15, 0.15 ), float3( 0.15, 1, 0.15 ), float3( 0.2, 0.35, 1 ), float3( 1, 1, 0.1 ) };
	return float4( tint[ min( (int)dg_sun_debug.y, 3 ) ] * ( 0.25 + 0.75 * s ), 0 );
}
// шум дизеринга (interleaved gradient noise) - меняется по кадрам, TAA сводит в плавный переход
float dg_sun_noise( float2 pos )
{
	float2 p = pos + 5.588238 * dg_sun_params.y;
	return frac( 52.9829189 * frac( dot( p, float2( 0.06711056, 0.00583715 ) ) ) );
}

// net465 (S4): контактные тени - короткий марш от точки к солнцу по глубине экрана: мелкие тени (камни, трава,
// ступни, щели, складки), которых нет в картах каскадов. dg_contact: x - длина луча у камеры, м (растёт с
// расстоянием), y - сила (0 - выкл), z - дальность (дальше тени нет, плавно), w - толщина заслона, м.
// Шаги со сдвигом по шуму кадра - TAA сводит в мягкую тень
uniform float4 dg_contact;
#define DG_CONTACT_STEPS 12
float dg_contact_depth( float2 pix )
{
#ifdef USE_MSAA
	return s_position.Load( int2( pix ), 0 ).z;
#else
	return s_position.Load( int3( pix, 0 ) ).z;
#endif
}
float dg_contact_shadow( float3 P, float3 N, float2 hpos )
{
	if ( dg_contact.y <= 0.0 || P.z >= dg_contact.z )
		return 1.0;
	float3 L = -normalize( Ldynamic_dir.xyz ); // к солнцу, вид
	float len = dg_contact.x * ( 1.0 + 0.02 * P.z );
	float thick = dg_contact.w * ( 1.0 + 0.02 * P.z );
	float bias = 0.01 + 0.0015 * P.z;
	float3 O = P + N * ( 0.01 + 0.001 * P.z ); // от поверхности - без самозатенения
	float j = dg_sun_noise( hpos );
	float occ = 0.0;
	[loop] for ( int i = 0; i < DG_CONTACT_STEPS; ++i )
	{
		float t = ( float( i ) + j ) / float( DG_CONTACT_STEPS );
		float3 Q = O + L * ( len * t );
		if ( Q.z <= 0.05 )
			break;
		float2 pix = ( Q.xy / Q.z + pos_decompression_params.xy ) / pos_decompression_params.zw;
		if ( any( pix < 0.0 ) || any( pix >= pos_decompression_params2.xy ) )
			break;
		float d = dg_contact_depth( pix );
		if ( d <= 0.01 ) // небо
			continue;
		float dz = Q.z - d;
		if ( dz > bias && dz < thick )
		{
			occ = 1.0 - t * t; // заслон у самой точки - тень плотнее
			break;
		}
	}
	float fade = saturate( ( dg_contact.z - P.z ) / ( 0.3 * dg_contact.z ) );
	return 1.0 - occ * dg_contact.y * fade;
}
#endif
#endif
