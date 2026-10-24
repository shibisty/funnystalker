#ifndef SLOAD_H
#define SLOAD_H

#include "common.h"

// net1003 (dg_plan §3.20, шаг 3): смещение глубины POM - насколько точка попадания глубже поверхности вдоль луча
// взгляда (м, вид); deffer_base_bump.ps сдвигает позицию G-буфера (линейная глубина - по ней свет, SSAO, тени)
static float dg_pom_depth = 0.0;

#ifdef	MSAA_ALPHATEST_DX10_1
#if MSAA_SAMPLES == 2
static const float2 MSAAOffsets[2] = { float2(4,4), float2(-4,-4) };
#endif
#if MSAA_SAMPLES == 4
static const float2 MSAAOffsets[4] = { float2(-2,-6), float2(6,-2), float2(-6,2), float2(2,6) };
#endif
#if MSAA_SAMPLES == 8
static const float2 MSAAOffsets[8] = { float2(1,-3), float2(-1,3), float2(5,1), float2(-3,-5), 
								               float2(-5,5), float2(-7,-1), float2(3,7), float2(7,-7) };
#endif
#endif	//	MSAA_ALPHATEST_DX10_1

//////////////////////////////////////////////////////////////////////////////////////////
// Bumped surface loader                //
//////////////////////////////////////////////////////////////////////////////////////////
struct	surface_bumped
{
	float4	base;
	float3	normal;
	float	gloss;
	float	height;

};

#if defined( DG_GBUFFER2 ) && defined( DG_AREF )
// net485: альфа-тест листвы/сеток при увеличении. Атлас травы (build_details, 1024x512 DXT1 - альфа 1 бит) вблизи
// растянут в 8-10 раз: билинейная альфа режет форму ступеньками по сетке текселей. Где тексель крупнее пикселя -
// альфа бикубическим B-сплайном (4 билинейные выборки, мип 0) - края и дыры плавные.
// dg_alpha: x режим (0 выкл, 1 вкл, 2 отладка - фиолетовым, где бикубика), y порог альфа-теста (def_aref - как было)
uniform float4 dg_alpha;
float dg_alpha_bspline( float2 tc, float2 ts )
{
	float2 st = tc * ts - 0.5;
	float2 i = floor( st );
	float2 f = st - i;
	float2 f2 = f * f, f3 = f2 * f;
	float2 w0 = ( 1.0 - 3.0 * f + 3.0 * f2 - f3 ) / 6.0;
	float2 w1 = ( 4.0 - 6.0 * f2 + 3.0 * f3 ) / 6.0;
	float2 w2 = ( 1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3 ) / 6.0;
	float2 w3 = f3 / 6.0;
	float2 g0 = w0 + w1, g1 = w2 + w3;
	float2 h0 = ( i - 0.5 + w1 / g0 ) / ts;
	float2 h1 = ( i + 1.5 + w3 / g1 ) / ts;
	float a00 = s_base.SampleLevel( smp_base, h0, 0 ).w;
	float a10 = s_base.SampleLevel( smp_base, float2( h1.x, h0.y ), 0 ).w;
	float a01 = s_base.SampleLevel( smp_base, float2( h0.x, h1.y ), 0 ).w;
	float a11 = s_base.SampleLevel( smp_base, h1, 0 ).w;
	return g0.y * ( g0.x * a00 + g1.x * a10 ) + g1.y * ( g0.x * a01 + g1.x * a11 );
}
#endif

float4 tbase( float2 tc )
{
	float4 r = s_base.Sample( smp_base, tc );
#if defined( DG_GBUFFER2 ) && defined( DG_AREF )
	if ( dg_alpha.x > 0.5 )
	{
		uint tw, th, tl;
		s_base.GetDimensions( 0, tw, th, tl );
		float2 ts = float2( tw, th );
		float2 d = max( abs( ddx( tc * ts ) ), abs( ddy( tc * ts ) ) );
		float m = saturate( 1.0 / max( max( d.x, d.y ), 1e-4 ) - 1.0 );	// 0 - тексель = пиксель, 1 - от 2 пикселей
		if ( m > 0.0 )
			r.w = lerp( r.w, dg_alpha_bspline( tc, ts ), m );
		r.w += def_aref - dg_alpha.y;	// свой порог при прежнем clip(a - def_aref)
		if ( dg_alpha.x > 1.5 )
			r.rgb = lerp( r.rgb, float3( 1.0, 0.0, 1.0 ), 0.6 * m );
	}
#endif
	return r;
}

