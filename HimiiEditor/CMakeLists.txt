project(HimiiEditor)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "./src/*.cpp")

file(GLOB_RECURSE HEADERS "./src/*.h")

set(ALL_SOURCES
    ${SOURCES}
    ${HEADERS}
)

if (WIN32)
    set(APP_ICON_RESOURCE "AppIcon.rc")
endif()

add_executable(HimiiEditor ${ALL_SOURCES} ${APP_ICON_RESOURCE})

target_link_libraries(HimiiEditor PRIVATE Engine)

target_include_directories(HimiiEditor PRIVATE
    ${CMAKE_SOURCE_DIR}/Engine/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}" PROJECT_ROOT_PATH)
target_compile_definitions(HimiiEditor PRIVATE
    HIMII_BUILD_HOST_WINDOWS=$<BOOL:${WIN32}>
    HIMII_ROOT_DIR="${PROJECT_ROOT_PATH}")

if(MSVC)
    target_compile_options(HimiiEditor PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8> $<$<C_COMPILER_ID:MSVC>:/utf-8>)
    # Release 等配置使用 GUI 子系统，不弹出 Win32 控制台
    target_link_options(HimiiEditor PRIVATE
        "$<$<NOT:$<CONFIG:Debug>>:/SUBSYSTEM:WINDOWS>"
        "$<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>"
    )
endif()

himii_set_output_dirs(HimiiEditor)

# Windows Release 产物品牌名为 HimiiEngine.exe，与 HimiiEngine/ 数据目录可共存；
# Linux 可执行文件无扩展名，若同名则与 HimiiEngine/ 数据目录冲突，故保持 HimiiEditor。
if(WIN32)
    set_target_properties(HimiiEditor PROPERTIES
        OUTPUT_NAME_RELEASE "HimiiEngine"
        OUTPUT_NAME_RELWITHDEBINFO "HimiiEngine"
        OUTPUT_NAME_MINSIZEREL "HimiiEngine"
    )
endif()

add_dependencies(HimiiEditor PackEngineResources HimiiRuntime)

if(WIN32)
    # 同步任务依赖当前配置的 Runtime，避免两个配置同时改写公共资源包和脚本中间文件。
    get_target_property(editor_output HimiiEditor RUNTIME_OUTPUT_DIRECTORY)
    get_target_property(release_runtime_output HimiiRuntime RUNTIME_OUTPUT_DIRECTORY_RELEASE)
    get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(multi_config)
        set(editor_output "${editor_output}/$<CONFIG>")
    elseif(CMAKE_BUILD_TYPE STREQUAL "Debug")
        # 单配置生成器需要独立的 Release 构建目录。
        set(release_build "${CMAKE_CURRENT_BINARY_DIR}/HimiiRuntime/Release")
        add_custom_target(ConfigureReleaseRuntime
            COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_SOURCE_DIR}" -B "${release_build}"
                -G "${CMAKE_GENERATOR}" -DCMAKE_BUILD_TYPE=Release
                "-DHIMII_DOTNET_ROOT=${HIMII_DOTNET_ROOT}"
                "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
                "-DVCPKG_TARGET_TRIPLET=${VCPKG_TARGET_TRIPLET}"
                "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
                "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
            VERBATIM)
        add_dependencies(ConfigureReleaseRuntime HimiiRuntime)
        file(RELATIVE_PATH runtime_relative "${CMAKE_BINARY_DIR}" "${release_runtime_output}")
        set(release_runtime_output "${release_build}/${runtime_relative}")
    endif()
    if(multi_config)
        set(release_build "${CMAKE_BINARY_DIR}")
    endif()
    add_custom_target(PrepareWindowsExportTemplate
        COMMAND "${CMAKE_COMMAND}"
            "-DCONFIG=$<CONFIG>"
            "-DRELEASE_BUILD=${release_build}"
            "-DRELEASE_RUNTIME_DIR=${release_runtime_output}"
            "-DRUNTIME_TARGET_DIR=$<TARGET_FILE_DIR:HimiiRuntime>"
            "-DEDITOR_TARGET_DIR=${editor_output}"
            "-DENGINE_HPCK=${HIMII_RUNTIME_ENGINE_HPCK}"
            "-DDOTNET_ROOT=${HIMII_DOTNET_ROOT}"
            "-DSCRIPT_CORE_DIR=${CMAKE_SOURCE_DIR}/ScriptCore/bin/Release/net8.0"
            -P "${CMAKE_SOURCE_DIR}/cmake/SyncExportTemplates.cmake"
        COMMENT "Preparing Windows game export template"
        VERBATIM)
    add_dependencies(PrepareWindowsExportTemplate HimiiRuntime)
    if(TARGET ConfigureReleaseRuntime)
        add_dependencies(PrepareWindowsExportTemplate ConfigureReleaseRuntime)
    endif()
    add_dependencies(HimiiEditor PrepareWindowsExportTemplate)
endif()

add_custom_command(TARGET HimiiEditor POST_BUILD
    COMMAND ${CMAKE_COMMAND}
        -DTARGET_DIR=$<TARGET_FILE_DIR:HimiiEditor>
        -DHIMII_EDITOR_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -DENGINE_HPCK=${HIMII_EDITOR_ENGINE_HPCK}
        -DSCRIPT_CORE_DIR=${CMAKE_SOURCE_DIR}/ScriptCore/bin/$<IF:$<CONFIG:Debug>,Debug,Release>/net8.0
        -DCONFIG=$<CONFIG>
        -P ${CMAKE_SOURCE_DIR}/cmake/EditorPostBuild.cmake
    COMMENT "Post-Build: staging editor files"
)

install(TARGETS HimiiEditor RUNTIME DESTINATION . CONFIGURATIONS Release RelWithDebInfo MinSizeRel)
install(FILES "${HIMII_EDITOR_ENGINE_HPCK}" DESTINATION HimiiEngine CONFIGURATIONS Release RelWithDebInfo MinSizeRel RENAME engine.hpck)
install(FILES
    "${CMAKE_SOURCE_DIR}/ScriptCore/bin/Release/net8.0/ScriptCore.dll"
    "${CMAKE_SOURCE_DIR}/ScriptCore/bin/Release/net8.0/ScriptCore.runtimeconfig.json"
    DESTINATION HimiiEngine
    CONFIGURATIONS Release RelWithDebInfo MinSizeRel
)
install(FILES
    "${CMAKE_SOURCE_DIR}/HimiiEditor/resources/default/editor_layout.ini"
    DESTINATION .
    CONFIGURATIONS Release RelWithDebInfo MinSizeRel
    RENAME editor_layout.ini
)
