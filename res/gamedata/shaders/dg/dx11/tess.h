#ifndef TESS_H_INCLUDED
#	define TESS_H_INCLUDED

// Output patch constant data.
struct PNPatch
{
    // Geometry cubic control points (excluding corners)
	float3 f3B210	: POSITION3;
	float3 f3B120	: POSITION4;
	float3 f3B021	: POSITION5;
	float3 f3B012	: POSITION6;
	float3 f3B102	: POSITION7;
	float3 f3B201	: POSITION8;
	float3 f3B111	: CENTER;
		
	// Normal quadratic control points (excluding corners)
	float3 f3N110	: NORMAL3;  	
	float3 f3N011	: NORMAL4;
	float3 f3N101	: NORMAL5;
};

struct HS_CONSTANT_DATA_OUTPUT
{
    float	Edges[3]	: SV_TessFactor;
    float	Inside		: SV_InsideTessFactor;
#ifdef DG_POM_TESS
	float	dg_rel		: DGREL;	// net1056: множитель деления от рельефа (до Phong): 1 - только Phong, смещения нет
#endif
	//float3	www			: DUBBIES;
#ifdef TESS_PN	
	PNPatch	patch;
#endif
};

float triLOD;

#ifdef DG_POM_TESS
// net1017 (dg_plan §3.20, шаг 7ж п. 4): тесселяция со смещением вблизи для материалов с параллаксом (как в CryEngine):
// x дальность (м), y наибольший множитель ребра, z целевая длина ребра (доля расстояния до камеры), w - запас.
// Множитель ребра - только от его концов: у соседних треугольников общий ребру множитель одинаков (без трещин)
uniform float4	dg_pom_tess;
uniform float4	dg_pom_tess3;	// net1050: x - множитель геометрического смещения (r_pom_tess_gain)
uniform float4	dg_pom_tess2;	// net1024: x - затухание у рёбер треугольника (м), y - высота по шагу сетки
uniform float4	dg_pom;		// y - глубина рельефа (r_pom_scale)
uniform float4	dg_pom_mat;	// x - глубина класса материала, z - дальность класса
#ifdef DG_TERRAIN_TESS
// net1043 (dg_plan §3.20б, T7): земля - своя дальность, глубина (м) и середина смещения
uniform float4	dg_t_tess;		// x дальность (м), y глубина (м), z середина (доля высоты на месте), w - запас
uniform float4	dg_terrain_cls;	// множители глубины слоёв по зонам (configs\dg_terrain_relief.ltx)
float dg_tess_range() { return max( dg_t_tess.x, 1.0 ); }
#else
float dg_tess_range() { return dg_pom_tess.x * max( dg_pom_mat.z, 0.1 ); }
#endif
float dg_tess_weight( float d ) { const float r = dg_tess_range(); return saturate( ( r - d ) / ( 0.3 * r ) ); }
float dg_edge_factor( float3 a, float3 b )	// net1041: a, b - мир (dg_wpos), дальность - от камеры
{
	const float	d	= length( 0.5 * ( a + b ) - eye_position );
	const float	w	= dg_tess_weight( d );
	if ( w <= 0.0 )
		return 1.0;
	const float	f	= length( b - a ) / max( d * dg_pom_tess.z, 0.005 );
	return clamp( lerp( 1.0, f, w ), 1.0, max( dg_pom_tess.y, 1.0 ) );
}
// net1044 (dg_plan §3.20б, T3): Phong-тесселяция - сглаживание контура (проекция на касательные плоскости вершин).
// x - сила (alpha), y - наибольший множитель ребра, z - дальность (м), w - чувствительность к изгибу (1 - dot нормалей)
uniform float4	dg_phong;
float dg_phong_weight( float d ) { const float r = max( dg_phong.z, 0.5 ); return saturate( ( r - d ) / ( 0.3 * r ) ); }
// деление ребра - только где нормали концов расходятся (контур, изгиб): плоские грани остаются как были (дёшево).
// Множитель - от концов ребра (мир, нормали): у соседей по общему ребру одинаков
// net1056: жёсткость - у коробок (доски, ящики) нормали вершин усреднены по углам и отклоняются от нормали грани на 45-55
// градусов (Phong раздувал их); у круглого с 8-16 гранями - до 25. x/y - cos границ (полный вес / нулевой), w - делитель длины
uniform float4	dg_phong2;
float dg_phong_vw( float3 n, float3 nf, float s )
{
	if ( dg_phong2.x < -1.5 )
		return 1.0;
	const float	c	= dot( normalize( n ), nf ) * s;
	return saturate( ( c - dg_phong2.y ) / max( dg_phong2.x - dg_phong2.y, 0.001 ) );
}
// нормаль грани (вид) и знак согласования с нормалями вершин
float3 dg_phong_face( float3 p0, float3 p1, float3 p2 ) { return normalize( cross( p1 - p0, p2 - p0 ) + 1e-12 ); }
float dg_phong_sgn( float3 nf, float3 n0, float3 n1, float3 n2 ) { return dot( nf, n0 + n1 + n2 ) < 0.0 ? -1.0 : 1.0; }
// деление ребра - только где нормали концов расходятся (контур, изгиб): плоские грани остаются как были (дёшево).
// Множитель - от концов ребра (мир, нормали, вес жёсткости концов): у соседей по общему ребру одинаков
float dg_phong_edge( float3 a, float3 b, float3 na, float3 nb, float hw )
{
	const float	d	= length( 0.5 * ( a + b ) - eye_position );
	const float	wd	= dg_phong_weight( d ) * hw;
	// net1055: делений - по углу между нормалями концов: 1 + угол * bend * 2 (bend 4: 22 градуса - 4 деления, 45 - 7)
	// net1056: по длине на экране - вдвое мельче цели (круглое должно быть круглым), но не больше phong_max
	const float	ang	= acos( clamp( dot( normalize( na ), normalize( nb ) ), -1.0, 1.0 ) );
	const float	n_ang	= 1.0 + ang * max( dg_phong.w, 0.0 ) * 2.0;
	if ( wd <= 0.0 || n_ang <= 1.001 )
		return 1.0;
	const float	f_len	= max( length( b - a ) / max( d * dg_pom_tess.z * 0.5, 0.0025 ), 1.0 );
	return clamp( lerp( 1.0, min( n_ang, f_len ), wd ), 1.0, max( dg_phong.y, 1.0 ) );
}
#endif

