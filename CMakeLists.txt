cmake_minimum_required(VERSION 3.5...3.24)

project(minirender)

set(CMAKE_CXX_STANDARD 11)

option(MINIRENDER_SAMPLES "Build samples")
option(MINIRENDER_TEST "Build tests")

if(NOT MSVC)
	set(CMAKE_CXX_FLAGS ${CMAKE_CXX_FLAGS} -O3)
endif()

if(NOT TARGET asls)
	find_package(ASL 1.11.7 QUIET)
	if(NOT TARGET asls)
		cmake_minimum_required(VERSION 3.14...3.24)
		include(FetchContent)
		FetchContent_Declare(asl URL https://github.com/aslze/asl/archive/1.12.1.zip)
		FetchContent_MakeAvailable(asl)
	endif()
endif()

add_subdirectory(src)

if(MINIRENDER_SAMPLES OR CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
	add_subdirectory(samples)
endif()


if(MINIRENDER_TEST OR CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
	include(CTest)
	if(EXISTS ${CMAKE_CURRENT_LIST_DIR}/tests)
		add_executable(minirender-scanline-test tests/scanline.cpp)
		target_link_libraries(minirender-scanline-test minirender)
		add_test(NAME scanline COMMAND minirender-scanline-test)
	endif()
endif()
