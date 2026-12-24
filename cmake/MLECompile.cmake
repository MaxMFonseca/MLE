# Compile options for MLE and for targets that live in this repository. A game picks its own warnings.
function(mle_compile_options target)
  target_compile_features(${target} PUBLIC cxx_std_23)

  # A game class cannot derive from an engine class when only one of them has RTTI.
  target_compile_options(${target} PUBLIC -fno-rtti)

  target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  if(MLE_WERROR)
    target_compile_options(${target} PRIVATE -Werror)
  endif()
  if(MLE_SANITIZE)
    # Only our own code. SDL refuses to link with sanitizers, and we don't fix third-party code anyway.
    target_compile_options(${target} PRIVATE -fsanitize=${MLE_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_link_options(${target} PUBLIC -fsanitize=${MLE_SANITIZE})
    if(MLE_SANITIZE MATCHES "undefined")
      target_compile_options(${target} PRIVATE -fno-sanitize=vptr)  # That check needs RTTI.
    endif()
  endif()
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    # MLE_PERF_SCOPE names its variables with __COUNTER__, which new Clang versions call an extension.
    target_compile_options(${target} PRIVATE -Wno-unknown-warning-option -Wno-c2y-extensions)
    if(WIN32)
      target_compile_options(${target} PRIVATE -Wno-microsoft-enum-value)
    endif()
  endif()
endfunction()

# Precompiles a header of src/mle for the target. Saves time only: a source must build without it too.
function(mle_precompile target header)
  if(MLE_PCH)
    target_precompile_headers(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${MLE_ROOT}/src/mle/${header}>")
  endif()
endfunction()
