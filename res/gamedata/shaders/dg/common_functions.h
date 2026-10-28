#ifndef	common_functions_h_included
#define	common_functions_h_included

//	contrast function
float Contrast(float Input, float ContrastPower)
{
     //piecewise contrast function
     bool IsAboveHalf = Input > 0.5 ;
     float ToRaise = saturate(2*(IsAboveHalf ? 1-Input : Input));
     float Output = 0.5*pow(ToRaise, ContrastPower); 
     Output = IsAboveHalf ? 1-Output : Output;
     return Output;
}

// net472 (DG): тонмаппинг AgX (Troy Sobotka; приближение кривой - B. Wrensch). Вход X-Ray - не линейный свет, а
// «гамма-пространство» (текстуры не линеаризуются) - в линейный (^2.2), AgX, выход - уже для экрана (sRGB).
// dg_tonemap: x - 0 кривая R4, 1 AgX; y - множитель экспозиции перед AgX (dg_tonemap_exposure)
uniform float4 dg_tonemap;
float3 dg_agx_contrast( float3 x )
{
	float3 x2 = x * x;
	float3 x4 = x2 * x2;
	return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
}
float3 dg_agx( float3 lin )
{
	const float3x3 agx_in = float3x3(
		0.842479062253094, 0.0423282422610123, 0.0423756549057051,
		0.0784335999999992, 0.878468636469772, 0.0784336,
		0.0792237451477643, 0.0791661274605434, 0.879142973793104 );
	const float3x3 agx_out = float3x3(
		1.19687900512017, -0.0528968517574562, -0.0529716355144438,
		-0.0980208811401368, 1.15190312990417, -0.0980434501171241,
		-0.0990297440797205, -0.0989611768448433, 1.15107367264116 );
	const float min_ev = -12.47393;
	const float max_ev = 4.026069;
	float3 v = mul( max( lin, 1e-10 ), agx_in );
	v = clamp( log2( v ), min_ev, max_ev );
	v = ( v - min_ev ) / ( max_ev - min_ev );
	v = dg_agx_contrast( v );
	return saturate( mul( v, agx_out ) );	// уже кодировано для экрана (без ^2.2)
}
// net475-477 (PBR-lite, lmodel.h, hmodel.h): dg_pbr - x вкл, y/z шероховатость при блеске 0/1, w сила блика;
// dg_pbr2 - x сила металла, y доля диффузного у металла, z сила отражения окружения (P3)
uniform float4 dg_pbr;
uniform float4 dg_pbr2;
// net484: листва (деревья, кусты, трава с альфа-тестом) - x режим (0 выкл, 1 вкл, 2 отладка - зелёным),
// y обёртка света (терминатор мягче), z просвет (свет сзади сквозь лист), w сила блика (и отражения неба)
// dg_foliage2: x наименьшая шероховатость, y сила диффузного
uniform float4 dg_foliage;
#ifdef DG_GBUFFER2
#define DG_FOLIAGE_HEMI(h) ( (h) + 2.0 )
#else
#define DG_FOLIAGE_HEMI(h) (h)
#endif
uniform float4 dg_foliage2;
// net486: кожа - x режим (0 выкл, 1 вкл, 2 отладка - оранжевым), y обёртка (красный глубже - рассеяние под кожей),
// z наименьшая шероховатость, w сила блика
uniform float4 dg_skin;
uniform float4 dg_skin2;	// net489: x - разница каналов обёртки (рассеяние красного)
// net706/708: комнаты за окнами - x сила, y отладка, z доля комнат со светом (0 - мёртвый город), w свечение ночью
// (ночь x яркость; сведение прибавляет альбедо x w там, где бит 15 rt_Normal.w)
uniform float4 dg_interior;
uniform float4 dg_interior2;	// net710: x отступ стен от окна, y пол ниже низа окна, z потолок выше верха, w глубина (м)
uniform float4 dg_interior3;	// net712: x доля штор/тюля/жалюзи (0 - нет), y доля мебели (0 - нет)
// net483: мокрое (дождь) - x сила (dg_ssr_wet: шероховатость к 0,05), y усиление доли отражения (dg_ssr_wet_boost)
uniform float4 dg_wet;
// net607: x - режим показа слагаемых освещения (dg_light_debug); net608: y - мип куба для окружающего (dg_ambient_lod)
uniform float4 dg_light_dbg;
// net476 (P2): металл - из материала текстуры (.thm: 0 OrenNayar_Blin, 1 Blin_Phong, 2 Phong_Metal,
// 3 Metal_OrenNayar + вес; в G-буфере m = (материал + вес + 0,5) / 4): чистый металл - 3, к 2 и 4 - на нет
float dg_metal( float m )
{
	return saturate( 1.0 - abs( m * 4.0 - 0.5 - 3.0 ) ) * dg_pbr2.x;
}
float dg_roughness( float gloss )
{
	return clamp( lerp( dg_pbr.y, dg_pbr.z, saturate( gloss ) ), 0.04, 1.0 );
}
// net1030: шероховатость мокрого. Было: мокрое - 0,05 у любой поверхности (асфальт и земля - зеркало). Плёнка воды
// заполняет микрорельеф лишь частью: шероховатость мокрого = сухая x dg_wet.z (0,45), не ниже 0,05; лужа (блеск
// после дождя ~1: проход дождя ставит его в пятнах луж) - ровная вода, 0,03. wet - доля мокрого (dg_gb_wet)
// net1034: (1) мокрое не теряет отражение совсем: цель - в пределах 0,06..0,25 (у шершавого асфальта 0,3 x 0,85 = 0,25 -
// отражение света и предметов пятном, без деталей, как на фото мокрого асфальта у фонаря); (2) угол: плёнка воды над
// шершавым - под ногами видно шероховатость (свет уходит в воду и рассеивается), к горизонту растёт отражение от
// гладкой поверхности воды (Френель воды): шероховатость к 0,04 по (1 - nv)^3 x dg_wet.w (dg_wet_film)
float dg_wet_roughness( float rough, float wet, float gloss_wet, float nv )
{
	float	target	= clamp( rough * dg_wet.z, 0.06, 0.25 );
	target	= lerp( target, 0.03, saturate( ( gloss_wet - 0.97 ) * 33.0 ) );
	float	r		= lerp( rough, target, saturate( wet ) );
	const float	g	= 1.0 - saturate( nv );
	return lerp( r, 0.04, saturate( wet ) * g * g * g * dg_wet.w );
}
// net1037: цвет неба по времени суток и погоде (dg_skylight_*, считает r2.cpp) - перекраска самого неба (атмосферы, без
// облаков), его отражений и тумана; свет сцены - как был (доля dg_skylight_light, 0). Не фильтр на мир: яркость
// сохраняется, меняется цвет: m = lerp(яркость, цвет, насыщенность) -> к яркость x оттенок (доля «замены») -> x сила
uniform float4 dg_skylight;		// rgb - оттенок (яркость 1), w - сила
uniform float4 dg_skylight2;	// x - насыщенность, y - замена цвета, z - доля на небе, w - на тумане
uniform float4 dg_skylight3;	// x - доля на отражениях неба, y - на свете от неба (окружающий)
float3 dg_sky_grade( float3 c, float share )
{
	const float	l	= dot( c, float3( 0.2126, 0.7152, 0.0722 ) );
	float3	m	= max( lerp( l.xxx, c, dg_skylight2.x ), 0.0 );
	m	= lerp( m, l * dg_skylight.rgb, saturate( dg_skylight2.y ) ) * dg_skylight.w;
	return lerp( c, m, saturate( share ) );
}
// net477 (P3): доля отражения окружения (split-sum, приближение Karis 2014 вместо таблицы BRDF)
float3 dg_env_brdf( float3 F0, float rough, float nv )
{
	const float4 c0 = float4( -1, -0.0275, -0.572, 0.022 );
	const float4 c1 = float4( 1, 0.0425, 1.04, -0.04 );
	float4 r = rough * c0 + c1;
	float a004 = min( r.x * r.x, exp2( -9.28 * nv ) ) * r.x + r.y;
	float2 AB = float2( -1.04, 1.04 ) * a004 + r.zw;
	return F0 * AB.x + AB.y;
}

