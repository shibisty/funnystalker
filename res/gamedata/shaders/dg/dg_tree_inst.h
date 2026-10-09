// net471 (DG): деревья экземплярами. Данные дерева (матрица, матрица в вид, свет) - не отдельными константами, а
// строкой массива tree_inst по номеру экземпляра (SV_InstanceID): один вызов рисует до DG_TREE_INST_MAX деревьев
// одной сетки (FTreeVisual::RenderBatch). Одно дерево - тот же массив, строка 0. Строка - 9 float4: m_xform (3),
// m_xform_v (3), c_scale, c_bias, c_sun (xy)
#ifndef DG_TREE_INST_H
#define DG_TREE_INST_H
#define DG_TREE_INST_MAX	64
#define DG_TREE_INST_STRIDE	9
uniform float4		tree_inst[DG_TREE_INST_MAX * DG_TREE_INST_STRIDE];
static float3x4		m_xform;
static float3x4		m_xform_v;
static float4		c_scale;
static float4		c_bias;
static float2		c_sun;		// x=*, y=+
void dg_tree_load( uint i )
{
	uint b = min( i, DG_TREE_INST_MAX - 1 ) * DG_TREE_INST_STRIDE;
	m_xform		= float3x4( tree_inst[b + 0], tree_inst[b + 1], tree_inst[b + 2] );
	m_xform_v	= float3x4( tree_inst[b + 3], tree_inst[b + 4], tree_inst[b + 5] );
	c_scale		= tree_inst[b + 6];
	c_bias		= tree_inst[b + 7];
	c_sun		= tree_inst[b + 8].xy;
}
#endif
