.. _oneapi_sample_mls:

Surface reconstruction method using oneapi Moving Least Squares (MLS)
---------------------------------------------------------------------

Oneapi Moving Least Squares (MLS) is based on original MLS API.  All the APIs remain the same and
only need to add oneapi namespace prior to existing namespace.

The differences compare to original version are below.

  #. Calculations are performed using 32bit float instead of 64bit double.

  #. MLS surface is constructed by grouping set of indices into multiple blocks.  As a result, it consumes more system memory compare to original version.  Block size can control through setSearchBlockSize.

  #. Original version use OpenMP to improve the performance, but various upsampling methods like DISTINCT_CLOUD and VOXEL_GRID_DILATION don't get OpenMP support.  Oneapi version improve performance for all upsampling methods.



Refer to original :ref:`moving_least_squares` for more detail MLS.



The code:
--------------

First, download the dataset `bun0.pcd
<https://raw.githubusercontent.com/PointCloudLibrary/pcl/master/test/bun0.pcd>`_
and save it somewhere to disk.

Then, create a file, let's say, ``oneapi_mls.cpp`` and place the following inside it:

.. literalinclude:: sources/oneapi/mls/oneapi_mls.cpp
   :language: cpp
   :linenos:


The explanation
---------------

Now, let's explain the code in detail.

Compare to original version, oneapi version requires to use oneapi mls header.

.. literalinclude:: sources/oneapi/mls/oneapi_mls.cpp
   :language: cpp
   :lines: 1-2


We first load the example PCD into a PointCloud<PointXYZ>.  As the example PCD has only XYZ coordinates, we load it into a
PointCloud<PointXYZ>. These fields are mandatory for the method, other ones are
allowed and will be preserved.

.. literalinclude:: sources/oneapi/mls/oneapi_mls.cpp
   :language: cpp
   :lines: 13-16


Compare to original version, append oneapi namespace to original MovingLeastSquares class. 
The first template type is used for the input and output cloud. Only the XYZ
dimensions of the input are smoothed in the output.

.. literalinclude:: sources/oneapi/mls/oneapi_mls.cpp
   :language: cpp
   :lines: 23-24


if normal estimation is not required, this step can be skipped.

.. literalinclude:: sources/oneapi/mls/oneapi_mls.cpp
   :language: cpp
   :lines: 26

Maximum polynomial order supported are 5 (future release may increase it). Please consult
the code API (pcl:MovingLeastSquares) for default values and additional parameters to 
control the smoothing process. Oneapi version support all parameters from original version

.. literalinclude:: sources/oneapi/mls/oneapi_mls.cpp
   :language: cpp
   :lines: 28-32


Perform reconstruction

.. literalinclude:: sources/oneapi/mls/oneapi_mls.cpp
   :language: cpp
   :lines: 34-35


if the normals and the original dimensions need to be in the same cloud, the
fields have to be concatenated.


Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/mls/CMakeLists.txt
   :language: cmake
   :linenos:

Source the oneAPI environment::

  $ source /opt/intel/oneapi/setvars.sh

Build the code::

  $ mkdir build && cd build
  $ cmake ../
  $ make -j

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_mls

You can view the smoothed cloud for example by executing::

  $ pcl_viewer bun0-mls.pcd