// значение X-Ray (гамма, уже с экспозицией) -> цвет экрана
float3 dg_tone( float3 rgb )
{
	return dg_agx( pow( max( rgb, 0 ), 2.2 ) * dg_tonemap.y );
}
// сборка 1: low - экран (AgX или кривая R4), high - для bloom как было
void tonemap_scene( out float4 low, out float4 high, float3 rgb, float scale )
{
	if ( dg_tonemap.x > 0.5 )
	{
		rgb		= rgb * scale;
		low		= dg_tone( rgb ).xyzz;
		high	= rgb.xyzz / def_hdr;
		return;
	}
	const float w2 = 1.7 * 1.7;
	rgb		= rgb * scale;
	low		= ( ( rgb * ( 1 + rgb / w2 ) ) / ( rgb + 1 ) ).xyzz;
	high	= rgb.xyzz / def_hdr;
}

void tonemap( out float4 low, out float4 high, float3 rgb, float scale)
{
	rgb		=	rgb*scale;

	const float fWhiteIntensity = 1.7;

	const float fWhiteIntensitySQR = fWhiteIntensity*fWhiteIntensity;

//	low		=	(rgb/(rgb + 1)).xyzz;
	low		=	( (rgb*(1+rgb/fWhiteIntensitySQR)) / (rgb+1) ).xyzz;

	high	=	rgb.xyzz/def_hdr;	// 8x dynamic range

/*
	rgb		=	rgb*scale;

	low		=	rgb.xyzz;
	high	=	low/def_hdr;	// 8x dynamic range
*/
}

