include(ExternalProject)

set(CKIT_LIBOGI_GIT_REPOSITORY "https://github.com/ognian-/ogi-dist.git"
  CACHE STRING "Libogi Git repository used by the bootstrap build")
set(CKIT_LIBOGI_GIT_TAG "3b725ca1df40cf198fb3c95d21a0a399d2197f7f"
  CACHE STRING "Libogi Git revision used by the bootstrap build")

set(_ckit_deps "${CMAKE_CURRENT_BINARY_DIR}/_deps")
set(_ckit_ogi_build "${_ckit_deps}/libogi-build")
set(_ckit_ogi_install "${_ckit_deps}/libogi-install")
set(_ckit_inner_build "${_ckit_deps}/ckit-build")
set(_ckit_child_args -DCMAKE_CXX_SCAN_FOR_MODULES:BOOL=OFF)
foreach(_setting IN ITEMS CMAKE_CXX_COMPILER CMAKE_CXX_COMPILER_LAUNCHER
                          CMAKE_MAKE_PROGRAM CMAKE_TOOLCHAIN_FILE CMAKE_BUILD_TYPE
                          CMAKE_CXX_FLAGS CMAKE_EXE_LINKER_FLAGS)
  if(DEFINED ${_setting})
    string(REPLACE ";" "|" _value "${${_setting}}")
    list(APPEND _ckit_child_args "-D${_setting}:STRING=${_value}")
  endif()
endforeach()

set(_ckit_ogi_args)
foreach(_option IN ITEMS OGI_BUILD_IO OGI_BUILD_MEMORY OGI_BUILD_NATURAL)
  if(DEFINED ${_option})
    list(APPEND _ckit_ogi_args "-D${_option}:BOOL=${${_option}}")
  endif()
endforeach()

ExternalProject_Add(ckit_libogi
  PREFIX "${_ckit_deps}/libogi"
  GIT_REPOSITORY "${CKIT_LIBOGI_GIT_REPOSITORY}"
  GIT_TAG "${CKIT_LIBOGI_GIT_TAG}"
  UPDATE_DISCONNECTED TRUE
  LIST_SEPARATOR "|"
  BINARY_DIR "${_ckit_ogi_build}"
  INSTALL_DIR "${_ckit_ogi_install}"
  CMAKE_ARGS
    ${_ckit_child_args}
    ${_ckit_ogi_args}
    -DCMAKE_INSTALL_PREFIX:PATH=<INSTALL_DIR>
    -DBUILD_TESTING:BOOL=OFF
    "-DOGI_IO_SANITIZER:STRING=${CKIT_SANITIZER}"
    "-DOGI_MEMORY_SANITIZER:STRING=${CKIT_SANITIZER}"
    "-DOGI_NATURAL_SANITIZER:STRING=${CKIT_SANITIZER}")

ExternalProject_Add(ckit_build
  PREFIX "${_ckit_deps}/ckit"
  SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}"
  BINARY_DIR "${_ckit_inner_build}"
  DEPENDS ckit_libogi
  BUILD_ALWAYS TRUE
  INSTALL_COMMAND ""
  LIST_SEPARATOR "|"
  CMAKE_ARGS
    ${_ckit_child_args}
    "-DCMAKE_PREFIX_PATH:PATH=${_ckit_ogi_install}"
    "-DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_INSTALL_PREFIX}"
    "-DBUILD_TESTING:BOOL=${BUILD_TESTING}"
    "-DCKIT_BUILD_TESTS:BOOL=${CKIT_BUILD_TESTS}"
    "-DCKIT_INSTALL:BOOL=${CKIT_INSTALL}"
    "-DCKIT_SANITIZER:STRING=${CKIT_SANITIZER}"
    -DCKIT_FETCH_LIBOGI:STRING=OFF)

if(BUILD_TESTING AND CKIT_BUILD_TESTS)
  add_test(NAME ckit_bootstrap_tests
    COMMAND "${CMAKE_CTEST_COMMAND}" --test-dir "${_ckit_inner_build}"
      --build-config "$<CONFIG>" --output-on-failure --no-tests=error)
endif()

if(CKIT_INSTALL)
  install(SCRIPT "${_ckit_ogi_build}/cmake_install.cmake")
  install(SCRIPT "${_ckit_inner_build}/cmake_install.cmake")
endif()
