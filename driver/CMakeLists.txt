# sbaudio.sys – kernel driver, built on its own (Windows, x64, Release):
#   cmake -S driver -B build-driver -A x64 -DWDK_ROOT="C:/Program Files (x86)/Windows Kits/10" -DWDK_VERSION=10.0.26100.0
#   cmake --build build-driver --config Release
# WDK_ROOT must contain Include/<ver>/{km,shared} and Lib/<ver>/km/x64 (installed WDK or the NuGet package
# Microsoft.Windows.WDK.x64, whose km headers may live in a different root than the SDK: WDK_KM_ROOT).
cmake_minimum_required(VERSION 3.24)
project(sbaudio CXX)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "sbaudio.sys builds with MSVC for x64 only")
endif()

set(WDK_ROOT "C:/Program Files (x86)/Windows Kits/10" CACHE PATH "Windows Kits root (shared headers)")
set(WDK_KM_ROOT "${WDK_ROOT}" CACHE PATH "Root that holds Include/<ver>/km and Lib/<ver>/km")
set(WDK_VERSION "" CACHE STRING "Kit version, e.g. 10.0.26100.0")
if(WDK_VERSION STREQUAL "")
  file(GLOB _km "${WDK_KM_ROOT}/Include/*/km/portcls.h")
  list(SORT _km)
  list(POP_BACK _km _last)
  if(NOT _last)
    message(FATAL_ERROR "no WDK found under ${WDK_KM_ROOT} (set WDK_KM_ROOT / WDK_VERSION)")
  endif()
  get_filename_component(_ver "${_last}" DIRECTORY)
  get_filename_component(_ver "${_ver}" DIRECTORY)
  get_filename_component(WDK_VERSION "${_ver}" NAME)
endif()
message(STATUS "WDK ${WDK_VERSION}: km from ${WDK_KM_ROOT}, shared from ${WDK_ROOT}")

set(KM_INC "${WDK_KM_ROOT}/Include/${WDK_VERSION}/km")
set(KM_LIB "${WDK_KM_ROOT}/Lib/${WDK_VERSION}/km/x64")
# Shared headers (ks.h, ksmedia.h, warning.h): next to km, else the SDK of the same or the newest version.
set(SHARED_INC "")
file(GLOB _shared_any "${WDK_ROOT}/Include/*/shared/ksmedia.h")
list(SORT _shared_any)
list(REVERSE _shared_any)
foreach(_cand "${WDK_KM_ROOT}/Include/${WDK_VERSION}/shared/ksmedia.h" "${WDK_ROOT}/Include/${WDK_VERSION}/shared/ksmedia.h" ${_shared_any})
  if(SHARED_INC STREQUAL "" AND EXISTS "${_cand}")
    get_filename_component(SHARED_INC "${_cand}" DIRECTORY)
  endif()
endforeach()
if(SHARED_INC STREQUAL "")
  message(FATAL_ERROR "no shared headers (ksmedia.h) found")
endif()
message(STATUS "shared headers: ${SHARED_INC}")

# No user-mode runtime, no exceptions, no RTTI.
set(CMAKE_CXX_STANDARD_LIBRARIES "")
set(CMAKE_CXX_FLAGS "")
set(CMAKE_CXX_FLAGS_RELEASE "/O2 /Oi /Zi")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

add_executable(sbaudio
  src/adapter.cpp
  src/cable.cpp
  src/topology.cpp
  src/wavert.cpp)
set_target_properties(sbaudio PROPERTIES SUFFIX ".sys" CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(sbaudio SYSTEM PRIVATE "${KM_INC}" "${KM_INC}/crt" "${SHARED_INC}")
target_compile_definitions(sbaudio PRIVATE
  _WIN64 _AMD64_ AMD64 WINNT=1 _KERNEL_MODE=1
  NTDDI_VERSION=0x0A000008 _WIN32_WINNT=0x0A00 WINVER=0x0A00
  POOL_NX_OPTIN=1 DEPRECATE_DDK_FUNCTIONS=1)
target_compile_options(sbaudio PRIVATE
  /kernel /GR- /EHs-c- /GS /Gy /GF /Zp8 /W4 /WX /wd4201 /wd4214 /wd4100 /Zc:wchar_t /Zc:forScope /Zc:inline)
foreach(_w "${SHARED_INC}/warning.h" "${KM_INC}/warning.h")
  if(EXISTS "${_w}" AND NOT _warning_h)
    set(_warning_h "${_w}")
    target_compile_options(sbaudio PRIVATE "/FI${_w}")
  endif()
endforeach()
target_link_options(sbaudio PRIVATE
  /DRIVER /SUBSYSTEM:NATIVE,10.00 /ENTRY:GsDriverEntry /NODEFAULTLIB /MANIFEST:NO /INCREMENTAL:NO
  /OPT:REF /OPT:ICF /RELEASE /DEBUG /MERGE:_TEXT=.text /MERGE:_PAGE=PAGE /SECTION:INIT,d)
target_link_libraries(sbaudio PRIVATE
  "${KM_LIB}/BufferOverflowFastFailK.lib" "${KM_LIB}/ntoskrnl.lib" "${KM_LIB}/hal.lib" "${KM_LIB}/wmilib.lib"
  "${KM_LIB}/portcls.lib" "${KM_LIB}/stdunk.lib" "${KM_LIB}/ks.lib" "${KM_LIB}/ksguid.lib" "${KM_LIB}/ntstrsafe.lib")
