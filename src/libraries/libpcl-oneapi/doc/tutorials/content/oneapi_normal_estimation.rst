.. _oneapi_normal_estimation:

Estimating Surface Normals in a PointCloud
------------------------------------------

In this tutorial we will learn how to get the surface normals of each point in the cloud.


The code:
--------------

First, download the dataset `bun0.pcd
<https://raw.githubusercontent.com/PointCloudLibrary/pcl/master/test/bun0.pcd>`_
and save it somewhere to disk.

Then, create a file, let's say, ``oneapi_normal_estimation.cpp`` and place the following inside it:

.. literalinclude:: sources/oneapi/normal_estimation/oneapi_normal_estimation.cpp
   :language: cpp
   :linenos:


The explanation
---------------

Now, let's take a look at the code in detail.

We first load the example PCD into a PointCloud<PointXYZ>.

.. literalinclude:: sources/oneapi/normal_estimation/oneapi_normal_estimation.cpp
   :language: cpp
   :lines: 13-21

In this tutorial we will perform normal estimations two times, one is KNN search and the other is radius search.
We first change parameters for normal estimation for KNN search.

.. literalinclude:: sources/oneapi/normal_estimation/oneapi_normal_estimation.cpp
   :language: cpp
   :lines: 23-27

Then we perform normal estimation.

.. literalinclude:: sources/oneapi/normal_estimation/oneapi_normal_estimation.cpp
   :language: cpp
   :lines: 30-31

Change normal estimation parameters for radius search.

.. literalinclude:: sources/oneapi/normal_estimation/oneapi_normal_estimation.cpp
   :language: cpp
   :lines: 35-39

Then we perform normal estimation.

.. literalinclude:: sources/oneapi/normal_estimation/oneapi_normal_estimation.cpp
   :language: cpp
   :lines: 41-43

Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/normal_estimation/CMakeLists.txt
   :language: cmake
   :linenos:

Source the oneAPI environment::

  $ source /opt/intel/oneapi/setvars.sh

Build the code::

  $ mkdir build && cd build
  $ cmake ../
  $ make -j

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_normal_estimation

You will see something similar to::

  normals_knn.size (): 397
  normals_radius.size (): 397
