if (WIN32)
    # What <windows.h> is to be, whoever asks for it: Windows 10, and nothing that is seldom used.
    add_compile_definitions(_WIN32_WINNT=0x0A00 NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

include(XRay.Kernels)
set(_modules xrAICore xrAssets xrCDB xrCore xrCrowd xrDevices xrEffects xrEngine xrInterface xrLife xrLocalization
    xrMaterialSystem xrNav xrPhoto xrPhysics xrScriptEngine xrServices xrSound xrUICore xrXms)
foreach (_folder IN LISTS _modules ITEMS xrGame xrContentSync xrNet xrVoxel utils Layers xr_3da tests)
    add_subdirectory(${_folder})
endforeach()
list(APPEND _modules xrRenderBackend xrRenderScene xrRender)
foreach (_part IN ITEMS Base Alife Object Level Item Player Creature Place Interface Script Run)
    list(APPEND _modules xrGame${_part})
endforeach()

include(XRay.Batches)
foreach (_module IN LISTS _modules)
    xray_batches(${_module})
endforeach()

if (MSVC)
    # Of every target of this folder, once all are there.
    include(XRay.Warnings)
endif()
