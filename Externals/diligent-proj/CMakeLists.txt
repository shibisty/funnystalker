# net419 (B4, DG фаза 2.0): DiligentCore v2.5.6 (Apache-2.0) - только бэкенд D3D11, статически, цель xrDiligent.
# Список исходников - как в diligent.vcxproj. Только Windows (D3D11).
set(DILIGENT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../DiligentCore")
set(DILIGENT_SOURCES
    "${DILIGENT_ROOT}/Primitives/src/DebugOutput.cpp"
    "${DILIGENT_ROOT}/Primitives/src/test.cpp"
    "${DILIGENT_ROOT}/Platforms/Basic/src/BasicFileSystem.cpp"
    "${DILIGENT_ROOT}/Platforms/Basic/src/BasicPlatformDebug.cpp"
    "${DILIGENT_ROOT}/Platforms/Basic/src/BasicPlatformMisc.cpp"
    "${DILIGENT_ROOT}/Platforms/Basic/src/StandardFile.cpp"
    "${DILIGENT_ROOT}/Platforms/Win32/src/Win32Debug.cpp"
    "${DILIGENT_ROOT}/Platforms/Win32/src/Win32FileSystem.cpp"
    "${DILIGENT_ROOT}/Platforms/Win32/src/Win32PlatformMisc.cpp"
    "${DILIGENT_ROOT}/Common/src/Array2DTools.cpp"
    "${DILIGENT_ROOT}/Common/src/BasicFileStream.cpp"
    "${DILIGENT_ROOT}/Common/src/DataBlobImpl.cpp"
    "${DILIGENT_ROOT}/Common/src/DefaultRawMemoryAllocator.cpp"
    "${DILIGENT_ROOT}/Common/src/FixedBlockMemoryAllocator.cpp"
    "${DILIGENT_ROOT}/Common/src/MemoryFileStream.cpp"
    "${DILIGENT_ROOT}/Common/src/Serializer.cpp"
    "${DILIGENT_ROOT}/Common/src/SpinLock.cpp"
    "${DILIGENT_ROOT}/Common/src/ThreadPool.cpp"
    "${DILIGENT_ROOT}/Common/src/Timer.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsAccessories/src/ColorConversion.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsAccessories/src/DynamicAtlasManager.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsAccessories/src/SRBMemoryAllocator.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsAccessories/src/GraphicsAccessories.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/APIInfo.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/BottomLevelASBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/BufferBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/DearchiverBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/DefaultShaderSourceStreamFactory.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/DeviceContextBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/DeviceMemoryBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/DeviceObjectArchive.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/EngineMemory.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/EngineFactoryBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/FramebufferBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/GraphicsTypesX.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/PipelineResourceSignatureBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/PipelineStateBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/PipelineStateCacheBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/PSOSerializer.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/RenderDeviceBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/ResourceMappingBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/RenderPassBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/ShaderBindingTableBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/SamplerBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/ShaderBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/TextureBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/src/TopLevelASBase.cpp"
    "${DILIGENT_ROOT}/Graphics/ShaderTools/src/ShaderToolsCommon.cpp"
    "${DILIGENT_ROOT}/Graphics/ShaderTools/src/GLSLParsingTools.cpp"
    "${DILIGENT_ROOT}/Graphics/ShaderTools/src/HLSLParsingTools.cpp"
    "${DILIGENT_ROOT}/Graphics/ShaderTools/src/HLSLTokenizer.cpp"
    "${DILIGENT_ROOT}/Graphics/ShaderTools/src/HLSLUtils.cpp"
    "${DILIGENT_ROOT}/Graphics/ShaderTools/src/DXBCUtils.cpp"
    "${DILIGENT_ROOT}/Graphics/ShaderTools/src/DXCompiler.cpp"
    "${DILIGENT_ROOT}/Graphics/ShaderTools/src/DXCompilerLibrary.cpp"
    "${DILIGENT_ROOT}/Graphics/ShaderTools/src/DXCompilerLibraryWin32.cpp"
    "${DILIGENT_ROOT}/ThirdParty/GPUOpenShaderUtils/DXBCChecksum.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3DBase/src/D3DCommonTypeConversions.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3DBase/src/D3DShaderResourceValidation.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3DBase/src/DXGITypeConversions.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3DBase/src/ShaderD3DBase.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3DBase/src/ShaderResources.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/BufferD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/BufferViewD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/CommandListD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/D3D11TypeConversions.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/DeviceContextD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/DeviceMemoryD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/DeviceObjectArchiveD3D11.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/DearchiverD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/EngineFactoryD3D11.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/FenceD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/FramebufferD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/GUIDDef.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/PipelineResourceSignatureD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/PipelineStateD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/QueryD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/RenderDeviceD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/RenderPassD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/SamplerD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/ShaderD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/ShaderResourceBindingD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/ShaderResourceCacheD3D11.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/ShaderResourcesD3D11.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/ShaderVariableManagerD3D11.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/SwapChainD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/Texture1D_D3D11.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/Texture2D_D3D11.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/Texture3D_D3D11.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/TextureBaseD3D11.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/src/TextureViewD3D11Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsTools/src/DurationQueryHelper.cpp" # net584: время GPU по проходам DG
    # net852 (A3.5.4.4c): бэкенд D3D12
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineNextGenBase/src/dummy.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/BottomLevelASD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/BufferD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/BufferViewD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/CommandContext.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/CommandListManager.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/CommandQueueD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/D3D12DynamicHeap.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/D3D12TypeConversions.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/D3D12Utils.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/DescriptorHeap.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/DeviceContextD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/DeviceMemoryD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/DeviceObjectArchiveD3D12.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/EngineFactoryD3D12.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/FenceD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/FramebufferD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/GenerateMips.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/PipelineResourceSignatureD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/PipelineStateCacheD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/PipelineStateD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/QueryD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/QueryManagerD3D12.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/RenderDeviceD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/RenderPassD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/RootParamsManager.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/RootSignature.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/SamplerD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/DearchiverD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/ShaderBindingTableD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/ShaderD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/ShaderResourceBindingD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/ShaderResourceCacheD3D12.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/ShaderResourcesD3D12.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/ShaderVariableManagerD3D12.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/SwapChainD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/TextureD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/TextureViewD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/TopLevelASD3D12Impl.cpp"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/src/D3D12Loader.cpp"
)
add_library(xrDiligent STATIC ${DILIGENT_SOURCES})
target_include_directories(xrDiligent
    PUBLIC
    "${DILIGENT_ROOT}/Primitives/interface"
    "${DILIGENT_ROOT}/Platforms/interface"
    "${DILIGENT_ROOT}/Platforms/Basic/interface"
    "${DILIGENT_ROOT}/Platforms/Win32/interface"
    "${DILIGENT_ROOT}/Common/interface"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/interface"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngine/include"
    "${DILIGENT_ROOT}/Graphics/GraphicsTools/interface"
    "${DILIGENT_ROOT}/Graphics/GraphicsAccessories/interface"
    "${DILIGENT_ROOT}/Graphics/ShaderTools/include"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3DBase/interface"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3DBase/include"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/interface"
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/interface" # net852
    "${DILIGENT_ROOT}/Graphics/GraphicsEngineNextGenBase/include"
    "${DILIGENT_ROOT}/ThirdParty/DirectXShaderCompiler"
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/generated"
)
target_compile_definitions(xrDiligent
    PUBLIC
    PLATFORM_WIN32=1 D3D11_SUPPORTED=1 D3D12_SUPPORTED=1 GL_SUPPORTED=0 GLES_SUPPORTED=0
    VULKAN_SUPPORTED=0 METAL_SUPPORTED=0 WEBGPU_SUPPORTED=0
    PRIVATE
    NOMINMAX
)
# net419 (правка сборки): свой pch.h у Common и GraphicsEngineD3D11 - include только их исходникам
foreach(src ${DILIGENT_SOURCES})
    if(src MATCHES "/Common/src/")
        set_property(SOURCE ${src} APPEND PROPERTY INCLUDE_DIRECTORIES "${DILIGENT_ROOT}/Common/include")
    elseif(src MATCHES "/GraphicsEngineD3D11/src/")
        set_property(SOURCE ${src} APPEND PROPERTY INCLUDE_DIRECTORIES "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D11/include")
    elseif(src MATCHES "/GraphicsEngineD3D12/src/") # net852
        set_property(SOURCE ${src} APPEND PROPERTY INCLUDE_DIRECTORIES
            "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/include" "${CMAKE_CURRENT_BINARY_DIR}/CompiledShaders")
        set_property(SOURCE ${src} APPEND PROPERTY COMPILE_DEFINITIONS USE_D3D12_LOADER=1 D3D12_H_HAS_MESH_SHADER=1)
    endif()
endforeach()
# net852: шейдеры GenerateMips бэкенда D3D12 - fxc, как у DiligentCore
set(DG_D3D12_SHADER_DIR "${DILIGENT_ROOT}/Graphics/GraphicsEngineD3D12/shaders/GenerateMips")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/CompiledShaders/GenerateMips")
set(DG_D3D12_COMPILED)
foreach(name GenerateMipsGammaCS GenerateMipsGammaOddCS GenerateMipsGammaOddXCS GenerateMipsGammaOddYCS
        GenerateMipsLinearCS GenerateMipsLinearOddCS GenerateMipsLinearOddXCS GenerateMipsLinearOddYCS)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/CompiledShaders/GenerateMips/${name}.h")
    add_custom_command(OUTPUT "${out}"
        COMMAND fxc /T cs_5_0 /E main /Vn g_p${name} /Fh "${out}" "${DG_D3D12_SHADER_DIR}/${name}.hlsl"
        WORKING_DIRECTORY "${DG_D3D12_SHADER_DIR}"
        MAIN_DEPENDENCY "${DG_D3D12_SHADER_DIR}/${name}.hlsl"
        DEPENDS "${DG_D3D12_SHADER_DIR}/GenerateMipsCS.hlsli"
        VERBATIM)
    list(APPEND DG_D3D12_COMPILED "${out}")
endforeach()
target_sources(xrDiligent PRIVATE ${DG_D3D12_COMPILED})
set_target_properties(xrDiligent PROPERTIES CXX_STANDARD 17)
target_link_libraries(xrDiligent PUBLIC dxgi d3d11 d3dcompiler Shlwapi)
