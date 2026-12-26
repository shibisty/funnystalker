#include "common.h"

// mm8 (doc/library_plan.md LW3d): мир библиотеки мувимейкера - сетка уровня модели, расстановки экземплярами.
// Матрица расстановки - строка буфера lw_inst (три float4: строки 3x4, место - от угла ячейки) по номеру
// lw_rec.w + SV_InstanceID; lw_rec.xyz - угол ячейки в координатах мира движка. Вершина - 24 байта: место, нормаль
// байтами со знаком (в формате вершин - UBYTE4N, знак возвращается здесь), uv.
struct lw_inst_t
{
	float4	r0;
	float4	r1;
	float4	r2;
};
StructuredBuffer<lw_inst_t>	lw_inst : register(t8);
uniform float4	lw_rec;

struct lw_vin
{
	float4	P	: POSITION;
	float4	N	: NORMAL;
	float2	tc	: TEXCOORD0;
};

struct lw_v2p
{
	float2	tc			: TEXCOORD0;
	float4	position	: TEXCOORD1;	// точка в виде, w - hemi
	float3	N			: TEXCOORD2;	// нормаль в виде
	float3	wp			: TEXCOORD3;	// mm24: точка и нормаль в мире движка - картинке, что лежит по месту в мире
	float3	wn			: TEXCOORD4;
	float4	hpos		: SV_Position;
};

lw_v2p main( lw_vin I, uint iid : SV_InstanceID )
{
	lw_inst_t	m	= lw_inst[ uint( lw_rec.w + 0.5 ) + iid ];
	float4	p	= float4( I.P.xyz, 1.0 );
	float4	pw	= float4( dot( m.r0, p ) + lw_rec.x, dot( m.r1, p ) + lw_rec.y, dot( m.r2, p ) + lw_rec.z, 1.0 );

	float3	n	= I.N.xyz * 255.0;
	n			= ( n - 256.0 * step( 127.5, n ) ) / 127.0;
	float3	nw	= float3( dot( m.r0.xyz, n ), dot( m.r1.xyz, n ), dot( m.r2.xyz, n ) );
	nw			= nw / max( length( nw ), 0.000001 );

	lw_v2p	O;
	O.hpos		= mul( m_VP, pw );
	O.position	= float4( mul( m_V, pw ), 0.75 );
	O.N			= mul( (float3x3)m_V, nw );
	O.tc		= I.tc;
	O.wp		= pw.xyz;
	O.wn		= nw;
	return O;
}
