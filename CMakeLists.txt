cmake_minimum_required(VERSION 3.16)
project(register_pushdown_system LANGUAGES CXX)

option(RPDS_WITH_CUDD "Build the CUDD-based pre* implementation and comparison tool" ON)

add_library(rpds_core
    Algorithm.cpp
    Compose.cpp
    parser.cpp
    Phi.cpp
    PreStarOutput.cpp
    RA.cpp
    RPDS.cpp
    rule.cpp
    SaturationValidation.cpp
    ThesisCandidates.cpp
    UnionFind.cpp
)
target_include_directories(rpds_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(rpds_core PUBLIC cxx_std_17)

if(RPDS_WITH_CUDD)
    set(CUDD_ROOT "" CACHE PATH "Installation prefix containing include/cudd.h and lib/libcudd")
    add_library(CUDD::CUDD UNKNOWN IMPORTED)
    find_path(CUDD_INCLUDE_DIR NAMES cudd.h HINTS "${CUDD_ROOT}" ENV CUDD_ROOT PATH_SUFFIXES include)
    find_library(CUDD_LIBRARY NAMES cudd HINTS "${CUDD_ROOT}" ENV CUDD_ROOT PATH_SUFFIXES lib lib64)
    if(EXISTS "${CUDD_INCLUDE_DIR}/cudd.h" AND EXISTS "${CUDD_LIBRARY}")
        set(cudd_include_dir "${CUDD_INCLUDE_DIR}")
        set(cudd_library "${CUDD_LIBRARY}")
    elseif(CUDD_ROOT OR NOT "$ENV{CUDD_ROOT}" STREQUAL "")
        message(FATAL_ERROR "CUDD_ROOT must point to a CUDD installation with include/cudd.h and lib/libcudd.")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
        enable_language(C)
        find_program(RPDS_CUDD_MAKE NAMES gmake make)
        if(NOT RPDS_CUDD_MAKE)
            message(FATAL_ERROR "Building CUDD requires GNU make. Install it or set CUDD_ROOT to an existing installation.")
        endif()

        include(FetchContent)
        include(ExternalProject)
        if(POLICY CMP0135)
            cmake_policy(SET CMP0135 NEW)
        endif()
        # Same CUDD 3.0.0 revision and optimization as the Release comparison.
        FetchContent_Declare(rpds_cudd_source
            URL https://codeload.github.com/cuddorg/cudd/tar.gz/f54f533303640afd5dbe47a05ebeabb3066f2a25
            URL_HASH SHA256=dbe6b90f8745bf1f755953b76f1c639e07f7ee079f4abf18c871ae878f47431d
            TLS_VERIFY TRUE)
        FetchContent_MakeAvailable(rpds_cudd_source)

        set(cudd_include_dir "${rpds_cudd_source_SOURCE_DIR}/cudd")
        set(cudd_build_dir "${CMAKE_CURRENT_BINARY_DIR}/_deps/cudd-build")
        set(cudd_library "${cudd_build_dir}/cudd/.libs/libcudd.a")
        ExternalProject_Add(rpds_cudd
            PREFIX "${CMAKE_CURRENT_BINARY_DIR}/_deps/cudd-project"
            SOURCE_DIR "${rpds_cudd_source_SOURCE_DIR}"
            BINARY_DIR "${cudd_build_dir}"
            CONFIGURE_COMMAND "${CMAKE_COMMAND}" -E env
                "CC=${CMAKE_C_COMPILER}" "CXX=${CMAKE_CXX_COMPILER}" "CFLAGS=-O3"
                "<SOURCE_DIR>/configure" --disable-shared --enable-static
            BUILD_COMMAND "${RPDS_CUDD_MAKE}"
            BUILD_BYPRODUCTS "${cudd_library}"
            INSTALL_COMMAND "")
        add_dependencies(CUDD::CUDD rpds_cudd)
    else()
        message(FATAL_ERROR "CUDD was not found. Set CUDD_ROOT to a CUDD installation for this toolchain, or set RPDS_WITH_CUDD=OFF for an explicit-only build.")
    endif()

    set_target_properties(CUDD::CUDD PROPERTIES
        IMPORTED_LOCATION "${cudd_library}"
        INTERFACE_INCLUDE_DIRECTORIES "${cudd_include_dir}")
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
    add_test(NAME pre_occurrences COMMAND rpds_tests pre_occurrences)
    add_test(NAME replace_depth COMMAND rpds_tests replace_depth)
    add_test(NAME push_selectivity COMMAND rpds_tests push_selectivity)
    add_test(NAME pop_replace_cycle COMMAND rpds_tests pop_replace_cycle)
    add_test(NAME pre_pop COMMAND rpds_tests pre_pop)
    add_test(NAME pre_replace_push COMMAND rpds_tests pre_replace_push)
    add_test(NAME post_replace_pop COMMAND rpds_tests post_replace_pop)
    add_test(NAME post_paper_example COMMAND rpds_tests post_paper_example)
    add_test(NAME k3_partition_enumeration COMMAND rpds_tests k3_partition_enumeration)
    add_test(NAME thesis_experiment1 COMMAND rpds_tests thesis_experiment1)
    add_test(NAME thesis_experiment2 COMMAND rpds_tests thesis_experiment2)
    add_test(NAME k5_guard_variants COMMAND rpds_tests k5_guard_variants)
    add_test(NAME k3_multi_round_replace COMMAND rpds_tests k3_multi_round_replace)
    add_test(NAME k3_chain_before_fix COMMAND rpds_tests k3_chain_before_fix)
    add_test(NAME k3_chain_after_fix COMMAND rpds_tests k3_chain_after_fix)
    add_test(NAME differential_saturation COMMAND rpds_tests differential_saturation)
    add_test(NAME thesis_encoding_io COMMAND rpds_tests thesis_encoding_io)
    if(RPDS_WITH_CUDD)
        add_test(NAME bdd_compositions COMMAND rpds_tests bdd_compositions)
        add_test(NAME bdd_saturation COMMAND rpds_tests bdd_saturation)
        add_test(NAME pre_output COMMAND rpds_tests pre_output)
    endif()
endif()