#if defined(ALLOW_STEEPPARALLAX) && defined(USE_STEEPPARALLAX)

static const float fParallaxStartFade = 8.0f;
static const float fParallaxStopFade = 12.0f;

// net825 (dg_plan §3.20): POM. dg_pom: x - качество (0 - прежний крутой параллакс, 1..3 - POM), y - множитель
// глубины (r_pom_scale), z - дальность (м, r_pom_distance), w - не используется
uniform float4 dg_pom;
// net1013 (§3.20 шаг 6): параллакс по материалам - x множитель глубины, y множитель тени (класс текстуры или своя строка,
// configs\dg_pom_materials.ltx, r_pom_m_*), z номер класса; проход без своего - 1, 1
uniform float4 dg_pom_mat;

void UpdateTC_legacy( inout p_bumped I)
{
	if (I.position.z < fParallaxStopFade)
	{
		const float maxSamples = 25;
		const float minSamples = 5;
		const float fParallaxOffset = -0.013;

		float3	 eye = mul (float3x3(I.M1.x, I.M2.x, I.M3.x,
									 I.M1.y, I.M2.y, I.M3.y,
									 I.M1.z, I.M2.z, I.M3.z), -I.position.xyz);

		eye = normalize(eye);
		
		//	Calculate number of steps
		float nNumSteps = lerp( maxSamples, minSamples, eye.z );

		float	fStepSize			= 1.0 / nNumSteps;
		float2	vDelta				= eye.xy * fParallaxOffset*1.2;
		float2	vTexOffsetPerStep	= fStepSize * vDelta;

		//	Prepare start data for cycle
		float2	vTexCurrentOffset	= I.tcdh;
		float	fCurrHeight			= 0.0;
		float	fCurrentBound		= 1.0;

		for( int i=0; i<nNumSteps; ++i )
		{
			if (fCurrHeight < fCurrentBound)
			{	
				vTexCurrentOffset += vTexOffsetPerStep;		
				fCurrHeight = s_bumpX.SampleLevel( smp_base, vTexCurrentOffset.xy, 0 ).a; 
				fCurrentBound -= fStepSize;
			}
		}

/*
		[unroll(25)]	//	Doesn't work with [loop]
		for( ;fCurrHeight < fCurrentBound; fCurrentBound -= fStepSize )
		{
			vTexCurrentOffset += vTexOffsetPerStep;		
			fCurrHeight = s_bumpX.SampleLevel( smp_base, vTexCurrentOffset.xy, 0 ).a; 
		}
*/
		//	Reconstruct previouse step's data
		vTexCurrentOffset -= vTexOffsetPerStep;
		float fPrevHeight = s_bumpX.Sample( smp_base, float3(vTexCurrentOffset.xy,0) ).a;

		//	Smooth tc position between current and previouse step
		float	fDelta2 = ((fCurrentBound + fStepSize) - fPrevHeight);
		float	fDelta1 = (fCurrentBound - fCurrHeight);
		float	fParallaxAmount = (fCurrentBound * fDelta2 - (fCurrentBound + fStepSize) * fDelta1 ) / ( fDelta2 - fDelta1 );
		float	fParallaxFade 	= smoothstep(fParallaxStopFade, fParallaxStartFade, I.position.z);
		float2	vParallaxOffset = vDelta * ((1- fParallaxAmount )*fParallaxFade);
		float2	vTexCoord = I.tcdh + vParallaxOffset;
	
		//	Output the result
		I.tcdh.xy = vTexCoord;

#if defined(USE_TDETAIL) && defined(USE_STEEPPARALLAX)
		I.tcdbump = vTexCoord * DG_DT(dt_params);
#endif
	}

}


