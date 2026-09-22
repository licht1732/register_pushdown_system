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
endif()
