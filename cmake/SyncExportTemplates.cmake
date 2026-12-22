# Debug 编辑器也使用 Release Runtime。只构建 Runtime 及其依赖，避免递归构建编辑器。
if(CONFIG STREQUAL "Debug")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${RELEASE_BUILD}" --config Release --target HimiiRuntime
        RESULT_VARIABLE runtime_result
    )
    if(NOT runtime_result STREQUAL "0")
        message(FATAL_ERROR "Could not build the Windows Release Runtime: ${runtime_result}")
    endif()
    set(RUNTIME_TARGET_DIR "${RELEASE_RUNTIME_DIR}")
endif()

# 资源和托管程序集可以独立更新，即使原生程序没有重新链接也要同步。
set(EXPORT_TEMPLATE_DIRECTORY "${EDITOR_TARGET_DIR}/ExportTemplates/Windows")
set(TARGET_DIR "${EXPORT_TEMPLATE_DIRECTORY}")
set(CONFIG Release)
file(MAKE_DIRECTORY "${EXPORT_TEMPLATE_DIRECTORY}")
file(COPY_FILE "${RUNTIME_TARGET_DIR}/HimiiRuntime.exe"
               "${EXPORT_TEMPLATE_DIRECTORY}/HimiiRuntime.exe" ONLY_IF_DIFFERENT)
file(GLOB RUNTIME_DLL_FILES LIST_DIRECTORIES false "${RUNTIME_TARGET_DIR}/*.dll")
foreach(runtime_dll_file IN LISTS RUNTIME_DLL_FILES)
    get_filename_component(dll_file_name "${runtime_dll_file}" NAME)
    file(COPY_FILE "${runtime_dll_file}" "${EXPORT_TEMPLATE_DIRECTORY}/${dll_file_name}" ONLY_IF_DIFFERENT)
endforeach()
include("${CMAKE_CURRENT_LIST_DIR}/RuntimePostBuild.cmake")