void ComputeTessFactor(out float Edges[3] : SV_TessFactor, out float Inside : SV_InsideTessFactor)
{
	//float factor = clamp(triLOD, 1, 1);//factor = (Output.N.z>0)?-1:10;//max(factor*10, 1);
	
    Edges[0] = Edges[1] = Edges[2] = /*63;//*/triLOD;//factor;
    Inside = /*63;//*/triLOD;//factor;
}

void ComputePNPatch(float3 P[3], float3 N[3], out PNPatch patch)
{
    // Compute the cubic geometry control points
    // Edge control points
    patch.f3B210 = (2.0f*P[0].xyz + P[1].xyz - dot(P[1].xyz-P[0].xyz, N[0])*N[0]) / 3.0f;
    patch.f3B120 = (2.0f*P[1].xyz + P[0].xyz - dot(P[0].xyz-P[1].xyz, N[1])*N[1]) / 3.0f;
    patch.f3B021 = (2.0f*P[1].xyz + P[2].xyz - dot(P[2].xyz-P[1].xyz, N[1])*N[1]) / 3.0f;
    patch.f3B012 = (2.0f*P[2].xyz + P[1].xyz - dot(P[1].xyz-P[2].xyz, N[2])*N[2]) / 3.0f;
    patch.f3B102 = (2.0f*P[2].xyz + P[0].xyz - dot(P[0].xyz-P[2].xyz, N[2])*N[2]) / 3.0f;
    patch.f3B201 = (2.0f*P[0].xyz + P[2].xyz - dot(P[2].xyz-P[0].xyz, N[0])*N[0]) / 3.0f;
    
	// Center control point
    float3 f3E = ( patch.f3B210 + patch.f3B120 + patch.f3B021 + patch.f3B012 + patch.f3B102 + patch.f3B201 ) / 6.0f;
    float3 f3V = ( P[0].xyz + P[1].xyz + P[2].xyz ) / 3.0f;
    patch.f3B111 = f3E + ( ( f3E - f3V ) / 2.0f );
    
    // Compute the quadratic normal control points, and rotate into world space
    float fV12 = 2.0f * dot( P[1].xyz - P[0].xyz, N[0] + N[1] ) / dot( P[1].xyz - P[0].xyz, P[1].xyz - P[0].xyz );
    patch.f3N110 = normalize( N[0] + N[1] - fV12 * ( P[1].xyz - P[0].xyz ));
    float fV23 = 2.0f * dot( P[2].xyz - P[1].xyz, N[1] + N[2] ) / dot( P[2].xyz - P[1].xyz, P[2].xyz - P[1].xyz );
    patch.f3N011 = normalize( N[1] + N[2] - fV23 * ( P[2].xyz - P[1].xyz ));
    float fV31 = 2.0f * dot( P[0].xyz - P[2].xyz, N[2] + N[0] ) / dot( P[0].xyz - P[2].xyz, P[0].xyz - P[2].xyz );
    patch.f3N101 = normalize( N[2] + N[0] - fV31 * ( P[0].xyz - P[2].xyz ));	
}

