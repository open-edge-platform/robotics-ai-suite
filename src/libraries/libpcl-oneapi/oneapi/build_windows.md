
# Build PCL-oneAPI on Windows (Experimental)

> **Note:** Windows support for the PCL oneAPI extension is currently **experimental and unverified** for release qualification. The primary verified production platform is 64-bit Linux (Ubuntu 22.04 / 24.04 LTS) with Intel® oneAPI 2026.1+. The instructions below are provided for experimental development purposes.

## Dependencies
1. Intel® oneAPI Toolkits
  Install Intel® oneAPI Base Toolkit (2024.2+ / 2026.1+):
  https://www.intel.com/content/www/us/en/developer/tools/oneapi/base-toolkit-download.html?operatingsystem=window&distributions=offline

2. BOOST, EIGEN, FLANN, OPENNI2, Qhull, VTK:
  Use a compatible PCL 1.15.x 3rd-party library distribution or install dependencies via vcpkg / All-in-One installer.
  Ensure dependencies are compiled or compatible with the Intel C++ / DPC++ Compiler.

3. GoogleTest:
   Download GoogleTest from https://github.com/google/googletest/blob/main/googletest/README.md

   To build and install GoogleTest on Windows (built as a Shared Library (DLL)), open a cmd terminal with administrator rights and run the following commands:
   ```
   cd <googletest>  # Main directory of the cloned repository.
   mkdir build
   cd build
   cmake -DBUILD_SHARED_LIBS=SHARED ..
   cmake --build . --target INSTALL --config Release  
   ```
   This will install GoogleTest in: 
   `C:\Program Files (x86)\googletest-distribution`

   Open the *Environment Variables* dialogue of your Windows installation, create an environment variable `GTEST_ROOT`, and let it point to this path.

    
4. Flann(DPC++):
  Build & Install
  Open the cmd terminal as administrator
    ```
    # setup oneapi environment
    C:\Program Files (x86)\Intel\oneAPI\setvars.bat
    # For Windows PowerShell*, use the following command: cmd.exe "/K" '"C:\Program Files (x86)\Intel\oneAPI\setvars.bat" && powershell'

    # build flann
    Download or glone FLANN source
    cd <flann_path>
    mkdir build
    cd build
    cmake -DBUILD_TESTS:BOOL=ON -DBUILD_DPCPP_LIB:BOOL=ON -DBUILD_CUDA_LIB:BOOL=OFF -DCMAKE_BUILD_TYPE=Release ..
    ```
    Finally  install all the flann components.
    ```
    cmake --build . --target INSTALL --config Release

    FLANN will install in 
    C:/Program Files (x86)/flann
    ```
5. BOOST
  Build& Install from source
  Download the BOOST 1.81.0 https://boostorg.jfrog.io/artifactory/main/release/1.81.0/binaries/boost_1_81_0-msvc-14.3-64.exe
    ```

    After install, go to c:\local\boost_1_81_0, run 

    bootstrap
    .\b2
    ```

    Add BOOST_ROOT to env

    Oneapi may fail to detect boost.  So, update this file
    C:\local\boost_1_81_0\stage\lib\cmake\BoostDetectToolset-1.81.0.cmake

    Line 41  should be and remove the llvm
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Intel")

6. YAML-app
  Build & Install from source
  Download from https://github.com/jbeder/yaml-cpp
    ```
    git clone https://github.com/jbeder/yaml-cpp.git
    cd <yaml_path>
    mkdir build
    cd build
    cmake -DYAML_BUILD_SHARED_LIBS=ON ..
    cmake --build . --target INSTALL --config Release
    ```
## Build PCL-oneAPI

