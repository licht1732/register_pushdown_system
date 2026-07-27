cmake_minimum_required(VERSION 3.16)
project(register_pushdown_system LANGUAGES CXX)

add_library(rpds_core
    Algorithm.cpp
    Compose.cpp
    parser.cpp
    Phi.cpp
    RA.cpp
    RPDS.cpp
    rule.cpp
    UnionFind.cpp
)
target_include_directories(rpds_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(rpds_core PUBLIC cxx_std_17)

if(MSVC)
    # ヘッダにも日本語の解説コメントがあるため、リンク先の実行ファイルと
    # テストにもUTF-8の読み取り設定を引き継ぐ。
    target_compile_options(rpds_core PUBLIC /utf-8)
    target_compile_options(rpds_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(rpds_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion)
endif()

add_executable(rpds_tool main.cpp)
target_link_libraries(rpds_tool PRIVATE rpds_core)

include(CTest)
if(BUILD_TESTING)
    add_executable(rpds_tests tests.cpp)
    target_link_libraries(rpds_tests PRIVATE rpds_core)
    add_test(NAME rpds_reproduction_tests COMMAND rpds_tests)
endif()
