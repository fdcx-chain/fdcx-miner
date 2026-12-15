cmake_policy(SET CMP0015 NEW)

include_directories(BEFORE ..)

file(GLOB HEADERS "*.h")

if(MINER_LIBRARY)
	# libfdcxminer: the same miner, driven through the C interface of libfdcxminer.h
	set(LIBRARY fdcxminer)
	add_library(${LIBRARY} SHARED library.cpp ${HEADERS})
	set_target_properties(${LIBRARY} PROPERTIES PREFIX "lib" C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
	target_compile_definitions(${LIBRARY} PRIVATE FDCXMINER_BUILD)
	target_link_libraries(${LIBRARY} PRIVATE core poolprotocols devcore Boost::system Boost::thread)

	if(MINGW)
		# one file without MinGW runtime libraries next to it
		target_link_options(${LIBRARY} PRIVATE -Wl,--allow-multiple-definition -static -static-libgcc -static-libstdc++)
	endif()
	if(WIN32)
		target_link_libraries(${LIBRARY} PRIVATE ws2_32 mswsock)
		enable_language(RC)   # windres (MinGW) / rc (MSVC)
		configure_file(${CMAKE_CURRENT_SOURCE_DIR}/libfdcxminer.rc.in ${CMAKE_CURRENT_BINARY_DIR}/libfdcxminer.rc @ONLY)
		target_sources(${LIBRARY} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/libfdcxminer.rc)
	endif()
	if(UNIX AND NOT APPLE)
		# Only the C interface is exported: the linked-in libstdc++, Boost and miner parts stay
		# inside and bind to themselves, the program loading the library may have the system
		# libstdc++ loaded already.
		set(MAP ${CMAKE_CURRENT_SOURCE_DIR}/libfdcxminer.map)
		target_link_options(${LIBRARY} PRIVATE -Wl,--version-script=${MAP})
		set_target_properties(${LIBRARY} PROPERTIES LINK_DEPENDS ${MAP})
	endif()
	if(APPLE)
		# name inside the library, programs load it by their own path; never the folder it was built in
		set_target_properties(${LIBRARY} PROPERTIES INSTALL_NAME_DIR "@rpath" BUILD_WITH_INSTALL_NAME_DIR ON)
	endif()

	include(GNUInstallDirs)
	install(TARGETS ${LIBRARY} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
	return()
endif()

set(EXECUTABLE fdcxminer)

add_executable(${EXECUTABLE} main.cpp ${HEADERS})
if(WIN32)
	enable_language(RC)   # windres (MinGW) / rc (MSVC)
	configure_file(${CMAKE_CURRENT_SOURCE_DIR}/fdcxminer.rc.in ${CMAKE_CURRENT_BINARY_DIR}/fdcxminer.rc @ONLY)
	target_sources(${EXECUTABLE} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/fdcxminer.rc)
endif()

target_link_libraries(${EXECUTABLE} PRIVATE core poolprotocols devcore Boost::system Boost::thread OpenSSL::Crypto)

if(MINGW)
	# one file without MinGW runtime libraries next to it
	target_link_options(${EXECUTABLE} PRIVATE -Wl,--allow-multiple-definition -static -static-libgcc -static-libstdc++)
endif()
if(WIN32)
	target_link_libraries(${EXECUTABLE} PRIVATE ws2_32 mswsock)
endif()

if(APICORE)
	target_link_libraries(${EXECUTABLE} PRIVATE apicore)
endif()

include(GNUInstallDirs)
install(TARGETS ${EXECUTABLE} DESTINATION ${CMAKE_INSTALL_BINDIR})
if(MSVC)
    install(FILES $<TARGET_PDB_FILE:${EXECUTABLE}> DESTINATION ${CMAKE_INSTALL_BINDIR} OPTIONAL)
endif()
