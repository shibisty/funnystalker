// net1053: карта высот земли уровня ($user$ground_h: R16_UNORM по [ymin, ymin + yrange], тексель 1 м, мипы - сглаженная земля;
// строит DetailManager::dg_ground_h_build). Низина = сглаженная высота (мип радиуса) минус высота здесь: лужи и вода в
// швах собираются в низинах, на бугре и у верха склона - меньше. Уклон сглаженной земли - направление стока
#ifndef DG_GROUND_H
#define DG_GROUND_H
Texture2D	s_ground_h;
uniform float4	dg_ground_uv;	// мир -> uv: u = x * x + y, v = z * z + w
uniform float4	dg_ground;	// x сила низин (0 - выкл), y мип радиуса сглаживания, z глубина низины, м (полная сила), w карта есть (0/1)
uniform float4	dg_ground2;	// x ymin, y yrange, z сила потока по склону (0 - выкл), w шаг градиента, м

float	dgg_hash( float2 p )
{
	p	= frac( p * float2( 0.1031, 0.1030 ) );
	p	+= dot( p, p.yx + 33.33 );
	return	frac( ( p.x + p.y ) * p.x );
}
float	dgg_noise( float2 p )
{
	const float2	i	= floor( p ), f	= frac( p ), u	= f * f * ( 3.0 - 2.0 * f );
	return	lerp( lerp( dgg_hash( i ), dgg_hash( i + float2( 1, 0 ) ), u.x ),
				  lerp( dgg_hash( i + float2( 0, 1 ) ), dgg_hash( i + float2( 1, 1 ) ), u.x ), u.y );
}

// net1371: G карты - глубина заливки впадин (Priority-Flood на ЦП), доля глубины / DG_GROUND_DEPTH_MAX (= kDgGroundDepthMax в DetailManager.h)
#define DG_GROUND_DEPTH_MAX	2.0

float	dg_ground_sample( float2 xz, float mip )
{
	const float2	uv	= float2( xz.x * dg_ground_uv.x + dg_ground_uv.y, xz.y * dg_ground_uv.z + dg_ground_uv.w );
	return	dg_ground2.x + s_ground_h.SampleLevel( smp_base, uv, mip ).x * dg_ground2.y;
}

// глубина впадины (м) в точке: 0 на ровном и на склоне, > 0 там, где воде некуда стечь
float	dg_ground_depression( float2 xz )
{
	const float2	uv	= float2( xz.x * dg_ground_uv.x + dg_ground_uv.y, xz.y * dg_ground_uv.z + dg_ground_uv.w );
	return	s_ground_h.SampleLevel( smp_base, uv, 0.0 ).y * DG_GROUND_DEPTH_MAX;
}

// низина в -1..1 (>0 - ниже окрестности), 0 - карты нет, точка вне карты или выше/ниже земли карты (этаж, крыша)
float	dg_ground_low( float3 wp )
{
	if ( dg_ground.w < 0.5 || dg_ground.x <= 0.0 )
		return	0.0;
	const float2	uv	= float2( wp.x * dg_ground_uv.x + dg_ground_uv.y, wp.z * dg_ground_uv.z + dg_ground_uv.w );
	if ( any( uv < 0.0 ) || any( uv > 1.0 ) )
		return	0.0;
	const float	h0	= dg_ground_sample( wp.xz, 0.0 );
	const float	hb	= dg_ground_sample( wp.xz, dg_ground.y );
	const float	own	= saturate( 1.0 - ( abs( h0 - wp.y ) - 0.3 ) / 0.5 );	// чужая высота (этаж, мост) - не считаем
	const float	smooth_low	= clamp( ( hb - h0 ) / max( dg_ground.z, 0.01 ), -1.0, 1.0 );
	// net1371: dg_ground.w - 1 = доля заливки впадин. Плюс (лужа) - из глубины настоящей впадины, минус (сухо на бугре) - из
	// сглаживания: вода не копится там, где ей есть куда стечь, даже если место ниже окружения
	const float	fill	= saturate( dg_ground.w - 1.0 );
	const float	deep_low	= saturate( dg_ground_depression( wp.xz ) / max( dg_ground.z, 0.01 ) );
	const float	low	= lerp( smooth_low, smooth_low < 0.0 ? smooth_low : deep_low, fill );
	return	low * own;
}

// спуск сглаженной земли: xy - единичное направление вниз по склону (мир, xz), z - уклон (м/м); 0 - карты нет
float3	dg_ground_flow( float3 wp )
{
	if ( dg_ground.w < 0.5 || dg_ground2.z <= 0.0 )
		return	0.0;
	const float2	uv	= float2( wp.x * dg_ground_uv.x + dg_ground_uv.y, wp.z * dg_ground_uv.z + dg_ground_uv.w );
	if ( any( uv < 0.0 ) || any( uv > 1.0 ) )
		return	0.0;
	const float	e	= max( dg_ground2.w, 0.25 );
	const float	m	= 1.5;
	const float	gx	= dg_ground_sample( wp.xz + float2( e, 0 ), m ) - dg_ground_sample( wp.xz - float2( e, 0 ), m );
	const float	gz	= dg_ground_sample( wp.xz + float2( 0, e ), m ) - dg_ground_sample( wp.xz - float2( 0, e ), m );
	const float2	g	= float2( gx, gz ) / ( 2.0 * e );
	const float	sl	= length( g );
	return	float3( sl > 1e-5 ? -g / sl : float2( 0, 0 ), sl );
}
#endif
