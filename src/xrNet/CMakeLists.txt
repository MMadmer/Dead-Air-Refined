# The one network module: HTTP requests over the system's transport, addresses, hashes, signatures and JSON.
#
# It depends on the standard library and the system alone: the game, the content system, the build's tools and the updater,
# which runs without the game's files, all ask through it.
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
    Text.h
    Transport.h
    Url.cpp
    Url.h
    Platform/Files.h
)

target_include_directories(xrNet PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

if (WIN32)
    target_sources(xrNet PRIVATE
        Platform/Windows/CryptoCng.cpp
        Platform/Windows/Files.cpp
        Platform/Windows/WinHttpTransport.cpp
    )
    target_link_libraries(xrNet PRIVATE bcrypt winhttp)
else()
    find_package(CURL 7.85 REQUIRED)
    find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
    target_sources(xrNet PRIVATE
        Platform/Linux/CryptoOpenSsl.cpp
        Platform/Linux/CurlTransport.cpp
        Platform/Linux/Files.cpp
    )
    target_link_libraries(xrNet PRIVATE CURL::libcurl OpenSSL::Crypto)
endif()

set_target_properties(xrNet PROPERTIES
    FOLDER "xrNet"
)
