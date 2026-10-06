// net541: физическая атмосфера (dg_passes.cpp, sky) - общее для неба (sky2.ps) и сборки 1 (туман к цвету неба).
// Таблица вида неба: u - азимут от солнца / pi, v - широта (c = 2v - 1, широта = sign(c) c² pi/2);
// rgb - свет неба на единицу освещённости солнца
#ifndef DG_SKY_H
#define DG_SKY_H

Texture2D	s_dg_sky;
Texture2D	s_dg_sky_tone;	// net542: по высоте (пояса как у вида): строка 0 - отношение «куб погоды / атмосфера»,
							// net543: строка 1 - средняя атмосфера пояса
uniform float4	dg_sky;		// xyz - на солнце (мир), w - доля атмосферы (0 - только кубы/туман погоды)
uniform float4	dg_sky_p;	// x - яркость, y - таблица этого кадра есть, z - среднее цвета неба погоды x 0,66,
							// w - тон ЗП (доля отношения по кубам, dg_sky_tone)

bool dg_sky_on() { return dg_sky.w > 0.001 && dg_sky_p.y > 0.5; }

float3 dg_atmosphere( float3 d )
{
	d = normalize( d );
	// net540: ниже горизонта - цвет горизонта (у атмосферы там «земля» без света - чёрная полоса за краем уровня)
	const float lat = asin( clamp( max( d.y, 0.0 ), -1.0, 1.0 ) );
	const float2 sh = dg_sky.xz, vh = d.xz;
	const float ls = length( sh ), lv = length( vh );
	const float ca = ( ls > 1e-4 && lv > 1e-4 ) ? dot( sh / ls, vh / lv ) : 1.0;
	const float az = acos( clamp( ca, -1.0, 1.0 ) );
	const float c = sign( lat ) * sqrt( abs( lat ) / 1.5707963 );
	const float3 atm = s_dg_sky.SampleLevel( smp_rtlinear, float2( az / 3.14159265, c * 0.5 + 0.5 ), 0 ).rgb;
	// net542: тон ЗП - средний цвет пояса как у кубов погоды, свечение у солнца и переход по азимуту - атмосферы
	const float3 r = s_dg_sky_tone.SampleLevel( smp_rtlinear, float2( c, 0.25 ), 0 ).rgb;
	const float3 avg = s_dg_sky_tone.SampleLevel( smp_rtlinear, float2( c, 0.75 ), 0 ).rgb;
	// net543: темнее кубов - атмосфера x отношение; светлее - + разница средних (ореол у солнца не раздувается)
	const float3 toned = atm * min( r, 1.0 ) + avg * max( r - 1.0, 0.0 );
	return lerp( atm, toned, saturate( dg_sky_p.w ) );
}

#endif // DG_SKY_H
