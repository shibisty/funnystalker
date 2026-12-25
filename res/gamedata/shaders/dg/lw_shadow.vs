#include "common.h"

// mm14 (doc/library_plan.md LW3е): мир библиотеки мувимейкера в карту тени солнца - только место вершины, как
// shadow_direct_base.vs у статики уровня (мир, вид - единичные, проекция - матрица каскада: m_WVP). Матрица
// расстановки и угол ячейки - как в lw_static.vs.
struct lw_inst_t
{
	float4	r0;
	float4	r1;
	float4	r2;
};
StructuredBuffer<lw_inst_t>	lw_inst : register(t8);
uniform float4	lw_rec;
uniform float4	lw_m0;	// mm21: xy - повтор картинки цвета (дыры вырезаемого - по ней же)

struct lw_vin
{
	float4	P	: POSITION;
	float4	N	: NORMAL;
	float2	tc	: TEXCOORD0;
};

struct lw_sv2p
{
	float2	tc		: TEXCOORD0;
	float4	hpos	: SV_Position;
};

lw_sv2p main( lw_vin I, uint iid : SV_InstanceID )
{
	lw_inst_t	m	= lw_inst[ uint( lw_rec.w + 0.5 ) + iid ];
	float4	p	= float4( I.P.xyz, 1.0 );
	float4	pw	= float4( dot( m.r0, p ) + lw_rec.x, dot( m.r1, p ) + lw_rec.y, dot( m.r2, p ) + lw_rec.z, 1.0 );

	lw_sv2p	O;
	O.hpos		= mul( m_WVP, pw );
	O.tc		= I.tc * lw_m0.xy;
	return O;
}
