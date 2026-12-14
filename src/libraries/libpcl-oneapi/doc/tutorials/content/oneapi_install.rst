.. _oneapi_install:

Install Intel® oneAPI Toolkits to build PCL optimized for Intel CPU/GPU/FPGA
----------------------------------------------------------------------------

In this tutorial you will learn how to configure your system to make it compatible to build oneAPI optimized PCL codes.
This tutorial is for Ubuntu, other Linux distrubutions can follow a similar process to set it up.  

Windows is currently  **not** officially supported for the oneAPI methods.

Download Intel® oneAPI Toolkits installer
-----------------------------------------

You can download Intel® oneAPI Toolkits installer using the following command::

  $ wget https://registrationcenter-download.intel.com/akdlm/irc_nas/18487/l_BaseKit_p_2022.1.2.146_offline.sh
  $ sudo sh ./l_BaseKit_p_2022.1.2.146_offline.sh

`Command Line Installation Parameters <https://www.intel.com/content/www/us/en/develop/documentation/installation-guide-for-intel-oneapi-toolkits-linux/top/installation/install-with-command-line.html>`_ 
 
Installation Instructions
-------------------------

Step 1: From the console, locate the downloaded install file.

Step 2: Use $ sudo sh ./<installer>.sh to launch the GUI Installer as the root.

Step 3: Follow the instructions in the installer.

Step 4: Explore the `Get Started Guide <https://software.intel.com/content/www/us/en/develop/documentation/get-started-with-intel-oneapi-base-linux/top.html>`_.
 
 
Installing GCC
--------------

To install GCC 10 run the following commands::
 
 $ sudo apt update -y
 $ sudo apt upgrade -y
 $ sudo apt install -y build-essential
 $ sudo apt install -y gcc-10 g++-10 cpp-10
 
Set it as the default version::
 
 $ sudo update-alternatives --install /usr/bin/gcc gcc /usr/bin/gcc-10 100 --slave /usr/bin/g++ g++ /usr/bin/g++-10 --slave /usr/bin/gcov gcov /usr/bin/gcov-10

It is a good idea to install cmake package, in addition to the above, because cmake is not included in build-essential::

 $ sudo apt install -y cmake


Building PCL
------------

Now you can get the latest git master (or another one) of PCL and build both 
PCL_native and PCL_oneAPI.

To build PCL_native library, go to your PCL root folder and do::

 $ source /opt/intel/oneapi/setvars.sh
 $ cd oneapi
 $ ./build_pcl_native.sh

To build PCL_oneAPI library::

 $ ./build_pcl_oneapi.sh
 
Now your installation is finished!
