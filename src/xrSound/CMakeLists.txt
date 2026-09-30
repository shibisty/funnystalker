add_library(xrSound)

target_sources_grouped(
    TARGET xrSound
    NAME "Core"
    FILES
    SoundRender_Core.cpp
    SoundRender_Core.h
    SoundRender_Core_Processor.cpp
    SoundRender_Core_SourceManager.cpp
    SoundRender_Core_StartStop.cpp
)

target_sources_grouped(
    TARGET xrSound
    NAME "Core\\OpenAL"
    FILES
    OpenALDeviceList.cpp
    OpenALDeviceList.h
    SoundRender_CoreA.cpp
    SoundRender_CoreA.h
    SoundRender_CoreNull.cpp
    SoundRender_CoreNull.h
    SoundRender_Params.h
)

# net201 (S4): бэкенд miniaudio - ядро, микшер, голос.
target_sources_grouped(
    TARGET xrSound
    NAME "Core\\miniaudio"
    FILES
    SoundRender_CoreM.cpp
    SoundRender_CoreM.h
    SoundRender_Mixer.cpp
    SoundRender_Mixer.h
    SoundRender_Pan.h
    SoundRender_Reverb.cpp
    SoundRender_Reverb.h
    SoundRender_Echo.cpp
    SoundRender_Echo.h
    SoundRender_Air.h
    SoundRender_Layout.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Target\\miniaudio"
    FILES
    SoundRender_TargetM.cpp
    SoundRender_TargetM.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Effects"
    FILES
    SoundRender_Effects.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Effects\\OpenAL"
    FILES
    SoundRender_EffectsA_EAX.cpp
    SoundRender_EffectsA_EAX.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Emitter"
    FILES
    SoundRender_Emitter.cpp
    SoundRender_Emitter.h
    SoundRender_Emitter_FSM.cpp
    SoundRender_Emitter_StartStop.cpp
)

target_sources_grouped(
    TARGET xrSound
    NAME "Environment"
    FILES
    SoundRender_Environment.cpp
    SoundRender_Environment.h
    SoundRender_Probe.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Scene"
    FILES
    SoundRender_Scene.cpp
    SoundRender_Scene.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Kernel"
    FILES
    guids.cpp
    Sound.cpp
    Sound.h
    SoundRender.h
    stdafx.cpp
    stdafx.h
)

set_source_files_properties(guids.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

target_sources_grouped(
    TARGET xrSound
    NAME "Source"
    FILES
    SoundRender_Formats.h
    SoundRender_Source.cpp
    SoundRender_Source.h
    SoundRender_Stream.cpp
    SoundRender_Stream.h
)

# net200: декодеры WAV / FLAC / MP3 - miniaudio (Externals/miniaudio, закреплённая
# версия). Сторонний код: единица без PCH и без предупреждений.
target_sources_grouped(
    TARGET xrSound
    NAME "Source\\miniaudio"
    FILES
    SoundRender_Miniaudio.cpp
    SoundRender_Miniaudio.h
    SoundRender_MiniaudioConfig.h
)

set_source_files_properties(SoundRender_Miniaudio.cpp PROPERTIES
    SKIP_PRECOMPILE_HEADERS ON
    INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/Externals"
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>"
)

# net201: микшер включает miniaudio.h (предупреждения заголовка глушит
# SoundRender_MiniaudioConfig.h), движок и PCH ему не нужны.
set_source_files_properties(SoundRender_Mixer.cpp PROPERTIES
    SKIP_PRECOMPILE_HEADERS ON
    INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/Externals"
)

# net204: реверб - без движка и без PCH.
set_source_files_properties(SoundRender_Reverb.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
set_source_files_properties(SoundRender_Echo.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON) # net210

# net201: устройство miniaudio - потоки и dlopen бэкендов (ALSA, PulseAudio...).
find_package(Threads REQUIRED)

target_sources_grouped(
    TARGET xrSound
    NAME "Target"
    FILES
    SoundRender_Target.cpp
    SoundRender_Target.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Target\\OpenAL"
    FILES
    SoundRender_TargetA.cpp
    SoundRender_TargetA.h
)

target_include_directories(xrSound
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/src/xrEngine"
)

target_link_libraries(xrSound
    PRIVATE
    xrCore
    xrMiscMath
    xrAPI
    xrCDB
    xrMaterialSystem
    OpenAL::OpenAL
    Ogg::Ogg
    Vorbis::Vorbis
    Vorbis::VorbisFile
    Threads::Threads
    ${CMAKE_DL_LIBS}
)

target_compile_definitions(xrSound
    PRIVATE
    XRSOUND_EXPORTS
)

set_target_properties(xrSound PROPERTIES
    PREFIX ""
)

target_precompile_headers(xrSound
    PRIVATE
    stdafx.h
)

if (BUILD_SHARED_LIBS)
    install(TARGETS xrSound LIBRARY
        DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    )
endif()