float4 combine_bloom( float3  low, float4 high)	
{
        return float4( low + high*high.a, 1.h );
}

float calc_fogging( float4 w_pos )      
{
	return dot(w_pos,fog_plane);         
}

float2 unpack_tc_base( float2 tc, float du, float dv )
{
		return (tc.xy + float2	(du,dv))*(32.f/32768.f); //!Increase from 32bit to 64bit floating point
}

float3 calc_sun_r1( float3 norm_w )    
{
	return L_sun_color*saturate(dot((norm_w),-L_sun_dir_w));                 
}

float3 calc_model_hemi_r1( float3 norm_w )    
{
 return max(0,norm_w.y)*L_hemi_color;
}

float3 calc_model_lq_lighting( float3 norm_w )    
{
	return L_material.x*calc_model_hemi_r1(norm_w) + L_ambient + L_material.y*calc_sun_r1(norm_w);
}

float3 	unpack_normal( float3 v )	{ return 2*v-1; }
float3 	unpack_bx2( float3 v )	{ return 2*v-1; }
float3 	unpack_bx4( float3 v )	{ return 4*v-2; } //!reduce the amount of stretching from 4*v-2 and increase precision
float2 	unpack_tc_lmap( float2 tc )	{ return tc*(1.f/32768.f);	} // [-1  .. +1 ] 
float4	unpack_color( float4 c ) { return c.bgra; }
float4	unpack_D3DCOLOR( float4 c ) { return c.bgra; }
float3	unpack_D3DCOLOR( float3 c ) { return c.bgr; }

float3   p_hemi( float2 tc )
{
//	float3	t_lmh = tex2D (s_hemi, tc);
//	float3	t_lmh = s_hemi.Sample( smp_rtlinear, tc);
//	return	dot(t_lmh,1.h/4.h);
	float4	t_lmh = s_hemi.Sample( smp_rtlinear, tc);
	return	t_lmh.a;
}

float   get_hemi( float4 lmh)
{
	return lmh.a;
}

float   get_sun( float4 lmh)
{
	return lmh.g;
}

float3	v_hemi(float3 n)
{
	return L_hemi_color*(.5f + .5f*n.y);                   
}

float3	v_sun(float3 n)                        	
{
	return L_sun_color*dot(n,-L_sun_dir_w);                
}

float3	calc_reflection( float3 pos_w, float3 norm_w )
{
    return reflect(normalize(pos_w-eye_position), norm_w);
}

#define USABLE_BIT_1                uint(0x00002000)
#define USABLE_BIT_2                uint(0x00004000)
#define USABLE_BIT_3                uint(0x00008000)
#define USABLE_BIT_4                uint(0x00010000)
#define USABLE_BIT_5                uint(0x00020000)
#define USABLE_BIT_6                uint(0x00040000)
#define USABLE_BIT_7                uint(0x00080000)
#define USABLE_BIT_8                uint(0x00100000)
#define USABLE_BIT_9                uint(0x00200000)
#define USABLE_BIT_10               uint(0x00400000)
#define USABLE_BIT_11               uint(0x00800000)   // At least two of those four bit flags must be mutually exclusive (i.e. all 4 bits must not be set together)
#define USABLE_BIT_12               uint(0x01000000)   // This is because setting 0x47800000 sets all 5 FP16 exponent bits to 1 which means infinity
#define USABLE_BIT_13               uint(0x02000000)   // This will be translated to a +/-MAX_FLOAT in the FP16 render target (0xFBFF/0x7BFF), overwriting the 
#define USABLE_BIT_14               uint(0x04000000)   // mantissa bits where other bit flags are stored.
#define USABLE_BIT_15               uint(0x80000000)
#define MUST_BE_SET                 uint(0x40000000)   // This flag *must* be stored in the floating-point representation of the bit flag to store

