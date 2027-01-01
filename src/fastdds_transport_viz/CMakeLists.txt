cmake_minimum_required(VERSION 3.16)
project(fastdds_transport_viz)

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif()
if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(ament_index_cpp REQUIRED)
find_package(rclcpp REQUIRED)
find_package(rmw REQUIRED)
# ros_discovery_info (node names) read with the generated Fast DDS type support of rmw_dds_common
find_package(rmw_dds_common REQUIRED)
find_package(rosidl_typesupport_fastrtps_cpp REQUIRED)
find_package(std_msgs REQUIRED)
# Fast DDS 3.x (Lyrical / Rolling) exports the `fastdds` package, 2.x (Jazzy) `fastrtps`.
find_package(fastdds QUIET)
if(fastdds_FOUND)
  set(FTV_FASTDDS_TARGET fastdds)
  set(FTV_FASTDDS_MAJOR 3)
else()
  find_package(fastrtps REQUIRED)
  set(FTV_FASTDDS_TARGET fastrtps)
  set(FTV_FASTDDS_MAJOR 2)
  set(FTV_FASTDDS_VERSION ${fastrtps_VERSION})
endif()
find_package(fastcdr REQUIRED)
message(STATUS "fastdds_transport_viz: building against Fast DDS ${FTV_FASTDDS_MAJOR}.x ${FTV_FASTDDS_VERSION} (${FTV_FASTDDS_TARGET})")
find_package(nlohmann_json REQUIRED)

# --- core library: DDS/ROS independent (model, decision, names) ---------------
add_library(${PROJECT_NAME}_core
  src/advice.cpp
  src/model.cpp
  src/decision.cpp
  src/host_identity.cpp
  src/host_info.cpp
  src/pair_filter.cpp
  src/ros_names.cpp
  src/row_sort.cpp
  src/rmw_check.cpp
  src/shm_info.cpp
  src/verdict.cpp
  src/whatif.cpp)
target_include_directories(${PROJECT_NAME}_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)

# --- observers + renderers -----------------------------------------------------
# Generated Fast DDS statistics types (see third_party/fastdds_statistics_types/NOTICE).
if(FTV_FASTDDS_MAJOR EQUAL 3)
  set(STATS_TYPES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/fastdds_statistics_types_v3)
  set(STATS_TYPES_SOURCES
    ${STATS_TYPES_DIR}/typesPubSubTypes.cxx
    ${STATS_TYPES_DIR}/typesTypeObjectSupport.cxx)
elseif(FTV_FASTDDS_VERSION VERSION_LESS 2.10)
  # Humble: Fast DDS 2.6 (fastcdr 1.0 serialization)
  set(STATS_TYPES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/fastdds_statistics_types_v26)
  set(STATS_TYPES_SOURCES
    ${STATS_TYPES_DIR}/types.cxx
    ${STATS_TYPES_DIR}/typesPubSubTypes.cxx)
else()
  set(STATS_TYPES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/fastdds_statistics_types)
  set(STATS_TYPES_SOURCES
    ${STATS_TYPES_DIR}/types.cxx
    ${STATS_TYPES_DIR}/typesv1.cxx
    ${STATS_TYPES_DIR}/typesPubSubTypes.cxx)