#### Set correct installation path of dependencies
Modify the installation path of dependencies in `pcl_win_dir.cmake` in path `<pcl_path>/cmake/pcl_win_dir.cmake`,the file looks like the following:

  ```
  if(WIN32)
  set(FLANN_ROOT "C:/Program Files (x86)/flann")
  set(EIGEN_ROOT "C:/Program Files/PCL 1.12.1/3rdParty/Eigen")
  set(Qhull_ROOT "C:/Program Files/PCL 1.12.1/3rdParty/Qhull")
  set(VTK_ROOT "C:/Program Files/PCL 1.12.1/3rdParty/VTK")
  set(OPENNI2_BIN "C:/Program Files/OpenNI2/Redist")
  set(BOOST_ROOT "C:/local/boost_1_81_0")
  set(BOOST_LIBRARYDIR "C:/local/boost_1_81_0/stage/lib")
  set(Boost_LIB_PREFIX "lib")
  set(FLANN_INCLUDE "C:/Program Files (x86)/flann/include")
  set(PCL_ROOT "C:/Program Files (x86)/PCL")
  set(PCL_BIN "C:/Program Files (x86)/PCL/bin")
  set(PCL_ONEAPI_ROOT "C:/Program Files (x86)/PCL-ONEAPI")
  set(GTEST_ROOT "C:/Program Files (x86)/googletest-distribution")
  set(GTEST_SRC_DIR "C:/Users/intel/Downloads/googletest/googletest")
  set(SYCL_PATH "C:/Program Files (x86)/Intel/oneAPI/compiler/latest/windows/lib/ocloc;C:/Program Files (x86)/Intel/oneAPI/compiler/latest/windows/bin;C:/Program Files (x86)/Intel/oneAPI/compiler/latest/windows/lib;C:/Program Files (x86)/Intel/oneAPI/compiler/latest/windows/bin/intel64;C:/Program Files (x86)/Intel/oneAPI/compiler/latest/windows/redist/intel64_win/compiler;C:/Program Files (x86)/Intel/oneAPI/compiler/latest/windows/lib/oclfpga/host/windows64/bin;C:/Program Files (x86)/Intel/oneAPI/compiler/latest/windows/lib/oclfpga/llvm/aocl-bin;C:/Program Files (x86)/Intel/oneAPI/compiler/latest/windows/lib/oclfpga/windows64/bin;C:/Program Files (x86)/Intel/oneAPI/compiler/latest/windows/lib/oclfpga/bin;C:/Program Files (x86)/Intel/oneAPI/compiler/latest/windows/../../../tbb/latest/redist/intel64/vc_mt;")
  set(INTEL_CPP_COMPILER "Intel C++ Compiler 2023")
  set(INTEL_DPCPP_COMPILER "Intel(R) oneAPI DPC++ Compiler 2023")
  set(yaml-cpp_DIR "C:/Program Files (x86)/YAML_CPP/lib/cmake/yaml-cpp")
  set(YAML_CPP_INCLUDE_DIRS "C:/Program Files (x86)/YAML_CPP/include")
  set(YAML_CPP_LIBRARIES "C:/Program Files (x86)/YAML_CPP/lib")
  set(YAML_CPP_BIN "C:/Program Files (x86)/YAML_CPP/bin")
  endif()
  ```
Do **not** change the paths for `PCL_ROOT` and `PCL_BIN`. They should **not**
point to `C:\Program Files\PCL 1.12.1`, which is the path that was created by
the installer `PCL-1.12.1-AllInOne-msvc2019-win64.exe`. Instead, `PCL_ROOT`
and `PCL_BIN` shall point to the destination where the PCL shall be installed
when you execute the next steps.

#### Build native PCL
Open CMD terminal or `Intel oneAPI command prompt for Intel 64 for Visual Studio 2022` as administrator
```
# setup oneapi environment
C:\Program Files(x86)\Intel\oneAPI\setvars.bat
# For Windows PowerShell*, use the following command: cmd.exe "/K" '"C:\Program Files (x86)\Intel\oneAPI\setvars.bat" && powershell'

# build native pcl
cd <pcl_path>
mkdir build
cd build
cmake ..
cmake --build . --target INSTALL --config Release
```
#### Build PCL-oneAPI
```
# build pcl oneapi
cd <pcl_path>/oneapi
mkdir build
cd build
cmake ..
```
Finally install the PCL-oneAPI
```
cmake --build . --target INSTALL --config Release
```


```
# build pcl test
cd <pcl_path>/oneapi
build_pcl_test_func.bat
build_pcl_test_perf.bat
```
#### Test PCL-oneAPI
```
C:\Program Files(x86)\Intel\oneAPI\setvars.bat
cd <pcl_path>/test/oneapi
run_pcl_oneapi_test_func.bat
run_pcl_oneapi_test_perf.bat
```