void ComputePatchVertex(float3 P[3], float3 N[3], float3 uvw, in PNPatch patch, out float3 Pos, out float3 Norm)
{
	float u = uvw.y;
	float v = uvw.x;
	float w = uvw.z;

	Pos =	P[0] * w * w * w +
			P[1] * u * u * u +
			P[2] * v * v * v +
			patch.f3B210 * 3.0f * w * w * u +
			patch.f3B120 * 3.0f * w * u * u +
			patch.f3B201 * 3.0f * w * w * v +
			patch.f3B021 * 3.0f * u * u * v +
			patch.f3B102 * 3.0f * w * v * v +
			patch.f3B012 * 3.0f * u * v * v +
			patch.f3B111 * 6.0f * w * u * v;
		

	// Compute normal from quadratic control points and barycentric coords
	Norm =	N[0] * w * w +
			N[1] * u * u +
			N[2] * v * v +
			patch.f3N110 * w * u +
			patch.f3N011 * u * v +
			patch.f3N101 * w * v;
}

sampler 	smp_bump_ds;		//	Use D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC, 	D3DTEXF_LINEAR,	D3DTEXF_ANISOTROPIC
Texture2D 	s_tbump;             	//
Texture2D 	s_tbumpX;                //
Texture2D 	s_tdetailBumpX;          //	Error for bump detail

void ComputeDisplacedVertex(inout float3 P, float3 N, float2 tc, float2 tcd)
{
#ifdef USE_TDETAIL
	float4 	Nu	= s_tbump.SampleLevel (smp_bump_ds, tc, 0);		// IN:	normal.gloss
	float4 	NuE	= s_tbumpX.SampleLevel(smp_bump_ds, tc, 0);		// IN:	normal_error.height
	
	float3	Ne = Nu.wzy + (NuE.xyz - 1.0h);	//(Nu.wzyx - .5h) + (E-.5)
	float	height = NuE.w;

#	ifdef  USE_TDETAIL_BUMP
	float4 NDetailX		= s_tdetailBumpX.SampleLevel(smp_bump_ds, tcd, 0);
	height += (NDetailX.w-0.5)*0.2;
#	endif
	
	P += N*height*0.07;
#endif
}

