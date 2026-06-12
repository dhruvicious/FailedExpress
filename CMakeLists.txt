cmake_minimum_required(VERSION 3.14)

# Silence the timestamp extraction warnings
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

project(ExpressCpp VERSION 1.0 LANGUAGES CXX C)

# 1. Force C++17 (required for std::filesystem)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Enable AddressSanitizer
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=address -g -fno-inline -O0")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fsanitize=address -g -fno-inline -O0")
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=address")
set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -fsanitize=address")

# 2. Generate compile_commands.json for Zed/clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 3. Automatically fetch third-party dependencies
include(FetchContent)

# Fetch nlohmann/json and make its targets available
FetchContent_Declare(
    json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)
FetchContent_MakeAvailable(json)

# Fetch Inja, but ONLY download it (do not run its CMakeLists.txt to avoid conflicts)
FetchContent_Declare(
    inja
    URL https://github.com/pantor/inja/archive/refs/tags/v3.4.0.tar.gz
)
FetchContent_Populate(inja)

# 4. Define your source files
set(SOURCES
    lib/view.cpp
    lib/utils.cpp
    lib/utils/sha1.cpp
    lib/utils/mime.cpp
    lib/request.cpp
    lib/response.cpp
    lib/application.cpp
    lib/express.cpp
    lib/layer.cpp
    lib/route.cpp
    lib/router.cpp
)

# 5. Create the library (framework)
add_library(express_cpp STATIC ${SOURCES})

if (APPLE)
    set(OPENSSL_ROOT_DIR /opt/homebrew/opt/openssl@3 /usr/local/opt/openssl@3)
endif()
find_package(OpenSSL REQUIRED)

# Fetch uSockets
FetchContent_Declare(
    uSockets
    GIT_REPOSITORY https://github.com/uNetworking/uSockets.git
    GIT_TAG v0.8.8
    GIT_SUBMODULES ""
)
FetchContent_Populate(uSockets)

set(USOCKETS_SOURCES
    ${usockets_SOURCE_DIR}/src/bsd.c
    ${usockets_SOURCE_DIR}/src/context.c
    ${usockets_SOURCE_DIR}/src/loop.c
    ${usockets_SOURCE_DIR}/src/quic.c
    ${usockets_SOURCE_DIR}/src/socket.c
    ${usockets_SOURCE_DIR}/src/udp.c
    ${usockets_SOURCE_DIR}/src/crypto/openssl.c
    ${usockets_SOURCE_DIR}/src/crypto/sni_tree.cpp
    ${usockets_SOURCE_DIR}/src/eventing/epoll_kqueue.c
    ${usockets_SOURCE_DIR}/src/eventing/gcd.c
    ${usockets_SOURCE_DIR}/src/eventing/libuv.c
)
add_library(uSockets STATIC ${USOCKETS_SOURCES})
target_compile_definitions(uSockets PUBLIC LIBUS_USE_OPENSSL)
target_include_directories(uSockets PUBLIC ${usockets_SOURCE_DIR}/src ${OPENSSL_INCLUDE_DIR})

# Fetch uWebSockets (header only)
FetchContent_Declare(
    uWebSockets
    GIT_REPOSITORY https://github.com/uNetworking/uWebSockets.git
    GIT_TAG v20.46.0
    GIT_SUBMODULES ""
)
FetchContent_Populate(uWebSockets)

# Find ZLIB (required by uSockets/uWebSockets)
find_package(ZLIB REQUIRED)

# 6. Tell the compiler where to find your header files
target_include_directories(express_cpp PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${inja_SOURCE_DIR}/include
)
target_include_directories(express_cpp PRIVATE
    ${uwebsockets_SOURCE_DIR}/src
    ${usockets_SOURCE_DIR}/src
)

# 7. Link the targets
target_link_libraries(express_cpp PUBLIC nlohmann_json::nlohmann_json uSockets ZLIB::ZLIB OpenSSL::SSL OpenSSL::Crypto)

# 8. Example Application
add_executable(express_example example.cpp)
target_link_libraries(express_example PRIVATE express_cpp)
