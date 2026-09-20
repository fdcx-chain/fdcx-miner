set(SOURCES
    ApiServer.h ApiServer.cpp
)

add_library(apicore ${SOURCES})
target_link_libraries(apicore PRIVATE core devcore fdcxminer-buildinfo Boost::filesystem)
target_include_directories(apicore PRIVATE ..)
