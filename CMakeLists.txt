cmake_minimum_required(VERSION 3.16)
project(axiom VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(OpenSSL REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)
find_package(CURL REQUIRED)

# Embed the SQL schema into the binary.
set(SCHEMA_FILE ${CMAKE_SOURCE_DIR}/server/sql/schema.sql)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SCHEMA_FILE})
file(READ ${SCHEMA_FILE} SCHEMA_SQL)
configure_file(server/src/schema_sql.hpp.in ${CMAKE_BINARY_DIR}/generated/schema_sql.hpp @ONLY)

add_executable(axiom-server
  server/src/main.cpp
  server/src/app.cpp
  server/src/api.cpp
  server/src/admin.cpp
  server/src/account.cpp
  server/src/media.cpp
  server/src/social.cpp
  server/src/create.cpp
  server/src/messages.cpp
  server/src/mail.cpp
  server/src/security.cpp
  server/src/insights.cpp
  server/src/posts.cpp
  server/src/extra.cpp
  server/src/crypto.cpp
  server/src/db.cpp
)
target_include_directories(axiom-server PRIVATE
  server/src
  ${CMAKE_BINARY_DIR}/generated
)
target_include_directories(axiom-server SYSTEM PRIVATE third_party)
target_compile_definitions(axiom-server PRIVATE CPPHTTPLIB_THREAD_POOL_COUNT=16)
target_link_libraries(axiom-server PRIVATE OpenSSL::Crypto SQLite::SQLite3 Threads::Threads CURL::libcurl)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(axiom-server PRIVATE -Wall -Wextra -Wpedantic
    -fstack-protector-strong -D_FORTIFY_SOURCE=2)
  if(NOT APPLE)
    target_link_options(axiom-server PRIVATE -Wl,-z,relro,-z,now -pie)
  endif()
endif()

install(TARGETS axiom-server RUNTIME DESTINATION bin)