/*
float2 gbuf_pack_normal( float3 norm )
{
   float2 res;

   res = 0.5 * ( norm.xy + float2( 1, 1 ) ) ;
   res.x *= ( norm.z < 0 ? -1.0 : 1.0 );

   return res;
}

float3 gbuf_unpack_normal( float2 norm )
{
   float3 res;

   res.xy = ( 2.0 * abs( norm ) ) - float2(1,1);

   res.z = ( norm.x < 0 ? -1.0 : 1.0 ) * sqrt( abs( 1 - res.x * res.x - res.y * res.y ) );

   return res;
}
*/

#ifdef DG_GBUFFER2
// net467 (DG, G-буфер 2): нормаль - октаэдр в [0, 1] (RGBA16 UNORM, 2x16 бит, без потери знака z); hemi (8 бит) и
// материал (5 бит, как прежде) - одно число 16 бит
float2 gbuf_oct_wrap( float2 v )
{
	return ( 1.0 - abs( v.yx ) ) * float2( v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0 );
}
float2 gbuf_pack_normal( float3 n )
{
	n /= ( abs( n.x ) + abs( n.y ) + abs( n.z ) + 1e-8 );
	float2 e = n.z >= 0.0 ? n.xy : gbuf_oct_wrap( n.xy );
	return e * 0.5 + 0.5;
}
float3 gbuf_unpack_normal( float2 e )
{
	float2 f = e * 2.0 - 1.0;
	float3 n = float3( f.x, f.y, 1.0 - abs( f.x ) - abs( f.y ) );
	float t = saturate( -n.z );
	n.x += n.x >= 0.0 ? -t : t;
	n.y += n.y >= 0.0 ? -t : t;
	return normalize( n );
}
float gbuf_pack_hemi_mtl( float hemi, float mtl, float foliage = 0, float skin = 0, float glow = 0 )
{
	uint pm = uint( ( mtl / 1.333333333 ) * 31.0 ) & 31u;
	// net484: бит 13 - листва (биты 13-15 были свободны); net486: бит 14 - кожа; net708: бит 15 - свечение (окна)
	uint packed = uint( saturate( hemi ) * 255.9 ) | ( pm << 8 ) | ( foliage > 0.5 ? ( 1u << 13 ) : 0u )
		| ( skin > 0.5 ? ( 1u << 14 ) : 0u ) | ( glow > 0.5 ? ( 1u << 15 ) : 0u );
	return float( packed ) / 65535.0;
}
float gbuf_unpack_glow( float v )
{
	return float( ( uint( v * 65535.0 + 0.5 ) >> 15 ) & 1u );
}
float gbuf_unpack_foliage( float v )
{
	return float( ( uint( v * 65535.0 + 0.5 ) >> 13 ) & 1u );
}
float gbuf_unpack_skin( float v )
{
	return float( ( uint( v * 65535.0 + 0.5 ) >> 14 ) & 1u );
}
float gbuf_unpack_hemi( float v )
{
	return float( uint( v * 65535.0 + 0.5 ) & 255u ) * ( 1.0 / 254.8 );
}
float gbuf_unpack_mtl( float v )
{
	return float( ( uint( v * 65535.0 + 0.5 ) >> 8 ) & 31u ) * ( 1.0 / 31.0 ) * 1.333333333;
}
#else
// Holger Gruen AMD - I change normal packing and unpacking to make sure N.z is accessible without ALU cost
// this help the HDAO compute shader to run more efficiently
float2 gbuf_pack_normal( float3 norm )
{
   float2 res;

   res.x  = norm.z;
   res.y  = 0.5f * ( norm.x + 1.0f ) ;
   res.y *= ( norm.y < 0.0f ? -1.0f : 1.0f );

   return res;
}

float3 gbuf_unpack_normal( float2 norm )
{
   float3 res;

   res.z  = norm.x;
   res.x  = ( 2.0f * abs( norm.y ) ) - 1.0f;
   res.y = ( norm.y < 0 ? -1.0 : 1.0 ) * sqrt( abs( 1 - res.x * res.x - res.z * res.z ) );

   return res;
}

