set(SOURCES
    ApiServer.h ApiServer.cpp
)

add_library(apicore ${SOURCES})
target_link_libraries(apicore PRIVATE core devcore Boost::filesystem)
target_include_directories(apicore PRIVATE ..)
