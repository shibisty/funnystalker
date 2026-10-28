#ifndef DG_WET_RELIEF_H
#define DG_WET_RELIEF_H
// net1026 (dg_plan §3.20а, задача B): мокрая кладка по рельефу - эталон Homefront (CryEngine). Проход дождя
// (rain_patch_normal / rain_apply_gloss) кладёт ровную плёнку: блеск = мокрость x яркость альбедо, альбедо темнее
// по блеску. Здесь, в G-буфере, до него: по высоте карты (альфа bump# в точке попадания POM) швы и впадины -
// вода впиталась: темнее, матовее (и плёнка прохода дождя на тёмном слабее сама); верх кирпича - плёнка: блеск
// к 0,8. Разброс мокрости по кирпичам (шум по клеткам текстуры) и подтёки - вертикальные полосы в координатах
// текстуры (у стен v - по высоте). Мокрость - плёнка погоды (копится дождём, сохнет), открытость - hemi.
// x - мокрость плёнки (0..1), y - сила (dg_wet_relief, 0 - выкл), z - подтёки (dg_wet_relief_streaks), w - дождь сейчас
uniform float4	dg_wet_relief;

float dg_wr_hash( float2 p )
{
	return frac( sin( dot( p, float2( 127.1, 311.7 ) ) ) * 43758.5453 );
}
float dg_wr_noise( float2 p )	// значение по клеткам, гладкое
{
	const float2	i	= floor( p );
	const float2	f	= p - i;
	const float2	u	= f * f * ( 3.0 - 2.0 * f );
	return lerp( lerp( dg_wr_hash( i ), dg_wr_hash( i + float2( 1, 0 ) ), u.x ),
				 lerp( dg_wr_hash( i + float2( 0, 1 ) ), dg_wr_hash( i + float2( 1, 1 ) ), u.x ), u.y );
}

// hh - высота в точке (0 - низ шва, 1 - верх), tc - координаты текстуры, hemi - открытость небу,
// pv / nv - точка и нормаль (вид): net1030 - подтёки и крупные пятна в мировых координатах (по координатам текстуры
// на боковых стенах, где текстура повёрнута или растянута, шли широкие косые полосы)
void dg_wet_relief_apply( float hh, float2 tc, float hemi, float3 pv, float3 nv, inout float3 albedo, inout float gloss )
{
	[branch] if ( dg_wet_relief.y <= 0.0 || dg_wet_relief.x <= 0.001 )
		return;
	const float	open	= saturate( ( hemi - 0.3 ) / 0.3 );	// под крышей и в глубине здания - сухо
	const float3x3	v2w	= transpose( (float3x3)m_V );
	const float3	wp	= mul( v2w, pv - float3( m_V._14, m_V._24, m_V._34 ) );
	const float3	nw	= normalize( mul( v2w, nv ) );
	const float2	ht	= normalize( float2( -nw.z, nw.x ) + 1e-5 );	// горизонталь вдоль стены
	const float		hx	= dot( wp.xz, ht );
	// разброс по кирпичам: клетки ~ кирпича в координатах текстуры (8 x 16 на повтор) x крупные пятна (мир, ~3 м)
	const float	var		= 0.55 + 0.45 * dg_wr_noise( tc * float2( 8.0, 16.0 ) ) * ( 0.6 + 0.8 * dg_wr_noise( float2( hx, wp.y ) * 0.33 + 3.1 ) );
	// подтёки: узкие (~10 см) вертикальные полосы по миру, медленно меняются по высоте; только на стенах
	const float	streak	= dg_wet_relief.z * saturate( 1.0 - abs( nw.y ) * 2.0 ) * saturate( ( dg_wr_noise( float2( hx * 9.0, wp.y * 0.35 ) ) - 0.62 ) * 4.0 );
	const float	wet		= saturate( dg_wet_relief.x * open * dg_wet_relief.y * saturate( var + streak ) );
	if ( wet <= 0.0 )
		return;
	const float	seam	= saturate( ( 0.5 - hh ) / 0.3 );	// низ рельефа - швы, сколы
	const float	top		= saturate( ( hh - 0.45 ) / 0.35 );	// верх - грани кирпича
	albedo	*= lerp( 1.0, lerp( 0.82, 0.55, seam ), wet );			// впитало: темнее, в швах сильнее
	gloss	= lerp( gloss, lerp( 0.3, 0.9, top ), wet );				// швы - матово-влажные, грани - плёнка (net1030: 0,9 - ниже порога лужи)
}
#endif
