include_guard()

if (WIN32)
    if (NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "Dead Air: Refined supports only 64-bit Windows builds.")
    endif()

    set(XRAY_SDK_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/sdk/include")
    set(XRAY_SDK_LIBRARY_DIR "${CMAKE_SOURCE_DIR}/sdk/libraries/x64")
    set(XRAY_SDK_BINARY_DIR "${CMAKE_SOURCE_DIR}/sdk/binaries/x64")

    function(xray_add_imported_static_library target release_library debug_library)
        add_library(${target} STATIC IMPORTED GLOBAL)
        set_target_properties(${target} PROPERTIES
            IMPORTED_CONFIGURATIONS "Debug;Mixed;Release;ReleaseMasterGold"
            IMPORTED_LOCATION_DEBUG "${XRAY_SDK_LIBRARY_DIR}/${debug_library}"
            IMPORTED_LOCATION_MIXED "${XRAY_SDK_LIBRARY_DIR}/${release_library}"
            IMPORTED_LOCATION_RELEASE "${XRAY_SDK_LIBRARY_DIR}/${release_library}"
            IMPORTED_LOCATION_RELEASEMASTERGOLD "${XRAY_SDK_LIBRARY_DIR}/${release_library}"
            INTERFACE_INCLUDE_DIRECTORIES "${XRAY_SDK_INCLUDE_DIR}"
        )
    endfunction()

    function(xray_add_imported_shared_library target import_library runtime_library)
        add_library(${target} SHARED IMPORTED GLOBAL)
        set_target_properties(${target} PROPERTIES
            IMPORTED_IMPLIB "${XRAY_SDK_LIBRARY_DIR}/${import_library}"
            IMPORTED_LOCATION "${XRAY_SDK_BINARY_DIR}/${runtime_library}"
            INTERFACE_INCLUDE_DIRECTORIES "${XRAY_SDK_INCLUDE_DIR}"
        )
    endfunction()

    xray_add_imported_shared_library(OpenAL::OpenAL OpenAL32.lib OpenAL32.dll)
    xray_add_imported_shared_library(OpenSSL::Crypto libcrypto.lib libcrypto-4-x64.dll)
    xray_add_imported_shared_library(Discord::GameSDK discord_game_sdk.dll.lib discord_game_sdk.dll)
    xray_add_imported_shared_library(NVIDIA::Ansel AnselSDK64.lib AnselSDK64.dll)
    xray_add_imported_static_library(JPEG::JPEG jpeg-static.lib jpeg-static-debug.lib)
    xray_add_imported_static_library(LZO::LZO lzo.lib lzo.lib)
    xray_add_imported_static_library(Ogg::Ogg libogg_static.lib libogg_static.lib)
    xray_add_imported_static_library(Theora::Theora libtheora_static.lib libtheora_static.lib)
    xray_add_imported_static_library(Vorbis::Vorbis libvorbis_static.lib libvorbis_static.lib)
    xray_add_imported_static_library(Vorbis::VorbisFile libvorbisfile.lib libvorbisfile.lib)
    xray_add_imported_static_library(NVIDIA::NvAPI nvapi64.lib nvapi64.lib)


    # NVIDIA Streamline 2.14.16: DLSS, DLSS Frame Generation, Reflex (Externals/streamline/README.md).
    # NVIDIA::StreamlineHeaders suits a module that loads sl.interposer.dll itself and resolves the
    # entry points with GetProcAddress. NVIDIA::Streamline adds the import library as a delay-load:
    # the module loads without the DLL, and the first sl* call binds to the copy the module has
    # already verified and loaded by its absolute path.
    set(XRAY_STREAMLINE_DIR "${CMAKE_SOURCE_DIR}/Externals/streamline")
    add_library(NVIDIA::StreamlineHeaders INTERFACE IMPORTED GLOBAL)
    set_target_properties(NVIDIA::StreamlineHeaders PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${XRAY_STREAMLINE_DIR}/include"
        # sl_security.h checks the NVIDIA signature through WinVerifyTrust.
        INTERFACE_LINK_LIBRARIES "wintrust;crypt32"
    )
    add_library(NVIDIA::Streamline INTERFACE IMPORTED GLOBAL)
    set_target_properties(NVIDIA::Streamline PROPERTIES
        INTERFACE_LINK_LIBRARIES "NVIDIA::StreamlineHeaders;${XRAY_STREAMLINE_DIR}/lib/x64/sl.interposer.lib;delayimp"
        INTERFACE_LINK_OPTIONS "/DELAYLOAD:sl.interposer.dll"
    )
    set(XRAY_STREAMLINE_RUNTIME_FILES
        "${XRAY_STREAMLINE_DIR}/bin/x64/sl.interposer.dll"
        "${XRAY_STREAMLINE_DIR}/bin/x64/sl.common.dll"
        "${XRAY_STREAMLINE_DIR}/bin/x64/sl.pcl.dll"
        "${XRAY_STREAMLINE_DIR}/bin/x64/sl.reflex.dll"
        "${XRAY_STREAMLINE_DIR}/bin/x64/sl.dlss.dll"
        "${XRAY_STREAMLINE_DIR}/bin/x64/sl.dlss_g.dll"
        "${XRAY_STREAMLINE_DIR}/bin/x64/nvngx_dlss.dll"
        "${XRAY_STREAMLINE_DIR}/bin/x64/nvngx_dlssg.dll"
    )

    # Universal MFG Unlocker 1.7.3 (Externals/mfg-unlocker/README.md): DLSS frame generation on the GeForce RTX 20 and
    # 30. The Vulkan renderer loads it by its absolute path, before Streamline, on those cards alone.
    set(XRAY_MFG_UNLOCKER_DIR "${CMAKE_SOURCE_DIR}/Externals/mfg-unlocker")
    set(XRAY_MFG_UNLOCKER_RUNTIME_FILES "${XRAY_MFG_UNLOCKER_DIR}/bin/MFGUnlocker.dll")

    # AMD FSR SDK 2.4.0 (ffx-api): FSR upscaling and frame generation (Externals/fidelityfx-sdk/README.md).
    # AMD::FidelityFXAPI is headers only: the module loads amd_fidelityfx_loader_vk.dll by its absolute path
    # and takes the entry points through ffxLoadFunctions() (ffx_api_loader.h, which needs _WINDOWS, part of
    # the default MSVC flags); the loader finds the providers beside it.
    set(XRAY_FIDELITYFX_SDK_DIR "${CMAKE_SOURCE_DIR}/Externals/fidelityfx-sdk")
    add_library(AMD::FidelityFXAPI INTERFACE IMPORTED GLOBAL)
    set_target_properties(AMD::FidelityFXAPI PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES
            "${XRAY_FIDELITYFX_SDK_DIR}/include/api/include;${XRAY_FIDELITYFX_SDK_DIR}/include/upscalers/include;${XRAY_FIDELITYFX_SDK_DIR}/include/framegeneration/include"
    )
    set(XRAY_FIDELITYFX_RUNTIME_FILES
        "${XRAY_FIDELITYFX_SDK_DIR}/bin/amd_fidelityfx_loader_vk.dll"
        "${XRAY_FIDELITYFX_SDK_DIR}/bin/amd_fidelityfx_upscaler_vk.dll"
        "${XRAY_FIDELITYFX_SDK_DIR}/bin/amd_fidelityfx_framegeneration_vk.dll"
    )

    # Intel XeSS SDK 3.0.2: XeSS Super Resolution (Externals/xess/README.md). Headers only: the renderer loads
    # libxess.dll by the absolute path and takes the entry points by name (da_xess.cpp).
    set(XRAY_XESS_DIR "${CMAKE_SOURCE_DIR}/Externals/xess")
    add_library(Intel::XeSS INTERFACE IMPORTED GLOBAL)
    set_target_properties(Intel::XeSS PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${XRAY_XESS_DIR}/include")
    set(XRAY_XESS_RUNTIME_FILES "${XRAY_XESS_DIR}/bin/libxess.dll")

    # Microsoft DirectX Shader Compiler 1.10.2611 (Externals/dxc/README.md): the renderer loads
    # dxcompiler.dll from the executable's directory by its full path and compiles the HLSL shaders
    # to SPIR-V. Headers come from the Windows SDK.
    set(XRAY_DXC_DIR "${CMAKE_SOURCE_DIR}/Externals/dxc")
    set(XRAY_DXC_RUNTIME_FILES "${XRAY_DXC_DIR}/bin/x64/dxcompiler.dll")

    # The terms of the vendored libraries, in one file that ships beside them.
    set(XRAY_THIRD_PARTY_LICENSES "${CMAKE_BINARY_DIR}/ThirdPartyLicenses.txt")
    set(_licenses "Third-party libraries shipped with Dead Air: Refined, under the terms of their authors.\n")
    foreach(_license
        "Universal MFG Unlocker 1.7.3 (MFGUnlocker.dll), https://github.com/dashdogy/MFG-Unlocker|mfg-unlocker/license.txt"
        "Universal MFG Unlocker: notices|mfg-unlocker/NOTICE.md"
        "Universal MFG Unlocker: program data of Intel XeSS Frame Generation|mfg-unlocker/licenses/xess-frame-generation-programs.txt"
        "Universal MFG Unlocker: Dear ImGui|mfg-unlocker/licenses/dear-imgui.txt"
        "Universal MFG Unlocker: MinHook|mfg-unlocker/licenses/minhook.txt"
        "Universal MFG Unlocker: Ultimate ASI Loader|mfg-unlocker/licenses/ultimate-asi-loader.txt"
        "Intel XeSS SDK (libxess.dll)|xess/LICENSE.txt"
        "NVIDIA Streamline (sl.*.dll)|streamline/license.txt"
        "NVIDIA Streamline: third parties|streamline/3rd-party-licenses.md"
        "NVIDIA DLSS (nvngx_dlss.dll, nvngx_dlssg.dll)|streamline/bin/x64/nvngx_dlss.license.txt"
        "NVIDIA Reflex|streamline/bin/x64/reflex.license.txt"
        "AMD FidelityFX SDK (amd_fidelityfx_*.dll)|fidelityfx-sdk/license.md"
        "AMD FidelityFX SDK: third parties|fidelityfx-sdk/3rdpartynotice.md"
        "Microsoft DirectX Shader Compiler (dxcompiler.dll)|dxc/LICENSE-MS.txt"
        "DirectX Shader Compiler: LLVM|dxc/LICENSE-LLVM.txt"
        "DirectX Shader Compiler: MIT|dxc/LICENCE-MIT.txt"
    )
        string(REPLACE "|" ";" _license "${_license}")
        list(GET _license 0 _title)
        list(GET _license 1 _path)
        file(READ "${CMAKE_SOURCE_DIR}/Externals/${_path}" _text)
        string(REPEAT "=" 100 _rule)
        string(APPEND _licenses "\n${_rule}\n${_title}\n${_rule}\n\n${_text}\n")
    endforeach()
    file(GENERATE OUTPUT "${XRAY_THIRD_PARTY_LICENSES}" CONTENT "${_licenses}")

    function(xray_stage_windows_runtime target)
        set(_runtime_files
            "$<TARGET_FILE:Discord::GameSDK>"
            "$<TARGET_FILE:NVIDIA::Ansel>"
            "$<TARGET_FILE:OpenAL::OpenAL>"
            "$<TARGET_FILE:OpenSSL::Crypto>"
            "$<TARGET_FILE:SDL2>"
            "${XRAY_SDK_BINARY_DIR}/soft_oal.dll"
            ${XRAY_STREAMLINE_RUNTIME_FILES}
            ${XRAY_MFG_UNLOCKER_RUNTIME_FILES}
            ${XRAY_FIDELITYFX_RUNTIME_FILES}
            ${XRAY_XESS_RUNTIME_FILES}
            ${XRAY_DXC_RUNTIME_FILES}
            "${XRAY_THIRD_PARTY_LICENSES}"
        )

        get_filename_component(_vc_root "${CMAKE_CXX_COMPILER}" DIRECTORY)
        foreach(_parent RANGE 1 6)
            get_filename_component(_vc_root "${_vc_root}" DIRECTORY)
        endforeach()

        file(GLOB _vc_runtime_directories LIST_DIRECTORIES TRUE
            "$ENV{VCToolsRedistDir}/x64/Microsoft.VC*.CRT"
            "${_vc_root}/Redist/MSVC/*/x64/Microsoft.VC*.CRT"
        )
        file(GLOB _openmp_runtime_directories LIST_DIRECTORIES TRUE
            "$ENV{VCToolsRedistDir}/x64/Microsoft.VC*.OpenMP"
            "${_vc_root}/Redist/MSVC/*/x64/Microsoft.VC*.OpenMP"
        )
        file(GLOB _cxxamp_runtime_directories LIST_DIRECTORIES TRUE
            "$ENV{VCToolsRedistDir}/x64/Microsoft.VC*.CXXAMP"
            "${_vc_root}/Redist/MSVC/*/x64/Microsoft.VC*.CXXAMP"
        )
        list(SORT _vc_runtime_directories COMPARE NATURAL ORDER DESCENDING)
        list(SORT _openmp_runtime_directories COMPARE NATURAL ORDER DESCENDING)
        list(SORT _cxxamp_runtime_directories COMPARE NATURAL ORDER DESCENDING)
        if (NOT _vc_runtime_directories OR NOT _openmp_runtime_directories OR NOT _cxxamp_runtime_directories)
            message(FATAL_ERROR "The Visual C++ x64 redistributable files could not be located.")
        endif()

        list(GET _vc_runtime_directories 0 _vc_runtime_directory)
        list(GET _openmp_runtime_directories 0 _openmp_runtime_directory)
        list(GET _cxxamp_runtime_directories 0 _cxxamp_runtime_directory)
        file(GLOB _vc_runtime_files "${_vc_runtime_directory}/*.dll")
        list(APPEND _runtime_files
            ${_vc_runtime_files}
            "${_openmp_runtime_directory}/vcomp140.dll"
            "${_cxxamp_runtime_directory}/vcamp140.dll"
        )

        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${_runtime_files}
                "$<TARGET_FILE_DIR:${target}>"
            COMMAND_EXPAND_LISTS
            VERBATIM
        )
    endfunction()

    set(JPEG_FOUND TRUE)
    set(MEMORY_ALLOCATOR "mimalloc" CACHE STRING "Use specific memory allocator (mimalloc/standard)")
else()
    find_package(OpenAL REQUIRED)
    find_package(JPEG)
    find_package(Ogg REQUIRED)
    find_package(Vorbis REQUIRED)
    find_package(Theora REQUIRED)
    find_package(LZO REQUIRED)
    find_package(mimalloc NAMES mimalloc2 mimalloc2.0 mimalloc)

    if (mimalloc_FOUND)
        set(MEMORY_ALLOCATOR "mimalloc" CACHE STRING "Use specific memory allocator (mimalloc/standard)")
    else()
        set(MEMORY_ALLOCATOR "standard" CACHE STRING "Use specific memory allocator (mimalloc/standard)")
    endif()
endif()

set_property(CACHE MEMORY_ALLOCATOR PROPERTY STRINGS "mimalloc" "standard")