float gbuf_pack_hemi_mtl( float hemi, float mtl )
{
   uint packed_mtl = uint( ( mtl / 1.333333333 ) * 31.0 );
//   uint packed = ( MUST_BE_SET + ( uint( hemi * 255.0 ) << 13 ) + ( ( packed_mtl & uint( 31 ) ) << 21 ) );
	//	Clamp hemi max value
	uint packed = ( MUST_BE_SET + ( uint( saturate(hemi) * 255.9 ) << 13 ) + ( ( packed_mtl & uint( 31 ) ) << 21 ) );

   if( ( packed & USABLE_BIT_13 ) == 0 )
      packed |= USABLE_BIT_14;

   if( packed_mtl & uint( 16 ) )
      packed |= USABLE_BIT_15;

   return asfloat( packed );
}

float gbuf_unpack_hemi( float mtl_hemi )
{
//   return float( ( asuint( mtl_hemi ) >> 13 ) & uint(255) ) * (1.0/255.0);
	return float( ( asuint( mtl_hemi ) >> 13 ) & uint(255) ) * (1.0/254.8);
}

float gbuf_unpack_mtl( float mtl_hemi )
{
   uint packed       = asuint( mtl_hemi );
   uint packed_hemi  = ( ( packed >> 21 ) & uint(15) ) + ( ( packed & USABLE_BIT_15 ) == 0 ? 0 : 16 );
   return float( packed_hemi ) * (1.0/31.0) * 1.333333333;
}
#endif // DG_GBUFFER2

#ifdef DG_VELOCITY
// net439 (DG): смещение точки за кадр (вид) - ставит пиксельный шейдер (DG_DISP) до pack_gbuffer; не ставил - 0
static float3 dg_disp = 0;
#define DG_DISP(I) dg_disp = (I).disp
// net997 (dg_plan §3.20 шаг 2): самозатенение POM - доля солнца точки в velocity.w: 1 - как всегда (нет рельефа),
// 0,5..1 - пишет POM (0,5 - рельеф целиком закрывает солнце); 0 - цель не писалась (очищена) - солнцу «нет сведений»
static float dg_pom_sun_w = 1.0;
// net1033 (dg_plan §3.20а, задача A(1)): rt_Normal.z (16 бит) - блеск до мокрого (старшие 8 бит) и «впадина» рельефа
// (младшие 8: 1 - открыто, 0 - глубина шва). Впадину пишет POM (высота в точке попадания), её умножают источники света
// (lmodel.h): швы кладки темнее в свете фонаря, как на эталоне Homefront. Блеск для z - dg_gloss_dry_out (мокрая
// кладка net1029), иначе блеск альбедо
static float dg_cav_out = 1.0;
static float dg_gloss_dry_out = -1.0;
float dg_pack_gloss_cav( float gloss, float cav )
{
	return ( round( saturate( gloss ) * 255.0 ) * 256.0 + round( saturate( cav ) * 255.0 ) ) / 65535.0;
}
float dg_unpack_gloss( float z )
{
	return floor( round( z * 65535.0 ) / 256.0 ) / 255.0;
}
float dg_unpack_cav( float z )
{
	const float v = round( z * 65535.0 );
	return ( v - floor( v / 256.0 ) * 256.0 ) / 255.0;
}
#else
#define DG_DISP(I)
#endif

#include "dg_surface.h"	// net703: ступень 4 «Поверхности»

// net708: свечение точки (окно с огнём ночью) - ставит пиксельный шейдер до pack_gbuffer (бит 15 rt_Normal.w)
static float dg_glow_out = 0;

// net947 (FP4.4, восстановлено net998): порог дизеринга по лучу точки (вид) - у сетки дерева и импостора на одном
// пикселе одинаков (точки на одном луче: одно xy/z); interleaved gradient noise по направлению луча
float dg_fp4_noise( float3 pv )
{
	const float2 p = pv.xy / max( abs( pv.z ), 1e-3 ) * 1024.0;
	return frac( 52.9829189 * frac( dot( floor( p ), float2( 0.06711056, 0.00583715 ) ) ) );
}

