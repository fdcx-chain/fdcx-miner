set(SOURCES
	PoolURI.cpp PoolURI.h
	PoolClient.h
	PoolManager.h PoolManager.cpp
	testing/SimulateClient.h testing/SimulateClient.cpp
	stratum/EthStratumClient.h stratum/EthStratumClient.cpp
	getwork/EthGetworkClient.h getwork/EthGetworkClient.cpp
)

add_library(poolprotocols ${SOURCES})
target_link_libraries(poolprotocols PRIVATE devcore fdcxminer-buildinfo ethash::ethash Boost::system jsoncpp_static)
target_include_directories(poolprotocols PRIVATE ..)