#if defined(DG_POM_TESS) && !defined(DG_TERRAIN_TESS)
// net1050 (dg_plan 3.20б, T8): деление от высоты - рёбра и внутренность патча делятся, только где карта высоты даёт
// смещение больше порога dg_pom_tess2.w (м; 0 - выкл.). Раньше множитель считался лишь от длины ребра и расстояния,
// и ровная стена дробилась так же густо, как швы. Мип карты - по длине целевого сегмента (мелкий шум не считается).
// Рёбра - только по высоте вдоль самого ребра: у соседних патчей общее ребро даёт один и тот же множитель (без трещин).
void dg_relief_patch( float3 w0, float3 w1, float3 w2, float2 t0, float2 t1, float2 t2, out float amp, out float mip )
{
	const float	l12 = length( w2 - w1 ), l20 = length( w0 - w2 ), l01 = length( w1 - w0 );
	const float	wpu	= ( l01 / max( length( t1 - t0 ), 1e-5 ) + l12 / max( length( t2 - t1 ), 1e-5 ) + l20 / max( length( t0 - t2 ), 1e-5 ) ) / 3.0;
	const float	d	= length( ( w0 + w1 + w2 ) / 3.0 - eye_position );
	float		tw, th;
	s_tbumpX.GetDimensions( tw, th );
	amp	= 0.0156 * max( dg_pom.y, 0.0 ) * max( dg_pom_mat.x, 0.0 ) * min( wpu, 50.0 );
	// размер текселя в мире = wpu / размер; мип, где он равен целевому сегменту
	// net1052: на 2 мипа точнее целевого сегмента (на самом сегменте мелкий рельеф усреднялся в «ровно» - деление пропадало)
	mip	= clamp( log2( max( d * dg_pom_tess.z, 1e-3 ) / max( wpu / max( tw, th ), 1e-5 ) ) - 2.0, 0.0, 4.0 );
}
// разброс высоты (0..1) вдоль отрезка в текстурных координатах
float dg_relief_spread( float2 ta, float2 tb, float mip )
{
	float	hmin = 1.0, hmax = 0.0;
	[unroll] for ( int i = 0; i <= 4; ++i )
	{
		const float	h = s_tbumpX.SampleLevel( smp_bump_ds, lerp( ta, tb, i * 0.25 ), mip ).a;
		hmin = min( hmin, h );
		hmax = max( hmax, h );
	}
	return hmax - hmin;
}
// net1059: вес ребра - ТОЛЬКО по его концам (мир, текстурные координаты): у обоих патчей общего ребра один множитель, иначе
// T-стык (щель по шву). Раньше амплитуда и мип брались по всему патчу (три ребра, центр) - у соседей разные
float dg_relief_edge_w( float3 wa, float3 wb, float2 ta, float2 tb )
{
	const float	wpu	= length( wb - wa ) / max( length( tb - ta ), 1e-5 );
	const float	d	= length( 0.5 * ( wa + wb ) - eye_position );
	float		tw, th;
	s_tbumpX.GetDimensions( tw, th );
	const float	amp	= 0.0156 * max( dg_pom.y, 0.0 ) * max( dg_pom_mat.x, 0.0 ) * min( wpu, 50.0 );
	const float	mip	= clamp( log2( max( d * dg_pom_tess.z, 1e-3 ) / max( wpu / max( tw, th ), 1e-5 ) ) - 2.0, 0.0, 4.0 );
	return saturate( dg_relief_spread( ta, tb, mip ) * amp / max( dg_pom_tess2.w, 1e-5 ) - 1.0 );
}
// вес 0..1: смещение меньше порога - 0, вдвое больше - 1
float dg_relief_weight( float spread, float amp )
{
	return saturate( spread * amp / max( dg_pom_tess2.w, 1e-5 ) - 1.0 );
}
#endif

