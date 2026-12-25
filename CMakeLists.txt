cmake_minimum_required(VERSION 3.20)

project(TinyRenderer
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(tinyrenderer_options INTERFACE)
target_compile_features(tinyrenderer_options INTERFACE cxx_std_20)

if(MSVC)
    target_compile_options(tinyrenderer_options INTERFACE /utf-8 /EHsc /W3)
else()
    target_compile_options(tinyrenderer_options INTERFACE -Wall -Wextra -Wpedantic)
endif()

set(TINYRENDERER_LIB_SOURCES
    Project1/asset_loader.cpp
    Project1/image_io.cpp
    Project1/model.cpp
    Project1/our_gl.cpp
    Project1/pass_matrices.cpp
    Project1/renderer.cpp
    Project1/scene.cpp
    Project1/shaders.cpp
    Project1/texture.cpp
    Project1/tgaimage.cpp
    Project1/wireframe.cpp
)

set(TINYRENDERER_HEADERS
    Project1/asset_loader.h
    Project1/clip_space.h
    Project1/geometry.h
    Project1/image_io.h
    Project1/model.h
    Project1/our_gl.h
    Project1/pass_matrices.h
    Project1/render_context.h
    Project1/render_options.h
    Project1/render_presets.h
    Project1/render_target.h
    Project1/renderer.h
    Project1/scene.h
    Project1/shaders.h
    Project1/texture.h
    Project1/tgaimage.h
)

add_library(tinyrenderer_lib
    ${TINYRENDERER_LIB_SOURCES}
    ${TINYRENDERER_HEADERS}
)

target_link_libraries(tinyrenderer_lib PUBLIC tinyrenderer_options)
target_include_directories(tinyrenderer_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Project1
)

set_target_properties(tinyrenderer_lib PROPERTIES
    CXX_EXTENSIONS OFF
)

add_executable(renderer
    Project1/main.cpp
)

target_link_libraries(renderer PRIVATE tinyrenderer_lib)
set_target_properties(renderer PROPERTIES
    OUTPUT_NAME renderer
    CXX_EXTENSIONS OFF
    VS_DEBUGGER_COMMAND_ARGUMENTS "obj/luotianyi/luotianyi.obj --mmd"
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)

# 轨道相机只依赖渲染器的数学类型，允许在无窗口的环境中测试交互计算。
include(CTest)
if(WIN32 OR BUILD_TESTING)
    add_library(viewer_camera STATIC viewer/OrbitCamera.cpp viewer/OrbitCamera.h viewer/CameraInput.h)
    target_include_directories(viewer_camera PUBLIC viewer Project1)
    target_link_libraries(viewer_camera PUBLIC tinyrenderer_options)
    set_target_properties(viewer_camera PROPERTIES CXX_EXTENSIONS OFF)
endif()

if(BUILD_TESTING)
    add_executable(orbit_camera_test tests/orbit_camera_test.cpp)
    target_link_libraries(orbit_camera_test PRIVATE viewer_camera tinyrenderer_lib)
    add_test(NAME viewer.orbit_camera COMMAND orbit_camera_test)

    add_executable(camera_input_test tests/camera_input_test.cpp)
    target_link_libraries(camera_input_test PRIVATE viewer_camera)
    add_test(NAME viewer.camera_input COMMAND camera_input_test)

    add_executable(camera_render_test tests/camera_render_test.cpp)
    target_link_libraries(camera_render_test PRIVATE viewer_camera tinyrenderer_lib)
    add_test(NAME viewer.camera_render COMMAND camera_render_test
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

    add_executable(preview_request_test tests/preview_request_test.cpp viewer/PreviewRequest.h)
    target_include_directories(preview_request_test PRIVATE viewer)
    target_link_libraries(preview_request_test PRIVATE tinyrenderer_lib)
    add_test(NAME viewer.preview_request COMMAND preview_request_test)

    add_executable(render_debug_test tests/render_debug_test.cpp viewer/RenderDebug.h)
    target_include_directories(render_debug_test PRIVATE viewer)
    target_link_libraries(render_debug_test PRIVATE tinyrenderer_lib)
    add_test(NAME viewer.render_debug COMMAND render_debug_test
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

    add_executable(render_context_test tests/render_context_test.cpp)
    target_link_libraries(render_context_test PRIVATE tinyrenderer_lib)
    add_test(NAME renderer.context COMMAND render_context_test
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

    add_executable(renderer_test tests/renderer_test.cpp)
    target_link_libraries(renderer_test PRIVATE tinyrenderer_lib)
    add_test(NAME renderer.api COMMAND renderer_test
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

    add_executable(pass_matrices_test tests/pass_matrices_test.cpp)
    target_link_libraries(pass_matrices_test PRIVATE tinyrenderer_lib)
    add_test(NAME renderer.pass_matrices COMMAND pass_matrices_test)

    # 直接提交裁剪坐标，分别定位视锥、共享边和插值错误，不依赖外部素材或窗口。
    add_executable(rasterization_test tests/rasterization_test.cpp)
    target_link_libraries(rasterization_test PRIVATE tinyrenderer_lib)
    add_test(NAME renderer.frustum COMMAND rasterization_test frustum)
    add_test(NAME renderer.coverage COMMAND rasterization_test coverage)
    add_test(NAME renderer.interpolation COMMAND rasterization_test interpolation)

    add_executable(asset_loader_test tests/asset_loader_test.cpp)
    target_link_libraries(asset_loader_test PRIVATE tinyrenderer_lib)
    add_test(NAME renderer.asset_loader COMMAND asset_loader_test
             WORKING_DIRECTORY "$<TARGET_FILE_DIR:asset_loader_test>")

    # 自制素材写在构建目录。真实素材测试只读仓库内的默认模型。
    add_executable(asset_usage_test tests/asset_usage_test.cpp)
    target_link_libraries(asset_usage_test PRIVATE tinyrenderer_lib)
    add_test(NAME renderer.asset_usage COMMAND asset_usage_test
             WORKING_DIRECTORY "$<TARGET_FILE_DIR:asset_usage_test>")
    add_test(NAME renderer.asset_sample COMMAND asset_usage_test sample
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

    add_executable(tga_loader_test tests/tga_loader_test.cpp)
    target_link_libraries(tga_loader_test PRIVATE tinyrenderer_lib)
    add_test(NAME renderer.tga_loader COMMAND tga_loader_test
             WORKING_DIRECTORY "$<TARGET_FILE_DIR:tga_loader_test>")

    # 只有隔离性测试需要启动工作线程。渲染库自身不保留线程或全局工作区。
    find_package(Threads REQUIRED)
    add_executable(render_sessions_test tests/render_sessions_test.cpp)
    target_link_libraries(render_sessions_test PRIVATE tinyrenderer_lib Threads::Threads)
    add_test(NAME renderer.sessions COMMAND render_sessions_test
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

    add_executable(tangent_frame_test tests/tangent_frame_test.cpp)
    target_link_libraries(tangent_frame_test PRIVATE tinyrenderer_lib)
    add_test(NAME renderer.tangent_frame COMMAND tangent_frame_test)

    # 混合材质的 OBJ 和 TGA 由测试生成，放在构建目录，避免写进项目素材目录。
    add_executable(phong_normal_test tests/phong_normal_test.cpp)
    target_link_libraries(phong_normal_test PRIVATE tinyrenderer_lib)
    add_test(NAME renderer.phong_normals COMMAND phong_normal_test
             WORKING_DIRECTORY "$<TARGET_FILE_DIR:phong_normal_test>")
endif()

# 单独构建性能对照程序。计时受运行环境影响，不把耗时阈值作为 CTest 通过条件。
add_executable(render_benchmark EXCLUDE_FROM_ALL benchmarks/render_benchmark.cpp)
target_link_libraries(render_benchmark PRIVATE tinyrenderer_lib)

# 只测 OBJ 导入，分别统计首次加载、保留模型后复用贴图和强制棋盘格三组。
add_executable(asset_benchmark EXCLUDE_FROM_ALL benchmarks/asset_benchmark.cpp)
target_link_libraries(asset_benchmark PRIVATE tinyrenderer_lib)

# 用同一条相机路径比较不同构建的 Phong 帧。基准数据和参考像素都无需随源码分发。
add_executable(shader_benchmark EXCLUDE_FROM_ALL benchmarks/shader_benchmark.cpp)
target_link_libraries(shader_benchmark PRIVATE tinyrenderer_lib)

# Win32 只负责窗口、输入与像素显示，离线渲染器和核心库不依赖 GDI。
if(WIN32)
    add_library(viewer_overlay STATIC viewer/PreviewOverlay.cpp viewer/PreviewOverlay.h)
    target_link_libraries(viewer_overlay PUBLIC tinyrenderer_lib viewer_camera user32 gdi32)
    target_compile_definitions(viewer_overlay PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    set_target_properties(viewer_overlay PROPERTIES CXX_EXTENSIONS OFF)

    add_executable(viewer
        viewer/viewer_main.cpp
        viewer/PreviewFrame.h
        viewer/PreviewRequest.h
        viewer/PreviewWindow.cpp
        viewer/PreviewWindow.h
        viewer/RenderDebug.h
    )
    target_link_libraries(viewer PRIVATE viewer_overlay)
    set_target_properties(viewer PROPERTIES
        CXX_EXTENSIONS OFF
        VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )

    if(BUILD_TESTING)
        add_executable(viewer_frame_test tests/viewer_frame_test.cpp)
        target_include_directories(viewer_frame_test PRIVATE viewer)
        target_link_libraries(viewer_frame_test PRIVATE tinyrenderer_lib gdi32)
        target_compile_definitions(viewer_frame_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        add_test(NAME viewer.frame COMMAND viewer_frame_test)

        add_executable(viewer_overlay_test tests/viewer_overlay_test.cpp)
        target_link_libraries(viewer_overlay_test PRIVATE viewer_overlay)
        add_test(NAME viewer.overlay COMMAND viewer_overlay_test
                 WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
endif()

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/Project1 PREFIX Project1 FILES
    ${TINYRENDERER_LIB_SOURCES}
    ${TINYRENDERER_HEADERS}
    Project1/main.cpp
)
