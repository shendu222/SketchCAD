cmake_minimum_required(VERSION 3.16)
project(SketchCADBackend LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
enable_testing()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network)

set(SKETCHCAD_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(SKETCHCAD_SERVER_SRC "${SKETCHCAD_ROOT}/src/server")
set(SKETCHCAD_COLLAB_SRC "${SKETCHCAD_ROOT}/src/collab")
set(SKETCHCAD_BACKEND_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")

# 复用主工程的核心静态库：只构建 sketchcad_core 及其依赖，不引入桌面 UI。
set(SKETCHCAD_CORE_ONLY ON CACHE BOOL "Build only sketchcad_core for backend reuse" FORCE)
add_subdirectory("${SKETCHCAD_ROOT}" "${CMAKE_BINARY_DIR}/sketchcad_core_build")

set(SKETCHCAD_BACKEND_DEFINITIONS
    SKETCHCAD_BACKEND_VERSION="1.0.0"
    SKETCHCAD_BACKEND_CATALOG_PATH="${SKETCHCAD_ROOT}/config/command_catalog.json"
    SKETCHCAD_BACKEND_STDPART_PATH="${SKETCHCAD_ROOT}/data/stdpart/stdpart_catalog.json"
    SKETCHCAD_BACKEND_USERS_PATH="${CMAKE_CURRENT_SOURCE_DIR}/config/test_users.json"
)

add_library(sketchcad_backend_core STATIC
    "${SKETCHCAD_SERVER_SRC}/InMemoryCollabRepository.cpp"
    "${SKETCHCAD_SERVER_SRC}/CollabServerService.cpp"
    "${SKETCHCAD_BACKEND_SRC}/CoreEngineAdapter.cpp"
    "${SKETCHCAD_BACKEND_SRC}/CommandGateway.cpp"
    "${SKETCHCAD_BACKEND_SRC}/StdPartTemplateService.cpp"
    "${SKETCHCAD_BACKEND_SRC}/AiOrchestrationService.cpp"
    "${SKETCHCAD_BACKEND_SRC}/AuthService.cpp"
    "${SKETCHCAD_BACKEND_SRC}/MySQLClient.cpp"
    "${SKETCHCAD_BACKEND_SRC}/CollabEventBus.cpp"
    # Q_OBJECT 头文件必须列入目标源，AUTOMOC 才会生成并编译其 moc 输出
    "${SKETCHCAD_BACKEND_SRC}/CollabEventBus.h"
    "${SKETCHCAD_BACKEND_SRC}/MySQLCollabRepository.cpp"
    "${SKETCHCAD_BACKEND_SRC}/BackendServices.cpp"
)
target_include_directories(sketchcad_backend_core PUBLIC
    "${SKETCHCAD_SERVER_SRC}"
    "${SKETCHCAD_COLLAB_SRC}"
    "${SKETCHCAD_BACKEND_SRC}"
)
target_compile_definitions(sketchcad_backend_core PUBLIC ${SKETCHCAD_BACKEND_DEFINITIONS})
target_link_libraries(sketchcad_backend_core PUBLIC Qt6::Core sketchcad_core)

add_executable(sketchcad_backend
    "${SKETCHCAD_BACKEND_SRC}/HttpServer.cpp"
    "${SKETCHCAD_BACKEND_SRC}/HttpServer.h"
    "${SKETCHCAD_BACKEND_SRC}/main.cpp"
)
target_link_libraries(sketchcad_backend PRIVATE sketchcad_backend_core Qt6::Network Qt6::Gui)

add_executable(backend_contract_test tests/backend_contract_test.cpp)
target_link_libraries(backend_contract_test PRIVATE sketchcad_backend_core Qt6::Core Qt6::Gui)
add_test(NAME backend_contract COMMAND backend_contract_test)


