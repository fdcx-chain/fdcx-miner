set(SOURCES
    ApiServer.h ApiServer.cpp
)

add_library(apicore ${SOURCES})
target_link_libraries(apicore PRIVATE core devcore Boost::filesystem ${JSONCPP_LIBRARIES})
if(WIN32)
    # Boost.Asio's IOCP acceptor pulls in AcceptEx/GetAcceptExSockaddrs (mswsock)
    # and gethostname/getpeername (ws2_32). Declared here so the linker sees them
    # after libapicore — required for static linking (order-sensitive).
    target_link_libraries(apicore PUBLIC mswsock ws2_32)
endif()
target_include_directories(apicore PRIVATE ..)
