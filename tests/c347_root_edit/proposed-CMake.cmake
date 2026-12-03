add_executable(test_c347_root_edit_retention tests/c347_root_edit/root_edit.cpp)
target_compile_options(test_c347_root_edit_retention PRIVATE
  -nostdinc++ -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic -Wformat=2)
target_link_libraries(test_c347_root_edit_retention PRIVATE ckit_core ckit_grammar)
add_test(NAME c347_root_edit_retention
  COMMAND $<TARGET_FILE:test_c347_root_edit_retention>)
set_tests_properties(c347_root_edit_retention PROPERTIES RUN_SERIAL TRUE TIMEOUT 120)
