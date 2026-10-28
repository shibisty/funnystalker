// net1060 (doc/dg_plan.md 3.21, GB1): стеклоблоки - игра света на рёбрах, блеск, толща с зелёным краем.
// Текстура glass\glass_blocks - атлас 6x6 блоков (карта высоты bump#: блок - белый, шов - чёрный, битый - серый).
// Что делает: нормаль вдоль развёртки колеблется по рёбрам блока (процедурно, DG_GB_RIBS на блок), блеск целого блока
// высокий (SSR и кубы отражений дают блики неба и ламп), к краю блока - зеленоватая толща. Битые блоки и швы - не стекло.
#ifndef DG_GLASSBLOCK_H
#define DG_GLASSBLOCK_H

#define DG_GB_GRID	6.0		// блоков по стороне атласа
#define DG_GB_RIBS	18.0	// рёбер на блок
#define DG_GB_RIB_N	0.30	// наклон нормали на ребре

float dg_glassblock_apply( float3 M1, float3 M2, float3 M3, float2 uv, inout float3 Ne, inout float3 alb, inout float gloss, out float edge )
{
	// производные и выборки - до ветвлений по пикселю
	const float		h	= s_bumpX.Sample( smp_base, uv ).a;
	const float		glass	= smoothstep( 0.80, 0.92, h );
	const float2	bu	= frac( uv * DG_GB_GRID );
	const float		e	= min( min( bu.x, 1.0 - bu.x ), min( bu.y, 1.0 - bu.y ) );
	edge	= 1.0 - smoothstep( 0.02, 0.16, e );
	const float		ph	= bu.y * DG_GB_RIBS;
	const float		rf	= saturate( 1.0 - 2.0 * fwidth( ph ) );		// рёбра мельче пикселя - сглаживаем в плоское
	const float		slope	= cos( ph * 6.2831853 ) * DG_GB_RIB_N * glass * rf;
	const float3	B	= normalize( float3( M1.y, M2.y, M3.y ) );
	Ne		= normalize( Ne + B * slope );
	gloss	= lerp( gloss, 0.92, glass );
	alb		*= lerp( 1.0.xxx, float3( 0.70, 0.95, 0.80 ), glass * edge * 0.6 );
	return glass;
}

uniform float4	dg_gb;	// net1063: x - режим отладки (r_glassblock_dbg)
#ifdef DG_GB_FWD
// net1062 (GB2): сквозной вид. Целый блок (glass >= 0,5) в отложенном проходе вырезан (DG_GB_CLIP), поэтому за ним - настоящее
// помещение. Здесь, в прозрачном проходе (элемент E[4], r_dsgraph insert_static), блок рисуется поверх: преломлённый и
// размытый снимок сцены ($user$dg_scene) со сдвигом по рёбрам, зеленоватый оттенок толщи, отражение неба и блик солнца
// по Френелю. Лампы и силуэты за стеклом видны сами - они уже в снимке (в том числе ночью).
#define DG_GB_REFR	0.055	// сдвиг выборки сцены на единицу разницы нормалей (доли экрана)
#define DG_GB_BLUR	0.0035	// радиус размытия, доли экрана
Texture2D		s_scene;
TextureCube		s_env0;
TextureCube		s_env1;