#ifdef DG_POM_TESS
// net1041: смещение по высоте (net1017/1024/1025) - общее для прохода G-буфера (tess.ds) и карты теней (tess_shadow.ds).
// p0..p2 - вершины патча (любое пространство без масштаба), t0..t2 - их координаты текстуры, tc - точки, uvw - домен,
// inside - внутренний множитель, dist - от камеры (м). Возврат - смещение вдоль нормали (м), share - доля геометрии
static float dg_rel_w = 1.0;	// net1056: доля смещения по рельефу патча (DS задаёт из dg_rel)
float dg_pom_tess_disp( float3 p0, float3 p1, float3 p2, float2 t0, float2 t1, float2 t2, float2 tc, float3 uvw,
	float inside, float dist, out float share )
{
	const float	l12 = length( p2 - p1 ), l20 = length( p0 - p2 ), l01 = length( p1 - p0 );
	const float	wpu	= ( l01 / max( length( t1 - t0 ), 1e-5 ) + l12 / max( length( t2 - t1 ), 1e-5 ) + l20 / max( length( t0 - t2 ), 1e-5 ) ) / 3.0;
	float	mip	= max( log2( max( dist, 1.0 ) ) - 1.0, 0.0 );
	float	tw, th;
	s_tbumpX.GetDimensions( tw, th );
	const float	seg		= ( l12 + l20 + l01 ) / ( 3.0 * max( inside, 1.0 ) );
	const float	seg_tx	= max( seg / max( wpu, 1e-4 ) * max( tw, th ), 1.0 );
	const float	res		= saturate( 2.5 - 0.5 * log2( seg_tx ) );
	if ( dg_pom_tess2.y > 0.5 )
		mip	= max( mip, log2( seg_tx ) - 1.0 );
	const float	h		= s_tbumpX.SampleLevel( smp_bump_ds, tc, mip ).a;
	float	edge_w	= 1.0;
	if ( dg_pom_tess2.x > 0.0 )
	{
		const float	S2	= length( cross( p1 - p0, p2 - p0 ) );
		const float	de	= min( uvw.z * S2 / max( l12, 1e-4 ), min( uvw.y * S2 / max( l20, 1e-4 ), uvw.x * S2 / max( l01, 1e-4 ) ) );
		// net1047: ширина затухания - не больше трети наименьшей высоты треугольника: у мелких (бочки, оружие) смещение
		// остаётся в середине, на рёбрах - по-прежнему 0 (швы без щелей)
		const float	fw	= min( dg_pom_tess2.x, 0.33 * S2 / max( max( l01, l12 ), max( l20, 1e-4 ) ) );
		edge_w	= smoothstep( 0.0, max( fw, 1e-4 ), de );
	}
	share	= ( dg_pom_tess.w > 0.5 ? 0.0 : 1.0 ) * dg_tess_weight( dist ) * edge_w * res * dg_rel_w;
	// net1059 (T8): предел смещения в метрах (dg_pom_tess3.y): растянутая развёртка (доски, wpu до 50) давала десятки сантиметров.
	// Доля share уменьшается так же - остаток глубины снимает POM пикселя (швов между геометрией и POM нет)
	float	capk	= 1.0;
	if ( dg_pom_tess3.y > 0.0 )
	{
		const float	full	= 0.0156 * max( dg_pom.y, 0.0 ) * max( dg_pom_mat.x, 0.0 ) * min( wpu, 50.0 ) * max( dg_pom_tess3.x, 0.0 );
		capk	= full > dg_pom_tess3.y ? dg_pom_tess3.y / full : 1.0;
		share	*= capk;
	}
	return h * 0.0156 * max( dg_pom.y, 0.0 ) * max( dg_pom_mat.x, 0.0 ) * min( wpu, 50.0 ) * share * max( dg_pom_tess3.x, 0.0 );	// net1050: r_pom_tess_gain
}
#endif

