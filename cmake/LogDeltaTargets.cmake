set(LOG_DELTA_COMPONENT_SOURCES
    src/circuit/circuit.cpp
    src/ecss/ecss.cpp
    src/interval_fuzzy_matching/ss_ifmat.cpp
    src/okvs_up/okvs_up.cpp
    src/opprf/opprf.cpp
    src/ot/l_choose_one_ot.cpp
    src/ot/simple_silent_ot.cpp
    src/peqt/ddh_peqt.cpp
    src/peqt/peqt.cpp
    src/apart/l_p_tools.cpp
    src/prefix_operation/prefix_operation_u64.cpp
    src/secure_and/secure_and.cpp
    src/secure_inner_product/inner_product.cpp
    src/shuffle/ShuffleU8.cpp
    src/shuffle/Shuffle_block.cpp
    src/shuffle/separate_shuffle.cpp
    src/soprf/simulate_soprf.cpp
    src/spatial_hash/spatial_hash_u64.cpp
    src/x25519_hash/curve25519.cpp
)

set(LOG_DELTA_APART_SOURCES
    src/apart/l_infty_protocol_one.cpp
    src/apart/l_infty_protocol_two.cpp
    src/apart/l_infty_protocol_three.cpp
    src/apart/l_infty_protocol_four.cpp
    src/apart/l_infty_protocol_five.cpp
    src/apart/l_p_protocol_one.cpp
    src/apart/l_p_protocol_two.cpp
    src/apart/l_p_protocol_three.cpp
)

set(LOG_DELTA_DIDG_SOURCES
    src/dIDG/dIDG.cpp
    src/dIDG/dIDG_with_opprf_or_soprf.cpp
    src/dIDG/tool.cpp
)

set(LOG_DELTA_SEPARATE_SOURCES
    src/separate/l_infty_separate_protocol_one.cpp
    src/separate/l_infty_separate_protocol_two.cpp
    src/separate/l_infty_separate_protocol_three.cpp
    src/separate/l_infty_separate_protocol_four.cpp
    src/separate/l_infty_separate_protocol_five.cpp
    src/separate/l_p_separate_protocol_one.cpp
    src/separate/l_p_separate_protocol_two.cpp
    src/separate/l_p_separate_protocol_three.cpp
)

add_library(log_delta_components STATIC ${LOG_DELTA_COMPONENT_SOURCES})
target_compile_features(log_delta_components PUBLIC cxx_std_17)
target_compile_options(log_delta_components PRIVATE -O3)
target_link_libraries(log_delta_components PUBLIC log_delta_options)

add_library(log_delta_apart STATIC ${LOG_DELTA_APART_SOURCES})
target_compile_features(log_delta_apart PUBLIC cxx_std_17)
target_compile_options(log_delta_apart PRIVATE -O3)
target_link_libraries(log_delta_apart PUBLIC log_delta_components)

add_library(log_delta_didg STATIC ${LOG_DELTA_DIDG_SOURCES})
target_compile_features(log_delta_didg PUBLIC cxx_std_17)
target_compile_options(log_delta_didg PRIVATE -O3)
target_link_libraries(log_delta_didg PUBLIC log_delta_components)

add_library(log_delta_separate STATIC ${LOG_DELTA_SEPARATE_SOURCES})
target_compile_features(log_delta_separate PUBLIC cxx_std_17)
target_compile_options(log_delta_separate PRIVATE -O3)
target_link_libraries(log_delta_separate PUBLIC log_delta_didg log_delta_components)

add_library(log_delta_soprf STATIC src/soprf/sOPRF.cpp)
target_compile_features(log_delta_soprf PUBLIC cxx_std_20)
target_compile_options(log_delta_soprf PRIVATE -O3)
target_link_libraries(log_delta_soprf PUBLIC log_delta_options visa::secureJoin)

function(log_delta_add_protocol_target target_name source_file protocol_library)
    add_executable(${target_name} ${source_file})
    target_compile_features(${target_name} PRIVATE cxx_std_17)
    target_compile_options(${target_name} PRIVATE -O3)
    target_link_libraries(${target_name} PRIVATE ${protocol_library})
endfunction()

function(log_delta_add_soprf_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_compile_features(${target_name} PRIVATE cxx_std_20)
    target_compile_options(${target_name} PRIVATE -O3)
    target_link_libraries(${target_name} PRIVATE log_delta_soprf)
endfunction()

log_delta_add_soprf_test(soprf_unit_test test/test_soprf.cpp)

# L_infty / apart
log_delta_add_protocol_target(li_apart_opprf_ecs_sspeqt_ps test/test_proto_one.cpp log_delta_apart)
log_delta_add_protocol_target(li_apart_opprf_ecs_ps_peqt test/test_proto_two.cpp log_delta_apart)
log_delta_add_protocol_target(li_apart_opprf_and test/test_proto_three.cpp log_delta_apart)
log_delta_add_protocol_target(li_apart_soprf_ecss test/test_proto_four.cpp log_delta_apart)
log_delta_add_protocol_target(li_apart_soprf_and test/test_proto_five.cpp log_delta_apart)

# L_p / apart
log_delta_add_protocol_target(lp_apart_opprf_ecips_ssifmat_ps test/test_lp_one.cpp log_delta_apart)
log_delta_add_protocol_target(lp_apart_opprf_ecips_ps_ifmat test/test_lp_two.cpp log_delta_apart)
log_delta_add_protocol_target(lp_apart_soprf_ecips test/test_lp_three.cpp log_delta_apart)

# L_infty / separate
log_delta_add_protocol_target(li_sep_opprf_ecs_sspeqt_ps test/separate_proto_one.cpp log_delta_separate)
log_delta_add_protocol_target(li_sep_opprf_ecs_ps_peqt test/separate_proto_two.cpp log_delta_separate)
log_delta_add_protocol_target(li_sep_opprf_and test/separate_proto_three.cpp log_delta_separate)
log_delta_add_protocol_target(li_sep_soprf_ecss test/separate_proto_four.cpp log_delta_separate)
log_delta_add_protocol_target(li_sep_soprf_and test/separate_proto_five.cpp log_delta_separate)

# L_p / separate
log_delta_add_protocol_target(lp_sep_opprf_ecips_ssifmat_ps test/separate_lp_proto_one.cpp log_delta_separate)
log_delta_add_protocol_target(lp_sep_opprf_ecips_ps_ifmat test/separate_lp_proto_two.cpp log_delta_separate)
log_delta_add_protocol_target(lp_sep_soprf_ecips test/separate_lp_proto_three.cpp log_delta_separate)
