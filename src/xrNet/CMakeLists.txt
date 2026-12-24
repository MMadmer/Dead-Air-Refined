# The one network module: HTTP requests over the system's transport, addresses, hashes, signatures and JSON.
#
# It depends on the standard library and the system alone: the game, the content system, the build's tools and the standalone
# updater, which tools/package/build_updater.ps1 compiles from these sources, all ask through it.
add_library(xrNet STATIC)

target_sources(xrNet PRIVATE
    Client.cpp
    Client.h
    Crypto.h
    Encoding.cpp
    Encoding.h
    Hash.cpp
    Hash.h
    Json.cpp
    Json.h
    Transport.h
    Url.cpp
    Url.h
)

target_include_directories(xrNet PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

if (WIN32)
    target_sources(xrNet PRIVATE CryptoCng.cpp WinHttpTransport.cpp)
    target_link_libraries(xrNet PRIVATE bcrypt winhttp)
else()
    find_package(CURL 7.85 REQUIRED)
    find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
    target_sources(xrNet PRIVATE CryptoOpenSsl.cpp CurlTransport.cpp)
    target_link_libraries(xrNet PRIVATE CURL::libcurl OpenSSL::Crypto)
endif()

set_target_properties(xrNet PROPERTIES
    FOLDER "xrNet"
)