// net825: POM - высоты по SampleGrad (производные исходных координат: без ряби вдали), цикл с ранним выходом,
// шагов по углу и качеству, глубина x r_pom_scale, затухание по дальности и уровню мипа; вблизи (качество >= 2) -
// уточнение пересечения делением отрезка пополам (Relief)
void UpdateTC( inout p_bumped I)
{
	const float quality = dg_pom.x;
	if (quality < 0.5)
	{
		UpdateTC_legacy(I);
		return;
	}
	const float far_m = max(abs(dg_pom.z), 1.0);	// net1003: знак z - смещение глубины (r_pom_depth)
	const float depth = I.position.z;
	if (depth >= far_m)
		return;

	const float2 tc0 = I.tcdh.xy;
	const float2 dx = ddx(tc0);
	const float2 dy = ddy(tc0);

	// уровень мипа карты высот: дальше ~3 - рельеф меньше пикселя, не тратим шаги
	float tw, th;
	s_bumpX.GetDimensions(tw, th);
	const float2 px = max(abs(dx), abs(dy)) * float2(tw, th);
	const float lod = log2(max(max(px.x, px.y), 1e-4));
	const float fade = saturate((far_m - depth) / (0.33 * far_m)) * saturate(3.5 - lod);
	if (fade <= 0.0)
		return;

	float3 eye = mul(float3x3(I.M1.x, I.M2.x, I.M3.x,
							  I.M1.y, I.M2.y, I.M3.y,
							  I.M1.z, I.M2.z, I.M3.z), -I.position.xyz);
	eye = normalize(eye);

	// смещение: как у прежнего (0.013 x 1.2) при взгляде в лоб, к скользящему углу - больше, но ограничено
	const float scale = 0.0156 * max(dg_pom.y, 0.0) * max(dg_pom_mat.x, 0.0);	// net1013: x класс материала
	if (scale <= 0.0)
		return;
	const float2 vDelta = -eye.xy / max(eye.z * 0.65 + 0.35, 0.35) * scale * fade;

	const float maxS = quality >= 2.5 ? 64.0 : (quality >= 1.5 ? 40.0 : 24.0);
	const float minS = quality >= 2.5 ? 16.0 : (quality >= 1.5 ? 12.0 : 8.0);
	const float steps = clamp(round(lerp(maxS, minS, saturate(eye.z)) * lerp(0.5, 1.0, fade)), 4.0, 64.0);
	const float stepSize = 1.0 / steps;
	const float2 tcStep = vDelta * stepSize;

	float2 tc = tc0;
	float bound = 1.0;
	float h = s_bumpX.SampleGrad(smp_base, tc, dx, dy).a;
	float prevH = h;
	float2 prevTc = tc;
	[loop] for (int i = 0; i < 64; ++i)
	{
		if (h >= bound || i >= (int)steps)
			break;
		prevTc = tc;
		prevH = h;
		tc += tcStep;
		bound -= stepSize;
		h = s_bumpX.SampleGrad(smp_base, tc, dx, dy).a;
	}

	// пересечение между прошлым и текущим шагом (POM: линейно по разнице высоты и луча)
	const float prevBound = bound + stepSize;
	const float d1 = h - bound;			// >= 0 - под поверхностью
	const float d0 = prevH - prevBound;	// < 0 - над
	float t = saturate(d0 / min(d0 - d1, -1e-5));
	float2 hit = lerp(prevTc, tc, t);
	float hitBound = lerp(prevBound, bound, t);	// net1003: высота луча в точке попадания

	// Relief: вблизи - 4 деления пополам вокруг найденного
	if (quality >= 1.5 && lod < 1.5)
	{
		float2 a = prevTc, b = tc;
		float ba = prevBound, bb = bound;
		[unroll] for (int k = 0; k < 4; ++k)
		{
			const float2 m = 0.5 * (a + b);
			const float bm = 0.5 * (ba + bb);
			const float hm = s_bumpX.SampleGrad(smp_base, m, dx, dy).a;
			if (hm >= bm) { b = m; bb = bm; }
			else { a = m; ba = bm; }
		}
		hit = 0.5 * (a + b);
		hitBound = 0.5 * (ba + bb);
	}

	I.tcdh.xy = hit;

	// net1003: глубина попадания в метрах - UV -> мир по производным позиции и координат (плотность текселей
	// поверхности), путь вдоль луча - тем же ограничением угла, что и смещение (eye.z x 0,65 + 0,35)
	if (dg_pom.z > 0.0)
	{
		const float uv = sqrt(max(length(dx) * length(dy), 1e-12));
		const float wp = sqrt(max(length(ddx(I.position.xyz)) * length(ddy(I.position.xyz)), 1e-12));
		const float world_per_uv = wp / uv;
		const float d = saturate(1.0 - hitBound) * scale * fade * world_per_uv;
		dg_pom_depth = min(d / max(eye.z * 0.65 + 0.35, 0.35), 0.25);
	}
#if defined(USE_TDETAIL)
	I.tcdbump = hit * DG_DT(dt_params);
#endif

#ifdef DG_VELOCITY
	// net997 (шаг 2): самозатенение - из точки попадания луч к солнцу над картой высот (касательное пространство);
	// мягко: заслон тем сильнее, чем выше рельеф над лучом и чем ближе к точке (Tatarchuk). Доля солнца -> velocity.w
	// (G-буфер), её умножает проход солнца (accum_sun_near/far). dg_pom.w - сила (r_pom_shadow, 0 - выкл.)
	if (dg_pom.w * dg_pom_mat.y > 0.0)	// net1013: тень - и по классу материала
	{
		float3 Lt = mul(float3x3(I.M1.x, I.M2.x, I.M3.x,
								 I.M1.y, I.M2.y, I.M3.y,
								 I.M1.z, I.M2.z, I.M3.z), -mul(m_V, float4(L_sun_dir_w, 0.0))); // к солнцу, вид -> касательное
		Lt = normalize(Lt);
		if (Lt.z > 0.02)
		{
			const float hh = s_bumpX.SampleGrad(smp_base, hit, dx, dy).a;
			const float2 vL = Lt.xy / max(Lt.z * 0.65 + 0.35, 0.35) * scale * fade;
			const int sn = quality >= 2.5 ? 16 : (quality >= 1.5 ? 12 : 8);
			float occ = 0.0;
			[loop] for (int j = 1; j <= sn; ++j)
			{
				const float t = float(j) / float(sn);
				const float ray = hh + t * (1.0 - hh);
				const float hs = s_bumpX.SampleGrad(smp_base, hit + vL * (t * (1.0 - hh)), dx, dy).a;
				occ = max(occ, (hs - ray) * (1.0 - t) * 8.0);
			}
			const float lit = 1.0 - saturate(occ * dg_pom.w * dg_pom_mat.y) * fade;
			dg_pom_sun_w = 0.5 + 0.5 * lit;
		}
	}
#endif
}

