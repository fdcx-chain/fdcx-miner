set(SOURCES
	PoolURI.cpp PoolURI.h
	PoolClient.h
	FdcxUtil.h
	PoolManager.h PoolManager.cpp
	testing/SimulateClient.h testing/SimulateClient.cpp
	stratum/FdcxStratumClient.h stratum/FdcxStratumClient.cpp
	getblocktemplate/FdcxSoloClient.h getblocktemplate/FdcxSoloClient.cpp
)

add_library(poolprotocols ${SOURCES})
target_link_libraries(poolprotocols PRIVATE devcore FDCXHash Boost::system ${JSONCPP_LIBRARIES})
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
	# Boost.Lockfree's tagged pointers can require 16-byte atomic operations.
	target_link_libraries(poolprotocols PRIVATE atomic)
endif()
target_include_directories(poolprotocols PRIVATE ..)
