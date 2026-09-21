cmake_policy(SET CMP0015 NEW)

aux_source_directory(. SRC_LIST)

include_directories(BEFORE ..)

set(EXECUTABLE fdcxminer)

file(GLOB HEADERS "*.h")

add_executable(${EXECUTABLE} ${SRC_LIST} ${HEADERS})
if(WIN32)
	enable_language(RC)   # windres (MinGW) / rc (MSVC)
	configure_file(${CMAKE_CURRENT_SOURCE_DIR}/fdcxminer.rc.in ${CMAKE_CURRENT_BINARY_DIR}/fdcxminer.rc @ONLY)
	target_sources(${EXECUTABLE} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/fdcxminer.rc)
endif()

target_link_libraries(${EXECUTABLE} PRIVATE core poolprotocols devcore Boost::system Boost::thread)

if(MINGW)
	target_link_options(${EXECUTABLE} PRIVATE -Wl,--allow-multiple-definition)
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
