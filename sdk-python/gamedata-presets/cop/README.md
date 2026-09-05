# Зов Припяти

Копировать содержимое `fixes/` в корень установки игры с заменой.

## `gamedata/shaders/r3/depth_downs.ps`

```hlsl
#ifdef MSAA_OPTIMIZATION
float4 main ( _input I, uint iSample : SV_SAMPLEINDEX ) : SV_Target0
#else
float4 main ( _input I ) : SV_Target0
#endif
```

Под MSAA `common_policies.h` переопределяет `ISAMPLE` в голое имя `iSample`, и
шейдер обязан объявить его сам. Из 398 шейдеров папки восемнадцать объявляют
`uint iSample : SV_SAMPLEINDEX`, а `depth_downs.ps` использует `ISAMPLE` и не
объявляет — единственный такой файл в наборе. В `rawdata` он лежит в том же
виде, то есть это дефект самих шейдеров игры, а не нашей сборки.

Результат без правки: `undeclared identifier 'iSample'`, подмена на
`stub_default.ps` и смерть процесса на следующем кадре. Правка сделана по
идиоме соседнего `accum_base.ps` из того же набора.

Второй симптом того же `r3_msaa 8x` — 16–20 fps и фризы: восемь сэмплов на
каждый пиксель G-буфера. В нашем `defaults/_appdata_/user.ltx` он выключен
(`r3_msaa st_opt_off`), и это стоит сохранить при переносе настроек.
