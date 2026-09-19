# Permanent fix for Boost b2 "duplicate initialization of gcc" (MinGW + GCC >= 16):
# bootstrap writes a project-config.jam with `using gcc` that clashes with Hunter's
# boost-user.jam (--user-config). Hunter has no per-package PATCH_COMMAND, so idempotently
# insert a step into its Boost build schemes to delete that file right after bootstrap.
# Runs on every configure -> self-heals after any ~/.hunter wipe, on Linux and Windows.
file(GLOB _fdcx_boost_schemes
    "${HUNTER_CACHED_ROOT}/_Base/Download/Hunter/*/*/Unpacked/cmake/projects/Boost/schemes/url_sha1_boost.cmake.in"
    "${HUNTER_CACHED_ROOT}/_Base/Download/Hunter/*/*/Unpacked/cmake/projects/Boost/schemes/url_sha1_boost_library.cmake.in")
foreach(_fdcx_scheme ${_fdcx_boost_schemes})
    file(READ "${_fdcx_scheme}" _fdcx_c)
    if(NOT _fdcx_c MATCHES "project-config.jam")
        string(REPLACE "    BUILD_COMMAND"
            "    COMMAND\n    \"@CMAKE_COMMAND@\" -E rm -f \"@HUNTER_PACKAGE_SOURCE_DIR@/project-config.jam\"\n    BUILD_COMMAND"
            _fdcx_c "${_fdcx_c}")
        file(WRITE "${_fdcx_scheme}" "${_fdcx_c}")
    endif()
endforeach()

hunter_config(CURL VERSION ${HUNTER_CURL_VERSION} CMAKE_ARGS HTTP_ONLY=ON CMAKE_USE_OPENSSL=OFF CMAKE_USE_LIBSSH2=OFF CURL_CA_PATH=none)
hunter_config(Boost VERSION 1.86.0)
