# The UI test copy of BManager (PM_uitest): the app's own sources, Dear ImGui compiled here from source with its test-engine
# hooks on, and the script driver (UiTest.cpp). A separate project: the app's own build is not touched.
#   cmake -S tests/ui -B <dir> -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
#         -DVCPKG_TARGET_TRIPLET=x64-windows-static -DIMGUI_SRC=<the Dear ImGui source tree of the version vcpkg installed>
#   cmake --build <dir> --config Release
# IMGUI_SRC must be the same version as the installed headers (vcpkg keeps it in buildtrees/imgui/src/<version>.clean).
cmake_minimum_required(VERSION 3.15)
project(bm_uitest C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8 /bigobj)
endif()
get_filename_component(BM "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
if(NOT IMGUI_SRC)
    message(FATAL_ERROR "Set -DIMGUI_SRC=<Dear ImGui source tree> (the same version as the installed imgui)")
endif()
find_package(glfw3 CONFIG REQUIRED)
find_package(OpenGL REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(PM_uitest WIN32
    ${BM}/src/main.cpp ${BM}/src/SqliteConn.cpp ${BM}/src/HttpConn.cpp ${BM}/src/ServerLink.cpp ${BM}/src/Seed.cpp ${BM}/src/ui/App.cpp
    ${BM}/src/ui/AppCore.cpp
    ${BM}/src/ui/ListView.cpp
    ${BM}/src/ui/ListSheet.cpp
    ${BM}/src/ui/Validate.cpp
    ${BM}/src/ui/TextMarks.cpp
    ${BM}/src/ui/Nav.cpp
    ${BM}/src/ui/Pickers.cpp
    ${BM}/src/ui/screens/Buildings.cpp
    ${BM}/src/ui/screens/Charges.cpp
    ${BM}/src/ui/screens/Clients.cpp
    ${BM}/src/ui/screens/Contracts.cpp
    ${BM}/src/ui/screens/Dashboard.cpp
    ${BM}/src/ui/screens/History.cpp
    ${BM}/src/ui/screens/Home.cpp
    ${BM}/src/ui/screens/Joint.cpp
    ${BM}/src/ui/screens/Ledger.cpp
    ${BM}/src/ui/screens/Management.cpp
    ${BM}/src/ui/screens/ManagementBills.cpp
    ${BM}/src/ui/screens/Notes.cpp
    ${BM}/src/ui/screens/Offers.cpp
    ${BM}/src/ui/screens/Partners.cpp
    ${BM}/src/ui/screens/QuickCharge.cpp
    ${BM}/src/ui/screens/Scoring.cpp
    ${BM}/src/ui/screens/Search.cpp
    ${BM}/src/ui/screens/Services.cpp
    ${BM}/src/ui/screens/Settings.cpp
    ${BM}/src/ui/screens/Storage.cpp
    ${BM}/src/ui/screens/Story.cpp
    ${BM}/src/ui/DatePicker.cpp
    ${BM}/src/ui/MediaViewer.cpp ${BM}/src/ui/StbImage.cpp ${BM}/third_party/sqlite3/sqlite3.c ${BM}/tests/ui/UiTest.cpp
    ${IMGUI_SRC}/imgui.cpp ${IMGUI_SRC}/imgui_draw.cpp ${IMGUI_SRC}/imgui_tables.cpp ${IMGUI_SRC}/imgui_widgets.cpp ${IMGUI_SRC}/imgui_demo.cpp
    ${IMGUI_SRC}/backends/imgui_impl_glfw.cpp ${IMGUI_SRC}/backends/imgui_impl_opengl3.cpp)
target_include_directories(PM_uitest PRIVATE ${IMGUI_SRC} ${IMGUI_SRC}/backends ${BM}/src ${BM}/src/models ${BM}/src/ui
    ${BM}/third_party/sqlite3 ${BM}/third_party/stb ${BM}/tests/ui)
option(BM_RECEIPTS "Receipts in the UI (the scripts test them: ON)" ON)
target_compile_definitions(PM_uitest PRIVATE IMGUI_ENABLE_TEST_ENGINE BM_UI_TEST BM_RECEIPTS=$<IF:$<BOOL:${BM_RECEIPTS}>,1,0>)
if(WIN32)
    target_compile_definitions(PM_uitest PRIVATE _UNICODE UNICODE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    set_target_properties(PM_uitest PROPERTIES LINK_FLAGS "/SUBSYSTEM:WINDOWS")
endif()
target_link_libraries(PM_uitest PRIVATE glfw OpenGL::GL nlohmann_json::nlohmann_json)
if(WIN32)
    target_link_libraries(PM_uitest PRIVATE winhttp)
endif()
