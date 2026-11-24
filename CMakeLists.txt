cmake_minimum_required(VERSION 3.16)
project(register_pushdown_system LANGUAGES CXX)

option(RPDS_WITH_CUDD "Build the CUDD-based pre* implementation and comparison tool" ON)

add_library(rpds_core
    Algorithm.cpp
    Compose.cpp
    parser.cpp
    Phi.cpp
    RA.cpp
    RPDS.cpp
    rule.cpp
    SaturationValidation.cpp
    UnionFind.cpp
)
target_include_directories(rpds_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(rpds_core PUBLIC cxx_std_17)

if(RPDS_WITH_CUDD)
    set(CUDD_ROOT "" CACHE PATH "Installation prefix containing include/cudd.h and lib/libcudd")
    find_path(CUDD_INCLUDE_DIR NAMES cudd.h HINTS "${CUDD_ROOT}" ENV CUDD_ROOT PATH_SUFFIXES include)
    find_library(CUDD_LIBRARY NAMES cudd HINTS "${CUDD_ROOT}" ENV CUDD_ROOT PATH_SUFFIXES lib lib64)
    if(NOT CUDD_INCLUDE_DIR OR NOT CUDD_LIBRARY)
        message(FATAL_ERROR "CUDD was not found. Set -DCUDD_ROOT=/path/to/prefix (see README), or use -DRPDS_WITH_CUDD=OFF for an explicit-only build.")
    endif()
    add_library(CUDD::CUDD UNKNOWN IMPORTED)
    set_target_properties(CUDD::CUDD PROPERTIES
        IMPORTED_LOCATION "${CUDD_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${CUDD_INCLUDE_DIR}")
    target_sources(rpds_core PRIVATE PreStarBDD.cpp)
    target_link_libraries(rpds_core PRIVATE CUDD::CUDD)
    target_compile_definitions(rpds_core PUBLIC RPDS_WITH_CUDD=1)

    add_executable(rpds_pre_compare pre_compare.cpp)
    target_link_libraries(rpds_pre_compare PRIVATE rpds_core)
endif()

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
    # 実行時のカレントディレクトリによらず入力を読み、ビルド先へ結果を保存する。
    target_compile_definitions(rpds_tests PRIVATE
        RPDS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/testdata"
        RPDS_TEST_OUTPUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/test-output")
    # 各ケースを個別登録し、CTestの結果だけでも何を検証したか分かるようにする。
    add_test(NAME paper_compositions COMMAND rpds_tests paper_compositions)
    add_test(NAME pre_pop COMMAND rpds_tests pre_pop)
    add_test(NAME pre_replace_push COMMAND rpds_tests pre_replace_push)
    add_test(NAME post_replace_pop COMMAND rpds_tests post_replace_pop)
    add_test(NAME post_paper_example COMMAND rpds_tests post_paper_example)
    add_test(NAME k3_partition_enumeration COMMAND rpds_tests k3_partition_enumeration)
    add_test(NAME thesis_experiment1 COMMAND rpds_tests thesis_experiment1)
    add_test(NAME thesis_experiment2 COMMAND rpds_tests thesis_experiment2)
    add_test(NAME k3_multi_round_replace COMMAND rpds_tests k3_multi_round_replace)
    add_test(NAME k3_chain_before_fix COMMAND rpds_tests k3_chain_before_fix)
    add_test(NAME k3_chain_after_fix COMMAND rpds_tests k3_chain_after_fix)
    add_test(NAME differential_saturation COMMAND rpds_tests differential_saturation)
    add_test(NAME thesis_encoding_io COMMAND rpds_tests thesis_encoding_io)
    if(RPDS_WITH_CUDD)
        add_test(NAME bdd_compositions COMMAND rpds_tests bdd_compositions)
        add_test(NAME bdd_saturation COMMAND rpds_tests bdd_saturation)
    endif()
endif()
