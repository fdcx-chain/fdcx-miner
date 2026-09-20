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
target_link_libraries(poolprotocols PRIVATE devcore fdcxminer-buildinfo FDCXHash Boost::system jsoncpp_static)
target_include_directories(poolprotocols PRIVATE ..)

# The Bitcoin stratum/GBT clients use jsoncpp's deprecated Json::Reader and Boost.Asio's
# legacy resolver query, which trip -Wdeprecated-declarations plus GCC false-positive
# -Warray-bounds / -Wstringop-overflow inside Asio headers. Suppress on just those files.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	set_source_files_properties(
		stratum/FdcxStratumClient.cpp
		getblocktemplate/FdcxSoloClient.cpp
		PROPERTIES COMPILE_OPTIONS "-Wno-deprecated-declarations;-Wno-array-bounds;-Wno-stringop-overflow")
endif()