#ifdef DG_TERRAIN_TESS
// net1043 (T7): земля - смещение по картам высот четырёх детальных слоёв (альфа bump#) по маске смешивания, глубина
// слоя - по зоне (как POM земли net1009/1010): асфальт мельче, грунт и камень глубже. Середина dg_t_tess.z - доля высоты,
// что остаётся на месте (0,5 - камни над, ямки под - ноги по столкновению не тонут и не висят). tcm - маска, tcd - детали
// net1045: s_mask - уже в common_samplers.h
Texture2D	s_dn_rX;
Texture2D	s_dn_gX;
Texture2D	s_dn_bX;
Texture2D	s_dn_aX;
float dg_terrain_tess_disp( float3 p0, float3 p1, float3 p2, float2 d0, float2 d1, float2 d2, float2 tcm, float2 tcd,
	float3 uvw, float inside, float dist, out float share )
{
	float4	w	= s_mask.SampleLevel( smp_bump_ds, tcm, 0 );
	w	/= max( dot( w, 1.0 ), 1e-4 );
	const float4	kc	= max( dg_terrain_cls, 0.0 );
	const float4	kz	= kc * saturate( w / 0.15 );
	const float		kmax	= max( max( kz.x, kz.y ), max( kz.z, kz.w ) );
	const float4	tkn	= min( kc / max( kmax, 1e-4 ), 1.0 );
	const float	l12 = length( p2 - p1 ), l20 = length( p0 - p2 ), l01 = length( p1 - p0 );
	const float	wpu	= ( l01 / max( length( d1 - d0 ), 1e-5 ) + l12 / max( length( d2 - d1 ), 1e-5 ) + l20 / max( length( d0 - d2 ), 1e-5 ) ) / 3.0;
	float	tw, th;
	s_dn_rX.GetDimensions( tw, th );
	const float	seg		= ( l12 + l20 + l01 ) / ( 3.0 * max( inside, 1.0 ) );
	const float	seg_tx	= max( seg / max( wpu, 1e-4 ) * max( tw, th ), 1.0 );
	const float	res		= saturate( 2.5 - 0.5 * log2( seg_tx ) );	// сетка до 8 текселей - полная, от 32 - ноль
	const float	mip		= max( max( log2( max( dist, 1.0 ) ) - 1.0, 0.0 ), log2( seg_tx ) - 1.0 );
	const float4	h4	= float4( s_dn_rX.SampleLevel( smp_bump_ds, tcd, mip ).a, s_dn_gX.SampleLevel( smp_bump_ds, tcd, mip ).a,
		s_dn_bX.SampleLevel( smp_bump_ds, tcd, mip ).a, s_dn_aX.SampleLevel( smp_bump_ds, tcd, mip ).a );
	const float	h	= dot( w, 1.0 - tkn * ( 1.0 - h4 ) );
	// net1059: у рёбер патча смещение гаснет (как у статики): res/доля зависят от патча - у соседей на общем ребре разные,
	// иначе щель по шву террейна
	float	edge_w	= 1.0;
	if ( dg_pom_tess2.x > 0.0 )
	{
		const float	S2	= length( cross( p1 - p0, p2 - p0 ) );
		const float	de	= min( uvw.z * S2 / max( l12, 1e-4 ), min( uvw.y * S2 / max( l20, 1e-4 ), uvw.x * S2 / max( l01, 1e-4 ) ) );
		const float	fw	= min( dg_pom_tess2.x, 0.33 * S2 / max( max( l01, l12 ), max( l20, 1e-4 ) ) );
		edge_w	= smoothstep( 0.0, max( fw, 1e-4 ), de );
	}
	share	= ( dg_pom_tess.w > 0.5 ? 0.0 : 1.0 ) * dg_tess_weight( dist ) * res * edge_w;
	return ( h - saturate( dg_t_tess.z ) ) * max( dg_t_tess.y, 0.0 ) * kmax * share;
}
#endif

#endif