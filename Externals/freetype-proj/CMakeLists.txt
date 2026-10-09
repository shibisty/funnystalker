# net747 (U1, doc/ui_plan.md): FreeType 2.14.3 (FTL) - растеризация шрифтов RmlUi, статически.
# Список - как в freetype.vcxproj (BASE_SRCS CMake FreeType, переносимые ftsystem/ftdebug).
set(FT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../freetype")

add_library(xrFreeType STATIC
    "${FT_ROOT}/src/autofit/autofit.c"
    "${FT_ROOT}/src/base/ftbase.c"
    "${FT_ROOT}/src/base/ftbbox.c"
    "${FT_ROOT}/src/base/ftbdf.c"
    "${FT_ROOT}/src/base/ftbitmap.c"
    "${FT_ROOT}/src/base/ftcid.c"
    "${FT_ROOT}/src/base/ftfstype.c"
    "${FT_ROOT}/src/base/ftgasp.c"
    "${FT_ROOT}/src/base/ftglyph.c"
    "${FT_ROOT}/src/base/ftgxval.c"
    "${FT_ROOT}/src/base/ftinit.c"
    "${FT_ROOT}/src/base/ftmm.c"
    "${FT_ROOT}/src/base/ftotval.c"
    "${FT_ROOT}/src/base/ftpatent.c"
    "${FT_ROOT}/src/base/ftpfr.c"
    "${FT_ROOT}/src/base/ftstroke.c"
    "${FT_ROOT}/src/base/ftsynth.c"
    "${FT_ROOT}/src/base/fttype1.c"
    "${FT_ROOT}/src/base/ftwinfnt.c"
    "${FT_ROOT}/src/bdf/bdf.c"
    "${FT_ROOT}/src/bzip2/ftbzip2.c"
    "${FT_ROOT}/src/cache/ftcache.c"
    "${FT_ROOT}/src/cff/cff.c"
    "${FT_ROOT}/src/cid/type1cid.c"
    "${FT_ROOT}/src/gzip/ftgzip.c"
    "${FT_ROOT}/src/lzw/ftlzw.c"
    "${FT_ROOT}/src/pcf/pcf.c"
    "${FT_ROOT}/src/pfr/pfr.c"
    "${FT_ROOT}/src/psaux/psaux.c"
    "${FT_ROOT}/src/pshinter/pshinter.c"
    "${FT_ROOT}/src/psnames/psnames.c"
    "${FT_ROOT}/src/raster/raster.c"
    "${FT_ROOT}/src/sdf/sdf.c"
    "${FT_ROOT}/src/sfnt/sfnt.c"
    "${FT_ROOT}/src/smooth/smooth.c"
    "${FT_ROOT}/src/svg/svg.c"
    "${FT_ROOT}/src/truetype/truetype.c"
    "${FT_ROOT}/src/type1/type1.c"
    "${FT_ROOT}/src/type42/type42.c"
    "${FT_ROOT}/src/winfonts/winfnt.c"
    "${FT_ROOT}/src/base/ftsystem.c"
    "${FT_ROOT}/src/base/ftdebug.c"
)

target_include_directories(xrFreeType
    PUBLIC
    "${FT_ROOT}/include"
)

target_compile_definitions(xrFreeType
    PRIVATE
    FT2_BUILD_LIBRARY
)

set_target_properties(xrFreeType PROPERTIES
    POSITION_INDEPENDENT_CODE ON # в составе xrUI.so
)
