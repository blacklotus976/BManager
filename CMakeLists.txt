cmake_minimum_required(VERSION 3.15)
project(PropertyManager VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/utf-8 /bigobj)   # App.cpp holds more sections than a default object file allows
    # ---- Fully static MSVC runtime (/MT, not /MD) ----
    # This is the actual fix for "runs on any Windows PC with zero prerequisites":
    # dynamic linking (/MD, the default) means every exe needs MSVCP140.dll /
    # VCRUNTIME140.dll present on the target machine -- absent on a clean PC
    # that never had Visual Studio or the VC++ Redistributable installed, which
    # is exactly what broke for the client. Bundling those DLLs app-local (the
    # previous fix) works, but static linking removes the dependency entirely:
    # the runtime is compiled directly into the exe, nothing to ship or find.
    # Every vcpkg package used below (imgui/glfw3/nlohmann_json) is pulled from
    # the x64-windows-static triplet specifically so their .lib files match this
    # linkage -- mixing /MT app code against /MD-built static libs fails to link
    # (CRT mismatch), which is why this couldn't just be flipped without also
    # installing the static-triplet packages first.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---- Dear ImGui + GLFW + OpenGL3 + nlohmann_json, all from the x64-windows-static
#      triplet of the shared LEPP vcpkg tree (installed alongside the pre-existing
#      dynamic-triplet copies -- see the note above on why the triplet matters). ----
if(NOT DEFINED VCPKG_TARGET_TRIPLET)
    set(VCPKG_TARGET_TRIPLET "x64-windows-static")
endif()
if(WIN32)
    find_package(imgui CONFIG REQUIRED)
    find_package(glfw3 CONFIG REQUIRED)
    find_package(nlohmann_json CONFIG REQUIRED)
else()
    # Linux/macOS: system GLFW (libglfw3-dev) + Dear ImGui built from a source
    # checkout pointed to by IMGUI_DIR (see build_linux.sh).
    find_package(glfw3 REQUIRED)
    find_package(nlohmann_json CONFIG REQUIRED)      # HttpConn (the .NET server connection): apt install nlohmann-json3-dev
    if(NOT IMGUI_DIR)
        message(FATAL_ERROR "Set -DIMGUI_DIR=<path to a Dear ImGui checkout>")
    endif()
    add_library(imgui_src STATIC
        ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp ${IMGUI_DIR}/imgui_demo.cpp
        ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
    target_include_directories(imgui_src PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
    target_link_libraries(imgui_src PUBLIC glfw)
    add_library(imgui::imgui ALIAS imgui_src)
endif()
find_package(OpenGL REQUIRED)

# ---- Vendored sqlite3 amalgamation (no vcpkg) ----
add_library(sqlite3_vendored STATIC third_party/sqlite3/sqlite3.c)
target_include_directories(sqlite3_vendored PUBLIC third_party/sqlite3)
if(WIN32)
    target_compile_definitions(sqlite3_vendored PRIVATE SQLITE_API=)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src/models)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src/ui)

set(SOURCES
    src/main.cpp
    src/SqliteConn.cpp
    src/HttpConn.cpp
    src/ServerLink.cpp
    src/Seed.cpp
    src/ui/App.cpp
    src/ui/AppCore.cpp
    src/ui/ListView.cpp
    src/ui/ListSheet.cpp
    src/ui/Validate.cpp
    src/ui/TextMarks.cpp
    src/ui/Nav.cpp
    src/ui/Pickers.cpp
    src/ui/screens/Backup.cpp
    src/ui/screens/Buildings.cpp
    src/ui/screens/Charges.cpp
    src/ui/screens/Clients.cpp
    src/ui/screens/Contracts.cpp
    src/ui/screens/Dashboard.cpp
    src/ui/screens/History.cpp
    src/ui/screens/Home.cpp
    src/ui/screens/Joint.cpp
    src/ui/screens/Ledger.cpp
    src/ui/screens/Management.cpp
    src/ui/screens/ManagementBills.cpp
    src/ui/screens/Notes.cpp
    src/ui/screens/Offers.cpp
    src/ui/screens/Partners.cpp
    src/ui/screens/QuickCharge.cpp
    src/ui/screens/Scoring.cpp
    src/ui/screens/Search.cpp
    src/ui/screens/Services.cpp
    src/ui/screens/Settings.cpp
    src/ui/screens/Storage.cpp
    src/ui/screens/Story.cpp
    src/ui/DatePicker.cpp
    src/ui/MediaViewer.cpp
    src/ui/StbImage.cpp
)