#elif	defined(USE_PARALLAX) || defined(USE_STEEPPARALLAX)

void UpdateTC( inout p_bumped I)
{
	float3	 eye = mul (float3x3(I.M1.x, I.M2.x, I.M3.x,
								 I.M1.y, I.M2.y, I.M3.y,
								 I.M1.z, I.M2.z, I.M3.z), -I.position.xyz);
								 
	float	height	= s_bumpX.Sample( smp_base, I.tcdh).w;	//
			//height  /= 2;
			//height  *= 0.8;
			height	= height*(parallax.x) + (parallax.y);	//
	float2	new_tc  = I.tcdh + height * normalize(eye);	//

	//	Output the result
	I.tcdh	= new_tc;
}

#else	//	USE_PARALLAX

void UpdateTC( inout p_bumped I)
{
	;
}

#endif	//	USE_PARALLAX

surface_bumped sload_i( p_bumped I)
{
	surface_bumped	S;
   
	UpdateTC(I);	//	All kinds of parallax are applied here.

	float4 	Nu	= s_bump.Sample( smp_base, I.tcdh );		// IN:	normal.gloss
	float4 	NuE	= s_bumpX.Sample( smp_base, I.tcdh);	// IN:	normal_error.height

	S.base		= tbase(I.tcdh);				//	IN:  rgb.a
	S.normal	= Nu.wzy + (NuE.xyz - 1.0h);	//	(Nu.wzyx - .5h) + (E-.5)
	S.gloss		= Nu.x*Nu.x;					//	S.gloss = Nu.x*Nu.x;
	S.height	= NuE.z;
	//S.height	= 0;

#ifdef        USE_TDETAIL
#ifdef        USE_TDETAIL_BUMP
	float4 NDetail		= s_detailBump.Sample( smp_base, I.tcdbump);
	float4 NDetailX		= s_detailBumpX.Sample( smp_base, I.tcdbump);
	S.gloss				= S.gloss * NDetail.x * 2;
	//S.normal			+= NDetail.wzy-.5;
	S.normal			+= NDetail.wzy + NDetailX.xyz - 1.0h; //	(Nu.wzyx - .5h) + (E-.5)

	float4 detail		= s_detail.Sample( smp_base, I.tcdbump);
	S.base.rgb			= S.base.rgb * detail.rgb * 2;

//	S.base.rgb			= float3(1,0,0);
#else        //	USE_TDETAIL_BUMP
	float4 detail		= s_detail.Sample( smp_base, I.tcdbump);
	S.base.rgb			= S.base.rgb * detail.rgb * 2;
	S.gloss				= S.gloss * detail.w * 2;
#endif        //	USE_TDETAIL_BUMP
#endif

	return S;
}