float4 dg_glassblock_forward( float3 Pv, float3 Ng, float3 Ne, float glass, float edge )
{
#ifdef DG_GB_HARD
	return float4( 0.0, 0.0, 1.0, 1.0 );	// net1068: проверка без uniform - прозрачный проход всегда синий
#endif
	const int	dbg0	= int( dg_gb.x + 0.5 );
	if ( dbg0 == 8 ) return float4( 1.0, 0.0, 1.0, 1.0 );	// net1065: проход рисуется (до клипа), сплошной пурпур
	if ( dbg0 == 9 ) return float4( glass, 1.0 - glass, 0.0, 1.0 );	// net1065: значение glass без клипа (красный - блок, зелёный - шов)
	clip( glass - 0.5 );
	const float4	hc	= mul( m_P, float4( Pv, 1 ) );
	const float2	uv0	= hc.xy / hc.w * float2( 0.5, -0.5 ) + 0.5;
	const float		zs	= max( Pv.z, 0.05 );
	const float2	d	= Ne.xy - Ng.xy;
	const float		dl	= length( d );
	// преломление: рёбра ведут луч в сторону; близкий предмет перед стеклом (зб < зс) в сдвиг не попадает
	float2	uv1	= uv0 + float2( d.x, -d.y ) * DG_GB_REFR / ( 1.0 + zs * 0.12 );
	const float zb1 = s_position.SampleLevel( smp_nofilter, uv1, 0 ).z;
	if ( any( uv1 < 0.0 ) || any( uv1 > 1.0 ) || ( zb1 > 0.01 && zb1 < zs - 0.05 ) )
		uv1 = uv0;
	// размытие: ребристое стекло рассеивает; предметы перед стеклом в усреднение не входят
	const float rad = DG_GB_BLUR * ( 0.6 + dl * 4.0 ) / ( 1.0 + zs * 0.04 );
	static const float2 disk[8] = { float2( 1, 0 ), float2( 0.707, 0.707 ), float2( 0, 1 ), float2( -0.707, 0.707 ),
		float2( -1, 0 ), float2( -0.707, -0.707 ), float2( 0, -1 ), float2( 0.707, -0.707 ) };
	float3	acc	= s_scene.SampleLevel( smp_rtlinear, uv1, 0 ).rgb * 2.0;
	float	ws	= 2.0;
	[unroll]
	for ( int i = 0; i < 8; ++i )
	{
		const float2	u	= uv1 + disk[i] * rad * ( ( i & 1 ) ? 1.0 : 0.5 );
		const float		zt	= s_position.SampleLevel( smp_nofilter, u, 0 ).z;
		const float		w	= ( zt > 0.01 && zt < zs - 0.05 ) ? 0.0 : 1.0;
		acc	+= s_scene.SampleLevel( smp_rtlinear, u, 0 ).rgb * w;
		ws	+= w;
	}
	float3	refr	= acc / ws;
	const int	dbg	= int( dg_gb.x + 0.5 );
	if ( dbg == 1 ) return float4( s_scene.SampleLevel( smp_rtlinear, uv0, 0 ).rgb, 1.0 );
	if ( dbg == 3 ) return float4( refr, 1.0 );
	if ( dbg == 4 ) return float4( uv0, 0.0, 1.0 );
	if ( dbg == 5 ) return float4( frac( zs * 0.1 ).xxx, 1.0 );
	if ( dbg == 6 ) return float4( Ne * 0.5 + 0.5, 1.0 );
	if ( dbg == 7 ) return float4( 0.0, 1.0, 0.0, 1.0 );
	// толща: зеленоватый оттенок (гуще к краю блока) и молочное рассеяние дневного света
	refr	*= lerp( float3( 0.84, 0.96, 0.90 ), float3( 0.58, 0.82, 0.68 ), edge );
	refr	+= ( L_hemi_color.rgb + L_sun_color.rgb * 0.15 ) * 0.06;
	// отражение: небо (кубы) и блик солнца по Френелю
	const float3	V	= normalize( Pv );
	const float3	R	= reflect( V, Ne );
	const float3	Rw	= m_V[0].xyz * R.x + m_V[1].xyz * R.y + m_V[2].xyz * R.z;
	float3	env	= lerp( s_env0.Sample( smp_rtlinear, Rw ).rgb, s_env1.Sample( smp_rtlinear, Rw ).rgb, L_ambient.w );
	env	*= env;		// net1070: без удвоения - небо слишком светило под скользящим углом
	const float	F	= 0.04 + 0.96 * pow( 1.0 - saturate( dot( Ne, -V ) ), 5.0 );
	float3	final	= lerp( refr, env, saturate( F * dg_gb.y ) );
	if ( dbg == 2 ) return float4( env, 1.0 );
	final	+= L_sun_color.rgb * pow( saturate( dot( Rw, -L_sun_dir_w ) ), 140.0 ) * ( 0.25 + F );
	return float4( final, 1.0 );
}
#endif
#endif