add_executable(PropertyManager WIN32 ${SOURCES})
# demo photos / video / PDF the demo database attaches on first run (looked up next to the exe)
add_custom_command(TARGET PropertyManager POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/demo_media $<TARGET_FILE_DIR:PropertyManager>/demo_media)

target_link_libraries(PropertyManager PRIVATE
    sqlite3_vendored
    imgui::imgui
    glfw
    OpenGL::GL
    nlohmann_json::nlohmann_json
)
if(WIN32)
    target_link_libraries(PropertyManager PRIVATE winhttp)      # HttpConn: Settings -> "Μέσω server"
endif()
target_include_directories(PropertyManager PRIVATE third_party/stb)

# ---- Optional in-app video playback (FFmpeg). Without it the app still builds and opens videos with the
#      system's player. Linux: apt install libavformat-dev libavcodec-dev libswscale-dev libavutil-dev.
#      Windows: vcpkg install ffmpeg:x64-windows-static (then find_package(FFMPEG) below finds it). ----
option(BM_RECEIPTS "Receipts and partners' documents in the UI (off: never drawn; the data stays)" OFF)
target_compile_definitions(PropertyManager PRIVATE BM_RECEIPTS=$<IF:$<BOOL:${BM_RECEIPTS}>,1,0>)
option(BMANAGER_VIDEO "In-app video playback with FFmpeg" ON)
if(BMANAGER_VIDEO)
    if(WIN32)
        find_package(FFMPEG QUIET)
        if(FFMPEG_FOUND)
            target_include_directories(PropertyManager PRIVATE ${FFMPEG_INCLUDE_DIRS})
            target_link_directories(PropertyManager PRIVATE ${FFMPEG_LIBRARY_DIRS})
            target_link_libraries(PropertyManager PRIVATE ${FFMPEG_LIBRARIES})
            target_compile_definitions(PropertyManager PRIVATE BMANAGER_VIDEO)
        endif()
    else()
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(FFMPEG IMPORTED_TARGET libavformat libavcodec libswscale libavutil)
            if(FFMPEG_FOUND)
                target_link_libraries(PropertyManager PRIVATE PkgConfig::FFMPEG)
                target_compile_definitions(PropertyManager PRIVATE BMANAGER_VIDEO)
            endif()
        endif()
    endif()
    if(FFMPEG_FOUND)
        message(STATUS "Video playback: FFmpeg found, in-app player enabled")
    else()
        message(STATUS "Video playback: FFmpeg not found, videos open in the system player")
    endif()
endif()

