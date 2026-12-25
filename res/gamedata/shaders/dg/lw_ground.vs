#include "common.h"

// mm13 (doc/library_plan.md LW5б): мир библиотеки мувимейкера - земля. Плитка высот - та же сетка, что у моделей
// (lw_static.vs), но в координатах текстуры вершины лежат веса четырёх слоёв земли в узле (маска плитки):
// tc.x = w0 * 65536 + w1 * 256 + w2, tc.y = w3 (нули - маски нет). Место на карте цвета считается по месту вершины:
// lw_gnd0.xy - uv в углу плитки, lw_gnd0.zw - прирост на метр вдоль z и вдоль x мира.
struct lw_inst_t
{
	float4	r0;
	float4	r1;
	float4	r2;
};
StructuredBuffer<lw_inst_t>	lw_inst : register(t8);
uniform float4	lw_rec;		// xyz - угол плитки в мире движка, w - номер матрицы
uniform float4	lw_gnd0;	// карта цвета: xy - uv в углу плитки, zw - прирост на метр вдоль z и вдоль x
uniform float4	lw_gnd1;	// текстуры слоёв: xy - uv в углу плитки, z - 1 / метров на повтор, w - 1: слои есть
uniform float4	lw_gnd4;	// xy - угол плитки в мире (x, z по модулю 4096 м)

struct lw_vin
{
	float4	P	: POSITION;
	float4	N	: NORMAL;
	float2	tc	: TEXCOORD0;
};

struct lw_gv2p
{
	float2	tc			: TEXCOORD0;	// карта цвета
	float4	position	: TEXCOORD1;	// точка в виде, w - hemi
	float3	N			: TEXCOORD2;	// нормаль в виде
	float4	w			: TEXCOORD3;	// веса слоёв земли
	float4	duv			: TEXCOORD4;	// xy - uv текстур слоёв, zw - место в мире (x, z), м
	float3	T			: TEXCOORD5;	// ось x мира в виде
	float3	B			: TEXCOORD6;	// ось z мира в виде
	float4	hpos		: SV_Position;
};

lw_gv2p main( lw_vin I, uint iid : SV_InstanceID )
{
	lw_inst_t	m	= lw_inst[ uint( lw_rec.w + 0.5 ) + iid ];
	float4	p	= float4( I.P.xyz, 1.0 );
	float4	pw	= float4( dot( m.r0, p ) + lw_rec.x, dot( m.r1, p ) + lw_rec.y, dot( m.r2, p ) + lw_rec.z, 1.0 );

	float3	n	= I.N.xyz * 255.0;
	n			= ( n - 256.0 * step( 127.5, n ) ) / 127.0;
	float3	nw	= float3( dot( m.r0.xyz, n ), dot( m.r1.xyz, n ), dot( m.r2.xyz, n ) );
	nw			= nw / max( length( nw ), 0.000001 );

	float	pk	= I.tc.x + 0.5;
	float	w0	= floor( pk / 65536.0 );
	pk			= pk - w0 * 65536.0;
	float	w1	= floor( pk / 256.0 );
	float	w2	= floor( pk - w1 * 256.0 );

	lw_gv2p	O;
	O.hpos		= mul( m_VP, pw );
	O.position	= float4( mul( m_V, pw ), 0.75 );
	O.N			= mul( (float3x3)m_V, nw );
	O.tc		= lw_gnd0.xy + float2( I.P.z, I.P.x ) * lw_gnd0.zw;
	O.w			= float4( w0, w1, w2, I.tc.y ) / 255.0;
	O.duv		= float4( lw_gnd1.xy + I.P.xz * lw_gnd1.z, lw_gnd4.xy + I.P.xz );
	O.T			= mul( (float3x3)m_V, float3( 1.0, 0.0, 0.0 ) );
	O.B			= mul( (float3x3)m_V, float3( 0.0, 0.0, 1.0 ) );
	return O;
}
