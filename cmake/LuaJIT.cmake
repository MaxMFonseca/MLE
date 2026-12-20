# Builds LuaJIT from external/LuaJIT inside the build folder and provides LuaJIT::LuaJIT.
# LuaJIT has no CMake support: its own makefile does the work on Linux, msvcbuild.bat on Windows.

set(LUAJIT_SOURCE "${MLE_ROOT}/external/LuaJIT")
set(LUAJIT_BUILD "${CMAKE_BINARY_DIR}/LuaJIT")

if(NOT EXISTS "${LUAJIT_SOURCE}/src/lua.h")
  message(FATAL_ERROR "external/LuaJIT is empty. Run: git submodule update --init --recursive")
endif()

# Files an earlier build inside the submodule may have left behind. Windows compares names in lower case, so without
# /src/ this would also match the LuaJIT folder itself.
set(LUAJIT_GENERATED
  "/src/(host/)?(lj_(bc|ff|lib|rec|fold)def\\.h|lj_vm\\.[Ss]|luajit\\.h|luajit_relver\\.txt|buildvm_arch\\.h|minilua|buildvm|luajit)$")

# LuaJIT only builds inside its own source folder. Building a copy keeps the submodule clean and lets every
# build folder have its own flags.
file(COPY "${LUAJIT_SOURCE}/" DESTINATION "${LUAJIT_BUILD}"
  PATTERN ".git" EXCLUDE
  PATTERN "doc" EXCLUDE
  REGEX "\\.(o|a|so|obj|lib|dll|exp|exe)$" EXCLUDE
  REGEX "${LUAJIT_GENERATED}" EXCLUDE)

file(GLOB LUAJIT_DEPENDS CONFIGURE_DEPENDS
  "${LUAJIT_SOURCE}/src/*.c" "${LUAJIT_SOURCE}/src/*.h" "${LUAJIT_SOURCE}/src/vm_*.dasc")
list(FILTER LUAJIT_DEPENDS EXCLUDE REGEX "${LUAJIT_GENERATED}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${LUAJIT_DEPENDS})

if(WIN32)
  set(LUAJIT_LIBRARY "${LUAJIT_BUILD}/src/lua51.lib")
  set(LUAJIT_RUNTIME "${LUAJIT_BUILD}/src/lua51.dll")

  # msvcbuild.bat needs the Visual Studio tools in PATH.
  set(LUAJIT_VCVARS "")
  if(NOT DEFINED ENV{VSCMD_VER})
    set(PROGRAM_FILES_X86 "ProgramFiles(x86)")
    find_program(VSWHERE NAMES vswhere HINTS "$ENV{${PROGRAM_FILES_X86}}/Microsoft Visual Studio/Installer")
    if(VSWHERE)
      execute_process(
        COMMAND "${VSWHERE}" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64
                -property installationPath
        OUTPUT_VARIABLE VS_PATH OUTPUT_STRIP_TRAILING_WHITESPACE)
      if(VS_PATH)
        file(TO_NATIVE_PATH "${VS_PATH}/VC/Auxiliary/Build/vcvars64.bat" LUAJIT_VCVARS)
      endif()
    endif()
    if(NOT LUAJIT_VCVARS)
      message(FATAL_ERROR "Building LuaJIT needs Visual Studio with the Desktop development with C++ workload.")
    endif()
  endif()

  file(WRITE "${LUAJIT_BUILD}/mle_build.bat"
    "@echo off\r\n"
    "if not defined VSCMD_VER call \"${LUAJIT_VCVARS}\"\r\n"
    "cd /d \"%~dp0src\"\r\n"
    "if exist lua51.lib del lua51.lib\r\n"
    "call msvcbuild.bat\r\n"
    "if not exist lua51.lib exit /b 1\r\n"
    "if not exist lua51.dll exit /b 1\r\n"
    "exit /b 0\r\n")

  add_custom_command(
    OUTPUT "${LUAJIT_LIBRARY}" "${LUAJIT_RUNTIME}"
    COMMAND cmd /d /c mle_build.bat
    WORKING_DIRECTORY "${LUAJIT_BUILD}"
    DEPENDS ${LUAJIT_DEPENDS}
    COMMENT "Building LuaJIT"
    VERBATIM)

  add_library(LuaJIT::LuaJIT SHARED IMPORTED GLOBAL)
  set_target_properties(LuaJIT::LuaJIT PROPERTIES
    IMPORTED_IMPLIB "${LUAJIT_LIBRARY}"
    IMPORTED_LOCATION "${LUAJIT_RUNTIME}")
else()
  set(LUAJIT_LIBRARY "${LUAJIT_BUILD}/src/libluajit.a")
  find_program(MLE_MAKE NAMES gmake make REQUIRED)

  add_custom_command(
    OUTPUT "${LUAJIT_LIBRARY}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=MAKEFLAGS --unset=MAKELEVEL
            "${MLE_MAKE}" -s -C "${LUAJIT_BUILD}/src" -j4 BUILDMODE=static "HOST_CC=${CMAKE_C_COMPILER}"
            "CC=${CMAKE_C_COMPILER}" libluajit.a
    DEPENDS ${LUAJIT_DEPENDS}
    COMMENT "Building LuaJIT"
    VERBATIM)

  add_library(LuaJIT::LuaJIT STATIC IMPORTED GLOBAL)
  set_target_properties(LuaJIT::LuaJIT PROPERTIES IMPORTED_LOCATION "${LUAJIT_LIBRARY}")
  target_link_libraries(LuaJIT::LuaJIT INTERFACE m ${CMAKE_DL_LIBS})
endif()

add_custom_target(luajit_build DEPENDS "${LUAJIT_LIBRARY}")
add_dependencies(LuaJIT::LuaJIT luajit_build)

# luajit.h is written by the build, so targets that include it wait for luajit_build.
target_include_directories(LuaJIT::LuaJIT INTERFACE "${LUAJIT_BUILD}/src")
