include_guard()

# LZO 2.10 of the system. What a package for development would add is a link and the headers, and the headers are in sdk.
find_library(XRAY_LZO_LIBRARY NAMES lzo2 liblzo2.so.2 REQUIRED)
add_library(LZO::LZO SHARED IMPORTED GLOBAL)
set_target_properties(LZO::LZO PROPERTIES
    IMPORTED_LOCATION "${XRAY_LZO_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${XRAY_SDK_INCLUDE_DIR}"
)

# SHA-256 and the signatures of the catalog, which on Windows are the system's.
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
