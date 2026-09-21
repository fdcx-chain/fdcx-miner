# Set necessary compile and link flags

include(CheckCXXFlags)

# C++11 check and activation
if ("${CMAKE_CXX_COMPILER_ID}" MATCHES "GNU")

	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -Wno-error=parentheses -pedantic")

    add_cxx_compiler_flag_if_supported(-ffunction-sections)
    add_cxx_compiler_flag_if_supported(-fdata-sections)
    check_cxx_compiler_flag(-faligned-new have_faligned_new)
    if(have_faligned_new)
        add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-faligned-new>)   # C++-only: over-aligned new (the lock-free tx queue is cache-line aligned)
    endif()
    add_cxx_linker_flag_if_supported(-Wl,--gc-sections)

elseif ("${CMAKE_CXX_COMPILER_ID}" MATCHES "Clang")

	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra")

    add_cxx_compiler_flag_if_supported(-ffunction-sections)
    add_cxx_compiler_flag_if_supported(-fdata-sections)
    check_cxx_compiler_flag(-faligned-new have_faligned_new)
    if(have_faligned_new)
        add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-faligned-new>)   # C++-only: over-aligned new (the lock-free tx queue is cache-line aligned)
    endif()
    add_cxx_linker_flag_if_supported(-Wl,--gc-sections)

	if ("${CMAKE_SYSTEM_NAME}" MATCHES "Linux")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -stdlib=libstdc++ -fcolor-diagnostics -Qunused-arguments")
	endif()

elseif ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "MSVC")

	# declare Windows Vista requirement
	# undefine windows.h MAX & MIN macros because they conflict with std::min & std::max functions
	# disable unsafe CRT Library functions warnings
	add_definitions(/D_WIN32_WINNT=0x0600 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS)

	# enable parallel compilation
	# specify Exception Handling Model
	# enable LTCG for faster builds
	add_compile_options(/MP /EHsc /GL)

	# enable LTCG for faster builds
	set(CMAKE_STATIC_LINKER_FLAGS "${CMAKE_STATIC_LINKER_FLAGS} /LTCG")

	# enable LTCG for faster builds
	# enable unused references removal
	# enable RELEASE so that the executable file has its checksum set
	set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /LTCG /OPT:REF /OPT:ICF /RELEASE")
else ()
	message(WARNING "Your compiler is not tested, if you run into any issues, we'd welcome any patches.")
endif ()

set(SANITIZE NO CACHE STRING "Instrument build with provided sanitizer")
if(SANITIZE)
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fno-omit-frame-pointer -fsanitize=${SANITIZE}")
endif()
