.. _oneapi_segmentation:

Plane model segmentation
----------------------------------------------------

In this tutorial we will learn how to do a simple plane segmentation of a set of points, that is to find all the points within a point cloud that support a plane model


The code:
--------------

First, download the dataset `test59.pcd
<https://github.com/PointCloudLibrary/data/tree/master/segmentation/mOSD/test/test59.pcd>`_
and save it somewhere to disk.

Then, create a file, let's say, ``oneapi_segmentation.cpp`` and place the following inside it:

.. literalinclude:: sources/oneapi/segmentation/oneapi_segmentation.cpp
   :language: cpp
   :linenos:


The explanation
---------------

Now, let's explain the code in detail.

We first load the example PCD into a PointCloud<PointXYZ>.

.. literalinclude:: sources/oneapi/segmentation/oneapi_segmentation.cpp
   :language: cpp
   :lines: 9-11

Then create oneapi_segmentation object.

.. literalinclude:: sources/oneapi/segmentation/oneapi_segmentation.cpp
   :language: cpp
   :lines: 21 

Configure oneapi_segmentation class.

.. literalinclude:: sources/oneapi/segmentation/oneapi_segmentation.cpp
   :language: cpp
   :lines: 24-32

Set to true if a coefficient refinement is required..

.. literalinclude:: sources/oneapi/segmentation/oneapi_segmentation.cpp
   :language: cpp
   :lines: 29

Set algorithm method and model type.

.. literalinclude:: sources/oneapi/segmentation/oneapi_segmentation.cpp
   :language: cpp
   :lines: 31-32

Out parameter declaration for getting inliers and model coefficients.

.. literalinclude:: sources/oneapi/segmentation/oneapi_segmentation.cpp
   :language: cpp
   :lines: 35-36

Getting inliers and model coefficients by calling segment() API.

.. literalinclude:: sources/oneapi/segmentation/oneapi_segmentation.cpp
   :language: cpp
   :lines: 39

Result(output log).

.. literalinclude:: sources/oneapi/segmentation/oneapi_segmentation.cpp
   :language: cpp
   :lines: 41-43

Compiling and running the program
---------------------------------

Add the following lines to your CMakeLists.txt file:

.. literalinclude:: sources/oneapi/segmentation/CMakeLists.txt
   :language: cmake
   :linenos:

Source the oneAPI environment::

  $ source /opt/intel/oneapi/setvars.sh

Build the code::

  $ mkdir build && cd build
  $ cmake ../
  $ make -j

After you have made the executable, you can run it. Simply do::

  $ ./oneapi_segmentation ./test59.pcd

You will see something similar to::

   input cloud size   : 307200
   inliers size       : 25332
   model coefficients : -0.176599, -1.87228, -1.08408, 1
