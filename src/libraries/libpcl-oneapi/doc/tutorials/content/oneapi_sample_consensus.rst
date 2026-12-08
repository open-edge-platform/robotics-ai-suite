.. _oneapi_sample_consensus:

Detect specific models and their parameters in point clouds
----------------------------------------------------

In this tutorial we will learn how to detect a plane model in a 3D point cloud.


The code:
--------------

First, download the dataset `test59.pcd
<https://github.com/PointCloudLibrary/data/tree/master/segmentation/mOSD/test/test59.pcd>`_
and save it somewhere to disk.

Then, create a file, let's say, ``oneapi_sample_consensus.cpp`` and place the following inside it:

.. literalinclude:: sources/oneapi/sample_consensus/oneapi_sample_consensus.cpp
   :language: cpp
   :linenos:


The explanation
---------------

Now, let's explain the code in detail.

We first load the example PCD into a PointCloud<PointXYZ>.

.. literalinclude:: sources/oneapi/sample_consensus/oneapi_sample_consensus.cpp
   :language: cpp
   :lines: 49-57

Then input and output device arrays are created and point cloud data is uploaded to input device array.

.. literalinclude:: sources/oneapi/sample_consensus/oneapi_sample_consensus.cpp
   :language: cpp
   :lines: 59-62

Next start to compute the model.

.. literalinclude:: sources/oneapi/sample_consensus/oneapi_sample_consensus.cpp
   :language: cpp
   :lines: 65-69

Result(Best model).

.. literalinclude:: sources/oneapi/sample_consensus/oneapi_sample_consensus.cpp
   :language: cpp
   :lines: 72-73

Result(model Coefficient).

.. literalinclude:: sources/oneapi/sample_consensus/oneapi_sample_consensus.cpp
   :language: cpp
   :lines: 76-77

Result(model inliers).

.. literalinclude:: sources/oneapi/sample_consensus/oneapi_sample_consensus.cpp
   :language: cpp
   :lines: 80-85

Result(refined model Coefficient).

.. literalinclude:: sources/oneapi/sample_consensus/oneapi_sample_consensus.cpp
   :language: cpp
   :lines: 88-89

Result(output log).

.. literalinclude:: sources/oneapi/sample_consensus/oneapi_sample_consensus.cpp
   :language: cpp
   :lines: 92-95

Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/sample_consensus/CMakeLists.txt
   :language: cmake
   :linenos:

Source the oneAPI environment::

  $ source /opt/intel/oneapi/setvars.sh

Build the code::

  $ mkdir build && cd build
  $ cmake ../
  $ make -j

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_sample_consensus ./test59.pcd

You will see something similar to::

   input cloud size: 307200
   inliers size    : 77316
   plane model coefficient: -0.0789502, -0.816661, -0.571692, 0.546386
   Optimized coefficient  : -0.0722213, -0.818286, -0.570256, 0.547587