surface_bumped sload_i( p_bumped I, float2 pixeloffset )
{
	surface_bumped	S;
   
   // apply offset
#ifdef	MSAA_ALPHATEST_DX10_1
   I.tcdh.xy += pixeloffset.x * ddx(I.tcdh.xy) + pixeloffset.y * ddy(I.tcdh.xy);
#endif

	UpdateTC(I);	//	All kinds of parallax are applied here.

	float4 	Nu	= s_bump.Sample( smp_base, I.tcdh );		// IN:	normal.gloss
	float4 	NuE	= s_bumpX.Sample( smp_base, I.tcdh);	// IN:	normal_error.height

	S.base		= tbase(I.tcdh);				//	IN:  rgb.a
	S.normal	= Nu.wzyx + (NuE.xyz - 1.0h);	//	(Nu.wzyx - .5h) + (E-.5)
	S.gloss		= Nu.x*Nu.x;					//	S.gloss = Nu.x*Nu.x;
	S.height	= NuE.z;
	//S.height	= 0;

#ifdef        USE_TDETAIL
#ifdef        USE_TDETAIL_BUMP
#ifdef MSAA_ALPHATEST_DX10_1
#if ( (!defined(ALLOW_STEEPPARALLAX) ) && defined(USE_STEEPPARALLAX) )
   I.tcdbump.xy += pixeloffset.x * ddx(I.tcdbump.xy) + pixeloffset.y * ddy(I.tcdbump.xy);
#endif
#endif

	float4 NDetail		= s_detailBump.Sample( smp_base, I.tcdbump);
	float4 NDetailX		= s_detailBumpX.Sample( smp_base, I.tcdbump);
	S.gloss				= S.gloss * NDetail.x * 2;
	//S.normal			+= NDetail.wzy-.5;
	S.normal			+= NDetail.wzy + NDetailX.xyz - 1.0h; //	(Nu.wzyx - .5h) + (E-.5)

	float4 detail		= s_detail.Sample( smp_base, I.tcdbump);
	S.base.rgb			= S.base.rgb * detail.rgb * 2;

//	S.base.rgb			= float3(1,0,0);
#else        //	USE_TDETAIL_BUMP
#ifdef MSAA_ALPHATEST_DX10_1
   I.tcdbump.xy += pixeloffset.x * ddx(I.tcdbump.xy) + pixeloffset.y * ddy(I.tcdbump.xy);
#endif
	float4 detail		= s_detail.Sample( smp_base, I.tcdbump);
	S.base.rgb			= S.base.rgb * detail.rgb * 2;
	S.gloss				= S.gloss * detail.w * 2;
#endif        //	USE_TDETAIL_BUMP
#endif

	return S;
}

surface_bumped sload ( p_bumped I)
{
      surface_bumped      S   = sload_i	(I);
		S.normal.z			*=	0.5;		//. make bump twice as contrast (fake, remove me if possible)

#ifdef	GBUFFER_OPTIMIZATION
	   S.height = 0;
#endif	//	GBUFFER_OPTIMIZATION
      return              S;
}

surface_bumped sload ( p_bumped I, float2 pixeloffset )
{
      surface_bumped      S   = sload_i	(I, pixeloffset );
		S.normal.z			*=	0.5;		//. make bump twice as contrast (fake, remove me if possible)
#ifdef	GBUFFER_OPTIMIZATION
	   S.height = 0;
#endif	//	GBUFFER_OPTIMIZATION
      return              S;
}

#endif
