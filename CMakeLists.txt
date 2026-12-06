cmake_minimum_required(VERSION 3.20)

# C++20 port of the C# rebuild of BeoIpcML.exe (src/BeoIpcML). Uses MLsrv only through its C interfaces mlsrv.h and
# mlsrvcontrol.h. Windows only (Win32, MSVC).
project(BeoPort LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT for all targets (also MLsrv below): the EXEs and DLLs need no VC++ runtime on the target machine.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(MLSRV_CPP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../MLsrv/cpp" CACHE PATH "Folder of the C++ port of MLsrv (CMakeLists.txt, include/mlsrv.h)")
add_subdirectory(${MLSRV_CPP_DIR} mlsrv EXCLUDE_FROM_ALL)

set(BEOIPCML_DIR src/BeoIpcML)

# Every source except the entry point (Program.cpp); the tests compile the same list.
set(BEOIPCML_SOURCES
    ${BEOIPCML_DIR}/DotNet.cpp
    ${BEOIPCML_DIR}/BeoMediaCommunication.cpp
    ${BEOIPCML_DIR}/BeoMemory.cpp
    ${BEOIPCML_DIR}/BeoMessageWindow.cpp
    ${BEOIPCML_DIR}/BeoTaggedArray.cpp
    ${BEOIPCML_DIR}/Beoutils.cpp
    ${BEOIPCML_DIR}/BeoIPC.cpp
    ${BEOIPCML_DIR}/CustomNode.cpp
    ${BEOIPCML_DIR}/IpcSource.cpp
    ${BEOIPCML_DIR}/IpcSourceProxy.cpp
    ${BEOIPCML_DIR}/IpcSourceControlProxy.cpp
    ${BEOIPCML_DIR}/CommandHookProxy.cpp
    ${BEOIPCML_DIR}/MlSource.cpp
    ${BEOIPCML_DIR}/MlRadio.cpp
    ${BEOIPCML_DIR}/MlAaux.cpp
    ${BEOIPCML_DIR}/MlAtape.cpp
    ${BEOIPCML_DIR}/MlCd.cpp
    ${BEOIPCML_DIR}/MlDoorcam.cpp
    ${BEOIPCML_DIR}/MlDvd.cpp
    ${BEOIPCML_DIR}/MlSat.cpp
    ${BEOIPCML_DIR}/MlTv.cpp
    ${BEOIPCML_DIR}/MlVAux.cpp
    ${BEOIPCML_DIR}/MlVtape.cpp
    ${BEOIPCML_DIR}/MlVtape2.cpp
    ${BEOIPCML_DIR}/PcPc.cpp
    ${BEOIPCML_DIR}/PcTv.cpp
    ${BEOIPCML_DIR}/MlSourceProxy.cpp
    ${BEOIPCML_DIR}/PcCdProxy.cpp
    ${BEOIPCML_DIR}/PcNavigatorProxy.cpp
    ${BEOIPCML_DIR}/PcPhotoProxy.cpp
    ${BEOIPCML_DIR}/PcVideoProxy.cpp
    ${BEOIPCML_DIR}/PcWebProxy.cpp
    ${BEOIPCML_DIR}/PcNetMusicProxy.cpp
    ${BEOIPCML_DIR}/PcNetRadioProxy.cpp
    ${BEOIPCML_DIR}/IpcSystem.cpp
    ${BEOIPCML_DIR}/MlipcSystem.cpp
    ${BEOIPCML_DIR}/MLsrvConfig.cpp
)

set(BEOIPCML_OPTIONS /W4 /utf-8 /permissive- /Zc:__cplusplus)
set(BEOIPCML_DEFINITIONS UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
set(BEOIPCML_LIBRARIES mlsrvcontrol mlsrv user32 advapi32 shell32)

# ---- BeoIpcML ----
add_executable(BeoIpcML WIN32 ${BEOIPCML_SOURCES} ${BEOIPCML_DIR}/Program.cpp)
target_compile_options(BeoIpcML PRIVATE ${BEOIPCML_OPTIONS})
target_compile_definitions(BeoIpcML PRIVATE ${BEOIPCML_DEFINITIONS})
target_include_directories(BeoIpcML PRIVATE ${BEOIPCML_DIR})
target_link_libraries(BeoIpcML PRIVATE ${BEOIPCML_LIBRARIES})

# ---- BeoIpcML_tests ----
add_executable(BeoIpcML_tests
    ${BEOIPCML_SOURCES}
    test/BeoIpcML.Tests/TestMain.cpp
    test/BeoIpcML.Tests/BeoIPCTests.cpp
    test/BeoIpcML.Tests/ProxiesTests.cpp
    test/BeoIpcML.Tests/SystemSourcesTests.cpp
)
target_compile_options(BeoIpcML_tests PRIVATE ${BEOIPCML_OPTIONS})
target_compile_definitions(BeoIpcML_tests PRIVATE ${BEOIPCML_DEFINITIONS})
target_include_directories(BeoIpcML_tests PRIVATE ${BEOIPCML_DIR} test/BeoIpcML.Tests)
target_link_libraries(BeoIpcML_tests PRIVATE ${BEOIPCML_LIBRARIES})

# ---- BeoPort.Setup ----
# C++ port of src/BeoPort.Setup (WinForms → Win32): one native EXE. It installs BeoIpcML.exe, mlsrv.dll and
# mlsrvcontrol.dll from its own folder, so it is built after BeoIpcML into the same folder. The linker writes the
# manifest: administrator rights and common controls v6.
set(SETUP_DIR src/BeoPort.Setup)
add_executable(BeoPort.Setup WIN32
    ${SETUP_DIR}/Program.cpp
    ${SETUP_DIR}/SetupWizard.cpp
    ${SETUP_DIR}/Installer.cpp
    ${SETUP_DIR}/InstallShieldCab.cpp
    ${SETUP_DIR}/WinUsbDriver.cpp
)
target_compile_options(BeoPort.Setup PRIVATE ${BEOIPCML_OPTIONS})
target_compile_definitions(BeoPort.Setup PRIVATE ${BEOIPCML_DEFINITIONS})
target_link_libraries(BeoPort.Setup PRIVATE user32 gdi32 advapi32 shell32 ole32 setupapi newdev bcrypt)
target_link_options(BeoPort.Setup PRIVATE
    "/MANIFESTUAC:level='requireAdministrator' uiAccess='false'"
    "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'")
add_dependencies(BeoPort.Setup BeoIpcML)

# mlsrv.dll and mlsrvcontrol.dll next to the executables.
foreach(target BeoIpcML BeoIpcML_tests)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:mlsrv> $<TARGET_FILE:mlsrvcontrol> $<TARGET_FILE_DIR:${target}>)
endforeach()
