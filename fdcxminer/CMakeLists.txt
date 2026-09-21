cmake_policy(SET CMP0015 NEW)

aux_source_directory(. SRC_LIST)

include_directories(BEFORE ..)

set(EXECUTABLE fdcxminer)

file(GLOB HEADERS "*.h")

add_executable(${EXECUTABLE} ${SRC_LIST} ${HEADERS})
if(MSVC)
	target_sources(${EXECUTABLE} PRIVATE fdcxminer.rc)
endif()

hunter_add_package(CLI11)
find_package(CLI11 CONFIG REQUIRED)

target_link_libraries(${EXECUTABLE} PRIVATE core poolprotocols devcore CLI11::CLI11 Boost::system Boost::thread)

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
