set(SOURCES
	PoolURI.cpp PoolURI.h
	PoolClient.h
	FdcxUtil.h
	PoolManager.h PoolManager.cpp
	testing/SimulateClient.h testing/SimulateClient.cpp
	stratum/EthStratumClient.h stratum/EthStratumClient.cpp
	stratum/FdcxStratumClient.h stratum/FdcxStratumClient.cpp
	getwork/EthGetworkClient.h getwork/EthGetworkClient.cpp
	getblocktemplate/FdcxSoloClient.h getblocktemplate/FdcxSoloClient.cpp
)

add_library(poolprotocols ${SOURCES})
target_link_libraries(poolprotocols PRIVATE devcore fdcxminer-buildinfo FDCXHash Boost::system jsoncpp_static)
target_include_directories(poolprotocols PRIVATE ..)

# The Ethereum stratum/getwork clients (deleted in the Bitcoin-connection step) use
# jsoncpp's deprecated Json::Reader and Boost.Asio's legacy resolver query, which trip
# -Wdeprecated-declarations plus GCC false-positive -Warray-bounds / -Wstringop-overflow
# inside Asio headers. Suppress on just those two files rather than rewriting throwaway code.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	set_source_files_properties(
		stratum/EthStratumClient.cpp
		stratum/FdcxStratumClient.cpp
		getwork/EthGetworkClient.cpp
		getblocktemplate/FdcxSoloClient.cpp
		PROPERTIES COMPILE_OPTIONS "-Wno-deprecated-declarations;-Wno-array-bounds;-Wno-stringop-overflow")
endif()