endif()
add_library(${PROJECT_NAME}_stats_types STATIC ${STATS_TYPES_SOURCES})
target_include_directories(${PROJECT_NAME}_stats_types PUBLIC ${STATS_TYPES_DIR})
target_link_libraries(${PROJECT_NAME}_stats_types PUBLIC ${FTV_FASTDDS_TARGET} fastcdr)
target_compile_options(${PROJECT_NAME}_stats_types PRIVATE -w)
set_target_properties(${PROJECT_NAME}_stats_types PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(${PROJECT_NAME}_lib
  src/discovery_observer.cpp
  src/ros_graph_resolver.cpp
  src/ros_discovery_info_observer.cpp
  src/stats_observer.cpp
  src/render_table.cpp
  src/matrix.cpp
  src/render_json.cpp
  src/render_advice.cpp
  src/render_csv.cpp
  src/parse_json.cpp
  src/expect.cpp
  src/type_bounds.cpp
  src/watch_view.cpp)
target_link_libraries(${PROJECT_NAME}_lib PRIVATE
  ament_index_cpp::ament_index_cpp
  ${PROJECT_NAME}_stats_types
  rmw_dds_common::rmw_dds_common__rosidl_generator_cpp
  rmw_dds_common::rmw_dds_common__rosidl_typesupport_fastrtps_cpp
  rosidl_typesupport_fastrtps_cpp::rosidl_typesupport_fastrtps_cpp)
target_link_libraries(${PROJECT_NAME}_lib PUBLIC
  ${PROJECT_NAME}_core
  rclcpp::rclcpp
  ${FTV_FASTDDS_TARGET}
  fastcdr
  nlohmann_json::nlohmann_json)

add_executable(transport_viz src/main.cpp)
# rmw::rmw for rmw_get_implementation_identifier() (the RMW check before rclcpp::init)
target_link_libraries(transport_viz PRIVATE ${PROJECT_NAME}_lib rmw::rmw ${std_msgs_TARGETS})

# --- verification nodes ---------------------------------------------------------
foreach(node bounded_pub bounded_sub unbounded_pub unbounded_sub large_array_pub large_array_sub
    scale_load rate_load)
  add_executable(${node} src/test_nodes/${node}.cpp)
  target_link_libraries(${node} PRIVATE rclcpp::rclcpp ${std_msgs_TARGETS})
endforeach()
# a DomainParticipant without endpoints (#405): Fast DDS only, no rclcpp
add_executable(bare_participant src/test_nodes/bare_participant.cpp)
target_link_libraries(bare_participant PRIVATE ${FTV_FASTDDS_TARGET})

install(TARGETS
  transport_viz bounded_pub bounded_sub unbounded_pub unbounded_sub large_array_pub large_array_sub
  scale_load rate_load bare_participant
  DESTINATION lib/${PROJECT_NAME})
install(TARGETS ${PROJECT_NAME}_core ${PROJECT_NAME}_lib ${PROJECT_NAME}_stats_types
  ARCHIVE DESTINATION lib
  LIBRARY DESTINATION lib
  RUNTIME DESTINATION bin)
install(DIRECTORY include/ DESTINATION include)

# Web viewer (web/ in the package directory) and its live server.
option(FTV_INSTALL_WEB "Install the web viewer" ON)
if(FTV_INSTALL_WEB)
  set(WEB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/web)
  if(NOT EXISTS ${WEB_DIR}/index.html)
    message(FATAL_ERROR "web/ not found in the package directory (${WEB_DIR}); "
      "configure with -DFTV_INSTALL_WEB=OFF to build without the web viewer")
  endif()
  install(DIRECTORY ${WEB_DIR}/ DESTINATION share/${PROJECT_NAME}/web
    PATTERN "serve.py" EXCLUDE PATTERN "README.md" EXCLUDE PATTERN "test" EXCLUDE
    PATTERN "*.d.ts" EXCLUDE)
  install(PROGRAMS ${WEB_DIR}/serve.py RENAME transport_viz_web DESTINATION lib/${PROJECT_NAME})
endif()
# The multi-host merge tool and its library (hosts/). transport_viz_hosts imports
# transport_viz_merge from its own directory, so both go to the same place; transport_viz_web
# imports transport_viz_httpd from there too.
install(PROGRAMS hosts/transport_viz_hosts.py RENAME transport_viz_hosts
  DESTINATION lib/${PROJECT_NAME})
install(FILES hosts/transport_viz_merge.py hosts/transport_viz_httpd.py
  DESTINATION lib/${PROJECT_NAME})
# The statistics profiles are generated for the Fast DDS of this build (#152): 3.6 delivers
# the counters almost only on the periodic heartbeat, so 3.x gets a heartbeat period on the
# counter writers. 2.x needs none, and spells the element differently (heartbeatPeriod): an
# unknown element makes Fast DDS drop the whole profile, so one file cannot serve both.
if(FTV_FASTDDS_MAJOR GREATER_EQUAL 3)
  set(FTV_STATS_WRITER_TIMES "\n      <times><heartbeat_period><sec>0</sec><nanosec>500000000</nanosec></heartbeat_period></times>")
else()
  set(FTV_STATS_WRITER_TIMES "")
endif()
# The nine writer profiles live once, in config/statistics_writers.xml.in (#159); every
# template that needs them takes the configured fragment as FTV_STATS_WRITER_PROFILES.
file(READ config/statistics_writers.xml.in FTV_STATS_WRITER_PROFILES)
string(CONFIGURE "${FTV_STATS_WRITER_PROFILES}" FTV_STATS_WRITER_PROFILES @ONLY)
string(REGEX REPLACE "\n$" "" FTV_STATS_WRITER_PROFILES "${FTV_STATS_WRITER_PROFILES}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/statistics_writers.xml.in)
foreach(profile statistics.xml datasharing_auto_stats.xml multicast_user_stats.xml)
  configure_file(config/${profile}.in ${CMAKE_CURRENT_BINARY_DIR}/config/${profile} @ONLY)
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/config/${profile} DESTINATION share/${PROJECT_NAME}/config)
endforeach()
install(DIRECTORY config DESTINATION share/${PROJECT_NAME} PATTERN "*.in" EXCLUDE)

# --- tests -------------------------------------------------------------------------
if(BUILD_TESTING)
  # SPDX-License-Identifier headers (not ament_copyright's full-boilerplate template) on
  # our own files; third_party/ is vendored and keeps its own upstream style.
  # flake8 and pep257 are added below for test/ and hosts/ only: web/ (serve.py, a standalone
  # script with its own style) is in the package directory now but is not linted, as before the
  # move. hosts/ is new library and tool code in the style of test/, so it is linted.
  set(AMENT_LINT_AUTO_EXCLUDE ament_cmake_copyright ament_cmake_flake8 ament_cmake_pep257)
  # ament_cpplint/ament_uncrustify match EXCLUDE via a non-recursive glob.glob() against
  # each already-discovered file's path, so a bare directory name does not prune it;
  # third_party/<vendored package>/<file> is exactly two path segments deep.
  set(AMENT_LINT_AUTO_FILE_EXCLUDE third_party/*/*)
  find_package(ament_lint_auto REQUIRED)
  ament_lint_auto_find_test_dependencies()
  find_package(ament_cmake_flake8 REQUIRED)
  find_package(ament_cmake_pep257 REQUIRED)
  ament_flake8(test hosts)
  ament_pep257(test hosts)

  find_package(ament_cmake_gtest REQUIRED)
  ament_add_gtest(test_decision test/test_decision.cpp)
  target_link_libraries(test_decision ${PROJECT_NAME}_lib)
  target_compile_definitions(test_decision PRIVATE
    FTV_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  ament_add_gtest(test_whatif test/test_whatif.cpp)
  target_link_libraries(test_whatif ${PROJECT_NAME}_lib)
  target_compile_definitions(test_whatif PRIVATE
    FTV_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  ament_add_gtest(test_verdict test/test_verdict.cpp)
  target_link_libraries(test_verdict ${PROJECT_NAME}_core nlohmann_json::nlohmann_json)
  target_compile_definitions(test_verdict PRIVATE
    FTV_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  ament_add_gtest(test_pair_filter test/test_pair_filter.cpp)
  target_link_libraries(test_pair_filter ${PROJECT_NAME}_core)
  ament_add_gtest(test_row_sort test/test_row_sort.cpp)
  target_link_libraries(test_row_sort ${PROJECT_NAME}_core)
  ament_add_gtest(test_shm_info test/test_shm_info.cpp)
  target_link_libraries(test_shm_info ${PROJECT_NAME}_core)
  ament_add_gtest(test_host_identity test/test_host_identity.cpp)
  target_link_libraries(test_host_identity ${PROJECT_NAME}_core)
  ament_add_gtest(test_host_info test/test_host_info.cpp)
  target_link_libraries(test_host_info ${PROJECT_NAME}_lib)
  ament_add_gtest(test_rmw_check test/test_rmw_check.cpp)
  target_link_libraries(test_rmw_check ${PROJECT_NAME}_core)
  ament_add_gtest(test_render test/test_render.cpp)
  target_link_libraries(test_render ${PROJECT_NAME}_lib)
  target_compile_definitions(test_render PRIVATE FTV_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  ament_add_gtest(test_watch_view test/test_watch_view.cpp)
  target_link_libraries(test_watch_view ${PROJECT_NAME}_lib)
  ament_add_gtest(test_matrix test/test_matrix.cpp)
  target_link_libraries(test_matrix ${PROJECT_NAME}_lib)
  ament_add_gtest(test_render_json test/test_render_json.cpp)
  target_link_libraries(test_render_json ${PROJECT_NAME}_lib)
  target_compile_definitions(test_render_json PRIVATE
    FTV_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  ament_add_gtest(test_type_bounds test/test_type_bounds.cpp)
  target_link_libraries(test_type_bounds ${PROJECT_NAME}_lib)
  ament_add_gtest(test_expect test/test_expect.cpp)
  target_link_libraries(test_expect ${PROJECT_NAME}_lib)
  ament_add_gtest(test_advice test/test_advice.cpp)
  target_link_libraries(test_advice ${PROJECT_NAME}_lib)
  ament_add_gtest(test_render_csv test/test_render_csv.cpp)
  target_link_libraries(test_render_csv ${PROJECT_NAME}_lib)
  # real Fast DDS participants (no ROS nodes): conversions, error paths of the observers; 90 s,
  # since its waits add up to 50 s on a loaded runner (#333)
  ament_add_gtest(test_observers test/test_observers.cpp TIMEOUT 90)
  target_link_libraries(test_observers ${PROJECT_NAME}_lib ${PROJECT_NAME}_stats_types
    rmw_dds_common::rmw_dds_common__rosidl_generator_cpp)
  target_compile_definitions(test_observers PRIVATE
    FTV_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

  find_package(launch_testing_ament_cmake REQUIRED)
  # Each launch test runs on a ROS domain of its own (#265), so that CTest can run them in
  # parallel (CI sets CTEST_PARALLEL_LEVEL) without one test's nodes showing up in another's
  # document. Domains are handed out from 10 upward in the order below, skipping the ones a
  # test or gtest picks itself (71 test_easy_mode, 73 test_shm_own_ports, 96-101
  # test_observers) and staying at or below 95: higher domains put the RTPS ports in Linux's
  # ephemeral range. Domain 0 is left to the pytest and CLI tests (1-4 to the pytest-xdist
  # workers of test_cli_args), and 9 to the tests of the Python
  # packages, which CI runs beside these (.github/actions/colcon-build-test). A new launch test goes
  # through ftv_add_launch_test unless it sets ROS_DOMAIN_ID itself.
  set(FTV_NEXT_TEST_DOMAIN 10)
  function(ftv_add_launch_test file)
    set(domain ${FTV_NEXT_TEST_DOMAIN})
    while(domain EQUAL 71 OR domain EQUAL 73)
      math(EXPR domain "${domain} + 1")
    endwhile()
    if(domain GREATER 95)
      message(FATAL_ERROR "no ROS domain left for ${file} (#265)")
    endif()
    add_launch_test(${file} ${ARGN} ENV ROS_DOMAIN_ID=${domain})
    math(EXPR domain "${domain} + 1")
    set(FTV_NEXT_TEST_DOMAIN ${domain} PARENT_SCOPE)
  endfunction()
  ftv_add_launch_test(test/launch/test_same_host_shm.py TIMEOUT 60)
  ftv_add_launch_test(test/launch/test_same_host_udp.py TIMEOUT 60)
  # nine tests, 64 s here: the settle rule of #168 takes up to 25 s of that, and the
  # --quiet 0 and --watch runs of #200 about 20 s
  ftv_add_launch_test(test/launch/test_stats.py TIMEOUT 150)
  ftv_add_launch_test(test/launch/test_json_schema_live.py TIMEOUT 90)

  find_package(ament_cmake_pytest REQUIRED)
  ament_add_pytest_test(test_json_schema test/test_json_schema.py)
  ament_add_pytest_test(test_web_serve test/test_web_serve.py)
  ament_add_pytest_test(test_hosts_merge test/test_hosts_merge.py)
  ament_add_pytest_test(test_hosts_cli test/test_hosts_cli.py)
  ament_add_pytest_test(test_hosts_serve test/test_hosts_serve.py)
  # some 110 runs of the binary, a dozen of them live: 82 s alone on Jazzy, more with
  # --coverage and other tests running, where 120 s cut it at 74 % (the coverage job of #381)
  # pytest-xdist spreads its tests over four processes where it is installed (a test_depend,
  # but a farm may lack it): about 3x faster, and it was alone at the top of the critical path.
  # The tests are independent runs of the binary; each worker has a ROS domain of its own (1-4,
  # test_cli_args.py), so that live runs on several workers do not disturb each other.
  find_package(Python3 QUIET COMPONENTS Interpreter)
  set(ftv_pytest_xdist_env "")
  if(Python3_Interpreter_FOUND)
    execute_process(COMMAND ${Python3_EXECUTABLE} -c "import xdist"
      RESULT_VARIABLE ftv_xdist_missing OUTPUT_QUIET ERROR_QUIET)
    if(NOT ftv_xdist_missing)
      set(ftv_pytest_xdist_env ENV "PYTEST_ADDOPTS=-n 4")
    endif()
  endif()
  ament_add_pytest_test(test_cli_args test/test_cli_args.py TIMEOUT 300 ${ftv_pytest_xdist_env})
  ament_add_pytest_test(test_stats_profiles test/test_stats_profiles.py)
  ament_add_pytest_test(test_domain_range test/test_domain_range.py)
  ament_add_pytest_test(test_scale_measure test/test_scale_measure.py)
  ament_add_pytest_test(test_overhead_measure test/test_overhead_measure.py)
  ament_add_pytest_test(test_multicast_stamping_report test/test_multicast_stamping_report.py)
  ament_add_pytest_test(test_launch_common test/test_launch_common.py)
  # runs the installed transport_viz_web
  if(FTV_INSTALL_WEB)
    ftv_add_launch_test(test/launch/test_web_live.py TIMEOUT 90)
  endif()
  ftv_add_launch_test(test/launch/test_udpv6.py TIMEOUT 90)
  ftv_add_launch_test(test/launch/test_localhost_range.py TIMEOUT 90)
  ftv_add_launch_test(test/launch/test_discovery_server.py TIMEOUT 120)
  # sets ROS_DOMAIN_ID=71 itself
  add_launch_test(test/launch/test_easy_mode.py TIMEOUT 120)
  ftv_add_launch_test(test/launch/test_large_data_same_host.py TIMEOUT 90)
  # test_large_shm.py's profiles file: the shared writer profiles plus a large SHM
  # transport (#33), generated like the shipped statistics.xml (#159).
  configure_file(test/launch/large_shm_stats.xml.in
    ${CMAKE_CURRENT_BINARY_DIR}/test/large_shm_stats.xml @ONLY)
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/test/large_shm_stats.xml
    DESTINATION share/${PROJECT_NAME}/test)
  ftv_add_launch_test(test/launch/test_large_shm.py TIMEOUT 120)
  ftv_add_launch_test(test/launch/test_datasharing_stats.py TIMEOUT 120)
  ftv_add_launch_test(test/launch/test_shm.py TIMEOUT 90)
  # sets ROS_DOMAIN_ID=73 itself
  add_launch_test(test/launch/test_shm_own_ports.py TIMEOUT 60)
  ftv_add_launch_test(test/launch/test_watch.py TIMEOUT 150)
  ftv_add_launch_test(test/launch/test_watch_tty.py TIMEOUT 150)
  ftv_add_launch_test(test/launch/test_watch_tty_scroll.py TIMEOUT 180)
  ftv_add_launch_test(test/launch/test_large_data_v6.py TIMEOUT 90)
  ftv_add_launch_test(test/launch/test_multicast_locators.py TIMEOUT 90)
  ftv_add_launch_test(test/launch/test_qos_incompatible.py TIMEOUT 90)
  ftv_add_launch_test(test/launch/test_type_mismatch.py TIMEOUT 90)
  ftv_add_launch_test(test/launch/test_unbounded_vs_bounded.py TIMEOUT 90)
  ftv_add_launch_test(test/launch/test_diff.py TIMEOUT 300)
  ftv_add_launch_test(test/launch/test_whatif.py TIMEOUT 120)
  ftv_add_launch_test(test/launch/test_discovery_completeness.py TIMEOUT 120)
  ftv_add_launch_test(test/launch/test_service_action.py TIMEOUT 180)
  ftv_add_launch_test(test/launch/test_advise.py TIMEOUT 300)
  ftv_add_launch_test(test/launch/test_host_overflow.py TIMEOUT 180)
  ftv_add_launch_test(test/launch/test_publish.py TIMEOUT 90)
  ftv_add_launch_test(test/launch/test_quiet_own_participants.py TIMEOUT 60)
  ftv_add_launch_test(test/launch/test_static_peers_unicast.py TIMEOUT 90)
  ftv_add_launch_test(test/launch/test_quiet_endpointless_participant.py TIMEOUT 60)
  ftv_add_launch_test(test/launch/test_quiet_static_peers_floor.py TIMEOUT 90)
  ftv_add_launch_test(test/launch/test_security.py TIMEOUT 120)
  ftv_add_launch_test(test/launch/test_security_stats.py TIMEOUT 90)
  # All domains share /dev/shm, 64 MB in a container by default (512 MB in CI); when it is
  # full, Fast DDS goes on without its SHM transport. Peaks on Lyrical: Easy Mode 46-56 MB,
  # the three below 38 MB each, any other launch test 7 MB at most (#265).
  # -DFTV_LARGE_DEV_SHM=ON (CI) lifts the limits where it is larger: eight at a time then
  # take 56 + 3 x 38 + 4 x 7 = 198 MB at worst.
  option(FTV_LARGE_DEV_SHM "The tests run with a large /dev/shm, as CI's 512 MB" OFF)
  if(NOT FTV_LARGE_DEV_SHM)
    set_tests_properties(test_launch_test_easy_mode.py PROPERTIES RUN_SERIAL TRUE)
    set_tests_properties(
      test_launch_test_large_data_same_host.py test_launch_test_large_data_v6.py
      test_launch_test_large_shm.py
      PROPERTIES RESOURCE_LOCK dev_shm)
  endif()
  # The longest tests first when several run at a time: a long one that starts late runs on
  # alone (#277). Every test of 15 s or more, in seconds on Lyrical, eight at a time: CI run
  # 46654591289, the two watch_tty tests from a local run, test_cli_args an estimate with
  # pytest-xdist (82 s serial, alone on Jazzy). Only their order matters.
  function(ftv_test_cost seconds)
    set_tests_properties(${ARGN} PROPERTIES COST ${seconds})
  endfunction()
  ftv_test_cost(35 test_cli_args)
  ftv_test_cost(77 test_launch_test_stats.py)
  ftv_test_cost(70 test_launch_test_watch_tty_scroll.py)
  ftv_test_cost(51 test_launch_test_watch.py)
  ftv_test_cost(46 test_launch_test_watch_tty.py)
  ftv_test_cost(42 test_launch_test_advise.py test_launch_test_service_action.py)
  ftv_test_cost(40 test_launch_test_same_host_shm.py)
  ftv_test_cost(29 test_launch_test_diff.py)
  ftv_test_cost(34 test_launch_test_security.py)
  ftv_test_cost(24 test_launch_test_host_overflow.py test_launch_test_large_shm.py)
  ftv_test_cost(20 test_launch_test_whatif.py)
  ftv_test_cost(19 test_launch_test_json_schema_live.py)
  ftv_test_cost(16
    test_launch_test_easy_mode.py test_launch_test_qos_incompatible.py
    test_launch_test_type_mismatch.py)
  ftv_test_cost(15
    test_launch_test_discovery_server.py test_launch_test_unbounded_vs_bounded.py)
endif()

ament_package()
