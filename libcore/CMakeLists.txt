set(SOURCES
	MinerAux.h MinerAux.cpp
	Farm.cpp Farm.h
	Miner.h Miner.cpp
)

include_directories(BEFORE ..)

add_library(core ${SOURCES})
target_link_libraries(core PUBLIC devcore FDCXHash PRIVATE hwmon)

if(FDCX_OPENCL)
	target_link_libraries(core PRIVATE fdcxhash-cl)
endif()
