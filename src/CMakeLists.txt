if (WIN32)
    # What <windows.h> is to be, whoever asks for it: Windows 10, and nothing that is seldom used.
    add_compile_definitions(_WIN32_WINNT=0x0A00 NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# The modules that know no system but through xrCore/Platform are built on Linux too, with their tests.
set(_modules xrAssets xrCDB xrCore xrMaterialSystem)
foreach (_module IN LISTS _modules ITEMS xrContentSync xrNet xrVoxel)
    add_subdirectory(${_module})
endforeach()

if (WIN32)
    set(_windows xrAICore xrEngine xrGame xrNav xrParticles xrPhysics xrScriptEngine xrServices xrSound xrUICore)
    foreach (_module IN LISTS _windows ITEMS utils Layers xr_3da)
        add_subdirectory(${_module})
    endforeach()
    list(APPEND _modules ${_windows} xrRender)
endif()

add_subdirectory(tests)

include(XRay.Batches)
foreach (_module IN LISTS _modules)
    xray_batches(${_module})
endforeach()

if (MSVC)
    # Of every target of this folder, once all are there.
    include(XRay.Warnings)
endif()
