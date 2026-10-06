add_subdirectory(xrAPI)

if (WIN32)
    add_subdirectory(xrRenderPC_R4)
    add_subdirectory(xrRenderPC_DG) # net418 (B4): DG
endif()

add_subdirectory(xrRenderPC_GL)
add_subdirectory(xrRenderNull) # net359 (B2.5): null-рендер для сервера