#ifndef EXTEND_F_DEFFER
f_deffer pack_gbuffer( float4 norm, float4 pos, float4 col )
#else
f_deffer pack_gbuffer( float4 norm, float4 pos, float4 col, uint imask )
#endif
{
	f_deffer res;

#ifndef GBUFFER_OPTIMIZATION
	res.position	= pos;
	res.Ne			= norm;
	res.C			   = col;
#elif defined( DG_GBUFFER2 )
	// net467: глубина - своей целью (R32F), нормаль и hemi/материал - своей (RGBA16)
	res.position	= float4( pos.z, 0, 0, 0 );
	// net475: z - блеск (gloss) для PBR-lite: свет считает шероховатость из него (lmodel.h, dg_pbr)
	// net484: hemi > 1,5 - метка вершинного шейдера дерева/травы (DG_FOLIAGE_HEMI); листва - только с альфа-тестом
	float	dg_h	= norm.w;
	float	dg_fol	= 0;
	// net947 (восстановлено net998): метка доли импостора дерева - DG_FOLIAGE_HEMI(h) = h + 2 + 4 x (1 + q), q = 0..15
	// (dg_tree_inst.h): снять и уступить точку импостору - сетка остаётся при пороге >= q/15
	if ( dg_h > 3.5 )
	{
		const float k = floor( ( dg_h - 2.0 ) / 4.0 );	// 1 + q
		dg_h -= 4.0 * k;
		clip( dg_fp4_noise( pos.xyz ) - ( k - 1.0 ) / 15.0 );
	}
	if ( dg_h > 1.5 )
	{
		dg_h	-= 2.0;
#ifdef DG_AREF
		dg_fol	= 1;
#endif
	}
	dg_surface_layers( norm.xyz, pos.xyz, dg_h, col );	// net703 (S4.0c): слои поверхности, пока пусто
	float	dg_skin_f	= 0;
#ifdef DG_SKIN
	dg_skin_f	= 1;	// net486: лицо (uber_deffer - по имени текстуры)
#endif
	res.Ne			= float4( gbuf_pack_normal( norm.xyz ), dg_pack_gloss_cav( dg_gloss_dry_out >= 0.0 ? dg_gloss_dry_out : col.w, dg_cav_out ),	// net1033
						  gbuf_pack_hemi_mtl( dg_h, pos.w, dg_fol, dg_skin_f, dg_glow_out ) );
	res.C			   = col;
#else
	res.position	= float4( gbuf_pack_normal( norm ), pos.z, gbuf_pack_hemi_mtl( norm.w, pos.w ) );
	res.C			   = col;
#endif

#ifdef EXTEND_F_DEFFER
   res.mask = imask;
#endif
#ifdef DG_VELOCITY
	res.velocity	= float4( dg_disp, dg_pom_sun_w ); // net997: w - доля солнца после самозатенения POM
#endif

	return res;
}

#ifdef DG_GBUFFER2
// net475: блеск точки последнего gbuffer_load_data - свету (plight_*, lmodel.h) без смены их подписей: каждый шейдер
// света читает G-буфер своей точки, затем зовёт plight_*
static float dg_gb_gloss = 0;
// net483: мокрое точки - прибавка дождя к блеску (rt_Color.a после дождя минус rt_Normal.z до него, до 0,5)
static float dg_gb_wet = 0;
static float dg_gb_gloss_dry = 0;	// net1030: блеск поверхности до мокрого (rt_Normal.z)
static float dg_gb_cav = 1;	// net1033: впадина рельефа (1 - открыто)
// net484: листва точки (бит 13 rt_Normal.w)
static float dg_gb_foliage = 0;
// net486: кожа точки (бит 14 rt_Normal.w)
static float dg_gb_skin = 0;
// net708: свечение точки (бит 15 rt_Normal.w)
static float dg_gb_glow = 0;
#endif
#ifdef GBUFFER_OPTIMIZATION
gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD, float2 pos2d, int iSample )
{
	gbuffer_data gbd;

	gbd.P = float3(0,0,0);
	gbd.hemi = 0;
	gbd.mtl = 0;
	gbd.C = 0;
	gbd.N = float3(0,0,0);

#ifndef USE_MSAA
	float4 P	= s_position.Sample( smp_nofilter, tc );
#else
	float4 P	= s_position.Load( int3( pos2d, 0 ), iSample );
#endif

	// 3d view space pos reconstruction math
	// center of the plane (0,0) or (0.5,0.5) at distance 1 is eyepoint(0,0,0) + lookat (assuming |lookat| ==1
	// left/right = (0,0,1) -/+ tan(fHorzFOV/2) * (1,0,0 ) 
	// top/bottom = (0,0,1) +/- tan(fVertFOV/2) * (0,1,0 )
	// lefttop		= ( -tan(fHorzFOV/2),  tan(fVertFOV/2), 1 )
	// righttop		= (  tan(fHorzFOV/2),  tan(fVertFOV/2), 1 )
	// leftbottom   = ( -tan(fHorzFOV/2), -tan(fVertFOV/2), 1 )
	// rightbottom	= (  tan(fHorzFOV/2), -tan(fVertFOV/2), 1 )
	gbd.P  = float3( P.z * ( pos2d * pos_decompression_params.zw - pos_decompression_params.xy ), P.z );
#if defined( DG_GBUFFER2 ) && !defined( USE_MSAA )
	// net475; net478: блеск - из альбедо (rt_Color.a): дождь (rain_apply_gloss) поднимает его там, после G-буфера -
	// мокрое глянцевое и в PBR. s_diffuse привязан везде, где s_position (Blender_Recorder_R3)
	dg_gb_gloss = s_diffuse.Sample( smp_nofilter, tc ).w;
	{
		const float nz = s_normal.Sample( smp_nofilter, tc ).z;
		dg_gb_gloss_dry = dg_unpack_gloss( nz );	// net1030; net1033: старшие 8 бит
		dg_gb_cav = dg_unpack_cav( nz );	// net1033
	}
	dg_gb_wet = saturate( ( dg_gb_gloss - dg_gb_gloss_dry ) * 2.0 ) * dg_wet.x;
	dg_gb_foliage = gbuf_unpack_foliage( P.w ) * step( 0.5, dg_foliage.x );
	dg_gb_skin = gbuf_unpack_skin( P.w ) * step( 0.5, dg_skin.x );
	dg_gb_glow = gbuf_unpack_glow( P.w );	// net708
#endif

	// reconstruct N
	gbd.N = gbuf_unpack_normal( P.xy );

	// reconstruct material
	gbd.mtl	= gbuf_unpack_mtl( P.w );

   // reconstruct hemi
   gbd.hemi = gbuf_unpack_hemi( P.w );

#ifndef USE_MSAA
   float4	C	= s_diffuse.Sample( smp_nofilter, tc );
#else
   float4	C	= s_diffuse.Load( int3( pos2d, 0 ), iSample );
#endif

	gbd.C		= C.xyz;
	gbd.gloss	= C.w;

	return gbd;
}

gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD, float2 pos2d )
{
   return gbuffer_load_data( tc, pos2d, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, float2 pos2d )
{
	float2  delta	  = ( ( OffsetTC - tc ) * pos_decompression_params2.xy );

	return gbuffer_load_data( OffsetTC, pos2d + delta, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, float2 pos2d, uint iSample )
{
   float2  delta	  = ( ( OffsetTC - tc ) * pos_decompression_params2.xy );

   return gbuffer_load_data( OffsetTC, pos2d + delta, iSample );
}

#else // GBUFFER_OPTIMIZATION
gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD, uint iSample )
{
	gbuffer_data gbd;

#ifndef USE_MSAA
	float4 P	= s_position.Sample( smp_nofilter, tc );
#else
   float4 P	= s_position.Load( int3( tc * pos_decompression_params2.xy, 0 ), iSample );
#endif

	gbd.P		= P.xyz;
	gbd.mtl		= P.w;

#ifndef USE_MSAA
	float4 N	= s_normal.Sample( smp_nofilter, tc );
#else
	float4 N	= s_normal.Load( int3( tc * pos_decompression_params2.xy, 0 ), iSample );
#endif

	gbd.N		= N.xyz;
	gbd.hemi	= N.w;

#ifndef USE_MSAA
	float4	C	= s_diffuse.Sample(  smp_nofilter, tc );
#else
	float4	C	= s_diffuse.Load( int3( tc * pos_decompression_params2.xy, 0 ), iSample );
#endif


	gbd.C		= C.xyz;
	gbd.gloss	= C.w;

	return gbd;
}

gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD  )
{
   return gbuffer_load_data( tc, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, uint iSample )
{
   return gbuffer_load_data( OffsetTC, iSample );
}

#endif // GBUFFER_OPTIMIZATION

//////////////////////////////////////////////////////////////////////////
//	Aplha to coverage code
#if ( defined( MSAA_ALPHATEST_DX10_1_ATOC ) || defined( MSAA_ALPHATEST_DX10_1 ) )

#if MSAA_SAMPLES == 2
uint alpha_to_coverage ( float alpha, float2 pos2d )
{
	uint mask;
	uint pos = uint(pos2d.x) | uint( pos2d.y);
	if( alpha < 0.3333 )
		mask = 0;
	else if( alpha < 0.6666 )
		mask = 1 << ( pos & 1 );
	else 
		mask = 3;

	return mask;
}
#endif

#if MSAA_SAMPLES == 4
uint alpha_to_coverage ( float alpha, float2 pos2d )
{
	uint mask;

	float off = float( ( uint(pos2d.x) | uint( pos2d.y) ) & 3 );
	alpha = saturate( alpha - off * ( ( 0.2 / 4.0 ) / 3.0 ) );
	if( alpha < 0.40 )
	{
		if( alpha < 0.20 )
			mask = 0;	
		else if( alpha < 0.40 ) // only one bit set
			mask = 1;
	}
  else
  {
	if( alpha < 0.60 ) // 2 bits set => 1100 0110 0011 1001 1010 0101
	{
		mask = 3;
	}
	else if( alpha < 0.8 ) // 3 bits set => 1110 0111 1011 1101 
	  mask = 7;
	else
	  mask = 0xf;
 }

	return mask;
}
#endif

#if MSAA_SAMPLES == 8
uint alpha_to_coverage ( float alpha, float2 pos2d )
{
	uint mask;

	float off = float( ( uint(pos2d.x) | uint( pos2d.y) ) & 3 );
	alpha = saturate( alpha - off * ( ( 0.1111 / 8.0 ) / 3.0 ) );
  if( alpha < 0.4444 )
  {
	if( alpha < 0.2222 )
	{
		if( alpha < 0.1111 )
			mask = 0;	
		else // only one bit set 0.2222
			mask = 1;
	}
	else 
	{
		if( alpha < 0.3333 ) // 2 bits set0=> 10000001 + 11000000 .. 00000011 : 8 // 0.2222
		  				   //        set1=> 10100000 .. 00000101 + 10000010 + 01000001 : 8
						   //		set2=> 10010000 .. 00001001 + 10000100 + 01000010 + 00100001 : 8
						   //		set3=> 10001000 .. 00010001 + 10001000 + 01000100 + 00100010 + 00010001 : 8
		{  
			mask = 3;
		}
	    else // 3 bits set0 => 11100000 .. 00000111 + 10000011 + 11000001 : 8 ? 0.4444 // 0.3333
			 //        set1 => 10110000 .. 00001011 + 10000101 + 11000010 + 01100001: 8
			 //        set2 => 11010000 .. 00001101 + 10000110 + 01000011 + 10100001: 8
			 //        set3 => 10011000 .. 00010011 + 10001001 + 11000100 + 01100010 + 00110001 : 8
			 //        set4 => 11001000 .. 00011001 + 10001100 + 01000110 + 00100011 + 10010001 : 8
		{
			mask = 0x7;
		}
	}
  }
  else
  {
	  if( alpha < 0.6666 )
	  {
		if( alpha < 0.5555 ) // 4 bits set0 => 11110000 .. 00001111 + 10000111 + 11000011 + 11100001 : 8 // 0.5555
		 				   //        set1 => 11011000 .. 00011011 + 10001101 + 11000110 + 01100011 + 10110001 : 8
						   //        set2 => 11001100 .. 00110011 + 10011001 : 4 make 8
						   //        set3 => 11000110 + 01100011 + 10110001 + 11011000 + 01101100 + 00110110 + 00011011 + 10001101 : 8
						   //        set4 => 10111000 .. 00010111 + 10001011 + 11000101 + 11100010 + 01110001 : 8
						   //        set5 => 10011100 .. 00100111 + 10010011 + 11001001 + 11100100 + 01110010 + 00111001 : 8
						   //        set6 => 10101010 .. 01010101 : 2 make 8
						   //        set7 => 10110100 +  01011010 + 00101101 + 10010110 + 01001011 + 10100101 + 11010010 + 01101001 : 8
						   //        set8 => 10011010 +  01001101 + 10100110 + 01010011 + 10101001 + 11010100 + 01101010 + 00110101 : 8
		{
			mask = 0xf;
		}
		else // 5 bits set0 => 11111000 01111100 00111110 00011111 10001111 11000111 11100011 11110001 : 8  // 0.6666
		     //        set1 => 10111100 : 8
		     //        set2 => 10011110 : 8
		     //        set3 => 11011100 : 8
		     //        set4 => 11001110 : 8
		     //        set5 => 11011010 : 8
		     //        set6 => 10110110 : 8
		{
			mask = 0x1F;
		}
	  }
	  else
	  {
		if( alpha < 0.7777 ) // 6 bits set0 => 11111100 01111110 00111111 10011111 11001111 11100111 11110011 11111001 : 8
						  //        set1 => 10111110 : 8
						  //        set2 => 11011110 : 8
		{
			mask = 0x3F;
		}
		else if( alpha < 0.8888 ) // 7 bits set0 => 11111110 :8
		{
			mask = 0x7F;
		}
		else // all 8 bits set
			mask = 0xFF;
	 }
  }

	return mask;
}
#endif
#endif



#endif	//	common_functions_h_included