if(WIN32)
    target_compile_definitions(PropertyManager PRIVATE _UNICODE UNICODE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    set_target_properties(PropertyManager PROPERTIES LINK_FLAGS "/SUBSYSTEM:WINDOWS")
endif()

# GLFW and the MSVC runtime are both statically linked in -- nothing external
# left to bundle at runtime. create_tables.sql is NOT read by the app (the real
# schema lives as inline CREATE TABLE statements in SqliteConn.cpp's constructor,
# has for a long time) -- it was a leftover from the project's very first draft,
# copied into every release for no functional reason. Correcting that here:
# nothing needs copying post-build anymore.

# ---- Unit tests (no GUI deps): cmake --build <dir> --target money_test && ctest --test-dir <dir> ----
enable_testing()
add_executable(money_test EXCLUDE_FROM_ALL tests/money_test.cpp)
target_include_directories(money_test PRIVATE src)
add_test(NAME money COMMAND money_test)

add_executable(receipts_test EXCLUDE_FROM_ALL tests/receipts_test.cpp src/SqliteConn.cpp)
target_link_libraries(receipts_test PRIVATE sqlite3_vendored)
add_test(NAME receipts COMMAND receipts_test)
add_executable(settle_test EXCLUDE_FROM_ALL tests/settle_test.cpp src/SqliteConn.cpp)
target_link_libraries(settle_test PRIVATE sqlite3_vendored)
add_test(NAME settle COMMAND settle_test)

add_executable(history_test EXCLUDE_FROM_ALL tests/history_test.cpp src/SqliteConn.cpp)
target_link_libraries(history_test PRIVATE sqlite3_vendored)
add_test(NAME history COMMAND history_test)

add_executable(audit_test EXCLUDE_FROM_ALL tests/audit_test.cpp src/SqliteConn.cpp)
target_link_libraries(audit_test PRIVATE sqlite3_vendored)
add_test(NAME audit COMMAND audit_test)

add_executable(attachments_test EXCLUDE_FROM_ALL tests/attachments_test.cpp src/SqliteConn.cpp)
target_link_libraries(attachments_test PRIVATE sqlite3_vendored)
add_test(NAME attachments COMMAND attachments_test)
add_executable(joint_test EXCLUDE_FROM_ALL tests/joint_test.cpp src/SqliteConn.cpp)
target_link_libraries(joint_test PRIVATE sqlite3_vendored)
add_test(NAME joint COMMAND joint_test)
add_executable(plan_test EXCLUDE_FROM_ALL tests/plan_test.cpp src/SqliteConn.cpp)
target_link_libraries(plan_test PRIVATE sqlite3_vendored)
add_test(NAME plan COMMAND plan_test)
add_executable(stress_test EXCLUDE_FROM_ALL tests/stress_test.cpp src/SqliteConn.cpp)
target_link_libraries(stress_test PRIVATE sqlite3_vendored)
add_test(NAME stress COMMAND stress_test)
add_executable(offers_test EXCLUDE_FROM_ALL tests/offers_test.cpp src/SqliteConn.cpp)
target_link_libraries(offers_test PRIVATE sqlite3_vendored)
add_test(NAME offers COMMAND offers_test)
add_executable(packages_test EXCLUDE_FROM_ALL tests/packages_test.cpp src/SqliteConn.cpp)
target_link_libraries(packages_test PRIVATE sqlite3_vendored)
add_test(NAME packages COMMAND packages_test)
add_executable(cost_test EXCLUDE_FROM_ALL tests/cost_test.cpp src/SqliteConn.cpp)
target_link_libraries(cost_test PRIVATE sqlite3_vendored)
add_test(NAME cost COMMAND cost_test)
add_executable(store_test EXCLUDE_FROM_ALL tests/store_test.cpp src/SqliteConn.cpp)
target_link_libraries(store_test PRIVATE sqlite3_vendored)
add_test(NAME store COMMAND store_test)
add_executable(math_test EXCLUDE_FROM_ALL tests/math_test.cpp src/SqliteConn.cpp src/Seed.cpp)
target_link_libraries(math_test PRIVATE sqlite3_vendored)
add_test(NAME math COMMAND math_test)
add_executable(cash_test EXCLUDE_FROM_ALL tests/cash_test.cpp src/SqliteConn.cpp)
target_link_libraries(cash_test PRIVATE sqlite3_vendored)
add_test(NAME cash COMMAND cash_test)
add_executable(clients_test EXCLUDE_FROM_ALL tests/clients_test.cpp src/SqliteConn.cpp)
target_link_libraries(clients_test PRIVATE sqlite3_vendored)
add_test(NAME clients COMMAND clients_test)
add_executable(fund_test EXCLUDE_FROM_ALL tests/fund_test.cpp src/SqliteConn.cpp)
target_link_libraries(fund_test PRIVATE sqlite3_vendored)
add_test(NAME fund COMMAND fund_test)
# correcting the active month, hundreds of random months: correct_test [first seed] [how many]
add_executable(correct_test EXCLUDE_FROM_ALL tests/correct_test.cpp src/SqliteConn.cpp)
target_link_libraries(correct_test PRIVATE sqlite3_vendored)
add_test(NAME correct COMMAND correct_test)

add_executable(rewind_test EXCLUDE_FROM_ALL tests/rewind_test.cpp src/SqliteConn.cpp)
target_link_libraries(rewind_test PRIVATE sqlite3_vendored)
add_test(NAME rewind COMMAND rewind_test)

# demo data for building management (not a test): seed_demo <database> [first YYYY-MM] [last YYYY-MM] [last day]
add_executable(dbcheck EXCLUDE_FROM_ALL tools/dbcheck.cpp src/SqliteConn.cpp)
target_link_libraries(dbcheck PRIVATE sqlite3_vendored)
add_executable(seed_demo EXCLUDE_FROM_ALL tools/seed_demo.cpp src/SqliteConn.cpp)
target_link_libraries(seed_demo PRIVATE sqlite3_vendored)

add_executable(residents_test EXCLUDE_FROM_ALL tests/residents_test.cpp src/SqliteConn.cpp)
target_link_libraries(residents_test PRIVATE sqlite3_vendored)
add_test(NAME residents COMMAND residents_test)
add_executable(receipt_probe_test EXCLUDE_FROM_ALL tests/receipt_probe_test.cpp src/SqliteConn.cpp)
target_link_libraries(receipt_probe_test PRIVATE sqlite3_vendored)
add_test(NAME receipt_probe COMMAND receipt_probe_test)
# the .NET backend must answer like SqliteConn: parity_test <backend/BManager.Api/bin/Release/net9.0/BManager.Api.dll>
# (not in ctest: it needs the backend built first; Windows only, HttpConn uses WinHTTP)
if(WIN32)
    add_executable(parity_test EXCLUDE_FROM_ALL tests/parity_test.cpp src/HttpConn.cpp src/SqliteConn.cpp)
    target_link_libraries(parity_test PRIVATE sqlite3_vendored nlohmann_json::nlohmann_json winhttp)
endif()
# the databases that ship with the program: make_release_dbs <folder> -> data.db + empty.db
add_executable(make_release_dbs EXCLUDE_FROM_ALL tools/make_release_dbs.cpp src/SqliteConn.cpp)
target_link_libraries(make_release_dbs PRIVATE sqlite3_vendored)
# the third database: a greengrocer's (people as clients, fruit and supermarket goods, one supplier): make_fruits_db <folder> -> fruits.db
add_executable(make_fruits_db EXCLUDE_FROM_ALL tools/make_fruits_db.cpp src/SqliteConn.cpp)
target_link_libraries(make_fruits_db PRIVATE sqlite3_vendored)
# the fourth database: a small one to explore (3 clients, 1 managed building, 3 services charged to all, 1 contract, 1 partner): make_small_db <folder> -> small.db
add_executable(make_small_db EXCLUDE_FROM_ALL tools/make_small_db.cpp src/SqliteConn.cpp)
target_link_libraries(make_small_db PRIVATE sqlite3_vendored)
# demo databases: a suggested partner for every service and the charges that name none: tag_partners <file.db> ...
add_executable(tag_partners EXCLUDE_FROM_ALL tools/tag_partners.cpp src/SqliteConn.cpp)
target_link_libraries(tag_partners PRIVATE sqlite3_vendored)
# demo database: one managed building lived through 5 months (for «Μήνα με μήνα»): demo_building <file.db>
add_executable(demo_building EXCLUDE_FROM_ALL tools/demo_building.cpp src/SqliteConn.cpp)
target_link_libraries(demo_building PRIVATE sqlite3_vendored)
