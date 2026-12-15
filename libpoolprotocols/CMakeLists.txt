set(SOURCES
	PoolURI.cpp PoolURI.h
	PoolClient.h
	FdcxUtil.h
	PoolManager.h PoolManager.cpp
	testing/SimulateClient.h testing/SimulateClient.cpp
	stratum/FdcxStratumClient.h stratum/FdcxStratumClient.cpp
	stratum/TlsRoots.h stratum/TlsRoots.cpp
	getblocktemplate/FdcxSoloClient.h getblocktemplate/FdcxSoloClient.cpp
)

add_library(poolprotocols ${SOURCES})
target_link_libraries(poolprotocols PRIVATE devcore FDCXHash Boost::system ${JSONCPP_LIBRARIES}
	OpenSSL::SSL OpenSSL::Crypto)
if(WIN32)
	# root certificates of the system store; static OpenSSL itself needs the rest
	target_link_libraries(poolprotocols PRIVATE crypt32 ws2_32 advapi32 user32 bcrypt)
elseif(APPLE)
	# root certificates of the system keychain
	target_link_libraries(poolprotocols PRIVATE "-framework Security" "-framework CoreFoundation")
endif()
target_include_directories(poolprotocols PRIVATE ..)
