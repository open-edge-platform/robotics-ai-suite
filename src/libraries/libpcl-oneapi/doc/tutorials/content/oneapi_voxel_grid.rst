.. _oneapi_voxel_grid:

Using a voxelized grid approach to downsample the point clouds
----------------------------------------------------

In this tutorial we will learn how to downsample/reduce the number of points in a 3D point cloud, using a voxelized grid approach.


The code:
--------------

First, download the dataset `table_scene_lms400.pcd
<https://github.com/PointCloudLibrary/data/tree/master/tutorials/table_scene_lms400.pcd>`_
and save it somewhere to disk.

Then, create a file, let's say, ``oneapi_voxel_grid.cpp`` and place the following inside it:

.. literalinclude:: sources/oneapi/voxel_grid/oneapi_voxel_grid.cpp
   :language: cpp
   :linenos:


The explanation
---------------

Now, let's explain the code in detail.

We first load the example PCD into a PointCloud<PointXYZ>.

.. literalinclude:: sources/oneapi/voxel_grid/oneapi_voxel_grid.cpp
   :language: cpp
   :lines: 11-18

Then prepare output buffer for filtered result.

.. literalinclude:: sources/oneapi/voxel_grid/oneapi_voxel_grid.cpp
   :language: cpp
   :lines: 20-21

Next starts to compute the result.

.. literalinclude:: sources/oneapi/voxel_grid/oneapi_voxel_grid.cpp
   :language: cpp
   :lines: 23-28

Result(output log).

.. literalinclude:: sources/oneapi/voxel_grid/oneapi_voxel_grid.cpp
   :language: cpp
   :lines: 30-32

Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/voxel_grid/CMakeLists.txt
   :language: cmake
   :linenos:

Source the oneAPI environment::

  $ source /opt/intel/oneapi/setvars.sh

Build the code::

  $ mkdir build && cd build
  $ cmake ../
  $ make -j

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_voxel_grid

You will see something similar to::

   [oneapi voxel grid] PointCloud before filtering: 460400
   [oneapi voxel grid] PointCloud after filtering: 141525

