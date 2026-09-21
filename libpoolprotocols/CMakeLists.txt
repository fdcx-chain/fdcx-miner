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
target_include_directories(poolprotocols PRIVATE ..)
