cmake_minimum_required(VERSION 3.24)
project(deadline_bot LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8)
elseif(MINGW)
    add_link_options(-static -static-libgcc -static-libstdc++)
endif()

include(FetchContent)

FetchContent_Declare(
    cpr
    GIT_REPOSITORY https://github.com/libcpr/cpr.git
    GIT_TAG 1.10.5
)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static libs" FORCE)
FetchContent_MakeAvailable(cpr)

set(SQLITECPP_RUN_CPPLINT OFF CACHE BOOL "" FORCE)
set(SQLITECPP_RUN_CPPCHECK OFF CACHE BOOL "" FORCE)
set(SQLITECPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SQLITECPP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    SQLiteCpp
    GIT_REPOSITORY https://github.com/SRombauts/SQLiteCpp.git
    GIT_TAG 3.3.2
)
FetchContent_MakeAvailable(SQLiteCpp)

FetchContent_Declare(
    json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(json)

# основная логика; ни с чем не линкуется
add_library(deadline_model STATIC
    src/model/Date.cpp
    src/model/Task.cpp
    src/model/LoadModel.cpp
)
target_include_directories(deadline_model PUBLIC src/model)

# репозиторий; линкуется с SQLiteCpp, deadline_model
add_library(deadline_repo STATIC
    src/repo/TaskRepository.cpp
)
target_include_directories(deadline_repo PUBLIC src/repo src/dialog)
target_link_libraries(deadline_repo
    PRIVATE deadline_model
    PRIVATE deadline_dialog
    PUBLIC SQLiteCpp
    PUBLIC sqlite3
)

# коммуникация с ботом; линкуется с cpr, nlohmann_json
add_library(deadline_client STATIC
    src/client/IClient.cpp
    src/client/TelegramClient.cpp
    src/client/RetryingTelegramClient.cpp
    src/client/ConsoleClient.cpp
)
target_include_directories(deadline_client PUBLIC src/client)
target_link_libraries(deadline_client PRIVATE
    cpr::cpr
    nlohmann_json::nlohmann_json
)

# представление: экран нагрузки на неделю; линкуется с deadline_model, deadline_client
add_library(deadline_view STATIC
    src/view/WeekView.cpp
)
target_include_directories(deadline_view PUBLIC src/view)
target_link_libraries(deadline_view
    PUBLIC deadline_model
    PUBLIC deadline_client
)

# сервисы: напоминания о дедлайнах; линкуется с deadline_repo, deadline_client
add_library(deadline_service STATIC
    src/service/ReminderService.cpp
)
target_include_directories(deadline_service PUBLIC src/service)
target_link_libraries(deadline_service
    PUBLIC deadline_repo
    PUBLIC deadline_client
    PUBLIC deadline_model
    PRIVATE deadline_dialog
)

# логика диалога; линкуется с deadline_model, deadline_repo, deadline_view
add_library(deadline_dialog STATIC
    src/dialog/BotDialogProcessor.cpp
    src/dialog/DialogState.cpp
)
target_include_directories(deadline_dialog PUBLIC src/dialog)
target_link_libraries(deadline_dialog PRIVATE
    deadline_model
    deadline_repo
    deadline_client
    deadline_view
    nlohmann_json::nlohmann_json
)

# исполняемый файл
add_executable(deadline_bot src/main.cpp)
target_link_libraries(deadline_bot PRIVATE
    deadline_model
    deadline_repo
    deadline_client
    deadline_dialog
    deadline_view
    deadline_service
)

option(DEADLINE_BOT_CONSOLE_MODE "Собрать бота с консольным клиентом вместо Telegram" OFF)
if(DEADLINE_BOT_CONSOLE_MODE)
    target_compile_definitions(deadline_bot PRIVATE DEADLINE_BOT_CONSOLE_MODE)
endif()

option(DEADLINE_BOT_BUILD_TESTS "Собирать тесты календаря нагрузки и напоминаний" OFF)
if(DEADLINE_BOT_BUILD_TESTS)
    enable_testing()
    add_executable(deadline_tests tests/deadline_tests.cpp)
    target_link_libraries(deadline_tests PRIVATE
        deadline_model
        deadline_repo
        deadline_client
        deadline_view
        deadline_service
        deadline_dialog
    )
    add_test(NAME deadline_tests COMMAND deadline_tests)
endif()
